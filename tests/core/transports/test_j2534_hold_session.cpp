
#include "j2534_hold_support.h"

using namespace j2534_hold_test;

namespace {
enum Since { recent, keepalive, near_s3, past_s3 };

struct Variant {
    const char* name;
    Since since;
    int taken;
    bool entering;
    uint8_t sid;
    int64_t keepalive_us = ECUIO_ENGINE_KEEPALIVE_US;
    bool part_written = false;
};

void next_beside_a_segmented_reply(const Variant& v, int32_t* r, uint8_t* sid,
                                   uint32_t* held)
{
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 2));
    ASSERT_TRUE(
        ecuio_engine_session(&e, ECUIO_SESSION_EXTENDED, v.keepalive_us));
    ASSERT_NO_FATAL_FAILURE(add_row(e, 0, {0x22, 0x1E, 0x00}));
    ASSERT_NO_FATAL_FAILURE(add_row(e, 1, {0x22, 0x1E, 0x80}));
    const int64_t now = 3000 * kMs;
    for (uint32_t c = 0; c < 2; ++c) {
        e.chans[c].session_step = ECUIO_SESSION_STATE_ENTERED;
    }
    ecuio_engine_channel& ch = e.chans[1];
    const int64_t since[] = {kMs, v.keepalive_us,
                             ECUIO_ENGINE_S3_US - J2534_HOLD_S3_MARGIN_US,
                             ECUIO_ENGINE_S3_US};
    ch.last_sent_us = now - since[v.since];
    if (v.entering) {
        ch.session_step = ECUIO_SESSION_STATE_ENTERING;
    }
    e.requests[0].reply_frames = 3;
    ecuio_engine_sent(&e, 0, 0, true, now - kMs);
    ch.identifying = v.taken == 1;
    ch.diagnosing = v.taken == 2;
    ch.scanning = v.taken == 3;
    ch.clearing = v.taken == 4;
    ch.talk.out = v.taken == 5;
    ch.part_written = v.part_written;
    if (v.taken >= 7) {
        ch.sessioning = true;
        ch.once.bytes[0] = 0x3E;
        ch.once.len = 2;
    }
    if (v.taken == 6 || v.taken == 7) {
        const uint8_t key[6] = {0x27, 0x02, 0x11, 0x22, 0x33, 0x44};
        ch.key.seed = 0x01;
        ch.key.until_us = v.entering ? 0 : ch.last_sent_us + 1500 * kMs;
        ecuio_talk_request q;
        q.pdu = key;
        q.len = 6;
        q.echo = 2;
        q.kind = ecuio_talk_kind::key;
        const int64_t offered = ch.last_sent_us + kMs / 2;
        ASSERT_EQ(ecuio_engine_talk(ch.talk, ch.key, e.pdu_max, q, offered),
                  v.entering ? ecuio_talk_offer::refused
                             : ecuio_talk_offer::taken);
    }
    j2534_hold hold;
    *held = 0;
    *r = j2534_hold_next(hold, &e, 1, now, held);
    *sid = ch.once.bytes[0];
    if (v.taken == 6 && !v.entering) {
        ecuio_talk_result settled;
        const bool lapsed = ecuio_engine_talk_take(ch.talk, &settled);
        EXPECT_EQ(lapsed, v.since >= near_s3) << v.name;
        if (lapsed) {
            EXPECT_EQ(settled.end, ecuio_talk_end::lapsed) << v.name;
        }
    }
}

} // namespace

TEST(J2534HoldTest, AHeldChannelsSessionRequestGoesThroughOnlyNearS3)
{
    const int64_t longest = ECUIO_ENGINE_KEEPALIVE_MAX_US;
    const Variant variants[] = {
        {"keep-alive due", keepalive, 0, false, 0},
        {"keep-alive due, S3 near", near_s3, 0, false, 0x3E},
        {"the longest keep-alive due", keepalive, 0, false, 0, longest},
        {"the longest keep-alive, S3 near", near_s3, 0, false, 0x3E, longest},
        {"not due", recent, 0, false, 0},
        {"identifying, S3 near", near_s3, 1, false, 0},
        {"diagnosing, S3 near", near_s3, 2, false, 0},
        {"scanning, S3 near", near_s3, 3, false, 0},
        {"clearing, S3 near", near_s3, 4, false, 0},
        {"talk out, S3 near", near_s3, 5, false, 0},
        {"a key in its window", recent, 6, false, 0},
        {"a key past its window, S3 near", near_s3, 6, false, 0x3E},
        {"entering", recent, 0, true, 0},
        {"entering, no key is taken", recent, 6, true, 0},
        {"entering, S3 passed", past_s3, 0, true, 0},
        {"S3 passed", past_s3, 0, false, 0x10},
        {"a key past its window, S3 passed", past_s3, 6, false, 0x10},
        {"a key past its window, 3E 00 taken, S3 near", near_s3, 7, false,
         0x3E},
        {"3E 00 taken", keepalive, 8, false, 0},
        {"part-written, S3 near", near_s3, 0, false, 0,
         ECUIO_ENGINE_KEEPALIVE_US, true},
        {"part-written, S3 passed", past_s3, 0, false, 0,
         ECUIO_ENGINE_KEEPALIVE_US, true},
    };
    for (const Variant& v : variants) {
        int32_t r = 0;
        uint8_t sid = 0;
        uint32_t held = 0;
        ASSERT_NO_FATAL_FAILURE(
            next_beside_a_segmented_reply(v, &r, &sid, &held));
        if (v.part_written) {
            EXPECT_EQ(r, ECUIO_ENGINE_NONE) << v.name << ": asked nothing";
        } else if (v.sid != 0) {
            ASSERT_EQ(r, ECUIO_ENGINE_ONCE) << v.name;
            EXPECT_EQ(sid, v.sid) << v.name;
            EXPECT_EQ(held, 0u) << v.name;
        } else {
            EXPECT_EQ(r, ECUIO_ENGINE_NONE) << v.name;
            EXPECT_EQ(held, 2u) << v.name;
        }
    }
}

TEST(J2534HoldTest, AHeldChannelsSessionGateIsAnEvent)
{
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 2));
    ASSERT_TRUE(ecuio_engine_session(&e, ECUIO_SESSION_EXTENDED,
                                     ECUIO_ENGINE_KEEPALIVE_US));
    ASSERT_NO_FATAL_FAILURE(add_row(e, 0, {0x22, 0x1E, 0x00}));
    ASSERT_NO_FATAL_FAILURE(add_row(e, 1, {0x22, 0x1E, 0x80}));
    const int64_t now = 6000 * kMs;
    for (uint32_t c = 0; c < 2; ++c) {
        e.chans[c].session_step = ECUIO_SESSION_STATE_ENTERED;
    }
    const int64_t gate = ECUIO_ENGINE_S3_US - J2534_HOLD_S3_MARGIN_US;
    const int64_t in = ECUIO_ENGINE_WAIT_US / 4;
    e.chans[1].last_sent_us = now - gate + in;
    e.requests[0].reply_frames = 3;
    ecuio_engine_sent(&e, 0, 0, true, now);
    j2534_hold hold;
    uint32_t held = 0;
    ASSERT_EQ(j2534_hold_next(hold, &e, 1, now, &held), ECUIO_ENGINE_NONE);
    ASSERT_EQ(held, 2u);
    j2534_hold_pass_end(hold, held);
    EXPECT_EQ(j2534_hold_next_event_us(hold, &e, now), in)
        << "the gate, ahead of channel 0's wait";
    held = 0;
    const int32_t r = j2534_hold_next(hold, &e, 1, now + in, &held);
    ASSERT_EQ(r, ECUIO_ENGINE_ONCE);
    EXPECT_EQ(e.chans[1].once.bytes[0], 0x3E);
    EXPECT_LT(gate, ECUIO_ENGINE_S3_LATE_US) << "before the re-entry";
}
