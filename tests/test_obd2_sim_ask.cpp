// File/layer: tests/test_obd2_sim_ask.cpp | GTest, UNIT tier, headless, all
//             platforms (pure data + decoder + request engine: no
//             transport)
// Testing: UNIT (test_obd2): this file's suites

#include "test_obd2_support.h"

/* ---------- The unbound sim (ADR-0055) ---------- */

namespace {

/* An unbound sim, destroyed at the end */
struct Unbound {
    ecuio_sim_t* sim = nullptr;
    explicit Unbound(const char* uri)
    {
        EXPECT_EQ(ecuio_sim_create_unbound(uri, 0, &sim), ECUIO_OK)
            << uri << ": " << ecuio_last_error_detail();
    }
    ~Unbound() { ecuio_sim_destroy(sim); }
    Unbound(const Unbound&) = delete;
    Unbound& operator=(const Unbound&) = delete;

    ecuio_sim_stats_t stats() const
    {
        ecuio_sim_stats_t s{};
        EXPECT_EQ(ecuio_sim_get_stats(sim, &s), ECUIO_OK);
        return s;
    }
};

/* Each reply to req on id at t (the caller's microseconds) */
std::vector<ecuio_sim_reply_t> sim_ask(ecuio_sim_t* sim, uint32_t id,
                                       std::initializer_list<uint8_t> req,
                                       int64_t t = 0)
{
    const std::vector<uint8_t> q(req);
    std::vector<ecuio_sim_reply_t> out(ECUIO_SIM_MAX_REPLIES);
    uint32_t n = 0;
    EXPECT_EQ(ecuio_sim_ask(sim, id, q.data(), static_cast<uint32_t>(q.size()),
                            t, out.data(), static_cast<uint32_t>(out.size()),
                            &n),
              ECUIO_OK)
        << ecuio_last_error_detail();
    out.resize(n);
    return out;
}

Bytes reply_bytes(const ecuio_sim_reply_t& r)
{
    return Bytes(r.data, r.data + r.length);
}

/* The engine speed in rpm from a 41 0C reply */
double rpm_of(const ecuio_sim_reply_t& r)
{
    EXPECT_EQ(r.length, 4u);
    return (r.data[2] * 256 + r.data[3]) / 4.0;
}

} // namespace

TEST(SimAskTest, TheContracts)
{
    ecuio_sim_t* sim = nullptr;
    EXPECT_EQ(ecuio_sim_create_unbound(nullptr, 0, &sim),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_sim_create_unbound("mock://a", 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_sim_create_unbound("mock://a", 1, &sim),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(sim, nullptr);
    EXPECT_EQ(ecuio_sim_create_unbound("can://a", 0, &sim), ECUIO_ERR_BAD_URI);
    EXPECT_EQ(
        ecuio_sim_create_unbound("mock://a?profile=sim-ask-none", 0, &sim),
        ECUIO_ERR_UNKNOWN_PROFILE);
    EXPECT_EQ(ecuio_sim_create_unbound("replay://relative/frames.csv", 0, &sim),
              ECUIO_ERR_BAD_URI);
    const std::string missing =
        std::string(ECUIO_REPLAY_FIXTURES) + "/no-such-recording/frames.csv";
    EXPECT_EQ(
        ecuio_sim_create_unbound(("replay://" + missing).c_str(), 0, &sim),
        ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(std::string(ecuio_last_error_detail()).find(missing),
              std::string::npos)
        << "never the path";

    Unbound u("mock://ask");
    ASSERT_NE(u.sim, nullptr);
    const uint8_t q[2] = {0x01, 0x00};
    ecuio_sim_reply_t r[2];
    uint32_t n = 99;
    EXPECT_EQ(ecuio_sim_ask(nullptr, 0x7E0, q, 2, 0, r, 2, &n),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, nullptr, 2, 0, r, 2, &n),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, 0, r, 2, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, 0, nullptr, 1, &n),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 0, 0, r, 2, &n),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 4096, 0, r, 2, &n),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, -2, r, 2, &n),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(n, 99u) << "a refusal leaves the count";
    EXPECT_EQ(u.stats().requests, 0u);

    /* capacity 0 counts the replies */
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7DF, q, 2, 0, nullptr, 0, &n), ECUIO_OK);
    EXPECT_EQ(n, 1u);
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7DF, q, 2, ECUIO_SIM_NOW, r, 2, &n),
              ECUIO_OK);
    EXPECT_EQ(n, 1u);
}

// The ECU's time is the caller's: the drive cycle's key-on holds the
// engine stopped for its first 15 s, it runs by 20 s, and a time before
// the last is taken as the last
TEST(SimAskTest, TheClockIsTheCallersAndNeverGoesBack)
{
    Unbound u("mock://ask");
    ASSERT_NE(u.sim, nullptr);
    std::vector<ecuio_sim_reply_t> r = sim_ask(u.sim, 0x7E0, {0x01, 0x0C}, 0);
    ASSERT_EQ(r.size(), 1u);
    EXPECT_EQ(rpm_of(r[0]), 0.0) << "key on, the engine stopped";
    r = sim_ask(u.sim, 0x7E0, {0x01, 0x0C}, 10 * kSecond);
    EXPECT_EQ(rpm_of(r[0]), 0.0);
    r = sim_ask(u.sim, 0x7E0, {0x01, 0x0C}, 20 * kSecond);
    ASSERT_EQ(r.size(), 1u);
    EXPECT_GT(rpm_of(r[0]), 500.0) << "the engine started at 15 s";
    r = sim_ask(u.sim, 0x7E0, {0x01, 0x0C}, 5 * kSecond);
    EXPECT_GT(rpm_of(r[0]), 500.0) << "the clock never goes back";

    /* A step past an hour moves the time and steps an hour of the
     * cycle at most: it answers at once, as the drive cycle reads an
     * hour of ticks on from 20 s */
    const auto before = std::chrono::steady_clock::now();
    r = sim_ask(u.sim, 0x7E0, {0x01, 0x0C}, 1000LL * 3600 * kSecond);
    const double took =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - before)
            .count();
    EXPECT_LT(took, 2.0) << "the step ran the whole thousand hours";
    ASSERT_EQ(r.size(), 1u);
    ecuio_mock::DriveCycle car;
    for (int i = 0; i < 20 * 20 + 3600 * 20; ++i) {
        car.step();
    }
    EXPECT_NEAR(rpm_of(r[0]), car.rpm, 0.25);
}

// A request is answered once, whatever the capacity: a capacity of 0
// counts the replies and is still a request, so the next one meets the
// second request's fault
TEST(SimAskTest, ACountOnlyCallIsARequestOfItsOwn)
{
    Unbound u("mock://ask?faults=silent:2");
    ASSERT_NE(u.sim, nullptr);
    const uint8_t q[] = {0x01, 0x0C};
    uint32_t n = 99;
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, 0, nullptr, 0, &n), ECUIO_OK);
    EXPECT_EQ(n, 1u);
    std::vector<ecuio_sim_reply_t> r(10);
    n = 99;
    EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, 0, r.data(), 10, &n), ECUIO_OK);
    EXPECT_EQ(n, 0u) << "the second request is the silent one";
    const ecuio_sim_stats_t s = u.stats();
    EXPECT_EQ(s.requests, 2u);
    EXPECT_EQ(s.silent, 1u);
    EXPECT_EQ(s.replies, 1u);
}

// Each fault as the reply's start and a flag: pending's 7F <service> 78
// at once and the reply 300 ms on, late's 130 ms, the two segmented
// breaks flagged, silent none; each counted as on a bus
TEST(SimAskTest, FaultsAreTheRepliesTimesAndFlags)
{
    {
        Unbound u("mock://ask?faults=pending:1");
        const std::vector<ecuio_sim_reply_t> r =
            sim_ask(u.sim, 0x7E0, {0x01, 0x0C});
        ASSERT_EQ(r.size(), 2u);
        EXPECT_EQ(r[0].flags, ECUIO_SIM_REPLY_PENDING);
        EXPECT_EQ(r[0].delay_us, 0);
        EXPECT_EQ(reply_bytes(r[0]), (Bytes{0x7F, 0x01, 0x78}));
        EXPECT_EQ(r[1].flags, 0u);
        EXPECT_EQ(r[1].delay_us, 300000);
        EXPECT_EQ(r[1].data[0], 0x41);
        EXPECT_EQ(u.stats().pending, 1u);
        EXPECT_EQ(u.stats().replies, 1u) << "the 78 isn't the reply";
        EXPECT_EQ(sim_ask(u.sim, 0x7E0, {0x01, 0x00}).size(), 1u)
            << "the bitmaps are never broken";
    }
    {
        Unbound u("mock://ask?faults=late:1");
        const std::vector<ecuio_sim_reply_t> r =
            sim_ask(u.sim, 0x7E0, {0x01, 0x0C});
        ASSERT_EQ(r.size(), 1u);
        EXPECT_EQ(r[0].flags, ECUIO_SIM_REPLY_LATE);
        EXPECT_EQ(r[0].delay_us, 130000);
        EXPECT_EQ(u.stats().late, 1u);
    }
    {
        Unbound u("mock://ask?faults=silent:1");
        EXPECT_TRUE(sim_ask(u.sim, 0x7E0, {0x01, 0x0C}).empty());
        EXPECT_EQ(u.stats().silent, 1u);
        EXPECT_EQ(u.stats().replies, 0u);
    }
    for (const char* uri :
         {"mock://ask?faults=bad_sequence:1", "mock://ask?faults=stalled:1"}) {
        Unbound u(uri);
        const bool bad = std::strstr(uri, "bad_sequence") != nullptr;
        std::vector<ecuio_sim_reply_t> r = sim_ask(u.sim, 0x7E0, {0x01, 0x0C});
        ASSERT_EQ(r.size(), 1u);
        EXPECT_EQ(r[0].flags, 0u) << uri << ": a Single Frame can't break";
        r = sim_ask(u.sim, 0x7E0, {0x09, 0x02});
        ASSERT_EQ(r.size(), 1u);
        EXPECT_GT(r[0].length, 7u);
        EXPECT_EQ(r[0].flags,
                  bad ? ECUIO_SIM_REPLY_BAD_SEQUENCE : ECUIO_SIM_REPLY_STALLED)
            << uri;
        const ecuio_sim_stats_t s = u.stats();
        EXPECT_EQ(bad ? s.bad_sequence : s.stalled, 1u) << uri;
        EXPECT_EQ(s.replies, 1u) << uri << ": a broken reply isn't whole";
    }
}
