// File/layer: tests/test_sim_security.cpp | C++17, Qt-free, every platform
// Testing: UNIT: SimSecurityTest, FakeSecurityTest (test_obd2)
//
// The simulated ECU's security access (core/src/sim_security.h, ADR-0066
// section 2.7): the header by itself (the seed, the key, each refusal in
// its order, the lockout and its delay on a clock the case steps by
// hand), then in the engine ECU's session (sim_ecu.h), through the
// unbound sim, and as the fakes' ECU answers it (tests/fake_ecus.h).

#include "case_rows.h"
#include "ecuio/internal.h"
#include "ecuio/sim.h"
#include "fake_ecus.h"
#include "sim_ecu.h"
#include "sim_security.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;

constexpr int64_t kDelay = ECUIO_SIM_SECURITY_DELAY_US;

/* One ECU in the extended session, its clock the case's */
struct Ecu {
    ecuio_sim_security s;
    bool extended = true;
    int64_t now = 1000000;

    Bytes ask(const Bytes& req)
    {
        uint8_t out[32] = {};
        const uint32_t n =
            ecuio_sim_security_answer(s, extended, kDelay, now, req.data(),
                                      static_cast<uint32_t>(req.size()), out);
        return Bytes(out, out + n);
    }

    /* The right key for level's seed, as the header's transform has it */
    static Bytes key_for(uint8_t level)
    {
        const ecuio_sim_security_level* l = ecuio_sim_security_find(level);
        Bytes req = {0x27, static_cast<uint8_t>(level + 1)};
        req.resize(2u + l->bytes);
        ecuio_sim_security_key(l->seed, l->bytes, req.data() + 2);
        return req;
    }

    static Bytes wrong_key_for(uint8_t level)
    {
        Bytes req = key_for(level);
        req.back() ^= 0x01;
        return req;
    }

    Bytes did()
    {
        uint8_t out[8] = {};
        const uint32_t n = ecuio_sim_security_did(s, extended, out);
        return Bytes(out, out + n);
    }
};

const Bytes kNrc12 = {0x7F, 0x27, 0x12};
const Bytes kNrc13 = {0x7F, 0x27, 0x13};
const Bytes kNrc24 = {0x7F, 0x27, 0x24};
const Bytes kNrc35 = {0x7F, 0x27, 0x35};
const Bytes kNrc36 = {0x7F, 0x27, 0x36};
const Bytes kNrc37 = {0x7F, 0x27, 0x37};
const Bytes kNrc7F = {0x7F, 0x27, 0x7F};

CASE_ROWS(key_seed, case_rows::None);

CASE_ROW(key_seed, the_key_is_the_seed_reversed_and_xored_with_havne,
         no_fixture)
{
    const uint8_t seed[4] = {0x5A, 0x17, 0xC3, 0x08};
    uint8_t key[4] = {};
    ecuio_sim_security_key(seed, 4, key);
    EXPECT_EQ(key[0], 0x08 ^ 'H');
    EXPECT_EQ(key[1], 0xC3 ^ 'A');
    EXPECT_EQ(key[2], 0x17 ^ 'V');
    EXPECT_EQ(key[3], 0x5A ^ 'N');
    const ecuio_sim_security_level* one = ecuio_sim_security_find(0x01);
    ASSERT_NE(one, nullptr);
    EXPECT_EQ(Bytes(one->seed, one->seed + one->bytes), Bytes(seed, seed + 4));
    const uint8_t six[6] = {1, 2, 3, 4, 5, 6};
    uint8_t out[6] = {};
    ecuio_sim_security_key(six, 6, out);
    EXPECT_EQ(out[4], 2 ^ 'E');
    EXPECT_EQ(out[5], 1 ^ 'H');
}

CASE_ROWS(header_judges, Ecu);

CASE_ROW(header_judges, a_seed_for_a_level_already_unlocked_is_all_zeroes, e)
{
    e.ask({0x27, 0x01});
    e.ask(Ecu::key_for(0x01));
    EXPECT_EQ(e.ask({0x27, 0x01}), (Bytes{0x67, 0x01, 0, 0, 0, 0}));
    EXPECT_EQ(e.s.seed_out, 0) << "no key is owed for a zero seed";
    EXPECT_EQ(e.ask({0x27, 0x03})[2], 0x11);
    EXPECT_EQ(e.s.seed_out, 0x03);
    EXPECT_EQ(e.ask({0x27, 0x01}), (Bytes{0x67, 0x01, 0, 0, 0, 0}));
    EXPECT_EQ(e.ask(Ecu::key_for(0x03)), kNrc24);
    EXPECT_EQ(e.s.unlocked, 0x01);
    EXPECT_EQ(e.s.wrong, 0);
}

CASE_ROW(header_judges, each_refusal_comes_in_its_order, e)
{
    EXPECT_EQ(e.ask({0x27}), kNrc13) << "no sub-function";
    e.extended = false;
    EXPECT_EQ(e.ask({0x27}), kNrc7F) << "the session is judged first";
    EXPECT_EQ(e.ask({0x27, 0x01}), kNrc7F);
    EXPECT_EQ(e.ask({0x27, 0x05}), kNrc7F) << "the session before the level";
    EXPECT_EQ(e.did(), Bytes{})
        << "outside the session the DID is the caller's";
    e.extended = true;
    for (const unsigned sub : {0x00u, 0x05u, 0x06u, 0x7Fu, 0x81u, 0xFFu}) {
        EXPECT_EQ(e.ask({0x27, static_cast<uint8_t>(sub)}), kNrc12) << sub;
    }
    EXPECT_EQ(e.ask(Ecu::key_for(0x01)), kNrc24) << "a key with no seed out";
    EXPECT_EQ(e.ask({0x27, 0x02}), kNrc24)
        << "the sequence is judged before the key's length";
    EXPECT_EQ(e.ask({0x27, 0x01, 0x00}), kNrc13) << "a seed request too long";
    EXPECT_EQ(e.s.seed_out, 0);
    e.ask({0x27, 0x01});
    EXPECT_EQ(e.ask(Ecu::key_for(0x03)), kNrc24)
        << "another level's seed is out";
    Bytes shorter = Ecu::key_for(0x01);
    shorter.pop_back();
    EXPECT_EQ(e.ask(shorter), kNrc13);
    Bytes longer = Ecu::key_for(0x01);
    longer.push_back(0);
    EXPECT_EQ(e.ask(longer), kNrc13);
    EXPECT_EQ(e.s.seed_out, 0x01) << "a key of the wrong length spends no seed";
    EXPECT_EQ(e.s.wrong, 0);
    EXPECT_EQ(e.ask(Ecu::key_for(0x01)), (Bytes{0x67, 0x02}));
}

CASE_ROW(header_judges, a_key_is_asked_for_once, e)
{
    e.ask({0x27, 0x01});
    EXPECT_EQ(e.ask(Ecu::wrong_key_for(0x01)), kNrc35);
    EXPECT_EQ(e.ask(Ecu::key_for(0x01)), kNrc24)
        << "the right key after a wrong one needs a new seed";
    EXPECT_EQ(e.s.unlocked, 0);
    EXPECT_EQ(e.s.wrong, 1);
}

CASE_ROW(key_seed, a_key_wrong_in_any_one_byte_is_refused, no_fixture)
{
    for (const uint8_t level : {uint8_t{0x01}, uint8_t{0x03}}) {
        const Bytes right = Ecu::key_for(level);
        for (size_t i = 2; i < right.size(); ++i) {
            Ecu e;
            e.ask({0x27, level});
            Bytes key = right;
            key[i] ^= 0x80;
            EXPECT_EQ(e.ask(key), kNrc35) << int{level} << ", byte " << i;
            EXPECT_EQ(e.s.unlocked, 0);
        }
    }
}

TEST(SimSecurityTest, TheKeyIsTheSeedReversedAndXoredWithHavne)
{
    CASE_ROWS_RUN(key_seed);
}

CASE_ROW(header_judges,
         the_third_wrong_key_locks_and_the_delay_refuses_everything, e)
{
    for (int i = 0; i < 2; ++i) {
        e.ask({0x27, 0x01});
        EXPECT_EQ(e.ask(Ecu::wrong_key_for(0x01)), kNrc35) << i;
    }
    e.ask({0x27, 0x01});
    EXPECT_EQ(e.ask(Ecu::wrong_key_for(0x01)), kNrc36);
    EXPECT_EQ(e.s.delay_until_us, e.now + kDelay);
    EXPECT_EQ(e.ask({0x27, 0x01}), kNrc37);
    EXPECT_EQ(e.ask(Ecu::key_for(0x01)), kNrc37);
    EXPECT_EQ(e.ask({0x27, 0x03}), kNrc37);
    e.now += kDelay - 1;
    EXPECT_EQ(e.ask({0x27, 0x01}), kNrc37) << "a microsecond short";
    EXPECT_EQ(e.ask({0x27, 0x05}), kNrc12);
    e.now += 1;
    EXPECT_EQ(e.ask({0x27, 0x01}).size(), 6u) << "the delay has passed";
    EXPECT_EQ(e.ask(Ecu::key_for(0x01)), (Bytes{0x67, 0x02}));
    EXPECT_EQ(e.s.wrong, 0) << "a right key zeroes the count";
}

CASE_ROW(header_judges, the_wrong_keys_of_both_levels_count_together, e)
{
    e.ask({0x27, 0x01});
    EXPECT_EQ(e.ask(Ecu::wrong_key_for(0x01)), kNrc35);
    e.ask({0x27, 0x03});
    EXPECT_EQ(e.ask(Ecu::wrong_key_for(0x03)), kNrc35);
    e.ask({0x27, 0x01});
    EXPECT_EQ(e.ask(Ecu::wrong_key_for(0x01)), kNrc36);
}

CASE_ROW(header_judges,
         a_lock_takes_the_unlock_and_the_seed_and_keeps_the_count, e)
{
    e.ask({0x27, 0x01});
    e.ask(Ecu::wrong_key_for(0x01));
    e.ask({0x27, 0x01});
    e.ask(Ecu::key_for(0x01));
    e.ask({0x27, 0x03});
    e.ask(Ecu::wrong_key_for(0x03));
    e.ask({0x27, 0x03});
    ASSERT_EQ(e.s.unlocked, 0x01);
    ASSERT_EQ(e.s.seed_out, 0x03);
    ASSERT_EQ(e.s.wrong, 1);
    ecuio_sim_security_lock(e.s);
    EXPECT_EQ(e.s.unlocked, 0);
    EXPECT_EQ(e.s.seed_out, 0);
    EXPECT_EQ(e.s.wrong, 1);
    EXPECT_EQ(e.did(), (Bytes{0x7F, 0x22, 0x33}));
    EXPECT_EQ(e.ask(Ecu::key_for(0x03)), kNrc24);
}

/* A node's session and the engine ECU behind it, the clock the case's */
struct Node {
    ecuio_sim_ecu ecu;
    ecuio_sim_session s;
    bool has_extended = true;
    int64_t now = 0;
    bool handled = false;

    Node()
    {
        std::memcpy(ecu.config.vin, ECUIO_SIM_DEFAULT_VIN,
                    sizeof ECUIO_SIM_DEFAULT_VIN);
    }

    /* As sim.cpp's node answers: the session's services first, then the
     * engine ECU's */
    Bytes ask(const Bytes& req)
    {
        uint8_t out[ECUIO_SIM_REPLY_MAX] = {};
        uint32_t n = ecuio_sim_session_answer(
            s, has_extended, has_extended, now, req.data(),
            static_cast<uint32_t>(req.size()), out, &handled);
        if (!handled) {
            n = ecuio_sim_answer(ecu, s, req.data(),
                                 static_cast<uint32_t>(req.size()), false, out);
        }
        return Bytes(out, out + n);
    }

    void unlock()
    {
        ask({0x27, 0x01});
        EXPECT_EQ(ask(Ecu::key_for(0x01)), (Bytes{0x67, 0x02}));
    }
};

const Bytes kD210 = {0x22, 0xD2, 0x10};
const Bytes kD210Data = {0x62, 0xD2, 0x10, 0x4B, 0x2D};
const Bytes kDenied = {0x7F, 0x22, 0x33};
const Bytes kNoDid = {0x7F, 0x22, 0x31};
const Bytes kEntered = {0x50, 0x03, 0x00, 0x32, 0x01, 0xF4};

CASE_ROW(header_judges, a_strict_ecu_wants_its_key_straight_after_its_seed, e)
{
    e.ask({0x27, 0x01});
    ecuio_sim_security_between(e.s);
    EXPECT_EQ(e.ask(Ecu::key_for(0x01)), (Bytes{0x67, 0x02}))
        << "not strict: the seed stands";

    Ecu strict;
    strict.s.strict = true;
    strict.ask({0x27, 0x01});
    ASSERT_EQ(strict.s.seed_out, 0x01);
    ecuio_sim_security_between(strict.s);
    EXPECT_EQ(strict.s.seed_out, 0);
    EXPECT_EQ(strict.ask(Ecu::key_for(0x01)), kNrc24);
    EXPECT_EQ(strict.s.wrong, 0) << "a sequence error is no wrong key";
    EXPECT_EQ(strict.s.unlocked, 0);
    strict.ask({0x27, 0x01});
    EXPECT_EQ(strict.ask(Ecu::key_for(0x01)), (Bytes{0x67, 0x02}))
        << "straight after its seed";
    ecuio_sim_security_between(strict.s);
    EXPECT_EQ(strict.s.unlocked, 0x01) << "an unlock isn't a seed out";
    ecuio_sim_security_lock(strict.s);
    EXPECT_TRUE(strict.s.strict) << "a session entered leaves it strict";

    for (const Bytes& between : {Bytes{0x3E, 0x00}, Bytes{0x3E, 0x80}, kD210,
                                 Bytes{0x01, 0x0C}, Bytes{0x10, 0x05}}) {
        Node n;
        n.s.security.strict = true;
        n.ask({0x10, 0x03});
        n.ask({0x27, 0x01});
        n.ask(between);
        EXPECT_EQ(n.ask(Ecu::key_for(0x01)), kNrc24) << int{between[0]};
        Node easy;
        easy.ask({0x10, 0x03});
        easy.ask({0x27, 0x01});
        easy.ask(between);
        EXPECT_EQ(easy.ask(Ecu::key_for(0x01)), (Bytes{0x67, 0x02}))
            << int{between[0]};
    }
    Node n;
    n.s.security.strict = true;
    n.ask({0x10, 0x03});
    n.ask({0x27, 0x03});
    n.ask({0x27, 0x01});
    EXPECT_EQ(n.ask(Ecu::key_for(0x01)), (Bytes{0x67, 0x02}));
}

TEST(SimSecurityTest, TheHeaderJudgesEachSeedKeyAndCount)
{
    CASE_ROWS_RUN(header_judges);
}

CASE_ROWS(session_entered, Node);

CASE_ROW(session_entered, the_gated_did_follows_the_session_and_the_unlock, n)
{
    EXPECT_EQ(n.ask(kD210), kNoDid) << "the default session, as D200";
    n.ask({0x10, 0x03});
    EXPECT_EQ(n.ask(kD210), kDenied);
    EXPECT_EQ(n.ask({0x22, 0xD2, 0x00}), (Bytes{0x62, 0xD2, 0x00, 0x1A, 0x2C}))
        << "the session's own DIDs need no unlock";
    n.unlock();
    EXPECT_EQ(n.ask(kD210), kD210Data);
    EXPECT_EQ(n.ask({0x22, 0xD2, 0x10, 0x00}), kNoDid) << "a longer request";

    uint8_t out[ECUIO_SIM_REPLY_MAX] = {};
    const uint32_t len =
        ecuio_sim_answer(n.ecu, kD210.data(), 3, false, out, true);
    EXPECT_EQ(Bytes(out, out + len), kNoDid);
}

CASE_ROW(session_entered, every_session_entered_or_left_locks_it, n)
{
    n.ask({0x10, 0x03});
    n.unlock();
    EXPECT_EQ(n.ask({0x3E, 0x00}), (Bytes{0x7E, 0x00}));
    EXPECT_EQ(n.ask({0x10, 0x05}), (Bytes{0x7F, 0x10, 0x12}));
    EXPECT_EQ(n.ask(kD210), kD210Data) << "a keep-alive and a refused session";

    EXPECT_EQ(n.ask({0x10, 0x03}), kEntered);
    EXPECT_EQ(n.ask(kD210), kDenied) << "the session entered anew";
    n.unlock();
    n.ask({0x10, 0x01});
    n.ask({0x10, 0x03});
    EXPECT_EQ(n.ask(kD210), kDenied) << "left and entered";

    n.unlock();
    n.now += ECUIO_SIM_S3_US - 1;
    EXPECT_EQ(n.ask(kD210), kD210Data) << "a microsecond inside S3";
    n.now += ECUIO_SIM_S3_US;
    EXPECT_EQ(n.ask(kD210), kNoDid) << "S3 of silence";
    EXPECT_EQ(n.s.security.unlocked, 0);
    n.ask({0x10, 0x03});
    EXPECT_EQ(n.ask(kD210), kDenied);
}

CASE_ROW(session_entered, a27_keeps_the_session_as_any_request_does, n)
{
    n.ask({0x10, 0x03});
    n.now += ECUIO_SIM_S3_US - 1;
    EXPECT_EQ(n.ask({0x27, 0x01}).size(), 6u);
    n.now += ECUIO_SIM_S3_US - 1;
    EXPECT_EQ(n.ask(Ecu::key_for(0x01)), (Bytes{0x67, 0x02}))
        << "S3 runs from the seed's request";
}

CASE_ROW(session_entered, a_session_left_keeps_the_count_and_the_delay, n)
{
    n.ask({0x10, 0x03});
    for (int i = 0; i < 3; ++i) {
        n.ask({0x27, 0x01});
        n.ask(Ecu::wrong_key_for(0x01));
    }
    EXPECT_EQ(n.ask({0x27, 0x01}), kNrc37);
    n.ask({0x10, 0x01});
    n.ask({0x10, 0x03});
    EXPECT_EQ(n.ask({0x27, 0x01}), kNrc37) << "a new session ends no delay";
    n.now += ECUIO_SIM_SECURITY_DELAY_US; /* past S3 too: back in default */
    EXPECT_EQ(n.ask({0x27, 0x01}), kNrc7F);
    n.ask({0x10, 0x03});
    n.ask({0x27, 0x01});
    EXPECT_EQ(n.ask(Ecu::wrong_key_for(0x01)), kNrc36)
        << "the count is the ECU's, not the session's";
}

TEST(SimSecurityTest, EverySessionEnteredOrLeftLocksIt)
{
    CASE_ROWS_RUN(session_entered);
}

struct Unbound {
    ecuio_sim_t* sim = nullptr;
    int64_t t = 0;

    explicit Unbound(const char* uri)
    {
        EXPECT_EQ(ecuio_sim_create_unbound(uri, 0, &sim), ECUIO_OK)
            << uri << ": " << ecuio_last_error_detail();
    }
    ~Unbound() { ecuio_sim_destroy(sim); }
    Unbound(const Unbound&) = delete;
    Unbound& operator=(const Unbound&) = delete;

    /* The one reply to req on id at the case's time, empty for none */
    Bytes ask(uint32_t id, const Bytes& req)
    {
        std::vector<ecuio_sim_reply_t> r(ECUIO_SIM_MAX_REPLIES);
        uint32_t n = 0;
        EXPECT_EQ(ecuio_sim_ask(sim, id, req.data(),
                                static_cast<uint32_t>(req.size()), t, r.data(),
                                ECUIO_SIM_MAX_REPLIES, &n),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_LE(n, 1u);
        return n == 0 ? Bytes{} : Bytes(r[0].data, r[0].data + r[0].length);
    }
};

CASE_ROWS(unbound_sim, case_rows::None);

CASE_ROW(unbound_sim, an_unbound_sim_unlocks_and_reads_the_gated_did,
         no_fixture)
{
    Unbound u("mock://ask?values=canned&modules=2");
    ASSERT_NE(u.sim, nullptr);
    EXPECT_EQ(u.ask(0x7E0, kD210), kNoDid);
    EXPECT_EQ(u.ask(0x7E0, {0x27, 0x01}), kNrc7F);
    EXPECT_EQ(u.ask(0x7E0, {0x10, 0x03}), kEntered);
    EXPECT_EQ(u.ask(0x7E0, kD210), kDenied);
    EXPECT_EQ(u.ask(0x7E0, {0x27, 0x01}),
              (Bytes{0x67, 0x01, 0x5A, 0x17, 0xC3, 0x08}));
    EXPECT_TRUE(u.ask(0x7DF, {0x27, 0x02, 0, 0, 0, 0}).empty())
        << "a functional 27 is unanswered";
    EXPECT_EQ(u.ask(0x7E0, Ecu::key_for(0x01)), (Bytes{0x67, 0x02}))
        << "and spent no seed";
    EXPECT_EQ(u.ask(0x7E0, kD210), kD210Data);

    const Bytes seed = u.ask(0x7E0, {0x27, 0x03});
    ASSERT_EQ(seed.size(), 18u);
    EXPECT_EQ(u.ask(0x7E0, Ecu::key_for(0x03)), (Bytes{0x67, 0x04}));

    EXPECT_EQ(u.ask(0x7E1, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x11}));
    EXPECT_EQ(u.ask(0x7E1, kD210), kNoDid);

    EXPECT_EQ(u.ask(0x7E0, {0x10, 0x01}),
              (Bytes{0x50, 0x01, 0x00, 0x32, 0x01, 0xF4}));
    EXPECT_EQ(u.ask(0x7E0, {0x10, 0x03}), kEntered);
    EXPECT_EQ(u.ask(0x7E0, kD210), kDenied)
        << "the unlock went with the session";
}

CASE_ROW(unbound_sim, an_unbound_sims_lockout_runs_on_the_callers_clock,
         no_fixture)
{
    Unbound u("mock://ask?values=canned");
    ASSERT_NE(u.sim, nullptr);
    u.ask(0x7E0, {0x10, 0x03});
    for (int i = 0; i < 2; ++i) {
        u.ask(0x7E0, {0x27, 0x01});
        EXPECT_EQ(u.ask(0x7E0, Ecu::wrong_key_for(0x01)), kNrc35);
    }
    u.ask(0x7E0, {0x27, 0x01});
    EXPECT_EQ(u.ask(0x7E0, Ecu::wrong_key_for(0x01)), kNrc36);
    const int64_t locked = u.t;
    const int64_t ten_s = 10000000; /* the delay as it ships */
    /* the ECU's clock goes by ticks: stay a tick clear of the edge */
    while (u.t + 2000000 < locked + ten_s) {
        u.t += 2000000;
        EXPECT_EQ(u.ask(0x7E0, {0x3E, 0x00}), (Bytes{0x7E, 0x00}));
        EXPECT_EQ(u.ask(0x7E0, {0x27, 0x01}), kNrc37) << u.t;
    }
    u.t = locked + ten_s - ECUIO_SIM_TICK_US;
    EXPECT_EQ(u.ask(0x7E0, {0x27, 0x01}), kNrc37) << "a tick short";
    u.t = locked + ten_s + ECUIO_SIM_TICK_US;
    EXPECT_EQ(u.ask(0x7E0, {0x27, 0x01}).size(), 6u);
    EXPECT_EQ(u.ask(0x7E0, Ecu::key_for(0x01)), (Bytes{0x67, 0x02}));
    EXPECT_EQ(u.ask(0x7E0, kD210), kD210Data);
}

CASE_ROW(unbound_sim, a_lockout_near_the_clocks_end_still_runs, no_fixture)
{
    Unbound u("mock://ask?values=canned");
    ASSERT_NE(u.sim, nullptr);
    u.t = INT64_MAX - 1;
    EXPECT_EQ(u.ask(0x7E0, {0x10, 0x03}), kEntered);
    for (int i = 0; i < 2; ++i) {
        u.ask(0x7E0, {0x27, 0x01});
        EXPECT_EQ(u.ask(0x7E0, Ecu::wrong_key_for(0x01)), kNrc35);
    }
    u.ask(0x7E0, {0x27, 0x01});
    EXPECT_EQ(u.ask(0x7E0, Ecu::wrong_key_for(0x01)), kNrc36);
    EXPECT_EQ(u.ask(0x7E0, {0x27, 0x01}), kNrc37);
}

CASE_ROW(unbound_sim, a_sim_is_made_strict_by_its_test_switch, no_fixture)
{
    Unbound u("mock://ask?values=canned");
    ASSERT_NE(u.sim, nullptr);
    ecuio_sim_test_set_strict(nullptr, 1);
    EXPECT_EQ(u.ask(0x7E0, {0x10, 0x03}), kEntered);
    u.ask(0x7E0, {0x27, 0x01});
    EXPECT_EQ(u.ask(0x7E0, {0x3E, 0x00}), (Bytes{0x7E, 0x00}));
    EXPECT_EQ(u.ask(0x7E0, Ecu::key_for(0x01)), (Bytes{0x67, 0x02}))
        << "off by default";

    ecuio_sim_test_set_strict(u.sim, 1);
    EXPECT_EQ(u.ask(0x7E0, {0x10, 0x03}), kEntered);
    u.ask(0x7E0, {0x27, 0x01});
    EXPECT_EQ(u.ask(0x7E0, {0x3E, 0x00}), (Bytes{0x7E, 0x00}));
    EXPECT_EQ(u.ask(0x7E0, Ecu::key_for(0x01)), kNrc24);
    u.ask(0x7E0, {0x27, 0x01});
    (void)u.ask(0x7DF, {0x01, 0x0C});
    EXPECT_EQ(u.ask(0x7E0, Ecu::key_for(0x01)), kNrc24)
        << "a functional request spends the seed too";
    u.ask(0x7E0, {0x27, 0x01});
    EXPECT_EQ(u.ask(0x7E0, Ecu::key_for(0x01)), (Bytes{0x67, 0x02}));
    EXPECT_EQ(u.ask(0x7E0, kD210), kD210Data);

    ecuio_sim_test_set_strict(u.sim, 0);
    EXPECT_EQ(u.ask(0x7E0, {0x10, 0x03}), kEntered);
    u.ask(0x7E0, {0x27, 0x01});
    EXPECT_EQ(u.ask(0x7E0, kD210), kDenied);
    (void)u.ask(0x7DF, {0x01, 0x0C});
    EXPECT_EQ(u.ask(0x7E0, Ecu::key_for(0x01)), (Bytes{0x67, 0x02}))
        << "and off again";
}

TEST(SimSecurityTest, AnUnboundSimUnlocksAndReadsTheGatedDid)
{
    CASE_ROWS_RUN(unbound_sim);
}

/* The fakes' state is the process's: each row starts and ends clean */
struct Fakes {
    Fakes() { clean(); }
    ~Fakes() { clean(); }

    static void clean()
    {
        fake_ecu::set_module_dids(nullptr);
        fake_ecu::reset_sessions();
        fake_ecu::reset_security();
        fake_ecu::security_delay_ms() = 0;
        fake_ecu::security_strict() = false;
    }
};

Bytes ask(uint32_t rx, const Bytes& req)
{
    uint8_t out[fake_ecu::kReplyMax] = {};
    size_t n = 0;
    if (!fake_ecu::answer_for(rx, req.data(), req.size(), -1, out, &n)) {
        return Bytes{};
    }
    return Bytes(out, out + n);
}

CASE_ROWS(engine_ecu, Fakes);

CASE_ROW(engine_ecu, the_engine_ecu_unlocks_in_its_session_by_its_reply_id,
         fixture)
{
    EXPECT_EQ(ask(0x7E8, {0x27, 0x01}), kNrc7F);
    EXPECT_EQ(ask(0x7E8, kD210), kNoDid)
        << "outside the session, a DID as any it lacks";
    ask(0x7E8, {0x10, 0x03});
    ask(0x7E9, {0x10, 0x03});
    EXPECT_EQ(ask(0x7E8, kD210), kDenied);
    EXPECT_EQ(ask(0x7E8, {0x27, 0x01}),
              (Bytes{0x67, 0x01, 0x5A, 0x17, 0xC3, 0x08}));
    EXPECT_EQ(ask(0x7E9, Ecu::key_for(0x01)), kNrc24)
        << "the seed is out on the other ECU";
    EXPECT_EQ(ask(0x7E8, Ecu::key_for(0x01)), (Bytes{0x67, 0x02}));
    EXPECT_EQ(ask(0x7E8, kD210), kD210Data);
    EXPECT_EQ(ask(0x7E9, kD210), kDenied) << "the unlock is the ECU's own";
    EXPECT_EQ(ask(0x7E8, {0x22, 0xD2, 0x00}),
              (Bytes{0x62, 0xD2, 0x00, 0x1A, 0x2C}));

    ASSERT_EQ(ask(0x7E8, {0x27, 0x03}).size(), 18u);
    EXPECT_EQ(ask(0x7E8, Ecu::key_for(0x03)), (Bytes{0x67, 0x04}));

    EXPECT_EQ(ask(0x7E8, {0x10, 0x03}), kEntered);
    EXPECT_EQ(ask(0x7E8, kD210), kDenied) << "the session entered anew";
    ask(0x7E8, {0x27, 0x01});
    ask(0x7E8, Ecu::key_for(0x01));
    ask(0x7E8, {0x10, 0x01});
    ask(0x7E8, {0x10, 0x03});
    EXPECT_EQ(ask(0x7E8, kD210), kDenied) << "left and entered";
    ask(0x7E8, {0x27, 0x01});
    ask(0x7E8, Ecu::key_for(0x01));
    fake_ecu::reset_security();
    EXPECT_EQ(ask(0x7E8, kD210), kDenied) << "reset_security locks every ECU";
}

CASE_ROW(engine_ecu, the_strict_knob_spends_a_seed_on_any_request_between,
         fixture)
{
    ask(0x7E8, {0x10, 0x03});
    ask(0x7E8, {0x27, 0x01});
    ask(0x7E8, {0x3E, 0x00});
    EXPECT_EQ(ask(0x7E8, Ecu::key_for(0x01)), (Bytes{0x67, 0x02}))
        << "off by default";

    fake_ecu::security_strict() = true;
    ask(0x7E8, {0x10, 0x03});
    for (const Bytes& between : {Bytes{0x3E, 0x00}, Bytes{0x22, 0xD2, 0x00},
                                 Bytes{0x01, 0x0C}, kD210}) {
        ask(0x7E8, {0x27, 0x01});
        ask(0x7E8, between);
        EXPECT_EQ(ask(0x7E8, Ecu::key_for(0x01)), kNrc24) << int{between[0]};
    }
    ask(0x7E8, {0x27, 0x01});
    ask(0x7E9, {0x3E, 0x00});
    ask(0x7E8, {0x27, 0x01});
    EXPECT_EQ(ask(0x7E8, Ecu::key_for(0x01)), (Bytes{0x67, 0x02}));
    EXPECT_EQ(ask(0x7E8, kD210), kD210Data);
}

CASE_ROW(engine_ecu, a_module_has_no_security_access, fixture)
{
    ASSERT_TRUE(fake_ecu::set_module_dids("7E9:D801=00 12"));
    EXPECT_EQ(ask(0x7E9, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x11}));
    EXPECT_EQ(ask(0x7E9, kD210), kNoDid);
    EXPECT_EQ(ask(0x7E9, {0x10, 0x01}),
              (Bytes{0x50, 0x01, 0x00, 0x32, 0x01, 0xF4}));
    EXPECT_EQ(ask(0x7E9, {0x27, 0x01}), (Bytes{0x7F, 0x27, 0x11}));
}

CASE_ROW(engine_ecu, the_lockouts_delay_is_the_knobs, fixture)
{
    using clock = std::chrono::steady_clock;
    fake_ecu::security_delay_ms() = 300;
    ask(0x7E8, {0x10, 0x03});
    for (int i = 0; i < 2; ++i) {
        ask(0x7E8, {0x27, 0x01});
        EXPECT_EQ(ask(0x7E8, Ecu::wrong_key_for(0x01)), kNrc35);
    }
    ask(0x7E8, {0x27, 0x01});
    const clock::time_point before = clock::now();
    EXPECT_EQ(ask(0x7E8, Ecu::wrong_key_for(0x01)), kNrc36);
    /* a stalled runner can pass the knob's time before the first ask */
    Bytes got = ask(0x7E8, {0x27, 0x01});
    if (clock::now() - before < std::chrono::milliseconds(300)) {
        EXPECT_EQ(got, kNrc37) << "inside the delay";
    }
    const clock::time_point give_up = before + std::chrono::seconds(5);
    while (got == kNrc37 && clock::now() < give_up) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        got = ask(0x7E8, {0x27, 0x01});
    }
    ASSERT_EQ(got.size(), 6u) << "the delay ended inside the case's bound";
    EXPECT_GE(clock::now() - before, std::chrono::milliseconds(300));
    EXPECT_EQ(ask(0x7E8, Ecu::key_for(0x01)), (Bytes{0x67, 0x02}));
}

TEST(FakeSecurityTest, TheEngineEcuUnlocksInItsSessionByItsReplyId)
{
    CASE_ROWS_RUN(engine_ecu);
}

} // namespace
