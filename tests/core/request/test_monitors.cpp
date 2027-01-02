#include "test_obd2_support.h"
#include "../../test_paths.h"
#include "../../../core/src/monitors.h"
#include "../../../core/src/request/request_monitor_read.h"
#include "../../../core/src/request/request_talk.h"

#include <iterator>
#include <memory>
#include <thread>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;

Bytes record(uint8_t mid, uint8_t tid, uint8_t uas, uint16_t value,
             uint16_t min, uint16_t max)
{
    return {mid,
            tid,
            uas,
            static_cast<uint8_t>(value >> 8),
            static_cast<uint8_t>(value),
            static_cast<uint8_t>(min >> 8),
            static_cast<uint8_t>(min),
            static_cast<uint8_t>(max >> 8),
            static_cast<uint8_t>(max)};
}

Bytes positive(std::initializer_list<Bytes> records)
{
    Bytes out{0x46};
    for (const Bytes& r : records) {
        out.insert(out.end(), r.begin(), r.end());
    }
    return out;
}

ecuio_monitor_test_t test_of(uint8_t uas, uint16_t value, uint16_t min,
                             uint16_t max)
{
    ecuio_monitor_test_t t;
    const Bytes r = record(0x21, 0x01, uas, value, min, max);
    ecuio_monitors::fill_test(t, r.data());
    return t;
}

std::unique_ptr<ecuio_monitor_report_t> read_monitors(ecuio_session_t* s)
{
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_read_monitors(s, 0, &id), ECUIO_OK)
        << ecuio_last_error_detail();
    auto r = std::make_unique<ecuio_monitor_report_t>();
    r->struct_size = sizeof *r;
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::seconds(15);
    do {
        EXPECT_EQ(ecuio_session_get_monitors(s, r.get()), ECUIO_OK);
        if (r->state == ECUIO_MONITOR_READ_DONE) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < end);
    EXPECT_EQ(r->read_id, id);
    return r;
}

}

TEST(MonitorScalingTest, TheTableIsTheSourcedFileRowForRow)
{
    std::string why;
    const std::vector<CsvRow> rows = csv_rows(
        ECUIO_OBD2_SCALING, "id,signed,scale,offset,unit,note", 6, &why);
    ASSERT_FALSE(rows.empty()) << why;
    EXPECT_EQ(rows.size(), std::size(ECUIO_MONITOR_UAS));
    for (const CsvRow& r : rows) {
        SCOPED_TRACE("service06_scaling.csv line " + std::to_string(r.line));
        const uint8_t id = static_cast<uint8_t>(
            std::strtoul(r.fields[0].c_str(), nullptr, 16));
        const ecuio_monitor_uas* u = ecuio_monitor_uas_find(id);
        ASSERT_NE(u, nullptr);
        EXPECT_EQ(u->is_signed, r.fields[1] == "1");
        EXPECT_EQ(u->is_signed, (id & 0x80u) != 0) << "81-FF are signed";
        EXPECT_EQ(u->scale, std::strtod(r.fields[2].c_str(), nullptr));
        EXPECT_EQ(u->offset, std::strtod(r.fields[3].c_str(), nullptr));
        EXPECT_EQ(std::string(u->unit), r.fields[4]);
        EXPECT_LT(std::strlen(u->unit), size_t{ECUIO_MONITOR_UNIT_LEN});
    }
}

TEST(MonitorWalkTest, BitmapsListMidsMostSignificantBitFirstAndEndOnALowBitOrE0)
{
    ecuio_monitors::walk w;
    const Bytes first = {0x46, 0x00, 0x80, 0x00, 0x00, 0x01};
    ASSERT_TRUE(ecuio_monitors::take_bitmap(w, first.data(), first.size()));
    EXPECT_TRUE(w.listing);
    EXPECT_EQ(w.base, 0x20);
    const Bytes wrong = {0x46, 0x40, 0x00, 0x00, 0x00, 0x00};
    EXPECT_FALSE(ecuio_monitors::take_bitmap(w, wrong.data(), wrong.size()))
        << "the reply names another bitmap than the one asked";
    const Bytes second = {0x46, 0x20, 0x80, 0x00, 0x00, 0x02};
    ASSERT_TRUE(ecuio_monitors::take_bitmap(w, second.data(), second.size()));
    EXPECT_FALSE(w.listing);
    ASSERT_EQ(w.count, 3);
    EXPECT_EQ(w.mids[0], 0x01);
    EXPECT_EQ(w.mids[1], 0x21);
    EXPECT_EQ(w.mids[2], 0x3F);
    EXPECT_EQ(ecuio_monitors::asked(w), 0x01);

    ecuio_monitors::walk last;
    last.base = 0xE0;
    const Bytes more = {0x46, 0xE0, 0x00, 0x00, 0x00, 0x01};
    ASSERT_TRUE(ecuio_monitors::take_bitmap(last, more.data(), more.size()));
    EXPECT_FALSE(last.listing) << "E0 has no bitmap after it";
}

TEST(MonitorWalkTest, TestsAreRecordsThatNameTheirMidAndStopAtTheReportsRoom)
{
    auto report = std::make_unique<ecuio_monitor_report_t>();
    const Bytes two = positive(
        {record(0x21, 1, 0x0B, 1, 0, 2), record(0x21, 2, 0x0B, 3, 0, 4)});
    ASSERT_TRUE(
        ecuio_monitors::take_tests(0x21, two.data(), two.size(), *report));
    EXPECT_EQ(report->count, 2);
    EXPECT_EQ(report->tests[1].tid, 2);

    const Bytes other = positive(
        {record(0x21, 3, 0x0B, 1, 0, 2), record(0x22, 4, 0x0B, 1, 0, 2)});
    EXPECT_FALSE(
        ecuio_monitors::take_tests(0x21, other.data(), other.size(), *report));
    Bytes cut = two;
    cut.pop_back();
    EXPECT_FALSE(
        ecuio_monitors::take_tests(0x21, cut.data(), cut.size(), *report));
    EXPECT_EQ(report->count, 2) << "a reply that does not parse adds nothing";

    report->count = ECUIO_MONITOR_TESTS_MAX - 1;
    ASSERT_TRUE(
        ecuio_monitors::take_tests(0x21, two.data(), two.size(), *report));
    EXPECT_EQ(report->count, ECUIO_MONITOR_TESTS_MAX);
    EXPECT_NE(report->flags & ECUIO_MONITORS_TRUNCATED, 0u);
}

TEST(MonitorWalkTest, PassIsInsideTheLimitsReadSignedOnlyWhereTheTableSaysSo)
{
    EXPECT_EQ(test_of(0x0B, 800, 0, 800).verdict, ECUIO_MONITOR_VERDICT_PASS);
    EXPECT_EQ(test_of(0x0B, 100, 100, 800).verdict, ECUIO_MONITOR_VERDICT_PASS);
    EXPECT_EQ(test_of(0x0B, 801, 0, 800).verdict, ECUIO_MONITOR_VERDICT_FAIL);
    EXPECT_EQ(test_of(0x0B, 99, 100, 800).verdict, ECUIO_MONITOR_VERDICT_FAIL);
    EXPECT_EQ(test_of(0x81, 0xFFFE, 0xFFF6, 0x000A).verdict,
              ECUIO_MONITOR_VERDICT_PASS);
    EXPECT_EQ(test_of(0x81, 0x000B, 0xFFF6, 0x000A).verdict,
              ECUIO_MONITOR_VERDICT_FAIL);
    EXPECT_EQ(test_of(0x0B, 0xFFFE, 0xFFF6, 0xFFFF).verdict,
              ECUIO_MONITOR_VERDICT_PASS)
        << "unsigned, the same words are 65534 within 65526 to 65535";
    EXPECT_EQ(test_of(0x0B, 5, 10, 1).verdict, ECUIO_MONITOR_VERDICT_NONE)
        << "a minimum above the maximum judges nothing";
    const auto older = [](uint8_t type_cid, uint16_t value, uint16_t limit) {
        ecuio_monitor_test_t t;
        const uint8_t r[] = {type_cid, static_cast<uint8_t>(value >> 8),
                             static_cast<uint8_t>(value),
                             static_cast<uint8_t>(limit >> 8),
                             static_cast<uint8_t>(limit)};
        ecuio_monitors::fill_older_test(t, 0x05, r);
        return t;
    };
    EXPECT_EQ(older(0x03, 0x200, 0x200).verdict, ECUIO_MONITOR_VERDICT_PASS);
    EXPECT_EQ(older(0x03, 0x201, 0x200).verdict, ECUIO_MONITOR_VERDICT_FAIL);
    EXPECT_EQ(older(0x83, 0x200, 0x200).verdict, ECUIO_MONITOR_VERDICT_PASS);
    EXPECT_EQ(older(0x83, 0x1FF, 0x200).verdict, ECUIO_MONITOR_VERDICT_FAIL);
    EXPECT_EQ(older(0x83, 0, 0).verdict, ECUIO_MONITOR_VERDICT_PASS)
        << "the older layout has no not-completed reading";
    const ecuio_monitor_test_t min = older(0x83, 0xFFFF, 0x0001);
    EXPECT_EQ(min.verdict, ECUIO_MONITOR_VERDICT_PASS) << "unsigned";
    EXPECT_EQ(min.mid, 0x05);
    EXPECT_EQ(min.tid, 0x03);
    EXPECT_EQ(min.min, 0x0001);
    EXPECT_EQ(min.flags, ECUIO_MONITOR_TEST_OLDER | ECUIO_MONITOR_TEST_NO_MAX);

    auto report = std::make_unique<ecuio_monitor_report_t>();
    const Bytes none = {0x46, 0x05, 0x01};
    EXPECT_FALSE(ecuio_monitors::take_older_tests(0x05, none.data(),
                                                  none.size(), *report));
    EXPECT_NE(report->flags & ECUIO_MONITORS_PARTIAL, 0u);
    const Bytes other = {0x46, 0x06, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02};
    EXPECT_FALSE(ecuio_monitors::take_older_tests(0x05, other.data(),
                                                  other.size(), *report));
    EXPECT_EQ(report->count, 0);
    report->count = ECUIO_MONITOR_TESTS_MAX - 1;
    const Bytes two = {0x46, 0x05, 0x00, 0x01, 0x00, 0x01, 0x00,
                       0x02, 0x02, 0x00, 0x01, 0x00, 0x02};
    ASSERT_TRUE(ecuio_monitors::take_older_tests(0x05, two.data(), two.size(),
                                                 *report));
    EXPECT_EQ(report->count, ECUIO_MONITOR_TESTS_MAX);
    EXPECT_NE(report->flags & ECUIO_MONITORS_TRUNCATED, 0u);

    ecuio_monitors::walk w;
    const Bytes elsewhere = {0x46, 0x20, 0x00, 0x80, 0x00, 0x00, 0x00};
    EXPECT_FALSE(ecuio_monitors::take_older_bitmap(w, elsewhere.data(),
                                                   elsewhere.size(), *report));
    EXPECT_EQ(w.count, 0u);
    EXPECT_TRUE(w.listing);
}

TEST(MonitorWalkTest, ATestWithItsValueAndLimitsAllZeroHasNotCompleted)
{
    const ecuio_monitor_test_t none = test_of(0x0B, 0, 0, 0);
    EXPECT_EQ(none.verdict, ECUIO_MONITOR_VERDICT_NONE)
        << "J1979: not completed since the codes were cleared";
    EXPECT_NE(none.flags & ECUIO_MONITOR_TEST_SCALED, 0u) << "still scaled";
    EXPECT_EQ(test_of(0x0B, 0, 0, 1).verdict, ECUIO_MONITOR_VERDICT_PASS);
    EXPECT_EQ(test_of(0x0B, 1, 0, 0).verdict, ECUIO_MONITOR_VERDICT_FAIL);
    EXPECT_EQ(test_of(0x81, 0, 0xFFF6, 0).verdict, ECUIO_MONITOR_VERDICT_PASS);
}

TEST(MonitorWalkTest, AnUnknownIdIsJudgedOnlyWhereSignednessCannotChangeIt)
{
    ASSERT_EQ(ecuio_monitor_uas_find(0x3A), nullptr);
    const ecuio_monitor_test_t low = test_of(0x3A, 0x0100, 0, 0x0200);
    EXPECT_EQ(low.verdict, ECUIO_MONITOR_VERDICT_PASS);
    EXPECT_EQ(low.flags & ECUIO_MONITOR_TEST_SCALED, 0u);
    EXPECT_EQ(low.uas_id, 0x3A);
    EXPECT_EQ(low.scaled_value, 0.0);
    EXPECT_EQ(low.unit[0], '\0');
    EXPECT_EQ(test_of(0x3A, 0xFFFE, 0, 0x0200).verdict,
              ECUIO_MONITOR_VERDICT_NONE);
}

TEST(MonitorWalkTest, ScalingAppliesTheOffsetToTheValueAndBothLimits)
{
    const ecuio_monitor_test_t t = test_of(0x39, 0x8000, 0x7000, 0x9000);
    EXPECT_NEAR(t.scaled_value, 0.0, 1e-9);
    EXPECT_NEAR(t.scaled_min, -327.68 + 0.01 * 0x7000, 1e-9);
    EXPECT_NEAR(t.scaled_max, -327.68 + 0.01 * 0x9000, 1e-9);
    EXPECT_STREQ(t.unit, "%");
}

TEST(MonitorTalkTest, OnlyAMidRequestGoesOutAsTheMonitorsKind)
{
    const auto offer = [](ecuio_talk_kind kind, const Bytes& pdu,
                          uint8_t echo) {
        ecuio_engine_talk_state t;
        ecuio_key_window w;
        ecuio_talk_request q;
        q.pdu = pdu.data();
        q.len = static_cast<uint32_t>(pdu.size());
        q.echo = echo;
        q.kind = kind;
        return ecuio_engine_talk(t, w, ECUIO_ENGINE_PDU_MAX, q, 0);
    };
    EXPECT_EQ(offer(ecuio_talk_kind::monitors, {0x06, 0x21}, 2),
              ecuio_talk_offer::taken);
    EXPECT_EQ(offer(ecuio_talk_kind::monitors, {0x06}, 1),
              ecuio_talk_offer::refused);
    EXPECT_EQ(offer(ecuio_talk_kind::monitors, {0x06, 0x21, 0x22}, 2),
              ecuio_talk_offer::refused);
    EXPECT_EQ(offer(ecuio_talk_kind::monitors, {0x22, 0xF1, 0x90}, 2),
              ecuio_talk_offer::refused);
    EXPECT_EQ(offer(ecuio_talk_kind::monitors, {0x04, 0x00}, 2),
              ecuio_talk_offer::refused);
    EXPECT_EQ(offer(ecuio_talk_kind::plain, {0x06, 0x21}, 2),
              ecuio_talk_offer::refused);
    EXPECT_EQ(offer(ecuio_talk_kind::dids, {0x06, 0x21}, 2),
              ecuio_talk_offer::refused);
}

TEST(MonitorReadTest, TheMockListsFourMonitorsAndOneTestFailsItsLimits)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo", &s), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    const auto r = read_monitors(s);
    EXPECT_EQ(r->outcome, ECUIO_MONITOR_OK);
    EXPECT_EQ(r->flags, 0u);
    EXPECT_EQ(r->rx_id, 0x7E8u);
    EXPECT_EQ(r->mids_listed, 4);
    EXPECT_EQ(r->mids_read, 4);
    ASSERT_EQ(r->count, 5);
    const uint8_t mids[] = {0x01, 0x01, 0x21, 0x39, 0xA1};
    const uint8_t verdicts[] = {
        ECUIO_MONITOR_VERDICT_PASS, ECUIO_MONITOR_VERDICT_PASS,
        ECUIO_MONITOR_VERDICT_FAIL, ECUIO_MONITOR_VERDICT_PASS,
        ECUIO_MONITOR_VERDICT_PASS};
    for (uint32_t k = 0; k < 5; ++k) {
        EXPECT_EQ(r->tests[k].mid, mids[k]) << k;
        EXPECT_EQ(r->tests[k].verdict, verdicts[k]) << k;
    }
    EXPECT_EQ(r->tests[2].value, 5000);
    EXPECT_STREQ(r->tests[2].unit, "%");
    EXPECT_DOUBLE_EQ(r->tests[2].scaled_max, 30.0);
    EXPECT_EQ(r->tests[3].flags & ECUIO_MONITOR_TEST_SCALED, 0u);

    r->struct_size = 8;
    EXPECT_EQ(ecuio_session_get_monitors(s, r.get()),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_read_monitors(s, 9, nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_session_destroy(s);
}

TEST(MonitorReadTest, TheSimulatedEcuAnswersTheBitmapsATestAndBothRefusals)
{
    ecuio_sim_ecu e;
    EXPECT_EQ(ask(e, {0x06, 0x00}),
              (std::vector<uint8_t>{0x46, 0x00, 0x80, 0x00, 0x00, 0x01}));
    EXPECT_EQ(ask(e, {0x06, 0x20}),
              (std::vector<uint8_t>{0x46, 0x20, 0x80, 0x00, 0x00, 0x81}));
    EXPECT_EQ(ask(e, {0x06, 0x21}),
              (std::vector<uint8_t>{0x46, 0x21, 0x01, 0x2F, 0x13, 0x88, 0x00,
                                    0x00, 0x0B, 0xB8}));
    EXPECT_EQ(ask(e, {0x06, 0x05}), (std::vector<uint8_t>{0x7F, 0x06, 0x31}));
    EXPECT_EQ(ask(e, {0x06, 0x21, 0x00}),
              (std::vector<uint8_t>{0x7F, 0x06, 0x13}));
}

TEST(MonitorReadTest, OnlyTheMonitorsOwnTalkIsSettledOrKept)
{
    const auto s = std::make_unique<ecuio_session_t>();
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    ecuio_monitor_slot& m = s->monitors;
    m.running = true;
    m.out.store(true);
    ecuio_engine_talk_state& t = e.chans[0].talk;
    t.kind = ecuio_talk_kind::plain;
    t.len = 2;
    t.pdu[0] = 0x06;
    t.pdu[1] = 0x00;
    t.result.end = ecuio_talk_end::answered;

    const uint8_t frame[] = {0x46, 0x00, 0x80, 0x00, 0x00, 0x01};
    ecuio_monitor_read_frame(s.get(), &e, 0, frame, sizeof frame);
    EXPECT_FALSE(m.kept);
    ecuio_monitor_settle(m, &e);
    EXPECT_EQ(m.report.state, ECUIO_MONITOR_READ_DONE);
    EXPECT_EQ(m.report.outcome, ECUIO_MONITOR_UNSENT);
    EXPECT_EQ(t.result.end, ecuio_talk_end::answered);

    m.running = true;
    m.out.store(true);
    m.report.state = ECUIO_MONITOR_READ_WAITING;
    t.kind = ecuio_talk_kind::monitors;
    m.older = true;
    ecuio_monitor_read_frame(s.get(), &e, 0, frame, 2);
    EXPECT_FALSE(m.kept) << "an older line too short for any join";
    ecuio_monitor_read_frame(s.get(), &e, 0, frame, 3);
    EXPECT_TRUE(m.kept) << "a join's head alone";
    m.kept = false;
    m.older = false;
    ecuio_monitor_read_frame(s.get(), &e, 0, frame, sizeof frame);
    EXPECT_TRUE(m.kept);
    ecuio_monitor_settle(m, &e);
    EXPECT_TRUE(m.running);
    EXPECT_EQ(m.walk.count, 1u);
    EXPECT_EQ(t.result.end, ecuio_talk_end::none);
}

TEST(MonitorReadTest, AReplyPastTheRoomKeepsTheWholeRecordsThatFit)
{
    const auto s = std::make_unique<ecuio_session_t>();
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    ecuio_monitor_slot& m = s->monitors;
    m.running = true;
    m.walk.listing = false;
    m.walk.count = 1;
    m.walk.mids[0] = 0x21;
    m.out.store(true);
    ecuio_engine_talk_state& t = e.chans[0].talk;
    t.kind = ecuio_talk_kind::monitors;
    t.len = 2;
    t.pdu[0] = 0x06;
    t.pdu[1] = 0x21;
    t.result.end = ecuio_talk_end::answered;

    std::vector<uint8_t> frame(1 + 9 * 60, 0);
    frame[0] = 0x46;
    for (size_t at = 1; at < frame.size(); at += 9) {
        frame[at] = 0x21;
    }
    ecuio_monitor_read_frame(s.get(), &e, 0, frame.data(),
                             static_cast<uint32_t>(frame.size()));
    EXPECT_TRUE(m.kept);
    EXPECT_EQ(m.reply_len, 1u + 9u * 56u);
    EXPECT_NE(m.report.flags & ECUIO_MONITORS_TRUNCATED, 0u);
    ecuio_monitor_settle(m, &e);
    EXPECT_EQ(m.report.mids_read, 1u);
    EXPECT_EQ(m.report.count, 56u);
    EXPECT_EQ(m.report.flags & ECUIO_MONITORS_PARTIAL, 0u);
}

namespace {
void own_talk(ecuio_request_engine& e, uint8_t mid, ecuio_talk_end end)
{
    ecuio_engine_talk_state& t = e.chans[0].talk;
    t.kind = ecuio_talk_kind::monitors;
    t.len = 2;
    t.pdu[0] = 0x06;
    t.pdu[1] = mid;
    t.result.end = end;
}
}

TEST(MonitorSettleTest, EachWayATalkEndsNamesItsOutcome)
{
    EXPECT_EQ(ecuio_monitor_outcome_of(ecuio_talk_end::answered),
              ECUIO_MONITOR_NOT_PARSED);
    EXPECT_EQ(ecuio_monitor_outcome_of(ecuio_talk_end::refused),
              ECUIO_MONITOR_REFUSED);
    EXPECT_EQ(ecuio_monitor_outcome_of(ecuio_talk_end::unanswered),
              ECUIO_MONITOR_UNANSWERED);
    EXPECT_EQ(ecuio_monitor_outcome_of(ecuio_talk_end::unsent),
              ECUIO_MONITOR_UNSENT);
}

TEST(MonitorSettleTest, ALaterBitmapThatFailsEndsTheListingAsPartial)
{
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    ecuio_monitor_slot m;
    m.running = true;
    m.out.store(true);
    m.walk.base = 0x20;
    own_talk(e, 0x20, ecuio_talk_end::unsent);
    ecuio_monitor_settle(m, &e);
    EXPECT_NE(m.report.flags & ECUIO_MONITORS_PARTIAL, 0u);
    EXPECT_FALSE(m.walk.listing);
    EXPECT_TRUE(m.running);
}

TEST(MonitorSettleTest, ATestsReplyNotKeptIsPartialAndTheWalkMovesOn)
{
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    ecuio_monitor_slot m;
    m.running = true;
    m.out.store(true);
    m.walk.listing = false;
    m.walk.count = 1;
    m.walk.mids[0] = 0x21;
    own_talk(e, 0x21, ecuio_talk_end::answered);
    ecuio_monitor_settle(m, &e);
    EXPECT_NE(m.report.flags & ECUIO_MONITORS_PARTIAL, 0u);
    EXPECT_EQ(m.walk.next, 1u);
    EXPECT_EQ(m.report.mids_read, 0u);
}

TEST(MonitorSettleTest, AFrameWithoutAnEndedOwnTalkKeepsNothing)
{
    const auto s = std::make_unique<ecuio_session_t>();
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    ecuio_monitor_slot& m = s->monitors;
    m.running = true;
    m.out.store(true);
    own_talk(e, 0x00, ecuio_talk_end::none);
    const uint8_t frame[] = {0x46, 0x00, 0x80, 0x00, 0x00, 0x01};
    ecuio_monitor_read_frame(s.get(), &e, 0, frame, sizeof frame);
    EXPECT_FALSE(m.kept);
    ecuio_monitor_read_frame(s.get(), &e, 1, frame, sizeof frame);
    EXPECT_FALSE(m.kept);
}

TEST(MonitorSettleTest, AnOfferEndsOnAMissingChannelAndWaitsOnABusyOne)
{
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    ecuio_monitor_slot m;
    m.running = true;
    m.channel = 3;
    ecuio_monitor_offer(m, &e, 0);
    EXPECT_EQ(m.report.state, ECUIO_MONITOR_READ_DONE);
    EXPECT_EQ(m.report.outcome, ECUIO_MONITOR_UNANSWERED);

    ecuio_monitor_slot b;
    b.running = true;
    b.channel = 0;
    b.report.state = ECUIO_MONITOR_READ_WAITING;
    e.chans[0].talk.offered = true;
    ecuio_monitor_offer(b, &e, 0);
    EXPECT_FALSE(b.out.load());
    EXPECT_NE(b.report.state, ECUIO_MONITOR_READ_DONE);
}

TEST(MonitorReadTest, AReadIsRefusedForASessionThatCannotAskOrIsBusyOrClosed)
{
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_read_monitors(nullptr, 0, &id),
              ECUIO_ERR_NULL_ARGUMENT);
    const auto s = std::make_unique<ecuio_session_t>();
    EXPECT_EQ(ecuio_session_read_monitors(s.get(), 0, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    s->codes.askable = true;
    s->support_count = 1;
    s->support.resize(1);
    EXPECT_EQ(ecuio_session_read_monitors(s.get(), 0, &id), ECUIO_OK);
    EXPECT_EQ(ecuio_session_read_monitors(s.get(), 0, &id),
              ECUIO_ERR_INVALID_ARGUMENT);
    s->closed.store(true);
    EXPECT_EQ(ecuio_session_read_monitors(s.get(), 0, &id),
              ECUIO_ERR_SESSION_CLOSED);
    ecuio_monitor_report_t r{};
    r.struct_size = sizeof r;
    EXPECT_EQ(ecuio_session_get_monitors(nullptr, &r), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_monitors(s.get(), nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
}
