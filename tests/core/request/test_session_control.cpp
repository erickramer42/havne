
#include <gtest/gtest.h>

#include "../../../core/src/request/request_did_read.h"
#include "../../../core/src/request/request_engine.h"
#include "../../../core/src/request/request_setup.h"
#include "../../../core/src/uri_query.h"
#include "../case_rows.h"

#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;
constexpr int64_t kMs = 1000;

constexpr uint16_t kDid = 0x1E1C;
constexpr uint16_t kExtDid = 0xD100;

struct Ecu {
    bool has_extended = true;
    uint8_t refuse_nrc = 0x12;
    bool silent_session = false;
    bool pending_first = false;
    bool extended = false;
    int entries = 0;

    Bytes operator()(const Bytes& q)
    {
        if (q.size() == 2 && q[0] == 0x10) {
            if (q[1] == 0x01) {
                extended = false;
                return {0x50, 0x01, 0x00, 0x32, 0x01, 0xF4};
            }
            if (silent_session) {
                return {};
            }
            if (!has_extended || q[1] != 0x03) {
                return {0x7F, 0x10, refuse_nrc};
            }
            extended = true;
            ++entries;
            return {0x50, 0x03, 0x00, 0x32, 0x01, 0xF4};
        }
        if (q.size() == 2 && q[0] == 0x3E && q[1] == 0x00) {
            return {0x7E, 0x00};
        }
        if (q.size() == 3 && q[0] == 0x22) {
            const uint16_t did = static_cast<uint16_t>((q[1] << 8) | q[2]);
            if (did == kDid) {
                return {0x62, q[1], q[2], 0x12, 0x34};
            }
            if (did == kExtDid && extended) {
                return {0x62, q[1], q[2], 0xAA};
            }
            return {0x7F, 0x22, 0x31};
        }
        return {0x7F, q.empty() ? uint8_t{0} : q[0], 0x11};
    }
};

using Responder = std::function<Bytes(const Bytes&)>;

Bytes step(ecuio_request_engine* e, uint32_t c, int64_t* now,
           const Responder& respond)
{
    const int32_t r = ecuio_engine_due(e, c, *now);
    if (r == ECUIO_ENGINE_NONE) {
        *now += ECUIO_ENGINE_GAP_US;
        return {};
    }
    const ecuio_request& q = ecuio_engine_request_of(e, c, r);
    const Bytes sent(q.bytes, q.bytes + q.len);
    ecuio_engine_sent(e, c, r, true, *now);
    const Bytes reply = respond(sent);
    if (reply.empty()) {
        *now += ECUIO_ENGINE_WAIT_US;
        EXPECT_TRUE(ecuio_engine_expire(e, c, *now));
    } else {
        *now += 4 * kMs;
        (void)ecuio_engine_on_frame(e, c, reply.data(),
                                    static_cast<uint16_t>(reply.size()), *now,
                                    nullptr);
    }
    *now += ECUIO_ENGINE_GAP_US;
    return sent;
}

std::vector<Bytes> steps(ecuio_request_engine* e, uint32_t c, int64_t* now,
                         const Responder& respond, int n)
{
    std::vector<Bytes> out;
    for (int i = 0; i < n; ++i) {
        Bytes b = step(e, c, now, respond);
        if (!b.empty()) {
            out.push_back(b);
        }
    }
    return out;
}

bool is(const Bytes& b, std::initializer_list<uint8_t> want)
{
    return b == Bytes(want);
}

size_t count_of(const std::vector<Bytes>& v,
                std::initializer_list<uint8_t> want)
{
    size_t n = 0;
    for (const Bytes& b : v) {
        n += is(b, want) ? 1 : 0;
    }
    return n;
}

void uds_engine(ecuio_request_engine* e, uint32_t channels = 1)
{
    ecuio_engine_init(e, channels);
    for (uint32_t c = 0; c < channels; ++c) {
        const uint8_t did[3] = {0x22, kDid >> 8, kDid & 0xFF};
        ASSERT_EQ(ecuio_engine_add(e, c, did, 3),
                  ecuio_engine_add_result::added);
        ASSERT_TRUE(ecuio_engine_scan_add(e, c, kExtDid));
    }
}

CASE_ROWS(several_held, case_rows::None);

CASE_ROW(several_held, only_the_extended_session_is_entered, no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    EXPECT_FALSE(ecuio_engine_session(&e, 0x02, ECUIO_ENGINE_KEEPALIVE_US));
    EXPECT_FALSE(ecuio_engine_session(&e, 0x01, ECUIO_ENGINE_KEEPALIVE_US));
    EXPECT_FALSE(ecuio_engine_session(&e, 0x04, ECUIO_ENGINE_KEEPALIVE_US));
    EXPECT_EQ(e.chans[0].session_asked, 0);
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_NOT_ASKED);
    EXPECT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    EXPECT_EQ(e.chans[0].session_asked, 0x03);
}

CASE_ROW(several_held, a_gap_past_s3_keeps_the_session_and_its_pace,
         no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    e.gap_us = 6000 * kMs;
    Ecu ecu;
    const Responder respond = [&](const Bytes& q) { return ecu(q); };
    int64_t now = 0;
    std::vector<Bytes> sent;
    int64_t last = 0, longest = 0;
    while (now < 30000 * kMs) {
        const int64_t at = now;
        const Bytes b = step(&e, 0, &now, respond);
        if (!b.empty()) {
            longest = (std::max)(longest, at - last);
            last = at;
            sent.push_back(b);
        }
    }
    EXPECT_EQ(e.chans[0].session_lost, 0u);
    EXPECT_EQ(ecu.entries, 1);
    EXPECT_LT(longest, ECUIO_ENGINE_S3_LATE_US) << "S3 ran out between sends";
    EXPECT_GE(count_of(sent, {0x3E, 0x00}), 8u);
    EXPECT_LE(count_of(sent, {0x22, kDid >> 8, kDid & 0xFF}), 6u)
        << "the 6 s gap still paces the reads";
}

CASE_ROW(several_held, an_unsent_keepalive_pick_leaves_the_next_send_its_gap,
         no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    e.gap_us = 6000 * kMs;
    Ecu ecu;
    const Responder respond = [&](const Bytes& q) { return ecu(q); };
    ecuio_engine_channel& ch = e.chans[0];
    int64_t now = 0;
    bool under = false;
    while (!under && now < 30000 * kMs) {
        if (ch.outstanding == ECUIO_ENGINE_NONE &&
            now < ecuio_engine_floor_us(ch)) {
            under = ecuio_engine_due(&e, 0, now) == ECUIO_ENGINE_ONCE &&
                    ch.keepalive_under_floor;
        }
        if (!under) {
            (void)step(&e, 0, &now, respond);
        }
    }
    ASSERT_TRUE(under) << "no keep-alive came due under the floor";
    now = (std::max)(ecuio_engine_floor_us(ch), ch.next_send_us);
    ASSERT_EQ(ecuio_engine_due_session(&e, 0, now), ECUIO_ENGINE_ONCE);
    ecuio_engine_sent(&e, 0, ECUIO_ENGINE_ONCE, true, now);
    EXPECT_EQ(ch.next_send_us, now + e.gap_us)
        << "the first pick's flag let this send skip the gap";
}

CASE_ROW(several_held, the_engine_never_sends_a_session_its_list_refuses,
         no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    e.chans[0].session_asked = 0x02;
    e.chans[0].session_step = ECUIO_SESSION_STATE_ENTERING;
    Ecu ecu;
    int64_t now = 0;
    const std::vector<Bytes> sent = steps(&e, 0, &now, std::ref(ecu), 20);
    for (const Bytes& b : sent) {
        EXPECT_FALSE(b.size() >= 1 && (b[0] == 0x10 || b[0] == 0x3E))
            << "sent " << static_cast<int>(b[0]) << " "
            << static_cast<int>(b.size() > 1 ? b[1] : 0);
    }
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_REFUSED);
    ecuio_request q;
    EXPECT_FALSE(ecuio_engine_session_leave(&e, 0, &q));
}

CASE_ROW(several_held, a_run_after_one_that_left_is_left_by_the_close,
         no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Ecu ecu;
    int64_t now = 0;
    ASSERT_TRUE(is(step(&e, 0, &now, std::ref(ecu)), {0x10, 0x03}));
    ecuio_engine_session_handed(&e, 0, now);
    e.chans[0].run_left = true;
    ecuio_engine_session_returned(&e, 0);
    ecuio_request q;
    EXPECT_FALSE(ecuio_engine_session_leave(&e, 0, &q));
    ecuio_engine_session_handed(&e, 0, now);
    EXPECT_TRUE(ecuio_engine_session_leave(&e, 0, &q))
        << "the second run's session is left whatever the first left";
}

CASE_ROW(several_held, a_session_taken_twice_is_back_after_one_return,
         no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Ecu ecu;
    int64_t now = 0;
    ASSERT_TRUE(is(step(&e, 0, &now, std::ref(ecu)), {0x10, 0x03}));
    ecuio_engine_session_handed(&e, 0, now);
    ecuio_engine_session_taken(&e, 0);
    const auto generation = e.chans[0].generation;
    ecuio_engine_session_step(e.chans[0], ECUIO_SESSION_STATE_NOT_ASKED);
    ecuio_engine_session_taken(&e, 0);
    EXPECT_EQ(e.chans[0].generation, generation) << "the second take is none";
    ecuio_engine_session_returned(&e, 0);
    EXPECT_FALSE(e.chans[0].handed);
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERING)
        << "its session from before the first take";
    ecuio_engine_session_returned(&e, 0);
    EXPECT_EQ(e.chans[0].generation, generation + 1) << "returned once";
}

CASE_ROW(several_held, a_scanned_did_refused_for_a_lost_session_is_asked_again,
         no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    e.scan_first = true;
    Ecu ecu;
    int64_t now = 0;
    ASSERT_TRUE(is(step(&e, 0, &now, std::ref(ecu)), {0x10, 0x03}));
    e.chans[0].session_fresh = false;
    bool lost = true;
    const Responder fell_back = [&](const Bytes& q) -> Bytes {
        if (lost && q.size() == 3 && q[0] == 0x22) {
            return {0x7F, 0x22, 0x7E};
        }
        if (q.size() == 2 && q[0] == 0x10) {
            lost = false;
        }
        return ecu(q);
    };
    const std::vector<Bytes> sent = steps(&e, 0, &now, fell_back, 4);
    ASSERT_GE(sent.size(), 3u);
    EXPECT_TRUE(is(sent[0], {0x22, kExtDid >> 8, kExtDid & 0xFF}));
    EXPECT_TRUE(is(sent[1], {0x10, 0x03}));
    EXPECT_TRUE(is(sent[2], {0x22, kExtDid >> 8, kExtDid & 0xFF}));
    EXPECT_EQ(e.scan[0].outcome, ECUIO_SCAN_FOUND);
}

CASE_ROW(several_held,
         the_closes_wait_is_the_requests_deadline_within_its_bound, no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e, 2);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Ecu ecu;
    int64_t now = 0;
    (void)steps(&e, 0, &now, std::ref(ecu), 4);
    bool leave[ECUIO_MAX_CHANNELS] = {true, false};
    EXPECT_EQ(ecuio_engine_leave_wait_until(&e, leave, now), 0)
        << "nothing is out";
    const int32_t r = ecuio_engine_due(&e, 0, now);
    ASSERT_NE(r, ECUIO_ENGINE_NONE);
    const uint8_t service = ecuio_engine_request_of(&e, 0, r).bytes[0];
    ecuio_engine_sent(&e, 0, r, true, now);
    const int64_t sent = now;
    EXPECT_EQ(ecuio_engine_leave_wait_until(&e, leave, sent + 10 * kMs),
              sent + ECUIO_ENGINE_WAIT_US)
        << "its deadline, before the bound";
    leave[0] = false;
    EXPECT_EQ(ecuio_engine_leave_wait_until(&e, leave, sent), 0)
        << "a channel that isn't leaving";
    leave[0] = true;
    const uint8_t pending[3] = {ECUIO_NEGATIVE_RESPONSE, service,
                                ECUIO_NRC_RESPONSE_PENDING};
    (void)ecuio_engine_on_frame(&e, 0, pending, 3, sent + 5 * kMs, nullptr);
    ASSERT_GT(e.chans[0].deadline_us, sent + 10 * kMs + ECUIO_ENGINE_WAIT_US)
        << "the 78 extended the request's own wait";
    const int64_t start = sent + 10 * kMs;
    EXPECT_EQ(ecuio_engine_leave_wait_until(&e, leave, start),
              e.chans[0].deadline_us)
        << "a 78 is waited out, to its own deadline";
    EXPECT_LE(ecuio_engine_leave_wait_until(&e, leave, start),
              start + ECUIO_ENGINE_PENDING_WAIT_US)
        << "never past P2* from the close";
    (void)ecuio_engine_on_frame(&e, 0, pending, 3, start + 3000 * kMs, nullptr);
    EXPECT_EQ(ecuio_engine_leave_wait_until(&e, leave, start),
              start + ECUIO_ENGINE_PENDING_WAIT_US)
        << "78 after 78 is capped at P2* from the close's start";
    leave[0] = false;
    EXPECT_TRUE(ecuio_engine_pending_out(&e));
    EXPECT_EQ(ecuio_engine_leave_wait_until(&e, leave, start),
              start + ECUIO_ENGINE_PENDING_WAIT_US)
        << "a channel that isn't leaving is waited for too, once it said 78";
}

CASE_ROW(several_held, a_did_read_waits_while_the_rotation_asks_the_same_did,
         no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e, 2);
    int64_t now = 0;
    Ecu ecu;
    (void)steps(&e, 0, &now, std::ref(ecu), 4);
    const int32_t r = ecuio_engine_due(&e, 0, now);
    ASSERT_NE(r, ECUIO_ENGINE_NONE);
    ecuio_engine_sent(&e, 0, r, true, now);
    const ecuio_request& row = ecuio_engine_request_of(&e, 0, r);
    ecuio_did_read_t q{};
    q.channel = 0;
    q.length = row.len;
    std::memcpy(q.request, row.bytes, row.len);
    EXPECT_TRUE(ecuio_did_read_polled_now(&e, 0, q))
        << "the same bytes out on the channel";
    q.request[q.length - 1] ^= 1;
    EXPECT_FALSE(ecuio_did_read_polled_now(&e, 0, q));
    q.request[q.length - 1] ^= 1;
    q.channel = 1;
    EXPECT_FALSE(ecuio_did_read_polled_now(&e, 1, q))
        << "another channel's own ask";
}

bool param(const char* text, request_params* p, const char** wanted)
{
    ecuio_uri::param q{};
    const char* eq = strchr(text, '=');
    q.key = text;
    q.key_len = static_cast<size_t>(eq - text);
    q.val = eq + 1;
    q.val_len = strlen(eq + 1);
    *wanted = nullptr;
    return ecuio_request_param(q, p, wanted);
}

CASE_ROW(several_held, the_uri_takes_the_default_or_the_extended_session_only,
         no_fixture)
{
    const char* wanted = nullptr;
    request_params p;
    EXPECT_EQ(p.session, 0) << "not given";
    ASSERT_TRUE(param("session=03", &p, &wanted));
    EXPECT_EQ(wanted, nullptr);
    EXPECT_EQ(p.session, 0x03);
    ASSERT_TRUE(param("session=01", &p, &wanted));
    EXPECT_EQ(p.session, 0x01);
    for (const char* bad : {"session=02", "session=04", "session=", "session=x",
                            "session=0x40", "session=-3"}) {
        request_params q;
        ASSERT_TRUE(param(bad, &q, &wanted)) << bad;
        EXPECT_STREQ(wanted,
                     "01 (the default session) or 03 (the extended one)")
            << bad;
        EXPECT_EQ(q.session, 0) << bad;
    }
    ASSERT_TRUE(param("keepalive_ms=500", &p, &wanted));
    EXPECT_EQ(p.keepalive_ms, 500u);
    ASSERT_TRUE(param("keepalive_ms=4500", &p, &wanted));
    EXPECT_EQ(p.keepalive_ms, 4500u);
    for (const char* bad : {"keepalive_ms=499", "keepalive_ms=4501",
                            "keepalive_ms=5000", "keepalive_ms=0"}) {
        request_params q;
        ASSERT_TRUE(param(bad, &q, &wanted)) << bad;
        EXPECT_STREQ(wanted, "a time from 500 to 4500 ms") << bad;
        EXPECT_EQ(q.keepalive_ms, 0u) << bad;
    }
}

CASE_ROW(several_held, the_report_names_each_channels_session, no_fixture)
{
    static ecuio_request_engine e;
    uds_engine(&e, 2);
    ecuio_channel_support_t s;
    ecuio_engine_support(&e, 0, &s);
    EXPECT_EQ(s.session_asked, 0);
    EXPECT_EQ(s.session, ECUIO_SESSION_DEFAULT);
    EXPECT_EQ(s.session_state, ECUIO_SESSION_STATE_NOT_ASKED);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Ecu entered;
    Ecu refused;
    refused.has_extended = false;
    refused.refuse_nrc = 0x22;
    int64_t now = 0;
    const uint32_t before = e.chans[0].generation;
    for (int i = 0; i < 4; ++i) {
        (void)step(&e, 0, &now, std::ref(entered));
        (void)step(&e, 1, &now, std::ref(refused));
    }
    EXPECT_NE(e.chans[0].generation, before);
    ecuio_engine_support(&e, 0, &s);
    EXPECT_EQ(s.session_asked, 0x03);
    EXPECT_EQ(s.session, 0x03);
    EXPECT_EQ(s.session_state, ECUIO_SESSION_STATE_ENTERED);
    EXPECT_EQ(s.session_nrc, 0);
    EXPECT_EQ(s.session_entries, 1);
    EXPECT_EQ(s.session_lost, 0);
    EXPECT_NE(s.flags & ECUIO_SUPPORT_EXTENDED, 0u);
    ecuio_engine_support(&e, 1, &s);
    EXPECT_EQ(s.session_asked, 0x03);
    EXPECT_EQ(s.session, ECUIO_SESSION_DEFAULT);
    EXPECT_EQ(s.session_state, ECUIO_SESSION_STATE_REFUSED);
    EXPECT_EQ(s.session_nrc, 0x22);
    EXPECT_EQ(s.session_entries, 0);
    EXPECT_EQ(s.flags & ECUIO_SUPPORT_EXTENDED, 0u);
}

constexpr uint16_t kHeldDid = 0xD1A0;

void rotation_engine(ecuio_request_engine* e,
                     std::initializer_list<uint16_t> dids)
{
    ecuio_engine_init(e, 1);
    for (const uint16_t did : dids) {
        const uint8_t q[3] = {0x22, static_cast<uint8_t>(did >> 8),
                              static_cast<uint8_t>(did & 0xFF)};
        ASSERT_EQ(ecuio_engine_add(e, 0, q, 3), ecuio_engine_add_result::added);
    }
}

Bytes holds_back(Ecu& ecu, const Bytes& q)
{
    if (q.size() == 3 && q[0] == 0x22 && q[1] == 0xD1) {
        if ((q[2] & 0xF0) == 0xA0) {
            return {0x7F, 0x22, 0x7F};
        }
        if ((q[2] & 0xF0) == 0x10) {
            return {0x62, q[1], q[2], 0x01};
        }
    }
    return ecu(q);
}

int index_of(const ecuio_request_engine& e, uint16_t did)
{
    for (uint32_t i = 0; i < e.count; ++i) {
        if (e.requests[i].bytes[1] == (did >> 8) &&
            e.requests[i].bytes[2] == (did & 0xFF)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

CASE_ROWS(did_refused, case_rows::None);

CASE_ROW(did_refused, a_did_refused_in_the_session_is_dropped_alone, no_fixture)
{
    static ecuio_request_engine e;
    rotation_engine(&e, {kDid, kExtDid, kHeldDid});
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    ecuio_engine_probe(&e);
    Ecu ecu;
    const Responder respond = [&](const Bytes& q) {
        return holds_back(ecu, q);
    };
    int64_t now = 0;
    const std::vector<Bytes> sent = steps(&e, 0, &now, respond, 60);
    ASSERT_LT(now, ECUIO_ENGINE_LOSS_WINDOW_US);
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    EXPECT_EQ(count_of(sent, {0x10, 0x03}), 2u);
    EXPECT_EQ(e.chans[0].session_entries, 2u);
    EXPECT_EQ(e.chans[0].session_lost, 0u);
    const int held = index_of(e, kHeldDid);
    ASSERT_GE(held, 0);
    EXPECT_EQ(e.requests[held].dropped, ECUIO_DROP_ACCESS);
    EXPECT_EQ(e.requests[held].nrc, 0x7F);
    EXPECT_EQ(e.requests[index_of(e, kDid)].dropped, 0);
    EXPECT_EQ(e.requests[index_of(e, kExtDid)].dropped, 0);
    EXPECT_EQ(count_of(sent, {0x22, kHeldDid >> 8, kHeldDid & 0xFF}), 2u);
    EXPECT_GE(count_of(sent, {0x22, kExtDid >> 8, kExtDid & 0xFF}), 20u);
    ecuio_channel_support_t s;
    ecuio_engine_support(&e, 0, &s);
    EXPECT_EQ(s.session, ECUIO_SESSION_EXTENDED);
    EXPECT_EQ(s.session_lost, 0u);
}

CASE_ROW(did_refused, a_module_whose_reads_all_refuse_still_falls_back,
         no_fixture)
{
    static ecuio_request_engine e;
    constexpr uint16_t kA = 0xD110;
    constexpr uint16_t kB = 0xD111;
    constexpr uint16_t kC = 0xD112;
    rotation_engine(&e, {kA, kB, kC});
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    bool in = false;
    int answered = 0;
    const Responder leaves = [&](const Bytes& q) -> Bytes {
        if (q.size() == 2 && q[0] == 0x10) {
            in = q[1] == 0x03;
            answered = 0;
            return {0x50, q[1], 0x00, 0x32, 0x01, 0xF4};
        }
        if (q.size() == 3 && q[0] == 0x22) {
            if (!in) {
                return {0x7F, 0x22, 0x7F};
            }
            if (++answered == 3) {
                in = false;
            }
            return {0x62, q[1], q[2], 0x01};
        }
        return {0x7F, q.empty() ? uint8_t{0} : q[0], 0x11};
    };
    int64_t now = 0;
    const std::vector<Bytes> sent = steps(&e, 0, &now, leaves, 40);
    ASSERT_LT(now, ECUIO_ENGINE_LOSS_WINDOW_US);
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ABANDONED);
    EXPECT_EQ(e.chans[0].session_nrc, 0x7F);
    EXPECT_EQ(count_of(sent, {0x10, 0x03}), ECUIO_SESSION_LOSSES_MAX);
    EXPECT_EQ(e.chans[0].session_lost, ECUIO_SESSION_LOSSES_MAX - 1);
}

TEST(SessionControlTest, SeveralHeldDidsEachDropAlone)
{
    CASE_ROWS_RUN(several_held);
}

CASE_ROW(did_refused,
         a_read_asked_again_after_an_entry_counts_once_toward_the_sweep,
         no_fixture)
{
    static ecuio_request_engine e;
    rotation_engine(&e, {0xD110, 0xD111, 0xD112});
    uint8_t keep[ECUIO_PROFILE_MAX_REQUESTS] = {1, 1, 1};
    ecuio_engine_focus(&e, keep, 1000 * kMs);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Ecu ecu;
    bool lost = false;
    const Responder respond = [&](const Bytes& q) -> Bytes {
        if (lost && q.size() == 3 && q[0] == 0x22) {
            lost = false;
            return {0x7F, 0x22, 0x7F};
        }
        return holds_back(ecu, q);
    };
    int64_t now = 0;
    std::vector<Bytes> sent = steps(&e, 0, &now, respond, 4);
    ASSERT_EQ(sent.size(), 4u);
    ASSERT_TRUE(is(sent[0], {0x10, 0x03}));
    now = e.chans[0].next_sweep_us;
    sent = steps(&e, 0, &now, respond, 1);
    ASSERT_EQ(sent.size(), 1u);
    ASSERT_TRUE(is(sent[0], {0x22, 0xD1, 0x10}));
    lost = true;
    sent = steps(&e, 0, &now, respond, 4);
    ASSERT_EQ(sent.size(), 4u);
    EXPECT_TRUE(is(sent[0], {0x22, 0xD1, 0x11}));
    EXPECT_TRUE(is(sent[1], {0x10, 0x03}));
    EXPECT_TRUE(is(sent[2], {0x22, 0xD1, 0x11}));
    EXPECT_TRUE(is(sent[3], {0x22, 0xD1, 0x12}));
    EXPECT_EQ(e.chans[0].session_lost, 1u);
}

TEST(SessionControlTest, ADidRefusedInTheSessionIsDroppedAlone)
{
    CASE_ROWS_RUN(did_refused);
}
} // namespace
