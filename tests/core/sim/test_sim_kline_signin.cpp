#include "../../../core/src/sim/sim_kline.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;

Bytes cat(Bytes a, const Bytes& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

Bytes refused(uint8_t nrc)
{
    return {0x7F, 0x31, nrc};
}

const ecuio_sim_kline_signin_config kLayout = [] {
    ecuio_sim_kline_signin_config c;
    c.on = true;
    return c;
}();
const Bytes kNonce = {0x10, 0x20, 0x30, 0x40};
const Bytes kIdentity = {0x1A, kLayout.identity};
const Bytes kRequest = cat({0x31, kLayout.request, 0x53, 0x49}, kNonce);
const Bytes kSignedIn = {0x71, kLayout.answer};
const Bytes kProgramming = {0x10, 0x85};
const Bytes kProgrammingOn = {0x50, 0x85};

ecuio_sim_kline_config signing()
{
    ecuio_sim_kline_config c;
    c.signin = kLayout;
    return c;
}

struct Module {
    ecuio_sim_kline k;
    int64_t now_us = 0;

    explicit Module(const ecuio_sim_kline_config& config = signing())
    {
        EXPECT_TRUE(ecuio_sim_kline_arm(k, config));
    }

    Bytes ask(const Bytes& q)
    {
        uint8_t out[ECUIO_SIM_KLINE_REPLY_MAX] = {};
        const uint32_t n = ecuio_sim_kline_answer(
            k, now_us, q.data(), static_cast<uint32_t>(q.size()), out);
        return Bytes(out, out + n);
    }

    Bytes answer()
    {
        const Bytes identity = ask(kIdentity);
        const Bytes challenge = ask(kRequest);
        EXPECT_EQ(challenge.size(), 2u + ECUIO_SIM_KLINE_RANDOM_BYTES);
        const Bytes seed = cat(cat(kNonce, identity), challenge);
        Bytes out(ECUIO_SIM_KLINE_SIGNIN_OUT_BYTES);
        ecuio_sim_kline_throwaway_key(seed.data(),
                                      static_cast<uint32_t>(seed.size()),
                                      out.data());
        return cat({0x31, kLayout.answer}, out);
    }
};

Bytes flipped(Bytes answer)
{
    answer.back() = static_cast<uint8_t>(answer.back() ^ 0x01);
    return answer;
}

TEST(SimKlineSigninTest, TheThrowawayKeySignsInOnceAndOpensTheProgrammingSession)
{
    Module m;
    EXPECT_EQ(m.ask(kProgramming), (Bytes{0x7F, 0x10, ECUIO_SIM_NRC_DENIED}))
        << "no programming session before a sign-in";
    const Bytes first = m.ask(kRequest);
    ASSERT_EQ(first.size(), 10u);
    EXPECT_EQ(Bytes(first.begin(), first.begin() + 2),
              (Bytes{0x71, kLayout.request}));
    const Bytes again = m.ask(kRequest);
    EXPECT_NE(first, again) << "each challenge has its own random";
    EXPECT_EQ(Bytes(m.k.nonce, m.k.nonce + 4), kNonce);

    EXPECT_EQ(m.ask(m.answer()), kSignedIn);
    EXPECT_TRUE(m.k.signed_in);
    EXPECT_EQ(m.k.signins, 1u);
    EXPECT_EQ(m.ask(kRequest), refused(ECUIO_SIM_NRC_SEQUENCE))
        << "never twice";
    EXPECT_EQ(m.ask(kProgramming), kProgrammingOn);
    EXPECT_FALSE(m.k.running);
    EXPECT_EQ(m.ask(kRequest), refused(ECUIO_SIM_NRC_RANGE))
        << "the bootloader's 31 is its own";

    Module plain{ecuio_sim_kline_config{}};
    EXPECT_EQ(plain.ask(kRequest), refused(ECUIO_SIM_NRC_NOT_SUPPORTED))
        << "a module with no sign-in";
    EXPECT_EQ(plain.ask(kProgramming), kProgrammingOn);
}

TEST(SimKlineSigninTest, EachRefusalSpendsTheChallengeAndCountsOnlyAWrongOut)
{
    const Bytes no_request =
        cat({0x31, kLayout.answer}, Bytes(ECUIO_SIM_KLINE_SIGNIN_OUT_BYTES));
    const struct {
        const char* name;
        Bytes (*send)(Module&, const Bytes& answer);
        uint8_t nrc;
        uint8_t counted;
    } rows[] = {
        {"an id of neither",
         [](Module&, const Bytes&) { return Bytes{0x31, 0xA2, 0x00}; },
         ECUIO_SIM_NRC_RANGE, 0},
        {"no id", [](Module&, const Bytes&) { return Bytes{0x31}; },
         ECUIO_SIM_NRC_LENGTH, 0},
        {"an answer after another request",
         [](Module& m, const Bytes& a) {
             m.ask(kIdentity);
             return a;
         },
         ECUIO_SIM_NRC_SEQUENCE, 0},
        {"an answer past its window",
         [](Module& m, const Bytes& a) {
             m.now_us += kLayout.window_us + 1;
             return a;
         },
         ECUIO_SIM_NRC_SEQUENCE, 0},
        {"a short out",
         [](Module&, const Bytes& a) { return Bytes(a.begin(), a.end() - 1); },
         ECUIO_SIM_NRC_LENGTH, 0},
        {"a long out", [](Module&, const Bytes& a) { return cat(a, {0x00}); },
         ECUIO_SIM_NRC_LENGTH, 0},
        {"a wrong out", [](Module&, const Bytes& a) { return flipped(a); },
         ECUIO_SIM_NRC_INVALID_KEY, 1},
        {"an out past the modulus",
         [](Module&, const Bytes&) {
             return cat({0x31, kLayout.answer}, Bytes(8, 0xFF));
         },
         ECUIO_SIM_NRC_INVALID_KEY, 1},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.name);
        Module m;
        const Bytes answer = m.answer();
        EXPECT_EQ(m.ask(row.send(m, answer)), refused(row.nrc));
        EXPECT_EQ(m.k.signin_wrong, row.counted);
        EXPECT_FALSE(m.k.signed_in);
        EXPECT_EQ(m.ask(answer), refused(ECUIO_SIM_NRC_SEQUENCE))
            << "the challenge is spent";
        EXPECT_EQ(m.k.security.wrong, 0) << "the 27 count is its own";
    }

    Module m;
    EXPECT_EQ(m.ask(no_request), refused(ECUIO_SIM_NRC_SEQUENCE));
    EXPECT_EQ(m.ask(cat(kRequest, {0x00})), refused(ECUIO_SIM_NRC_LENGTH));
    Bytes other = kRequest;
    other[2] = 0x54;
    EXPECT_EQ(m.ask(other), refused(ECUIO_SIM_NRC_RANGE)) << "another prefix";
    ASSERT_EQ(m.ask({0x10, ECUIO_SIM_KLINE_DEVELOPMENT}).size(), 2u);
    EXPECT_EQ(m.ask(kRequest), refused(ECUIO_SIM_KLINE_NRC_MODE))
        << "outside the default session";
    EXPECT_FALSE(m.k.challenged);

    ecuio_mock::DriveCycle car;
    car.running = true;
    ecuio_sim_kline_config c = signing();
    c.car = &car;
    Module running(c);
    EXPECT_EQ(running.ask(kRequest), refused(ECUIO_SIM_NRC_CONDITIONS))
        << "with the engine running";
    EXPECT_EQ(running.ask(kProgramming),
              (Bytes{0x7F, 0x10, ECUIO_SIM_NRC_CONDITIONS}))
        << "the engine is judged before the sign-in";
    EXPECT_EQ(m.k.signin_wrong + running.k.signin_wrong, 0);
}

TEST(SimKlineSigninTest, ThreeWrongOutsLockTheThrowawaySignInOutForItsDelay)
{
    Module m;
    for (int i = 1; i < ECUIO_SIM_SECURITY_WRONG_MAX; ++i) {
        EXPECT_EQ(m.ask(flipped(m.answer())),
                  refused(ECUIO_SIM_NRC_INVALID_KEY))
            << i;
    }
    EXPECT_EQ(m.ask(flipped(m.answer())), refused(ECUIO_SIM_NRC_ATTEMPTS));
    EXPECT_TRUE(m.k.signin_delayed);
    m.now_us += kLayout.delay_us - 1;
    EXPECT_EQ(m.ask(kRequest), refused(ECUIO_SIM_NRC_DELAY));
    EXPECT_EQ(m.ask({0x10, 0x81}), (Bytes{0x50, 0x81}));
    EXPECT_EQ(m.ask(kRequest), refused(ECUIO_SIM_NRC_DELAY))
        << "a session change keeps the delay";
    m.now_us += 1;
    EXPECT_EQ(m.ask(flipped(m.answer())), refused(ECUIO_SIM_NRC_ATTEMPTS))
        << "after the delay one more wrong out locks again";
    m.now_us += kLayout.delay_us;
    EXPECT_EQ(m.ask(m.answer()), kSignedIn);
    EXPECT_EQ(m.k.signin_wrong, 0);
}

TEST(SimKlineSigninTest, ASessionEndDropsTheSignInAndAnArmRefusesABadLayout)
{
    Module m;
    ASSERT_EQ(m.ask(m.answer()), kSignedIn);
    EXPECT_EQ(m.ask({0x10, 0x81}), (Bytes{0x50, 0x81}));
    EXPECT_FALSE(m.k.signed_in);
    EXPECT_EQ(m.ask(kProgramming), (Bytes{0x7F, 0x10, ECUIO_SIM_NRC_DENIED}));
    ASSERT_EQ(m.ask(m.answer()), kSignedIn) << "signed in again";
    ecuio_sim_kline_power_cycle(m.k);
    EXPECT_FALSE(m.k.signed_in);

    ecuio_sim_kline_config c = signing();
    c.signin.prefix_len = ECUIO_SIM_KLINE_PREFIX_MAX + 1;
    ecuio_sim_kline k;
    EXPECT_FALSE(ecuio_sim_kline_arm(k, c)) << "a prefix past its most";
    c = signing();
    c.signin.answer = c.signin.request;
    EXPECT_FALSE(ecuio_sim_kline_arm(k, c)) << "one id for both";
    c.signin.answer = 0x00;
    c.signin.prefix_len = 0;
    Module bare(c);
    EXPECT_EQ(bare.ask(cat({0x31, c.signin.request}, kNonce)).size(), 10u)
        << "no prefix";
}
}
