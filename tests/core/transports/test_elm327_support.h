
#pragma once

#include <gtest/gtest.h>

#include "ecuio/conditions.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "ecuio/signals.h"
#include "ecuio/recording.h"
#include "transports/elm327_protocol.h"
#include "transports/elm327_port.h"
#include "transports/elm327_tcp.h"
#include "transports/elm327_stream.h"
#include "ecuio/stream.h"
#include "../../car_sized_set.h"
#include "../../fakes/fake_diagnostics.h"
#include "../../fakes/fake_elm327.h"

#include "../open_handles.h"
#include "serial_session_support.h"
#include "unpicked_support.h"
#include "../../worker_hold.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#endif

#ifndef _WIN32
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace {
#ifdef _WIN32
constexpr char kPort[] = "COM7";
#else
constexpr char kPort[] = "/dev/fake-elm327";
#endif

inline std::string uri(const std::string& query = "")
{
    return std::string("elm327://") + kPort + query;
}

inline ::testing::AssertionResult in_order(const std::string& text,
                                    const std::vector<std::string>& parts)
{
    size_t at = 0;
    for (const std::string& p : parts) {
        const size_t found = text.find(p, at);
        if (found == std::string::npos) {
            return ::testing::AssertionFailure()
                   << "'" << p << "' missing after offset " << at << " in:\n"
                   << text;
        }
        at = found + p.size();
    }
    return ::testing::AssertionSuccess();
}

class EnvSet
{
public:
    EnvSet(const char* name, const char* value) : name_(name)
    {
#ifdef _WIN32
        char old[64];
        const DWORD n = GetEnvironmentVariableA(name, old, sizeof(old));
        had_ = n > 0 && n < sizeof(old);
        if (had_) {
            old_ = old;
        }
        SetEnvironmentVariableA(name, value);
#else
        const char* old = getenv(name);
        had_ = old != nullptr;
        if (had_) {
            old_ = old;
        }
        if (value != nullptr) {
            setenv(name, value, 1);
        } else {
            unsetenv(name);
        }
#endif
    }
    ~EnvSet()
    {
#ifdef _WIN32
        SetEnvironmentVariableA(name_.c_str(), had_ ? old_.c_str() : nullptr);
#else
        if (had_) {
            setenv(name_.c_str(), old_.c_str(), 1);
        } else {
            unsetenv(name_.c_str());
        }
#endif
    }
    EnvSet(const EnvSet&) = delete;
    EnvSet& operator=(const EnvSet&) = delete;

private:
    std::string name_;
    std::string old_;
    bool had_ = false;
};

class ShortTimeouts
{
public:
    ShortTimeouts(uint32_t prompt_ms, uint32_t monitor_check_ms)
    {
        ecuio_elm327_set_timeouts_ms(prompt_ms, monitor_check_ms);
    }
    ~ShortTimeouts() { ecuio_elm327_set_timeouts_ms(0, 0); }
    ShortTimeouts(const ShortTimeouts&) = delete;
    ShortTimeouts& operator=(const ShortTimeouts&) = delete;
};

inline void record_into(Session& s, const fs::path& root,
                        ecuio_recorder_t** rec, fs::path* folder)
{
    const std::string root8 = root.generic_u8string();
    ecuio_record_options_t o{};
    o.root_utf8 = root8.c_str();
    ASSERT_EQ(ecuio_recorder_open(&o, rec), ECUIO_OK)
        << ecuio_last_error_detail();
    char buf[1024];
    uint32_t len = 0;
    ASSERT_EQ(ecuio_recorder_get_folder(*rec, buf, sizeof buf, &len),
              ECUIO_OK);
    *folder = fs::u8path(buf);
    ASSERT_EQ(ecuio_session_record(s.s, *rec), ECUIO_OK);
}

template <typename T> T fake_value(T fake_elm327::adapter::* member)
{
    T out{};
    fake_elm327::with([&](fake_elm327::adapter& a) { out = a.*member; });
    return out;
}

template <typename T, typename Fn> T on_fake(Fn&& fn)
{
    T out{};
    fake_elm327::with([&](fake_elm327::adapter& a) { out = fn(a); });
    return out;
}

inline uint32_t fake_count(const char* prefix)
{
    return on_fake<uint32_t>(
        [&](fake_elm327::adapter& a) { return a.count(prefix); });
}

constexpr char kProbeCommand[] = "0100";

inline std::vector<std::string> fake_commands()
{
    return on_fake<std::vector<std::string>>([](fake_elm327::adapter& a) {
        std::vector<std::string> v;
        for (uint32_t i = 0; i < a.commands && i < a.kRecordDepth; ++i) {
            v.emplace_back(a.recorded[i]);
        }
        return v;
    });
}

inline std::vector<std::string> dids_asked()
{
    std::vector<std::string> out;
    for (const std::string& cmd : fake_commands()) {
        if (cmd.size() >= 6 && cmd.compare(0, 2, "22") == 0) {
            out.push_back(cmd.substr(0, 6));
        }
    }
    return out;
}

inline void set_knobs(const std::function<void(fake_elm327::knobs&)>& fn)
{
    fake_elm327::with([&](fake_elm327::adapter& a) { fn(a.k); });
}
} // namespace

class Elm327SessionTest : public ::testing::Test
{
protected:
    fake_elm327::installed fake_;
};

namespace {
struct Withheld {
    explicit Withheld(std::initializer_list<unsigned> pids)
    {
        for (unsigned p : pids) {
            fake_ecu::withheld_pids()[p / 32] |= 1u << (p % 32);
        }
    }
    ~Withheld()
    {
        for (std::atomic<uint32_t>& w : fake_ecu::withheld_pids()) {
            w = 0;
        }
    }
};
} // namespace

struct SixModules : ModuleDids {
    SixModules()
        : ModuleDids("7E9:D801=00 11;7EA:D802=00 12;7EB:D803=00 13;"
                     "7EC:D804=00 14;7ED:D805=00 15")
    {
    }
};
const char kSixModulesQuery[] =
    "?profile=uds-generic&did=1E1C,7E9:D801,7EA:D802,7EB:D803,7EC:D804,"
    "7ED:D805&identify=0&diagnose=0";

namespace {
struct SessionsReset {
    SessionsReset() { fake_ecu::reset_sessions(); }
    ~SessionsReset()
    {
        fake_ecu::set_module_dids(nullptr);
        fake_ecu::reset_sessions();
    }
};

constexpr char kExtendedQuery[] =
    "?profile=uds-generic&did=1E1C&session=03&identify=0&diagnose=0";

inline void entered(Session& s)
{
    ASSERT_EQ(s.create(uri(kExtendedQuery)), ECUIO_OK)
        << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("62 1E 1C") >= 1; }, 5000));
}
} // namespace

namespace {
inline void on_bus(uint32_t id, const std::vector<uint8_t>& m)
{
    fake_elm327::with([&](fake_elm327::adapter& a) {
        a.bus(id, m.data(), m.size(), fake_elm327::steady_us());
    });
}

inline bool fake_monitoring()
{
    return on_fake<bool>(
        [](fake_elm327::adapter& a) { return a.monitoring(); });
}

inline void listen_on(Session& s, const std::string& u = uri("?profile=raw"))
{
    ASSERT_EQ(s.create(u), ECUIO_OK) << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for(fake_monitoring, 3000));
}
} // namespace

namespace {
#ifdef _WIN32
using test_sock = SOCKET;
const test_sock kNoSock = INVALID_SOCKET;
inline void close_sock(test_sock s)
{
    closesocket(s);
}
#else
using test_sock = int;
const test_sock kNoSock = -1;
inline void close_sock(test_sock s)
{
    close(s);
}
#endif

inline bool readable(test_sock s, int ms)
{
    fd_set r;
    FD_ZERO(&r);
    FD_SET(s, &r);
    timeval tv{};
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    return select(static_cast<int>(s) + 1, &r, nullptr, nullptr, &tv) > 0;
}

inline void expect_a_version(ecuio_elm327_port_t& port)
{
    uint8_t buf[64];
    ASSERT_TRUE(port.ops->write(port.impl,
                                reinterpret_cast<const uint8_t*>("ATI\r"), 4));
    std::string got;
    ASSERT_TRUE(wait_for(
        [&] {
            const int32_t n = port.ops->read(port.impl, buf, sizeof(buf), 20);
            if (n > 0) {
                got.append(reinterpret_cast<const char*>(buf),
                           static_cast<size_t>(n));
            }
            return got.find('>') != std::string::npos;
        },
        2000));
    EXPECT_NE(got.find("ELM327 v1.4b"), std::string::npos) << got;
}

class PumpedAdapter
{
public:
    uint32_t requests()
    {
        std::lock_guard<std::mutex> g(lock_);
        return adapter_.requests;
    }

protected:
    std::mutex lock_;
    fake_elm327::adapter adapter_;

    template <typename Run> void pump(Run run)
    {
        adapter_.clear();
        pump_ = std::thread(run);
    }
    void stop()
    {
        stop_ = true;
        if (pump_.joinable()) {
            pump_.join();
        }
    }
    bool running() const { return !stop_.load(); }
    bool pumped() const { return pump_.joinable(); }
    void typed(const uint8_t* data, size_t n)
    {
        std::lock_guard<std::mutex> g(lock_);
        adapter_.from_host(data, n, fake_elm327::steady_us());
    }
    size_t due(uint8_t* buf, size_t cap)
    {
        std::lock_guard<std::mutex> g(lock_);
        return adapter_.to_host(buf, cap, fake_elm327::steady_us());
    }

private:
    std::atomic<bool> stop_{false};
    std::thread pump_;
};

class AppStream : public PumpedAdapter
{
public:
    enum class answer { opened, failed, nothing };

    explicit AppStream(const char* name)
    {
        ecuio_stream_callbacks_t cb{};
        cb.open = on_open;
        cb.write = on_write;
        cb.close = on_close;
        cb.user = this;
        registered_ = ecuio_stream_register(name, &cb, &stream_);
        pump([this] { run(); });
    }
    ~AppStream()
    {
        stop();
        if (stream_ != nullptr) {
            (void)ecuio_stream_unregister(stream_);
        }
    }
    AppStream(const AppStream&) = delete;
    AppStream& operator=(const AppStream&) = delete;

    ecuio_status_t registered() const { return registered_; }
    ecuio_status_t unregister()
    {
        const ecuio_status_t st = ecuio_stream_unregister(stream_);
        if (st == ECUIO_OK) {
            stream_ = nullptr;
        }
        return st;
    }
    void answer_with(answer a, const char* reason = "")
    {
        std::lock_guard<std::mutex> g(lock_);
        answer_ = a;
        reason_ = reason;
    }
    void fail(const char* reason)
    {
        {
            std::lock_guard<std::mutex> g(lock_);
            up_ = false;
        }
        ecuio_stream_failed(stream_, reason);
    }
    void push(const std::string& bytes)
    {
        ecuio_stream_received(stream_,
                              reinterpret_cast<const uint8_t*>(bytes.data()),
                              static_cast<uint32_t>(bytes.size()));
    }
    uint32_t opens() const { return opens_.load(); }
    uint32_t closes() const { return closes_.load(); }

private:
    ecuio_stream_t* stream_ = nullptr;
    ecuio_status_t registered_ = ECUIO_ERR_NOT_IMPLEMENTED;
    answer answer_ = answer::opened;
    std::string reason_;
    bool up_ = false;
    std::atomic<bool> open_asked_{false};
    std::atomic<uint32_t> opens_{0};
    std::atomic<uint32_t> closes_{0};

    static void on_open(void* user)
    {
        auto* self = static_cast<AppStream*>(user);
        self->opens_.fetch_add(1);
        self->open_asked_ = true;
    }
    static void on_write(void* user, const uint8_t* data, uint32_t len)
    {
        auto* self = static_cast<AppStream*>(user);
        std::lock_guard<std::mutex> g(self->lock_);
        if (self->up_) {
            self->adapter_.from_host(data, len, fake_elm327::steady_us());
        }
    }
    static void on_close(void* user)
    {
        auto* self = static_cast<AppStream*>(user);
        self->closes_.fetch_add(1);
        std::lock_guard<std::mutex> g(self->lock_);
        self->up_ = false;
    }

    void run()
    {
        uint8_t buf[512];
        while (running()) {
            if (open_asked_.exchange(false)) {
                answer a = answer::nothing;
                std::string reason;
                {
                    std::lock_guard<std::mutex> g(lock_);
                    a = answer_;
                    reason = reason_;
                    if (a == answer::opened) {
                        up_ = true;
                        adapter_.drop_output();
                    }
                }
                if (a == answer::opened) {
                    ecuio_stream_opened(stream_);
                } else if (a == answer::failed) {
                    ecuio_stream_failed(stream_, reason.c_str());
                }
            }
            size_t n = 0;
            {
                std::lock_guard<std::mutex> g(lock_);
                if (up_) {
                    n = adapter_.to_host(buf, sizeof(buf),
                                         fake_elm327::steady_us());
                }
            }
            if (n > 0) {
                ecuio_stream_received(stream_, buf, static_cast<uint32_t>(n));
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
    }
};

constexpr char kBt[] = "bt:00:11:22:33:44:55";

inline std::string bt_uri(const std::string& query)
{
    return std::string("elm327://") + kBt + query;
}

inline void attach_whens(ecuio_session_t* s,
                         const std::vector<std::string>& whens,
                         const ecuio_signal_file_t* file = nullptr)
{
    std::string json = R"({"havne_conditions":1,"conditions":[)";
    for (size_t i = 0; i < whens.size(); ++i) {
        const std::string k = std::to_string(i);
        json += (i == 0 ? "" : ",") + std::string(R"({"key":"c)") + k +
                R"(","name":"C)" + k + R"(","when":)" + whens[i] + "}";
    }
    json += "]}";
    ecuio_condition_set_t* set = nullptr;
    ASSERT_EQ(ecuio_condition_set_load(json.data(), json.size(), &set),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_set_conditions(s, set, file), ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_condition_set_free(set);
}
} // namespace
