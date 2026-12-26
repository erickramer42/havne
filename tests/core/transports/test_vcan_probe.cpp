#include "test_vcan_requests_support.h"

#include <linux/can/error.h>

namespace {
constexpr uint32_t kModules = ECUIO_MAX_CHANNELS;
constexpr uint32_t kProbeTx29 = 0x18DB33F1u;

const ecuio_signal_set_t* modules_29bit()
{
    static ecuio_signal_def_t defs[kModules];
    static ecuio_channel_decl_t channels[kModules];
    static ecuio_signal_set_t made = {};
    if (made.count != 0) {
        return &made;
    }
    for (uint32_t i = 0; i < kModules; ++i) {
        channels[i] = {0x18DAF101u + i, 0x18DA01F1u + (i << 8), 0, 0, {}};
        ecuio_signal_def_t& d = defs[i];
        d = ecuio_signal_def_t{};
        d.id = static_cast<uint16_t>(2000 + i);
        d.message_id = channels[i].rx_id;
        d.mux_length = 3;
        d.mux_key = 0x621000u;
        d.kind = ECUIO_VALUE_UINT;
        d.byte_order = ECUIO_BYTE_ORDER_BE;
        d.start_byte = 3;
        d.bit_length = 8;
        d.scale = 1.0;
        std::snprintf(d.name, sizeof d.name, "Module %u",
                      static_cast<unsigned>(i));
    }
    made.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    made.count = kModules;
    made.defs = defs;
    made.channel_count = kModules;
    made.channels = channels;
    return &made;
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
                static_cast<long>(sizeof f)) {
                continue;
            }
            if ((f.can_id & CAN_EFF_FLAG) == 0 ||
                (f.can_id & CAN_EFF_MASK) != kProbeTx29) {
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

void wait_for_requests(const ProbeWatcher& w, unsigned want,
                       std::chrono::milliseconds limit)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (w.requests() < want && std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(5ms);
    }
}

struct Modules29 {
    Modules29()
    {
        EXPECT_EQ(ecuio_profile_register("socketcan-modules-29",
                                         modules_29bit(), nullptr),
                  ECUIO_OK);
    }
    ~Modules29()
    {
        EXPECT_EQ(ecuio_profile_unregister("socketcan-modules-29"), ECUIO_OK);
    }
};
}

TEST_F(SocketCanRequestTest, TheStartProbeAsksEachGroupOfModulesAfterTheEcho)
{
    Modules29 profile;
    ProbeWatcher watcher(false);
    ASSERT_TRUE(watcher.ok());
    Session s("?profile=socketcan-modules-29&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    wait_for_requests(watcher, 2u, 2s);
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(watcher.requests(), 2u)
        << "the second group of modules asked after the first was echoed";
}

TEST_F(SocketCanRequestTest, AnErrorFrameInTheProbeEndsItBeforeTheNextGroup)
{
    Modules29 profile;
    ProbeWatcher watcher(true);
    ASSERT_TRUE(watcher.ok());
    Session s("?profile=socketcan-modules-29&identify=0&diagnose=0");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    wait_for_requests(watcher, 1u, 2s);
    ASSERT_GE(watcher.requests(), 1u);
    std::this_thread::sleep_for(500ms);
    EXPECT_EQ(watcher.requests(), 1u)
        << "a bus error frame heard: the next group was not asked";
}
