#include "case_rows.h"
#include "module_codes_support.h"
#include "test_obd2_support.h"

#include <algorithm>

namespace {

using module_codes_test::codes_reply;
using module_codes_test::codes_under;

Bytes with_codes(const Bytes& req)
{
    const Bytes r = codes_reply(req);
    return r.empty() ? fake_reply(req) : r;
}

Bytes stopped_with_codes(const Bytes& req)
{
    if (req == Bytes{0x01, 0x0C}) {
        return {0x41, 0x0C, 0x00, 0x00};
    }
    return with_codes(req);
}

std::vector<Bytes> requests_of(const std::vector<SentRequest>& sent)
{
    std::vector<Bytes> out;
    for (const SentRequest& s : sent) {
        out.push_back(s.bytes);
    }
    return out;
}

/* Channel c's one-shot taken and sent at now: its bytes */
Bytes send_once(ecuio_request_engine* e, uint32_t c, int64_t now)
{
    EXPECT_EQ(ecuio_engine_due(e, c, now), ECUIO_ENGINE_ONCE);
    const ecuio_request& q = ecuio_engine_request_of(e, c, ECUIO_ENGINE_ONCE);
    const Bytes b(q.bytes, q.bytes + q.len);
    ecuio_engine_sent(e, c, ECUIO_ENGINE_ONCE, true, now);
    return b;
}

ecuio_reply answer(ecuio_request_engine* e, uint32_t c, const Bytes& reply,
                   int64_t now)
{
    return ecuio_engine_on_frame(
        e, c, reply.data(), static_cast<uint16_t>(reply.size()), now, nullptr);
}

const Bytes kCountAf = {0x19, 0x01, 0xAF};
const Bytes kListAf = {0x19, 0x02, 0xAF};

CASE_ROWS(read_asks, DiagnosticsFx);

CASE_ROW(read_asks, other_one_shots_still_match_their_whole_request, fixture)
{
    static ecuio_request_engine e;
    ecuio_engine_init(&e, 1);
    ASSERT_TRUE(ecuio_engine_scan_add(&e, 0, 0x1E1C));
    ASSERT_EQ(send_once(&e, 0, 0), (Bytes{0x22, 0x1E, 0x1C}));
    EXPECT_EQ(answer(&e, 0, {0x62, 0x1E, 0x1D, 0x12}, 4 * kMs),
              ecuio_reply::none)
        << "byte 2 differs: another DID's";
    EXPECT_EQ(answer(&e, 0, {0x62, 0x1E, 0x1C, 0x12}, 5 * kMs),
              ecuio_reply::positive);
}

CASE_ROW(read_asks, a_call_during_a_read_is_taken_when_it_ends, fixture)
{
    static ecuio_request_engine e;
    ecuio_engine_init(&e, 1);
    ecuio_engine_read_codes(&e, 0, 0, 1);
    int64_t now = 0;
    (void)send_once(&e, 0, now);
    (void)answer(&e, 0, codes_reply(kCountAf), now + 4 * kMs);
    now = std::max(now + 5 * kMs, e.chans[0].next_send_us);
    ASSERT_EQ(send_once(&e, 0, now), kListAf);
    ecuio_engine_read_codes(&e, 0, 0xFF, 2);
    (void)answer(&e, 0, codes_reply(kListAf), now + 4 * kMs);
    const ecuio_module_codes_t& r = e.chans[0].codes.report;
    EXPECT_NE(r.flags & ECUIO_MODULE_CODES_COMPLETE, 0u);
    EXPECT_EQ(r.read_id, 1u);
    EXPECT_EQ(r.mask, 0xAF);
    EXPECT_EQ(r.held, 4u);
    now = std::max(now + 5 * kMs, e.chans[0].next_send_us);
    EXPECT_EQ(requests_of(drive(&e, &now, with_codes)),
              (std::vector<Bytes>{{0x19, 0x01, 0xFF}, {0x19, 0x02, 0xFF}}));
    EXPECT_NE(r.flags & ECUIO_MODULE_CODES_COMPLETE, 0u);
    EXPECT_EQ(r.read_id, 2u);
    EXPECT_EQ(r.mask, 0xFF);
    EXPECT_EQ(r.held, 5u);
    EXPECT_EQ(r.generation, 6u);
}

CASE_ROWS(clear_reads, DiagnosticsFx);

CASE_ROW(clear_reads, the_read_goes_after_a_clear_and_ahead_of_identification,
         fixture)
{
    static ecuio_request_engine e;
    ecuio_engine_init(&e, 1);
    e.rpm_module = 0;
    ecuio_engine_diagnose(&e, ecuio_obd2_signal_set());
    int64_t now = 0;
    (void)drive(&e, &now, fake_reply);
    ecuio_channel_diagnostics_t d;
    ecuio_engine_diagnostics(&e, 0, &d);
    ASSERT_TRUE(ecuio_engine_clear(&e, 0, d.generation));
    ecuio_engine_read_codes(&e, 0, 0, 1);
    ecuio_engine_identify(&e);
    const std::vector<Bytes> sent =
        requests_of(drive(&e, &now, stopped_with_codes));
    ASSERT_GE(sent.size(), 5u);
    EXPECT_EQ(sent[0], (Bytes{0x01, 0x0C}));
    EXPECT_EQ(sent[1], (Bytes{0x04}));
    EXPECT_EQ(sent[2], kCountAf);
    EXPECT_EQ(sent[3], kListAf);
    EXPECT_EQ(sent[4], (Bytes{0x09, 0x02}));
}

CASE_ROW(clear_reads, a_clear_reads_the_codes_again, fixture)
{
    static ecuio_request_engine e;
    ecuio_engine_init(&e, 1);
    e.rpm_module = 0;
    ecuio_engine_diagnose(&e, ecuio_obd2_signal_set());
    ecuio_engine_read_codes(&e, 0, 0, 1);
    int64_t now = 0;
    (void)drive(&e, &now, with_codes);
    const uint32_t before = e.chans[0].codes.report.generation;
    ecuio_channel_diagnostics_t d;
    ecuio_engine_diagnostics(&e, 0, &d);
    ASSERT_TRUE(ecuio_engine_clear(&e, 0, d.generation));
    const std::vector<Bytes> sent =
        requests_of(drive(&e, &now, stopped_with_codes));
    ASSERT_GE(sent.size(), 5u);
    EXPECT_EQ(sent[1], (Bytes{0x04}));
    EXPECT_EQ(sent[2], kCountAf);
    EXPECT_EQ(sent[3], kListAf);
    EXPECT_EQ(sent[4], (Bytes{0x01, 0x01})) << "the J1979 list restarts";
    const ecuio_module_codes_t& r = e.chans[0].codes.report;
    EXPECT_EQ(r.read_id, 1u);
    EXPECT_EQ(r.generation, before + 3);
    EXPECT_NE(r.flags & ECUIO_MODULE_CODES_COMPLETE, 0u);
}

CASE_ROW(read_asks, the_list_counts_segmented_and_the_count_one_frame, fixture)
{
    static ecuio_request_engine e;
    ecuio_engine_init(&e, 1);
    ecuio_engine_read_codes(&e, 0, 0, 1);
    int64_t now = 0;
    ASSERT_EQ(send_once(&e, 0, now), kCountAf);
    EXPECT_FALSE(ecuio_engine_reply_segmented(&e, 0, ECUIO_ENGINE_ONCE));
    (void)answer(&e, 0, codes_reply(kCountAf), now + 4 * kMs);
    now = std::max(now + 5 * kMs, e.chans[0].next_send_us);
    ASSERT_EQ(send_once(&e, 0, now), kListAf);
    EXPECT_TRUE(ecuio_engine_reply_segmented(&e, 0, ECUIO_ENGINE_ONCE));
}

CASE_ROW(read_asks, a_quiet_modules_read_goes_as_a_clear_does, fixture)
{
    static ecuio_request_engine e;
    ecuio_engine_init(&e, 2);
    const uint8_t did[3] = {0x22, 0x1E, 0x1C};
    ASSERT_EQ(ecuio_engine_add(&e, 0, did, 3), ecuio_engine_add_result::added);
    e.chans[1].quiet = true;
    ASSERT_TRUE(ecuio_engine_quiet_held(&e, e.chans[1]));
    e.chans[1].quiet_next_us = INT64_MAX / 2;
    ecuio_engine_read_codes(&e, 1, 0, 1);
    ecuio_engine_quiet_settle(&e, 1);
    EXPECT_EQ(e.chans[1].codes.step, ECUIO_CODES_STEP_COUNT);
    EXPECT_EQ(e.chans[1].codes.report.count_outcome, ECUIO_DIAG_UNASKED);
    EXPECT_EQ(ecuio_engine_next_event_us(&e, 0, 1u), 0) << "channel 0 left out";
    EXPECT_EQ(send_once(&e, 1, 0), kCountAf) << "before the step";
}

CASE_ROW(read_asks, the_gate_takes_the_two_reads_alone, fixture)
{
    uint32_t allowed = 0;
    for (uint32_t sid = 0; sid < 256; ++sid) {
        for (uint32_t sub = 0; sub < 256; ++sub) {
            if (ecuio_engine_codes_request_allowed(static_cast<uint8_t>(sid),
                                                   static_cast<uint8_t>(sub))) {
                ++allowed;
                EXPECT_EQ(sid, 0x19u);
                EXPECT_TRUE(sub == 0x01 || sub == 0x02) << sub;
            }
        }
    }
    EXPECT_EQ(allowed, 2u);
    static ecuio_request_engine e;
    ecuio_engine_init(&e, 1);
    ecuio_engine_read_codes(&e, 0, 0xFF, 1);
    int64_t now = 0;
    for (const Bytes& b : requests_of(drive(&e, &now, with_codes))) {
        EXPECT_TRUE(ecuio_engine_codes_request_allowed(b[0], b[1]));
    }
}

TEST(ModuleCodesTest, TheReadAsksOnlyTheTwoListsAndTakesItsTurn)
{
    CASE_ROWS_RUN(read_asks);
}

CASE_ROW(clear_reads, a_clear_waits_for_the_list_of_a_count_answered, fixture)
{
    static ecuio_request_engine e;
    ecuio_engine_init(&e, 1);
    e.rpm_module = 0;
    ecuio_engine_diagnose(&e, ecuio_obd2_signal_set());
    int64_t now = 0;
    (void)drive(&e, &now, fake_reply);
    ecuio_engine_read_codes(&e, 0, 0, 1);
    EXPECT_EQ(e.chans[0].codes.report.flags, ECUIO_MODULE_CODES_READING);
    EXPECT_EQ(e.chans[0].codes.report.generation, 1u) << "the start is news";
    ASSERT_EQ(send_once(&e, 0, now), kCountAf);
    (void)answer(&e, 0, codes_reply(kCountAf), now + 4 * kMs);
    ecuio_channel_diagnostics_t d;
    ecuio_engine_diagnostics(&e, 0, &d);
    ASSERT_TRUE(ecuio_engine_clear(&e, 0, d.generation));
    now = std::max(now + 5 * kMs, e.chans[0].next_send_us);
    const std::vector<Bytes> sent =
        requests_of(drive(&e, &now, stopped_with_codes));
    ASSERT_GE(sent.size(), 5u);
    EXPECT_EQ(sent[0], kListAf) << "the list before the clear";
    EXPECT_EQ(sent[1], (Bytes{0x01, 0x0C}));
    EXPECT_EQ(sent[2], (Bytes{0x04}));
    EXPECT_EQ(sent[3], kCountAf) << "then read again whole";
    EXPECT_EQ(sent[4], kListAf);
}

TEST(ModuleCodesTest, AClearReadsTheCodesAgain)
{
    CASE_ROWS_RUN(clear_reads);
}

} // namespace
