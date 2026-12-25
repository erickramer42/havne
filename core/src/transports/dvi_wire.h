#ifndef ECUIO_DVI_WIRE_H
#define ECUIO_DVI_WIRE_H

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ecuio_dvi {

constexpr uint8_t DVI_REBOOT = 0x25;
constexpr uint8_t DVI_WRITE = 0x10;
constexpr uint8_t DVI_WRITE_LONG = 0x11;
constexpr uint8_t DVI_INFO = 0x22;
constexpr uint8_t DVI_GENERIC = 0x24;
constexpr uint8_t DVI_NETWORK = 0x31;
constexpr uint8_t DVI_CAN = 0x34;
constexpr uint8_t DVI_ADC = 0x3A;
constexpr uint8_t DVI_RX_EXTENDED = 0x06;
constexpr uint8_t DVI_RX = 0x08;
constexpr uint8_t DVI_RX_LONG = 0x09;
constexpr uint8_t DVI_ERROR = 0x7F;

constexpr uint8_t DVI_REPLY_ADD = 0x10;

constexpr size_t DVI_READ_MAX = 64;

constexpr uint32_t DVI_STALL_MS = 50;

constexpr size_t DVI_RX_CHUNK = 256;

constexpr size_t DVI_WRITE_MAX = 255;

constexpr uint32_t DVI_FILTERS_MAX = 8;

constexpr uint8_t DVI_SUB_PROTOCOL = 0x01;
constexpr uint8_t DVI_SUB_MODE = 0x02;
constexpr uint8_t DVI_SUB_BAUD = 0x15;
constexpr uint8_t DVI_SUB_AUTO_RX = 0x0B;
constexpr uint8_t DVI_SUB_AUTO_TX = 0x0F;
constexpr uint8_t DVI_SUB_FILTER = 0x00;
constexpr uint8_t DVI_SUB_CLEAR_FILTERS = 0x24;
constexpr uint8_t DVI_SUB_API = 0x06;

constexpr uint8_t DVI_PROTOCOL_HSCAN = 0x02;
constexpr uint8_t DVI_MODE_OFF = 0x00;
constexpr uint8_t DVI_MODE_ON = 0x01;
constexpr uint8_t DVI_MODE_LISTEN = 0x02;

constexpr uint8_t DVI_FILTER_PASS = 0x00;
constexpr uint8_t DVI_FILTER_FLOW = 0x01;

inline uint8_t dvi_checksum(const uint8_t* p, size_t n)
{
    unsigned sum = 0;
    for (size_t i = 0; i < n; ++i) {
        sum += p[i];
    }
    return static_cast<uint8_t>(~sum);
}

inline size_t dvi_command(uint8_t cmd, const uint8_t* body, size_t n,
                          uint8_t* out, size_t cap)
{
    if (n > 255 || cap < n + 3) {
        return 0;
    }
    out[0] = cmd;
    out[1] = static_cast<uint8_t>(n);
    if (n > 0) {
        memcpy(out + 2, body, n);
    }
    out[n + 2] = dvi_checksum(out, n + 2);
    return n + 3;
}

inline size_t dvi_set(uint8_t cmd, uint8_t sub, uint8_t value, uint8_t* out,
                      size_t cap)
{
    const uint8_t body[2] = {sub, value};
    return dvi_command(cmd, body, sizeof body, out, cap);
}

inline size_t dvi_get(uint8_t cmd, uint8_t sub, uint8_t* out, size_t cap)
{
    return dvi_command(cmd, &sub, 1, out, cap);
}

inline size_t dvi_reboot(uint8_t* out, size_t cap)
{
    return dvi_command(DVI_REBOOT, nullptr, 0, out, cap);
}

inline int dvi_baud_index(unsigned long bit_rate)
{
    switch (bit_rate) {
    case 250000:
        return 5;
    case 500000:
        return 6;
    default:
        return -1;
    }
}

struct dvi_filter {
    uint8_t number = 0;
    bool ext29 = false;
    uint8_t kind = DVI_FILTER_PASS;
    bool enabled = true;
    uint32_t id = 0;
    uint32_t mask = 0;
    uint32_t flow = 0;
};

inline void put_u32(uint8_t* p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v >> 24);
    p[1] = static_cast<uint8_t>(v >> 16);
    p[2] = static_cast<uint8_t>(v >> 8);
    p[3] = static_cast<uint8_t>(v);
}

inline uint32_t get_u32(const uint8_t* p)
{
    return (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) |
           (uint32_t{p[2]} << 8) | uint32_t{p[3]};
}

inline size_t dvi_filter_command(const dvi_filter& f, uint8_t* out, size_t cap)
{
    uint8_t body[18];
    body[0] = DVI_SUB_FILTER;
    body[1] = f.number;
    body[2] = f.ext29 ? 1 : 0;
    body[3] = f.kind;
    body[4] = f.enabled ? 1 : 0;
    put_u32(body + 5, f.id);
    put_u32(body + 9, f.mask);
    put_u32(body + 13, f.flow);
    return dvi_command(DVI_CAN, body, 17, out, cap);
}

inline size_t dvi_write_frame(uint32_t id, const uint8_t* data, size_t n,
                              uint8_t* out, size_t cap)
{
    const size_t body = 4 + n;
    if (body <= DVI_WRITE_MAX) {
        if (cap < body + 3) {
            return 0;
        }
        out[0] = DVI_WRITE;
        out[1] = static_cast<uint8_t>(body);
        put_u32(out + 2, id);
        if (n > 0) {
            memcpy(out + 6, data, n);
        }
        out[body + 2] = dvi_checksum(out, body + 2);
        return body + 3;
    }
    if (body > 0xFFFF || cap < body + 4) {
        return 0;
    }
    out[0] = DVI_WRITE_LONG;
    out[1] = static_cast<uint8_t>(body >> 8);
    out[2] = static_cast<uint8_t>(body);
    put_u32(out + 3, id);
    memcpy(out + 7, data, n);
    out[body + 3] = dvi_checksum(out, body + 3);
    return body + 4;
}

struct dvi_message {
    uint8_t cmd = 0;
    const uint8_t* body = nullptr;
    size_t len = 0;
};

inline bool dvi_frame_start(uint8_t b)
{
    switch (b) {
    case DVI_RX_EXTENDED:
    case DVI_RX:
    case DVI_RX_LONG:
    case DVI_WRITE + DVI_REPLY_ADD:
    case DVI_WRITE_LONG + DVI_REPLY_ADD:
    case DVI_REBOOT + DVI_REPLY_ADD:
    case DVI_INFO + DVI_REPLY_ADD:
    case DVI_GENERIC + DVI_REPLY_ADD:
    case DVI_NETWORK + DVI_REPLY_ADD:
    case DVI_CAN + DVI_REPLY_ADD:
    case DVI_ADC + DVI_REPLY_ADD:
    case DVI_ERROR:
        return true;
    default:
        return false;
    }
}

class dvi_reader
{
public:
    uint32_t skipped = 0;
    uint32_t bad = 0;

    void put(const uint8_t* data, size_t n)
    {
        idle_ms_ = n > 0 ? 0 : idle_ms_;
        for (size_t i = 0; i < n; ++i) {
            if (len_ == sizeof buf_) {
                drop(1);
                ++skipped;
            }
            buf_[len_++] = data[i];
        }
    }

    size_t room() const { return sizeof buf_ - len_; }

    bool take(dvi_message* out)
    {
        drop(used_);
        used_ = 0;
        while (len_ > 0) {
            if (!dvi_frame_start(buf_[0])) {
                drop(1);
                ++skipped;
                continue;
            }
            const uint8_t cmd = buf_[0];
            const size_t lb = (cmd == DVI_RX_LONG) ? 2 : 1;
            const bool head = len_ >= 1 + lb;
            const size_t body = !head     ? 0
                                : lb == 2 ? (size_t{buf_[1]} << 8) | buf_[2]
                                          : size_t{buf_[1]};
            const size_t total = 1 + lb + body + 1;
            if (total > DVI_READ_MAX) {
                drop(1);
                ++bad;
                continue;
            }
            if (!head || len_ < total) {
                if (idle_ms_ < DVI_STALL_MS) {
                    return false;
                }
                drop(1);
                ++bad;
                continue;
            }
            if (dvi_checksum(buf_, total - 1) != buf_[total - 1]) {
                drop(1);
                ++bad;
                continue;
            }
            out->cmd = cmd;
            out->body = buf_ + 1 + lb;
            out->len = body;
            used_ = total;
            return true;
        }
        return false;
    }

    void idle(uint32_t ms)
    {
        idle_ms_ = idle_ms_ > DVI_STALL_MS ? idle_ms_ : idle_ms_ + ms;
    }

    void clear()
    {
        len_ = 0;
        used_ = 0;
        idle_ms_ = 0;
    }

private:
    void drop(size_t n)
    {
        if (n == 0) {
            return;
        }
        len_ -= n;
        memmove(buf_, buf_ + n, len_);
    }

    uint8_t buf_[DVI_READ_MAX + DVI_RX_CHUNK] = {};
    size_t len_ = 0;
    size_t used_ = 0;
    uint32_t idle_ms_ = 0;
};

struct dvi_can_frame {
    uint32_t id = 0;
    bool ext29 = false;
    uint8_t len = 0;
    uint8_t data[8] = {};
};

inline bool dvi_can_read(const dvi_message& m, dvi_can_frame* out)
{
    if ((m.cmd != DVI_RX && m.cmd != DVI_RX_LONG) || m.len < 4 ||
        m.len - 4 > sizeof out->data) {
        return false;
    }
    out->id = get_u32(m.body);
    out->ext29 = out->id > 0x7FF;
    out->len = static_cast<uint8_t>(m.len - 4);
    memcpy(out->data, m.body + 4, out->len);
    return true;
}

enum class dvi_answer { none, echo, error };

inline dvi_answer dvi_answers(const dvi_message& m, uint8_t cmd, uint8_t* code)
{
    if (m.cmd == static_cast<uint8_t>(cmd + DVI_REPLY_ADD)) {
        return dvi_answer::echo;
    }
    if (m.cmd == DVI_ERROR && m.len == 2 && m.body[0] == cmd) {
        *code = m.body[1];
        return dvi_answer::error;
    }
    return dvi_answer::none;
}

}

#endif
