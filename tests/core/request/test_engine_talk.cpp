
#include "engine_talk_support.h"

using namespace engine_talk_test;

TEST(EngineTalkTest, A27IsTakenOnlyAsASeedOrAKey)
{
    const Bytes seed = {0x27, 0x01};
    const Bytes key = key_for(0x01);
    const Bytes read = {0x22, 0xD2, 0x10};
    const auto refused = [](const Bytes& pdu, uint8_t echo,
                            ecuio_talk_kind kind, int64_t window_us,
                            int64_t until_us, int64_t now_us) {
        ecuio_engine_talk_state t;
        ecuio_key_window w;
        w.until_us = until_us;
        w.seed = 0x01;
        const ecuio_talk_offer got =
            door(t, w, pdu, echo, kind, window_us, now_us);
        EXPECT_EQ(t.offered, got == ecuio_talk_offer::taken);
        EXPECT_NE(got, ecuio_talk_offer::busy);
        EXPECT_NE(got, ecuio_talk_offer::too_long);
        return got == ecuio_talk_offer::refused;
    };
    const ecuio_talk_kind plain = ecuio_talk_kind::plain;
    const ecuio_talk_kind as_seed = ecuio_talk_kind::seed;
    const ecuio_talk_kind as_key = ecuio_talk_kind::key;
    EXPECT_TRUE(refused(seed, 2, plain, 0, 0, 0));
    EXPECT_TRUE(refused(key, 2, plain, 0, 0, 0));
    EXPECT_TRUE(refused(key, 2, plain, 0, 1000, 0)) << "a window is open";
    EXPECT_FALSE(refused(read, 3, plain, 0, 0, 0));
    EXPECT_FALSE(refused(seed, 2, as_seed, kWindow, 0, 0));
    EXPECT_TRUE(refused(read, 3, as_seed, kWindow, 0, 0)) << "a read";
    EXPECT_TRUE(refused({0x10, 0x03}, 2, as_seed, kWindow, 0, 0))
        << "odd and two bytes, and no 27";
    EXPECT_TRUE(refused({0x27, 0x02}, 2, as_seed, kWindow, 0, 0)) << "even";
    EXPECT_TRUE(refused({0x27, 0x01, 0x00}, 2, as_seed, kWindow, 0, 0))
        << "a seed request carries nothing";
    EXPECT_TRUE(refused(seed, 2, as_seed, 0, 0, 0)) << "no window";
    EXPECT_TRUE(refused(seed, 2, as_seed, ECUIO_KEY_WINDOW_MIN_US - 1, 0, 0));
    EXPECT_FALSE(refused(seed, 2, as_seed, ECUIO_KEY_WINDOW_MIN_US, 0, 0));
    EXPECT_FALSE(refused(seed, 2, as_seed, ECUIO_KEY_WINDOW_MAX_US, 0, 0));
    EXPECT_TRUE(refused(seed, 2, as_seed, ECUIO_KEY_WINDOW_MAX_US + 1, 0, 0));
    EXPECT_EQ(ECUIO_KEY_WINDOW_MIN_US, 50 * kMs);
    EXPECT_EQ(ECUIO_KEY_WINDOW_MAX_US, 4000 * kMs);
    EXPECT_FALSE(refused(key, 2, as_key, 0, 1000, 999));
    EXPECT_TRUE(refused(key, 2, as_key, 0, 1000, 1000)) << "at its end";
    EXPECT_TRUE(refused(key, 2, as_key, 0, 0, 0)) << "no window";
    EXPECT_TRUE(refused(read, 3, as_key, 0, 1000, 0)) << "a read";
    EXPECT_TRUE(refused({0x19, 0x02, 0xFF}, 2, as_key, 0, 1000, 0))
        << "the key's sub-function, and no 27";
    EXPECT_TRUE(refused(seed, 2, as_key, 0, 1000, 0)) << "odd";
    EXPECT_TRUE(refused(key_for(0x03), 2, as_key, 0, 1000, 0))
        << "even, and another seed's";
    EXPECT_FALSE(refused({0x27, 0x02}, 2, as_key, 0, 1000, 0))
        << "its length is the ECU's to judge";
    {
        static ecuio_request_engine e;
        Ecu ecu;
        int64_t now = 0;
        entered(&e, &ecu, &now);
        e.gap_us = 800 * kMs;
        const int64_t window = 500 * kMs;
        seeded(&e, &ecu, &now, 0x03, window);
        const int64_t until = e.chans[0].key.until_us;
        ASSERT_GE(e.chans[0].next_send_us, until)
            << "the floor past the window";
        ASSERT_EQ(offer_key(&e, now, key_for(0x03)), ecuio_talk_offer::taken);
        EXPECT_EQ(ecuio_engine_next_event_us(&e, now), 0);
        EXPECT_EQ(step(&e, 0, &now, std::ref(ecu)), key_for(0x03));
        EXPECT_LT(now, until);
        EXPECT_EQ(taken(&e), ecuio_talk_end::answered);
        EXPECT_EQ(ecu.security.unlocked, 0x03);
    }
    {
        static ecuio_request_engine e;
        Ecu ecu;
        int64_t now = 0;
        entered(&e, &ecu, &now);
        e.gap_us = 800 * kMs;
        seeded(&e, &ecu, &now, 0x03, 500 * kMs);
        ASSERT_EQ(offer_key(&e, now, key_for(0x03)), ecuio_talk_offer::taken);
        now = e.chans[0].key.until_us;
        ASSERT_GT(e.chans[0].next_send_us, now) << "the floor past the window";
        EXPECT_EQ(ecuio_engine_due(&e, 0, now), ECUIO_ENGINE_NONE);
        EXPECT_EQ(taken(&e), ecuio_talk_end::lapsed);
    }
}

TEST(EngineTalkTest, ARequestPastTheTransportsBoundIsTooLong)
{
    Bytes pdu(ECUIO_ENGINE_PDU_MAX + 1, 0x00);
    pdu[0] = 0x22;
    ecuio_engine_talk_state t;
    ecuio_key_window w;
    const auto ask = [&](uint32_t len, uint32_t pdu_max) {
        return door(t, w, Bytes(pdu.begin(), pdu.begin() + len), 3,
                    ecuio_talk_kind::plain, 0, 0, pdu_max);
    };
    EXPECT_EQ(ask(8, ECUIO_ENGINE_PDU_SINGLE), ecuio_talk_offer::too_long);
    EXPECT_EQ(ask(61, ECUIO_ENGINE_PDU_MAX), ecuio_talk_offer::too_long);
    EXPECT_EQ(ask(61, 4095), ecuio_talk_offer::too_long)
        << "no transport's bound passes the engine's own";
    EXPECT_FALSE(t.offered);
    EXPECT_EQ(ask(7, ECUIO_ENGINE_PDU_SINGLE), ecuio_talk_offer::taken);
    EXPECT_EQ(ask(8, ECUIO_ENGINE_PDU_SINGLE), ecuio_talk_offer::too_long)
        << "whatever is under way: busy would invite the same offer again";
    t = ecuio_engine_talk_state{};
    EXPECT_EQ(ask(60, ECUIO_ENGINE_PDU_MAX), ecuio_talk_offer::taken);
    EXPECT_EQ(t.len, 60);
    static ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    EXPECT_EQ(e.pdu_max, ECUIO_ENGINE_PDU_SINGLE);
    EXPECT_EQ(ECUIO_ENGINE_PDU_SINGLE, 7u);
    EXPECT_EQ(ECUIO_ENGINE_PDU_MAX, 60u);
    EXPECT_EQ(offer(&e, {0x22, 0xD3, 0x01}, 3, 1), ecuio_talk_offer::refused)
        << "a channel the engine lacks";
}

TEST(EngineTalkTest, AClearWaitsP2StarAndTheReadAfterItItsOwnWait)
{
    static ecuio_request_engine e;
    engine(&e, 0);
    int64_t now = 5 * ECUIO_ENGINE_GAP_US;
    const Bytes clear = {0x14, 0xFF, 0xFF, 0xFF};
    ASSERT_EQ(ecuio_engine_offer_talk(
                  &e, 0, request(clear, 1, ecuio_talk_kind::closing, 0), now),
              ecuio_talk_offer::taken);
    int32_t r = ecuio_engine_due(&e, 0, now);
    ASSERT_EQ(r, ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&e, 0, r, true, now);
    EXPECT_EQ(e.chans[0].deadline_us - now, ECUIO_ENGINE_PENDING_WAIT_US);
    now += 368 * kMs;
    const Bytes yes = {0x54};
    EXPECT_EQ(ecuio_engine_on_frame(&e, 0, yes.data(), 1, now, nullptr),
              ecuio_reply::positive);
    EXPECT_EQ(taken(&e), ecuio_talk_end::answered);
    now += 5 * ECUIO_ENGINE_GAP_US;
    ASSERT_EQ(ecuio_engine_offer_talk(
                  &e, 0, request(kRow, 3, ecuio_talk_kind::plain, 0), now),
              ecuio_talk_offer::taken);
    r = ecuio_engine_due(&e, 0, now);
    ASSERT_EQ(r, ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&e, 0, r, true, now);
    EXPECT_EQ(e.chans[0].deadline_us - now, ECUIO_ENGINE_WAIT_US);
}

TEST(EngineTalkTest, ATalkWaitsExactlyTheTimeItAsksFor)
{
    static ecuio_request_engine e;
    engine(&e, 0);
    const int64_t now = 5 * ECUIO_ENGINE_GAP_US;
    ecuio_talk_request q = request(kRow, 3, ecuio_talk_kind::plain, 0);
    q.wait_us = 300 * kMs;
    ASSERT_EQ(ecuio_engine_offer_talk(&e, 0, q, now), ecuio_talk_offer::taken);
    const int32_t r = ecuio_engine_due(&e, 0, now);
    ASSERT_EQ(r, ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&e, 0, r, true, now);
    EXPECT_EQ(e.chans[0].deadline_us - now, 300 * kMs);
    {
        static ecuio_request_engine e;
        engine(&e, 0);
        int64_t now = 5 * ECUIO_ENGINE_GAP_US;
        EXPECT_EQ(ecuio_engine_next_event_us(&e, now), INT64_MAX)
            << "a channel with nothing to ask";
        EXPECT_FALSE(ecuio_engine_once_waiting(e.chans[0]));
        const Bytes talk = {0x22, 0xD3, 0x01};
        ASSERT_EQ(offer(&e, talk, 3), ecuio_talk_offer::taken);
        EXPECT_EQ(ecuio_engine_next_event_us(&e, now), 0)
            << "a worker waiting on the next event wakes for it";
        EXPECT_TRUE(ecuio_engine_once_waiting(e.chans[0]));
        const int32_t r = ecuio_engine_due(&e, 0, now);
        ASSERT_EQ(r, ECUIO_ENGINE_ONCE);
        EXPECT_TRUE(ecuio_engine_once_waiting(e.chans[0]))
            << "taken, not yet sent";
        ecuio_engine_sent(&e, 0, r, true, now);
        EXPECT_EQ(ecuio_engine_next_event_us(&e, now), ECUIO_ENGINE_WAIT_US)
            << "then its wait";
    }
}

namespace {
int64_t sent_talk(ecuio_request_engine* e, const Bytes& pdu, uint8_t echo,
                  ecuio_talk_kind kind, int64_t now)
{
    EXPECT_EQ(ecuio_engine_offer_talk(e, 0, request(pdu, echo, kind, 0), now),
              ecuio_talk_offer::taken);
    const int32_t r = ecuio_engine_due(e, 0, now);
    EXPECT_EQ(r, ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(e, 0, r, true, now);
    return now;
}
}

TEST(EngineTalkTest, AReadTalkAnswered78WithoutEndIsGivenUpAtTheBound)
{
    struct Case {
        Bytes pdu;
        uint8_t echo;
        ecuio_talk_kind kind;
        bool capped;
    };
    const Case cases[] = {
        {{0x22, 0xF1, 0x90}, 1, ecuio_talk_kind::dids, true},
        {{0x3E, 0x00}, 2, ecuio_talk_kind::probe, true},
        {{0x06, 0x21}, 2, ecuio_talk_kind::monitors, true},
        {kRow, 3, ecuio_talk_kind::plain, false},
    };
    for (const Case& k : cases) {
        SCOPED_TRACE(static_cast<int>(k.kind));
        static ecuio_request_engine e;
        engine(&e, 0);
        const int64_t sent =
            sent_talk(&e, k.pdu, k.echo, k.kind, 5 * ECUIO_ENGINE_GAP_US);
        const uint8_t pending[3] = {ECUIO_NEGATIVE_RESPONSE, k.pdu[0],
                                    ECUIO_NRC_RESPONSE_PENDING};
        int64_t now = sent + 5 * kMs;
        for (; now < sent + ECUIO_ENGINE_PENDING_MOST_US; now += 4990 * kMs) {
            ASSERT_FALSE(ecuio_engine_expire(&e, 0, now));
            ASSERT_EQ(ecuio_engine_on_frame(&e, 0, pending, 3, now, nullptr),
                      ecuio_reply::pending);
        }
        const int64_t bound = sent + ECUIO_ENGINE_PENDING_MOST_US;
        if (!k.capped) {
            EXPECT_GT(e.chans[0].deadline_us, bound)
                << "a conversation's talk keeps its own bound";
            continue;
        }
        EXPECT_EQ(e.chans[0].deadline_us, bound);
        EXPECT_FALSE(ecuio_engine_expire(&e, 0, bound - 1));
        EXPECT_TRUE(ecuio_engine_expire(&e, 0, bound));
        EXPECT_EQ(taken(&e), ecuio_talk_end::unanswered)
            << "the channel's one-shot is free again";
    }
}

TEST(EngineTalkTest, ADidReadIsAnsweredOnlyByA62NamingADidItAsked)
{
    static ecuio_request_engine e;
    engine(&e, 0);
    int64_t now = 5 * ECUIO_ENGINE_GAP_US;
    const auto frame = [&](const Bytes& f) {
        return ecuio_engine_on_frame(&e, 0, f.data(),
                                     static_cast<uint16_t>(f.size()),
                                     now += kMs, nullptr);
    };
    (void)sent_talk(&e, {0x22, 0xF1, 0x90}, 1, ecuio_talk_kind::dids, now);
    EXPECT_EQ(frame({0x62, 0xAA, 0xBB, 0x12, 0x34}), ecuio_reply::none)
        << "a late reply to another 22";
    EXPECT_EQ(taken(&e), ecuio_talk_end::none);
    EXPECT_EQ(frame({0x62, 0xF1, 0x90, 0x31}), ecuio_reply::positive);
    EXPECT_EQ(taken(&e), ecuio_talk_end::answered);

    now += 5 * ECUIO_ENGINE_GAP_US;
    (void)sent_talk(&e, {0x22, 0xF1, 0x90, 0xF1, 0x8C}, 1,
                    ecuio_talk_kind::dids, now);
    EXPECT_EQ(frame({0x62, 0xF1, 0x8C, 0x01}), ecuio_reply::positive)
        << "a module that dropped the first DID still names an asked one";
    EXPECT_EQ(taken(&e), ecuio_talk_end::answered);

    now += 5 * ECUIO_ENGINE_GAP_US;
    (void)sent_talk(&e, {0x22, 0xF1, 0x90}, 1, ecuio_talk_kind::dids, now);
    EXPECT_EQ(frame({0x62}), ecuio_reply::positive)
        << "a 62 too short to name a DID matches on the service";
    EXPECT_EQ(taken(&e), ecuio_talk_end::answered);
}
