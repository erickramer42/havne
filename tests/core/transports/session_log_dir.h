#pragma once

#ifdef _WIN32

#include <windows.h>

#include <atomic>
#include <filesystem>
#include <string>
#include <system_error>

inline std::atomic<unsigned> session_log_dirs{0};

class SessionLogDir
{
public:
    SessionLogDir()
    {
        wchar_t base[MAX_PATH + 1] = {};
        GetTempPathW(MAX_PATH + 1, base);
        dir_ = std::filesystem::path(base) /
               (L"havne-sur-log-" + std::to_wstring(GetCurrentProcessId()) +
                L"-" + std::to_wstring(++session_log_dirs));
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
        std::filesystem::create_directories(dir_, ec);
        const std::wstring value = dir_.wstring() + L"\\";
        for (Saved& v : saved_) {
            const DWORD n = GetEnvironmentVariableW(v.name, nullptr, 0);
            v.had = n > 0;
            if (v.had) {
                v.value.resize(n);
                GetEnvironmentVariableW(v.name, &v.value[0], n);
                v.value.resize(n - 1);
            }
            SetEnvironmentVariableW(v.name, value.c_str());
        }
    }
    ~SessionLogDir()
    {
        for (const Saved& v : saved_) {
            SetEnvironmentVariableW(v.name, v.had ? v.value.c_str() : nullptr);
        }
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }
    SessionLogDir(const SessionLogDir&) = delete;
    SessionLogDir& operator=(const SessionLogDir&) = delete;

    const std::filesystem::path& path() const { return dir_; }

    std::string text() const
    {
        std::string out;
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(dir_, ec)) {
            const HANDLE f = CreateFileW(
                e.path().c_str(), GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (f == INVALID_HANDLE_VALUE)
                continue;
            char buf[4096];
            DWORD rd = 0;
            while (ReadFile(f, buf, sizeof(buf), &rd, nullptr) && rd > 0) {
                out.append(buf, rd);
            }
            CloseHandle(f);
        }
        return out;
    }

private:
    struct Saved {
        const wchar_t* name;
        bool had;
        std::wstring value;
    };
    std::filesystem::path dir_;
    Saved saved_[2] = {{L"TMP", false, {}}, {L"TEMP", false, {}}};
};

#else

#include <unistd.h>

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>

inline std::atomic<unsigned> session_log_dirs{0};

class SessionLogDir
{
public:
    SessionLogDir()
    {
        dir_ = std::filesystem::temp_directory_path() /
               ("havne-sur-log-" + std::to_string(getpid()) + "-" +
                std::to_string(++session_log_dirs));
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
        std::filesystem::create_directories(dir_, ec);
        const char* old = getenv("TMPDIR");
        had_ = old != nullptr;
        if (had_) {
            old_ = old;
        }
        setenv("TMPDIR", dir_.c_str(), 1);
    }
    ~SessionLogDir()
    {
        if (had_) {
            setenv("TMPDIR", old_.c_str(), 1);
        } else {
            unsetenv("TMPDIR");
        }
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }
    SessionLogDir(const SessionLogDir&) = delete;
    SessionLogDir& operator=(const SessionLogDir&) = delete;

    const std::filesystem::path& path() const { return dir_; }

    std::string text() const
    {
        std::string out;
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(dir_, ec)) {
            std::ifstream in(e.path(), std::ios::binary);
            std::ostringstream all;
            all << in.rdbuf();
            out += all.str();
        }
        return out;
    }

private:
    std::filesystem::path dir_;
    bool had_ = false;
    std::string old_;
};

#endif
