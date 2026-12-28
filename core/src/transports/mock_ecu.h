// File/layer: core/src/transports/mock_ecu.h | internal, C++17, Qt-free, header-only
// Testing: UNIT: CoreTest (test_core)
//
// The simulated car's engine ECU (mock://, ADR-0037) for the diagnostics
// list: the request engine asks it as it asks a real ECU, and it answers
// from the tables below, the same codes, monitors and freeze frame as
// the tests' fake ECU (tests/fakes/fake_ecu.h) before a clear and after one,
// so the app and havne-cli show what the fakes do with no adapter. A
// clear (ADR-0038) reads its engine speed from the drive cycle, which
// starts each loop with the engine stopped. Its rx and tx IDs are the
// obd2 engine ECU's.

#ifndef ECUIO_MOCK_ECU_H
#define ECUIO_MOCK_ECU_H

#include "ecuio/signals.h"
#include "mock_drive_cycle.h"
#include "mock_monitors.h"
#include "request/request_engine.h"

#include <cstdint>
#include <cstring>

constexpr uint32_t ECUIO_MOCK_ECU_RX_ID = 0x7E8u;
constexpr uint32_t ECUIO_MOCK_ECU_TX_ID = 0x7E0u;

/* A request and its positive reply, service byte on */
struct ecuio_mock_answer {
    uint8_t request[3];
    uint8_t request_len;
    uint8_t reply[8];
    uint8_t reply_len;
};

/* Readiness: the MIL on, 3 codes; misfire, fuel system and components;
 * catalyst, evaporative system, oxygen sensor, its heater and EGR/VVT,
 * all complete, and all enabled and complete this drive cycle (PID 41). The lists: P0301 P0420 U0100 stored, P0171 C0035 B1001
 * pending, P0420 permanent. The freeze frame P0301 stored: PIDs 02 04
 * 05 0C 0D, at 70 % load, 90 degC, 3000 rpm and 80 km/h. */
constexpr ecuio_mock_answer ECUIO_MOCK_ANSWERS[] = {
    {{0x01, 0x01}, 2, {0x41, 0x01, 0x83, 0x07, 0xE5, 0x00}, 6},
    {{0x01, 0x41}, 2, {0x41, 0x41, 0x00, 0x07, 0xE5, 0x00}, 6},
    {{0x03}, 1, {0x43, 0x03, 0x03, 0x01, 0x04, 0x20, 0xC1, 0x00}, 8},
    {{0x07}, 1, {0x47, 0x03, 0x01, 0x71, 0x40, 0x35, 0x90, 0x01}, 8},
    {{0x0A}, 1, {0x4A, 0x01, 0x04, 0x20}, 4},
    {{0x02, 0x00, 0x00}, 3, {0x42, 0x00, 0x00, 0x58, 0x18, 0x00, 0x00}, 7},
    {{0x02, 0x02, 0x00}, 3, {0x42, 0x02, 0x00, 0x03, 0x01}, 5},
    {{0x02, 0x04, 0x00}, 3, {0x42, 0x04, 0x00, 0xB3}, 4},
    {{0x02, 0x05, 0x00}, 3, {0x42, 0x05, 0x00, 0x82}, 4},
    {{0x02, 0x0C, 0x00}, 3, {0x42, 0x0C, 0x00, 0x2E, 0xE0}, 5},
    {{0x02, 0x0D, 0x00}, 3, {0x42, 0x0D, 0x00, 0x50}, 4},
};

/* After Service 04, as the fake answers then: the MIL off, no codes;
 * B's monitors complete, C's incomplete (byte D = C), for the drive
 * cycle too (PID 41); no stored or
 * pending codes; P0420 still permanent; the freeze frame gone (02 00
 * 00 lists PID 02 alone, and it reads 00 00) */
constexpr ecuio_mock_answer ECUIO_MOCK_CLEARED_ANSWERS[] = {
    {{0x01, 0x01}, 2, {0x41, 0x01, 0x00, 0x07, 0xE5, 0xE5}, 6},
    {{0x01, 0x41}, 2, {0x41, 0x41, 0x00, 0x07, 0xE5, 0xE5}, 6},
    {{0x03}, 1, {0x43, 0x00}, 2},
    {{0x07}, 1, {0x47, 0x00}, 2},
    {{0x0A}, 1, {0x4A, 0x01, 0x04, 0x20}, 4},
    {{0x02, 0x00, 0x00}, 3, {0x42, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00}, 7},
    {{0x02, 0x02, 0x00}, 3, {0x42, 0x02, 0x00, 0x00, 0x00}, 5},
};

/* The engine ECU's own codes (19 02), as the fakes' (tests/fakes/fake_ecu.h):
 * P0301-00 is also a J1979 stored code */
struct ecuio_mock_code {
    uint32_t code;
    uint8_t status;
};
constexpr ecuio_mock_code ECUIO_MOCK_CODES[] = {
    {0x012800, 0x20}, {0xD12345, 0x24}, {0x9A011C, 0x89},
    {0x030100, 0x08}, {0x056311, 0x50},
};
constexpr uint8_t ECUIO_MOCK_REPLY_MAX =
    3 + 4 * (sizeof ECUIO_MOCK_CODES / sizeof ECUIO_MOCK_CODES[0]);

inline uint8_t ecuio_mock_ecu_codes(const ecuio_request& q, uint32_t gone,
                                    uint8_t* out)
{
    uint8_t n = 0;
    out[n++] = 0x59;
    out[n++] = q.bytes[1];
    out[n++] = 0xFF;
    uint8_t held = 0;
    for (uint32_t i = 0; i < sizeof ECUIO_MOCK_CODES / sizeof *ECUIO_MOCK_CODES;
         ++i) {
        const ecuio_mock_code& c = ECUIO_MOCK_CODES[i];
        if ((c.status & q.bytes[2]) == 0 || ((gone >> i) & 1u) != 0) {
            continue;
        }
        ++held;
        if (q.bytes[1] == 0x02) {
            out[n++] = static_cast<uint8_t>(c.code >> 16);
            out[n++] = static_cast<uint8_t>(c.code >> 8);
            out[n++] = static_cast<uint8_t>(c.code);
            out[n++] = c.status;
        }
    }
    if (q.bytes[1] == 0x01) {
        out[n++] = 0x00;
        out[n++] = 0x00;
        out[n++] = held;
    }
    return n;
}

/* The simulated ECU's state: the car whose engine speed PID 0C reads
 * (the transport's drive cycle, on the thread that steps it), and
 * whether a 04 has cleared it. One per session, so a new connect starts
 * uncleared. */
struct ecuio_mock_ecu {
    const ecuio_mock::DriveCycle* engine = nullptr;
    bool cleared = false;
    uint32_t codes_gone = 0; /* bit i: ECUIO_MOCK_CODES[i], taken by a 14 */
};

/* a group other than FF FF FF must be one code's */
inline uint8_t ecuio_mock_ecu_clear_codes(ecuio_mock_ecu* ecu,
                                          const ecuio_request& q, uint8_t* out)
{
    if (q.len != ECUIO_CLEAR_UDS_LEN) {
        out[0] = 0x7F;
        out[1] = ECUIO_CLEAR_UDS_SERVICE;
        out[2] = 0x13;
        return 3;
    }
    const uint32_t group =
        (uint32_t{q.bytes[1]} << 16) | (uint32_t{q.bytes[2]} << 8) | q.bytes[3];
    uint32_t gone = 0;
    for (uint32_t i = 0; i < sizeof ECUIO_MOCK_CODES / sizeof *ECUIO_MOCK_CODES;
         ++i) {
        if (group == ECUIO_MODULE_CLEAR_ALL ||
            ECUIO_MOCK_CODES[i].code == group) {
            gone |= 1u << i;
        }
    }
    if (gone == 0) {
        out[0] = 0x7F;
        out[1] = ECUIO_CLEAR_UDS_SERVICE;
        out[2] = 0x31;
        return 3;
    }
    ecu->codes_gone |= gone;
    ecu->cleared = ecu->cleared || group == ECUIO_MODULE_CLEAR_ALL;
    out[0] = 0x54;
    return 1;
}

/* The diagnostics list's reply to q into out (ECUIO_MOCK_REPLY_MAX), its
 * length, or
 * 0: a request it lacks goes unanswered, as a silent ECU's would. 01 0C
 * reads the engine speed and 01 0D the vehicle speed (unanswered with no
 * engine to read); 04 clears and answers 44, the engine running or not,
 * as some ECUs do. The supported-PID walk asks the simulated ECU of
 * mock_pids.h instead. */
inline uint8_t ecuio_mock_ecu_reply(ecuio_mock_ecu* ecu, const ecuio_request& q,
                                    uint8_t* out)
{
    if (q.len == 2 && q.bytes[0] == ECUIO_CLEAR_SPEED_REQUEST[0] &&
        q.bytes[1] == ECUIO_CLEAR_SPEED_REQUEST[1]) {
        if (ecu->engine == nullptr) {
            return 0;
        }
        const uint16_t raw = ecuio_mock::clamp_u16(ecu->engine->rpm * 4.0f);
        out[0] = 0x41;
        out[1] = 0x0C;
        out[2] = static_cast<uint8_t>(raw >> 8);
        out[3] = static_cast<uint8_t>(raw);
        return 4;
    }
    if (q.len == 2 && q.bytes[0] == ECUIO_CLEAR_VEHICLE_SPEED_REQUEST[0] &&
        q.bytes[1] == ECUIO_CLEAR_VEHICLE_SPEED_REQUEST[1]) {
        if (ecu->engine == nullptr) {
            return 0;
        }
        const float kmh = ecu->engine->speed_kmh;
        out[0] = 0x41;
        out[1] = 0x0D;
        out[2] = static_cast<uint8_t>(kmh <= 0.0f     ? 0
                                      : kmh >= 255.0f ? 255
                                                      : kmh + 0.5f);
        return 3;
    }
    if (q.len == 3 &&
        ecuio_engine_codes_request_allowed(q.bytes[0], q.bytes[1])) {
        return ecuio_mock_ecu_codes(q, ecu->codes_gone, out);
    }
    if (q.len > 0 && q.bytes[0] == ECUIO_CLEAR_UDS_SERVICE) {
        return ecuio_mock_ecu_clear_codes(ecu, q, out);
    }
    if (q.len == 1 && q.bytes[0] == ECUIO_CLEAR_SERVICE) {
        ecu->cleared = true;
        out[0] = 0x44;
        return 1;
    }
    const auto find = [&](const auto& table) -> uint8_t {
        for (const ecuio_mock_answer& a : table) {
            if (a.request_len == q.len &&
                std::memcmp(a.request, q.bytes, q.len) == 0) {
                std::memcpy(out, a.reply, a.reply_len);
                return a.reply_len;
            }
        }
        return 0;
    };
    return ecu->cleared ? find(ECUIO_MOCK_CLEARED_ANSWERS)
                        : find(ECUIO_MOCK_ANSWERS);
}

struct ecuio_mock_did {
    uint16_t did;
    uint8_t record[4];
    uint8_t len;
};
constexpr ecuio_mock_did ECUIO_MOCK_DIDS[] = {
    {0xF186, {0x01}, 1},
    {0xF195, {0x4D, 0x31, 0x2E, 0x30}, 4},
    {0xF18A, {0x48, 0x56}, 2},
};
constexpr uint16_t ECUIO_MOCK_DID_SECURED = 0x0123;
constexpr uint16_t ECUIO_MOCK_DID_CONDITIONS = 0x0456;
constexpr uint32_t ECUIO_MOCK_DID_READ_MAX = 6;
constexpr uint32_t ECUIO_MOCK_DID_REPLY_MAX = 1 + ECUIO_MOCK_DID_READ_MAX * 6;

inline uint32_t ecuio_mock_did_reply(const uint8_t* q, uint32_t len,
                                     uint8_t* out)
{
    const auto refuse = [out](uint8_t nrc) {
        out[0] = 0x7F;
        out[1] = 0x22;
        out[2] = nrc;
        return 3u;
    };
    if (len < 3 || (len & 1u) == 0 || (len - 1) / 2 > ECUIO_MOCK_DID_READ_MAX) {
        return refuse(0x13);
    }
    uint32_t n = 0;
    out[n++] = 0x62;
    for (uint32_t i = 1; i + 1 < len; i += 2) {
        const uint16_t did =
            static_cast<uint16_t>((uint32_t{q[i]} << 8u) | q[i + 1]);
        if (did == ECUIO_MOCK_DID_SECURED) {
            return refuse(0x33);
        }
        if (did == ECUIO_MOCK_DID_CONDITIONS) {
            return refuse(0x22);
        }
        for (const ecuio_mock_did& d : ECUIO_MOCK_DIDS) {
            if (d.did == did) {
                out[n++] = q[i];
                out[n++] = q[i + 1];
                std::memcpy(out + n, d.record, d.len);
                n += d.len;
            }
        }
    }
    return n == 1 ? refuse(0x31) : n;
}

inline uint32_t ecuio_mock_raw_reply(const uint8_t* q, uint32_t len,
                                     uint8_t* out)
{
    const uint8_t sub = len > 1 ? q[1] : uint8_t{0};
    if (q[0] == 0x22) {
        return ecuio_mock_did_reply(q, len, out);
    }
    const uint8_t timing[6] = {0x50, sub, 0x00, 0x19, 0x01, 0x2C};
    if (len == 2 && q[0] == 0x10 && (sub == 0x01 || sub == 0x03)) {
        std::memcpy(out, timing, sizeof timing);
        return sizeof timing;
    }
    if (len == 2 && q[0] == 0x3E) {
        out[0] = 0x7E;
        out[1] = 0x00;
        return sub == 0x00 ? 2u : 0u;
    }
    if (len == 3 && q[0] == 0x19 && sub == 0x02) {
        out[0] = 0x59;
        out[1] = 0x02;
        out[2] = 0xFF;
        return 3;
    }
    out[0] = 0x7F;
    out[1] = q[0];
    out[2] = q[0] == 0x24 ? 0x31 : 0x11;
    return 3;
}

struct ecuio_mock_no_reply {
    void operator()(const uint8_t*, uint32_t) const {}
};

/* Runs channel 0's diagnostics list, and a clear it has started, to
 * their end against the ECU, on the engine's own clock (*now_us, which
 * only moves forward), with nothing else asked; channel 0, the one ECU,
 * is the engine module a clear judges by. No sleep: the engine's gaps
 * and waits pass on the clock alone. */
template <typename OnReply = ecuio_mock_no_reply>
inline void ecuio_mock_ecu_read(ecuio_request_engine* e, ecuio_mock_ecu* ecu,
                                int64_t* now_us, OnReply on_reply = {})
{
    e->rpm_module = 0;
    const ecuio_engine_channel& ch = e->chans[0];
    for (int step = 0; step < 256; ++step) {
        if (ch.diag_pending == 0 && !ch.diagnosing &&
            !ecuio_engine_clear_on(ch) && !ecuio_engine_codes_asks(ch) &&
            !ch.talk.offered && !ch.talk.out &&
            ch.outstanding == ECUIO_ENGINE_NONE) {
            return;
        }
        const int32_t r = ecuio_engine_due(e, 0, *now_us);
        if (r == ECUIO_ENGINE_NONE) {
            if (ecuio_engine_expire(e, 0, *now_us)) {
                continue;
            }
            *now_us += ECUIO_ENGINE_GAP_US;
            continue;
        }
        uint8_t reply[ECUIO_MOCK_REPLY_MAX > ECUIO_MOCK_DID_REPLY_MAX
                          ? ECUIO_MOCK_REPLY_MAX
                          : ECUIO_MOCK_DID_REPLY_MAX];
        const bool talk = r == ECUIO_ENGINE_ONCE && ch.talk.out;
        const bool monitors = talk && ch.talk.pdu[0] == 0x06;
        const bool raw = talk && ch.talk.kind == ecuio_talk_kind::raw;
        const uint32_t n =
            raw ? ecuio_mock_raw_reply(ch.talk.pdu, ch.talk.len, reply)
            : monitors ? ecuio_mock_monitor_reply(ch.talk.pdu, ch.talk.len, reply)
            : talk ? ecuio_mock_did_reply(ch.talk.pdu, ch.talk.len, reply)
                   : ecuio_mock_ecu_reply(ecu, ecuio_engine_request_of(e, 0, r),
                                          reply);
        ecuio_engine_sent(e, 0, r, true, *now_us);
        if (n > 0) {
            const uint32_t held = n < sizeof reply ? n : sizeof reply;
            (void)ecuio_engine_on_frame(
                e, 0, reply, static_cast<uint16_t>(held), *now_us, nullptr);
            on_reply(reply, held);
        } else {
            *now_us += ECUIO_ENGINE_WAIT_US;
        }
    }
}

#endif /* ECUIO_MOCK_ECU_H */
