
#include "test_elm327_support.h"

#include "new_counter.h"

TEST_F(Elm327SessionTest, OutOfMemoryAnywhereInCreateIsAnsweredNotThrown)
{
    SixModules modules;
    LogDir logs("oom-create");
    const auto emptied = [&] {
        for (const std::string& name : logs.names()) {
            fs::remove(logs.path() / name);
        }
    };
    const std::string u = uri(kSixModulesQuery);
    ecuio_session_t* s = nullptr;
    emptied();
    const unsigned long before = new_counter::on_this_thread();
    ASSERT_EQ(ecuio_session_create(u.c_str(), &s), ECUIO_OK)
        << ecuio_last_error_detail();
    const unsigned long news = new_counter::on_this_thread() - before;
    ecuio_session_destroy(s);
    ASSERT_GT(news, 5u);
    const uint32_t count = 6;
    const unsigned long handles = open_handles();
    unsigned long refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        s = nullptr;
        ecuio_status_t rc = ECUIO_OK;
        bool threw = false;
        emptied();
        new_counter::fail_new(n);
        try {
            rc = ecuio_session_create(u.c_str(), &s);
        } catch (...) {
            threw = true;
        }
        new_counter::fail_new(0);
        ASSERT_FALSE(threw) << "create threw at allocation " << n;
        if (rc == ECUIO_OK) {
            ASSERT_NE(s, nullptr) << "at " << n;
            ecuio_session_info_t info{};
            EXPECT_EQ(ecuio_session_get_info(s, &info), ECUIO_OK);
            EXPECT_EQ(info.module_count, count) << "at " << n;
            ecuio_channel_support_t last{};
            EXPECT_EQ(ecuio_session_get_channel_support(s, count - 1, &last),
                      ECUIO_OK)
                << "at " << n;
            ecuio_session_destroy(s);
        } else {
            ++refused;
            EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
            EXPECT_EQ(s, nullptr) << "at " << n;
        }
    }
    EXPECT_GT(refused, 0u);
    EXPECT_EQ(open_handles(), handles) << "a refused create left a file open";
}

TEST(Elm327LogTest, OutOfMemoryInAnOpenLeavesNoHandleOpen)
{
    LogDir dir("out-of-memory");
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(dir.path(), ec)) {
        fs::remove(e.path(), ec);
    }
    for (int i = 0; i < 8; ++i) {
        std::ofstream(dir.path() / ("ecuio-elm327.20261027-17253" +
                                    std::to_string(i) + "-123.log"));
    }
    elm327_log log;
    const unsigned long before = new_counter::on_this_thread();
    elm327_log_open(log);
    const unsigned long news = new_counter::on_this_thread() - before;
    ASSERT_TRUE(elm327_log_is_open(log));
    elm327_log_close(log);
    ASSERT_GT(news, 8u) << "each listed name is a copy";
    const unsigned long handles = open_handles();
    for (unsigned long n = 1; n <= news; ++n) {
        new_counter::fail_new(n);
        elm327_log_open(log);
        new_counter::fail_new(0);
        elm327_log_close(log);
    }
    EXPECT_EQ(open_handles(), handles) << "a listing left open";
}

namespace {
struct WorkerNews {
    static constexpr int kFrom = 8;
    int to = 40;
    std::atomic<int> frames{0};
    std::atomic<unsigned long> at_from{0};
    std::atomic<unsigned long> at_to{0};
    std::atomic<int> batches{0};
};

void worker_news_cb(const ecuio_frame_t*, void* user)
{
    auto* w = static_cast<WorkerNews*>(user);
    const int n = ++w->frames;
    if (n == WorkerNews::kFrom) {
        w->at_from = new_counter::on_this_thread();
    } else if (n == w->to) {
        w->at_to = new_counter::on_this_thread();
    }
}

void worker_news_values_cb(const ecuio_value_batch_t*, void* user)
{
    ++static_cast<WorkerNews*>(user)->batches;
}
} // namespace

TEST_F(Elm327SessionTest, TheWorkerAllocatesNothingPerFrame)
{
    for (const char* lines : {static_cast<const char*>(nullptr), "1"}) {
        const EnvSet frame_logging("ECUIO_SUR_LOG_FRAMES", lines);
        WorkerNews w;
        ecuio_session_t* s = nullptr;
        ASSERT_EQ(ecuio_session_create(uri("?probe=0&identify=0").c_str(), &s),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_register_frame_callback(s, worker_news_cb, &w),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_register_values_callback(s, worker_news_values_cb, &w),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_session_start(s), ECUIO_OK);
        const bool reached =
            wait_for([&] { return w.frames.load() >= w.to; }, 8000);
        EXPECT_EQ(ecuio_session_close(s), ECUIO_OK);
        ecuio_session_destroy(s);
        const char* mode = lines ? "with request lines" : "without";
        ASSERT_TRUE(reached) << w.frames.load() << " frames, " << mode;
        EXPECT_GT(w.batches.load(), 0) << "the values path ran, " << mode;
        EXPECT_EQ(w.at_to.load() - w.at_from.load(), 0u)
            << "operator new on the worker between frames " << WorkerNews::kFrom
            << " and " << w.to << ", " << mode;
    }
}

namespace {
struct LinkNews {
    std::atomic<int> frames{0};
    std::atomic<int> to{INT32_MAX};
    std::atomic<unsigned long> at_from{0};
    std::atomic<unsigned long> at_to{0};
    std::atomic<bool> reached{false};
    std::atomic<uint32_t> events{0};
};
} // namespace
