#ifndef ECUIO_SIM_KLINE_WIRE_H
#define ECUIO_SIM_KLINE_WIRE_H

#include "sim_kline.h"

#include <algorithm>
#include <cstdint>
#include <vector>

constexpr uint8_t ECUIO_SIM_KLINE_ADDRESS = 0x01;
constexpr uint8_t ECUIO_SIM_KLINE_TESTER = 0xF1;
constexpr uint8_t ECUIO_SIM_KLINE_FUNCTIONAL = 0x33;
constexpr uint8_t ECUIO_SIM_KLINE_KB1 = 0xEF;
constexpr uint8_t ECUIO_SIM_KLINE_KB2 = 0x8F;
constexpr uint8_t ECUIO_SIM_KLINE_KB_LENGTH_IN_FORMAT = 0x01;
constexpr uint8_t ECUIO_SIM_KLINE_KB_LENGTH_BYTE = 0x02;
constexpr uint8_t ECUIO_SIM_KLINE_KB_NO_ADDRESS = 0x04;
constexpr uint8_t ECUIO_SIM_KLINE_KB_ADDRESS = 0x08;
constexpr uint8_t ECUIO_SIM_KLINE_SYNC = 0x55;
constexpr uint8_t ECUIO_SIM_KLINE_FORMAT_PHYSICAL = 0x80;
constexpr uint8_t ECUIO_SIM_KLINE_FORMAT_FUNCTIONAL = 0xC0;
constexpr uint8_t ECUIO_SIM_KLINE_STAR = 0xB8;
constexpr uint32_t ECUIO_SIM_KLINE_IN_FORMAT_MAX = 0x3F;
constexpr uint32_t ECUIO_SIM_KLINE_DATA_MAX = 0xFF;
constexpr int64_t ECUIO_SIM_KLINE_P2_US = 25000;
constexpr int64_t ECUIO_SIM_KLINE_P3MIN_US = 55000;
constexpr int64_t ECUIO_SIM_KLINE_P3MAX_US = ECUIO_SIM_S3_US;
constexpr int64_t ECUIO_SIM_KLINE_IDLE_US = 300000;
constexpr int64_t ECUIO_SIM_KLINE_GAP_US = 20000;
constexpr int64_t ECUIO_SIM_KLINE_LOW_US = 25000;
constexpr int64_t ECUIO_SIM_KLINE_WAKE_US = 50000;
constexpr int64_t ECUIO_SIM_KLINE_SLACK_US = 1000;
constexpr int64_t ECUIO_SIM_KLINE_SLOW_BYTE_US = 2000000;
constexpr int64_t ECUIO_SIM_KLINE_W1_US = 60000;
constexpr int64_t ECUIO_SIM_KLINE_W2_US = 10000;
constexpr int64_t ECUIO_SIM_KLINE_W3_US = 10000;
constexpr int64_t ECUIO_SIM_KLINE_W4_US = 30000;
constexpr int64_t ECUIO_SIM_KLINE_W4_MIN_US = 25000;
constexpr int64_t ECUIO_SIM_KLINE_W4_MAX_US = 50000;

static_assert(ECUIO_SIM_KLINE_TIMING_DEFAULT[2] *
                          ECUIO_SIM_KLINE_TIMING_UNIT_US[2] ==
                      ECUIO_SIM_KLINE_P3MIN_US &&
                  ECUIO_SIM_KLINE_TIMING_DEFAULT[3] *
                          ECUIO_SIM_KLINE_TIMING_UNIT_US[3] ==
                      ECUIO_SIM_KLINE_P3MAX_US,
              "the default timing bytes are the wire's P3min and P3max");

enum class ecuio_sim_kline_link : uint8_t { asleep, woken, slow, awake };

enum class ecuio_sim_kline_framing : uint8_t { iso14230, star };

struct ecuio_sim_kline_wire_config {
    uint8_t address = ECUIO_SIM_KLINE_ADDRESS;
    uint8_t kb1 = ECUIO_SIM_KLINE_KB1;
    uint8_t kb2 = ECUIO_SIM_KLINE_KB2;
    int64_t p2_us = ECUIO_SIM_KLINE_P2_US;
    ecuio_sim_kline_framing framing = ecuio_sim_kline_framing::iso14230;
    bool no_init = false;
};

struct ecuio_sim_kline_byte {
    int64_t end_us;
    uint32_t baud;
    uint8_t value;
    bool module;
    bool even;
};

struct ecuio_sim_kline_wire {
    ecuio_sim_kline_wire_config config;
    ecuio_sim_kline k;
    ecuio_sim_kline_link link = ecuio_sim_kline_link::asleep;
    uint32_t tester_baud = ECUIO_SIM_KLINE_INIT_BAUD;
    bool tester_even = false;
    uint32_t module_baud = ECUIO_SIM_KLINE_INIT_BAUD;
    uint32_t next_baud = 0;
    int64_t switch_us = 0;
    int64_t tester_us = INT64_MIN / 2;
    int64_t talk_us = INT64_MIN / 2;
    int64_t module_heard_us = INT64_MIN / 2;
    int64_t p3_us = 0;
    int64_t p2_us = ECUIO_SIM_KLINE_P2_US;
    int64_t p3min_us = ECUIO_SIM_KLINE_P3MIN_US;
    int64_t p3max_us = ECUIO_SIM_KLINE_P3MAX_US;
    int64_t woke_us = 0;
    int64_t kb2_end_us = 0;
    std::vector<uint8_t> rx;
    int64_t rx_start_us = 0;
    int64_t rx_end_us = 0;
    std::vector<ecuio_sim_kline_byte> line;
    std::vector<uint8_t> heard;
    uint32_t inits = 0;
    uint32_t frames = 0;
    uint32_t dropped = 0;
    uint32_t garbled = 0;
};

namespace ecuio_sim_kline_wire_detail {

inline bool star(const ecuio_sim_kline_wire& w)
{
    return w.config.framing == ecuio_sim_kline_framing::star;
}

inline int64_t byte_us(uint32_t baud, bool even)
{
    const int64_t bits = even ? 11 : 10;
    return (bits * 1000000 + baud / 2) / baud;
}

inline bool near(uint32_t a, uint32_t b)
{
    const uint32_t d = a > b ? a - b : b - a;
    return a != 0 && b != 0 && uint64_t{d} * 50 <= b;
}

inline bool odd(uint8_t b)
{
    uint32_t ones = 0;
    for (uint32_t i = 0; i < 8; ++i) {
        ones += (b >> i) & 1u;
    }
    return ones % 2 == 1;
}

inline int64_t quiet(const ecuio_sim_kline_wire& w)
{
    return std::max(w.tester_us, w.talk_us);
}

inline int64_t put(ecuio_sim_kline_wire& w, int64_t start_us, uint32_t baud,
                   bool even, const uint8_t* bytes, uint32_t n, bool module)
{
    const int64_t each = byte_us(baud, even);
    int64_t end = start_us;
    for (uint32_t i = 0; i < n; ++i) {
        end += each;
        const ecuio_sim_kline_byte b{end, baud, bytes[i], module, even};
        const auto at = std::upper_bound(
            w.line.begin(), w.line.end(), b,
            [](const ecuio_sim_kline_byte& x, const ecuio_sim_kline_byte& y) {
                return x.end_us < y.end_us;
            });
        w.line.insert(at, b);
    }
    int64_t& last = module ? w.talk_us : w.tester_us;
    last = std::max(last, end);
    return end;
}

inline void settle(ecuio_sim_kline_wire& w, int64_t now_us)
{
    if (w.next_baud != 0 && now_us >= w.switch_us) {
        w.module_baud = w.next_baud;
        w.next_baud = 0;
    }
}

inline void follow_timing(ecuio_sim_kline_wire& w)
{
    const auto us = [&w](uint32_t i) {
        return w.k.timing[i] * ECUIO_SIM_KLINE_TIMING_UNIT_US[i];
    };
    w.p2_us = std::max(w.config.p2_us, us(0));
    w.p3min_us = us(2);
    w.p3max_us = us(3);
}

inline void sleep(ecuio_sim_kline_wire& w)
{
    w.link = ecuio_sim_kline_link::asleep;
    w.module_baud = ECUIO_SIM_KLINE_INIT_BAUD;
    w.next_baud = 0;
    w.rx.clear();
    follow_timing(w);
}

inline void give_up(ecuio_sim_kline_wire& w, int64_t now_us)
{
    if (w.link == ecuio_sim_kline_link::slow) {
        w.line.erase(
            std::remove_if(w.line.begin(), w.line.end(),
                           [&](const ecuio_sim_kline_byte& b) {
                               return b.module &&
                                      b.end_us - byte_us(b.baud, b.even) >=
                                          now_us;
                           }),
            w.line.end());
        int64_t talk = w.module_heard_us;
        for (const ecuio_sim_kline_byte& b : w.line) {
            talk = b.module ? std::max(talk, b.end_us) : talk;
        }
        w.talk_us = talk;
    }
    sleep(w);
}

inline void end_link_session(ecuio_sim_kline_wire& w)
{
    if (w.k.erasing) {
        w.k.erasing = false;
        ecuio_sim_kline_detail::erase_done(w.k);
    }
    ecuio_sim_kline_detail::end_session(w.k);
}

inline void advance(ecuio_sim_kline_wire& w, int64_t now_us)
{
    settle(w, now_us);
    const bool late_slow = w.link == ecuio_sim_kline_link::slow &&
                           now_us > w.kb2_end_us + ECUIO_SIM_KLINE_W4_MAX_US;
    const bool late_woken =
        w.link == ecuio_sim_kline_link::woken &&
        now_us > w.woke_us + ECUIO_SIM_KLINE_WAKE_US + ECUIO_SIM_KLINE_SLACK_US;
    const bool receiving = !w.rx.empty() &&
                           now_us - w.rx_end_us <= ECUIO_SIM_KLINE_GAP_US &&
                           w.rx_start_us - w.p3_us < w.p3max_us;
    const bool lapsed = w.link == ecuio_sim_kline_link::awake && !receiving &&
                        now_us - w.p3_us >= w.p3max_us;
    if (lapsed) {
        end_link_session(w);
    }
    if (late_slow || late_woken || lapsed) {
        sleep(w);
    }
}

inline void hear(ecuio_sim_kline_wire& w, int64_t now_us)
{
    auto it = w.line.begin();
    for (; it != w.line.end() && it->end_us <= now_us; ++it) {
        if (it->module) {
            w.module_heard_us = std::max(w.module_heard_us, it->end_us);
        }
        if (near(it->baud, w.tester_baud) && it->even == w.tester_even) {
            w.heard.push_back(it->value);
        } else {
            ++w.garbled;
        }
    }
    w.line.erase(w.line.begin(), it);
}

inline uint32_t frame_size(const ecuio_sim_kline_wire& w,
                           const std::vector<uint8_t>& rx)
{
    if (star(w)) {
        return rx.size() < 4 ? 0 : 5u + rx[3];
    }
    const uint8_t format = rx[0];
    uint32_t header = (format & 0xC0) != 0 ? 3 : 1;
    uint32_t data = format & ECUIO_SIM_KLINE_IN_FORMAT_MAX;
    if (data == 0) {
        if (rx.size() <= header) {
            return 0;
        }
        data = rx[header];
        header += 1;
    }
    return header + data + 1;
}

struct parsed {
    bool addressed;
    uint8_t source;
    const uint8_t* pdu;
    uint32_t len;
};

inline bool accept_star(const ecuio_sim_kline_wire& w,
                        const std::vector<uint8_t>& f, parsed& p)
{
    uint8_t x = 0;
    for (size_t i = 0; i + 1 < f.size(); ++i) {
        x = static_cast<uint8_t>(x ^ f[i]);
    }
    if (f[0] != ECUIO_SIM_KLINE_STAR || x != f.back() || f[3] == 0 ||
        f[1] != w.config.address) {
        return false;
    }
    p.addressed = true;
    p.source = f[2];
    p.pdu = f.data() + 4;
    p.len = f[3];
    return true;
}

inline bool accept(const ecuio_sim_kline_wire& w,
                   const std::vector<uint8_t>& f, parsed& p)
{
    if (star(w)) {
        return accept_star(w, f, p);
    }
    uint8_t sum = 0;
    for (size_t i = 0; i + 1 < f.size(); ++i) {
        sum = static_cast<uint8_t>(sum + f[i]);
    }
    const uint8_t kb1 = w.config.kb1;
    const uint8_t mode = f[0] & 0xC0;
    const bool in_format = (f[0] & ECUIO_SIM_KLINE_IN_FORMAT_MAX) != 0;
    p.addressed = mode != 0;
    const uint32_t header = (p.addressed ? 3 : 1) + (in_format ? 0 : 1);
    if (sum != f.back() || mode == 0x40 || f.size() <= header + 1) {
        return false;
    }
    if (!(kb1 & (p.addressed ? ECUIO_SIM_KLINE_KB_ADDRESS
                             : ECUIO_SIM_KLINE_KB_NO_ADDRESS)) ||
        !(kb1 & (in_format ? ECUIO_SIM_KLINE_KB_LENGTH_IN_FORMAT
                           : ECUIO_SIM_KLINE_KB_LENGTH_BYTE))) {
        return false;
    }
    if (mode == ECUIO_SIM_KLINE_FORMAT_PHYSICAL && f[1] != w.config.address) {
        return false;
    }
    if (mode == ECUIO_SIM_KLINE_FORMAT_FUNCTIONAL &&
        f[1] != ECUIO_SIM_KLINE_FUNCTIONAL) {
        return false;
    }
    p.source = p.addressed ? f[2] : ECUIO_SIM_KLINE_TESTER;
    p.pdu = f.data() + header;
    p.len = static_cast<uint32_t>(f.size()) - header - 1;
    return true;
}

inline bool frame_of(const ecuio_sim_kline_wire& w, const parsed& p,
                     const uint8_t* pdu, uint32_t n, std::vector<uint8_t>& f)
{
    if (star(w)) {
        if (n == 0 || n > ECUIO_SIM_KLINE_DATA_MAX) {
            return false;
        }
        f.assign({ECUIO_SIM_KLINE_STAR, p.source, w.config.address,
                  static_cast<uint8_t>(n)});
        f.insert(f.end(), pdu, pdu + n);
        uint8_t x = 0;
        for (const uint8_t b : f) {
            x = static_cast<uint8_t>(x ^ b);
        }
        f.push_back(x);
        return true;
    }
    const uint8_t kb1 = w.config.kb1;
    uint8_t format = p.addressed ? ECUIO_SIM_KLINE_FORMAT_PHYSICAL : 0;
    bool length_byte = false;
    if (n <= ECUIO_SIM_KLINE_IN_FORMAT_MAX &&
        (kb1 & ECUIO_SIM_KLINE_KB_LENGTH_IN_FORMAT)) {
        format = static_cast<uint8_t>(format | n);
    } else if (n <= ECUIO_SIM_KLINE_DATA_MAX &&
               (kb1 & ECUIO_SIM_KLINE_KB_LENGTH_BYTE)) {
        length_byte = true;
    } else {
        return false;
    }
    f.assign(1, format);
    if (p.addressed) {
        f.push_back(p.source);
        f.push_back(w.config.address);
    }
    if (length_byte) {
        f.push_back(static_cast<uint8_t>(n));
    }
    f.insert(f.end(), pdu, pdu + n);
    uint8_t sum = 0;
    for (const uint8_t b : f) {
        sum = static_cast<uint8_t>(sum + b);
    }
    f.push_back(sum);
    return true;
}

inline int64_t reply(ecuio_sim_kline_wire& w, int64_t end_us, const parsed& p,
                     const uint8_t* pdu, uint32_t n)
{
    std::vector<uint8_t> f;
    if (!frame_of(w, p, pdu, n, f)) {
        uint8_t refused[3];
        ecuio_sim_kline_detail::refuse(p.pdu[0], ECUIO_SIM_NRC_LENGTH, refused);
        frame_of(w, p, refused, 3, f);
    }
    settle(w, end_us);
    const int64_t end = put(w, end_us + w.p2_us, w.module_baud, star(w),
                            f.data(), static_cast<uint32_t>(f.size()), true);
    w.p3_us = std::max(w.p3_us, end);
    return end;
}

inline void follow_rate(ecuio_sim_kline_wire& w, int64_t at_us)
{
    const uint32_t baud = ecuio_sim_kline_baud(w.k.rate);
    if (baud != 0 && baud != w.module_baud) {
        w.next_baud = baud;
        w.switch_us = at_us;
    }
}

inline void start(ecuio_sim_kline_wire& w, int64_t end_us, const parsed& p)
{
    const uint8_t pdu[3] = {0xC1, w.config.kb1, w.config.kb2};
    reply(w, end_us, p, pdu, 3);
}

inline void on_frame(ecuio_sim_kline_wire& w, const std::vector<uint8_t>& f)
{
    parsed p{};
    if (w.rx_start_us < w.talk_us + w.p3min_us || !accept(w, f, p)) {
        ++w.dropped;
        return;
    }
    w.p3_us = std::max(w.p3_us, w.rx_end_us);
    const bool start_request =
        !w.config.no_init && p.len == 1 && p.pdu[0] == 0x81;
    if (w.link == ecuio_sim_kline_link::woken) {
        const int64_t due = w.woke_us + ECUIO_SIM_KLINE_WAKE_US;
        if (!start_request || w.rx_start_us < due - ECUIO_SIM_KLINE_SLACK_US ||
            w.rx_start_us > due + ECUIO_SIM_KLINE_SLACK_US) {
            ++w.dropped;
            sleep(w);
            return;
        }
        w.link = ecuio_sim_kline_link::awake;
        ++w.inits;
        start(w, w.rx_end_us, p);
        return;
    }
    ++w.frames;
    if (start_request) {
        start(w, w.rx_end_us, p);
        return;
    }
    if (p.len == 1 && p.pdu[0] == 0x82) {
        const uint8_t stopped = 0xC2;
        reply(w, w.rx_end_us, p, &stopped, 1);
        end_link_session(w);
        sleep(w);
        return;
    }
    uint8_t out[ECUIO_SIM_KLINE_REPLY_MAX];
    w.k.heard_us = w.rx_end_us;
    const uint32_t n =
        ecuio_sim_kline_answer(w.k, w.rx_end_us, p.pdu, p.len, out);
    const int64_t end = n != 0 ? reply(w, w.rx_end_us, p, out, n) : w.rx_end_us;
    follow_rate(w, end);
    follow_timing(w);
}

inline void answer_slow(ecuio_sim_kline_wire& w, int64_t start_us,
                        const uint8_t* bytes, uint32_t n)
{
    const uint8_t want = static_cast<uint8_t>(~w.config.kb2);
    const bool timely = start_us >= w.kb2_end_us + ECUIO_SIM_KLINE_W4_MIN_US &&
                        start_us <= w.kb2_end_us + ECUIO_SIM_KLINE_W4_MAX_US;
    if (n != 1 || bytes[0] != want || !timely ||
        !near(w.tester_baud, ECUIO_SIM_KLINE_INIT_BAUD) ||
        w.tester_even != star(w)) {
        give_up(w, start_us);
        return;
    }
    const uint8_t done = static_cast<uint8_t>(~w.config.address);
    const int64_t end = start_us + byte_us(w.tester_baud, w.tester_even);
    w.p3_us = put(w, end + ECUIO_SIM_KLINE_W4_US, ECUIO_SIM_KLINE_INIT_BAUD,
                  star(w), &done, 1, true);
    w.link = ecuio_sim_kline_link::awake;
    ++w.inits;
}

}

inline bool ecuio_sim_kline_wire_arm(ecuio_sim_kline_wire& w,
                                     const ecuio_sim_kline_wire_config& config,
                                     const ecuio_sim_kline_config& module)
{
    w = ecuio_sim_kline_wire{};
    w.config = config;
    const bool star = config.framing == ecuio_sim_kline_framing::star;
    uint32_t frame_max = 0;
    if (star || (config.kb1 & ECUIO_SIM_KLINE_KB_LENGTH_BYTE)) {
        frame_max = ECUIO_SIM_KLINE_DATA_MAX;
    } else if (config.kb1 & ECUIO_SIM_KLINE_KB_LENGTH_IN_FORMAT) {
        frame_max = ECUIO_SIM_KLINE_IN_FORMAT_MAX;
    }
    const uint8_t headers =
        ECUIO_SIM_KLINE_KB_ADDRESS | ECUIO_SIM_KLINE_KB_NO_ADDRESS;
    if (config.address > 0x7F || frame_max == 0 ||
        (!star && !(config.kb1 & headers))) {
        return false;
    }
    ecuio_sim_kline_config fitted = module;
    const uint32_t block_max = frame_max - (module.block_counts_sid ? 0 : 1);
    if (fitted.block > block_max) {
        fitted.block = static_cast<uint8_t>(block_max);
    }
    const bool armed = ecuio_sim_kline_arm(w.k, fitted);
    ecuio_sim_kline_wire_detail::follow_timing(w);
    return armed;
}

inline void ecuio_sim_kline_wire_send(ecuio_sim_kline_wire& w, int64_t now_us,
                                      const uint8_t* bytes, uint32_t n)
{
    namespace detail = ecuio_sim_kline_wire_detail;
    detail::advance(w, now_us);
    detail::put(w, now_us, w.tester_baud, w.tester_even, bytes, n, false);
    if (w.link == ecuio_sim_kline_link::slow) {
        detail::answer_slow(w, now_us, bytes, n);
        return;
    }
    if (w.link == ecuio_sim_kline_link::asleep && !w.config.no_init) {
        return;
    }
    const uint32_t hearing =
        w.next_baud != 0 && now_us >= w.switch_us ? w.next_baud : w.module_baud;
    if (!detail::near(w.tester_baud, hearing) ||
        w.tester_even != detail::star(w)) {
        ++w.dropped;
        w.rx.clear();
        return;
    }
    if (w.link == ecuio_sim_kline_link::asleep) {
        w.link = ecuio_sim_kline_link::awake;
        w.p3_us = now_us;
    }
    const int64_t each = detail::byte_us(w.tester_baud, w.tester_even);
    for (uint32_t i = 0; i < n; ++i) {
        const int64_t start = now_us + int64_t{i} * each;
        if (!w.rx.empty() && start - w.rx_end_us > ECUIO_SIM_KLINE_GAP_US) {
            w.rx.clear();
        }
        if (w.rx.empty()) {
            w.rx_start_us = start;
        }
        w.rx.push_back(bytes[i]);
        w.rx_end_us = start + each;
        const uint32_t size = detail::frame_size(w, w.rx);
        if (size != 0 && w.rx.size() >= size) {
            const std::vector<uint8_t> f = w.rx;
            w.rx.clear();
            detail::on_frame(w, f);
            if (w.link != ecuio_sim_kline_link::awake) {
                return;
            }
        }
    }
}

inline void ecuio_sim_kline_wire_low(ecuio_sim_kline_wire& w, int64_t now_us,
                                     int64_t low_us)
{
    namespace detail = ecuio_sim_kline_wire_detail;
    detail::advance(w, now_us);
    const bool fits = low_us >= ECUIO_SIM_KLINE_LOW_US - ECUIO_SIM_KLINE_SLACK_US &&
                      low_us <= ECUIO_SIM_KLINE_LOW_US + ECUIO_SIM_KLINE_SLACK_US;
    const bool rested = now_us - detail::quiet(w) >= ECUIO_SIM_KLINE_IDLE_US;
    const ecuio_sim_kline_link was = w.link;
    w.tester_us = std::max(w.tester_us, now_us + low_us);
    w.rx.clear();
    if (w.config.no_init || was == ecuio_sim_kline_link::awake) {
        return;
    }
    if (was == ecuio_sim_kline_link::asleep && fits && rested) {
        w.link = ecuio_sim_kline_link::woken;
        w.woke_us = now_us;
        return;
    }
    detail::give_up(w, now_us);
}

inline void ecuio_sim_kline_wire_slow(ecuio_sim_kline_wire& w, int64_t now_us,
                                      uint8_t address)
{
    namespace detail = ecuio_sim_kline_wire_detail;
    detail::advance(w, now_us);
    const bool rested = now_us - detail::quiet(w) >= ECUIO_SIM_KLINE_IDLE_US;
    const int64_t end = now_us + ECUIO_SIM_KLINE_SLOW_BYTE_US;
    const ecuio_sim_kline_link was = w.link;
    w.tester_us = std::max(w.tester_us, end);
    w.rx.clear();
    if (w.config.no_init || was == ecuio_sim_kline_link::awake) {
        return;
    }
    if (was != ecuio_sim_kline_link::asleep || !rested ||
        !detail::odd(address) || (address & 0x7F) != w.config.address) {
        detail::give_up(w, now_us);
        return;
    }
    const uint32_t baud = ECUIO_SIM_KLINE_INIT_BAUD;
    const bool even = detail::star(w);
    int64_t t = detail::put(w, end + ECUIO_SIM_KLINE_W1_US, baud, even,
                            &ECUIO_SIM_KLINE_SYNC, 1, true);
    t = detail::put(w, t + ECUIO_SIM_KLINE_W2_US, baud, even, &w.config.kb1, 1,
                    true);
    w.kb2_end_us = detail::put(w, t + ECUIO_SIM_KLINE_W3_US, baud, even,
                               &w.config.kb2, 1, true);
    w.link = ecuio_sim_kline_link::slow;
}

inline void ecuio_sim_kline_wire_rate(ecuio_sim_kline_wire& w, int64_t now_us,
                                      uint32_t baud)
{
    if (baud == 0) {
        return;
    }
    ecuio_sim_kline_wire_detail::advance(w, now_us);
    ecuio_sim_kline_wire_detail::hear(w, now_us);
    w.tester_baud = baud;
}

inline void ecuio_sim_kline_wire_parity(ecuio_sim_kline_wire& w,
                                        int64_t now_us, bool even)
{
    ecuio_sim_kline_wire_detail::advance(w, now_us);
    ecuio_sim_kline_wire_detail::hear(w, now_us);
    w.tester_even = even;
}

inline uint32_t ecuio_sim_kline_wire_read(ecuio_sim_kline_wire& w,
                                          int64_t now_us, uint8_t* out,
                                          uint32_t max)
{
    ecuio_sim_kline_wire_detail::advance(w, now_us);
    ecuio_sim_kline_wire_detail::hear(w, now_us);
    const uint32_t n =
        std::min(max, static_cast<uint32_t>(w.heard.size()));
    std::copy(w.heard.begin(), w.heard.begin() + n, out);
    w.heard.erase(w.heard.begin(), w.heard.begin() + n);
    return n;
}

#endif
