#include "../case_rows.h"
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

TEST(ModuleCodesTest, AReadWaitsP2StarAfterAPendingAnswer)
{
    struct Row {
        const char* name;
        int64_t final_ms;
        uint8_t count_outcome;
    };
    const Row rows[] = {
        {"late", 3000, ECUIO_DIAG_ANSWERED},
        {"edge", 5049, ECUIO_DIAG_ANSWERED},
        {"past", 5051, ECUIO_DIAG_UNANSWERED},
        {"none", 0, ECUIO_DIAG_UNANSWERED},
    };
    for (const Row& row : rows) {
        static ecuio_request_engine e;
        ecuio_engine_init(&e, 1);
        ecuio_engine_read_codes(&e, 0, 0, 1);
        int64_t now = 0;
        ASSERT_EQ(send_once(&e, 0, now), kCountAf) << row.name;
        now += 100 * kMs;
        EXPECT_EQ(answer(&e, 0, {0x7F, 0x19, 0x78}, now),
                  ecuio_reply::pending)
            << row.name;
        EXPECT_FALSE(ecuio_engine_expire(&e, 0, now + 5049 * kMs)) << row.name;
        if (row.final_ms > 0) {
            const int64_t at = now + (row.final_ms - 100) * kMs;
            if (at < e.chans[0].deadline_us) {
                (void)answer(&e, 0, codes_reply(kCountAf), at);
            } else {
                (void)ecuio_engine_expire(&e, 0, at);
            }
        } else {
            (void)ecuio_engine_expire(&e, 0, now + 5050 * kMs);
        }
        EXPECT_EQ(e.chans[0].codes.report.count_outcome, row.count_outcome)
            << row.name;
    }
}
} // namespace
