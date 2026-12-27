#include "test_vcan_requests_support.h"

#include <linux/can/error.h>

namespace {
constexpr uint32_t kProbeTx29 = 0x18DB33F1u;

vcan_bus::DidProfile modules_29bit()
{
    std::vector<ecuio_signal_def_t> defs;
    std::vector<ecuio_channel_decl_t> channels;
    for (uint32_t i = 0; i < ECUIO_MAX_CHANNELS; ++i) {
        channels.push_back({0x18DAF101u + i, 0x18DA01F1u + (i << 8), 0, 0, {}});
        defs.push_back(vcan_bus::did_def(
            static_cast<uint16_t>(2000 + i), channels[i].rx_id, 0x1000,
            ("Module " + std::to_string(i)).c_str()));
    }
    return vcan_bus::DidProfile("socketcan-modules-29", defs, channels);
}

class ProbeWatcher
{
public:
    explicit ProbeWatcher(bool inject)
        : fd_(vcan_bus::open_raw()), inject_(inject)
    {
        if (fd_.ok()) {
            thread_ = std::thread([this] { run(); });
        }
    }
    ~ProbeWatcher()
    {
        stop_ = true;
        if (thread_.joinable()) {
            thread_.join();
        }
    }
    bool ok() const { return fd_.ok(); }
    unsigned requests() const { return requests_.load(); }

private:
    void run()
    {
        while (!stop_) {
            can_frame f{};
            if (vcan_bus::read_for(fd_.get(), &f, sizeof f, 20) !=
                    static_cast<long>(sizeof f) ||
                f.can_id != (kProbeTx29 | CAN_EFF_FLAG)) {
                continue;
            }
            if (++requests_ == 1 && inject_) {
                can_frame e{};
                e.can_id = CAN_ERR_FLAG | CAN_ERR_BUSERROR;
                e.len = CAN_ERR_DLC;
                (void)!::write(fd_.get(), &e, sizeof e);
            }
        }
    }

    vcan_bus::Fd fd_;
    bool inject_;
    std::atomic<bool> stop_{false};
    std::atomic<unsigned> requests_{0};
    std::thread thread_;
};

}

TEST_F(SocketCanRequestTest,
       TheStartProbeAsksEachGroupAfterTheEchoAndEndsAtAnErrorFrame)
{
    const vcan_bus::DidProfile profile = modules_29bit();
    for (const bool error : {false, true}) {
        SCOPED_TRACE(error ? "an error frame after the first" : "echoed");
        ProbeWatcher watcher(error);
        ASSERT_TRUE(watcher.ok());
        Session s("?profile=socketcan-modules-29&identify=0&diagnose=0");
        ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
        const unsigned want = error ? 1u : 2u;
        EXPECT_TRUE(
            wait_for([&] { return watcher.requests() >= want; }, 2000ms));
        std::this_thread::sleep_for(error ? 500ms : 50ms);
        EXPECT_EQ(watcher.requests(), want);
    }
}
