#include "core_test_support.h"
#include "../fakes/fake_diagnostics.h"

#include "ecuio/core.h"

#include <gtest/gtest.h>

#include <string>

using namespace core_test;

TEST(CoreTest, ReadModuleCodesRefusesWhatItCant)
{
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_read_module_codes(nullptr, 0, 0, &id),
              ECUIO_ERR_NULL_ARGUMENT);
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
    ecuio_session_info_t info;
    ASSERT_EQ(ecuio_session_get_info(s, &info), ECUIO_OK);
    EXPECT_EQ(ecuio_session_read_module_codes(s, info.module_count, 0, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("modules"),
              std::string::npos);
    ecuio_module_codes_t r{};
    EXPECT_EQ(ecuio_session_get_module_codes(s, info.module_count, &r),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_module_codes(s, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    ASSERT_EQ(ecuio_session_get_module_codes(s, 0, &r), ECUIO_OK);
    EXPECT_EQ(r.flags, ECUIO_MODULE_CODES_ASKABLE) << "nothing read yet";
    EXPECT_EQ(r.rx_id, 0x7E8u);
    ecuio_session_close(s);
    EXPECT_EQ(ecuio_session_read_module_codes(s, 0, 0, &id),
              ECUIO_ERR_SESSION_CLOSED);
    ecuio_session_destroy(s);

    TempRecording rec(paced_rows(3));
    const std::string replay = rec.uri("?profile=obd2");
    ASSERT_EQ(ecuio_session_create(replay.c_str(), &s), ECUIO_OK);
    EXPECT_EQ(ecuio_session_read_module_codes(s, 0, 0, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("sends no requests"),
              std::string::npos);
    ecuio_session_destroy(s);
}
