
#include "test_obd2_support.h"
#include "../../test_paths.h"

namespace {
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


namespace {
struct Logged {
    ecuio_sim_log_event_t event;
    std::vector<uint8_t> data;
};
void keep_event(const ecuio_sim_log_event_t* e, const uint8_t* data, void* user)
{
    static_cast<std::vector<Logged>*>(user)->push_back(
        {*e, std::vector<uint8_t>(data, data + e->length)});
}
struct OneEvent {
    ecuio_sim_t* sim;
    int events;
    ecuio_status_t ended;
};
void end_after_one(const ecuio_sim_log_event_t*, const uint8_t*, void* user)
{
    OneEvent& o = *static_cast<OneEvent*>(user);
    ++o.events;
    o.ended = ecuio_sim_set_log(o.sim, nullptr, nullptr);
}
}

TEST(SimAskTest, TheLogGetsEveryRequestAndReplyWithItsTime)
{
    EXPECT_EQ(ecuio_sim_set_log(nullptr, keep_event, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    Unbound u("mock://ask?modules=2&faults=pending:2");
    ASSERT_NE(u.sim, nullptr);
    std::vector<Logged> log;
    ASSERT_EQ(ecuio_sim_set_log(u.sim, keep_event, &log), ECUIO_OK);
    const uint8_t q[] = {0x01, 0x0C};
    uint32_t n = 0;
    ASSERT_EQ(ecuio_sim_ask(u.sim, 0x7DF, q, 2, 1000, nullptr, 0, &n),
              ECUIO_OK);
    ASSERT_GE(n, 1u);
    ASSERT_EQ(log.size(), 1u + n)
        << "a functional request once, then each ECU's reply";
    EXPECT_EQ(log[0].event.kind, ECUIO_SIM_LOG_REQUEST);
    EXPECT_EQ(log[0].event.id, 0x7DFu);
    EXPECT_EQ(log[0].event.t_us, 1000);
    EXPECT_EQ(log[0].event.flags, 0u);
    EXPECT_EQ(log[0].data, (std::vector<uint8_t>{0x01, 0x0C}));
    EXPECT_EQ(log[1].event.kind, ECUIO_SIM_LOG_REPLY);
    EXPECT_EQ(log[1].event.id, 0x7E8u);
    EXPECT_EQ(log[1].event.flags, 0u);
    EXPECT_EQ(log[1].event.t_us, 1000);
    ASSERT_GE(log[1].data.size(), 2u);
    EXPECT_EQ(log[1].data[0], 0x41);

    log.clear();
    ecuio_sim_reply_t r[2];
    ASSERT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, 2000, r, 2, &n), ECUIO_OK);
    ASSERT_EQ(n, 2u) << "the engine ECU's second reply is the pending one";
    ASSERT_EQ(log.size(), 3u);
    EXPECT_EQ(log[0].event.id, 0x7E0u);
    EXPECT_EQ(log[1].event.flags, ECUIO_SIM_REPLY_PENDING);
    EXPECT_EQ(log[1].data, (std::vector<uint8_t>{0x7F, 0x01, 0x78}));
    EXPECT_EQ(log[1].event.t_us, 2000);
    EXPECT_EQ(log[2].event.flags, 0u);
    EXPECT_EQ(log[2].event.t_us, 2000 + r[1].delay_us)
        << "a reply's time is when it is due";
    EXPECT_GT(r[1].delay_us, 0);

    log.clear();
    ASSERT_EQ(ecuio_sim_ask(u.sim, 0x700, q, 2, 3000, nullptr, 0, &n),
              ECUIO_OK);
    EXPECT_TRUE(log.empty()) << "an ID no ECU hears";
    ASSERT_EQ(ecuio_sim_set_log(u.sim, nullptr, nullptr), ECUIO_OK);
    ASSERT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, 4000, nullptr, 0, &n),
              ECUIO_OK);
    EXPECT_TRUE(log.empty()) << "a NULL callback stops it";
}

TEST(SimAskTest, TheLogsCallbackMayEndItsOwnLog)
{
    Unbound u("mock://ask");
    ASSERT_NE(u.sim, nullptr);
    OneEvent one{u.sim, 0, ECUIO_ERR_NOT_IMPLEMENTED};
    ASSERT_EQ(ecuio_sim_set_log(u.sim, end_after_one, &one), ECUIO_OK);
    const uint8_t q[] = {0x01, 0x0C};
    uint32_t n = 0;
    ASSERT_EQ(ecuio_sim_ask(u.sim, 0x7E0, q, 2, 1000, nullptr, 0, &n),
              ECUIO_OK);
    EXPECT_EQ(n, 1u) << "the ask is answered all the same";
    EXPECT_EQ(one.ended, ECUIO_OK);
    EXPECT_EQ(one.events, 1) << "the request's event; the reply's has no log";
}
