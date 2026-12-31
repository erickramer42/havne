
#ifndef ECUIO_TESTS_REQUEST_QUIET_SUPPORT_H
#define ECUIO_TESTS_REQUEST_QUIET_SUPPORT_H

#include "request_turns_support.h"

#include <algorithm>

namespace request_quiet_test {
using namespace request_turns_test;

inline std::vector<int64_t> times_of(const Adapter& a, uint32_t c, size_t k = 0)
{
    std::vector<int64_t> out;
    for (const Sent& s : a.sent) {
        if (s.c == c) {
            out.push_back(s.at_us);
        }
    }
    out.erase(out.begin(),
              out.begin() + static_cast<ptrdiff_t>(std::min(k, out.size())));
    return out;
}

struct Late {
    size_t asks = 0;
    int64_t worst = 0;
};

inline Late late_of(const std::vector<int64_t>& t, int64_t from_us)
{
    Late l;
    for (size_t i = 1; i < t.size(); ++i) {
        l.asks += t[i] > from_us ? 1 : 0;
        l.worst =
            t[i - 1] > from_us ? std::max(l.worst, t[i] - t[i - 1]) : l.worst;
    }
    return l;
}

inline size_t asked_between(const Adapter& a, uint32_t c, int64_t from,
                            int64_t to)
{
    size_t n = 0;
    for (const Sent& s : a.sent) {
        n += (s.c == c && s.at_us > from && s.at_us < to) ? 1 : 0;
    }
    return n;
}

struct Pair {
    std::unique_ptr<Adapter> a = adapter(2);
    bool awake = false;
    explicit Pair(int rows = 4)
    {
        dids(&a->e, 0, 4);
        dids(&a->e, 1, rows, 0x80);
        a->exchange_us = 30 * kMs;
        a->ecus = [this](uint32_t c, const Bytes& q) {
            return (c == 0 || awake) ? answer(q) : Bytes{};
        };
    }
};

inline size_t items_of(const ecuio_request_engine& e, uint32_t c, uint8_t o)
{
    ecuio_channel_identity_t id{};
    ecuio_engine_identity(&e, c, &id);
    size_t n = 0;
    for (uint32_t i = 0; i < id.items; ++i) {
        n += id.list[i].outcome == o ? 1 : 0;
    }
    return n;
}

inline std::unique_ptr<Adapter> rowless(const Ecus& ecu1)
{
    auto a = adapter(2);
    dids(&a->e, 0, 4);
    a->exchange_us = 30 * kMs;
    a->ecus = [ecu1](uint32_t c, const Bytes& q) {
        return c == 0 ? answer(q) : ecu1(c, q);
    };
    ecuio_engine_identify(&a->e);
    return a;
}
} // namespace request_quiet_test

#endif
