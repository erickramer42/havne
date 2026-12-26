#pragma once

#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "transports/elm327_log.h"
#include "../../temp_name.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

inline fs::path g_log_root;

class LogRootEnvironment : public ::testing::Environment
{
public:
    explicit LogRootEnvironment(const char* name) : name_(name) {}
    void SetUp() override
    {
        g_log_root =
            fs::temp_directory_path() /
            (temp_name(name_) + "-" +
             std::to_string(
                 std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(g_log_root);
        ecuio_elm327_set_log_dir(g_log_root.u8string().c_str());
    }
    void TearDown() override
    {
        ecuio_elm327_set_log_dir(nullptr);
        std::error_code ec;
        fs::remove_all(g_log_root, ec);
    }

private:
    const char* name_;
};

namespace {
inline std::string text_in(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

class LogDir
{
public:
    explicit LogDir(const char* name) : dir_(g_log_root / name)
    {
        std::error_code ec;
        fs::remove_all(dir_, ec);
        fs::create_directories(dir_);
        ecuio_elm327_set_log_dir(dir_.u8string().c_str());
    }
    ~LogDir() { ecuio_elm327_set_log_dir(g_log_root.u8string().c_str()); }
    LogDir(const LogDir&) = delete;
    LogDir& operator=(const LogDir&) = delete;

    const fs::path& path() const { return dir_; }

    std::vector<std::string> names() const
    {
        std::vector<std::string> v;
        for (const auto& e : fs::directory_iterator(dir_)) {
            v.push_back(e.path().filename().u8string());
        }
        std::sort(v.begin(), v.end());
        return v;
    }

    std::string only_log() const
    {
        std::vector<std::string> logs;
        for (const std::string& n : names()) {
            if (elm327_log_kept_name(n.c_str())) {
                logs.push_back(n);
            }
        }
        EXPECT_EQ(logs.size(), 1u);
        return logs.empty() ? "" : text_in(dir_ / logs.back());
    }

private:
    fs::path dir_;
};

inline bool wait_for(const std::function<bool()>& pred, int timeout_ms)
{
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return pred();
}

inline long long ms_since(std::chrono::steady_clock::time_point from)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - from)
        .count();
}

inline std::string hex_of(const uint8_t* d, size_t n)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        if (i > 0) {
            s += ' ';
        }
        s += digits[d[i] >> 4];
        s += digits[d[i] & 0x0F];
    }
    return s;
}

inline std::string hex_of(const std::vector<uint8_t>& v)
{
    return hex_of(v.data(), v.size());
}

inline size_t count_of(const std::string& text, const std::string& what)
{
    size_t n = 0;
    for (size_t at = text.find(what); at != std::string::npos;
         at = text.find(what, at + what.size())) {
        ++n;
    }
    return n;
}

struct Capture {
    struct Frame {
        uint32_t id;
        uint32_t flags;
        std::vector<uint8_t> data;
    };
    std::mutex m;
    std::vector<Frame> frames;

    static void cb(const ecuio_frame_t* f, void* user)
    {
        auto* c = static_cast<Capture*>(user);
        std::lock_guard<std::mutex> g(c->m);
        c->frames.push_back(
            {f->arbitration_id, f->flags,
             std::vector<uint8_t>(f->data, f->data + f->data_length)});
    }

    size_t count(const std::string& prefix)
    {
        std::lock_guard<std::mutex> g(m);
        size_t n = 0;
        for (const Frame& f : frames) {
            n += hex_of(f.data).rfind(prefix, 0) == 0;
        }
        return n;
    }

    bool find(const std::string& prefix, Frame* out)
    {
        std::lock_guard<std::mutex> g(m);
        for (const Frame& f : frames) {
            if (hex_of(f.data).rfind(prefix, 0) == 0) {
                *out = f;
                return true;
            }
        }
        return false;
    }
};

struct Session {
    ecuio_session_t* s = nullptr;
    Capture cap;

    Session() = default;
    explicit Session(const std::string& u)
    {
        EXPECT_EQ(create(u), ECUIO_OK)
            << u << ": " << ecuio_last_error_detail();
    }
    ecuio_status_t create(const std::string& u)
    {
        return ecuio_session_create(u.c_str(), &s);
    }
    void start()
    {
        ASSERT_NE(s, nullptr);
        ASSERT_EQ(ecuio_register_frame_callback(s, Capture::cb, &cap),
                  ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    }
    int32_t state(uint32_t* episodes = nullptr)
    {
        int32_t last = -1;
        uint32_t count = 0;
        EXPECT_EQ(ecuio_session_get_error_state(s, &last, &count), ECUIO_OK);
        if (episodes != nullptr) {
            *episodes = count;
        }
        return last;
    }
    bool reaches(int32_t code, int timeout_ms)
    {
        return wait_for([&] { return state() == code; }, timeout_ms);
    }
    ecuio_session_info_t info()
    {
        ecuio_session_info_t i{};
        EXPECT_EQ(ecuio_session_get_info(s, &i), ECUIO_OK);
        return i;
    }
    bool diagnosed(uint32_t channel, ecuio_channel_diagnostics_t* d,
                   int timeout_ms)
    {
        return wait_for(
            [&] {
                return ecuio_session_get_channel_diagnostics(s, channel, d) ==
                           ECUIO_OK &&
                       (d->flags & ECUIO_DIAG_COMPLETE) != 0;
            },
            timeout_ms);
    }
    ~Session() { ecuio_session_destroy(s); }
};
}
