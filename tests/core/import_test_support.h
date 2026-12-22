
#ifndef ECUIO_TESTS_IMPORT_TEST_SUPPORT_H
#define ECUIO_TESTS_IMPORT_TEST_SUPPORT_H

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/recording.h"
#include "partial_left.h"

unsigned long news_on_this_thread();
void fail_new_on_this_thread(unsigned long n);

namespace import_test {
inline std::string read_file(const std::filesystem::path& p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

inline ecuio_import_options_t options(uint32_t format, const std::string& in,
                                      const std::string& out,
                                      const char* map = nullptr,
                                      const char* iface = nullptr)
{
    ecuio_import_options_t o{};
    o.format = format;
    o.in_path_utf8 = in.c_str();
    o.out_folder_utf8 = out.c_str();
    o.column_map_utf8 = map;
    o.interface_utf8 = iface;
    return o;
}

struct Ran {
    ecuio_status_t rc = ECUIO_ERR_NOT_IMPLEMENTED;
    ecuio_import_report_t report{};
    std::string detail;
    explicit Ran(const ecuio_import_options_t& o)
    {
        rc = ecuio_import(&o, &report);
        detail = ecuio_last_error_detail();
    }
};

struct CsvImported : Ran {
    CsvImported(const std::string& in, const std::string& out,
                const std::string& map)
        : Ran(options(ECUIO_IMPORT_CSV, in, out, map.c_str()))
    {}
};

inline void out_of_memory_leaves_no_folder(const ecuio_import_options_t& o,
                                           const std::filesystem::path& dir)
{
    const unsigned long before = news_on_this_thread();
    ASSERT_EQ(ecuio_import(&o, nullptr), ECUIO_OK);
    const unsigned long news = news_on_this_thread() - before;
    std::error_code ec;
    std::filesystem::remove_all(dir / "rec", ec);
    ASSERT_GT(news, 10u);
    unsigned long refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        fail_new_on_this_thread(n);
        const ecuio_status_t rc = ecuio_import(&o, nullptr);
        fail_new_on_this_thread(0);
        if (rc != ECUIO_OK) {
            ++refused;
            ASSERT_TRUE(rc == ECUIO_ERR_OUT_OF_MEMORY ||
                        rc == ECUIO_ERR_LOAD_FAILED)
                << "at " << n << ": " << rc;
            ASSERT_FALSE(std::filesystem::exists(dir / "rec")) << "at " << n;
        }
        ASSERT_FALSE(partial_left(dir, "rec")) << "at " << n;
        std::filesystem::remove_all(dir / "rec", ec);
    }
    EXPECT_GT(refused, 0u);
}
}

#endif
