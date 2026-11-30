#include "core_test_support.h"

#include <ctime>
#include <string>

namespace {

struct UriRow {
    std::string uri;
    uint32_t flags;
    ecuio_status_t status;
    std::string profile;
    bool opens = false;
};

std::string fixture()
{
    return std::string("replay://") + ECUIO_REPLAY_FIXTURES +
           "/2026-10-25-engine-start";
}

std::vector<UriRow> uriRows()
{
    const std::string longest(ECUIO_PROFILE_NAME_MAX, 'x');
    const uint32_t rec = ECUIO_URI_PROFILE_RECORDED;
    return {
        {"mock://demo", 0, ECUIO_OK, "mock", true},
        {"mock://demo?profile=obd2", 0, ECUIO_OK, "obd2", true},
        {"mock://demo?profile=raw&profile=mock", 0, ECUIO_OK, "mock", true},
        {"mock://demo?profile=" + longest, 0, ECUIO_OK, longest},
        {fixture(), 0, ECUIO_OK, "raw", true},
        {fixture() + "?profile=obd2&speed=max", 0, ECUIO_OK, "obd2", true},
        {"elm327://COM9", 0, ECUIO_OK, "obd2"},
#ifdef _WIN32
        {"j2534://dev0", 0, ECUIO_OK, "obd2"},
#else
        {"j2534://dev0", 0, ECUIO_ERR_NO_TRANSPORT, ""},
#endif
#if ECUIO_HAVE_SOCKETCAN
        {"socketcan://vcan0", 0, ECUIO_OK, "raw"},
#else
        {"socketcan://vcan0", 0, ECUIO_ERR_NO_TRANSPORT, ""},
#endif
        {"Mock://demo", 0, ECUIO_ERR_NO_TRANSPORT, ""},
        {"bogus://x", 0, ECUIO_ERR_NO_TRANSPORT, ""},
        {"mock://demo?profile", 0, ECUIO_ERR_BAD_URI, ""},
        {"mock://demo?profile=", 0, ECUIO_ERR_BAD_URI, ""},
        {"mock://demo?&profile=obd2", 0, ECUIO_ERR_BAD_URI, ""},
        {"mock://demo?profile=" + longest + "x", 0, ECUIO_ERR_BAD_URI, ""},
        {"mock://demo?bogus=1", 0, ECUIO_ERR_BAD_URI, ""},
        {"MOCK://demo", rec, ECUIO_OK, "mock"},
        {"J2534://dev0", rec, ECUIO_OK, "obd2"},
        {"Elm327://COM9", rec, ECUIO_OK, "obd2"},
        {"socketcan://can0", rec, ECUIO_OK, "raw"},
        {"bogus://x", rec, ECUIO_OK, "raw"},
        {"j2534://dev0?bogus=1&profile=uds-generic", rec, ECUIO_OK,
         "uds-generic"},
        {"mock://demo?profile=", rec, ECUIO_ERR_BAD_URI, ""},
    };
}

} // namespace

TEST(CoreTest, UriProfileIsTheProfileCreateChooses)
{
    for (const UriRow& row : uriRows()) {
        char buf[ECUIO_PROFILE_NAME_MAX + 1] = "?";
        EXPECT_EQ(
            ecuio_uri_profile(row.uri.c_str(), row.flags, buf, sizeof buf),
            row.status)
            << row.uri;
        EXPECT_EQ(buf, row.profile) << row.uri;
        if (!row.opens && (row.flags != 0 || row.status == ECUIO_OK)) {
            continue;
        }
        ecuio_session_t* s = nullptr;
        EXPECT_EQ(ecuio_session_create(row.uri.c_str(), &s), row.status)
            << row.uri;
        if (s != nullptr) {
            ecuio_session_info_t info{};
            ASSERT_EQ(ecuio_session_get_info(s, &info), ECUIO_OK);
            EXPECT_EQ(info.profile, row.profile) << row.uri;
            ecuio_session_destroy(s);
        }
    }
}

TEST(CoreTest, UriProfileRefusesItsArgumentsAndLeavesTheDetail)
{
    char buf[ECUIO_PROFILE_NAME_MAX + 1];
    EXPECT_EQ(ecuio_uri_profile(nullptr, 0, buf, sizeof buf),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_uri_profile("mock://", 0, nullptr, sizeof buf),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_uri_profile("mock://", 0, buf, sizeof buf - 1),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_uri_profile("mock://", 0x2u, buf, sizeof buf),
              ECUIO_ERR_INVALID_ARGUMENT);

    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("bogus://x", &s), ECUIO_ERR_NO_TRANSPORT);
    const std::string said = ecuio_last_error_detail();
    ASSERT_FALSE(said.empty());
    EXPECT_EQ(ecuio_uri_profile("mock://x?profile=", 0, buf, sizeof buf),
              ECUIO_ERR_BAD_URI);
    EXPECT_EQ(said, ecuio_last_error_detail());
}

TEST(CoreTest, TheLatestModelYearIsTheUtcYearPlusOne)
{
    const std::time_t now = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    ASSERT_EQ(gmtime_s(&utc, &now), 0);
#else
    ASSERT_NE(gmtime_r(&now, &utc), nullptr);
#endif
    const uint32_t year = ecuio_latest_model_year();
    EXPECT_GE(year, static_cast<uint32_t>(utc.tm_year + 1900 + 1));
    EXPECT_LE(year, static_cast<uint32_t>(utc.tm_year + 1900 + 2));
}
