#ifndef ECUIO_TESTS_FAKE_DVI_H
#define ECUIO_TESTS_FAKE_DVI_H

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "transports/dvi_wire.h"
#include "fake_ecus.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace fake_dvi {

using namespace ecuio_dvi;

constexpr uint32_t kVbattMv = 13800;

inline uint8_t reply_cmd(uint8_t cmd)
{
    return static_cast<uint8_t>(cmd + DVI_REPLY_ADD);
}

struct knobs {
    bool no_dvi = false;
    bool starts_in_dvi = false;
    int refuse_sub = -1;
    bool write_error = false;
    bool answers_despite_error = false;
    bool ecu_silent = false;
    bool dropped = false;
    bool no_answer_to_settings = false;
    bool bad_checksum_once = false;
    int stopped_atz = 0;
    bool atz_question = false;
    std::string dx_says;
    uint32_t also_answers = 0;
    uint32_t frame_at_adc = 0;
    uint8_t pending_sid = 0;
    uint32_t pending_ms = 0;
    uint32_t mute_exits = 0;
    uint32_t exit_echo_ms = 0;
};

struct filter {
    bool used = false;
    dvi_filter f;
};

class adapter
{
public:
    knobs k;
    std::vector<std::string> sent;
    uint32_t resets = 0;
    uint32_t entries = 0;
    uint32_t writes = 0;
    uint32_t flow_controls = 0;
    bool held = false;
    bool held_answered = false;
    uint32_t leaves = 0;
    uint32_t closed_in_dvi = 0;
    uint32_t muted_exits = 0;
    uint32_t delayed_exits = 0;
    uint32_t text_bytes = 0;
    std::chrono::steady_clock::time_point exit_echo_until{};
    bool left_while_held = false;
    bool in_dvi = false;
    uint8_t protocol = 0xFF;
    uint8_t baud_index = 0xFF;
    uint8_t net_mode = DVI_MODE_OFF;
    bool tx_framing = false;
    bool rx_reassembly = true;
    filter filters[DVI_FILTERS_MAX];

    void clear()
    {
        k = knobs{};
        sent.clear();
        resets = entries = writes = flow_controls = leaves = closed_in_dvi =
            muted_exits = delayed_exits = text_bytes = 0;
        exit_echo_.clear();
        held = held_answered = left_while_held = false;
        in_dvi = false;
        protocol = baud_index = 0xFF;
        net_mode = DVI_MODE_OFF;
        tx_framing = false;
        rx_reassembly = true;
        for (filter& f : filters) {
            f = filter{};
        }
        in_.clear();
        out_.clear();
        text_.clear();
        host_.clear();
        corrupted_ = false;
        busy_ = false;
    }

    void link_opened() { in_dvi = k.starts_in_dvi; }

    void from_host(const uint8_t* data, size_t n)
    {
        if (!in_dvi) {
            text_bytes += static_cast<uint32_t>(n);
            for (size_t i = 0; i < n; ++i) {
                text_byte(data[i]);
            }
            return;
        }
        host_.insert(host_.end(), data, data + n);
        for (;;) {
            if (host_.size() < 2) {
                return;
            }
            const size_t lb = host_[0] == DVI_WRITE_LONG ? 2 : 1;
            if (host_.size() < 1 + lb) {
                return;
            }
            const size_t body = lb == 2 ? (size_t{host_[1]} << 8) | host_[2]
                                        : size_t{host_[1]};
            const size_t total = 1 + lb + body + 1;
            if (host_.size() < total) {
                return;
            }
            std::vector<uint8_t> f(host_.begin(), host_.begin() + static_cast<long>(total));
            host_.erase(host_.begin(), host_.begin() + static_cast<long>(total));
            if (dvi_checksum(f.data(), total - 1) != f[total - 1]) {
                continue;
            }
            dvi_message m;
            m.cmd = f[0];
            m.body = f.data() + 1 + lb;
            m.len = body;
            frame(m);
            if (!in_dvi) {
                host_.clear();
                return;
            }
        }
    }

    size_t to_host(uint8_t* buf, size_t cap)
    {
        if (!exit_echo_.empty() &&
            std::chrono::steady_clock::now() >= exit_echo_until) {
            out_.insert(out_.end(), exit_echo_.begin(), exit_echo_.end());
            exit_echo_.clear();
        }
        if (held && !held_answered &&
            std::chrono::steady_clock::now() >= held_until_) {
            held_answered = true;
            ecu_reply(held_rx_, held_answer_.data(), held_answer_.size());
        }
        const size_t n = out_.size() < cap ? out_.size() : cap;
        if (n == 0) {
            return 0;
        }
        memcpy(buf, out_.data(), n);
        out_.erase(out_.begin(), out_.begin() + static_cast<long>(n));
        return n;
    }

    void bus(uint32_t id, const uint8_t* data, size_t len)
    {
        if (!in_dvi || net_mode == DVI_MODE_OFF || !passes(id)) {
            return;
        }
        rx_frame(id, data, len);
    }

    uint32_t count(const char* prefix) const
    {
        uint32_t n = 0;
        for (const std::string& s : sent) {
            n += s.rfind(prefix, 0) == 0 ? 1 : 0;
        }
        return n;
    }

private:
    std::vector<uint8_t> in_;
    std::vector<uint8_t> out_;
    std::string text_;
    std::vector<uint8_t> host_;
    std::vector<uint8_t> exit_echo_;
    bool corrupted_ = false;
    bool busy_ = false;
    uint8_t answer_[4096] = {};
    uint32_t held_rx_ = 0;
    std::vector<uint8_t> held_answer_;
    std::chrono::steady_clock::time_point held_until_{};

    bool hold(uint32_t rx, const uint8_t* req, size_t len)
    {
        if (held || k.pending_sid == 0 || len == 0 || req[0] != k.pending_sid) {
            return false;
        }
        held = true;
        held_rx_ = rx;
        size_t n = 0;
        if (fake_ecu::answer_for(rx, req, len, -1, answer_, &n) && n > 0) {
            held_answer_.assign(answer_, answer_ + n);
        } else {
            held_answer_.assign(req, req + (len < 3 ? len : 3));
            held_answer_[0] = static_cast<uint8_t>(req[0] + 0x40);
        }
        held_until_ = std::chrono::steady_clock::now() +
                      std::chrono::milliseconds(k.pending_ms);
        const uint8_t pending[3] = {0x7F, req[0], 0x78};
        ecu_reply(rx, pending, sizeof pending);
        return true;
    }

    void text_out(const char* s)
    {
        out_.insert(out_.end(), s, s + strlen(s));
    }

    void text_byte(uint8_t b)
    {
        if (b != '\r') {
            text_.push_back(static_cast<char>(b));
            return;
        }
        std::string line;
        line.swap(text_);
        while (!line.empty() && line.back() == ' ') {
            line.pop_back();
        }
        char shown[64];
        std::string readable;
        for (char c : line) {
            readable += (c >= 0x20 && c < 0x7F) ? c : '.';
        }
        snprintf(shown, sizeof shown, "%s", readable.c_str());
        sent.emplace_back(line == readable ? readable : std::string("?") + shown);
        if (line == "ATZ" && k.stopped_atz > 0) {
            --k.stopped_atz;
            busy_ = true;
            text_out("ATZ \rSTOPPED\r\r>");
        } else if (line == "ATZ" && k.atz_question) {
            text_out("ATZ \r?\r\r>");
        } else if (line == "ATZ") {
            busy_ = false;
            text_out("ATZ \rELM327 v1.5\r\r>");
        } else if (line == "DXDP1" && !k.dx_says.empty()) {
            text_out(("DXDP1 \r" + k.dx_says + "\r\r>").c_str());
        } else if (line == "DXDP1" && !k.no_dvi && !busy_) {
            text_out("DXDP1 \rOK\r\r>");
            in_dvi = true;
            ++entries;
            host_.clear();
        } else {
            text_out("?\r\r>");
        }
    }

    void put(const uint8_t* p, size_t n)
    {
        const size_t at = out_.size();
        out_.insert(out_.end(), p, p + n);
        if (k.bad_checksum_once && !corrupted_) {
            corrupted_ = true;
            out_[at + n - 1] ^= 0x55;
        }
    }

    void reply(uint8_t cmd, const uint8_t* body, size_t n)
    {
        uint8_t f[300];
        const size_t len = dvi_command(cmd, body, n, f, sizeof f);
        put(f, len);
    }

    void echo(const dvi_message& m)
    {
        reply(reply_cmd(m.cmd), m.body, m.len);
    }

    void error(uint8_t cmd, uint8_t code)
    {
        const uint8_t body[2] = {cmd, code};
        reply(DVI_ERROR, body, sizeof body);
    }

    bool passes(uint32_t id) const
    {
        for (const filter& f : filters) {
            if (f.used && f.f.enabled && f.f.id == (id & f.f.mask)) {
                return true;
            }
        }
        return false;
    }

    void rx_frame(uint32_t id, const uint8_t* data, size_t len)
    {
        uint8_t body[12];
        put_u32(body, id);
        memcpy(body + 4, data, len);
        reply(DVI_RX, body, 4 + len);
    }

    void record(const dvi_message& m)
    {
        char text[96];
        size_t used = 0;
        used += static_cast<size_t>(
            snprintf(text + used, sizeof text - used, "%02X %02X", m.cmd,
                     static_cast<unsigned>(m.len)));
        for (size_t i = 0; i < m.len && i < 12 && used + 4 < sizeof text; ++i) {
            used += static_cast<size_t>(snprintf(
                text + used, sizeof text - used, " %02X", m.body[i]));
        }
        sent.emplace_back(text);
    }

    void settings(const dvi_message& m)
    {
        const uint8_t sub = m.len > 0 ? m.body[0] : 0xFF;
        if (k.refuse_sub == sub) {
            error(DVI_CAN, 0x07);
            return;
        }
        switch (sub) {
        case DVI_SUB_BAUD:
            baud_index = m.body[1];
            break;
        case DVI_SUB_CLEAR_FILTERS:
            for (filter& f : filters) {
                f = filter{};
            }
            break;
        case DVI_SUB_FILTER:
            if (m.len == 17 && m.body[1] < DVI_FILTERS_MAX) {
                filter& f = filters[m.body[1]];
                f.used = true;
                f.f.number = m.body[1];
                f.f.ext29 = m.body[2] != 0;
                f.f.kind = m.body[3];
                f.f.enabled = m.body[4] != 0;
                f.f.id = get_u32(m.body + 5);
                f.f.mask = get_u32(m.body + 9);
                f.f.flow = get_u32(m.body + 13);
            }
            break;
        case DVI_SUB_AUTO_TX:
            tx_framing = m.body[1] != 0;
            break;
        case DVI_SUB_AUTO_RX:
            rx_reassembly = m.body[1] != 0;
            break;
        default:
            break;
        }
        echo(m);
    }

    void network(const dvi_message& m)
    {
        const uint8_t sub = m.len > 0 ? m.body[0] : 0xFF;
        if (sub == DVI_SUB_PROTOCOL) {
            protocol = m.body[1];
            net_mode = DVI_MODE_OFF;
            for (filter& f : filters) {
                f = filter{};
            }
        } else if (sub == DVI_SUB_MODE) {
            net_mode = m.body[1];
        } else if (sub == DVI_SUB_API && m.body[1] == 0) {
            if (k.mute_exits > 0) {
                --k.mute_exits;
                ++muted_exits;
                return;
            }
            const size_t before = out_.size();
            echo(m);
            in_dvi = false;
            if (k.exit_echo_ms > 0) {
                exit_echo_.assign(out_.begin() +
                                      static_cast<std::ptrdiff_t>(before),
                                  out_.end());
                out_.resize(before);
                exit_echo_until = std::chrono::steady_clock::now() +
                                  std::chrono::milliseconds(k.exit_echo_ms);
                k.exit_echo_ms = 0;
                ++delayed_exits;
            }
            return;
        }
        echo(m);
    }

    void ecu_reply(uint32_t rx, const uint8_t* m, size_t len)
    {
        uint8_t f[8];
        if (len <= 7) {
            memset(f, 0xAA, sizeof f);
            f[0] = static_cast<uint8_t>(len);
            memcpy(f + 1, m, len);
            rx_frame(rx, f, 8);
            return;
        }
        f[0] = static_cast<uint8_t>(0x10 | ((len >> 8) & 0x0F));
        f[1] = static_cast<uint8_t>(len & 0xFF);
        memcpy(f + 2, m, 6);
        rx_frame(rx, f, 8);
        ++flow_controls;
        size_t i = 6;
        for (uint8_t seq = 1; i < len;
             seq = static_cast<uint8_t>((seq + 1) & 0x0F)) {
            memset(f, 0xAA, sizeof f);
            f[0] = static_cast<uint8_t>(0x20 | seq);
            const size_t take = (len - i < 7) ? len - i : 7;
            memcpy(f + 1, m + i, take);
            i += take;
            rx_frame(rx, f, 8);
        }
    }

    void functional(const dvi_message& m)
    {
        const uint32_t answerers[2] = {0x7E8, k.also_answers};
        for (uint32_t rx : answerers) {
            size_t n = 0;
            if (rx != 0 && tx_framing && passes(rx) &&
                fake_ecu::answer_for(rx, m.body + 4, m.len - 4, -1, answer_,
                                     &n) &&
                n <= 7) {
                ecu_reply(rx, answer_, n);
            }
        }
    }

    void write(const dvi_message& m)
    {
        ++writes;
        if (k.write_error) {
            error(m.cmd, 0x05);
            if (k.answers_despite_error && net_mode == DVI_MODE_ON &&
                m.len >= 5 && get_u32(m.body) == 0x7DF) {
                functional(m);
            }
            return;
        }
        const uint8_t ack[1] = {0x00};
        reply(reply_cmd(m.cmd), ack, 1);
        if (m.len < 5 || net_mode != DVI_MODE_ON || k.ecu_silent) {
            return;
        }
        const uint32_t tx = get_u32(m.body);
        if (tx == 0x7DF) {
            functional(m);
            return;
        }
        uint32_t rx = 0;
        for (const filter& f : filters) {
            if (f.used && f.f.kind == DVI_FILTER_FLOW && f.f.flow == tx) {
                rx = f.f.id;
            }
        }
        if (m.len == 6 && m.body[4] == 0x10 && m.body[5] == 0x01) {
            ++leaves;
            left_while_held = left_while_held || (held && !held_answered);
        }
        if (rx != 0 && tx_framing && hold(rx, m.body + 4, m.len - 4)) {
            return;
        }
        size_t n = 0;
        if (rx == 0 || !tx_framing ||
            !fake_ecu::answer_for(rx, m.body + 4, m.len - 4, -1, answer_,
                                  &n) ||
            n > 4095) {
            return;
        }
        ecu_reply(rx, answer_, n);
    }

    void frame(const dvi_message& m)
    {
        record(m);
        if (m.cmd == DVI_REBOOT) {
            ++resets;
            in_dvi = false;
            text_.clear();
            reply(reply_cmd(DVI_REBOOT), nullptr, 0);
            return;
        }
        if (k.no_answer_to_settings && m.cmd != DVI_WRITE) {
            return;
        }
        switch (m.cmd) {
        case DVI_NETWORK:
            network(m);
            break;
        case DVI_CAN:
            settings(m);
            break;
        case DVI_INFO: {
            const uint8_t fw[5] = {0x01, 0x01, 0x01, 0x0A, 0x00};
            reply(reply_cmd(DVI_INFO), fw, sizeof fw);
            break;
        }
        case DVI_ADC: {
            const uint8_t heard[8] = {0x03, 0x41, 0x0D, 0x20,
                                      0xAA, 0xAA, 0xAA, 0xAA};
            if (k.frame_at_adc != 0) {
                bus(k.frame_at_adc, heard, sizeof heard);
            }
            const uint8_t mv[4] = {0x00, 0xFE, kVbattMv >> 8, kVbattMv & 0xFF};
            reply(reply_cmd(DVI_ADC), mv, sizeof mv);
            break;
        }
        case DVI_WRITE:
        case DVI_WRITE_LONG:
            write(m);
            break;
        default:
            error(m.cmd, 0x01);
            break;
        }
    }
};

struct port_state {
    std::mutex lock;
    std::condition_variable changed;
    adapter a;
    uint32_t opens = 0;
    uint32_t last_serial = 0;
    bool open = false;
};

inline port_state& state()
{
    static port_state s;
    return s;
}

template <typename Fn> auto with(Fn&& fn)
{
    port_state& s = state();
    std::unique_lock<std::mutex> g(s.lock);
    struct notify {
        port_state& s;
        ~notify() { s.changed.notify_all(); }
    } n{s};
    return fn(s.a);
}

inline bool port_write(void*, const uint8_t* data, uint32_t len)
{
    port_state& s = state();
    {
        std::lock_guard<std::mutex> g(s.lock);
        if (s.a.k.dropped || !s.open) {
            return false;
        }
        s.a.from_host(data, len);
    }
    s.changed.notify_all();
    return true;
}

inline int32_t port_read(void*, uint8_t* buf, uint32_t cap, uint32_t timeout_ms)
{
    port_state& s = state();
    std::unique_lock<std::mutex> g(s.lock);
    auto deadline = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(timeout_ms);
    for (;;) {
        if (s.a.k.dropped || !s.open) {
            return -1;
        }
        const size_t n = s.a.to_host(buf, cap);
        if (n > 0) {
            return static_cast<int32_t>(n);
        }
        // trap: a delayed exit echo holds the read, so a stop meanwhile lands in the read that returns it
        if (s.a.delayed_exits > 0 && s.a.exit_echo_until > deadline) {
            deadline = s.a.exit_echo_until;
        }
        if (s.changed.wait_until(g, deadline) == std::cv_status::timeout) {
            return static_cast<int32_t>(s.a.to_host(buf, cap));
        }
    }
}

inline void port_close(void*)
{
    port_state& s = state();
    std::lock_guard<std::mutex> g(s.lock);
    if (s.open && s.a.in_dvi) {
        ++s.a.closed_in_dvi;
    }
    s.open = false;
}

const ecuio_elm327_port_ops_t kPortOps = {port_write, port_read, port_close};

inline ecuio_status_t port_open(const char*, uint32_t serial_baud,
                                ecuio_elm327_port_t* out, char* why,
                                uint32_t why_cap)
{
    port_state& s = state();
    std::lock_guard<std::mutex> g(s.lock);
    if (s.a.k.dropped) {
        snprintf(why, why_cap, "no such port");
        return ECUIO_ERR_LOAD_FAILED;
    }
    s.last_serial = serial_baud;
    ++s.opens;
    s.open = true;
    s.a.link_opened();
    out->ops = &kPortOps;
    out->impl = &s;
    return ECUIO_OK;
}

struct installed {
    installed()
    {
        with([](adapter& a) { a.clear(); });
        {
            std::lock_guard<std::mutex> g(state().lock);
            state().opens = 0;
            state().open = false;
        }
        ecuio_elm327_set_port_opener(port_open);
    }
    ~installed() { ecuio_elm327_set_port_opener(nullptr); }
    installed(const installed&) = delete;
    installed& operator=(const installed&) = delete;
};

}

#endif
