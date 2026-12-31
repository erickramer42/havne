// File/layer: core/src/sim/sim_dids.h | internal, C++17, Qt-free, header-only;
//             no platform headers
// Testing: UNIT: SimDidsTest (test_obd2); HARNESS: SimBusTest (test_vcan)
//
// The simulated ECU's Service 22 answers from a signal set (ADR-0046):
// each def keyed 62 <DID> at offset 0
// is a field of that DID's reply on the module whose reply ID is its
// message_id, written from a physical value by inverting the def's
// decode: raw = (value - offset) / scale, rounded, in the def's width,
// signedness, byte order, start byte and bit offset. A text def's field
// holds its name. Every def answered from one DID's request shares one
// reply, as an ECU's record of several fields does. Pure: the caller
// keeps the values and the bus.

#ifndef ECUIO_SIM_DIDS_H
#define ECUIO_SIM_DIDS_H

#include "ecuio/signals.h"
#include "signal/field_end.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

/* Whether d is a field of a Service 22 reply the simulated ECU answers:
 * keyed 62 <DID> at offset 0, its field past the key */
inline bool ecuio_sim_did_def(const ecuio_signal_def_t& d)
{
    return d.mux_offset == 0 && d.mux_length == 3 &&
           (d.mux_key >> 16) == 0x62u && d.start_byte >= 3;
}

/* A def's name's length, within its buffer */
inline uint32_t ecuio_sim_name_len(const ecuio_signal_def_t& d)
{
    uint32_t n = 0;
    while (n < sizeof d.name && d.name[n] != '\0') {
        ++n;
    }
    return n;
}

inline bool ecuio_sim_text_def(const ecuio_signal_def_t& d)
{
    return d.kind == ECUIO_VALUE_TEXT || d.kind == ECUIO_VALUE_HEX;
}

/* Where d's field ends in the reply: the byte after its last */
inline uint32_t ecuio_sim_field_end(const ecuio_signal_def_t& d)
{
    if (ecuio_sim_text_def(d)) {
        const uint32_t n =
            d.byte_length != 0 ? d.byte_length : ecuio_sim_name_len(d);
        return d.start_byte + n;
    }
    return ecuio_numeric_field_end(d);
}

/* The raw field that decodes to value through d: the nearest raw of the
 * def's width and signedness, or for a FLOAT the binary32 pattern.
 * False for a text def, a value that isn't finite, a zero scale off its
 * offset, or a raw outside the field */
inline bool ecuio_sim_raw_for(const ecuio_signal_def_t& d, double value,
                              uint64_t* raw)
{
    const bool wide = d.kind == ECUIO_VALUE_UINT || d.kind == ECUIO_VALUE_INT;
    if (ecuio_sim_text_def(d) || !std::isfinite(value) || d.bit_length == 0 ||
        d.bit_length > (wide ? 64u : 32u)) {
        return false;
    }
    if (d.scale == 0.0) {
        if (value != d.offset) {
            return false;
        }
        *raw = 0;
        return true;
    }
    const double x = (value - d.offset) / d.scale;
    if (!std::isfinite(x)) {
        return false;
    }
    if (d.kind == ECUIO_VALUE_FLOAT) {
        if (std::fabs(x) > 3.4028234663852886e38) {
            return false;
        }
        const float f = static_cast<float>(x);
        uint32_t pattern = 0;
        std::memcpy(&pattern, &f, sizeof f);
        *raw = pattern;
        return true;
    }
    const double r = std::nearbyint(x);
    const unsigned bits = d.bit_length;
    // trap: 2^64 - 1 rounds to 2^64 as a double and a cast of 2^64 or 2^63 has no defined result, so compare against the power
    if (d.kind == ECUIO_VALUE_INT) {
        const double top = std::ldexp(1.0, static_cast<int>(bits) - 1);
        if (r < -top || r >= top) {
            return false;
        }
        const uint64_t mask = bits == 64 ? ~0ull : ((1ull << bits) - 1);
        *raw = static_cast<uint64_t>(static_cast<int64_t>(r)) & mask;
        return true;
    }
    /* An enum is answered by its raw number (ADR-0051) */
    if (d.kind != ECUIO_VALUE_UINT && d.kind != ECUIO_VALUE_ENUM) {
        return false; /* a kind with no inverse here: unanswered */
    }
    if (r < 0.0 || r >= std::ldexp(1.0, static_cast<int>(bits))) {
        return false;
    }
    *raw = static_cast<uint64_t>(r);
    return true;
}

inline void ecuio_sim_put_run(const ecuio_signal_def_t& d, uint64_t raw,
                              uint8_t* reply)
{
    const uint32_t from = uint32_t{d.start_byte} * 8u + (7u - (d.bit_offset & 7u));
    for (uint32_t k = 0; k < d.bit_length; ++k) {
        const uint32_t at = from + k;
        const uint8_t bit = static_cast<uint8_t>(0x80u >> (at % 8u));
        if ((raw >> (d.bit_length - 1u - k)) & 1u) {
            reply[at / 8u] = static_cast<uint8_t>(reply[at / 8u] | bit);
        } else {
            reply[at / 8u] = static_cast<uint8_t>(reply[at / 8u] & ~bit);
        }
    }
}

/* Writes raw into d's field of reply (the whole reply, 62 at 0), which
 * holds at least ecuio_sim_field_end(d) bytes */
inline void ecuio_sim_put_field(const ecuio_signal_def_t& d, uint64_t raw,
                                uint8_t* reply)
{
    if (d.byte_order == ECUIO_BYTE_ORDER_BE) {
        const uint32_t n = d.bit_length / 8u;
        for (uint32_t i = 0; i < n; ++i) {
            reply[d.start_byte + i] =
                static_cast<uint8_t>(raw >> (8u * (n - 1u - i)));
        }
        return;
    }
    if (d.byte_order == ECUIO_BYTE_ORDER_BE_BITS) {
        ecuio_sim_put_run(d, raw, reply);
        return;
    }
    for (uint32_t k = 0; k < d.bit_length; ++k) {
        const uint32_t at = d.bit_offset + k;
        uint8_t& b = reply[d.start_byte + at / 8u];
        const uint8_t bit = static_cast<uint8_t>(1u << (at % 8u));
        if ((raw >> k) & 1u) {
            b = static_cast<uint8_t>(b | bit);
        } else {
            b = static_cast<uint8_t>(b & ~bit);
        }
    }
}

/* A text def's field: its name, padded with spaces to its byte_length */
inline void ecuio_sim_put_text(const ecuio_signal_def_t& d, uint8_t* reply)
{
    const uint32_t end = ecuio_sim_field_end(d);
    const uint32_t name = ecuio_sim_name_len(d);
    for (uint32_t i = d.start_byte; i < end; ++i) {
        const uint32_t k = i - d.start_byte;
        reply[i] = k < name ? static_cast<uint8_t>(d.name[k]) : ' ';
    }
}

/* The reply to req (len bytes, the service byte first) from a module
 * whose reply ID is rx, answering set's DIDs, into out (cap bytes); its
 * length, 0 for none. value(i) is def i's physical value. 22 <DID>: 62
 * <DID> and every field the set's defs on rx put there, 7F 22 31 for a
 * DID none of them reads; 7F 22 31 for any other 22 request (a DID list
 * is never asked); 7F <service> 11 for another service. A functional
 * request's refusals are unsaid. A field past cap is left out */
template <class Value>
uint32_t ecuio_sim_did_answer(const ecuio_signal_set_t& set, uint32_t rx,
                              const uint8_t* req, uint32_t len, bool functional,
                              Value value, uint8_t* out, uint32_t cap)
{
    if (len == 0 || cap < 3) {
        return 0;
    }
    uint32_t n = 0;
    if (req[0] == 0x22 && len == 3) {
        const uint32_t key =
            0x620000u | (static_cast<uint32_t>(req[1]) << 8) | req[2];
        for (uint32_t i = 0; i < set.count; ++i) {
            const ecuio_signal_def_t& d = set.defs[i];
            if (d.message_id != rx || !ecuio_sim_did_def(d) ||
                d.mux_key != key) {
                continue;
            }
            const uint32_t end = ecuio_sim_field_end(d);
            if (end > cap) {
                continue;
            }
            if (n == 0) {
                out[0] = 0x62;
                out[1] = req[1];
                out[2] = req[2];
                n = 3;
            }
            if (end > n) {
                std::memset(out + n, 0, end - n);
                n = end;
            }
            if (ecuio_sim_text_def(d)) {
                ecuio_sim_put_text(d, out);
                continue;
            }
            uint64_t raw = 0;
            if (!ecuio_sim_raw_for(d, value(i), &raw)) {
                raw = 0;
            }
            ecuio_sim_put_field(d, raw, out);
        }
    }
    if (n == 0) {
        out[0] = 0x7F;
        out[1] = req[0];
        out[2] = req[0] == 0x22 ? 0x31 : 0x11;
        n = 3;
    }
    if (functional && out[0] == 0x7F) {
        return 0;
    }
    return n;
}

/* The modules a set puts on the bus: the engine ECU's pair (0x7E0 to
 * 0x7E8) answers the set's DIDs on it when a channel names that pair or
 * the set declares none (a session's default channel); every other
 * channel is a module of its own */
struct ecuio_sim_module_plan {
    bool engine = false;
    uint32_t count = 0;
    uint32_t tx[ECUIO_MAX_CHANNELS] = {};
    uint32_t rx[ECUIO_MAX_CHANNELS] = {};
};

/* set's modules into *plan; false with why (a line) for a set the
 * simulated ECU can't stand in for: a 29-bit ID (it hears 11-bit
 * frames only), a channel on the functional ID, or one sharing an ID
 * with the engine ECU's pair but not the pair itself */
inline bool ecuio_sim_plan_modules(const ecuio_signal_set_t& set,
                                   ecuio_sim_module_plan* plan, char* why,
                                   size_t why_cap)
{
    *plan = ecuio_sim_module_plan{};
    if (set.channel_count == 0 || set.channels == nullptr) {
        plan->engine = true;
        return true;
    }
    for (uint32_t i = 0; i < set.channel_count; ++i) {
        const ecuio_channel_decl_t& c = set.channels[i];
        if (c.tx_id > 0x7FFu || c.rx_id > 0x7FFu) {
            std::snprintf(why, why_cap,
                          "the simulated ECU answers 11-bit modules only; "
                          "channel %u is 0x%X to 0x%X",
                          i, c.tx_id, c.rx_id);
            return false;
        }
        if (c.tx_id == 0x7DFu || c.rx_id == 0x7DFu) {
            std::snprintf(why, why_cap,
                          "channel %u uses the functional request ID, 0x7DF",
                          i);
            return false;
        }
        const bool tx_engine = c.tx_id == 0x7E0u, rx_engine = c.rx_id == 0x7E8u;
        if (tx_engine && rx_engine) {
            plan->engine = true;
            continue;
        }
        if (tx_engine || rx_engine || c.tx_id == 0x7E8u || c.rx_id == 0x7E0u) {
            std::snprintf(why, why_cap,
                          "channel %u (0x%X to 0x%X) shares an ID with the "
                          "engine ECU's 0x7E0 to 0x7E8",
                          i, c.tx_id, c.rx_id);
            return false;
        }
        plan->tx[plan->count] = c.tx_id;
        plan->rx[plan->count] = c.rx_id;
        ++plan->count;
    }
    /* A frame on a node's reply ID is another node answering, which
     * silences it (yield): no request may go out on a reply ID */
    for (uint32_t i = 0; i < set.channel_count; ++i) {
        for (uint32_t k = 0; k < set.channel_count; ++k) {
            if (set.channels[i].tx_id == set.channels[k].rx_id) {
                std::snprintf(why, why_cap,
                              "channel %u's request ID 0x%X is channel %u's "
                              "reply ID: the simulated ECU would take its "
                              "requests for another node's replies",
                              i, set.channels[i].tx_id, k);
                return false;
            }
        }
    }
    return true;
}

#endif /* ECUIO_SIM_DIDS_H */
