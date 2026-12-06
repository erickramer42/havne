
#ifndef ECUIO_TESTS_TEMP_NAME_H
#define ECUIO_TESTS_TEMP_NAME_H

#include <gtest/gtest.h>

#include <string>

#ifdef _WIN32
#include <process.h> /* _getpid */
#else
#include <unistd.h> /* getpid */
#endif

inline std::string temp_name(const std::string& prefix)
{
#ifdef _WIN32
    const long pid = _getpid();
#else
    const long pid = static_cast<long>(getpid());
#endif
    std::string name = prefix + "-" + std::to_string(pid);
    const ::testing::TestInfo* test =
        ::testing::UnitTest::GetInstance()->current_test_info();
    if (test != nullptr) {
        name += std::string("-") + test->name();
    }
    return name;
}

#endif
