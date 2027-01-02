#pragma once

#include "test_obd2_support.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {
const Bytes kRpm = {0x01, 0x0C};
const Bytes kSpeed = {0x01, 0x0D};
const Bytes kClear = {0x04};
const Bytes kAll = {0x14, 0xFF, 0xFF, 0xFF};
const Bytes kCount = {0x19, 0x01, 0xAF};
const Bytes kList = {0x19, 0x02, 0xAF};

struct Clears : EngineSteps {
    std::vector<Bytes> follow;
    int64_t follow_us = 0;

    Clears()
    {
        respond = [](uint32_t, const Bytes& q) { return answer(q); };
    }

    static Bytes answer(const Bytes& q)
    {
        if (q == kRpm) {
            return {0x41, 0x0C, 0x00, 0x00};
        }
        if (q == kSpeed) {
            return {0x41, 0x0D, 0x00};
        }
        if (q == kClear) {
            return {0x44};
        }
        if (!q.empty() && q[0] == 0x14) {
            return {0x54};
        }
        if (q == kCount) {
            return {0x59, 0x01, 0xFF, 0x00, 0x00, 0x01};
        }
        if (q == kList) {
            return {0x59, 0x02, 0xFF, 0x01, 0x28, 0x00, 0x2F};
        }
        return fake_reply(q);
    }

    void make(uint32_t chans, bool engine_row = true)
    {
        ASSERT_TRUE(init(chans));
        follow.assign(chans, {});
        if (engine_row) {
            const uint8_t q[2] = {0x01, 0x0C};
            ASSERT_EQ(ecuio_engine_add(&e, 0, q, 2),
                      ecuio_engine_add_result::added);
        }
        ecuio_engine_diagnose(&e, ecuio_obd2_signal_set());
        until(now + 3000 * kMs);
        for (uint32_t c = 0; c < chans; ++c) {
            ASSERT_TRUE(e.chans[c].diag.flags & ECUIO_DIAG_COMPLETE) << c;
        }
        sent.clear();
    }

    void next_reply(uint32_t c) override
    {
        if (!follow[c].empty()) {
            reply[c].swap(follow[c]);
            follow[c].clear();
            reply_at[c] = now + follow_us;
        }
    }

    bool request(const std::vector<uint32_t>& chans, uint32_t flags = 0)
    {
        std::vector<ecuio_clear_target_t> t;
        for (uint32_t c : chans) {
            t.push_back({c, e.chans[c].diag.generation, {0, 0}});
        }
        return ecuio_engine_clear_request(
            &e, t.data(), static_cast<uint32_t>(t.size()), flags);
    }

    std::vector<uint32_t> senders(const Bytes& q) const
    {
        std::vector<uint32_t> out;
        for (const EngineSent& s : sent) {
            if (s.once && s.bytes == q) {
                out.push_back(s.c);
            }
        }
        return out;
    }

    std::vector<uint32_t> set_of(const Bytes& q) const
    {
        std::vector<uint32_t> out = senders(q);
        std::sort(out.begin(), out.end());
        return out;
    }

    int64_t first(const Bytes& q) const
    {
        for (const EngineSent& s : sent) {
            if (s.once && s.bytes == q) {
                return s.at;
            }
        }
        return INT64_MAX;
    }

    uint8_t clear_of(uint32_t c) const { return e.chans[c].diag.clear; }

    const ecuio_module_codes_t& codes(uint32_t c) const
    {
        return e.chans[c].codes.report;
    }

    void read_codes(const std::vector<uint32_t>& chans)
    {
        for (uint32_t c : chans) {
            ecuio_engine_read_codes(&e, c, 0, 1);
        }
        until(now + 1000 * kMs);
        sent.clear();
    }

    bool own(const std::vector<uint32_t>& chans,
             uint32_t group = ECUIO_MODULE_CLEAR_ALL, uint32_t flags = 0,
             uint32_t behind = 0)
    {
        std::vector<ecuio_module_clear_t> t;
        for (uint32_t c : chans) {
            t.push_back({c, codes(c).generation - behind, group, 0});
        }
        return ecuio_engine_module_clear_request(
            &e, t.data(), static_cast<uint32_t>(t.size()), flags);
    }

    size_t sent_on(uint32_t c, const Bytes& q, int64_t t = 0) const
    {
        return static_cast<size_t>(
            std::count_if(sent.begin(), sent.end(), [&](const EngineSent& s) {
                return s.once && s.c == c && s.bytes == q && s.at >= t;
            }));
    }
};
}
