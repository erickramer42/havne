#include "engine_talk_support.h"

using namespace engine_talk_test;

namespace {

ecuio_talk_offer offer_write(ecuio_request_engine* e, const Bytes& pdu,
                             uint8_t echo, uint32_t c = 0)
{
    return ecuio_engine_offer_talk(
        e, c, request(pdu, echo, ecuio_talk_kind::write, 0), 0);
}

Bytes block(uint8_t counter, uint32_t len)
{
    Bytes b(len);
    b[0] = 0x36;
    b[1] = counter;
    for (uint32_t k = 2; k < len; ++k) {
        b[k] = static_cast<uint8_t>(k * 13 + 5);
    }
    return b;
}

void writing(ecuio_request_engine* e, uint32_t channels = 1)
{
    ASSERT_TRUE(ecuio_engine_init(e, channels));
    e->pdu_max = ECUIO_ENGINE_PDU_MAX;
    e->write_max = ECUIO_ENGINE_WRITE_MAX;
}

} // namespace

TEST(EngineTalkTest, AClosingModuleHandsBackAnIdentifyingOrScanningOneShot)
{
    for (const bool identifying : {true, false}) {
        static ecuio_request_engine e;
        writing(&e);
        e.chans[0].module_state = ECUIO_MODULE_STATE_CLOSING;
        e.chans[0].identifying = identifying;
        e.chans[0].scanning = !identifying;
        EXPECT_EQ(ecuio_engine_due_closing(&e, 0, 0), ECUIO_ENGINE_ONCE)
            << identifying;
    }
    {
        static ecuio_request_engine e;
        writing(&e, 2);
        ASSERT_EQ(offer_write(&e, block(1, 600), 2, 0),
                  ecuio_talk_offer::taken);
        EXPECT_EQ(offer_write(&e, block(1, 3), 2, 1), ecuio_talk_offer::busy)
            << "the engine holds one write's bytes";
        EXPECT_EQ(offer(&e, {0x22, 0xD3, 0x01}, 3, 1), ecuio_talk_offer::taken)
            << "another channel's plain talk";
        ASSERT_EQ(ecuio_engine_due(&e, 0, 0), ECUIO_ENGINE_ONCE);
        ecuio_engine_sent(&e, 0, ECUIO_ENGINE_ONCE, false, 0);
        EXPECT_EQ(offer_write(&e, block(1, 3), 2, 1), ecuio_talk_offer::busy)
            << "settled and not yet taken";
        ASSERT_EQ(taken(&e), ecuio_talk_end::unsent);
        ecuio_talk_result r;
        ASSERT_FALSE(ecuio_engine_talk_take(e.chans[1].talk, &r));
        ASSERT_TRUE(ecuio_talk_withdraw(e.chans[1].talk));
        EXPECT_EQ(offer_write(&e, block(1, 3), 2, 1), ecuio_talk_offer::taken);
    }
    {
        static ecuio_request_engine e;
        writing(&e, 2);
        e.write_max = 600;
        ASSERT_EQ(offer_write(&e, block(1, 600), 2, 0),
                  ecuio_talk_offer::taken);
        EXPECT_EQ(offer_write(&e, block(1, 601), 2, 1),
                  ecuio_talk_offer::too_long);
        EXPECT_EQ(offer_write(&e, {0x2E, 0xF1, 0x90, 0x00}, 2, 1),
                  ecuio_talk_offer::refused);
        EXPECT_EQ(offer_write(&e, block(1, 3), 2, 1), ecuio_talk_offer::busy);
    }
}

TEST(EngineTalkTest, NoTesterPresentGoesBeforeAnUnansweredWriteIsTaken)
{
    static ecuio_request_engine e;
    writing(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    int64_t now = 0;
    ecuio_engine_session_handed(&e, 0, now);
    const Bytes first = block(1, 3);
    ecuio_talk_request q = request(first, 2, ecuio_talk_kind::write, 0);
    q.wait_us = static_cast<int32_t>(ECUIO_ENGINE_KEEPALIVE_US + kMs);
    ASSERT_EQ(ecuio_engine_offer_talk(&e, 0, q, now), ecuio_talk_offer::taken);
    ASSERT_EQ(ecuio_engine_due(&e, 0, now), ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&e, 0, ECUIO_ENGINE_ONCE, true, now);
    now = e.chans[0].deadline_us;
    (void)ecuio_engine_expire(&e, 0, now);
    EXPECT_FALSE(ecuio_engine_keepalive_due(&e, 0, now))
        << "the run judges the silence before anything else is sent";
    ASSERT_EQ(taken(&e), ecuio_talk_end::unanswered);
    EXPECT_TRUE(ecuio_engine_keepalive_due(&e, 0, now));
    {
        static ecuio_request_engine e;
        writing(&e);
        e.write_max = 0;
        EXPECT_EQ(offer_write(&e, block(1, 3), 2), ecuio_talk_offer::too_long)
            << "a transport that sends none (ELM327)";
        e.write_max = 1026;
        EXPECT_EQ(offer_write(&e, block(1, 1027), 2),
                  ecuio_talk_offer::too_long);
        EXPECT_EQ(offer_write(&e, block(1, 1026), 2), ecuio_talk_offer::taken);
        EXPECT_EQ(e.chans[0].talk.wide_len, 1026u);

        ecuio_engine_talk_state t;
        ecuio_key_window w;
        static uint8_t wide[ECUIO_ENGINE_WRITE_MAX + 1];
        EXPECT_EQ(
            ecuio_engine_talk(t, w, ECUIO_ENGINE_PDU_MAX,
                              request(block(1, ECUIO_ENGINE_WRITE_MAX + 1), 2,
                                      ecuio_talk_kind::write, 0),
                              0, wide, ECUIO_ENGINE_WRITE_MAX + 1),
            ecuio_talk_offer::too_long)
            << "no transport's bound passes ISO-TP's";
        EXPECT_EQ(door(t, w, block(1, 3), 2, ecuio_talk_kind::write),
                  ecuio_talk_offer::too_long)
            << "no buffer, no write";
        EXPECT_EQ(door(t, w, block(1, ECUIO_ENGINE_PDU_MAX + 1), 2),
                  ecuio_talk_offer::refused)
            << "a plain talk never carries a 36";
    }
    {
        static ecuio_request_engine e;
        writing(&e);
        const auto fresh = [&](const Bytes& pdu, uint8_t echo) {
            ecuio_engine_talk_state saved = e.chans[0].talk;
            const ecuio_talk_offer r = offer_write(&e, pdu, echo);
            e.chans[0].talk = saved;
            return r;
        };
        const Bytes download = {0x34, 0x00, 0x44, 0x00, 0x0F, 0x00,
                                0x00, 0x00, 0x00, 0x04, 0x00};
        EXPECT_EQ(fresh(download, 1), ecuio_talk_offer::taken);
        EXPECT_EQ(fresh({0x37}, 1), ecuio_talk_offer::taken);
        EXPECT_EQ(fresh({0x31, 0x01, 0x02, 0x01}, 3), ecuio_talk_offer::taken);
        for (const Bytes& q :
             {Bytes{0x31, 0x02, 0x02, 0x01}, Bytes{0x31, 0x03, 0x02, 0x01},
              Bytes{0x11, 0x01}, Bytes{0x2E, 0xF1, 0x90, 0x00},
              Bytes{0x23, 0x14}, Bytes{0x35, 0x00, 0x44}, Bytes{0x27, 0x01},
              Bytes{0x10, 0x02}, Bytes{0x3D, 0x14}}) {
            EXPECT_EQ(fresh(q, 1), ecuio_talk_offer::refused)
                << std::hex << int{q[0]} << " " << int{q[1]};
        }
        EXPECT_EQ(fresh({0x31, 0x01, 0x02, 0x01}, 4), ecuio_talk_offer::refused)
            << "an echo past 3";
        e.chans[0].functional = true;
        EXPECT_EQ(fresh(block(1, 3), 2), ecuio_talk_offer::refused)
            << "a functional channel's";
        e.chans[0].functional = false;
        const Bytes programming = {0x10, 0x02};
        const auto session = [&] {
            ecuio_engine_talk_state saved = e.chans[0].talk;
            const ecuio_talk_offer r = ecuio_engine_offer_talk(
                &e, 0, request(programming, 2, ecuio_talk_kind::session, 0), 0);
            e.chans[0].talk = saved;
            return r;
        };
        EXPECT_EQ(session(), ecuio_talk_offer::taken);
        e.chans[0].unpaired = true;
        EXPECT_EQ(session(), ecuio_talk_offer::refused)
            << "an unpaired channel's session";
        EXPECT_EQ(fresh(block(1, 3), 2), ecuio_talk_offer::refused)
            << "an unpaired channel's write";
        for (const ecuio_talk_kind kind :
             {ecuio_talk_kind::seed, ecuio_talk_kind::key,
              ecuio_talk_kind::closing}) {
            ecuio_engine_talk_state saved = e.chans[0].talk;
            EXPECT_EQ(ecuio_engine_offer_talk(
                          &e, 0, request(programming, 2, kind, 0), 0),
                      ecuio_talk_offer::refused)
                << "an unpaired channel's kind " << static_cast<int>(kind);
            e.chans[0].talk = saved;
        }
        ecuio_engine_talk_state saved = e.chans[0].talk;
        EXPECT_EQ(ecuio_engine_offer_talk(
                      &e, 0,
                      request(Bytes{0x22, 0xF1, 0x90}, 3,
                              ecuio_talk_kind::plain, 0),
                      0),
                  ecuio_talk_offer::taken)
            << "an unpaired channel's read";
        e.chans[0].talk = saved;
    }
}
