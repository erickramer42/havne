
#ifndef ECUIO_TESTS_PARTIAL_LEFT_H
#define ECUIO_TESTS_PARTIAL_LEFT_H

#include <filesystem>
#include <string>

inline bool partial_left(const std::filesystem::path& dir,
                         const std::string& name)
{
    const std::string prefix = name + ".partial-";
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.path().filename().generic_u8string().rfind(prefix, 0) == 0) {
            return true;
        }
    }
    return false;
}

#endif /* ECUIO_TESTS_PARTIAL_LEFT_H */
