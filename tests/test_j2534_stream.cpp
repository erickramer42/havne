#include "test_j2534_stream_support.h"
#include "start_probe_seam.h"
#include "test_paths.h"

#if ECUIO_HAVE_J2534

namespace {

[[maybe_unused]] ::testing::Environment* const kStartProbeOff =
    ::testing::AddGlobalTestEnvironment(new StartProbeOff);

void page_connect_params(unsigned long* baud, unsigned long* flags,
                         unsigned long* protocol)
{
    uint32_t p = 0, f = 0, b = 0;
    fake_control::last_connect(fake_page(), &p, &f, &b);
    *baud = b;
    *flags = f;
    *protocol = p;
}

class J2534QueryParamTest : public ::testing::Test {
protected:
    fn_get_connect_params get_params = page_connect_params;

    void SetUp() override
    {
        ASSERT_NE(fake_page(), nullptr);
        fake_control::reset(fake_page());
    }

    void TearDown() override
    {
        if (fake_page() != nullptr) fake_control::reset(fake_page());
    }

    ecuio_status_t start_session_with_uri(const char* uri)
    {
        ecuio_session_t* session = nullptr;
        ecuio_status_t rc = ecuio_session_create(uri, &session);
        if (rc != ECUIO_OK) {
            return rc;
        }
        rc = ecuio_session_start(session);
        unsigned long baud = 0, flags = 0, proto = 0;
        get_params(&baud, &flags, &proto);
        last_baud = baud;
        last_flags = flags;
        last_protocol = proto;
        ecuio_session_close(session);
        ecuio_session_destroy(session);
        return rc;
    }

    unsigned long last_baud = 0;
    unsigned long last_flags = 0;
    unsigned long last_protocol = 0;
};

TEST_F(J2534QueryParamTest, MalformedQueriesRejectedAtSessionCreate)
{
    {
        ecuio_session_t* session = nullptr;

#ifdef _WIN32
        const ecuio_status_t by_name = ECUIO_ERR_NO_TRANSPORT;
        const char* missing = "j2534://C:\\does\\not\\exist.dll?baud=250000";
#else
        const ecuio_status_t by_name = ECUIO_ERR_BAD_URI;
        const char* missing = "j2534:///does/not/exist.so?baud=250000";
#endif
        EXPECT_EQ(ecuio_session_create("j2534://nonexistent-vendor?baud=250000",
                                       &session),
                  by_name);
        EXPECT_EQ(session, nullptr);

        EXPECT_EQ(ecuio_session_create(missing, &session),
                  ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(session, nullptr);

        char uri[600];
        const char* bad_queries[] = {
            "?baud=abc",
            "?baud=0",
            "?baud=0x",
            "?flags=0x100000000",
            "?baud=4294967296",
            "?txid=0x2000000f",
            "?filter=0",
            "?",
            "?band=250000",
            "?baud=250000&",
            "?baud=250000&&flags=1",
            "?poll=",
            "?poll=0x100",
            "?poll=-1",
            "?probe=",
            "?probe=2",
            "?probe=00",
            "?probe=no",
            "?probe=0x0",
            "?probe=1&probe=",
            "?Probe=0",
            "?identify=",
            "?identify=2",
            "?identify=yes",
            "?identify=0x1",
            "?diagnose=",
            "?diagnose=2",
            "?diagnose=no",
            "?pack=",
            "?pack=on",
            "?gap=",
            "?gap=-1",
            "?gap=60001",
            "?gap=0x5",
            "?gap=1.5",
            "?gap=5ms",
            "?gap= 5",
            "?packframes=",
            "?packframes=0",
            "?packframes=16",
            "?packframes=0x2",
            "?packframes=+1",
            "?packframes=-1",
            "?packframes=1.5",
            "?packframes= 1",
            "?pack=0&packframes=1",
            "?hold=",
            "?hold=2",
            "?hold=yes",
            "?hold=0x1",
            "?hold=1&hold=",
            "?Hold=0",
            "?did=1E1C",
            "?profile=uds-generic",
            "?profile=uds-generic&did=",
            "?profile=uds-generic&did=1E1C,",
            "?profile=uds-generic&did=0x1E1C",
            "?profile=uds-generic&did=1EFF-1E00",
            "?profile=uds-generic&did=1E1C:u12",
            "?profile=uds-generic&did=7:1E1C",
            "?profile=uds-generic&did=7E8:7E9:1E1C",
            "?profile=uds-generic&did=7E8:1E1C:u8:x:y",
            "?probe=1&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1"
            "&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1"
            "&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1"
            "&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1&probe=1"
            "&probe=1",
        };
        for (const char* q : bad_queries) {
            snprintf(uri, sizeof(uri), "j2534://%s%s", FAKE_J2534_DLL_PATH, q);
            EXPECT_EQ(ecuio_session_create(uri, &session), ECUIO_ERR_BAD_URI)
                << "query: " << q;
            EXPECT_EQ(session, nullptr) << "query: " << q;
        }

        EXPECT_EQ(ecuio_session_create("j2534://junk", &session), by_name);
        EXPECT_EQ(session, nullptr);

        const std::string long_selector =
            "j2534://" + std::string(ECUIO_J2534_DLL_PATH_LEN + 44, 'a');
        EXPECT_EQ(ecuio_session_create(long_selector.c_str(), &session),
                  ECUIO_ERR_BAD_URI);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "the adapter selector is longer than any DLL path");
        EXPECT_EQ(session, nullptr);
    }
    TearDown();
    SetUp();
    {
        char uri[600];

        snprintf(uri, sizeof(uri),
                 "j2534://%s?baud=125000&flags=0x20&profile=raw",
                 FAKE_J2534_DLL_PATH);
        ASSERT_EQ(start_session_with_uri(uri), ECUIO_OK);
        EXPECT_EQ(last_baud, 125000u);
        EXPECT_EQ(last_flags, 0x20u);

        snprintf(uri, sizeof(uri),
                 "j2534://%s?flags=10&baud=500000&baud=250000&profile=raw",
                 FAKE_J2534_DLL_PATH);
        ASSERT_EQ(start_session_with_uri(uri), ECUIO_OK);
        EXPECT_EQ(last_baud, 250000u);
        EXPECT_EQ(last_flags, 10u);
    }
    TearDown();
    SetUp();
    {
        char uri[600];
        for (const char* q : {"?hold=0", "?hold=1", "?hold=1&hold=0"}) {
            snprintf(uri, sizeof(uri), "j2534://%s%s&profile=raw",
                     FAKE_J2534_DLL_PATH, q);
            EXPECT_EQ(start_session_with_uri(uri), ECUIO_OK) << q;
        }
    }
    TearDown();
    SetUp();
    {
        static const ecuio_channel_decl_t kWide[] = {
            {0x18DAF110u, 0x18DA10F1u, 0, 0, {}}};
        static const ecuio_channel_decl_t kMixed[] = {
            {0x7E8u, 0x7E0u, 0, 0, {}}, {0x18DAF110u, 0x18DA10F1u, 0, 0, {}}};
        static ecuio_signal_set_t wide = {};
        wide.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        wide.channel_count = 1;
        wide.channels = kWide;
        static ecuio_signal_set_t mixed = {};
        mixed.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        mixed.channel_count = 2;
        mixed.channels = kMixed;
        ASSERT_EQ(ecuio_profile_register("test-29bit", &wide, nullptr),
                  ECUIO_OK);
        ASSERT_EQ(ecuio_profile_register("test-mixed-width", &mixed, nullptr),
                  ECUIO_OK);

        char uri[700];
        snprintf(uri, sizeof(uri), "j2534://%s?profile=test-29bit",
                 FAKE_J2534_DLL_PATH);
        ASSERT_EQ(start_session_with_uri(uri), ECUIO_OK);
        EXPECT_EQ(last_flags, ECUIO_PT_CAN_29BIT_ID);

        snprintf(uri, sizeof(uri), "j2534://%s?profile=test-mixed-width",
                 FAKE_J2534_DLL_PATH);
        ecuio_session_t* session = nullptr;
        EXPECT_EQ(ecuio_session_create(uri, &session), ECUIO_ERR_BAD_URI);
        EXPECT_EQ(session, nullptr);
    }
    TearDown();
    SetUp();
    {
        ecuio_session_t* session = nullptr;
#ifdef _WIN32
        for (const char* u :
             {"j2534://fake_j2534.dll", "j2534://Release/fake_j2534.dll",
              "j2534://.\\fake_j2534.dll", "j2534://\\fake_j2534.dll",
              "j2534://C:fake_j2534.dll?profile=raw"}) {
            EXPECT_EQ(ecuio_session_create(u, &session), ECUIO_ERR_BAD_URI)
                << u;
            EXPECT_EQ(session, nullptr) << u;
            EXPECT_STREQ(ecuio_last_error_detail(),
                         "the DLL path must be absolute, like "
                         "C:\\path\\to\\vendor.dll")
                << u;
        }
        for (const char* u : {"j2534://C:/ecuio-not-a-real-dir/x.dll",
                              "j2534://C:\\ecuio-not-a-real-dir\\x.dll"}) {
#else
        for (const char* u :
             {"j2534://fake_j2534.so", "j2534://Release/fake_j2534.so",
              "j2534://./fake_j2534.so", "j2534://?profile=raw"}) {
            EXPECT_EQ(ecuio_session_create(u, &session), ECUIO_ERR_BAD_URI)
                << u;
            EXPECT_EQ(session, nullptr) << u;
            EXPECT_STREQ(ecuio_last_error_detail(),
                         "name the J2534 library by its absolute path, like "
                         "j2534:///path/to/libj2534.so")
                << u;
        }
        for (const char* u :
             {"j2534:///ecuio-not-a-real-dir/x.so", "j2534:///etc/hostname"}) {
#endif
            EXPECT_EQ(ecuio_session_create(u, &session), ECUIO_ERR_LOAD_FAILED)
                << u;
            EXPECT_EQ(session, nullptr) << u;
        }
    }
}

TEST(J2534StreamTest, DirectLoadUriDeliversInjectedFramesExactly)
{
    static ecuio_signal_def_t defs[1];
    defs[0] = ecuio_signal_def_t{};
    defs[0].id = 1;
    defs[0].kind = ECUIO_VALUE_UINT;
    defs[0].message_id = 0x123;
    defs[0].bit_length = 8;
    defs[0].scale = 1.0;
    static ecuio_signal_set_t set;
    set = ecuio_signal_set_t{};
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = 1;
    set.defs = defs;
    ASSERT_EQ(ecuio_profile_register("test-passive-verbatim", &set, nullptr),
              ECUIO_OK);
    char uri[512];
    snprintf(uri, sizeof(uri), "j2534://%s?profile=test-passive-verbatim",
             FAKE_J2534_DLL_PATH);
    ASSERT_NE(fake_page(), nullptr);
    fake_control::reset(fake_page());
    ASSERT_TRUE(fake_control::set(fake_page(), "ECUIO_FAKE_LENIENT_READ", "1"));

    const auto before_create = std::chrono::steady_clock::now();
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);

    StreamCapture cap;
    EXPECT_EQ(ecuio_register_frame_callback(session, capture_cb, &cap),
              ECUIO_OK);

    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    const fn_inject_frame inject = page_inject;

    const unsigned char f0[8] = {0x02, 0x01, 0x00, 0, 0, 0, 0, 0};
    const unsigned char f1[8] = {0x62, 0xF1, 0x90, 0x2A, 0, 0, 0, 0};
    const unsigned char f2[8] = {0xDE, 0xAD, 0xBE, 0xEF, 1, 2, 3, 4};

    inject(f0, 8, 4000000000ul, 0, 1);
    inject(f1, 8, 4000001000ul, 1, 1);
    inject(f2, 8, 4000002000ul, 0, 1);

    for (int i = 0; i < 200 && cap.count.load() < 3; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_EQ(cap.count.load(), 3);

    ASSERT_EQ(memcmp(cap.payloads[0], f0, 8), 0);
    ASSERT_EQ(memcmp(cap.payloads[1], f1, 8), 0);
    ASSERT_EQ(memcmp(cap.payloads[2], f2, 8), 0);

    EXPECT_EQ(cap.frame_flags[0], ECUIO_FRAME_FLAG_REASSEMBLED);
    EXPECT_EQ(cap.frame_flags[1],
              ECUIO_FRAME_FLAG_EXTENDED | ECUIO_FRAME_FLAG_REASSEMBLED);
    EXPECT_EQ(cap.frame_flags[2], ECUIO_FRAME_FLAG_REASSEMBLED);

    EXPECT_EQ(cap.arbitration_ids[0], 0u);
    EXPECT_EQ(cap.arbitration_ids[1], 0u);
    EXPECT_EQ(cap.arbitration_ids[2], 0u);
    EXPECT_EQ(static_cast<unsigned>(cap.payload_lens[0]), 8u);

    const uint64_t since_create = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - before_create).count());
    EXPECT_LE(cap.timestamps[0], since_create);
    EXPECT_EQ(cap.timestamps[1] - cap.timestamps[0], uint64_t{1000});
    EXPECT_EQ(cap.timestamps[2] - cap.timestamps[1], uint64_t{1000});

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
    fake_control::reset(fake_page());
}

TEST(J2534StreamTest, StartIsIdempotent)
{
    char uri[512];
    snprintf(uri, sizeof(uri), "j2534://%s?profile=raw",
             FAKE_J2534_DLL_PATH);

    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);

    EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);
    EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

} // namespace

#endif
