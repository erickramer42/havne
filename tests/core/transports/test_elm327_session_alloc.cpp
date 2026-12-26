
#include "test_elm327_support.h"

#include "../out_of_memory_create.h"

TEST_F(Elm327SessionTest, OutOfMemoryAnywhereInCreateIsAnsweredNotThrown)
{
    SixModules modules;
    LogDir logs("oom-create");
    const std::string u = uri(kSixModulesQuery);
    const auto pass = [&] {
        expect_create_answers_out_of_memory(u, 6, [&] {
            for (const std::string& name : logs.names()) {
                fs::remove(logs.path() / name);
            }
        });
    };
    pass();
    const unsigned long handles = open_handles();
    pass();
    EXPECT_EQ(open_handles(), handles) << "a refused create left a file open";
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
