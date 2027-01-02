#ifndef ECUIO_TESTS_SIM_KLINE_SUPPORT_H
#define ECUIO_TESTS_SIM_KLINE_SUPPORT_H

#include "../../../core/src/sim/sim_kline_wire.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <vector>

namespace sim_kline_test {
using Bytes = std::vector<uint8_t>;

constexpr uint32_t kCode = ECUIO_SIM_MEMORY_CODE_ADDRESS;
constexpr uint8_t kAddress = ECUIO_SIM_KLINE_ADDRESS;
constexpr uint8_t kTester = ECUIO_SIM_KLINE_TESTER;
constexpr uint32_t kInit = ECUIO_SIM_KLINE_INIT_BAUD;
constexpr int64_t kWait = 400000;

const Bytes kProgramming = {0x10, 0x85};
const Bytes kProgrammingOn = {0x50, 0x85};
const Bytes kDevelopment = {0x10, ECUIO_SIM_KLINE_DEVELOPMENT};
const Bytes kDevelopmentOn = {0x50, ECUIO_SIM_KLINE_DEVELOPMENT};
const Bytes kStatus = {0x1A, ECUIO_SIM_KLINE_ID_STATUS};
const Bytes kStatusUp = {0x5A, ECUIO_SIM_KLINE_ID_STATUS, 1};
const Bytes kAlive = {0x3E};
const Bytes kAliveOn = {0x7E};

inline Bytes cat(Bytes a, const Bytes& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

inline Bytes refused(uint8_t sid, uint8_t nrc)
{
    return {0x7F, sid, nrc};
}

inline ecuio_sim_kline_config booted()
{
    ecuio_sim_kline_config c;
    c.boot = true;
    return c;
}

struct Module {
    ecuio_sim_kline k;
    int64_t now_us = 0;

    explicit Module(const ecuio_sim_kline_config& config = {})
    {
        EXPECT_TRUE(ecuio_sim_kline_arm(k, config));
    }

    Bytes ask(const Bytes& q)
    {
        uint8_t out[ECUIO_SIM_KLINE_REPLY_MAX];
        std::fill(std::begin(out), std::end(out), uint8_t{0xAA});
        const uint32_t n = ecuio_sim_kline_answer(
            k, now_us, q.data(), static_cast<uint32_t>(q.size()), out);
        return Bytes(out, out + n);
    }

    Bytes bytes(uint32_t address, uint32_t size) const
    {
        const auto at = k.code.begin() + (address - kCode);
        return Bytes(at, at + size);
    }
};

struct Wire {
    ecuio_sim_kline_wire w;
    int64_t now = 0;

    Wire(const ecuio_sim_kline_config& module,
         const ecuio_sim_kline_wire_config& wire)
    {
        EXPECT_TRUE(ecuio_sim_kline_wire_arm(w, wire, module));
    }

    void send(const Bytes& b)
    {
        ecuio_sim_kline_wire_send(w, now, b.data(),
                                  static_cast<uint32_t>(b.size()));
    }

    Bytes read()
    {
        uint8_t out[1024];
        const uint32_t n = ecuio_sim_kline_wire_read(w, now, out, sizeof out);
        return Bytes(out, out + n);
    }

    Bytes exchange(const Bytes& f)
    {
        send(f);
        now += kWait;
        const Bytes all = read();
        if (all.size() < f.size() ||
            !std::equal(f.begin(), f.end(), all.begin())) {
            ADD_FAILURE() << "the echo is not the frame sent";
            return all;
        }
        return Bytes(all.begin() + static_cast<long>(f.size()), all.end());
    }

    void fast_init()
    {
        now += ECUIO_SIM_KLINE_IDLE_US;
        ecuio_sim_kline_wire_low(w, now, ECUIO_SIM_KLINE_LOW_US);
        now += ECUIO_SIM_KLINE_WAKE_US;
    }
};
}

#endif
