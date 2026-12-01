// File/layer: tests/test_elm327_session_uri.cpp | GTest, HARNESS tier,
//             headless CI job (every platform)
// Testing: HARNESS: Elm327SessionTest, Elm327LogTest (test_elm327)

#include "test_elm327_support.h"

/* The refusals' words: what was wrong and what's wanted */
TEST_F(Elm327SessionTest, RefusalsNameTheirCause)
{
    struct Case {
        std::string uri;
        ecuio_status_t status;
        std::string detail;
    };
    const std::vector<Case> cases = {
        {"elm327://", ECUIO_ERR_BAD_URI,
         std::string("elm327:// needs a port: ") + elm327_port_name_example() +
             ", or " + elm327_tcp_example()},
        {"elm327://obdx.local:23", ECUIO_ERR_BAD_URI,
         std::string("the port must be ") + elm327_port_name_example() +
             ", or " + elm327_tcp_example()},
        {"elm327://192.168.0.10:35000?serial=38400", ECUIO_ERR_BAD_URI,
         "?serial= is a serial port's rate, and 192.168.0.10:35000 is a TCP "
         "address, which has none"},
        {uri("?baud=125000"), ECUIO_ERR_BAD_URI,
         "?baud= needs 500000 or 250000, not '125000'"},
        {uri("?serial=9"), ECUIO_ERR_BAD_URI,
         "?serial= needs a serial rate from 300 to 4000000, not '9'"},
        {uri("?flags=0"), ECUIO_ERR_BAD_URI,
         "elm327:// takes no query key 'flags', only baud, serial, filter, "
         "txid, poll, probe, identify, diagnose, pack, scan, gap, profile, "
         "did, session, keepalive_ms and packframes"},
        {uri("?gap=1001"), ECUIO_ERR_BAD_URI,
         "?gap= needs a time in ms from 0 to 1000, not '1001'"},
        {uri("?packframes=0"), ECUIO_ERR_BAD_URI,
         "?packframes= needs a frame count from 1 to 15, not '0'"},
        {uri("?pack=0&packframes=1"), ECUIO_ERR_BAD_URI,
         "?packframes= sizes Service 01 packs: it can't go with ?pack=0"},
        {uri("?probe=0&packframes=2"), ECUIO_ERR_BAD_URI,
         "?packframes= sizes Service 01 packs: it can't go with ?probe=0"},
        {uri("?poll=0x0C&packframes=1"), ECUIO_ERR_BAD_URI,
         "?packframes= sizes Service 01 packs: it can't go with ?poll="},
        {uri("?profile=uds-generic&did=7E8:1E1C&did=18DAF110:1E1C"),
         ECUIO_ERR_BAD_URI,
         "the channels mix 11-bit and 29-bit IDs, which one connection "
         "can't carry"},
        {uri("?profile=mock"), ECUIO_ERR_NOT_IMPLEMENTED,
         "elm327:// listens on its channels' IDs, and this session has "
         "none: add ?filter=, or use a profile that declares a channel"},
    };
    for (const Case& c : cases) {
        ecuio_session_t* s = nullptr;
        EXPECT_EQ(ecuio_session_create(c.uri.c_str(), &s), c.status) << c.uri;
        EXPECT_EQ(std::string(ecuio_last_error_detail()), c.detail) << c.uri;
        ecuio_session_destroy(s);
    }
}

/* A contract command answered wrongly refuses the connect, naming the
 * command and its answer (VENDOR_REFUSED); so does a reset that isn't an
 * ELM327's, after a second try */
TEST_F(Elm327SessionTest, AWrongSetupAnswerRefusesTheConnect)
{
    set_knobs([](fake_elm327::knobs& k) { k.refuse = "ATH1"; });
    ecuio_session_t* s = nullptr;
    EXPECT_EQ(ecuio_session_create(uri().c_str(), &s),
              ECUIO_ERR_VENDOR_REFUSED);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              std::string("the adapter on ") + kPort +
                  " answered ATH1 with '?', not OK");
    EXPECT_EQ(fake_count("ATS0"), 1u);
    EXPECT_EQ(fake_count("ATD0"), 0u) << "nothing after the refusal";

    fake_elm327::with([](fake_elm327::adapter& a) {
        a.clear();
        a.k.version = "OBDII to RS232 Interpreter";
    });
    EXPECT_EQ(ecuio_session_create(uri().c_str(), &s),
              ECUIO_ERR_VENDOR_REFUSED);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              std::string("the adapter on ") + kPort +
                  " answered ATZ with 'OBDII to RS232 Interpreter', not an "
                  "ELM327 version");
    EXPECT_EQ(fake_count("ATZ"), 2u);
    EXPECT_EQ(s, nullptr);

    /* A reset answered OK, then AT I with no version */
    fake_elm327::with([](fake_elm327::adapter& a) {
        a.clear();
        a.k.reset_ok = true;
        a.k.version = "OBDII to RS232 Interpreter";
    });
    EXPECT_EQ(ecuio_session_create(uri().c_str(), &s),
              ECUIO_ERR_VENDOR_REFUSED);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              std::string("the adapter on ") + kPort +
                  " answered ATI with 'OBDII to RS232 Interpreter', not an "
                  "ELM327 version");
    EXPECT_EQ(fake_count("ATZ"), 1u);
    EXPECT_EQ(fake_count("ATE0"), 0u) << "nothing after the refusal";
    EXPECT_EQ(s, nullptr);
}

/* ---- The wire log (core/src/elm327_log.h) ---------------------------- */

/* Without frame logging: the header, the setup and the readings, each
 * command with what came back and its prompt; the requests stay out */
TEST_F(Elm327SessionTest, TheWireLogHoldsTheSetupAndTheReadings)
{
    const EnvSet off("ECUIO_SUR_LOG_FRAMES", nullptr);
    const LogDir logs("setup");
    {
        Session s;
        ASSERT_EQ(s.create(uri("?poll=0x0C")), ECUIO_OK);
        s.start();
        ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 3; }, 3000));
    }
    const std::string log = logs.only_log();
    EXPECT_TRUE(in_order(
        log, {"] Havne ELM327 wire log (ADR-0026), core ",
              std::string("] uri ") + uri("?poll=0x0C"),
              std::string("] ") + kPort +
                  " at 38400 bit/s; CAN at 500000 bit/s, protocol 6; the setup",
              "] > ATZ", "] < ELM327 v1.4b", "] prompt ", " ms after ATZ",
              "] > ATE0", "] < OK", "] > ATST19", "] > ATI", "] > STI",
              "] < STN2255 v9.9.9", "] > STVR", "] < 13.80", "] > ATPPS",
              "] the session closes", std::string("] ") + kPort + " closed"}));
    EXPECT_EQ(log.find("] > 010C"), std::string::npos) << log;
    /* the probe's reply is the setup's, written as the setup's are */
    const size_t probe = log.find("] emissions probe: 1 functional 01 00 in ");
    ASSERT_NE(probe, std::string::npos) << log;
    EXPECT_NE(log.find("ms, answered by 7E8", probe), std::string::npos);
    EXPECT_EQ(log.find("] < 7E8", probe), std::string::npos) << log;
}

/* The names the log keeps, and how it shows a byte that isn't text */
TEST(Elm327LogTest, KeptNamesAndTextHaveTheirShape)
{
    EXPECT_TRUE(elm327_log_kept_name("ecuio-elm327.20261027-172533-123.log"));
    EXPECT_TRUE(elm327_log_kept_name("ecuio-elm327.20261027-172533-123-2.log"));
    EXPECT_TRUE(elm327_log_kept_name("ecuio-elm327.20261027-172533-123-9.log"));
    for (const char* other : {"ecuio-elm327.log", "ecuio-elm327.notes.log",
                              "ecuio-elm327.20261027-172533-123-1.log",
                              "ecuio-elm327.20261027-172533-123-10.log",
                              "ecuio-elm327.2026102-172533-123.log",
                              "ecuio-elm327.20261027-172533-123.log.bak",
                              "ecuio-surrogate.20261027-172533-123.log"}) {
        EXPECT_FALSE(elm327_log_kept_name(other)) << other;
    }

    char out[32];
    elm327_log_text("AB\x01\\>\x8F", 6, out, sizeof(out));
    EXPECT_STREQ(out, "AB\\x01\\x5C>\\x8F");
    elm327_log_text("ABCDEF", 6, out, 4);
    EXPECT_STREQ(out, "ABC") << "cut to fit, terminated";
    elm327_log_text("A\x01", 2, out, 5);
    EXPECT_STREQ(out, "A") << "an escape is never cut part way";
}
