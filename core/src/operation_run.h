// File/layer: core/src/operation_run.h | internal, C++17, Qt-free, pure
// Testing: UNIT: OperationRunTest (test_obd2); FUZZ: fuzz_operation
//
// A dump's run as a machine with no clock and no wire (ADR-0066
// 4): what to ask next, and what a reply, a silence, a cancel and a stop
// do to it. Its caller sends the requests, times the waits and enters the
// sessions; its sink takes the bytes.
//
// The order: the first step's session is entered (and the plan's level
// unlocked there, the caller's work), the plan's identifiers are read,
// then each step's range is read once, a new session entered where a step
// names another. Every data byte is handed to the sink once, in order. A flash reads its identifiers in the extended
// session, once, any of them may go unread, and then enters its own; a
// recovery's reads only those its bootloader answers, in its own session.
//
// The rules of the wire (ISO 14229-1):
// - A read is 23 <format> <address> <size> for each chunk; its answer is
//   63 and exactly the bytes asked.
// - An upload is 35 00 <format> <address> <size>, answered 75 <length
//   format> <the most a 76 holds>; then 36 <counter> from 01, wrapping FF
//   to 00, each answered 76 <the same counter> and exactly the block's
//   bytes (the last the range's remainder); then 37, answered 77.
// - 7F <service> 78 means wait: the caller goes on waiting, kPendingMostMs
//   in all for one request.
// - A chunk or an identifier unanswered, or answered 21, is asked again,
//   kAsksMost times in all. Nothing of an upload is ever asked twice: a
//   block lost or wrong ends the run after one 37, whose answer is not
//   judged.
// - A reply of any length but the one asked is a fault, never padded or
//   cut.

#ifndef ECUIO_OPERATION_RUN_H
#define ECUIO_OPERATION_RUN_H

#include "operation_kernel_read.h"
#include "operation_plan.h"
#include "uds_ids.h"

#include "ecuio/dump.h"
#include "ecuio/plugin.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ecuio_operation {

constexpr uint32_t kAsksMost = 3;
constexpr uint32_t kPendingMostMs = 60000;
/* 35 00 <format> and four bytes each of address and size */
constexpr size_t kRequestMax = 11;
/* The most a 75 may name: a 76, its counter and its data in one message */
constexpr uint32_t kBlockMost = 4095;

/* complete is the machine's word alone: the sink's failure stops a
 * complete run too, and only its seal makes a copy */
enum class run_end : uint8_t {
    none,
    complete,
    canceled,
    refused, /* nrc says how */
    no_answer,
    bad_reply,
    identity_unmatched, /* the caller's, before the floor */
    session_lost,       /* 7F .. 33: the unlock is gone */
    unlock_refused,     /* the caller's, through not_entered */
    link_lost,          /* the caller's, through stop */
    file,               /* the sink's, through stop */
    engine_running,     /* the caller's checks, through stop */
    moving,
    voltage_low,
    voltage_high,
    outside_plan,
};

enum class block_fault : uint8_t {
    none,
    counter,
    length,
    confirm,
};

enum class run_action : uint8_t {
    enter, /* enter request.session and unlock the level, then entered() */
    send,  /* send request.bytes, then reply() or silence() */
    hold,  /* the sink has no room for the answer yet: ask again later */
    done,
    leave, /* a kernel read's: leave the plan's session, then left() */
};

enum class run_stage : uint8_t {
    enter,
    ident_before,
    read,
    upload_open,
    upload_block,
    upload_exit,
    quiet,   /* the functional 10 82, its answers not judged */
    helper,  /* a kernel read's download and start, helper_run's stage */
    leave,   /* a kernel read's session left, the last stage before complete */
    closing, /* the one 37 after a cancel or a fault in an upload */
    flash,   /* operation_flash.h's, the session entered and unlocked */
    ready,
    done,
};

struct run_request {
    uint8_t bytes[kRequestMax] = {};
    uint32_t size = 0;
    uint32_t session = 0; /* run_action::enter: ECUIO_STEP_SESSION_* */
    const uint8_t* wide = nullptr; /* in bytes' place: a download's 36 */
    uint32_t wide_size = 0;
    bool write = false;
    bool functional = false;
};

struct run {
    const plan* p = nullptr;
    run_stage at = run_stage::enter;
    run_end result = run_end::none;
    run_end closing_as = run_end::none; /* the end once the 37 has gone */
    uint8_t nrc = 0;
    uint8_t counter = 0;   /* the next 36's */
    bool asked = false;    /* a request is out */
    bool canceled = false; /* asked to end, while a request was out */
    bool open = false;     /* the module holds an upload open, or may */
    bool before = false;   /* the identifiers' first reading is done */
    uint32_t block = 0;    /* an upload block's data bytes */
    uint32_t asks = 0;     /* of the request that is out or next */
    uint32_t step = 0;
    uint32_t ident = 0;
    uint32_t session = 0; /* the one entered; 0 before the first */
    uint64_t offset = 0;  /* into the step's range */
    uint64_t handed = 0;
    block_fault fault = block_fault::none;
    uint32_t fault_got = 0;
    uint32_t fault_want = 0;
    uint8_t ident_size[ECUIO_PLUGIN_MAX_IDENTS] = {};
    uint8_t ident_value[ECUIO_PLUGIN_MAX_IDENTS][ECUIO_DUMP_IDENT_MAX] = {};
    helper_run h;
    bool left = false;
    bool quieted = false;
    bool boot_only = false;    /* a recovery's: what its bootloader answers */
    uint32_t wire_max = 0; /* the most bytes one request may carry */
    uint8_t wire[kWireMost] = {};
    bool confirming = false;
    bool second = false;
    uint32_t confirms = 0;
    uint32_t prev_n = 0;
    uint8_t got[kChunkMax] = {};
    uint8_t prev[kChunkMax] = {};
};

inline bool binds_first(const plan& p)
{
    return p.has_flash || (p.has_kernel && p.has_map);
}

/* A run of p, which outlives it, at its start */
inline void begin(run& r, const plan& p, uint32_t wire_max = 0,
                  bool boot_only = false)
{
    r = run{};
    r.p = &p;
    r.wire_max = wire_max;
    r.boot_only = boot_only;
    const bool boot_ident =
        std::any_of(p.idents.begin(), p.idents.end(),
                    [](const ident& d) { return d.boot; });
    if (p.has_kernel && p.helper.quiet_session != 0 &&
        (!binds_first(p) || (boot_only && !boot_ident))) {
        r.quieted = true;
        r.at = run_stage::quiet;
    }
}

/* Ended at once as e: nothing more is asked. The sink's and the
 * caller's ends come through here, a complete run's too. */
inline void stop(run& r, run_end e, uint8_t nrc = 0)
{
    r.at = run_stage::done;
    r.result = e;
    r.nrc = nrc;
    r.asked = false;
    r.open = false;
}

/* Ended as e after one 37 when an upload is open, else at once; a 37
 * that failed was that one */
inline void close(run& r, run_end e, uint8_t nrc = 0)
{
    const bool exit =
        r.at == run_stage::upload_exit ||
        (r.at == run_stage::helper && r.h.at == helper_stage::exit);
    if (!r.open || exit) {
        stop(r, e, nrc);
        return;
    }
    r.at = run_stage::closing;
    r.closing_as = e;
    r.nrc = nrc;
    r.asked = false;
    r.open = false;
}

inline bool flash_idents_due(const run& r)
{
    return binds_first(*r.p) && !r.before && r.ident < r.p->idents.size();
}

inline uint32_t session_wanted(const run& r)
{
    return flash_idents_due(r) && !r.boot_only ? ECUIO_STEP_SESSION_EXTENDED
                                               : r.p->steps[r.step].session;
}

/* The stage the run's place calls for */
inline void settle(run& r)
{
    const plan& p = *r.p;
    r.asks = 0;
    if (r.step == p.steps.size()) {
        if (p.has_kernel && !r.left) {
            r.at = run_stage::leave;
        } else {
            stop(r, run_end::complete);
        }
        return;
    }
    const step& s = p.steps[r.step];
    while (r.boot_only && !r.before && r.ident < p.idents.size() &&
           !p.idents[r.ident].boot) {
        ++r.ident;
    }
    r.before = r.before || (binds_first(p) && !flash_idents_due(r));
    if (p.has_kernel && p.helper.quiet_session != 0 && r.before &&
        !r.quieted) {
        r.quieted = true;
        r.at = run_stage::quiet;
        return;
    }
    if (session_wanted(r) != r.session) {
        r.at = run_stage::enter;
        return;
    }
    if (flash_idents_due(r)) {
        r.at = run_stage::ident_before;
        return;
    }
    if (p.has_flash) {
        r.h.at = helper_stage::open;
        r.at =
            p.has_kernel && !r.h.running ? run_stage::helper : run_stage::flash;
        return;
    }
    if (!r.before && r.ident < p.idents.size()) {
        r.at = run_stage::ident_before;
        return;
    }
    if (!r.before) {
        r.before = true;
        r.ident = 0;
    }
    if (p.has_kernel && !r.h.running) {
        r.h.at = helper_stage::open;
        r.at = run_stage::helper;
        return;
    }
    r.at = s.kind == ECUIO_STEP_READ ? run_stage::read : run_stage::upload_open;
}

inline void range_done(run& r)
{
    r.offset = 0;
    r.open = false;
    ++r.step;
    settle(r);
}

/* The session next() asked for is entered and its level unlocked */
inline void entered(run& r)
{
    if (r.at == run_stage::enter) {
        r.session = session_wanted(r);
        r.h.running = false;
        settle(r);
    }
}

/* The plan's session is left: a kernel read ends once the leave is done */
inline void left(run& r)
{
    if (r.at == run_stage::leave) {
        r.left = true;
        settle(r);
    }
}

/* A flash's identifiers before its own session */
inline bool may_go_unread(const run& r)
{
    return r.at == run_stage::ident_before && binds_first(*r.p);
}

/* The identifier asked is left unread, a warning */
inline void unread(run& r)
{
    r.asked = false;
    ++r.ident;
    settle(r);
}

/* It couldn't be entered or unlocked: the run ends as e */
inline void not_entered(run& r, run_end e, uint8_t nrc = 0)
{
    stop(r, e, nrc);
}

static_assert(kRequestMax == 3 + 2 * kNumberMax, "a 35 fits its request");

/* The data bytes the next 23 or 36 asks for */
inline uint32_t next_bytes(const run& r)
{
    const step& s = r.p->steps[r.step];
    const uint64_t most = r.at == run_stage::read ? s.chunk : r.block;
    return static_cast<uint32_t>((std::min)(most, s.bytes - r.offset));
}

/* The request of the run's stage into out */
inline void write_request(run& r, run_request& out)
{
    uint8_t* at = out.bytes;
    if (r.at == run_stage::quiet) {
        *at++ = 0x10;
        *at++ = r.p->helper.quiet_session;
        out.functional = true;
    } else if (r.at == run_stage::helper) {
        const uint32_t n = helper_request(r.p->helper, r.h, r.wire);
        out.write = true;
        if (n > kRequestMax) {
            out.wide = r.wire;
            out.wide_size = n;
        } else {
            std::memcpy(at, r.wire, n);
            at += n;
        }
    } else if (r.at == run_stage::ready) {
        *at++ = 0x3E;
        *at++ = 0x00;
    } else if (r.at == run_stage::ident_before) {
        *at++ = 0x22;
        at = put_be(at, r.p->idents[r.ident].did, 2);
    } else if (r.at == run_stage::upload_block) {
        *at++ = 0x36;
        *at++ = r.counter;
    } else if (r.at == run_stage::upload_exit || r.at == run_stage::closing) {
        *at++ = 0x37;
    } else {
        const step& s = r.p->steps[r.step];
        const bool read = r.at == run_stage::read;
        *at++ = read ? 0x23 : 0x35;
        if (!read) {
            *at++ = s.dfi;
        }
        *at++ = static_cast<uint8_t>((s.size_bytes << 4) | s.address_bytes);
        at = put_be(at, s.address + (read ? r.offset : 0), s.address_bytes);
        at = put_be(at, read ? next_bytes(r) : s.bytes, s.size_bytes);
    }
    out.size = static_cast<uint32_t>(at - out.bytes);
}

inline bool last_upload_exit(const run& r)
{
    return r.at == run_stage::upload_exit && r.step + 1 == r.p->steps.size();
}

/* What to do now. A sink is asked room(n) before a request whose answer
 * brings n data bytes. Call it only while no request is out. */
template <typename Sink> run_action next(run& r, run_request& out, Sink& sink)
{
    out = run_request{};
    if (r.at == run_stage::done) {
        return run_action::done;
    }
    if (r.at == run_stage::enter) {
        out.session = session_wanted(r);
        return run_action::enter;
    }
    if (r.at == run_stage::leave) {
        return run_action::leave;
    }
    if (r.at == run_stage::flash) {
        return run_action::hold;
    }
    const bool data =
        r.at == run_stage::read || r.at == run_stage::upload_block;
    if (data && !sink.room(next_bytes(r))) {
        return run_action::hold;
    }
    write_request(r, out);
    if (r.at == run_stage::helper && r.h.at == helper_stage::open) {
        ++r.h.downloads;
    }
    r.asked = true;
    ++r.asks;
    return run_action::send;
}

/* The service the request that is out names */
inline uint8_t asked_service(const run& r)
{
    switch (r.at) {
    case run_stage::ident_before:
        return 0x22;
    case run_stage::read:
        return 0x23;
    case run_stage::upload_open:
        return 0x35;
    case run_stage::upload_block:
        return 0x36;
    case run_stage::quiet:
        return 0x10;
    case run_stage::ready:
        return 0x3E;
    case run_stage::helper:
        return helper_service(r.h);
    default:
        return 0x37;
    }
}

/* An answer to the helper's download or start, positive or not */
inline void take_helper(run& r, const uint8_t* d, size_t n)
{
    const bool opening = r.h.at == helper_stage::open;
    const bool closing = r.h.at == helper_stage::exit;
    const helper_took t = helper_take(r.p->helper, r.h, r.wire_max, d, n);
    r.open = r.open || opening;
    if (t == helper_took::bad) {
        close(r, run_end::bad_reply);
        return;
    }
    r.asks = 0;
    if (closing) {
        r.open = false;
    } else if (t == helper_took::started && r.p->has_flash) {
        settle(r);
    } else if (t == helper_took::started) {
        r.at = run_stage::ready;
    }
}

/* Whether the request that is out may be asked again as it is */
inline bool may_ask_again(const run& r)
{
    if (r.at == run_stage::read) {
        return r.asks < 2 && !r.confirming;
    }
    return r.at == run_stage::ident_before && r.asks < kAsksMost;
}

inline bool confirmed(run& r, const uint8_t* d, uint32_t n, bool reasked)
{
    if (r.confirming && !r.second) {
        std::memcpy(r.got, d, n);
        r.second = true;
        r.asks = 0;
        return false;
    }
    if (r.confirming) {
        r.second = false;
        ++r.confirms;
        if (std::memcmp(r.got, d, n) != 0) {
            r.fault = block_fault::confirm;
            return false;
        }
        r.confirming = r.prev_n == n && std::memcmp(r.prev, d, n) == 0;
    }
    if (reasked || r.confirming) {
        r.confirming = true;
        std::memcpy(r.prev, d, n);
        r.prev_n = n;
    }
    return true;
}

/* An identifier's answer: 62 <did> and 1 to ECUIO_DUMP_IDENT_MAX bytes */
template <typename Sink>
void take_ident(run& r, const uint8_t* d, size_t n, Sink& sink)
{
    const uint32_t did = r.p->idents[r.ident].did;
    if (n < 4 || n > 3 + ECUIO_DUMP_IDENT_MAX || d[0] != 0x62 ||
        d[1] != static_cast<uint8_t>(did >> 8) ||
        d[2] != static_cast<uint8_t>(did)) {
        stop(r, run_end::bad_reply);
        return;
    }
    const auto size = static_cast<uint8_t>(n - 3);
    r.ident_size[r.ident] = size;
    std::memcpy(r.ident_value[r.ident], d + 3, size);
    sink.ident(r.ident, d + 3, size);
    ++r.ident;
    settle(r);
}

template <typename Sink>
void take_block(run& r, const uint8_t* d, size_t n, Sink& sink)
{
    const step* s = &r.p->steps[r.step];
    const uint32_t want = next_bytes(r);
    const bool read = r.at == run_stage::read;
    const size_t head = read ? 1 : 2;
    if (read ? d[0] != 0x63 : n < 2 || d[0] != 0x76) {
        close(r, run_end::bad_reply);
        return;
    }
    const bool counted = read || d[1] == r.counter;
    if (!counted || n != head + want) {
        r.fault = counted ? block_fault::length : block_fault::counter;
        r.fault_got = counted ? static_cast<uint32_t>(n - head) : d[1];
        r.fault_want = counted ? want : r.counter;
        close(r, run_end::bad_reply);
        return;
    }
    if (read && !confirmed(r, d + head, want, r.asks > 1)) {
        if (r.fault != block_fault::none) {
            close(r, run_end::bad_reply);
        }
        return;
    }
    sink.data(r.step, r.offset, d + head, want);
    r.offset += want;
    r.handed += want;
    r.asks = 0;
    ++r.counter;
    if (r.offset == s->bytes) {
        if (read) {
            range_done(r);
        } else {
            r.at = run_stage::upload_exit;
        }
    }
}

/* A positive answer to the request that is out */
template <typename Sink>
void take_positive(run& r, const uint8_t* d, size_t n, Sink& sink)
{
    switch (r.at) {
    case run_stage::ident_before:
        take_ident(r, d, n, sink);
        return;
    case run_stage::read:
    case run_stage::upload_block:
        take_block(r, d, n, sink);
        return;
    case run_stage::upload_open: {
        const size_t sized = n >= 2 ? d[1] >> 4 : 0;
        uint64_t most = 0;
        for (size_t i = 0; i < sized && 2 + i < n; ++i) {
            most = most << 8 | d[2 + i];
        }
        r.open = true; /* whatever it answered, it may hold one now */
        if (d[0] != 0x75 || sized < 1 || sized > 4 || n != 2 + sized ||
            most < 3 || most > kBlockMost) {
            close(r, run_end::bad_reply);
            return;
        }
        r.block = static_cast<uint32_t>(most - 2);
        r.counter = 1;
        r.asks = 0;
        r.at = run_stage::upload_block;
        return;
    }
    case run_stage::helper:
        take_helper(r, d, n);
        return;
    default: /* upload_exit */
        if (d[0] != 0x77) {
            close(r, run_end::bad_reply);
            return;
        }
        r.h.running = r.h.running && r.p->helper.stays;
        range_done(r);
        return;
    }
}

inline void ready_given_up(run& r)
{
    if (r.at == run_stage::ready && !r.asked) {
        settle(r);
    }
}

/* Whether the request that is out opens a transfer: a 35, or the
 * helper's 34 */
inline bool opens(const run& r)
{
    return r.at == run_stage::upload_open ||
           (r.at == run_stage::helper && r.h.at == helper_stage::open);
}

/* The quieter settled: its answers, or none, are not judged */
inline void quiet_done(run& r)
{
    r.asked = false;
    if (r.at == run_stage::quiet) {
        r.session = 0;
    }
    if (r.canceled) {
        stop(r, run_end::canceled);
    } else {
        settle(r);
    }
}

inline bool settled_unjudged(run& r)
{
    if (r.at == run_stage::closing) {
        stop(r, r.closing_as, r.nrc);
        return true;
    }
    if (r.at == run_stage::quiet || r.at == run_stage::ready) {
        quiet_done(r);
        return true;
    }
    return false;
}

inline void refused(run& r, uint8_t nrc)
{
    if (nrc == ECUIO_NRC_BUSY_REPEAT_REQUEST && may_ask_again(r)) {
        return;
    }
    if (may_go_unread(r)) {
        unread(r);
    } else if (nrc == ECUIO_NRC_SECURITY_ACCESS_DENIED) {
        stop(r, run_end::session_lost, nrc);
    } else {
        close(r, run_end::refused, nrc);
    }
}

template <typename Sink>
void reply(run& r, const uint8_t* d, size_t n, uint32_t waited_ms, Sink& sink)
{
    if (!r.asked || settled_unjudged(r)) {
        return;
    }
    const uint8_t sid = asked_service(r);
    const bool negative = uds_negative_for(sid, d, n);
    if (uds_pending_for(sid, d, n)) {
        if (waited_ms < kPendingMostMs && !r.canceled) {
            return;
        }
        r.open = r.open || opens(r);
        close(r, r.canceled ? run_end::canceled : run_end::no_answer);
        return;
    }
    r.asked = false;
    if (r.canceled) {
        const uint8_t opened = r.at == run_stage::helper ? 0x74 : 0x75;
        r.open = r.open || (opens(r) && n > 0 && d[0] == opened);
        close(r, run_end::canceled);
    } else if (n == 0) {
        close(r, run_end::bad_reply);
    } else if (!negative) {
        take_positive(r, d, n, sink);
    } else {
        refused(r, d[2]);
    }
}

inline void busy_refused(run& r)
{
    if (!r.asked || settled_unjudged(r)) {
        return;
    }
    r.asked = false;
    if (r.canceled) {
        close(r, run_end::canceled);
    } else {
        refused(r, ECUIO_NRC_BUSY_REPEAT_REQUEST);
    }
}

/* The wait for the request that is out ran out with no answer */
inline void silence(run& r)
{
    if (!r.asked) {
        return;
    }
    r.asked = false;
    if (r.at == run_stage::closing) {
        stop(r, r.closing_as, r.nrc);
        return;
    }
    if (r.at == run_stage::quiet) {
        quiet_done(r);
        return;
    }
    if (r.at == run_stage::ready) {
        if (r.canceled) {
            stop(r, run_end::canceled);
        }
        return;
    }
    /* An unanswered 35 may have opened an upload all the same */
    r.open = r.open || opens(r);
    if (r.canceled) {
        close(r, run_end::canceled);
    } else if (!may_ask_again(r) && may_go_unread(r)) {
        unread(r);
    } else if (!may_ask_again(r)) {
        close(r, run_end::no_answer);
    }
}

/* The user's cancel: at once when nothing is out, else when the request
 * that is out is settled. An open upload gets its one 37 first. */
inline void cancel(run& r)
{
    if (r.at == run_stage::done || r.at == run_stage::closing) {
        return;
    }
    if (r.asked) {
        r.canceled = true;
    } else {
        close(r, run_end::canceled);
    }
}

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_RUN_H */
