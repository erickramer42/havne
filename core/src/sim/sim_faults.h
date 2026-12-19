// File/layer: core/src/sim/sim_faults.h | internal, C++17, Qt-free,
//             header-only; no platform headers
// Testing: UNIT: SimEcuTest, SimAskTest (test_obd2); fuzz_sim
//
// The simulated ECU's faults (ADR-0046, ADR-0041): which
// replies the URI's faults= breaks, how each is broken, and the
// grammar that reads them. A fault is every module's, each on its own
// count, or aimed at one module by its reply ID (ADR-0065);
// relock is the simulated gateway's alone, which its verdict applies.

#ifndef ECUIO_SIM_FAULTS_H
#define ECUIO_SIM_FAULTS_H

#include "hex.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

/* Every Nth reply of its kind, 0 = never (ADR-0041) */
struct ecuio_sim_faults {
    uint32_t silent = 0;
    uint32_t late = 0;
    uint32_t bad_sequence = 0; /* segmented replies only */
    uint32_t stalled = 0;      /* segmented replies only */
    uint32_t pending = 0;      /* 7F <service> 78 first, the reply later */
    /* The gateway's alone: every nth request it lets through on a gated
     * route, it locks again first (sim_gateway_route.h) */
    uint32_t relock = 0;
    uint32_t session_lost = 0;    /* leaves its session before the request */
    uint32_t session_refused = 0; /* 10 03 answered 7F 10 22 */
    /* counts, not periods */
    uint32_t entry_unanswered = 0;
    uint32_t seed_delay = 0;
    uint32_t busy = 0;
};

constexpr uint32_t ECUIO_SIM_FAULT_MAX = 10000;

/* A reply's fate */
enum class ecuio_sim_fate : uint8_t {
    intact,
    silent,
    late,
    bad_sequence,
    stalled,
    pending
};

/* Past the request engine's wait (100 ms), before the next request's */
constexpr int64_t ECUIO_SIM_LATE_US = 130000;
/* Past N_Cr (150 ms) after the frame before */
constexpr int64_t ECUIO_SIM_STALLED_US = 160000;
/* "Response pending": the reply this long after its 7F <service> 78,
 * past the request engine's 100 ms wait and an ELM327's AT ST timeout
 * (ATST19, 100 ms), well inside P2* (5 s), so only a tester that keeps
 * waiting after the 78 gets it */
constexpr int64_t ECUIO_SIM_PENDING_US = 300000;
/* Inside the tester's P2* (5 s) */
constexpr int64_t ECUIO_SIM_PENDING_AGAIN_US = 2000000;
constexpr int64_t ECUIO_SIM_PENDING_MOST_MS = 30000;

/* A fault by its name in faults= */
enum class ecuio_sim_fault_kind : uint8_t {
    silent,
    late,
    bad_sequence,
    stalled,
    pending,
    relock,
    session_lost,
    session_refused,
    entry_unanswered,
    seed_delay,
    busy
};

/* One fault aimed at one module by its reply ID (faults=late:3@7EA) */
struct ecuio_sim_aim {
    uint32_t reply_id = 0;
    ecuio_sim_fault_kind kind = ecuio_sim_fault_kind::silent;
    uint32_t every = 0;
};

constexpr uint32_t ECUIO_SIM_AIMED_MAX = 32;

/* The faults aimed at modules, in the URI's order */
struct ecuio_sim_aims {
    uint32_t count = 0;
    ecuio_sim_aim items[ECUIO_SIM_AIMED_MAX];
};

/* One module's replies counted for its faults, single-frame and
 * segmented apart */
struct ecuio_sim_counts {
    uint32_t singles = 0;
    uint32_t segmented = 0;
    uint32_t in_session = 0; /* requests heard in its session */
    uint32_t entries = 0;    /* 10 03 heard */
};

inline const char* ecuio_sim_fault_name(ecuio_sim_fault_kind k)
{
    switch (k) {
    case ecuio_sim_fault_kind::silent:
        return "silent";
    case ecuio_sim_fault_kind::late:
        return "late";
    case ecuio_sim_fault_kind::bad_sequence:
        return "bad_sequence";
    case ecuio_sim_fault_kind::stalled:
        return "stalled";
    case ecuio_sim_fault_kind::pending:
        return "pending";
    case ecuio_sim_fault_kind::session_lost:
        return "sessionlost";
    case ecuio_sim_fault_kind::session_refused:
        return "sessionrefused";
    case ecuio_sim_fault_kind::entry_unanswered:
        return "entryunanswered";
    case ecuio_sim_fault_kind::seed_delay:
        return "seeddelay";
    case ecuio_sim_fault_kind::busy:
        return "busyrepeat";
    case ecuio_sim_fault_kind::relock:
        break;
    }
    return "relock";
}

inline uint32_t& ecuio_sim_fault_slot(ecuio_sim_faults& f,
                                      ecuio_sim_fault_kind k)
{
    switch (k) {
    case ecuio_sim_fault_kind::silent:
        return f.silent;
    case ecuio_sim_fault_kind::late:
        return f.late;
    case ecuio_sim_fault_kind::bad_sequence:
        return f.bad_sequence;
    case ecuio_sim_fault_kind::stalled:
        return f.stalled;
    case ecuio_sim_fault_kind::pending:
        return f.pending;
    case ecuio_sim_fault_kind::session_lost:
        return f.session_lost;
    case ecuio_sim_fault_kind::session_refused:
        return f.session_refused;
    case ecuio_sim_fault_kind::entry_unanswered:
        return f.entry_unanswered;
    case ecuio_sim_fault_kind::seed_delay:
        return f.seed_delay;
    case ecuio_sim_fault_kind::busy:
        return f.busy;
    case ecuio_sim_fault_kind::relock:
        break;
    }
    return f.relock;
}

/* The periods of the module answering on reply_id: every module's, each
 * fault aimed at it replacing that fault, a later aim an earlier one */
inline ecuio_sim_faults ecuio_sim_faults_for(ecuio_sim_faults all,
                                             const ecuio_sim_aims& aims,
                                             uint32_t reply_id)
{
    for (uint32_t i = 0; i < aims.count; ++i) {
        if (aims.items[i].reply_id == reply_id) {
            ecuio_sim_fault_slot(all, aims.items[i].kind) = aims.items[i].every;
        }
    }
    return all;
}

namespace ecuio_sim_fault_detail {

inline bool kind_of(const char* s, size_t n, ecuio_sim_fault_kind* k)
{
    for (uint8_t i = 0; i <= static_cast<uint8_t>(ecuio_sim_fault_kind::busy);
         ++i) {
        const auto kind = static_cast<ecuio_sim_fault_kind>(i);
        const char* name = ecuio_sim_fault_name(kind);
        if (n == std::strlen(name) && std::strncmp(s, name, n) == 0) {
            *k = kind;
            return true;
        }
    }
    return false;
}

/* One item, <fault>:<n>[@<reply ID>], into *out, *aimed when it names a
 * module; false for any other shape */
inline bool parse_item(const char* s, size_t n, ecuio_sim_aim* out, bool* aimed)
{
    size_t at = 0;
    while (at < n && s[at] != ':') {
        ++at;
    }
    if (at == n || !kind_of(s, at, &out->kind)) {
        return false;
    }
    ++at;
    uint32_t every = 0;
    size_t digits = 0;
    for (; at < n && s[at] >= '0' && s[at] <= '9'; ++at, ++digits) {
        if (every > ECUIO_SIM_FAULT_MAX) {
            return false;
        }
        every = every * 10 + static_cast<uint32_t>(s[at] - '0');
    }
    if (digits == 0 || every == 0 || every > ECUIO_SIM_FAULT_MAX) {
        return false;
    }
    out->every = every;
    *aimed = at < n;
    if (!*aimed) {
        return true;
    }
    if (s[at] != '@') {
        return false;
    }
    uint32_t id = 0;
    size_t hex = 0;
    for (++at; at < n; ++at, ++hex) {
        const int v = ecuio_hex::value(s[at]);
        if (v < 0 || hex == 3) {
            return false;
        }
        id = id * 16 + static_cast<uint32_t>(v);
    }
    out->reply_id = id;
    return hex > 0 && id <= 0x7FFu;
}

} // namespace ecuio_sim_fault_detail

/* faults=<name>:<n>[@<reply ID>][,...]: every module's periods into
 * *out, the aimed ones joining *aims, so a second faults= key adds to the
 * first as the timing keys do (a later item in place of an earlier);
 * false with why (a line) */
inline bool ecuio_sim_parse_faults(const char* text, size_t len,
                                   ecuio_sim_faults* out, ecuio_sim_aims* aims,
                                   char* why, size_t why_cap)
{
    size_t at = 0;
    while (at < len) {
        size_t end = at;
        while (end < len && text[end] != ',') {
            ++end;
        }
        const char* item = text + at;
        const size_t item_len = end - at;
        ecuio_sim_aim a;
        bool aimed = false;
        if (!ecuio_sim_fault_detail::parse_item(item, item_len, &a, &aimed)) {
            std::snprintf(
                why, why_cap,
                "faults: '%.*s' isn't <fault>:<n>[@<reply ID>], the "
                "fault one of silent, late, pending, bad_sequence, "
                "stalled, relock, sessionlost, sessionrefused, "
                "entryunanswered, seeddelay or busyrepeat, n from 1 to %u "
                "and the reply ID 11-bit hex",
                static_cast<int>(item_len < 40 ? item_len : 40), item,
                ECUIO_SIM_FAULT_MAX);
            return false;
        }
        if (!aimed) {
            ecuio_sim_fault_slot(*out, a.kind) = a.every;
        } else if (aims->count == ECUIO_SIM_AIMED_MAX) {
            std::snprintf(why, why_cap,
                          "faults: more than %u faults aimed at a module",
                          ECUIO_SIM_AIMED_MAX);
            return false;
        } else {
            aims->items[aims->count++] = a;
        }
        at = end + 1;
    }
    if (len == 0 || text[len - 1] == ',') {
        std::snprintf(why, why_cap, "faults: names none");
        return false;
    }
    return true;
}

inline bool ecuio_sim_parse_pending_ms(const char* text, size_t len,
                                       int64_t* us, uint8_t* service, char* why,
                                       size_t why_cap)
{
    size_t at = 0;
    int64_t ms = 0;
    for (; at < len && text[at] != ':'; ++at) {
        ms = text[at] >= '0' && text[at] <= '9' &&
                     ms <= ECUIO_SIM_PENDING_MOST_MS
                 ? ms * 10 + (text[at] - '0')
                 : ECUIO_SIM_PENDING_MOST_MS + 1;
    }
    uint32_t sid = 0;
    const size_t digits = at < len ? len - at - 1 : 0;
    for (size_t i = at + 1; i < len; ++i) {
        const int v = ecuio_hex::value(text[i]);
        sid = v < 0 ? 0x100u : sid * 16 + static_cast<uint32_t>(v);
    }
    if (at == 0 || ms < ECUIO_SIM_PENDING_US / 1000 ||
        ms > ECUIO_SIM_PENDING_MOST_MS ||
        (at < len && (digits == 0 || digits > 2 || sid == 0 || sid > 0xFF))) {
        std::snprintf(why, why_cap,
                      "pending_ms: '%.*s' isn't <ms>[:<service>], the wait "
                      "%lld to %lld and the service hex",
                      static_cast<int>(len < 40 ? len : 40), text,
                      static_cast<long long>(ECUIO_SIM_PENDING_US / 1000),
                      static_cast<long long>(ECUIO_SIM_PENDING_MOST_MS));
        return false;
    }
    *us = ms * 1000;
    *service = static_cast<uint8_t>(sid);
    return true;
}

inline int64_t ecuio_sim_pending_wait_us(int64_t pending_us,
                                         uint8_t pending_service,
                                         uint8_t service)
{
    return pending_service == 0 || pending_service == service
               ? pending_us
               : ECUIO_SIM_PENDING_US;
}

inline bool ecuio_sim_id_in(const uint32_t* ids, uint32_t count, uint32_t id)
{
    for (uint32_t k = 0; k < count; ++k) {
        if (ids[k] == id) {
            return true;
        }
    }
    return false;
}

inline void ecuio_sim_why_ids(char* why, size_t why_cap, int wrote,
                              const uint32_t* ids, uint32_t count)
{
    size_t n = 0;
    const auto add = [&](int w) {
        if (w > 0) {
            n += static_cast<size_t>(w);
        }
        if (n >= why_cap) {
            n = why_cap - 1;
        }
    };
    add(wrote);
    for (uint32_t k = 0; k < count && k < 8; ++k) {
        add(std::snprintf(why + n, why_cap - n, "%s %X", k == 0 ? "" : ",",
                          ids[k]));
    }
    if (count > 8) {
        add(std::snprintf(why + n, why_cap - n, " and %u more", count - 8));
    }
}

/* Whether every aim names a reply ID one of a sim's ECUs answers on
 * (ids, count of them); false with why naming the first that doesn't
 * and the first 8 of ids */
inline bool ecuio_sim_aims_land(const ecuio_sim_aims& aims, const uint32_t* ids,
                                uint32_t count, char* why, size_t why_cap)
{
    for (uint32_t i = 0; i < aims.count; ++i) {
        const ecuio_sim_aim& a = aims.items[i];
        if (ecuio_sim_id_in(ids, count, a.reply_id)) {
            continue;
        }
        ecuio_sim_why_ids(
            why, why_cap,
            std::snprintf(why, why_cap,
                          "faults: %s:%u@%X aims at a module the simulated "
                          "car hasn't; it answers on",
                          ecuio_sim_fault_name(a.kind), a.every, a.reply_id),
            ids, count);
        return false;
    }
    return true;
}

/* What a node can take: extended when it has an extended session (not a
 * recording's, modules=2's or the gateway), programs when it is mock://'s
 * own engine ECU with its memory, security and programming session */
struct ecuio_sim_fault_reach {
    uint32_t reply_id = 0;
    bool extended = false;
    bool programs = false;
};

inline bool ecuio_sim_fault_takes(ecuio_sim_fault_kind k,
                                  const ecuio_sim_fault_reach& r)
{
    switch (k) {
    case ecuio_sim_fault_kind::session_lost:
    case ecuio_sim_fault_kind::session_refused:
        return r.extended;
    case ecuio_sim_fault_kind::entry_unanswered:
    case ecuio_sim_fault_kind::seed_delay:
    case ecuio_sim_fault_kind::busy:
        return r.programs;
    default:
        return true;
    }
}

inline const char* ecuio_sim_fault_where(ecuio_sim_fault_kind k)
{
    return ecuio_sim_fault_takes(k, {0, true, false})
               ? "a module with an extended session"
               : "mock://'s own engine ECU";
}

/* f with each fault r can't take left out */
inline ecuio_sim_faults ecuio_sim_faults_taken(ecuio_sim_faults f,
                                               const ecuio_sim_fault_reach& r)
{
    for (uint8_t i = 0; i <= static_cast<uint8_t>(ecuio_sim_fault_kind::busy);
         ++i) {
        const auto k = static_cast<ecuio_sim_fault_kind>(i);
        if (!ecuio_sim_fault_takes(k, r)) {
            ecuio_sim_fault_slot(f, k) = 0;
        }
    }
    return f;
}

/* Whether each fault of all reaches a node of nodes that takes it, and
 * each aim lands on one that does; false with why */
inline bool ecuio_sim_faults_reach(const ecuio_sim_faults& all,
                                   const ecuio_sim_aims& aims,
                                   const ecuio_sim_fault_reach* nodes,
                                   uint32_t count, char* why, size_t why_cap)
{
    ecuio_sim_faults f = all;
    for (uint8_t i = 0; i <= static_cast<uint8_t>(ecuio_sim_fault_kind::busy);
         ++i) {
        const auto k = static_cast<ecuio_sim_fault_kind>(i);
        bool lands = ecuio_sim_fault_slot(f, k) == 0;
        for (uint32_t n = 0; n < count && !lands; ++n) {
            lands = ecuio_sim_fault_takes(k, nodes[n]);
        }
        if (!lands) {
            std::snprintf(why, why_cap,
                          "faults: %s acts only on %s, and the simulated car "
                          "has none",
                          ecuio_sim_fault_name(k), ecuio_sim_fault_where(k));
            return false;
        }
    }
    for (uint32_t i = 0; i < aims.count; ++i) {
        const ecuio_sim_aim& a = aims.items[i];
        for (uint32_t n = 0; n < count; ++n) {
            if (nodes[n].reply_id == a.reply_id &&
                !ecuio_sim_fault_takes(a.kind, nodes[n])) {
                std::snprintf(why, why_cap,
                              "faults: %s:%u@%X aims at a module it never "
                              "strikes: %s acts only on %s",
                              ecuio_sim_fault_name(a.kind), a.every, a.reply_id,
                              ecuio_sim_fault_name(a.kind),
                              ecuio_sim_fault_where(a.kind));
                return false;
            }
        }
    }
    return true;
}

#endif /* ECUIO_SIM_FAULTS_H */
