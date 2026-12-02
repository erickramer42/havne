#ifndef ECUIO_TESTS_CASE_ROWS_H
#define ECUIO_TESTS_CASE_ROWS_H

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

namespace case_rows {

struct None {};

struct Row {
    const char* file;
    const char* group;
    const char* name;
    void (*run)();
};

inline std::vector<Row>& rows()
{
    static std::vector<Row> all;
    return all;
}

struct Add {
    Add(const char* file, const char* group, const char* name, void (*run)())
    {
        rows().push_back({file, group, name, run});
    }
};

inline void run(const char* file, const char* group)
{
    int ran = 0;
    for (const Row& row : rows()) {
        if (std::strcmp(row.file, file) == 0 &&
            std::strcmp(row.group, group) == 0) {
            SCOPED_TRACE(row.name);
            row.run();
            ++ran;
        }
    }
    EXPECT_GT(ran, 0) << group << " has no rows";
}

} // namespace case_rows

// Each row runs on a fresh Fixture, in the file's order
#define CASE_ROWS(group, Fixture) using group##_rows = Fixture
#define CASE_ROW(group, fn, var)                                               \
    void fn([[maybe_unused]] group##_rows& var);                               \
    const case_rows::Add fn##_row(__FILE__, #group, #fn, [] {                  \
        group##_rows fixture;                                                  \
        fn(fixture);                                                           \
    });                                                                        \
    void fn([[maybe_unused]] group##_rows& var)
#define CASE_ROWS_RUN(group) case_rows::run(__FILE__, #group)

#endif
