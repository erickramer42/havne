// File/layer: tests/test_obd2_sim_ask.cpp | GTest, UNIT tier, headless, all
//             platforms (pure data + decoder + request engine: no
//             transport)
// Testing: UNIT (test_obd2): this file's suites

#include "test_obd2_support.h"
#include "test_paths.h"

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

} // namespace

TEST(SimAskTest, TheContracts)
{
    {
        SCOPED_TRACE("the contracts");
        ecuio_sim_t* sim = nullptr;
        EXPECT_EQ(ecuio_sim_create_unbound(nullptr, 0, &sim),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_sim_create_unbound("mock://a", 0, nullptr),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_sim_create_unbound("mock://a", 1, &sim),
                  ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_EQ(sim, nullptr);
        EXPECT_EQ(ecuio_sim_create_unbound("can://a", 0, &sim),
                  ECUIO_ERR_BAD_URI);
        EXPECT_EQ(
            ecuio_sim_create_unbound("mock://a?profile=sim-ask-none", 0, &sim),
            ECUIO_ERR_UNKNOWN_PROFILE);
        EXPECT_EQ(
            ecuio_sim_create_unbound("replay://relative/frames.csv", 0, &sim),
            ECUIO_ERR_BAD_URI);
        const std::string missing = std::string(ECUIO_REPLAY_FIXTURES) +
                                    "/no-such-recording/frames.csv";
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

        EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7DF, q, 2, 0, nullptr, 0, &n),
                  ECUIO_OK);
        EXPECT_EQ(n, 1u);
        EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7DF, q, 2, ECUIO_SIM_NOW, r, 2, &n),
                  ECUIO_OK);
        EXPECT_EQ(n, 1u);
    }
    {
        SCOPED_TRACE("a count only call is a request of its own");
        Unbound u("mock://ask?faults=silent:2");
        ASSERT_NE(u.sim, nullptr);
        const uint8_t q[] = {0x01, 0x0C};
        uint32_t n = 99;
        EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, 0, nullptr, 0, &n),
                  ECUIO_OK);
        EXPECT_EQ(n, 1u);
        std::vector<ecuio_sim_reply_t> r(10);
        n = 99;
        EXPECT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, 0, r.data(), 10, &n),
                  ECUIO_OK);
        EXPECT_EQ(n, 0u) << "the second request is the silent one";
        const ecuio_sim_stats_t s = u.stats();
        EXPECT_EQ(s.requests, 2u);
        EXPECT_EQ(s.silent, 1u);
        EXPECT_EQ(s.replies, 1u);
    }
}

