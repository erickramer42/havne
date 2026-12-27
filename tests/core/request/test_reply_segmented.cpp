
#include <gtest/gtest.h>

#include "../../../core/src/request/request_engine.h"

#include <cstdint>
#include <cstring>
#include <ios>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;
constexpr int64_t kMs = 1000;

int32_t ask(ecuio_request_engine* e, uint32_t c, int64_t now,
            const Bytes& reply)
{
    const int32_t r = ecuio_engine_due(e, c, now);
    EXPECT_NE(r, ECUIO_ENGINE_NONE);
    if (r == ECUIO_ENGINE_NONE) {
        return r;
    }
    ecuio_engine_sent(e, c, r, true, now);
    if (!reply.empty()) {
        (void)ecuio_engine_on_frame(e, c, reply.data(),
                                    static_cast<uint16_t>(reply.size()),
                                    now + 4 * kMs, nullptr);
    }
    return r;
}

Bytes did_reply(uint16_t did, size_t n)
{
    Bytes b = {0x62, static_cast<uint8_t>(did >> 8), static_cast<uint8_t>(did)};
    b.insert(b.end(), n, uint8_t{0x2A});
    return b;
}

bool segmented(const ecuio_request_engine& e, int32_t r)
{
    return ecuio_engine_reply_segmented(&e, 0, r);
}

ecuio_signal_def_t def(uint32_t key, uint8_t key_len, uint16_t at, uint8_t bits,
                       uint8_t off = 0, uint16_t text = 0)
{
    ecuio_signal_def_t d = {};
    d.message_id = 0x7E8;
    d.mux_length = key_len;
    d.mux_key = key;
    d.kind =
        static_cast<uint8_t>(bits == 0 ? ECUIO_VALUE_TEXT : ECUIO_VALUE_UINT);
    d.byte_order = off != 0 ? ECUIO_BYTE_ORDER_LE : ECUIO_BYTE_ORDER_BE;
    d.start_byte = at;
    d.bit_offset = off;
    d.bit_length = bits;
    d.byte_length = text;
    d.scale = 1.0;
    return d;
}

ecuio_signal_set_t set_of(const std::vector<ecuio_signal_def_t>& defs)
{
    ecuio_signal_set_t s = {};
    s.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    s.count = static_cast<uint32_t>(defs.size());
    s.defs = defs.data();
    return s;
}
} // namespace

TEST(RequestEngineTest, ALateReplyTeachesItsRowsFrames)
{
    const std::vector<ecuio_signal_def_t> defs = {
        def(0x621E01, 3, 3, 0, 0, 10),
        def(0x621E02, 3, 3, 16),
        def(0x4168, 2, 3, 8),
        def(0x410C, 2, 2, 16),
        def(0x4106, 2, 2, 8),
    };
    const ecuio_signal_set_t set = set_of(defs);
    const uint32_t rx = 0x7E8;
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    ASSERT_TRUE(ecuio_engine_derive(&e, &set, &rx, 1, nullptr));
    const auto late = [&e](const Bytes& reply, int64_t at) {
        return ecuio_engine_on_frame(&e, 0, reply.data(),
                                     static_cast<uint16_t>(reply.size()), at,
                                     nullptr);
    };

    int64_t now = 0;
    ASSERT_EQ(ask(&e, 0, now, {}), 0);
    now += ECUIO_ENGINE_WAIT_US;
    ASSERT_TRUE(ecuio_engine_expire(&e, 0, now));
    ASSERT_FALSE(segmented(e, 0)) << "its wait ran out: one frame";
    EXPECT_EQ(late(did_reply(0x1E01, 10), now + kMs), ecuio_reply::none);
    EXPECT_EQ(e.requests[0].reply_frames, 2u) << "nothing out";
    EXPECT_TRUE(segmented(e, 0));

    now += 100 * kMs;
    ASSERT_EQ(ask(&e, 0, now, {}), 1);
    EXPECT_EQ(late(did_reply(0x1E01, 4), now + kMs), ecuio_reply::none);
    EXPECT_EQ(e.requests[0].reply_frames, 1u) << "another row out";
    EXPECT_EQ(e.chans[0].outstanding, 1) << "the row out is still out";
    EXPECT_EQ(late(did_reply(0x1E7F, 10), now + kMs), ecuio_reply::none);
    EXPECT_EQ(e.requests[1].reply_frames, 0u) << "a DID of no row";

    ASSERT_TRUE(ecuio_engine_expire(&e, 0, now + ECUIO_ENGINE_WAIT_US));
    Bytes pid68 = {0x41, 0x68};
    pid68.insert(pid68.end(), 7u, uint8_t{0x2A});
    EXPECT_EQ(late(pid68, now + ECUIO_ENGINE_WAIT_US), ecuio_reply::none);
    EXPECT_EQ(e.requests[2].reply_frames, 2u) << "a PID at J1979's length";
    const Bytes pack = {0x41, 0x0C, 0x1A, 0xF8, 0x68, 0x2A};
    EXPECT_EQ(late(pack, now + ECUIO_ENGINE_WAIT_US), ecuio_reply::none);
    EXPECT_EQ(e.requests[3].reply_frames, 0u) << "a pack's reply";
    const Bytes trim = {0x41, 0x06, 0x82};
    EXPECT_EQ(late(trim, now + ECUIO_ENGINE_WAIT_US), ecuio_reply::none);
    EXPECT_EQ(e.requests[4].reply_frames, 1u)
        << "a trim's one byte, from a car without bank 3";

    e.requests[0].reply_frames = 1;
    ecuio_engine_channel& ch = e.chans[0];
    ch.pack = ecuio_request{};
    ch.pack.bytes[0] = 0x01;
    ch.pack.bytes[1] = 0x0C;
    ch.pack.bytes[2] = 0x68;
    ch.pack.len = 3;
    ch.pack_rows[0] = 3;
    ch.pack_rows[1] = 2;
    ch.pack_count = 2;
    ch.outstanding = ECUIO_ENGINE_PACK;
    now += 2 * ECUIO_ENGINE_WAIT_US;
    ch.deadline_us = now + ECUIO_ENGINE_WAIT_US;
    EXPECT_EQ(late(did_reply(0x1E01, 10), now + kMs), ecuio_reply::none);
    EXPECT_EQ(e.requests[0].reply_frames, 2u) << "a pack out";
    EXPECT_EQ(ch.outstanding, ECUIO_ENGINE_PACK) << "the pack is still out";
    const Bytes own = {0x41, 0x0C, 0x1A, 0xF8};
    (void)late(own, now + 2 * kMs);
    EXPECT_EQ(e.requests[3].reply_frames, 0u) << "a 41 is the pack's own";
    {
        ecuio_engine_talk_state t;
        for (const ecuio_talk_kind k :
             {ecuio_talk_kind::plain, ecuio_talk_kind::read,
              ecuio_talk_kind::check, ecuio_talk_kind::write,
              ecuio_talk_kind::session, ecuio_talk_kind::closing}) {
            t.kind = k;
            EXPECT_TRUE(ecuio_engine_talk_segmented(t)) << int(k);
        }
        t.kind = ecuio_talk_kind::key;
        EXPECT_FALSE(ecuio_engine_talk_segmented(t))
            << "67 and its sub-function";
        t.kind = ecuio_talk_kind::seed;
        for (const uint16_t len : {uint16_t{0}, uint16_t{7}, uint16_t{8}}) {
            t.reply_len = len;
            EXPECT_EQ(ecuio_engine_talk_segmented(t), len != 7) << len;
        }
    }
    {
        ecuio_request_engine e;
        ASSERT_TRUE(ecuio_engine_init(&e, 1));
        ecuio_engine_identify(&e);
        ecuio_engine_diagnose(&e, nullptr);
        int64_t now = 0;
        uint32_t idents = 0;
        uint32_t diags = 0;
        for (int i = 0; i < 40 && (e.chans[0].ident_pending > 0 ||
                                   e.chans[0].diag_pending > 0);
             ++i, now += 100 * kMs) {
            const int32_t r = ecuio_engine_due(&e, 0, now);
            ASSERT_EQ(r, ECUIO_ENGINE_ONCE) << "item " << i;
            ASSERT_TRUE(e.chans[0].identifying || e.chans[0].diagnosing);
            idents += e.chans[0].identifying ? 1u : 0u;
            diags += e.chans[0].diagnosing ? 1u : 0u;
            EXPECT_TRUE(segmented(e, ECUIO_ENGINE_ONCE)) << "item " << i;
            e.chans[0].talk.out = true;
            e.chans[0].talk.kind = ecuio_talk_kind::key;
            EXPECT_FALSE(segmented(e, ECUIO_ENGINE_ONCE)) << "a talk's own";
            e.chans[0].talk = ecuio_engine_talk_state{};
            ecuio_engine_sent(&e, 0, r, true, now);
            const uint8_t sid = e.chans[0].once.bytes[0];
            const Bytes refused = {0x7F, sid, 0x31};
            (void)ecuio_engine_on_frame(&e, 0, refused.data(), 3, now + 4 * kMs,
                                        nullptr);
        }
        EXPECT_EQ(idents, ECUIO_IDENT_COUNT);
        EXPECT_GT(diags, 0u);

        for (const uint16_t did : {uint16_t{0xF190}, uint16_t{0x1E20}}) {
            ecuio_request_engine scan;
            ASSERT_TRUE(ecuio_engine_init(&scan, 1));
            ASSERT_TRUE(ecuio_engine_scan_add(&scan, 0, did));
            ASSERT_EQ(ecuio_engine_due(&scan, 0, 0), ECUIO_ENGINE_ONCE);
            ASSERT_TRUE(scan.chans[0].scanning);
            EXPECT_EQ(ecuio_engine_reply_segmented(&scan, 0, ECUIO_ENGINE_ONCE),
                      did == 0xF190)
                << std::hex << did;
        }

        ecuio_request_engine walk;
        ASSERT_TRUE(ecuio_engine_init(&walk, 1));
        const uint8_t pid[2] = {0x01, 0x0C};
        ASSERT_EQ(ecuio_engine_add(&walk, 0, pid, 2),
                  ecuio_engine_add_result::added);
        ecuio_engine_probe(&walk);
        ASSERT_EQ(ecuio_engine_due(&walk, 0, 0), ECUIO_ENGINE_ONCE);
        ASSERT_TRUE(walk.chans[0].walking);
        EXPECT_FALSE(ecuio_engine_reply_segmented(&walk, 0, ECUIO_ENGINE_ONCE));
    }
}

TEST(RequestEngineTest, ARowNotYetAnsweredIsJudgedByItsDefsAndJ1979)
{
    {
        SCOPED_TRACE("a row not yet answered is judged by its defs and j1979");
        const std::vector<ecuio_signal_def_t> defs = {
            def(0x621E00, 3, 3, 16), def(0x621E01, 3, 3, 0, 0, 10),
            def(0x621E02, 3, 3, 0),  def(0x621E03, 3, 3, 8),
            def(0x621E04, 3, 3, 32), def(0x621E05, 3, 6, 8, 4),
            def(0x621E03, 3, 4, 32), def(0x410C, 2, 2, 16),
            def(0x4168, 2, 3, 8),    def(0x4196, 2, 2, 8),
        };
        const bool expected[] = {false, true,  true, true, false,
                                 true,  false, true, false};
        const ecuio_signal_set_t set = set_of(defs);
        const uint32_t rx = 0x7E8;
        std::vector<uint32_t> rows(defs.size());
        ecuio_derived derived;
        ASSERT_EQ(ecuio_engine_plan(&set, &rx, 1, rows.data(), &derived),
                  ecuio_plan_result::ok);
        ASSERT_EQ(derived.total, 9u);
        ecuio_request_engine e;
        ASSERT_TRUE(ecuio_engine_init(&e, 1, derived.total + 1));
        ASSERT_TRUE(ecuio_engine_derive_planned(&e, &set, &rx, 1, rows.data()));
        ecuio_request_engine derives;
        ASSERT_TRUE(ecuio_engine_init(&derives, 1, derived.total));
        ASSERT_TRUE(ecuio_engine_derive(&derives, &set, &rx, 1, nullptr));
        ASSERT_EQ(derives.count, derived.total);
        EXPECT_EQ(std::memcmp(derives.requests.data(), e.requests.data(),
                              derived.total * sizeof(ecuio_request)),
                  0);
        for (int32_t r = 0; r < 9; ++r) {
            EXPECT_EQ(segmented(e, r), expected[r]) << "row " << r;
        }

        const uint8_t did[3] = {0x22, 0x1E, 0x10};
        ASSERT_EQ(ecuio_engine_add(&e, 0, did, 3),
                  ecuio_engine_add_result::added);
        EXPECT_FALSE(segmented(e, 9)) << "a row with no def";
        EXPECT_FALSE(segmented(e, ECUIO_ENGINE_NONE));
        EXPECT_FALSE(segmented(e, 10));
    }
    {
        SCOPED_TRACE("a wait run out or an answer outweighs the defs");
        const std::vector<ecuio_signal_def_t> defs = {
            def(0x621E01, 3, 3, 0, 0, 10), def(0x621E02, 3, 3, 0, 0, 10)};
        const ecuio_signal_set_t set = set_of(defs);
        const uint32_t rx = 0x7E8;
        ecuio_request_engine e;
        ASSERT_TRUE(ecuio_engine_init(&e, 1));
        ASSERT_TRUE(ecuio_engine_derive(&e, &set, &rx, 1, nullptr));
        ASSERT_TRUE(segmented(e, 0));
        ASSERT_TRUE(segmented(e, 1));

        int64_t now = 0;
        ASSERT_EQ(ask(&e, 0, now, {}), 0);
        EXPECT_TRUE(segmented(e, 0)) << "a first ask out";
        now += ECUIO_ENGINE_WAIT_US;
        ASSERT_TRUE(ecuio_engine_expire(&e, 0, now));
        EXPECT_EQ(e.requests[0].reply_frames, 1u);
        EXPECT_FALSE(segmented(e, 0));

        now += 100 * kMs;
        ASSERT_EQ(ask(&e, 0, now, did_reply(0x1E02, 4)), 1);
        EXPECT_FALSE(segmented(e, 1)) << "answered in one frame";
        now += 100 * kMs;
        ASSERT_EQ(ask(&e, 0, now, did_reply(0x1E01, 10)), 0);
        EXPECT_TRUE(segmented(e, 0)) << "answered in two";
    }
    {
        SCOPED_TRACE("a recovery takes back a wait run out before any answer");
        const std::vector<ecuio_signal_def_t> defs = {
            def(0x621E01, 3, 3, 0, 0, 10), def(0x621E02, 3, 3, 0, 0, 10)};
        const ecuio_signal_set_t set = set_of(defs);
        const uint32_t rx = 0x7E8;
        ecuio_request_engine e;
        ASSERT_TRUE(ecuio_engine_init(&e, 1));
        ASSERT_TRUE(ecuio_engine_derive(&e, &set, &rx, 1, nullptr));
        int64_t now = 0;
        ASSERT_EQ(ask(&e, 0, now, {}), 0);
        now += ECUIO_ENGINE_WAIT_US;
        ASSERT_TRUE(ecuio_engine_expire(&e, 0, now));
        ASSERT_FALSE(segmented(e, 0)) << "its wait ran out: one frame";
        now += 100 * kMs;
        ASSERT_EQ(ask(&e, 0, now, did_reply(0x1E02, 4)), 1);
        ASSERT_FALSE(segmented(e, 1)) << "answered in one frame";

        ecuio_engine_rescan(&e);
        EXPECT_TRUE(segmented(e, 0)) << "the defs judge it again";
        EXPECT_EQ(e.requests[0].reply_frames, 0u);
        EXPECT_FALSE(segmented(e, 1)) << "an answer stays";

        now += 100 * kMs;
        ASSERT_EQ(ask(&e, 0, now, {}), 0);
        now += ECUIO_ENGINE_WAIT_US;
        ASSERT_TRUE(ecuio_engine_expire(&e, 0, now));
        ASSERT_FALSE(segmented(e, 0));
        ecuio_engine_forget_ran_out(&e, 0);
        EXPECT_TRUE(segmented(e, 0)) << "its module woke";
        EXPECT_FALSE(segmented(e, 1));

        now += 100 * kMs;
        ASSERT_EQ(ask(&e, 0, now, did_reply(0x1E02, 4)), 1);
        now += 100 * kMs;
        ASSERT_EQ(ask(&e, 0, now, {}), 0);
        now += ECUIO_ENGINE_WAIT_US;
        ASSERT_TRUE(ecuio_engine_expire(&e, 0, now));
        const Bytes late = did_reply(0x1E01, 4);
        (void)ecuio_engine_on_frame(&e, 0, late.data(),
                                    static_cast<uint16_t>(late.size()),
                                    now + kMs, nullptr);
        ecuio_engine_rescan(&e);
        EXPECT_EQ(e.requests[0].reply_frames, 1u) << "the late answer stays";
    }
    {
        ecuio_request_engine e;
        ASSERT_TRUE(ecuio_engine_init(&e, 1));
        e.pack = true;
        ecuio_engine_channel& ch = e.chans[0];
        for (const uint8_t pid :
             {uint8_t{0x0C}, uint8_t{0x0D}, uint8_t{0x05}}) {
            const uint8_t q[2] = {0x01, pid};
            ASSERT_EQ(ecuio_engine_add(&e, 0, q, 2),
                      ecuio_engine_add_result::added);
            ch.supported[(pid - 1) / 8] |=
                static_cast<uint8_t>(0x80u >> ((pid - 1) % 8));
            ch.pid_len[pid] = static_cast<uint8_t>(ECUIO_OBD2_PID_BYTES[pid]);
            for (int k = 0; k < 3; ++k) {
                ecuio_engine_row_ran_out(e.requests[e.count - 1]);
            }
        }
        ASSERT_EQ(ecuio_engine_due(&e, 0, 0), ECUIO_ENGINE_PACK);
        ASSERT_EQ(ch.pack_count, 3u);
        ecuio_engine_sent(&e, 0, ECUIO_ENGINE_PACK, true, 0);
        const Bytes two = {0x41, 0x0C, 0x1A, 0xF8, 0x0D, 0x32};
        ASSERT_EQ(ecuio_engine_on_frame(&e, 0, two.data(),
                                        static_cast<uint16_t>(two.size()),
                                        4 * kMs, nullptr),
                  ecuio_reply::positive);
        for (uint32_t i = 0; i < 2; ++i) {
            EXPECT_EQ(e.requests[i].ran_out, 0u) << i;
            EXPECT_EQ(e.requests[i].reply_frames, 1u) << i;
        }
        EXPECT_EQ(e.requests[2].ran_out, 3u) << "its record never came";
    }
    {
        ecuio_request q{};
        uint32_t eighths = 0;
        for (uint32_t k = 1; k <= 600; ++k) {
            ecuio_engine_row_ran_out(q);
            ASSERT_EQ(q.reply_frames, 1u);
            ASSERT_NE(q.ran_out, 0u) << k;
            ASSERT_EQ(q.ran_out, k <= 255 ? k : 128 + (k - 256) % 128) << k;
            eighths += q.ran_out % 8 == 0 ? 1u : 0u;
        }
        EXPECT_EQ(eighths, 600u / 8);
        ecuio_engine_row_frames(q, 3);
        EXPECT_EQ(q.ran_out, 0u);
        ecuio_engine_row_ran_out(q);
        EXPECT_EQ(q.reply_frames, 3u) << "an answered row keeps its frames";
        EXPECT_EQ(q.ran_out, 0u);
    }
}
