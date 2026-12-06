
#include "test_elm327_support.h"

#include "new_counter.h"

TEST_F(Elm327SessionTest, OutOfMemoryAnywhereInCreateIsAnsweredNotThrown)
{
    SixModules modules;
    LogDir logs("oom-create");
    const auto emptied = [&] {
        for (const std::string& name : logs.names()) {
            fs::remove(logs.path() / name);
        }
    };
    const std::string u = uri(kSixModulesQuery);
    ecuio_session_t* s = nullptr;
    emptied();
    const unsigned long before = new_counter::on_this_thread();
    ASSERT_EQ(ecuio_session_create(u.c_str(), &s), ECUIO_OK)
        << ecuio_last_error_detail();
    const unsigned long news = new_counter::on_this_thread() - before;
    ecuio_session_destroy(s);
    ASSERT_GT(news, 5u);
    const uint32_t count = 6;
    const unsigned long handles = open_handles();
    unsigned long refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        s = nullptr;
        ecuio_status_t rc = ECUIO_OK;
        bool threw = false;
        emptied();
        new_counter::fail_new(n);
        try {
            rc = ecuio_session_create(u.c_str(), &s);
        } catch (...) {
            threw = true;
        }
        new_counter::fail_new(0);
        ASSERT_FALSE(threw) << "create threw at allocation " << n;
        if (rc == ECUIO_OK) {
            ASSERT_NE(s, nullptr) << "at " << n;
            ecuio_session_info_t info{};
            EXPECT_EQ(ecuio_session_get_info(s, &info), ECUIO_OK);
            EXPECT_EQ(info.module_count, count) << "at " << n;
            ecuio_channel_support_t last{};
            EXPECT_EQ(ecuio_session_get_channel_support(s, count - 1, &last),
                      ECUIO_OK)
                << "at " << n;
            ecuio_session_destroy(s);
        } else {
            ++refused;
            EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
            EXPECT_EQ(s, nullptr) << "at " << n;
        }
    }
    EXPECT_GT(refused, 0u);
    EXPECT_EQ(open_handles(), handles) << "a refused create left a file open";
}
