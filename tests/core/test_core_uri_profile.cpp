#include "core_test_support.h"

#include <ctime>
#include <string>
#include "../test_paths.h"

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
#if ECUIO_HAVE_J2534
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
            ecuio_uri_scheme_t scheme{};
            ASSERT_EQ(ecuio_uri_scheme(row.uri.c_str(), &scheme), ECUIO_OK);
            EXPECT_EQ(info.backend, scheme.backend) << row.uri;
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
}

TEST(CoreTest, UriSchemeNamesEverySchemeInAnyCaseOnEveryPlatform)
{
    struct Row {
        const char* uri;
        ecuio_status_t status;
        uint32_t backend;
        uint32_t flags;
        uint32_t prefix_len;
    };
    const uint32_t live = ECUIO_URI_SCHEME_LIVE;
    const Row rows[] = {
        {"mock://demo", ECUIO_OK, ECUIO_BACKEND_MOCK, 0, 7},
        {"Replay://C:/r", ECUIO_OK, ECUIO_BACKEND_REPLAY, 0, 9},
        {"ELM327://COM9", ECUIO_OK, ECUIO_BACKEND_ELM327, live, 9},
        {"socketcan://can0", ECUIO_OK, ECUIO_BACKEND_SOCKETCAN, live, 12},
        {"SocketCAN://can0", ECUIO_OK, ECUIO_BACKEND_SOCKETCAN, live, 12},
        {"j2534://dev0", ECUIO_OK, ECUIO_BACKEND_J2534_SURROGATE, live, 8},
        {"dvi://COM9", ECUIO_OK, ECUIO_BACKEND_DVI, live, 6},
        {"mock:/demo", ECUIO_ERR_NO_TRANSPORT, 0, 0, 0},
        {"bogus://x", ECUIO_ERR_NO_TRANSPORT, 0, 0, 0},
        {"", ECUIO_ERR_NO_TRANSPORT, 0, 0, 0},
    };
    for (const Row& r : rows) {
        ecuio_uri_scheme_t s{};
        s.reserved = 1;
        EXPECT_EQ(ecuio_uri_scheme(r.uri, &s), r.status) << r.uri;
        EXPECT_EQ(s.backend, r.backend) << r.uri;
        EXPECT_EQ(s.flags, r.flags) << r.uri;
        EXPECT_EQ(s.prefix_len, r.prefix_len) << r.uri;
        EXPECT_EQ(s.reserved, 0u) << r.uri;
    }
    ecuio_uri_scheme_t s{};
    EXPECT_EQ(ecuio_uri_scheme(nullptr, &s), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_uri_scheme("mock://", nullptr), ECUIO_ERR_NULL_ARGUMENT);
}
