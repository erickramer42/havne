#ifndef ECUIO_ELM327_LEGACY_H
#define ECUIO_ELM327_LEGACY_H

#include "elm327_protocol.h"
#include "hex.h"
#include "request/request_engine_state.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

constexpr char ELM327_PROTOCOL_AUTO = '0';
constexpr char ELM327_PROTOCOL_J1850PWM = '1';
constexpr char ELM327_PROTOCOL_J1850VPW = '2';
constexpr char ELM327_PROTOCOL_ISO9141 = '3';
constexpr char ELM327_PROTOCOL_KWP_5BAUD = '4';
constexpr char ELM327_PROTOCOL_KWP_FAST = '5';

constexpr uint32_t ELM327_PT_J1850VPW = 1;
constexpr uint32_t ELM327_PT_J1850PWM = 2;
constexpr uint32_t ELM327_PT_ISO9141 = 3;
constexpr uint32_t ELM327_PT_ISO14230 = 4;

constexpr uint8_t ELM327_LEGACY_ENGINE = 0x10;
constexpr uint32_t ELM327_CAN_FIRST_REPLY = 0x7E8;
constexpr uint32_t ELM327_CAN_LAST_REPLY = 0x7EF;
constexpr int64_t ELM327_LEGACY_GAP_US = 100000;
constexpr size_t ELM327_LEGACY_DATA_MAX = 64;

struct elm327_protocol_name {
    const char* name;
    char protocol;
};

constexpr elm327_protocol_name ELM327_PROTOCOL_NAMES[] = {
    {"can", 0},
    {"auto", ELM327_PROTOCOL_AUTO},
    {"j1850pwm", ELM327_PROTOCOL_J1850PWM},
    {"j1850vpw", ELM327_PROTOCOL_J1850VPW},
    {"iso9141", ELM327_PROTOCOL_ISO9141},
    {"kwp5baud", ELM327_PROTOCOL_KWP_5BAUD},
    {"kwpfast", ELM327_PROTOCOL_KWP_FAST},
};

inline bool elm327_protocol_named(const char* s, size_t n, char* out)
{
    for (const elm327_protocol_name& p : ELM327_PROTOCOL_NAMES) {
        if (strlen(p.name) == n && memcmp(p.name, s, n) == 0) {
            *out = p.protocol;
            return true;
        }
    }
    return false;
}

inline bool elm327_is_legacy(char protocol)
{
    return protocol >= ELM327_PROTOCOL_J1850PWM &&
           protocol <= ELM327_PROTOCOL_KWP_FAST;
}

inline bool elm327_is_kwp(char protocol)
{
    return protocol == ELM327_PROTOCOL_KWP_5BAUD ||
           protocol == ELM327_PROTOCOL_KWP_FAST;
}

inline bool elm327_is_j1850(char protocol)
{
    return protocol == ELM327_PROTOCOL_J1850PWM ||
           protocol == ELM327_PROTOCOL_J1850VPW;
}

inline uint32_t elm327_legacy_header(char protocol)
{
    if (protocol == ELM327_PROTOCOL_J1850PWM) {
        return 0x616AF1u;
    }
    return elm327_is_kwp(protocol) ? 0xC133F1u : 0x686AF1u;
}

inline uint32_t elm327_legacy_reply_id(uint8_t source)
{
    const uint32_t k = uint32_t{source} - ELM327_LEGACY_ENGINE;
    return k <= ELM327_CAN_LAST_REPLY - ELM327_CAN_FIRST_REPLY
               ? ELM327_CAN_FIRST_REPLY + k
               : uint32_t{source};
}

inline uint32_t elm327_legacy_tx_header(char protocol, uint32_t tx)
{
    return tx <= 0x7FFu ? elm327_legacy_header(protocol) : tx;
}

inline size_t elm327_format_legacy_header(char protocol, uint32_t tx,
                                          char out[2][24])
{
    const uint32_t h = elm327_legacy_tx_header(protocol, tx);
    memcpy(out[0], "ATSH", 4);
    size_t k = 4;
    for (size_t d = 6; d > 0; --d) {
        out[0][k++] = ecuio_hex::digit(h >> (4 * (d - 1)));
    }
    out[0][k++] = '\r';
    out[0][k] = '\0';
    return 1;
}

inline uint32_t elm327_legacy_pt(char protocol)
{
    switch (protocol) {
    case ELM327_PROTOCOL_J1850PWM:
        return ELM327_PT_J1850PWM;
    case ELM327_PROTOCOL_J1850VPW:
        return ELM327_PT_J1850VPW;
    case ELM327_PROTOCOL_ISO9141:
        return ELM327_PT_ISO9141;
    default:
        return ELM327_PT_ISO14230;
    }
}

inline uint32_t elm327_legacy_bit_rate(char protocol)
{
    return protocol == ELM327_PROTOCOL_J1850PWM ? 41600u : 10400u;
}

inline char elm327_dpn_protocol(const char* s, size_t n)
{
    char norm[ELM327_LINE_MAX + 1];
    const size_t k =
        elm327_normalize(s, n < ELM327_LINE_MAX ? n : ELM327_LINE_MAX, norm);
    const char* p = norm;
    size_t left = k;
    if (left == 2 && p[0] == 'A') {
        ++p;
        --left;
    }
    if (left != 1 || ecuio_hex::value(p[0]) < 1) {
        return 0;
    }
    return p[0];
}

inline uint8_t elm327_j1850_crc(const uint8_t* b, size_t n)
{
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < n; ++i) {
        crc ^= b[i];
        for (int k = 0; k < 8; ++k) {
            crc = static_cast<uint8_t>((crc & 0x80u) != 0 ? (crc << 1) ^ 0x1Du
                                                          : crc << 1);
        }
    }
    return static_cast<uint8_t>(~crc);
}

inline uint8_t elm327_sum_check(const uint8_t* b, size_t n)
{
    uint32_t sum = 0;
    for (size_t i = 0; i < n; ++i) {
        sum += b[i];
    }
    return static_cast<uint8_t>(sum);
}

inline uint8_t elm327_legacy_check(char protocol, const uint8_t* b, size_t n)
{
    return elm327_is_j1850(protocol) ? elm327_j1850_crc(b, n)
                                     : elm327_sum_check(b, n);
}

struct elm327_legacy_line {
    uint8_t source = 0;
    uint8_t target = 0;
    uint8_t len = 0;
    uint8_t data[ELM327_LEGACY_DATA_MAX] = {};
};

inline bool elm327_parse_legacy(const char* norm, size_t n, char protocol,
                                elm327_legacy_line* out)
{
    if (n % 2 != 0 || n / 2 < 5 || n / 2 > ELM327_LEGACY_DATA_MAX + 5) {
        return false;
    }
    uint8_t b[ELM327_LEGACY_DATA_MAX + 5];
    const size_t bytes = n / 2;
    for (size_t i = 0; i < bytes; ++i) {
        const int hi = ecuio_hex::value(norm[2 * i]);
        const int lo = ecuio_hex::value(norm[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        b[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    if (elm327_legacy_check(protocol, b, bytes - 1) != b[bytes - 1]) {
        return false;
    }
    size_t head = 3;
    size_t data_len = bytes - 4;
    if (elm327_is_kwp(protocol)) {
        const size_t stated = b[0] & 0x3Fu;
        if (stated == 0) {
            head = 4;
            data_len = bytes - 5;
            if (data_len != b[3]) {
                return false;
            }
        } else if (stated != data_len) {
            return false;
        }
    }
    if (data_len == 0 || data_len > ELM327_LEGACY_DATA_MAX) {
        return false;
    }
    elm327_legacy_line l;
    l.target = b[1];
    l.source = b[2];
    l.len = static_cast<uint8_t>(data_len);
    memcpy(l.data, b + head, data_len);
    *out = l;
    return true;
}

inline elm327_line elm327_classify_legacy(const char* line, size_t n,
                                          bool overflow, char protocol,
                                          elm327_legacy_line* out)
{
    const elm327_line kind = elm327_classify(line, n, overflow, false, nullptr);
    if (kind == elm327_line::text) {
        char norm[ELM327_LINE_MAX + 1];
        const size_t k = elm327_normalize(
            line, n < ELM327_LINE_MAX ? n : ELM327_LINE_MAX, norm);
        if (k >= 7 && strncmp(norm, "BUSINIT", 7) == 0 &&
            strstr(norm, "ERROR") != nullptr) {
            return elm327_line::no_bus;
        }
        return kind;
    }
    if (kind != elm327_line::frame && kind != elm327_line::malformed) {
        return kind;
    }
    if (overflow) {
        return elm327_line::malformed;
    }
    char norm[ELM327_LINE_MAX + 1];
    const size_t k = elm327_normalize(line, n, norm);
    elm327_legacy_line l;
    if (!elm327_parse_legacy(norm, k, protocol, &l)) {
        return elm327_line::malformed;
    }
    if (out != nullptr) {
        *out = l;
    }
    return elm327_line::frame;
}

inline bool elm327_legacy_reads(const char* cmd)
{
    const int hi = ecuio_hex::value(cmd[0]);
    const int lo = hi < 0 ? -1 : ecuio_hex::value(cmd[1]);
    if (lo < 0) {
        return false;
    }
    switch ((hi << 4) | lo) {
    case 0x01:
    case 0x02:
    case 0x03:
    case 0x05:
    case 0x06:
    case 0x07:
    case 0x09:
    case 0x0A:
    case 0x22:
        return true;
    default:
        return false;
    }
}

inline bool elm327_legacy_sends(const ecuio_request_engine* e, uint32_t c,
                                int32_t r, const char* cmd)
{
    if (elm327_legacy_reads(cmd)) {
        return true;
    }
    return strcmp(cmd, "04\r") == 0 && ecuio_engine_clear_four_out(e, c, r);
}

constexpr uint8_t ELM327_LEGACY_MONITORS = 0x46;
constexpr uint8_t ELM327_LEGACY_TEST_LINE = 7;
constexpr uint8_t ELM327_LEGACY_LIST_LINE = 6;
constexpr uint8_t ELM327_LEGACY_TEST_BYTES = 5;
constexpr uint8_t ELM327_LEGACY_BITMAP_BYTES = 4;

inline bool elm327_legacy_listing(uint8_t test_id)
{
    return (test_id & 0x1Fu) == 0;
}

inline bool elm327_legacy_joins(const uint8_t* d, size_t n)
{
    if (n < 1) {
        return false;
    }
    if (d[0] == 0x43 || d[0] == 0x47 || d[0] == 0x4A) {
        return true;
    }
    if (d[0] == ELM327_LEGACY_MONITORS) {
        return n >= 2;
    }
    return d[0] == 0x49 && n >= 3 &&
           (d[1] == 0x02 || d[1] == 0x04 || d[1] == 0x06 || d[1] == 0x0A);
}

constexpr uint8_t ELM327_LEGACY_JOIN_SLOTS = 8;
constexpr uint8_t ELM327_LEGACY_ITEM_BYTES = 4;
constexpr uint8_t ELM327_LEGACY_ITEMS_MAX = 16;

struct elm327_legacy_join {
    struct slot {
        bool active = false;
        uint8_t source = 0;
        uint8_t sid = 0;
        uint8_t pid = 0;
        uint8_t lines = 0;
        uint8_t top = 0;
        uint8_t dropped = 0;
        uint16_t have = 0;
        uint8_t data[ELM327_LEGACY_ITEMS_MAX * ELM327_LEGACY_ITEM_BYTES] = {};
    };
    slot slots[ELM327_LEGACY_JOIN_SLOTS];
};

inline elm327_legacy_join::slot* elm327_join_slot(elm327_legacy_join& j,
                                                  uint8_t source, uint8_t sid,
                                                  uint8_t pid)
{
    elm327_legacy_join::slot* free_slot = nullptr;
    for (elm327_legacy_join::slot& s : j.slots) {
        if (s.active && s.source == source && s.sid == sid && s.pid == pid) {
            return &s;
        }
        if (!s.active && free_slot == nullptr) {
            free_slot = &s;
        }
    }
    if (free_slot != nullptr) {
        *free_slot = elm327_legacy_join::slot{};
        free_slot->active = true;
        free_slot->source = source;
        free_slot->sid = sid;
        free_slot->pid = pid;
    }
    return free_slot;
}

inline void elm327_join_monitor(elm327_legacy_join::slot& s,
                                const elm327_legacy_line& l)
{
    const bool listing = elm327_legacy_listing(l.data[1]);
    const uint8_t want =
        listing ? ELM327_LEGACY_BITMAP_BYTES : ELM327_LEGACY_TEST_BYTES;
    const bool fits = listing ? (l.len == ELM327_LEGACY_LIST_LINE ||
                                 l.len == ELM327_LEGACY_TEST_LINE) &&
                                    s.have == 0
                              : l.len == ELM327_LEGACY_TEST_LINE;
    if (!fits || s.have + want > sizeof(s.data)) {
        if (s.dropped < 0xFF) {
            ++s.dropped;
        }
        return;
    }
    memcpy(s.data + s.have, l.data + (l.len - want), want);
    s.have = static_cast<uint16_t>(s.have + want);
}

inline bool elm327_join_take(elm327_legacy_join& j, const elm327_legacy_line& l)
{
    const uint8_t sid = l.data[0];
    const bool info = sid == 0x49;
    const bool keyed = info || sid == ELM327_LEGACY_MONITORS;
    elm327_legacy_join::slot* s =
        elm327_join_slot(j, l.source, sid, keyed ? l.data[1] : 0);
    if (s == nullptr) {
        return false;
    }
    ++s->lines;
    if (sid == ELM327_LEGACY_MONITORS) {
        elm327_join_monitor(*s, l);
        return true;
    }
    if (info) {
        const uint8_t seq = l.data[2];
        if (seq == 0 || seq > ELM327_LEGACY_ITEMS_MAX || l.len < 4) {
            return true;
        }
        const size_t at = size_t{seq - 1u} * ELM327_LEGACY_ITEM_BYTES;
        const size_t take = (l.len - 3u < ELM327_LEGACY_ITEM_BYTES)
                                ? l.len - 3u
                                : ELM327_LEGACY_ITEM_BYTES;
        memcpy(s->data + at, l.data + 3, take);
        s->top = seq > s->top ? seq : s->top;
        s->have =
            static_cast<uint16_t>(size_t{s->top} * ELM327_LEGACY_ITEM_BYTES);
        return true;
    }
    for (size_t i = 1; i + 1 < l.len; i += 2) {
        if ((l.data[i] | l.data[i + 1]) == 0 ||
            s->have + 2u > sizeof(s->data)) {
            continue;
        }
        s->data[s->have++] = l.data[i];
        s->data[s->have++] = l.data[i + 1];
    }
    return true;
}

inline uint8_t elm327_join_count(const elm327_legacy_join::slot& s)
{
    if (s.sid != 0x49) {
        return static_cast<uint8_t>(s.have / 2);
    }
    if (s.pid == 0x04) {
        return static_cast<uint8_t>((s.top + 3) / 4);
    }
    return s.pid == 0x06 ? s.top : uint8_t{1};
}

template <typename OnMessage>
void elm327_join_flush(elm327_legacy_join& j, OnMessage&& on_message)
{
    for (elm327_legacy_join::slot& s : j.slots) {
        if (!s.active) {
            continue;
        }
        uint8_t m[3 + sizeof(s.data)];
        size_t n = 0;
        m[n++] = s.sid;
        if (s.sid == 0x49 || s.sid == ELM327_LEGACY_MONITORS) {
            m[n++] = s.pid;
        }
        m[n++] = s.sid == ELM327_LEGACY_MONITORS ? s.dropped
                                                 : elm327_join_count(s);
        memcpy(m + n, s.data, s.have);
        n += s.have;
        s.active = false;
        on_message(s.source, m, n);
    }
}

#endif
