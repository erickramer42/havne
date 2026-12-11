#include <gtest/gtest.h>
#include <ecuio/conditions.h>
#include <ecuio/core.h>
#include "status_guard.h"

#include <new>
#include <stdexcept>
#include <string>
#include <system_error>

unsigned long news_on_this_thread();
void fail_new_on_this_thread(unsigned long n);

namespace {
const char kConditions[] =
    R"({"havne_conditions":1,"conditions":[{"key":"hot","name":"Hot",)"
    R"("when":{"signal":["id:7001"],"unit":"","above":1}}]})";

template <typename E> ecuio_status_t throwing(const E& e)
{
    return ecuio_guard([&]() -> ecuio_status_t { throw e; });
}
}

TEST(StatusGuardTest, AConditionLoadOutOfMemoryIsNeverARefusal)
{
    ecuio_condition_set_t* set = nullptr;
    const unsigned long before = news_on_this_thread();
    ASSERT_EQ(
        ecuio_condition_set_load(kConditions, sizeof kConditions - 1, &set),
        ECUIO_OK);
    const unsigned long news = news_on_this_thread() - before;
    ecuio_condition_set_free(set);
    unsigned refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        set = nullptr;
        fail_new_on_this_thread(n);
        const ecuio_status_t rc =
            ecuio_condition_set_load(kConditions, sizeof kConditions - 1, &set);
        fail_new_on_this_thread(0);
        if (rc == ECUIO_OK) {
            ecuio_condition_set_free(set);
            continue;
        }
        ++refused;
        EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
        EXPECT_EQ(set, nullptr) << "at " << n;
    }
    EXPECT_GT(refused, 0u);
}

TEST(StatusGuardTest, EachThrowTakesItsStatus)
{
    EXPECT_EQ(throwing(std::bad_alloc()), ECUIO_ERR_OUT_OF_MEMORY);
    EXPECT_EQ(throwing(std::system_error(std::make_error_code(
                  std::errc::resource_unavailable_try_again))),
              ECUIO_ERR_OUT_OF_MEMORY);

    ecuio_detail_clear();
    EXPECT_EQ(ecuio_guard(ECUIO_ERR_INVALID_ARGUMENT, "unreadable",
                          []() -> ecuio_status_t {
                              throw std::out_of_range("past the end");
                          }),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), "unreadable");
    EXPECT_EQ(ecuio_guard(ECUIO_ERR_INVALID_ARGUMENT, "unreadable",
                          []() -> ecuio_status_t { throw std::bad_alloc(); }),
              ECUIO_ERR_OUT_OF_MEMORY);
    EXPECT_STREQ(ecuio_last_error_detail(), "out of memory");
    EXPECT_EQ(ecuio_guard(ECUIO_ERR_RECORDING_FAILED, "no writer",
                          []() -> ecuio_status_t {
                              throw std::system_error(std::make_error_code(
                                  std::errc::resource_unavailable_try_again));
                          }),
              ECUIO_ERR_RECORDING_FAILED);
    EXPECT_STREQ(ecuio_last_error_detail(), "no writer");
    EXPECT_EQ(ecuio_guard([] { return ECUIO_ERR_IN_USE; }), ECUIO_ERR_IN_USE);
}
