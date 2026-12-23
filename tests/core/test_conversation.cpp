#include "case_rows.h"
#include "conversation_support.h"

using namespace conversation_run;
using conv_unlock = ecuio_unlock_state;

namespace {

Bytes key_request(uint8_t lvl)
{
    return engine_talk_test::key_for(lvl);
}

Bytes unlock_end(uint8_t lvl, uint8_t result, uint8_t nrc = 0)
{
    return {lvl, result, nrc};
}

void seed_out(Bench& b, uint8_t lvl, bool answer = true)
{
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), lvl));
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    ASSERT_EQ(b.v->report.unlock, conv_unlock::seed_offered);
    for (int i = 0; i < 8; ++i) {
        const int32_t r = ecuio_engine_due(b.e.get(), 0, b.now);
        if (r == ECUIO_ENGINE_NONE) {
            b.now += ECUIO_ENGINE_GAP_US;
            continue;
        }
        const Bytes q = engine_talk_test::wire(b.e.get(), 0, r);
        ecuio_engine_sent(b.e.get(), 0, r, true, b.now);
        b.sent.push_back(q);
        const bool seed = q == Bytes{0x27, lvl};
        if (seed && !answer) {
            return;
        }
        b.reply_to(q);
        if (seed) {
            return;
        }
        b.now += ECUIO_ENGINE_GAP_US;
    }
    FAIL() << "no seed went";
}

bool talk_free(const Bench& b)
{
    const ecuio_engine_talk_state& t = b.e->chans[0].talk;
    return !t.offered && !t.out && t.result.end == ecuio_talk_end::none;
}

CASE_ROWS(unlock_seed2, Bench);

CASE_ROW(unlock_seed2, an_unlock_is_the_seed_the_modules_key_and_the_gated_read,
         b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x03));
    EXPECT_EQ(b.v->report.unlock, conv_unlock::waiting);
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, conv_unlock::unlocked);
    EXPECT_EQ(b.v->report.words_ended, 1u);
    EXPECT_TRUE(b.lvl(0x03).unlocked);
    EXPECT_EQ(b.lvl(0x03).failed, 0u);
    const int seed = engine_talk_test::index_of(b.sent, {0x27, 0x03});
    ASSERT_GE(seed, 0);
    ASSERT_LT(seed + 1, static_cast<int>(b.sent.size()));
    EXPECT_EQ(b.sent[seed + 1], key_request(0x03));
    EXPECT_EQ(b.ecu.security.unlocked, 0x03);

    const std::vector<Bytes> seeds = b.guest.of_kind(ECUIO_GUEST_SEED);
    ASSERT_EQ(seeds.size(), 1u);
    const ecuio_sim_security_level* l = ecuio_sim_security_find(0x03);
    Bytes want = {0x03};
    want.insert(want.end(), l->seed, l->seed + l->bytes);
    EXPECT_EQ(seeds[0], want);
    EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_UNLOCK),
              std::vector<Bytes>{unlock_end(0x03, ECUIO_GUEST_UNLOCKED)});

    b.guest.requests.push_back(kGated);
    b.passes(6);
    EXPECT_EQ(heard(b, kGated), 1u);
    const std::vector<Bytes> replies = b.guest.of_kind(ECUIO_GUEST_REPLY);
    ASSERT_EQ(replies.size(), 1u);
    EXPECT_EQ(replies[0], (Bytes{0x62, 0xD2, 0x10, 0x4B, 0x2D}));
    EXPECT_EQ(b.v->report.requests, 1u);

    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x03));
    const size_t out = b.sent.size();
    b.until_word_ended(4);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::already_unlocked);
    EXPECT_EQ(engine_talk_test::count_of(
                  std::vector<Bytes>(b.sent.begin() + out, b.sent.end()),
                  {0x27, 0x03}),
              0u);
}

CASE_ROW(unlock_seed2, a_wrong_key_counts_and_its_delay_refuses_the_next_word,
         b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.guest.wrong_key = true;
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, conv_unlock::failed);
    EXPECT_EQ(b.v->report.nrc, 0x35);
    EXPECT_EQ(b.lvl(0x01).failed, 1u);
    EXPECT_FALSE(b.lvl(0x01).unlocked);
    EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_UNLOCK),
              std::vector<Bytes>{unlock_end(0x01, ECUIO_GUEST_REFUSED, 0x35)});

    b.guest.wrong_key = false;
    const size_t out = b.sent.size();
    b.passes(2);
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended(4);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::delayed);
    EXPECT_GT(b.v->report.left_us, 9000 * kMs);
    EXPECT_LE(b.v->report.left_us, 10000 * kMs);
    EXPECT_EQ(b.v->report.words_ended, 2u);
    for (size_t k = out; k < b.sent.size(); ++k) {
        EXPECT_NE(b.sent[k][0], 0x27);
    }
}

CASE_ROWS(unlock_seed, case_rows::None);

CASE_ROW(unlock_seed, a_key_unanswered_or_unsent_counts_one_failure, no_fixture)
{
    for (const bool unsent : {false, true}) {
        SCOPED_TRACE(unsent ? "unsent" : "unanswered");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        (unsent ? b.fail_on : b.ecu.silent) = key_request(0x01);
        ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
        b.until_word_ended();
        EXPECT_EQ(b.v->report.unlock, conv_unlock::failed);
        EXPECT_EQ(b.lvl(0x01).failed, 1u);
        EXPECT_GT(b.lvl(0x01).wait_until_us, b.now);
    }
}

CASE_ROW(unlock_seed2, a_key_past_its_window_never_goes_and_counts_nothing, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.guest.on_seed = [&b] { b.now += 1500 * kMs; };
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, conv_unlock::ended);
    EXPECT_EQ(b.v->report.words_ended, 1u);
    EXPECT_EQ(b.v->report.state, ecuio_conversation_state::talking);
    EXPECT_EQ(heard(b, key_request(0x01)), 0u);
    EXPECT_EQ(heard(b, Bytes{0x27, 0x01}), 2u) << "asked again once";
    EXPECT_EQ(b.lvl(0x01).failed, 0u);
    EXPECT_EQ(b.lvl(0x01).wait_until_us, 0);
    EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_UNLOCK),
              std::vector<Bytes>(2, unlock_end(0x01, ECUIO_GUEST_ENDED)));

    int stalls = 1;
    b.guest.on_seed = [&b, &stalls] { b.now += stalls-- > 0 ? 1500 * kMs : 0; };
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, conv_unlock::unlocked) << "the next word";
    EXPECT_EQ(heard(b, Bytes{0x27, 0x01}), 4u);
}

CASE_ROW(unlock_seed,
         a_key_past_its_window_once_asks_its_seed_again_and_unlocks, no_fixture)
{
    for (const bool offered : {false, true}) {
        SCOPED_TRACE(offered ? "with its key offered" : "before its offer");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        ASSERT_NO_FATAL_FAILURE(seed_out(b, 0x01));
        if (offered) {
            ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
            ASSERT_TRUE(ecuio_talk_key_waits(b.e->chans[0].talk));
        }
        b.now = b.e->chans[0].key.until_us + 10 * kMs;
        b.until_word_ended();
        EXPECT_EQ(b.v->report.unlock, conv_unlock::unlocked);
        EXPECT_TRUE(b.v->report.late);
        EXPECT_EQ(b.v->report.words_ended, 1u) << "one end, under one mark";
        EXPECT_EQ(heard(b, Bytes{0x27, 0x01}), 2u);
        EXPECT_EQ(heard(b, key_request(0x01)), 1u);
        EXPECT_EQ(b.lvl(0x01).failed, 0u);
        EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_UNLOCK),
                  (std::vector<Bytes>{unlock_end(0x01, ECUIO_GUEST_ENDED),
                                      unlock_end(0x01, ECUIO_GUEST_UNLOCKED)}));
    }
}

CASE_ROW(unlock_seed2, a_word_refused_while_a_seed_is_asked_again_asks_no_third,
         b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.guest.on_seed = [&b] { b.now += 1500 * kMs; };
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    for (int i = 0; i < 40 && heard(b, Bytes{0x27, 0x01}) < 2; ++i) {
        b.pass();
    }
    ASSERT_EQ(heard(b, Bytes{0x27, 0x01}), 2u);
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.passes(20);
    EXPECT_EQ(heard(b, Bytes{0x27, 0x01}), 2u) << "asked again once";
    EXPECT_EQ(heard(b, key_request(0x01)), 0u);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::ended);
    EXPECT_EQ(b.v->report.words_ended, 2u) << "the refused word and the first";
    EXPECT_EQ(b.lvl(0x01).failed, 0u);
}

CASE_ROW(unlock_seed2, a_loss_before_the_seed_asked_again_ends_the_word, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ASSERT_NO_FATAL_FAILURE(seed_out(b, 0x01));
    b.now = b.e->chans[0].key.until_us + 10 * kMs;
    ++b.e->chans[0].session_lost;
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::ended);
    EXPECT_EQ(b.v->report.words_ended, 1u);
    b.passes(6);
    EXPECT_EQ(heard(b, Bytes{0x27, 0x01}), 1u);
    EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_SEED).size(), 1u);
    EXPECT_EQ(b.lvl(0x01).failed, 0u);
}

CASE_ROW(unlock_seed, a_key_window_closed_by_a_loss_never_asks_its_seed_again,
         no_fixture)
{
    for (const bool session : {false, true}) {
        SCOPED_TRACE(session ? "session lost" : "link lost");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        ASSERT_NO_FATAL_FAILURE(seed_out(b, 0x01));
        ASSERT_GT(b.e->chans[0].key.until_us, b.now);
        if (session) {
            ecuio_engine_session_step(b.e->chans[0],
                                      ECUIO_SESSION_STATE_ENTERING);
        } else {
            ecuio_engine_key_windows_end(b.e.get());
        }
        ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
        EXPECT_EQ(b.v->report.state, ecuio_conversation_state::talking);
        EXPECT_EQ(b.v->report.fault, ecuio_conversation_fault::none);
        EXPECT_EQ(b.v->report.unlock, conv_unlock::ended);
        EXPECT_EQ(b.v->report.words_ended, 1u);
        EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_SEED).size(), 1u);
        EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_UNLOCK),
                  std::vector<Bytes>{unlock_end(0x01, ECUIO_GUEST_ENDED)});
        b.passes(6);
        EXPECT_EQ(heard(b, key_request(0x01)), 0u);
        EXPECT_EQ(heard(b, Bytes{0x27, 0x01}), 1u) << "never asked again";
        EXPECT_EQ(b.lvl(0x01).failed, 0u);
        EXPECT_EQ(b.lvl(0x01).wait_until_us, 0);
        EXPECT_EQ(b.v->report.state, ecuio_conversation_state::talking);
    }
}

CASE_ROW(unlock_seed2, a_key_the_door_refuses_inside_its_window_is_a_fault, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ASSERT_NO_FATAL_FAILURE(seed_out(b, 0x01));
    b.e->chans[0].key.seed = 0x03;
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    EXPECT_EQ(b.v->report.state, ecuio_conversation_state::faulted);
    EXPECT_EQ(b.v->report.fault, ecuio_conversation_fault::window);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::ended);
    EXPECT_EQ(b.v->report.words_ended, 1u);
    EXPECT_EQ(b.e->chans[0].key.until_us, 0);
    b.passes(4);
    EXPECT_EQ(heard(b, key_request(0x01)), 0u);
    EXPECT_EQ(b.lvl(0x01).failed, 0u);
}

CASE_ROW(unlock_seed2, a_seed_of_zeroes_unlocks_with_no_key, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.ecu.security.unlocked = 0x01;
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, conv_unlock::unlocked);
    EXPECT_TRUE(b.lvl(0x01).unlocked);
    EXPECT_EQ(heard(b, {0x27, 0x01}), 1u);
    EXPECT_EQ(heard(b, key_request(0x01)), 0u);
    EXPECT_EQ(b.e->chans[0].key.until_us, 0);
    EXPECT_TRUE(b.guest.of_kind(ECUIO_GUEST_SEED).empty());
}

CASE_ROW(unlock_seed2, a_seed_refused_counts_nothing, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.ecu.security.delayed = true;
    b.ecu.security.delay_until_us = INT64_MAX;
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, conv_unlock::ended);
    EXPECT_EQ(b.v->report.nrc, 0x37);
    EXPECT_EQ(b.lvl(0x01).failed, 0u);
    EXPECT_GT(b.lvl(0x01).wait_until_us, b.now);
    EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_UNLOCK),
              std::vector<Bytes>{unlock_end(0x01, ECUIO_GUEST_ENDED, 0x37)});
}

CASE_ROWS(seed_waiting2, Bench);

CASE_ROW(seed_waiting2, a_session_entered_again_locks_the_level, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    ASSERT_TRUE(b.lvl(0x01).unlocked);
    b.lose_on = kRow;
    for (int i = 0; i < 10 && !b.lose_on.empty(); ++i) {
        b.pass();
    }
    b.passes(4);
    EXPECT_FALSE(b.lvl(0x01).unlocked);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::lost);
    EXPECT_EQ(b.e->chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    b.guest.requests.push_back(kGated);
    b.passes(6);
    const std::vector<Bytes> replies = b.guest.of_kind(ECUIO_GUEST_REPLY);
    ASSERT_EQ(replies.size(), 1u);
    EXPECT_EQ(replies[0], (Bytes{0x7F, 0x22, 0x33}));

    Bench k;
    ASSERT_NO_FATAL_FAILURE(k.start());
    k.lose_on = key_request(0x01);
    ASSERT_TRUE(ecuio_conversation_unlock(k.v.get(), 0x01));
    k.until_word_ended();
    EXPECT_EQ(k.v->report.unlock, conv_unlock::failed);
    EXPECT_EQ(k.v->report.nrc, 0x7F);
    EXPECT_EQ(k.lvl(0x01).failed, 1u);
    EXPECT_EQ(k.e->chans[0].session_lost, 1u);
}

CASE_ROW(seed_waiting2, a_seed_waiting_when_the_session_is_lost_never_goes, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    ASSERT_EQ(b.v->report.unlock, conv_unlock::seed_offered);
    EXPECT_EQ(b.e->chans[0].talk.reply_len, 2u + b.lvl(0x01).seed_bytes)
        << "the hold judges its reply by the declared seed";
    b.now += ECUIO_ENGINE_S3_LATE_US;
    b.passes(10);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::ended);
    EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_UNLOCK),
              std::vector<Bytes>{unlock_end(0x01, ECUIO_GUEST_ENDED)});
    EXPECT_EQ(heard(b, {0x27, 0x01}), 0u);
    EXPECT_TRUE(talk_free(b));
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, conv_unlock::unlocked);
    EXPECT_EQ(heard(b, {0x27, 0x01}), 1u);
}

CASE_ROWS(seed_waiting, case_rows::None);

CASE_ROW(seed_waiting,
         a_seed_refused_after_its_session_was_lost_starts_the_delay, no_fixture)
{
    for (const uint8_t nrc : {uint8_t{0x36}, uint8_t{0x37}}) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        ASSERT_NO_FATAL_FAILURE(seed_out(b, 0x01, false));
        ecuio_engine_rescan(b.e.get());
        ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
        ASSERT_EQ(b.v->report.unlock, conv_unlock::ended) << int{nrc};
        b.now += 4 * kMs;
        b.frame({0x7F, 0x27, nrc});
        const int64_t refused = b.now;
        ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
        EXPECT_EQ(b.lvl(0x01).failed, 0u) << int{nrc};
        EXPECT_EQ(b.lvl(0x01).wait_until_us, refused + 10000 * kMs);
        ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
        b.until_word_ended();
        EXPECT_EQ(b.v->report.unlock, conv_unlock::delayed) << int{nrc};
        b.passes(10);
        EXPECT_EQ(heard(b, {0x27, 0x01}), 1u) << int{nrc};
        b.now = refused + 10000 * kMs;
        b.passes(10);
        ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
        b.until_word_ended();
        EXPECT_EQ(b.v->report.unlock, conv_unlock::unlocked) << int{nrc};
        EXPECT_EQ(heard(b, {0x27, 0x01}), 2u) << int{nrc};
        EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_UNLOCK).front(),
                  unlock_end(0x01, ECUIO_GUEST_ENDED));
    }
}

CASE_ROW(seed_waiting2,
         a_modules_request_waiting_when_the_session_is_lost_still_goes, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    const Bytes read = {0x22, 0xD3, 0x00};
    b.guest.requests.push_back(read);
    ASSERT_NO_FATAL_FAILURE(b.until_offered());
    b.now += ECUIO_ENGINE_S3_LATE_US;
    b.passes(10);
    EXPECT_EQ(b.e->chans[0].session_lost, 1u);
    EXPECT_EQ(heard(b, read), 1u);
    EXPECT_EQ(b.guest.of_kind(ECUIO_GUEST_REPLY).size(), 1u);
}

CASE_ROW(seed_waiting2, a_loss_given_back_leaves_the_level_open, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.lose_on = kRow;
    for (int i = 0; i < 10 && !b.lose_on.empty(); ++i) {
        b.pass();
    }
    b.passes(4);
    ASSERT_EQ(b.e->chans[0].session_lost, 1u);
    ASSERT_EQ(b.e->chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    ASSERT_TRUE(b.lvl(0x01).unlocked);
    --b.e->chans[0].session_lost;
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    EXPECT_TRUE(b.lvl(0x01).unlocked);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::unlocked);
    ++b.e->chans[0].session_lost;
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    EXPECT_FALSE(b.lvl(0x01).unlocked);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::lost);
}

CASE_ROW(unlock_seed2, a_fault_lets_the_channels_talk_go, offered)
{
    ASSERT_NO_FATAL_FAILURE(offered.start());
    offered.guest.fault_kind = ECUIO_GUEST_UNLOCK;
    offered.guest.accept_fault = ecuio_guest_fault::trap;
    ASSERT_TRUE(ecuio_conversation_unlock(offered.v.get(), 0x01));
    ecuio_conversation_step(offered.v.get(), offered.e.get(), offered.now);
    ASSERT_TRUE(offered.e->chans[0].talk.offered);
    ecuio_engine_session_step(offered.e->chans[0],
                              ECUIO_SESSION_STATE_ABANDONED);
    ecuio_conversation_step(offered.v.get(), offered.e.get(), offered.now);
    EXPECT_EQ(offered.v->report.fault, ecuio_conversation_fault::trap);
    EXPECT_TRUE(talk_free(offered));
    offered.passes(6);
    EXPECT_EQ(heard(offered, {0x27, 0x01}), 0u);

    Bench out;
    ASSERT_NO_FATAL_FAILURE(out.start());
    out.guest.fault_kind = ECUIO_GUEST_UNLOCK;
    out.guest.accept_fault = ecuio_guest_fault::trap;
    ASSERT_NO_FATAL_FAILURE(seed_out(out, 0x01, false));
    ecuio_engine_session_step(out.e->chans[0], ECUIO_SESSION_STATE_ABANDONED);
    ecuio_conversation_step(out.v.get(), out.e.get(), out.now);
    ASSERT_EQ(out.v->report.fault, ecuio_conversation_fault::trap);
    ASSERT_TRUE(out.e->chans[0].talk.out);
    out.reply_to({0x27, 0x01});
    ASSERT_NE(out.e->chans[0].talk.result.end, ecuio_talk_end::none);
    EXPECT_EQ(ecuio_conversation_next_us(out.v.get(), out.e.get(), out.now),
              out.now);
    ecuio_conversation_step(out.v.get(), out.e.get(), out.now);
    EXPECT_TRUE(talk_free(out));
    EXPECT_EQ(ecuio_conversation_next_us(out.v.get(), out.e.get(), out.now),
              INT64_MAX);
    EXPECT_EQ(out.guest.of_kind(ECUIO_GUEST_SEED).size(), 0u);
}

CASE_ROW(seed_waiting2, a_session_left_without_a_loss_locks_the_level, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    ASSERT_TRUE(b.lvl(0x01).unlocked);
    const uint16_t lost = b.e->chans[0].session_lost;
    ecuio_engine_session_step(b.e->chans[0], ECUIO_SESSION_STATE_ABANDONED);
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    EXPECT_EQ(b.e->chans[0].session_lost, lost);
    EXPECT_FALSE(b.lvl(0x01).unlocked);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::lost);
}

TEST(ConversationTest, ASeedWaitingWhenTheSessionIsLostNeverGoes)
{
    CASE_ROWS_RUN(seed_waiting);
    CASE_ROWS_RUN(seed_waiting2);
}

CASE_ROW(unlock_seed2, a_word_while_an_attempt_runs_is_busy, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x03));
    EXPECT_FALSE(ecuio_conversation_unlock(b.v.get(), 0x01));
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    ASSERT_EQ(b.v->report.unlock, conv_unlock::seed_offered);
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    EXPECT_EQ(b.v->report.level, 0x03);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::seed_offered);
    ecuio_conversation_step(b.v.get(), b.e.get(), b.now);
    EXPECT_EQ(b.v->report.level, 0x01);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::busy);
    EXPECT_EQ(b.v->report.words_ended, 1u);
    b.until_word_ended();
    EXPECT_EQ(b.v->report.level, 0x03);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::unlocked);
    EXPECT_TRUE(b.lvl(0x03).unlocked);
    EXPECT_FALSE(b.lvl(0x01).unlocked);
    EXPECT_EQ(heard(b, {0x27, 0x01}), 0u);
}

CASE_ROW(unlock_seed2, a_word_waits_for_the_modules_own_request, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    const Bytes read = {0x22, 0xD3, 0x00};
    b.guest.requests.push_back(read);
    ASSERT_NO_FATAL_FAILURE(b.until_offered());
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x01));
    b.until_word_ended();
    EXPECT_EQ(b.v->report.unlock, conv_unlock::unlocked);
    const int r = engine_talk_test::index_of(b.sent, read);
    const int s = engine_talk_test::index_of(b.sent, {0x27, 0x01});
    ASSERT_GE(r, 0);
    ASSERT_GT(s, r);
    EXPECT_EQ(b.sent[s + 1], key_request(0x01));
    ASSERT_GE(b.guest.accepted.size(), 2u);
    EXPECT_EQ(b.guest.accepted[0].kind, ECUIO_GUEST_REPLY);
    EXPECT_EQ(b.guest.accepted[1].kind, ECUIO_GUEST_SEED);
}

CASE_ROW(unlock_seed2,
         a_word_for_no_level_or_with_a_functional_session_sends_nothing, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ASSERT_TRUE(ecuio_conversation_unlock(b.v.get(), 0x05));
    b.until_word_ended(4);
    EXPECT_EQ(b.v->report.unlock, conv_unlock::no_level);

    auto e = std::make_unique<ecuio_request_engine>();
    ASSERT_TRUE(ecuio_engine_init(e.get(), 2));
    e->pdu_max = ECUIO_ENGINE_PDU_MAX;
    e->chans[1].functional = true;
    ASSERT_TRUE(ecuio_engine_session(e.get(), 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Guest g;
    auto v = std::make_unique<ecuio_conversation>();
    const auto services = default_services();
    const auto levels = default_levels();
    ASSERT_TRUE(ecuio_conversation_init(v.get(), ops_of(&g), 0, kRx, kTx,
                                        services.data(), 4, levels.data(), 2));
    ecuio_conversation_begin(v.get(), e.get(), 0);
    ASSERT_TRUE(ecuio_conversation_unlock(v.get(), 0x01));
    ecuio_conversation_step(v.get(), e.get(), 0);
    EXPECT_EQ(v->report.unlock, conv_unlock::refused);
    EXPECT_EQ(v->report.words_ended, 1u);
    EXPECT_FALSE(e->chans[0].talk.offered);
    EXPECT_EQ(v->access.at, ecuio_security::phase::idle);
}

TEST(ConversationTest, AnUnlockIsTheSeedTheModulesKeyAndTheGatedRead)
{
    CASE_ROWS_RUN(unlock_seed);
    CASE_ROWS_RUN(unlock_seed2);
    {
        auto e = std::make_unique<ecuio_request_engine>();
        ASSERT_TRUE(ecuio_engine_init(e.get(), 2));
        e->pdu_max = ECUIO_ENGINE_PDU_MAX;
        e->probe = true;
        for (uint32_t c = 0; c < 2; ++c) {
            const uint8_t did[3] = {0x22, 0x1E, static_cast<uint8_t>(0x1C + c)};
            ASSERT_EQ(ecuio_engine_add(e.get(), c, did, 3),
                      ecuio_engine_add_result::added);
        }
        ASSERT_EQ(ecuio_engine_add(e.get(), 0, kGated.data(), 3),
                  ecuio_engine_add_result::added);
        const ecuio_request& gated = e->requests[2];
        int64_t now = 0;
        Ecu ecus[2];
        Guest guests[2];
        std::unique_ptr<ecuio_conversation> v[2];
        const auto services = default_services();
        const std::vector<ecuio_plugin_security_level_t> levels = {
            level(0x01, 4, kRx), level(0x01, 4, 0x7E9), level(0x03, 16, 0x7E9)};
        guests[1].rx = 0x7E9;
        guests[1].tx = 0x7E1;
        for (uint32_t c = 0; c < 2; ++c) {
            ecus[c].now = &now;
            ecus[c].security.strict = true;
            v[c] = std::make_unique<ecuio_conversation>();
            ASSERT_TRUE(ecuio_conversation_init(
                v[c].get(), ops_of(&guests[c]), c, guests[c].rx, guests[c].tx,
                services.data(), 4, levels.data(), 3));
            EXPECT_EQ(v[c]->access.count, c + 1);
            ecuio_conversation_begin(v[c].get(), e.get(), now);
        }
        guests[0].wrong_key = true;
        const auto pass = [&](uint32_t c) {
            ecuio_conversation_step(v[c].get(), e.get(), now);
            const int32_t r = ecuio_engine_due(e.get(), c, now);
            if (r != ECUIO_ENGINE_NONE) {
                const Bytes q = engine_talk_test::wire(e.get(), c, r);
                ecuio_engine_sent(e.get(), c, r, true, now);
                const Bytes reply = ecus[c](q);
                now += 4 * kMs;
                (void)ecuio_engine_on_frame(e.get(), c, reply.data(),
                                            static_cast<uint16_t>(reply.size()),
                                            now, nullptr);
                ecuio_conversation_frame(v[c].get(), e.get(), reply.data(),
                                         static_cast<uint32_t>(reply.size()));
            }
            now += ECUIO_ENGINE_GAP_US;
            ecuio_conversation_step(v[c].get(), e.get(), now);
        };
        for (int i = 0; i < 8; ++i) {
            pass(0);
            pass(1);
        }
        ASSERT_EQ(e->chans[1].session_step, ECUIO_SESSION_STATE_ENTERED);
        ASSERT_EQ(gated.dropped, ECUIO_DROP_ACCESS);
        EXPECT_EQ(gated.nrc, 0x33);
        const size_t asked = engine_talk_test::count_of(ecus[0].heard, kGated);
        ASSERT_TRUE(ecuio_conversation_unlock(v[0].get(), 0x01));
        for (int i = 0; i < 40; ++i) {
            pass(0);
            pass(1);
        }
        EXPECT_EQ(v[0]->report.unlock, conv_unlock::failed);
        EXPECT_EQ(v[0]->access.levels[0].failed, 1u);
        EXPECT_EQ(v[1]->access.levels[0].failed, 0u);
        EXPECT_EQ(v[1]->report.words_ended, 0u);
        EXPECT_TRUE(guests[1].of_kind(ECUIO_GUEST_SEED).empty());
        EXPECT_TRUE(guests[1].of_kind(ECUIO_GUEST_UNLOCK).empty());
        EXPECT_EQ(ecus[1].security.wrong, 0u);
        for (const Bytes& q : ecus[1].heard) {
            EXPECT_NE(q[0], 0x27);
        }
        EXPECT_EQ(engine_talk_test::count_of(ecus[0].heard, kGated), asked)
            << "a failure rejoins none";

        ecuio_engine_drop(e.get(), 1, ECUIO_DROP_ACCESS, 0x7F);
        ASSERT_TRUE(ecuio_conversation_unlock(v[1].get(), 0x01));
        for (int i = 0; i < 40; ++i) {
            pass(0);
            pass(1);
        }
        EXPECT_EQ(v[1]->report.unlock, conv_unlock::unlocked);
        EXPECT_EQ(engine_talk_test::count_of(ecus[0].heard, kGated), asked + 1);
        EXPECT_EQ(gated.dropped, ECUIO_DROP_ACCESS)
            << "refused again, stays out";

        ASSERT_TRUE(ecuio_conversation_unlock(v[1].get(), 0x03));
        for (int i = 0; i < 40; ++i) {
            pass(0);
            pass(1);
        }
        EXPECT_EQ(v[1]->report.unlock, conv_unlock::unlocked);
        EXPECT_EQ(v[1]->report.level, 0x03);
        EXPECT_EQ(engine_talk_test::count_of(ecus[0].heard, kGated), asked + 2)
            << "a second level of an open module brings its refused rows back";
        EXPECT_EQ(e->requests[1].dropped, ECUIO_DROP_ACCESS) << "7F stays out";
    }
}

} // namespace
