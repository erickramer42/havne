// File/layer: tests/test_export_cancel.cpp | test_core, Qt-free, C++17
// Testing: UNIT: ExportCancelTest, ExportTest (test_core)

#include "test_export_support.h"

namespace {

/* A stop at each ask in turn: CANCELED with its words, no ask after the
 * one that stopped it, and nothing at the name or beside it (each pass's
 * first ask and each file of a copy among them) */
TEST(ExportCancelTest, AStopAtEachAskInTurnLeavesNothingBehind)
{
    Folder f;
    whole_recording(f);
    for (const Kind& k : kKinds) {
        SCOPED_TRACE(k.name);
        Asks all;
        ASSERT_EQ(export_as(f, k, "counted", &all), ECUIO_OK);
        std::error_code ec;
        fs::remove_all(f.path / "counted", ec);
        ASSERT_GE(all.count, 3u);
        for (unsigned long n = 1; n <= all.count; ++n) {
            Asks asks;
            asks.stop_at = n;
            ASSERT_EQ(export_as(f, k, "stopped", &asks), ECUIO_ERR_CANCELED)
                << "at " << n;
            EXPECT_STREQ(ecuio_last_error_detail(), "the export was canceled");
            EXPECT_EQ(asks.count, n) << "asked again after it stopped";
            ASSERT_FALSE(fs::exists(f.path / "stopped")) << "at " << n;
            ASSERT_FALSE(partial_left(f.path, "stopped")) << "at " << n;
        }
    }
    Asks all;
    ecuio_export_estimate_t sized[2] = {};
    ASSERT_EQ(estimate_of(f, &all, sized), ECUIO_OK);
    ASSERT_GE(all.count, 2u);
    for (unsigned long n = 1; n <= all.count; ++n) {
        Asks asks;
        asks.stop_at = n;
        ecuio_export_estimate_t out[2];
        std::memset(out, 0xAB, sizeof out);
        ASSERT_EQ(estimate_of(f, &asks, out), ECUIO_ERR_CANCELED) << n;
        EXPECT_EQ(asks.count, n);
        for (const ecuio_export_estimate_t& e : out) {
            EXPECT_EQ(e.rows | e.bytes | e.columns, 0u) << "at " << n;
        }
    }
}

/* What another thread's stop reaches: the export it asks */
struct ThreadStop {
    std::atomic<bool> stop{false};
    std::atomic<unsigned long> asks{0};
};

int thread_ask(void* user)
{
    auto* s = static_cast<ThreadStop*>(user);
    s->asks.fetch_add(1);
    return s->stop.load() ? 1 : 0;
}

/* A stop set from another thread mid-export: the export returns
 * CANCELED soon after, short of its whole run, nothing left behind */
TEST(ExportCancelTest, AStopFromAnotherThreadEndsALongExport)
{
    Folder f;
    std::string frames = "host_us,timestamp_us,id,flags,data\n";
    for (unsigned i = 0; i < 200000; ++i) {
        frames += row(1000000 + 100u * i, 0x123, 0, {0x01, 0x02, 0x03, 0x04});
    }
    f.write("rec/events.log", events_log());
    f.write("rec/frames.csv", frames);

    Asks whole;
    ASSERT_EQ(export_as(f, kKinds[0], "whole", &whole), ECUIO_OK);

    ThreadStop shared;
    const std::string folder = f.utf8("rec");
    const std::string out = f.utf8("stopped");
    ecuio_export_options_t o{};
    o.format = ECUIO_EXPORT_PCAPNG;
    o.folder_utf8 = folder.c_str();
    o.out_path_utf8 = out.c_str();
    ecuio_status_t rc = ECUIO_OK;
    std::string detail;
    std::thread exporter([&] {
        rc = ecuio_export_with(&o, thread_ask, &shared, nullptr);
        detail = ecuio_last_error_detail();
    });
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (shared.asks.load() < 3 &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto stopped = std::chrono::steady_clock::now();
    shared.stop.store(true);
    exporter.join();
    const auto took = std::chrono::steady_clock::now() - stopped;

    EXPECT_EQ(rc, ECUIO_ERR_CANCELED) << detail;
    EXPECT_EQ(detail, "the export was canceled");
    EXPECT_LT(shared.asks.load(), whole.count) << "it ran to its end";
    EXPECT_LT(took, std::chrono::seconds(2));
    EXPECT_FALSE(fs::exists(f.path / "stopped"));
    EXPECT_FALSE(partial_left(f.path, "stopped"));
}

} // namespace
