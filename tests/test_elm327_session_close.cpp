// File/layer: tests/test_elm327_session_close.cpp | GTest, HARNESS tier,
//             headless CI job (every platform)
// Testing: HARNESS: Elm327SessionTest (test_elm327)

#include "test_elm327_support.h"

namespace {

/* Each session-control command the adapter saw, with the header (the
 * last AT SH) it went out under */
struct SessionCommand {
    std::string command;
    std::string header;
};

/* What a loaded machine may add to a close's bound */
constexpr long long kCloseMarginMs = 3000;

uint32_t interrupts()
{
    return on_fake<uint32_t>(
        [](fake_elm327::adapter& a) { return a.interrupts; });
}

long long close_ms(Session& s);

/* The close comes just after a request whose reply takes delay_ms, input
 * stopping a reply as the adapter's does. more, if given, changes knobs in
 * the same lock: a request counted before it can't take them */
void close_mid_reply(Session& s, uint32_t delay_ms, long long* ms = nullptr,
                     void (*more)(fake_elm327::knobs&) = nullptr)
{
    uint32_t asked = 0;
    fake_elm327::with([&](fake_elm327::adapter& a) {
        a.k.input_stops = true;
        a.k.reply_delay_ms = delay_ms;
        if (more != nullptr) {
            more(a.k);
        }
        asked = a.requests;
    });
    ASSERT_TRUE(wait_for(
        [&] {
            return on_fake<uint32_t>([](fake_elm327::adapter& a) {
                       return a.requests;
                   }) > asked;
        },
        10000));
    const long long took = close_ms(s);
    if (ms != nullptr) {
        *ms = took;
    }
}

long long close_ms(Session& s)
{
    const auto t0 = std::chrono::steady_clock::now();
    EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - t0)
        .count();
}

} // namespace

/* A close while a reply is under way waits for its prompt before 10 01:
 * a byte typed into the reply would stop it, and the 10 01 with it
 * (docs/bench-sessions/2026-11-11-ext-session-car.md). A reply of 600 ms
 * is longer than any wait counted from the close's start would give it;
 * one still running at its wait (ELM327_LEAVE_MS from its send, 1500 ms)
 * is stopped with a space, which the adapter answers STOPPED. Either way
 * the module answers 50 01 and leaves the session */
TEST_F(Elm327SessionTest, TheCloseWaitsForOrStopsTheReplyUnderWayBefore1001)
{
    struct Row {
        uint32_t delay_ms;
        uint32_t interrupts;
        std::vector<std::string> said;
    };
    const Row rows[] = {
        {600,
         0,
         {"the close waits for ", "'s prompt",
          "the close returns 7E8 to the default session",
          "7E8 is back in the default session (50 01)"}},
        {1500,
         1,
         {"the close stops ", "'s reply with a space",
          "the close returns 7E8 to the default session"}},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.delay_ms);
        fake_elm327::installed fresh;
        SessionsReset reset;
        LogDir logs(r.interrupts == 0 ? "close-waits" : "close-stops");
        Session s;
        ASSERT_NO_FATAL_FAILURE(entered(s));
        ASSERT_NO_FATAL_FAILURE(close_mid_reply(s, r.delay_ms));
        EXPECT_EQ(interrupts(), r.interrupts) << "spaces typed into the reply";
        const std::vector<std::string> sent = fake_commands();
        ASSERT_FALSE(sent.empty());
        EXPECT_EQ(sent.back(), "1001");
        EXPECT_EQ(fake_count("1001"), 1u);
        EXPECT_FALSE(fake_ecu::in_extended(0x7E8)) << "left at the close";
        EXPECT_TRUE(in_order(logs.only_log(), r.said));
    }
}

/* An adapter printing 7F 22 78 every 50 ms holds no read at the close
 * past its wait: the close ends within ELM327_CLOSE_MS (2 s), not at the
 * answer 4 s on */
TEST_F(Elm327SessionTest, AChattyReplyCantStretchTheClose)
{
    SessionsReset reset;
    Session s;
    ASSERT_NO_FATAL_FAILURE(entered(s));
    long long ms = 0;
    ASSERT_NO_FATAL_FAILURE(
        close_mid_reply(s, 4000, &ms, [](fake_elm327::knobs& k) {
            k.pending = true;
            k.pending_count = 80;
            k.pending_gap_ms = 50;
        }));
    EXPECT_LT(ms, 2000 + kCloseMarginMs) << "the lines kept the close waiting";
    EXPECT_EQ(fake_commands().back(), "1001");
}

/* 10 01 answered STOPPED is sent once more, and the second leaves the
 * session */
TEST_F(Elm327SessionTest, A1001AnsweredStoppedIsSentOnceMore)
{
    SessionsReset reset;
    Session s;
    ASSERT_NO_FATAL_FAILURE(entered(s));
    set_knobs([](fake_elm327::knobs& k) { k.stopped_once = "1001"; });
    (void)close_ms(s);
    EXPECT_EQ(fake_count("1001"), 2u);
    EXPECT_FALSE(fake_ecu::in_extended(0x7E8)) << "left at the close";
}

/* An adapter that stops answering holds the close no longer than
 * ELM327_CLOSE_MS (2 s), and one whose port fails closes at once */
TEST_F(Elm327SessionTest, ACloseOnASilentOrDeadAdapterEndsWithinItsWaits)
{
    SessionsReset reset;
    {
        Session s;
        ASSERT_NO_FATAL_FAILURE(entered(s));
        set_knobs([](fake_elm327::knobs& k) { k.silent = true; });
        EXPECT_LT(close_ms(s), 2000 + kCloseMarginMs)
            << "a silent adapter held the close";
    }
    set_knobs([](fake_elm327::knobs& k) { k.silent = false; });
    {
        Session s;
        ASSERT_NO_FATAL_FAILURE(entered(s));
        set_knobs([](fake_elm327::knobs& k) { k.dropped = true; });
        EXPECT_LT(close_ms(s), kCloseMarginMs) << "a dead port held the close";
    }
}

/* ?session= and ?keepalive_ms= are refused where the engine can't use
 * them, each with its reason */
TEST_F(Elm327SessionTest, TheSessionKeysAreRefusedWhereTheyCannotApply)
{
    struct Case {
        const char* query;
        const char* detail;
    };
    const Case cases[] = {
        {"?profile=obd2&session=03",
         "?session=03 belongs to profile=uds-generic, the profile that reads "
         "DIDs"},
        {"?profile=uds-generic&did=1E1C&keepalive_ms=1000",
         "?keepalive_ms= keeps the extended session alive: it needs "
         "?session=03 or a module whose signals declare it"},
        {"?profile=uds-generic&did=1E1C&session=02",
         "?session= needs 01 (the default session) or 03 (the extended one), "
         "not '02'"},
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.query);
        Session s;
        EXPECT_EQ(s.create(uri(c.query)), ECUIO_ERR_BAD_URI);
        EXPECT_STREQ(ecuio_last_error_detail(), c.detail);
    }
}

/* 29-bit channels: protocol 7, the priority and header in two commands,
 * the 29-bit receive filter, and frames flagged EXTENDED */
TEST_F(Elm327SessionTest, TwentyNineBitChannelsUseTheirOwnProtocol)
{
    Session s;
    ASSERT_EQ(s.create(uri("?filter=0x18DAF110&txid=0x18DA10F1&poll=0x0C")),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const std::vector<std::string> setup = fake_commands();
    for (const char* cmd : {"ATSP7", "ATCP18", "ATSHDA10F1", "ATCRA18DAF110"}) {
        EXPECT_NE(std::find(setup.begin(), setup.end(), cmd), setup.end())
            << cmd;
    }
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 3000));
    Capture::Frame f{};
    ASSERT_TRUE(s.cap.find("41 0C", &f));
    EXPECT_EQ(f.id, 0x18DAF110u);
    EXPECT_EQ(f.flags, uint32_t{ECUIO_FRAME_FLAG_EXTENDED |
                                ECUIO_FRAME_FLAG_REASSEMBLED});
}

/* ?baud=250000 picks protocol 8, and the session info says so */
TEST_F(Elm327SessionTest, TheCanRatePicksTheProtocol)
{
    Session s;
    ASSERT_EQ(s.create(uri("?baud=250000&poll=0x0C")), ECUIO_OK);
    EXPECT_EQ(fake_count("ATSP8"), 1u);
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
    EXPECT_EQ(info.baud, 250000u);
}

/* raw has the engine ECU's channel (ADR-0013's appendix), so ?poll=
 * asks it; a lone ?poll= sends nothing else, and with no def to size the
 * reply, no count digit */
TEST_F(Elm327SessionTest, RawWithPollAsksTheEngineEcu)
{
    Session s;
    ASSERT_EQ(s.create(uri("?profile=raw&poll=0x0C")), ECUIO_OK)
        << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 3; }, 3000));
    /* All under one lock: the worker keeps polling between two reads */
    const std::vector<uint32_t> counts =
        on_fake<std::vector<uint32_t>>([](fake_elm327::adapter& a) {
            return std::vector<uint32_t>{a.count("010C"), a.requests,
                                         a.count("010C1"), a.count("0100")};
        });
    EXPECT_EQ(counts[3], 1u) << "the start's probe";
    EXPECT_EQ(counts[0] + counts[3], counts[1]) << "only ?poll='s request";
    EXPECT_EQ(counts[2], 0u);
}

namespace {

/* A set reading PID 0x7F (engine run time, 13 data bytes: a First Frame
 * and two Consecutive Frames) from the engine ECU, one def at
 * start_byte, 4 bytes, registered as name */
void register_run_time(const char* name, ecuio_signal_def_t* def,
                       ecuio_signal_set_t* set, uint16_t start_byte)
{
    static const ecuio_channel_decl_t kEngine[] = {{0x7E8u, 0x7E0u, 0, 0, {}}};
    *def = ecuio_signal_def_t{};
    def->id = 1;
    def->message_id = 0x7E8u;
    def->mux_length = 2;
    def->mux_key = 0x417Fu;
    def->kind = ECUIO_VALUE_UINT;
    def->byte_order = ECUIO_BYTE_ORDER_BE;
    def->start_byte = start_byte;
    def->bit_length = 32;
    def->scale = 1.0;
    *set = ecuio_signal_set_t{};
    set->layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set->count = 1;
    set->defs = def;
    set->channel_count = 1;
    set->channels = kEngine;
    ASSERT_EQ(ecuio_profile_register(name, set, nullptr), ECUIO_OK);
}

} // namespace

/* Whether a Service 01 PID takes the count digit, which would end a reply
 * after its First Frame. A def ending past a Single Frame (0x7F's idle
 * time, bytes 7 to 10) says the reply spans frames; one that fits (0x7F's
 * total, bytes 3 to 6) can't, but J1979's 13 bytes for the PID do: neither
 * ever takes the digit. An ECU answering a PID longer than J1979 gives it
 * (0x0C, 2 bytes, here 13) gets the digit once: the adapter stops after
 * the First Frame, and from then on the PID goes without it. Every reply
 * arrives whole */
TEST_F(Elm327SessionTest, APidSaidToSpanFramesGoesWithoutTheCountDigit)
{
    static ecuio_signal_def_t def;
    static ecuio_signal_set_t set;
    struct Row {
        const char* profile; /* registered with the def at start_byte */
        uint16_t start_byte;
        int longer_pid; /* -1 none */
        const char* reply;
        const char* whole; /* the first reply's bytes, or "" */
        uint32_t digits;
    };
    const Row rows[] = {
        {"test-elm-idle-time", 7, -1, "41 7F",
         "41 7F 07 00 00 0E 10 00 00 03 84 00 00 00 00", 0},
        {"test-elm-run-time", 3, -1, "41 7F", "", 0},
        {nullptr, 0, 0x0C, "41 0C", "", 1},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.reply + std::string(" ") + std::to_string(r.start_byte));
        fake_elm327::installed fresh;
        set_knobs([&](fake_elm327::knobs& k) { k.longer_pid = r.longer_pid; });
        std::string query = "?poll=0x0C&identify=0";
        if (r.profile != nullptr) {
            register_run_time(r.profile, &def, &set, r.start_byte);
            query =
                std::string("?profile=") + r.profile + "&probe=0&identify=0";
        }
        Session s;
        ASSERT_EQ(s.create(uri(query)), ECUIO_OK) << ecuio_last_error_detail();
        s.start();
        ASSERT_TRUE(wait_for([&] { return s.cap.count(r.reply) >= 2; }, 3000));
        Capture::Frame f{};
        ASSERT_TRUE(s.cap.find(r.reply, &f));
        EXPECT_EQ(f.data.size(), 15u);
        if (*r.whole != 0) {
            EXPECT_EQ(hex_of(f.data.data(), f.data.size()), r.whole);
        }
        const std::string pid = r.reply[3] == '7' ? "017F" : "010C";
        const std::vector<uint32_t> counts =
            on_fake<std::vector<uint32_t>>([&](fake_elm327::adapter& a) {
                return std::vector<uint32_t>{a.count((pid + "1").c_str()),
                                             a.count(pid.c_str())};
            });
        EXPECT_EQ(counts[0], r.digits) << "the digit, the first request's";
        EXPECT_GE(counts[1] - counts[0], 2u) << "then none";
    }
}

/* The waits as shipped; the cases below shorten them */
TEST_F(Elm327SessionTest, TheWorkersWaitsAreFiveSeconds)
{
    uint32_t prompt = 0;
    uint32_t check = 0;
    ecuio_elm327_get_timeouts_ms(&prompt, &check);
    EXPECT_EQ(prompt, 5000u);
    EXPECT_EQ(check, 5000u);
    {
        ShortTimeouts timeouts(2000, 1500);
        ecuio_elm327_get_timeouts_ms(&prompt, &check);
        EXPECT_EQ(prompt, 2000u);
        EXPECT_EQ(check, 1500u);
    }
    ecuio_elm327_get_timeouts_ms(&prompt, &check);
    EXPECT_EQ(prompt, 5000u);
    EXPECT_EQ(check, 5000u);
}
