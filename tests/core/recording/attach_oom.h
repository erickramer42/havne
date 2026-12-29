#pragma once

#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/recording.h>

#include <string>

unsigned long news_on_this_thread();
void fail_new_on_this_thread(unsigned long n);

template <typename Open, typename Check>
void refuse_each_attach_allocation(ecuio_session_t* s, Open open, Check check)
{
    unsigned long news = 1;
    unsigned long refused = 0;
    for (unsigned long n = 0; n <= news; ++n) {
        SCOPED_TRACE("allocation " + std::to_string(n));
        ecuio_recorder_t* rec = open();
        ASSERT_NE(rec, nullptr);
        ecuio_status_t rc = ECUIO_OK;
        const unsigned long before = news_on_this_thread();
        fail_new_on_this_thread(n);
        ASSERT_NO_THROW(rc = ecuio_session_record(s, rec));
        fail_new_on_this_thread(0);
        if (n == 0) {
            news = news_on_this_thread() - before;
            ASSERT_GT(news, 3u);
        }
        if (rc != ECUIO_OK) {
            ++refused;
            EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY);
            EXPECT_EQ(ecuio_session_record(s, rec), ECUIO_OK)
                << ecuio_last_error_detail();
        }
        char folder[1024] = {};
        uint32_t len = 0;
        ASSERT_EQ(ecuio_recorder_get_folder(rec, folder, sizeof folder, &len),
                  ECUIO_OK);
        ASSERT_EQ(ecuio_recorder_close(rec, "the test's turn"), ECUIO_OK);
        check(std::string(folder));
    }
    EXPECT_GT(refused, 0u);
}
