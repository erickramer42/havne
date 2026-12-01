// File/layer: tests/test_session_control.cpp | test_obd2, Qt-free
// Testing: UNIT: SessionControlTest (the request engine's session step,
//          ADR-0060, with the time passed in)

#include <gtest/gtest.h>

#include "../core/src/request_engine.h"
#include "../core/src/request_setup.h"
#include "../core/src/uri_query.h"

#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;
constexpr int64_t kMs = 1000;

constexpr uint16_t kDid = 0x1E1C;    /* answered in either session */
constexpr uint16_t kExtDid = 0xD100; /* answered in the extended one only */

/* An ECU with an extended session, or none: 10 03 entered or refused with
 * refuse_nrc (silent: no answer at all), 10 01 left, 3E 00 answered;
 * kDid always, kExtDid only in the extended session (7F 22 31 in the
 * default one, as an ECU that keeps a DID to a session answers) */
struct Ecu {
    bool has_extended = true;
    uint8_t refuse_nrc = 0x12;
    bool silent_session = false;
    bool pending_first = false; /* 10 03 answered 7F 10 78 once first */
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

/* Sends channel c's next request at *now and answers it through respond
 * (silence waits the wait out); the bytes sent, or none when nothing was
 * due (the time then moves on a floor's gap) */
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

/* n requests (or idle steps) of channel c, what went out in order */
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

/* One channel: kDid in the rotation, kExtDid scanned */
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

} // namespace

TEST(SessionControlTest, OnlyTheExtendedSessionIsEntered)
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

/* The engine's own check, whatever reached its state: a session the
 * allow-list refuses is never sent, and the channel reads in default */
TEST(SessionControlTest, TheEngineNeverSendsASessionItsListRefuses)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    e.chans[0].session_asked = 0x02; /* as a bad caller might */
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

TEST(SessionControlTest, ARefusalReadsOnInTheDefaultSessionWithItsCode)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Ecu ecu;
    ecu.has_extended = false;
    ecu.refuse_nrc = 0x22;
    int64_t now = 0;
    std::vector<Bytes> sent = steps(&e, 0, &now, std::ref(ecu), 10);
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_REFUSED);
    EXPECT_EQ(e.chans[0].session_nrc, 0x22);
    EXPECT_EQ(count_of(sent, {0x10, 0x03}), 1u);
    EXPECT_GE(count_of(sent, {0x22, kDid >> 8, kDid & 0xFF}), 2u);
    EXPECT_EQ(e.scan[0].outcome, ECUIO_SCAN_REFUSED);
    /* a refusal stands: a recovery doesn't ask again */
    ecuio_engine_rescan(&e);
    sent = steps(&e, 0, &now, std::ref(ecu), 10);
    EXPECT_EQ(count_of(sent, {0x10, 0x03}), 0u);
    ecuio_request q;
    EXPECT_FALSE(ecuio_engine_session_leave(&e, 0, &q));
}

TEST(SessionControlTest, KeepaliveIsHeldToItsBounds)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, 1));
    EXPECT_EQ(e.keepalive_us, ECUIO_ENGINE_KEEPALIVE_MIN_US);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_S3_US));
    EXPECT_EQ(e.keepalive_us, ECUIO_ENGINE_KEEPALIVE_MAX_US);
    EXPECT_LT(ECUIO_ENGINE_KEEPALIVE_MAX_US, ECUIO_ENGINE_S3_US);
}

TEST(SessionControlTest, AScannedDidRefusedForALostSessionIsAskedAgain)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    e.scan_first = true;
    Ecu ecu;
    int64_t now = 0;
    /* entered, then the rotation's DID answered */
    ASSERT_TRUE(is(step(&e, 0, &now, std::ref(ecu)), {0x10, 0x03}));
    e.chans[0].session_fresh = false; /* as after another positive reply */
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

/* The close's wait for a request still out: its deadline, never past the
 * engine's wait from the close's start, a 78 extending nothing; a
 * channel not leaving, or with nothing out, adds nothing */
TEST(SessionControlTest, TheClosesWaitIsTheRequestsDeadlineWithinItsBound)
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
    EXPECT_EQ(ecuio_engine_leave_wait_until(&e, leave, sent + 10 * kMs),
              sent + 10 * kMs + ECUIO_ENGINE_WAIT_US)
        << "the bound, whatever the 78 says";
}

namespace {

/* ecuio_request_param over one key=value */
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

} // namespace

TEST(SessionControlTest, TheUriTakesTheDefaultOrTheExtendedSessionOnly)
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

namespace {

} // namespace

TEST(SessionControlTest, LossesFurtherApartThanTheWindowNeverAbandonIt)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Ecu ecu;
    int64_t now = 0;
    (void)steps(&e, 0, &now, std::ref(ecu), 4);
    const uint8_t lost[3] = {0x7F, 0x22, 0x7F};
    for (uint32_t i = 0; i < 2 * ECUIO_SESSION_LOSSES_MAX; ++i) {
        /* a read answered, then one refused for a lost session, then the
         * session entered again: one loss a window */
        now += ECUIO_ENGINE_LOSS_WINDOW_US / 2 + kMs;
        e.chans[0].last_sent_us = now; /* a keepalive kept it meanwhile */
        (void)steps(&e, 0, &now, std::ref(ecu), 3);
        int32_t r = ECUIO_ENGINE_NONE;
        for (int k = 0; k < 10 && r == ECUIO_ENGINE_NONE; ++k) {
            r = ecuio_engine_due(&e, 0, now);
            now += (r == ECUIO_ENGINE_NONE) ? ECUIO_ENGINE_GAP_US : 0;
        }
        ASSERT_GE(r, 0) << i; /* a read of the rotation */
        ecuio_engine_sent(&e, 0, r, true, now);
        (void)ecuio_engine_on_frame(&e, 0, lost, 3, now + kMs, nullptr);
        now += ECUIO_ENGINE_GAP_US;
        (void)steps(&e, 0, &now, std::ref(ecu), 1); /* 10 03 */
        ASSERT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED) << i;
    }
    EXPECT_EQ(e.chans[0].session_lost, 2 * ECUIO_SESSION_LOSSES_MAX);
}

TEST(SessionControlTest, TheCountsStopAt65535)
{
    static ecuio_request_engine e;
    uds_engine(&e);
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Ecu ecu;
    int64_t now = 0;
    e.chans[0].session_entries = 65534;
    e.chans[0].session_lost = 65535;
    (void)steps(&e, 0, &now, std::ref(ecu), 1);
    EXPECT_EQ(e.chans[0].session_entries, 65535);
    for (int i = 0; i < 2; ++i) {
        ecuio_engine_rescan(&e); /* a recovery: entered again */
        (void)steps(&e, 0, &now, std::ref(ecu), 1);
    }
    EXPECT_EQ(e.chans[0].session_entries, 65535);
    EXPECT_EQ(e.chans[0].session_lost, 65535);
    ecuio_channel_support_t s;
    ecuio_engine_support(&e, 0, &s);
    EXPECT_EQ(s.session_entries, 65535);
    EXPECT_EQ(s.session_lost, 65535);
}

TEST(SessionControlTest, TheReportNamesEachChannelsSession)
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

namespace {

/* D1A0 to D1AF: refused 7F 22 7F in either session */
constexpr uint16_t kHeldDid = 0xD1A0;

/* One channel, no scan: a rotation of each DID given, in order */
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

/* Ecu, but the held DIDs are kept to a session core never enters, and
 * D110 to D11F answer in either session */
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

} // namespace

/* A DID the module refuses 7F in the session while its other DIDs answer
 * there: the DID's own answer, not a lost session. It costs one re-entry,
 * whose loss is given back, and drops alone; the session stands. */
TEST(SessionControlTest, ADidRefusedInTheSessionIsDroppedAlone)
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
    /* the extended-only DID still reads in the session */
    EXPECT_GE(count_of(sent, {0x22, kExtDid >> 8, kExtDid & 0xFF}), 20u);
    ecuio_channel_support_t s;
    ecuio_engine_support(&e, 0, &s);
    EXPECT_EQ(s.session, ECUIO_SESSION_EXTENDED);
    EXPECT_EQ(s.session_lost, 0u);
}

/* The session-loss rule stands for a module whose reads all refuse once
 * it leaves the session: the same DID refused at each loss, but answered
 * after each re-entry, is a loss each time, and the bound abandons it */
TEST(SessionControlTest, AModuleWhoseReadsAllRefuseStillFallsBack)
{
    static ecuio_request_engine e;
    constexpr uint16_t kA = 0xD110;
    constexpr uint16_t kB = 0xD111;
    constexpr uint16_t kC = 0xD112;
    rotation_engine(&e, {kA, kB, kC});
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    /* in the session, out of it after three reads: with three DIDs in
     * turn and the refused one asked first once back in, A is the read
     * refused each time, and answered in between */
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

/* With the probe off nothing drops: the DID kept to another session is
 * asked on in each sweep, its own answer each time, and its loss is given
 * back once, never again for a later loss */
TEST(SessionControlTest, ADidRefusedInTheSessionWithTheProbeOffCostsOneEntry)
{
    static ecuio_request_engine e;
    rotation_engine(&e, {kDid, kHeldDid});
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    Ecu ecu;
    const Responder respond = [&](const Bytes& q) {
        return holds_back(ecu, q);
    };
    int64_t now = 0;
    std::vector<Bytes> sent = steps(&e, 0, &now, respond, 40);
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    EXPECT_EQ(count_of(sent, {0x10, 0x03}), 2u);
    EXPECT_EQ(e.chans[0].session_lost, 0u);
    EXPECT_GE(count_of(sent, {0x22, kHeldDid >> 8, kHeldDid & 0xFF}), 10u);
    EXPECT_EQ(e.requests[index_of(e, kHeldDid)].dropped, 0);
    /* a real loss (S3 run out) counts, and the DID's next refusals take
     * nothing from it */
    now = e.chans[0].last_sent_us + ECUIO_ENGINE_S3_US;
    sent = steps(&e, 0, &now, respond, 20);
    EXPECT_EQ(count_of(sent, {0x10, 0x03}), 1u);
    EXPECT_GE(count_of(sent, {0x22, kHeldDid >> 8, kHeldDid & 0xFF}), 5u);
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    EXPECT_EQ(e.chans[0].session_lost, 1u);
}

/* As many held DIDs as the bound, each between answered ones: each is
 * asked again first once back in, so each drops alone before the next
 * refusal can add to the window's losses */
TEST(SessionControlTest, SeveralHeldDidsEachDropAlone)
{
    static ecuio_request_engine e;
    rotation_engine(
        &e, {0xD110, kHeldDid, 0xD111, kHeldDid + 1, 0xD112, kHeldDid + 2});
    ASSERT_TRUE(ecuio_engine_session(&e, 0x03, ECUIO_ENGINE_KEEPALIVE_US));
    ecuio_engine_probe(&e);
    Ecu ecu;
    const Responder respond = [&](const Bytes& q) {
        return holds_back(ecu, q);
    };
    int64_t now = 0;
    const std::vector<Bytes> sent = steps(&e, 0, &now, respond, 40);
    ASSERT_LT(now, ECUIO_ENGINE_LOSS_WINDOW_US);
    EXPECT_EQ(e.chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
    EXPECT_EQ(count_of(sent, {0x10, 0x03}), 4u);
    EXPECT_EQ(e.chans[0].session_lost, 0u);
    for (uint16_t k = 0; k < 3; ++k) {
        const int held = index_of(e, static_cast<uint16_t>(kHeldDid + k));
        ASSERT_GE(held, 0);
        EXPECT_EQ(e.requests[held].dropped, ECUIO_DROP_ACCESS) << k;
        const int read = index_of(e, static_cast<uint16_t>(0xD110 + k));
        ASSERT_GE(read, 0);
        EXPECT_EQ(e.requests[read].dropped, 0) << k;
    }
}

/* A focus's sweep counts each row once: the read a lost session refused
 * and the one asked again after the entry are one ask, so the sweep
 * holds until the row after it has been asked too */
TEST(SessionControlTest, AReadAskedAgainAfterAnEntryCountsOnceTowardTheSweep)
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
    std::vector<Bytes> sent = steps(&e, 0, &now, respond, 4); /* one sweep */
    ASSERT_EQ(sent.size(), 4u);
    ASSERT_TRUE(is(sent[0], {0x10, 0x03}));
    now = e.chans[0].next_sweep_us; /* the next sweep's time */
    sent = steps(&e, 0, &now, respond, 1);
    ASSERT_EQ(sent.size(), 1u);
    ASSERT_TRUE(is(sent[0], {0x22, 0xD1, 0x10}));
    lost = true; /* the ECU leaves the session before the second read */
    sent = steps(&e, 0, &now, respond, 4);
    ASSERT_EQ(sent.size(), 4u);
    EXPECT_TRUE(is(sent[0], {0x22, 0xD1, 0x11}));
    EXPECT_TRUE(is(sent[1], {0x10, 0x03}));
    EXPECT_TRUE(is(sent[2], {0x22, 0xD1, 0x11}));
    EXPECT_TRUE(is(sent[3], {0x22, 0xD1, 0x12}));
    EXPECT_EQ(e.chans[0].session_lost, 1u);
}
