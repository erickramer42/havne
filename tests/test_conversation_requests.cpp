// File/layer: tests/test_conversation_requests.cpp | test_obd2, Qt-free
// Testing: UNIT: ConversationTest (one module's conversation over a
//          scripted table, the engine and the strict simulated ECU
//          stepped with the time passed in): the module's requests, its
//          faults, begin, the poll's pace and the end

#include "case_rows.h"
#include "conversation_support.h"

using namespace conversation_run;
using conv_fault = ecuio_conversation_fault;

namespace {

/* After a fault: the module is never called again, nothing of it went on
 * the wire, and the session core entered stays with the rotation reading
 * on */
void expect_faulted(Bench& b, conv_fault f)
{
    EXPECT_EQ(b.v->report.state, ecuio_conversation_state::faulted);
    EXPECT_EQ(b.v->report.fault, f);
    const int polls = b.guest.polls;
    const size_t accepted = b.guest.accepted.size();
    const size_t before = b.sent.size();
    b.passes(12);
    EXPECT_EQ(b.guest.polls, polls);
    EXPECT_EQ(b.guest.accepted.size(), accepted);
    EXPECT_FALSE(ecuio_conversation_unlock(b.v.get(), 0x01));
    EXPECT_EQ(b.e->chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    EXPECT_GE(
        engine_talk_test::count_of(
            std::vector<Bytes>(b.sent.begin() + before, b.sent.end()), kRow),
        1u);
    EXPECT_EQ(ecuio_conversation_next_us(b.v.get(), b.e.get(), b.now),
              INT64_MAX);
    ecuio_conversation_end(b.v.get());
    EXPECT_EQ(b.guest.ends, 0);
}

Bytes long_request(size_t n)
{
    Bytes q = {0x22, 0xD3};
    q.resize(n, 0x00);
    return q;
}

CASE_ROWS(module_asked, Bench);

CASE_ROW(module_asked, each_request_is_answered_to_the_module_whole, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    const Bytes found = {0x22, 0xD3, 0x01};
    const Bytes denied = kGated; /* 7F 22 33 while locked */
    const Bytes silent = {0x22, 0xD3, 0x02};
    const Bytes code = {0x19, 0x02, 0xFF};
    b.ecu.silent = silent;
    b.guest.requests = {found, denied, silent, code};
    b.passes(30);
    EXPECT_EQ(heard(b, found), 1u);
    EXPECT_EQ(heard(b, denied), 1u);
    EXPECT_EQ(heard(b, silent), 1u);
    EXPECT_EQ(heard(b, code), 1u);
    EXPECT_EQ(b.v->report.requests, 4u);
    std::vector<Guest::Accepted> want = {
        {ECUIO_GUEST_REPLY, {0x62, 0xD3, 0x01, 0x12, 0x34}},
        {ECUIO_GUEST_REPLY, {0x7F, 0x22, 0x33}},
        {ECUIO_GUEST_TIMEOUT, {}},
        {ECUIO_GUEST_REPLY, {0x7F, 0x19, 0x11}},
    };
    ASSERT_EQ(b.guest.accepted.size(), want.size());
    for (size_t k = 0; k < want.size(); ++k) {
        EXPECT_EQ(b.guest.accepted[k].kind, want[k].kind) << k;
        EXPECT_EQ(b.guest.accepted[k].bytes, want[k].bytes) << k;
    }
    EXPECT_EQ(b.v->report.state, ecuio_conversation_state::talking);
}

CASE_ROW(module_asked, the_reply_kept_is_the_frame_that_settled_the_talk, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    const Bytes read = {0x22, 0xD3, 0x05};
    b.pending_on = read;
    b.guest.requests = {read};
    for (int i = 0; i < 6 && b.guest.accepted.empty(); ++i) {
        b.pass();
    }
    const std::vector<Bytes> first = {{0x62, 0xD3, 0x05, 0x12, 0x34}};
    ASSERT_EQ(b.guest.of_kind(ECUIO_GUEST_REPLY), first);

    const Bytes next = {0x22, 0xD3, 0x06};
    b.guest.requests = {next};
    ASSERT_NO_FATAL_FAILURE(b.until_offered());
    ASSERT_EQ(engine_talk_test::next_once(b.e.get(), &b.now, &b.ecu),
              ECUIO_ENGINE_ONCE);
    ASSERT_EQ(engine_talk_test::wire(b.e.get(), 0, ECUIO_ENGINE_ONCE), next);
    ecuio_engine_sent(b.e.get(), 0, ECUIO_ENGINE_ONCE, true, b.now);
    b.now += 4 * kMs;
    b.frame({0x62, 0xD3, 0x06, 0xAB});
    b.frame({0x62, 0x1E, 0x1C, 0x99, 0x99}); /* late, unasked */
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    const std::vector<Bytes> replies = b.guest.of_kind(ECUIO_GUEST_REPLY);
    ASSERT_EQ(replies.size(), 2u);
    EXPECT_EQ(replies[1], (Bytes{0x62, 0xD3, 0x06, 0xAB}));
}

CASE_ROWS(request_outside, case_rows::None);

CASE_ROW(request_outside, each_request_outside_the_rules_is_a_fault, no_fixture)
{
    struct Row {
        const char* what;
        Bytes q;
        conv_fault f;
    };
    const Row rows[] = {
        {"a seed", {0x27, 0x01}, conv_fault::service},
        {"a key", {0x27, 0x02, 0x00, 0x00, 0x00, 0x00}, conv_fault::service},
        {"the session", {0x10, 0x03}, conv_fault::service},
        {"the keep-alive", {0x3E, 0x00}, conv_fault::service},
        {"a periodic read", {0x2A, 0x01, 0x10}, conv_fault::service},
        {"a write", {0x2E, 0xF1, 0x90, 0x00}, conv_fault::service},
        {"a clear", {0x14, 0xFF, 0xFF, 0xFF}, conv_fault::service},
        /* tier 3's reads are core's own, never a module's */
        {"a memory read",
         {0x23, 0x24, 0x00, 0x01, 0x00, 0x00, 0x01, 0x00},
         conv_fault::service},
        {"an upload", {0x35, 0x00, 0x44}, conv_fault::service},
        {"a transfer", {0x36, 0x01}, conv_fault::service},
        {"a transfer's exit", {0x37}, conv_fault::service},
        {"2C outside the ceiling", {0x2C, 0x02, 0xF3}, conv_fault::service},
        {"2C 03, not declared",
         {0x2C, 0x03, 0xF3, 0x00},
         conv_fault::undeclared},
        {"19 0A, not declared", {0x19, 0x0A}, conv_fault::undeclared},
        {"19 alone", {0x19}, conv_fault::undeclared},
        {"22 of one byte", {0x22}, conv_fault::door},
        {"22 of two bytes", {0x22, 0xD3}, conv_fault::door},
        {"past the bound", long_request(ECUIO_ENGINE_PDU_MAX + 1),
         conv_fault::bound},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.what);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        b.guest.requests = {row.q};
        b.until_faulted();
        EXPECT_EQ(heard(b, row.q), 0u);
        const size_t n = row.q.size() < 4 ? row.q.size() : 4;
        EXPECT_EQ(b.v->report.fault_len, n);
        EXPECT_EQ(Bytes(b.v->report.fault_bytes, b.v->report.fault_bytes + n),
                  Bytes(row.q.begin(), row.q.begin() + static_cast<long>(n)));
        expect_faulted(b, row.f);
    }
}

CASE_ROWS(request_outside2, Bench);

CASE_ROW(request_outside2, the_manifest_and_the_transport_bound_the_requests, b)
{
    b.services = {service(0x19, {0x02})};
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.guest.requests = {{0x22, 0xD3, 0x00}};
    b.until_faulted();
    expect_faulted(b, conv_fault::undeclared);

    Bench elm;
    ASSERT_NO_FATAL_FAILURE(elm.start());
    elm.e->pdu_max = ECUIO_ENGINE_PDU_SINGLE;
    elm.guest.requests = {long_request(7), long_request(8)};
    elm.until_faulted();
    EXPECT_EQ(heard(elm, long_request(7)), 1u);
    expect_faulted(elm, conv_fault::bound);
}

CASE_ROW(request_outside, a_length_outside_the_buffer_or_a_calls_fault_ends_it,
         no_fixture)
{
    for (const int32_t len :
         {-1, static_cast<int32_t>(ECUIO_GUEST_BUFFER_BYTES) + 1}) {
        SCOPED_TRACE(len);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        b.guest.raw = true;
        b.guest.raw_length = len;
        b.until_faulted();
        EXPECT_EQ(b.v->report.fault_len, 0u);
        expect_faulted(b, conv_fault::length);
    }
    const std::pair<ecuio_guest_fault, conv_fault> calls[] = {
        {ecuio_guest_fault::budget, conv_fault::budget},
        {ecuio_guest_fault::trap, conv_fault::trap},
        {ecuio_guest_fault::buffer, conv_fault::buffer},
    };
    for (const auto& c : calls) {
        SCOPED_TRACE(static_cast<int>(c.first));
        Bench next;
        ASSERT_NO_FATAL_FAILURE(next.start());
        next.guest.next_fault = c.first;
        next.until_faulted();
        expect_faulted(next, c.second);

        Bench reply;
        ASSERT_NO_FATAL_FAILURE(reply.start());
        reply.guest.fault_kind = ECUIO_GUEST_REPLY;
        reply.guest.accept_fault = c.first;
        reply.guest.requests = {{0x22, 0xD3, 0x00}};
        reply.until_faulted();
        EXPECT_EQ(reply.guest.of_kind(ECUIO_GUEST_REPLY).size(), 1u);
        expect_faulted(reply, c.second);
    }
}

CASE_ROW(request_outside2,
         a_fault_with_the_seed_sends_no_key_and_counts_nothing, trap)
{
    ASSERT_NO_FATAL_FAILURE(trap.start());
    trap.guest.fault_kind = ECUIO_GUEST_SEED;
    trap.guest.accept_fault = ecuio_guest_fault::trap;
    ASSERT_TRUE(ecuio_conversation_unlock(trap.v.get(), 0x01));
    trap.until_word_ended();
    EXPECT_EQ(trap.v->report.unlock, ecuio_unlock_state::ended);
    EXPECT_EQ(trap.e->chans[0].key.until_us, 0);
    EXPECT_EQ(trap.lvl(0x01).failed, 0u);
    EXPECT_EQ(heard(trap, engine_talk_test::key_for(0x01)), 0u);
    expect_faulted(trap, conv_fault::trap);

    for (const int32_t len : {3, 5, -1}) {
        SCOPED_TRACE(len);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        b.guest.key_len = len;
        ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
        b.until_word_ended();
        EXPECT_EQ(b.v->report.words_ended, 1u);
        EXPECT_EQ(b.e->chans[0].key.until_us, 0);
        EXPECT_EQ(b.lvl(0x01).failed, 0u);
        for (const Bytes& q : b.sent) {
            EXPECT_FALSE(q.size() >= 2 && q[0] == 0x27 && q[1] == 0x02);
        }
        expect_faulted(b, conv_fault::key);
    }
}

CASE_ROW(request_outside2, begins_answer_says_the_session, def)
{
    def.guest.begin_answer = 0;
    ASSERT_NO_FATAL_FAILURE(def.start());
    def.guest.requests = {{0x22, 0xD3, 0x00}};
    def.passes(8);
    EXPECT_EQ(def.v->report.state, ecuio_conversation_state::talking);
    EXPECT_EQ(def.v->report.session, 0);
    EXPECT_EQ(heard(def, {0x10, 0x03}), 0u);
    EXPECT_EQ(heard(def, {0x22, 0xD3, 0x00}), 1u);
    EXPECT_EQ(def.e->chans[0].session_step, ECUIO_SESSION_STATE_NOT_ASKED);

    Bench ext;
    ASSERT_NO_FATAL_FAILURE(ext.start());
    EXPECT_EQ(ext.v->report.session, 3);
    EXPECT_EQ(ext.e->chans[0].session_entries, 1u);

    Bench declined;
    declined.guest.begin_answer = -1;
    ASSERT_NO_FATAL_FAILURE(declined.start());
    declined.passes(8);
    EXPECT_EQ(declined.v->report.state, ecuio_conversation_state::declined);
    EXPECT_EQ(declined.guest.polls, 0);
    EXPECT_FALSE(ecuio_conversation_unlock(declined.v.get(), 0x01));
    ecuio_conversation_end(declined.v.get());
    EXPECT_EQ(declined.guest.ends, 1);

    for (const int32_t answer : {1, 2, 7}) {
        SCOPED_TRACE(answer);
        Bench odd;
        odd.guest.begin_answer = answer;
        ASSERT_NO_FATAL_FAILURE(odd.start());
        EXPECT_EQ(odd.v->report.state, ecuio_conversation_state::faulted);
        EXPECT_EQ(odd.v->report.fault, conv_fault::begin);
        EXPECT_EQ(odd.e->chans[0].session_step, ECUIO_SESSION_STATE_NOT_ASKED);
        ecuio_conversation_end(odd.v.get());
        EXPECT_EQ(odd.guest.ends, 0);
    }

    Bench wide;
    wide.guest.begin_answer = ECUIO_SESSION_EXTENDED;
    ASSERT_NO_FATAL_FAILURE(engine_talk_test::engine(wide.e.get()));
    wide.e->chans[0].functional = true;
    ASSERT_TRUE(ecuio_conversation_init(
        wide.v.get(), ops_of(&wide.guest), 0, kRx, kTx, wide.services.data(),
        static_cast<uint32_t>(wide.services.size()), wide.levels.data(),
        static_cast<uint32_t>(wide.levels.size())));
    ecuio_conversation_begin(wide.v.get(), wide.e.get(), 0);
    EXPECT_EQ(wide.v->report.state, ecuio_conversation_state::faulted)
        << "a functional channel's entry was refused and the begin talked";
    EXPECT_EQ(wide.v->report.fault, conv_fault::begin);

    Bench trapped;
    trapped.guest.begin_fault = ecuio_guest_fault::trap;
    ASSERT_NO_FATAL_FAILURE(trapped.start());
    EXPECT_EQ(trapped.v->report.fault, conv_fault::trap);
    EXPECT_EQ(trapped.e->chans[0].session_step, ECUIO_SESSION_STATE_NOT_ASKED);
    EXPECT_EQ(trapped.guest.begins, 1);
}

CASE_ROW(request_outside, a_begin_on_a_channel_the_engine_lacks_is_a_fault,
         no_fixture)
{
    auto e = std::make_unique<ecuio_request_engine>();
    ASSERT_NO_FATAL_FAILURE(engine_talk_test::engine(e.get()));
    Guest g;
    auto v = std::make_unique<ecuio_conversation>();
    const auto services = default_services();
    const auto levels = default_levels();
    ASSERT_TRUE(ecuio_conversation_init(v.get(), ops_of(&g), 1, kRx, kTx,
                                        services.data(), 4, levels.data(), 2));
    ecuio_conversation_begin(v.get(), e.get(), 0);
    EXPECT_EQ(v->report.state, ecuio_conversation_state::faulted);
    EXPECT_EQ(v->report.fault, conv_fault::channel);
    EXPECT_EQ(g.begins, 0);
    ecuio_conversation_step(v.get(), e.get(), 0);
    EXPECT_EQ(ecuio_conversation_next_us(v.get(), e.get(), 0), INT64_MAX);
    ecuio_conversation_end(v.get());
    EXPECT_EQ(g.polls, 0);
    EXPECT_EQ(g.ends, 0);
    EXPECT_EQ(e->chans[0].session_step, ECUIO_SESSION_STATE_NOT_ASKED);
}

TEST(ConversationTest, EachRequestOutsideTheRulesIsAFault)
{
    CASE_ROWS_RUN(request_outside);
    CASE_ROWS_RUN(request_outside2);
}

CASE_ROW(module_asked, the_poll_is_paced_while_the_module_has_nothing, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    const int before = b.guest.polls;
    const int64_t from = b.now;
    while (b.now - from < 1000 * kMs) {
        b.pass();
    }
    const int64_t spent = b.now - from;
    const int polls = b.guest.polls - before;
    EXPECT_LE(polls, spent / ECUIO_CONVERSATION_POLL_US + 1);
    EXPECT_GE(polls, spent / ECUIO_CONVERSATION_POLL_US / 2);
    const int64_t next =
        ecuio_conversation_next_us(b.v.get(), b.e.get(), b.now);
    EXPECT_GT(next, b.now - 1);
    EXPECT_LE(next, b.now + ECUIO_CONVERSATION_POLL_US);

    for (uint8_t k = 0; k < 8; ++k) {
        b.guest.requests.push_back({0x22, 0xD3, k});
    }
    const int64_t start = b.now;
    for (int i = 0; i < 40 && !b.guest.requests.empty(); ++i) {
        b.pass();
    }
    EXPECT_TRUE(b.guest.requests.empty());
    EXPECT_LT(b.now - start, 8 * ECUIO_CONVERSATION_POLL_US);
}

CASE_ROW(module_asked, the_module_is_asked_nothing_under_an_operations_hold, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    const Bytes q = {0x22, 0xD3, 0x05};
    b.e->operation_hold = true;
    b.guest.requests = {q};
    const int polls = b.guest.polls;
    const int64_t from = b.now;
    while (b.now - from < 1000 * kMs) {
        b.pass();
    }
    EXPECT_EQ(b.guest.polls, polls);
    EXPECT_EQ(heard(b, q), 0u);
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, ecuio_unlock_state::unlocked);
    EXPECT_EQ(heard(b, q), 0u);

    b.e->operation_hold = false;
    for (int i = 0; i < 40 && !b.guest.requests.empty(); ++i) {
        b.pass();
    }
    b.passes(4);
    EXPECT_EQ(heard(b, q), 1u);
}

CASE_ROW(module_asked, the_next_step_is_due_when_there_is_work_for_it, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    EXPECT_EQ(ecuio_conversation_next_us(b.v.get(), b.e.get(), b.now), b.now);
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    EXPECT_EQ(ecuio_conversation_next_us(b.v.get(), b.e.get(), b.now),
              INT64_MAX);
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, ecuio_unlock_state::unlocked);
}

CASE_ROW(module_asked, end_is_called_once, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ecuio_conversation_end(b.v.get());
    ecuio_conversation_end(b.v.get());
    EXPECT_EQ(b.guest.ends, 1);
    EXPECT_EQ(b.v->report.state, ecuio_conversation_state::ended);
    EXPECT_FALSE(ecuio_conversation_unlock(b.v.get(), 0x01));
    const int polls = b.guest.polls;
    b.passes(4);
    EXPECT_EQ(b.guest.polls, polls);

    Guest g;
    auto v = std::make_unique<ecuio_conversation>();
    const auto services = default_services();
    ASSERT_TRUE(ecuio_conversation_init(v.get(), ops_of(&g), 0, kRx, kTx,
                                        services.data(), 4, nullptr, 0));
    ecuio_conversation_end(v.get());
    EXPECT_EQ(g.ends, 0);
}

TEST(ConversationTest, TheModuleIsAskedNothingUnderAnOperationsHold)
{
    CASE_ROWS_RUN(module_asked);
}

/* The table is checked whole at init: every function, the lists' bounds,
 * each level fitting the machine; levels of other modules are left out */
TEST(ConversationTest, InitTakesTheModulesOwnLevelsAndAWholeTable)
{
    Guest g;
    auto v = std::make_unique<ecuio_conversation>();
    const auto services = default_services();
    const std::vector<ecuio_plugin_security_level_t> levels = {
        level(0x01, 4), level(0x01, 4, 0x7E9), level(0x03, 16)};
    ASSERT_TRUE(ecuio_conversation_init(v.get(), ops_of(&g), 0, kRx, kTx,
                                        services.data(), 4, levels.data(), 3));
    EXPECT_EQ(v->access.count, 2u);
    EXPECT_EQ(v->access.levels[1].level, 0x03);
    EXPECT_EQ(v->access.levels[1].window_us, 1000 * kMs);

    ecuio_conversation_ops none = ops_of(&g);
    none.end = nullptr;
    EXPECT_FALSE(ecuio_conversation_init(v.get(), none, 0, kRx, kTx,
                                         services.data(), 4, levels.data(), 3));
    EXPECT_FALSE(ecuio_conversation_init(
        v.get(), ops_of(&g), 0, kRx, kTx, services.data(),
        ECUIO_PLUGIN_MAX_SERVICES + 1, levels.data(), 3));
    const std::vector<ecuio_plugin_security_level_t> twice = {level(0x01, 4),
                                                              level(0x01, 4)};
    EXPECT_FALSE(ecuio_conversation_init(v.get(), ops_of(&g), 0, kRx, kTx,
                                         services.data(), 4, twice.data(), 2));

    /* a key inside one PDU, a window the door takes: the edges and past */
    struct Edge {
        uint8_t key_bytes;
        uint32_t window_ms;
        bool taken;
    };
    for (const Edge& edge :
         {Edge{58, 50, true}, Edge{58, 4000, true}, Edge{59, 1000, false},
          Edge{4, 49, false}, Edge{4, 4001, false}}) {
        SCOPED_TRACE(testing::Message() << int{edge.key_bytes} << " bytes, "
                                        << edge.window_ms << " ms");
        ecuio_plugin_security_level_t l = level(0x01, 4);
        l.key_bytes = edge.key_bytes;
        l.key_window_ms = edge.window_ms;
        EXPECT_EQ(ecuio_conversation_init(v.get(), ops_of(&g), 0, kRx, kTx,
                                          services.data(), 4, &l, 1),
                  edge.taken);
        l.rx_id = 0x7E9; /* another module's: not this one's to judge */
        EXPECT_TRUE(ecuio_conversation_init(v.get(), ops_of(&g), 0, kRx, kTx,
                                            services.data(), 4, &l, 1));
    }
}

} // namespace
