
#include "ecuio/core.h"
#include "fake_ecus.h"
#include "test_vcan_fixture_support.h"
#include "vcan_bus.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

class SocketCanTurnsTest : public vcan_bus::RequireBus
{};

struct Event {
    uint32_t id;
    bool request;
    Clock::time_point at;
};

class SlowEcus
{
public:
    explicit SlowEcus(std::chrono::milliseconds delay)
        : fd_(vcan_bus::open_raw()), delay_(delay)
    {
        if (fd_.ok()) {
            thread_ = std::thread([this] { run(); });
        }
    }
    ~SlowEcus()
    {
        stop_ = true;
        if (thread_.joinable()) {
            thread_.join();
        }
    }
    SlowEcus(const SlowEcus&) = delete;
    SlowEcus& operator=(const SlowEcus&) = delete;
    bool ok() const { return fd_.ok(); }
    std::vector<Event> events()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return log_;
    }

private:
    struct Due {
        Clock::time_point at;
        can_frame f;
    };

    void run()
    {
        std::vector<Due> due;
        while (!stop_) {
            can_frame f{};
            if (vcan_bus::read_for(fd_.get(), &f, sizeof f, 1) ==
                static_cast<long>(sizeof f)) {
                take(f, due);
            }
            const Clock::time_point now = Clock::now();
            for (size_t i = 0; i < due.size();) {
                if (due[i].at > now) {
                    ++i;
                    continue;
                }
                if (::write(fd_.get(), &due[i].f, sizeof due[i].f) ==
                    static_cast<ssize_t>(sizeof due[i].f)) {
                    std::lock_guard<std::mutex> lock(mutex_);
                    log_.push_back({due[i].f.can_id, false, Clock::now()});
                }
                due.erase(due.begin() + static_cast<long>(i));
            }
        }
    }

    void take(const can_frame& f, std::vector<Due>& due)
    {
        const uint32_t id = f.can_id & CAN_SFF_MASK;
        if ((f.can_id & (CAN_EFF_FLAG | CAN_ERR_FLAG)) != 0 ||
            (id != 0x7E0 && id != 0x7E1) || f.len < 4 || f.data[0] != 0x03 ||
            f.data[1] != 0x22) {
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            log_.push_back({id, true, Clock::now()});
        }
        Due d{Clock::now() + delay_, can_frame{}};
        d.f.can_id = id + 8;
        d.f.len = 8;
        const uint8_t reply[8] = {0x04, 0x62, f.data[2], f.data[3],
                                  0x2A, 0,    0,         0};
        std::memcpy(d.f.data, reply, sizeof reply);
        due.push_back(d);
    }

    vcan_bus::Fd fd_;
    std::chrono::milliseconds delay_;
    std::atomic<bool> stop_{false};
    std::thread thread_;
    std::mutex mutex_;
    std::vector<Event> log_;
};
} // namespace
