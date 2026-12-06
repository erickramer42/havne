// File/layer: tests/test_conversation_session.cpp | test, C++17, Qt-free
// Testing: UNIT: ConversationSessionTest (test_core)
//
// A plugin's module bound to its session behind the test door
// (conversation_bind.h, request_conversation.h, consent_gate.h): what the
// door shut leaves, start's refusals of a module, the unlock end to end
// through the worker's half to a simulated gateway, the module behind it
// read once the gateway is unlocked, and the store's mark before the seed
// and settle after.

#include "case_rows.h"
#include "conversation_session_support.h"
#include "core_test_support.h"
#include "sim_gateway_support.h"

#include "../core/src/security_store_owner.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

using conversation_session::Bench;
using conversation_session::Bound;
using conversation_session::DoorOpen;
using conversation_session::GuestShape;
using conversation_session::made;
using conversation_session::make_session;

namespace {

const engine_talk_test::Bytes kSeed01 = {0x27, 0x01};

/* A path for a store of the case's own, gone before and after */
struct TempStore {
    std::string path;
    explicit TempStore(const char* name)
        : path(testing::TempDir() + std::string(name))
    {
        std::remove(path.c_str());
    }
    ~TempStore() { std::remove(path.c_str()); }
};

ecuio_security::store_entry entry_on_disk(const std::string& path)
{
    ecuio_security::store s;
    std::string why;
    EXPECT_EQ(ecuio_security::store_load(path, &s, &why),
              ecuio_security::store_io::ok)
        << why;
    ecuio_security::store_entry e;
    for (const ecuio_security::store_entry& x : s.entries) {
        e = x;
    }
    return e;
}

/* The file's text as it is now ("" for none) */
std::string text_of(const std::string& path)
{
    std::string out;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
        char b[4096];
        size_t n = 0;
        while ((n = std::fread(b, 1, sizeof b, f)) > 0) {
            out.append(b, n);
        }
        std::fclose(f);
    }
    return out;
}

/* A plugin bound to the gateway at 6F8, level 01 at the sim's 4 bytes,
 * reading the module behind it at 7E9 */
conversation_test::Made gateway_made(const GuestShape& shape = {})
{
    conversation_test::Made m = made(shape);
    m.ecus = R"([{"id": "gw", "rx": "6F8", "tx": "6F0"}, )"
             R"({"id": "bcm", "rx": "7E9"}])";
    m.group.ecus = R"(["gw"])";
    m.group.security =
        R"([{"ecu": "gw", "level": "01", "seed_bytes": 4, "key_bytes": 4, )"
        R"("delay_ms": 1000, "key_window_ms": 1000}])";
    m.data = R"({"havne_signals": 1, "signals": [{"key": "g", "name": "G", )"
             R"("ecu": "gw", "read": {"service": "22", "number": "F40D"}, )"
             R"("field": {"byte": 0}}, {"key": "d", "name": "D", "ecu": )"
             R"("bcm", "read": {"service": "22", "number": "D100"}, )"
             R"("field": {"byte": 0}}]})";
    return m;
}

const engine_talk_test::Bytes kD100Read = {0x62, 0xD1, 0x00, 0x82};

/* The worker's half on an engine of its own, a channel for each of the
 * session's modules, the module behind the gateway with its read, each
 * request asked of the simulated gateway's sim at the bench's time. The
 * module is asked first in a pass, and only while serve_module; late
 * takes its answer after the pass's last step. */
struct GatewayBench {
    sim_gateway_test::Sim sim;
    explicit GatewayBench(const std::string& sa = "sa=key")
        : sim("mock://gw?modules=2&gateway=6F0:6F8&behind=7E9&"
              "route=reads:gated&" +
              sa)
    {}
    ecuio_session_t* s = nullptr;
    std::unique_ptr<ecuio_request_engine> e =
        std::make_unique<ecuio_request_engine>();
    uint32_t gw = 0;
    uint32_t module = 0;
    bool serve_module = true;
    bool late = false;
    engine_talk_test::Bytes held;
    std::vector<std::vector<engine_talk_test::Bytes>> sent;
    std::vector<engine_talk_test::Bytes> answers; /* the module's */

    uint32_t channel_of(uint32_t rx) const
    {
        for (uint32_t c = 0; c < s->module_rx.size(); ++c) {
            if (s->module_rx[c] == rx) {
                return c;
            }
        }
        ADD_FAILURE() << std::hex << rx << " is no module";
        return 0;
    }

    void start(ecuio_session_t* session)
    {
        s = session;
        gw = channel_of(0x6F8);
        module = channel_of(0x7E9);
        const auto n = static_cast<uint32_t>(s->module_rx.size());
        sent.resize(n);
        ASSERT_TRUE(ecuio_engine_init(e.get(), n));
        e->pdu_max = ECUIO_ENGINE_PDU_MAX;
        e->probe = true;
        const uint8_t read[3] = {0x22, 0xD1, 0x00};
        ASSERT_EQ(ecuio_engine_add(e.get(), module, read, 3),
                  ecuio_engine_add_result::added);
        ecuio_conversations_start(s, e.get(), sim.now);
    }

    void ask(uint32_t c)
    {
        const int32_t r = ecuio_engine_due(e.get(), c, sim.now);
        if (r == ECUIO_ENGINE_NONE) {
            return;
        }
        const engine_talk_test::Bytes q = engine_talk_test::wire(e.get(), c, r);
        ecuio_engine_sent(e.get(), c, r, true, sim.now);
        sent[c].push_back(q);
        const engine_talk_test::Bytes a = sim.one(s->module_tx[c], q);
        if (a.empty()) {
            sim.now += ECUIO_ENGINE_WAIT_US;
            (void)ecuio_engine_expire(e.get(), c, sim.now);
            return;
        }
        sim.now += 4 * engine_talk_test::kMs;
        if (c == module && late) {
            held = a;
            return;
        }
        take(c, a);
    }

    void take(uint32_t c, const engine_talk_test::Bytes& a)
    {
        (void)ecuio_engine_on_frame(e.get(), c, a.data(),
                                    static_cast<uint16_t>(a.size()), sim.now,
                                    nullptr);
        ecuio_conversations_frame(s, e.get(), c, a.data(),
                                  static_cast<uint32_t>(a.size()));
        if (c == module) {
            answers.push_back(a);
        }
    }

    void pass()
    {
        ecuio_step_conversations(s, e.get(), sim.now);
        if (serve_module) {
            ask(module);
        }
        for (uint32_t c = 0; c < sent.size(); ++c) {
            if (c != module) {
                ask(c);
            }
        }
        sim.now += ECUIO_ENGINE_GAP_US;
        ecuio_step_conversations(s, e.get(), sim.now);
        if (!held.empty()) {
            take(module, held);
            held.clear();
        }
    }

    void passes(int n)
    {
        for (int i = 0; i < n; ++i) {
            pass();
        }
    }

    ecuio_conversation_report report(uint32_t* generation = nullptr) const
    {
        ecuio_conversation_report r;
        uint32_t g = 0;
        EXPECT_TRUE(ecuio_conversation_report_of(s, gw, &r, &g));
        if (generation != nullptr) {
            *generation = g;
        }
        return r;
    }

    /* words given in turn, each key refused, the last with last_nrc; a
     * word given inside each delay is refused unsent */
    void refused_words(uint32_t words, uint8_t last_nrc)
    {
        const ecuio_security::level_state& level =
            ecuio_bound_channel_of(s, gw)->conversation.access.levels[0];
        for (uint32_t w = 1; w <= words; ++w) {
            SCOPED_TRACE(w);
            while (sim.now < level.wait_until_us) {
                pass();
            }
            const uint32_t before = report().words_ended;
            ASSERT_EQ(ecuio_conversation_give_word(s, gw, 0x01, 7, 1),
                      ECUIO_OK);
            for (int i = 0; i < 60 && report().words_ended == before; ++i) {
                pass();
            }
            EXPECT_EQ(report().unlock, ecuio_unlock_state::failed);
            EXPECT_EQ(report().nrc, w == words ? last_nrc : 0x35);
            EXPECT_EQ(level.failed, w);
            ASSERT_EQ(ecuio_conversation_give_word(s, gw, 0x01, 7, 1),
                      ECUIO_OK);
            pass();
            EXPECT_EQ(report().unlock, ecuio_unlock_state::delayed);
            EXPECT_GT(report().left_us, 0);
        }
        EXPECT_EQ(engine_talk_test::count_of(sent[gw], kSeed01), words);
    }
};

CASE_ROWS(mark_goes, case_rows::None);

CASE_ROW(mark_goes, the_door_shut_binds_nothing_and_says_why, no_fixture)
{
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    EXPECT_EQ(b.session->talk, nullptr);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "plugin talker's conversation part isn't in use: not "
                 "enabled");
    EXPECT_EQ(ecuio_bound_channel_of(b.session.get(), 0), nullptr);
    EXPECT_EQ(ecuio_conversation_give_word(b.session.get(), 0, 0x01, 1, 1),
              ECUIO_ERR_INVALID_ARGUMENT);

    DoorOpen open;
    Bound mock;
    ASSERT_NO_FATAL_FAILURE(make_session(&mock, made(), "mock://x"));
    ASSERT_EQ(ecuio_conversation_bind(mock.session.get()), ECUIO_OK);
    EXPECT_EQ(mock.session->talk, nullptr);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "plugin talker's conversation part isn't in use: the "
                 "simulated source asks nothing");
}

CASE_ROWS(mark_goes2, DoorOpen);

CASE_ROW(mark_goes2, start_refuses_a_module_it_cant_run, fixture)
{
    struct Row {
        GuestShape shape;
        const char* words;
    };
    GuestShape abi2;
    abi2.abi = 2;
    GuestShape outside;
    outside.buffer_inside = false;
    const Row rows[] = {
        {abi2, "plugin talker's module answers no guest ABI this core "
               "speaks (ecuio_abi() must answer 1)"},
        {outside, "plugin talker's module names an exchange buffer that "
                  "doesn't lie inside its memory"},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.words);
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, made(row.shape)));
        EXPECT_EQ(ecuio_conversation_bind(b.session.get()),
                  ECUIO_ERR_LOAD_FAILED);
        EXPECT_STREQ(ecuio_last_error_detail(), row.words);
        EXPECT_EQ(b.session->talk, nullptr);
    }
}

/* Bound to a simulated gateway, the module behind it on 7E1/7E9:
 * begin's 3 enters the gateway's session through the engine's own step,
 * the word unlocks the gateway with the plugin's key, and the module's
 * read refused 33 is asked once more and read: dropped before the unlock
 * and brought back by it, or sent before the unlock and refused after it.
 * A refused key brings nothing back and no seed reaches the gateway
 * inside either delay */
TEST(ConversationSessionTest, AGatewaysUnlockBringsBackTheModuleBehindIt)
{
    struct Row {
        const char* name;
        bool in_flight;
        const char* sa;
        uint8_t flip;
        uint32_t refused; /* words, each key refused */
        uint8_t last_nrc;
        bool outlasts; /* the machine's delay covers the gateway's */
    };
    const Row rows[] = {
        {"refused before the unlock", false, "sa=key", 0, 0, 0, false},
        {"refused after the unlock it went before", true, "sa=key", 0, 0, 0,
         false},
        {"a wrong key", false, "sa=key", 0x01, 1, 0x35, false},
        {"three wrong keys", false, "sa=key&sa_delay=200", 0x01, 3, 0x36, true},
        {"never", false, "sa=never", 0, 3, 0x36, false},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        DoorOpen open;
        Bound b;
        GuestShape shape;
        shape.flip = row.flip;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, gateway_made(shape)));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK)
            << ecuio_last_error_detail();
        GatewayBench bench(row.sa);
        bench.serve_module = !row.in_flight;
        bench.late = row.in_flight;
        ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
        bench.passes(8);
        ASSERT_EQ(bench.e->chans[bench.gw].session_step,
                  ECUIO_SESSION_STATE_ENTERED);
        EXPECT_EQ(bench.report().state, ecuio_conversation_state::talking);
        const ecuio_request& read = bench.e->requests[0];
        if (!row.in_flight) {
            ASSERT_EQ(read.dropped, ECUIO_DROP_ACCESS);
            EXPECT_EQ(read.nrc, 0x33);
        }
        if (row.refused > 0) {
            bench.refused_words(row.refused, row.last_nrc);
            ecuio_sim_gateway_t v{};
            ASSERT_EQ(ecuio_sim_get_gateway(bench.sim.sim, &v), ECUIO_OK);
            EXPECT_EQ(v.too_early, 0u);
            EXPECT_EQ(v.wrong_keys, row.refused);
            EXPECT_EQ(v.lockouts, row.last_nrc == 0x36 ? 1u : 0u);
            if (row.outlasts) {
                EXPECT_GE(ecuio_bound_channel_of(b.session.get(), bench.gw)
                              ->conversation.access.levels[0]
                              .wait_until_us,
                          v.delayed_until_us);
            }
            EXPECT_EQ(read.dropped, ECUIO_DROP_ACCESS);
            EXPECT_EQ(engine_talk_test::count_of(bench.answers, kD100Read), 0u);
            continue;
        }

        uint32_t generation = 0;
        const uint32_t before = bench.report(&generation).words_ended;
        const uint32_t support = bench.e->chans[bench.module].generation;
        ASSERT_EQ(
            ecuio_conversation_give_word(b.session.get(), bench.gw, 0x01, 7, 1),
            ECUIO_OK);
        for (int i = 0; i < 60 && bench.report().words_ended == before; ++i) {
            if (bench.report().unlock == ecuio_unlock_state::key_offered) {
                bench.serve_module = true;
            }
            bench.pass();
        }
        uint32_t after = 0;
        const ecuio_conversation_report r = bench.report(&after);
        EXPECT_EQ(r.unlock, ecuio_unlock_state::unlocked);
        EXPECT_EQ(r.level, 0x01);
        EXPECT_GT(after, generation);
        EXPECT_EQ(engine_talk_test::count_of(bench.sent[bench.gw], kSeed01),
                  1u);
        EXPECT_EQ(read.dropped, 0) << "asked once more";
        if (!row.in_flight) {
            EXPECT_GT(bench.e->chans[bench.module].generation, support);
        }
        bench.passes(6);
        EXPECT_EQ(engine_talk_test::count_of(bench.answers, {0x7F, 0x22, 0x33}),
                  1u);
        EXPECT_EQ(engine_talk_test::count_of(bench.answers, kD100Read), 6u);
        EXPECT_EQ(read.dropped, 0) << "read, not dropped";
    }
}

CASE_ROW(mark_goes2, no_built_in_session_step_runs_on_a_bound_channel, fixture)
{
    GuestShape stays;
    stays.begin = 0;
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made(stays)));
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(engine_talk_test::engine(bench.e.get()));
    ASSERT_TRUE(
        ecuio_engine_session(bench.e.get(), 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    bench.s = b.session.get();
    bench.ecu.now = &bench.now;
    ecuio_conversations_start(bench.s, bench.e.get(), bench.now);
    EXPECT_EQ(bench.e->chans[0].session_step, ECUIO_SESSION_STATE_NOT_ASKED);
    bench.passes(6);
    EXPECT_EQ(bench.heard(engine_talk_test::kEnter), 0u);
    EXPECT_EQ(bench.report().state, ecuio_conversation_state::talking);
}

CASE_ROW(mark_goes2, a_module_that_declines_or_faults_leaves_the_uris_session,
         fixture)
{
    for (const uint8_t begin : {uint8_t{0x7F}, uint8_t{5}}) {
        SCOPED_TRACE(int{begin});
        GuestShape shape;
        shape.begin = begin;
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, made(shape)));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
        Bench bench;
        ASSERT_NO_FATAL_FAILURE(engine_talk_test::engine(bench.e.get()));
        ASSERT_TRUE(ecuio_engine_session(bench.e.get(), 0x03,
                                         ECUIO_ENGINE_KEEPALIVE_US));
        bench.s = b.session.get();
        bench.ecu.now = &bench.now;
        ecuio_conversations_start(bench.s, bench.e.get(), bench.now);
        EXPECT_NE(bench.report().state, ecuio_conversation_state::talking);
        EXPECT_EQ(bench.e->chans[0].session_step,
                  ECUIO_SESSION_STATE_ENTERING);
    }
}

CASE_ROW(mark_goes2, a_word_the_module_refuses_unsent_keeps_no_old_nrc, fixture)
{
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
    ecuio_bound_channel& ch = *ecuio_bound_channel_of(b.session.get(), 0);
    ch.conversation.report.state = ecuio_conversation_state::declined;
    ch.conversation.report.nrc = 0x37;
    ASSERT_EQ(ecuio_conversation_give_word(b.session.get(), 0, 0x01, 1, 1),
              ECUIO_OK);
    ecuio_step_conversations(b.session.get(), bench.e.get(), bench.now);
    EXPECT_EQ(ch.conversation.report.unlock, ecuio_unlock_state::refused);
    EXPECT_EQ(ch.conversation.report.nrc, 0);
}

CASE_ROW(mark_goes2, a_word_that_arrives_busy_keeps_the_running_words_level,
         fixture)
{
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
    bench.passes(8);
    ecuio_bound_channel& ch = *ecuio_bound_channel_of(b.session.get(), 0);
    ASSERT_EQ(ch.conversation.report.state, ecuio_conversation_state::talking);
    ch.conversation.word = true;
    ch.word_taken = 0x01;
    ASSERT_EQ(ecuio_conversation_give_word(b.session.get(), 0, 0x03, 1, 1),
              ECUIO_OK);
    ecuio_step_conversations(b.session.get(), bench.e.get(), bench.now);
    EXPECT_EQ(ch.word_taken, 0x01);
}

CASE_ROW(mark_goes2, the_mark_goes_before_the_seed_and_the_writer_settles, open)
{
    TempStore file("conversation_session_store.json");
    GuestShape wrong;
    wrong.flip = 0x01;
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made(wrong)));
    std::string why;
    ASSERT_EQ(ecuio_security::store_open(file.path,
                                         &b.session->conversation_store, &why),
              ecuio_security::store_io::ok)
        << why;
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK)
        << ecuio_last_error_detail();
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
    bench.passes(8);
    EXPECT_EQ(bench.sent.front(), engine_talk_test::kEnter);
    const uint32_t before = bench.report().words_ended;
    ASSERT_EQ(ecuio_conversation_give_word(b.session.get(), 0, 0x01,
                                           0x0123456789ABCDEFull, 1795132800),
              ECUIO_OK);
    EXPECT_EQ(bench.heard(kSeed01), 0u);
    /* the text, since a load counts a mark it finds as one failure */
    const std::string marked_text = text_of(file.path);
    for (const char* part : {"\"vehicle\": \"0123456789ABCDEF\"",
                             "\"rx\": \"7E8\"", "\"level\": 1,"}) {
        EXPECT_NE(marked_text.find(part), std::string::npos) << marked_text;
    }
    EXPECT_NE(marked_text.find("\"pending_utc\": 1795132800"),
              std::string::npos)
        << marked_text;

    bench.until_word_ended(before);
    ASSERT_EQ(bench.report().unlock, ecuio_unlock_state::failed);
    EXPECT_EQ(bench.heard(kSeed01), 1u);
    bool settled = false;
    for (int i = 0; i < 200 && !settled; ++i) {
        /* "" is an open that failed during the writer's replace (Windows) */
        const std::string now = text_of(file.path);
        settled = !now.empty() && now != marked_text;
        if (!settled) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    ASSERT_TRUE(settled) << "the writer saved the settle unasked";
    const ecuio_security::store_entry ended = entry_on_disk(file.path);
    EXPECT_EQ(ended.failed, 1u);
    EXPECT_EQ(ended.pending_utc, 0);
    EXPECT_GT(ended.last_utc, 0);
}

/* Out of memory at each of the bind's allocations: OK or
 * OUT_OF_MEMORY, nothing thrown, and nothing bound on a refusal */
TEST(ConversationSessionTest, OutOfMemoryAnywhereInTheBindIsAnswered)
{
    DoorOpen open;
    unsigned long news = 0;
    {
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
        const unsigned long at = news_on_this_thread();
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
        news = news_on_this_thread() - at;
    }
    ASSERT_GE(news, 2u) << "the binding, its channels";
    unsigned long refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
        ecuio_status_t rc = ECUIO_OK;
        bool threw = false;
        fail_new_on_this_thread(n);
        try {
            rc = ecuio_conversation_bind(b.session.get());
        } catch (...) {
            threw = true;
        }
        fail_new_on_this_thread(0);
        ASSERT_FALSE(threw) << "the bind threw at allocation " << n;
        if (rc == ECUIO_OK) {
            EXPECT_NE(b.session->talk, nullptr) << "at " << n;
        } else {
            ++refused;
            EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
            EXPECT_EQ(b.session->talk, nullptr) << "at " << n;
        }
    }
    EXPECT_GT(refused, 0u);
}

CASE_ROW(mark_goes2, a_channel_matches_by_both_ids, fixture)
{
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
    b.session->module_tx[0] = 0x7E1;
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    EXPECT_EQ(b.session->talk, nullptr);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "plugin talker's conversation part isn't in use: no channel "
                 "of the session is one of its ECUs");
}

CASE_ROW(mark_goes2, no_word_is_given_without_its_mark, fixture)
{
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
    const std::string path =
        testing::TempDir() + std::string("no-such-folder/store.json");
    std::string why;
    ASSERT_EQ(
        ecuio_security::store_open(path, &b.session->conversation_store, &why),
        ecuio_security::store_io::ok)
        << why;
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
    bench.passes(8);
    EXPECT_EQ(
        ecuio_conversation_give_word(b.session.get(), 0, 0x01, 7, 1795132800),
        ECUIO_ERR_LOAD_FAILED);
    EXPECT_STRNE(ecuio_last_error_detail(), "");
    bench.passes(12);
    EXPECT_EQ(bench.heard(kSeed01), 0u);
    EXPECT_EQ(bench.report().unlock, ecuio_unlock_state::none);
}

CASE_ROW(mark_goes, a_mark_saves_the_posted_settles_first, no_fixture)
{
    TempStore file("conversation_session_drain.json");
    ecuio_security::store_ref owner;
    std::string why;
    ASSERT_EQ(ecuio_security::store_open(file.path, &owner, &why),
              ecuio_security::store_io::ok)
        << why;
    ecuio_security::settle_box box;
    ASSERT_EQ(owner->attach(&box, &why), ecuio_security::store_io::ok) << why;
    const ecuio_security::store_key key{0x0123456789ABCDEFull, 0x7E8, 0x01};
    ASSERT_EQ(owner->began(key, 1795132800, nullptr, &why),
              ecuio_security::store_io::ok);
    box.key = key;
    box.failed = true;
    box.delay = true;
    box.utc = 1795132801;
    box.posted.fetch_add(1, std::memory_order_release); /* no wake */
    ASSERT_EQ(owner->began(key, 1795132802, nullptr, &why),
              ecuio_security::store_io::ok);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const std::string text = text_of(file.path);
    EXPECT_NE(text.find("\"failed\": 1,"), std::string::npos) << text;
    EXPECT_NE(text.find("\"pending_utc\": 1795132802"), std::string::npos)
        << text;
    owner->detach(&box);
}

CASE_ROW(mark_goes2, a_call_runs_under_the_manifests_budget, fixture)
{
    GuestShape spins;
    spins.begin_spins = true;
    for (const char* budget : {"1000", "1000000"}) {
        SCOPED_TRACE(budget);
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, made(spins, budget)));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
        Bench bench;
        ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
        bench.passes(2);
        const ecuio_conversation_report r = bench.report();
        if (std::string(budget) == "1000") {
            EXPECT_EQ(r.state, ecuio_conversation_state::faulted);
            EXPECT_EQ(r.fault, ecuio_conversation_fault::budget);
        } else {
            EXPECT_EQ(r.state, ecuio_conversation_state::talking);
        }
    }
}

CASE_ROW(mark_goes2, a_length_past_the_buffer_is_judged_before_any_read,
         fixture)
{
    GuestShape longer;
    longer.long_request = true;
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made(longer)));
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
    for (int i = 0;
         i < 20 && bench.report().state != ecuio_conversation_state::faulted;
         ++i) {
        bench.now += 60 * engine_talk_test::kMs;
        bench.pass();
    }
    const ecuio_conversation_report r = bench.report();
    EXPECT_EQ(r.state, ecuio_conversation_state::faulted);
    EXPECT_EQ(r.fault, ecuio_conversation_fault::length);
    EXPECT_NE(b.session->talk->bound[0].conversation.buffer[0], 0xAB)
        << "the module's bytes were read";
}

CASE_ROW(mark_goes2, the_frame_hook_tells_only_its_channel, fixture)
{
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
    bench.passes(8);
    const uint32_t before = bench.report().words_ended;
    ASSERT_EQ(ecuio_conversation_give_word(b.session.get(), 0, 0x01, 7, 1),
              ECUIO_OK);
    bench.hook_channel = 5;
    bench.until_word_ended(before);
    EXPECT_EQ(bench.report().unlock, ecuio_unlock_state::ended);
    EXPECT_EQ(bench.heard({0x27, 0x02}) + bench.ecu.security.unlocked, 0u);
}

CASE_ROW(mark_goes2, the_end_is_called_unless_the_module_faulted, fixture)
{
    for (const uint8_t begin : {uint8_t{3}, uint8_t{7}}) {
        SCOPED_TRACE(int{begin});
        GuestShape marks;
        marks.end_marks = true;
        marks.begin = begin; /* 7: begin's fault */
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, made(marks)));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
        Bench bench;
        ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
        bench.passes(4);
        ecuio_conversations_end(b.session.get(), bench.e.get());
        const uint8_t* mark = ecuio_wasm::instance_memory(
            b.session->talk->bound[0].instance, conversation_session::kEndMark,
            1);
        if (begin == 7) {
            EXPECT_EQ(bench.report().fault, ecuio_conversation_fault::begin);
            ASSERT_NE(mark, nullptr);
            EXPECT_EQ(*mark, 0) << "a faulted module's end ran";
        } else {
            ASSERT_NE(mark, nullptr);
            EXPECT_EQ(*mark, 1) << "the end never ran";
        }
    }
}

TEST(ConversationSessionTest, TheMarkGoesBeforeTheSeedAndTheWriterSettles)
{
    CASE_ROWS_RUN(mark_goes);
    CASE_ROWS_RUN(mark_goes2);
}

} // namespace
