
#ifndef ECUIO_TESTS_TEMP_FOLDER_H
#define ECUIO_TESTS_TEMP_FOLDER_H

#include "../temp_name.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>

struct TempFolder {
    std::filesystem::path path;
    explicit TempFolder(const std::string& prefix,
                        const std::string& more = std::string(),
                        bool make = true)
    {
        const char* tmp = std::getenv("TEMP");
        if (tmp == nullptr) {
            tmp = std::getenv("TMPDIR");
        }
        path = std::filesystem::path(tmp != nullptr ? tmp : "/tmp") /
               (temp_name(prefix) + more);
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        if (make) {
            std::filesystem::create_directories(path, ec);
        }
    }
    ~TempFolder()
    {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;

    std::string utf8(const std::string& name = std::string()) const
    {
        return (name.empty() ? path : path / std::filesystem::u8path(name))
            .generic_u8string();
    }
    std::string write(const std::string& name, const std::string& text) const
    {
        const std::filesystem::path p = path / std::filesystem::u8path(name);
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f << text;
        return utf8(name);
    }
    std::string read(const std::string& name) const
    {
        std::ifstream f(path / std::filesystem::u8path(name), std::ios::binary);
        std::ostringstream s;
        s << f.rdbuf();
        return s.str();
    }
};

struct TempRoot : TempFolder {
    explicit TempRoot(const std::string& prefix)
        : TempFolder(prefix, std::string(), false)
    {}
};

#endif
