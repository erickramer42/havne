#ifndef ECUIO_TESTS_VCAN_SIM_H
#define ECUIO_TESTS_VCAN_SIM_H

#include "ecuio/core.h"
#include "ecuio/sim.h"
#include "vcan_bus.h"

#include <gtest/gtest.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace vcan_bus {

class Sim
{
public:
    explicit Sim(const std::string& uri)
    {
        status_ = ecuio_sim_create(uri.c_str(), interface_name(), &sim_);
        detail_ = ecuio_last_error_detail();
    }
    ~Sim() { ecuio_sim_destroy(sim_); }
    Sim(const Sim&) = delete;
    Sim& operator=(const Sim&) = delete;
    ecuio_status_t status() const { return status_; }
    const std::string& detail() const { return detail_; }
    ecuio_sim_t* get() const { return sim_; }
    ecuio_sim_stats_t stats() const
    {
        ecuio_sim_stats_t s{};
        EXPECT_EQ(ecuio_sim_get_stats(sim_, &s), ECUIO_OK);
        return s;
    }
    ecuio_sim_gateway_t gateway() const
    {
        ecuio_sim_gateway_t g{};
        EXPECT_EQ(ecuio_sim_get_gateway(sim_, &g), ECUIO_OK);
        return g;
    }

private:
    ecuio_sim_t* sim_ = nullptr;
    ecuio_status_t status_ = ECUIO_ERR_NO_TRANSPORT;
    std::string detail_;
};

/* {} for no whole reply within ms */
inline std::vector<uint8_t> ask_on(const Fd& s, const std::vector<uint8_t>& req,
                                   int ms = 500)
{
    if (::write(s.get(), req.data(), req.size()) !=
        static_cast<ssize_t>(req.size())) {
        ADD_FAILURE() << "the request's write failed: " << std::strerror(errno);
        return {};
    }
    uint8_t buf[4096];
    const long n = read_for(s.get(), buf, sizeof buf, ms);
    return n > 0 ? std::vector<uint8_t>(buf, buf + n) : std::vector<uint8_t>{};
}

template <typename Pred>
bool wait_for(Pred pred, std::chrono::milliseconds limit)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!pred()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}

} // namespace vcan_bus

#endif /* ECUIO_TESTS_VCAN_SIM_H */
