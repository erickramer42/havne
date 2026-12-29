#ifndef ECUIO_REQUEST_FLASH_H
#define ECUIO_REQUEST_FLASH_H

#include "recovery_open.h"
#include "request_operation_steps.h"

#include <cstring>

namespace ecuio_operation {

struct no_sink {
    bool room(uint32_t) const { return true; }
    void data(uint32_t, uint64_t, const uint8_t*, uint32_t) {}
    void ident(uint32_t, const uint8_t*, size_t) {}
};

inline uint32_t flash_end_code(const session_run& o)
{
    const flash_run& f = o.f;
    if (f.result == flash_end::none) {
        return end_code(o.r.result);
    }
    if (f.result == flash_end::written) {
        return o.recover ? ECUIO_OPERATION_END_RECOVERED
                         : ECUIO_OPERATION_END_WRITTEN;
    }
    if (f.result == flash_end::check_failed) {
        return ECUIO_OPERATION_END_CHECK_FAILED;
    }
    if (flash_erase_out(f)) {
        return ECUIO_OPERATION_END_RECOVERY_NEEDED;
    }
    switch (f.result) {
    case flash_end::refused:
        return ECUIO_OPERATION_END_REFUSED;
    case flash_end::no_answer:
        return ECUIO_OPERATION_END_NO_ANSWER;
    case flash_end::bad_reply:
        return ECUIO_OPERATION_END_BAD_REPLY;
    case flash_end::link_lost:
        return ECUIO_OPERATION_END_LINK_LOST;
    case flash_end::file:
        return ECUIO_OPERATION_END_FILE;
    case flash_end::outside_plan:
        return ECUIO_OPERATION_END_OUTSIDE_PLAN;
    case flash_end::none:
    case flash_end::written:
    case flash_end::check_failed:
    case flash_end::canceled:
    case flash_end::read_back:
        break;
    }
    return ECUIO_OPERATION_END_CANCELED;
}

inline const char* flash_cause(const flash_run& f)
{
    switch (f.result) {
    case flash_end::refused:
        return "the module refused a request";
    case flash_end::no_answer:
        return "the module stopped answering";
    case flash_end::bad_reply:
        return "an answer wasn't what its request asks for";
    case flash_end::link_lost:
        return "a request could not be sent";
    case flash_end::outside_plan:
        return "core stopped a request outside the plan's sectors";
    case flash_end::none:
    case flash_end::written:
    case flash_end::canceled:
    case flash_end::check_failed:
    case flash_end::file:
    case flash_end::read_back:
        break;
    }
    return "it was stopped";
}

inline void held_words(char* out, size_t cap, const char* why)
{
    const int room =
        static_cast<int>(cap) - static_cast<int>(sizeof kEcuioHeldWords) - 3;
    std::snprintf(out, cap, "%s (%.*s)", kEcuioHeldWords, room > 0 ? room : 0,
                  why);
}

inline void flash_words_of(const session_run& o, uint32_t end, char* out,
                           size_t cap)
{
    const flash_run& f = o.f;
    char why[64];
    if (o.journal.before_failed()) {
        std::snprintf(out, cap, "%s",
                      "the journal can't be put back to the one before");
    } else if (f.result == flash_end::none) {
        words_of(o, end, out, cap);
    } else if (end == ECUIO_OPERATION_END_WRITTEN && o.journal.failed()) {
        std::snprintf(out, cap,
                      "written%s, but %.64s: the next flash of this module is "
                      "refused while it says writing",
                      flash_checked_words(f), o.journal.words());
    } else if (end == ECUIO_OPERATION_END_RECOVERED && o.journal.failed()) {
        std::snprintf(out, cap,
                      "recovered%s, but %.64s: the next connect offers its "
                      "recovery while it says writing",
                      flash_checked_words(f), o.journal.words());
    } else if (end == ECUIO_OPERATION_END_WRITTEN ||
               end == ECUIO_OPERATION_END_RECOVERED) {
        std::snprintf(out, cap, "%s",
                      o.p != nullptr && picked_by_size(*o.p) ? kBySizeWords
                                                             : "");
    } else if (end == ECUIO_OPERATION_END_CHECK_FAILED) {
        held_words(out, cap,
                   "the module's own check of what was written failed");
    } else if (f.result == flash_end::read_back) {
        std::snprintf(why, sizeof why,
                      f.v.fault == verify_fault::differ
                          ? "the memory read back differs from the image at "
                            "%08llX"
                          : "the memory couldn't be read back at %08llX",
                      static_cast<unsigned long long>(f.v.fault_at));
        held_words(out, cap, why);
    } else if (end == ECUIO_OPERATION_END_RECOVERY_NEEDED && f.nrc != 0) {
        std::snprintf(why, sizeof why, "%s, code %02X", flash_cause(f), f.nrc);
        held_words(out, cap, why);
    } else if (end == ECUIO_OPERATION_END_RECOVERY_NEEDED) {
        held_words(out, cap, flash_cause(f));
    } else if (end != ECUIO_OPERATION_END_FILE && !o.recover &&
               !flash_erase_out(f) && o.journal.failed() &&
               o.journal.flushed() >= 1) {
        std::snprintf(out, cap,
                      "nothing was written, but %.64s: the next connect offers "
                      "a recovery while the journal says writing",
                      o.journal.words());
    } else if (end == ECUIO_OPERATION_END_FILE) {
        std::snprintf(out, cap, "%.138s: nothing was written",
                      o.journal.words());
    } else {
        std::snprintf(out, cap, "%s: nothing was written", flash_cause(f));
    }
}

inline void flash_words(const session_run& o, uint32_t end, char* out,
                        size_t cap)
{
    if (o.unplaced && end == ECUIO_OPERATION_END_IDENTITY_UNMATCHED) {
        std::snprintf(out, cap, "%s", o.identity_words);
        return;
    }
    if (o.recover && end == ECUIO_OPERATION_END_IDENTITY_UNMATCHED &&
        !o.unlisted) {
        std::snprintf(out, cap, "%s",
                      "this module's hardware id isn't the one the journal "
                      "began on: connect the module it was flashing");
        return;
    }
    if (o.recover && end == ECUIO_OPERATION_END_IDENTITY_UNMATCHED) {
        held_words(out, cap, o.identity_words);
        return;
    }
    char words[sizeof o.view.words];
    flash_words_of(o, end, words, sizeof words);
    if (!o.recover || end == ECUIO_OPERATION_END_RECOVERED ||
        flash_erase_out(o.f)) {
        std::snprintf(out, cap, "%s", words);
        return;
    }
    held_words(out, cap, words);
}

inline void flash_report(ecuio_session_t* s, const session_run& o, bool written,
                         bool held)
{
    if (o.channel >= ECUIO_MAX_CHANNELS) {
        return;
    }
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    if (flash_past_floor(o)) {
        ecuio_recovery_ran(s, o.channel, o.journal_key, o.began);
    }
    ecuio_module_recovery_t* slot =
        ecuio_recovery_of(s, o.channel, o.journal_key);
    if ((!o.recover && !held) || slot == nullptr) {
        return;
    }
    ecuio_module_recovery_t& r = *slot;
    const uint32_t operation = o.operation;
    if (flash_journal_goes_back(o) && !o.journal.before_failed()) {
        ecuio_recovery_fill(r, o.recover_before);
        r.operation = o.reflash_other ? o.before_operation : operation;
        r.attempts = o.attempts;
        return;
    }
    r = ecuio_module_recovery_t{};
    r.operation = operation;
    r.attempts = o.attempts;
    r.sectors = static_cast<uint16_t>(o.journal_sectors);
    r.flags = o.recovery_flags;
    std::snprintf(r.image, sizeof r.image, "%s", o.recovery_image.c_str());
    if (written) {
        r.state = ECUIO_RECOVERY_RECOVERED;
        r.sectors_written = r.sectors;
        return;
    }
    r.state = ECUIO_RECOVERY_NEEDED;
    r.sectors_written =
        static_cast<uint16_t>(o.journal_base + o.f.done_sectors);
    std::snprintf(r.words, sizeof r.words,
                  "a flash of this module didn't finish: %s", kEcuioHeldWords);
}

/* A flash's run has no sink */
inline void feed(session_run& o, const uint8_t* bytes, uint32_t len,
                 uint32_t waited_ms)
{
    if (o.p->has_flash) {
        no_sink none;
        reply(o.r, bytes, len, waited_ms, none);
    } else {
        reply(o.r, bytes, len, waited_ms, *o.sink);
    }
}

inline void busy_step(session_run& o, int64_t now_us)
{
    if (!o.busy || o.out) {
        return;
    }
    o.busy = false;
    if (!o.r.canceled && o.r.at != run_stage::done && retry_left(o, now_us)) {
        o.resend = true;
        o.pause_until_us = now_us + kBusyGapUs;
        return;
    }
    busy_refused(o.r);
}

inline void resend(session_run& o, ecuio_request_engine* e, int64_t now_us)
{
    o.resend = false;
    if (o.r.canceled) {
        busy_refused(o.r);
    } else {
        offer(o, e, o.last_q, now_us);
    }
}

/* The flash's request offered as the channel's talk, a write */
inline void flash_offer(session_run& o, ecuio_request_engine* e,
                        const uint8_t* pdu, uint32_t len, int64_t now_us)
{
    if (!flash_send_ok(o.f, pdu, len)) {
        return;
    }
    uint8_t gate = kGateOpen;
    if (flash_moves_floor(o.f) &&
        !o.gate.compare_exchange_strong(gate, kGatePassed) &&
        gate == kGateCanceled) {
        o.f.asked = false;
        flash_stop(o.f, flash_end::canceled);
        return;
    }
    ecuio_talk_request t;
    t.pdu = pdu;
    t.len = len;
    t.echo = 1;
    t.kind = o.f.at == flash_stage::read_back ? ecuio_talk_kind::read
                                              : ecuio_talk_kind::write;
    t.pending_us = static_cast<int32_t>(o.pending_us);
    t.wait_us = static_cast<int32_t>(silence_wait_us(o));
    if (ecuio_engine_offer_talk(e, o.channel, t, now_us) ==
        ecuio_talk_offer::taken) {
        o.out = true;
        o.talk_at = o.channel;
        o.sid = pdu[0];
        o.flash_len = len;
        o.f.erase_sent = o.f.erase_sent || flash_moves_floor(o.f);
    } else {
        o.f.asked = false;
        flash_stop(o.f, flash_end::link_lost);
    }
}

/* The journal holds the flash's place: before the floor nothing goes
 * until it does, and a failure there ends the run; past it a failure
 * leaves the journal unfinished, which is what it must say */
inline bool flash_journal_holds(session_run& o)
{
    if (o.journal.flushed() == o.journal.posted()) {
        return false;
    }
    if (!o.journal.failed()) {
        return true;
    }
    if (!o.f.floor) {
        flash_stop(o.f, flash_end::file);
    }
    return false;
}

inline journal_mark mark_of(const session_run& o, journal_state state,
                            uint32_t written, uint32_t erased)
{
    journal_mark m;
    if (o.recover) {
        m = o.recover_before.mark;
        m.matched = o.bind_answered ? o.verdict == identity::match
                                    : o.recover_matched;
    }
    if (!o.recover || o.bind_answered) {
        m.ident_count = 0;
        for (uint32_t i = 0; i < o.p->idents.size(); ++i) {
            if (o.r.ident_size[i] == 0) {
                continue;
            }
            journal_ident& d = m.idents[m.ident_count++];
            d = journal_ident{};
            d.did = o.p->idents[i].did;
            d.role = o.p->idents[i].role;
            d.size = o.r.ident_size[i];
            std::memcpy(d.value, o.r.ident_value[i], d.size);
        }
    }
    m.state = state;
    m.written = written;
    m.erased = erased;
    m.matched = m.matched || (!o.recover && o.verdict == identity::match);
    return m;
}

/* The identifiers read, held to the copies' before the floor */
inline bool module_answered(const plan& p, const run& r)
{
    for (size_t i = 0; i < p.idents.size(); ++i) {
        if (!p.idents[i].values.empty() && r.ident_size[i] > 0) {
            return true;
        }
    }
    return false;
}

inline bool pin_answered(const ident_expect& x, const uint8_t* size)
{
    for (size_t i = 0; i < ECUIO_PLUGIN_MAX_IDENTS; ++i) {
        if (x.size[i] != 0 && size[i] != 0) {
            return true;
        }
    }
    return false;
}

inline void judge_identity(session_run& o)
{
    run& r = o.r;
    const journal_mark& m = o.recover_before.mark;
    const bool journaled = o.recover && !o.bind_answered;
    if (!hardware_listed(*o.p, r.boot_only, r.ident_size, r.ident_value,
                         journaled ? m.idents : nullptr,
                         journaled ? m.ident_count : 0, o.identity_words,
                         sizeof o.identity_words, o.bind_answered)) {
        o.unlisted = true;
        stop(r, run_end::identity_unmatched);
        return;
    }
    if (o.reflash_other &&
        !hardware_bound(*o.p, r.ident_size, r.ident_value, m.idents,
                        m.ident_count, o.identity_words,
                        sizeof o.identity_words)) {
        o.unlisted = true;
        stop(r, run_end::identity_unmatched);
        return;
    }
    char why[sizeof o.identity_words] = {};
    if (o.unplaced &&
        !pins_held(*o.p, o.current_expect, r.ident_size, r.ident_value,
                   o.identity_words, sizeof o.identity_words,
                   o.candidate == UINT32_MAX) &&
        !(o.same_car && !pin_answered(o.current_expect, r.ident_size))) {
        stop(r, run_end::identity_unmatched);
        return;
    }
    const identity current = judge_read(*o.p, o.current_expect, r.ident_size,
                                        r.ident_value, why, sizeof why);
    if (current == identity::mismatch) {
        std::snprintf(o.identity_words, sizeof o.identity_words, "%s", why);
        stop(r, run_end::identity_unmatched);
        return;
    }
    if (o.raw_file) {
        o.verdict = module_answered(*o.p, r) ? identity::match : current;
        return;
    }
    if (o.recover || !o.restore) {
        o.verdict = current;
        return;
    }
    why[0] = '\0';
    const identity source = judge_read(*o.p, o.src.expect, r.ident_size,
                                       r.ident_value, why, sizeof why);
    o.verdict = source;
    if (source == identity::mismatch ||
        (source == identity::unchecked && o.src.car)) {
        std::snprintf(o.identity_words, sizeof o.identity_words, "%s%s", why,
                      source == identity::mismatch
                          ? ""
                          : ", so the image can't be matched to it where a "
                            "car may be");
        stop(r, run_end::identity_unmatched);
    }
}

/* One step of the flash's machine; false once it waits */
inline bool flash_step(session_run& o, ecuio_request_engine* e, int64_t now_us)
{
    flash_run& f = o.f;
    if (o.pause_until_us != 0 && now_us < o.pause_until_us) {
        return false;
    }
    o.pause_until_us = 0;
    if (o.resend) {
        o.resend = false;
        flash_offer(o, e, o.r.wire, o.flash_len, now_us);
        return false;
    }
    if (flash_journal_holds(o)) {
        return false;
    }
    uint32_t len = 0;
    switch (flash_next(f, o.r.wire, &len)) {
    case flash_action::journal: {
        const uint32_t written = o.journal_base + f.done_sectors;
        o.journal.post(
            mark_of(o, journal_state::writing, written,
                    written + (f.at == flash_stage::erase ? 1u : 0u)));
        flash_journaled(f);
        return true;
    }
    case flash_action::pause:
        o.pause_until_us = now_us + int64_t{kFlashPauseMs} * 1000;
        return false;
    case flash_action::send:
        flash_offer(o, e, o.r.wire, len, now_us);
        return false;
    default:
        return false;
    }
}

/* The flash ended: the journal's last mark, the leave when nothing was
 * left half written, then the end */
inline void flash_finish(ecuio_session_t* s, session_run& o,
                         ecuio_request_engine* e, int64_t now_us)
{
    if (o.out) {
        return;
    }
    const flash_run& f = o.f;
    const bool written = f.result == flash_end::written;
    const bool held = !written && (flash_erase_out(f) || o.recover);
    const bool open = !o.journal_closed && o.journal.is_open();
    if (open && !held) {
        const uint32_t n = o.journal_base + f.done_sectors;
        o.journal.post(mark_of(
            o, written ? journal_state::done : journal_state::ready, n, n));
    } else if (open && flash_journal_goes_back(o)) {
        o.journal.post_before();
    }
    o.journal_closed = true;
    if (o.journal.flushed() != o.journal.posted() && !o.journal.failed()) {
        return;
    }
    uint8_t passed = kGatePassed;
    if (flash_whole(o)) {
        o.gate.compare_exchange_strong(passed, kGateOpen,
                                       std::memory_order_release);
    }
    closing_told(s, o, e, now_us);
    o.closing_held = held;
    if (written || !held) {
        if (!own_leave(s, o, e, now_us)) {
            return;
        }
    } else {
        o.own = own_step::left;
    }
    if (held) {
        e->chans[o.channel].part_written = true;
        s->part_written.fetch_or(1u << o.channel);
    } else if (o.recover) {
        s->part_written.fetch_and(~(1u << o.channel));
    }
    if (o.closing_left_us == 0 && e->aside_due) {
        return;
    }
    if (closing_due(s, o, e, now_us) || codes_after(s, o, e, now_us) ||
        word_owed(s, o)) {
        return;
    }
    flash_report(s, o, written, held);
    if (!held) {
        ecuio_engine_session_returned(e, o.channel);
    }
    e->operation_hold = false;
    e->closing_quiet = false;
    const uint32_t end = flash_end_code(o);
    char words[sizeof o.view.words];
    flash_words(o, end, words, sizeof words);
    o.r.nrc = f.result == flash_end::none ? o.r.nrc : f.nrc;
    end_run(s, o, end, words, now_us);
}

/* A 21 to the flash's request: the same bytes again after the gap, or
 * past the ceiling, or on a cancel, the machine's refusal */
inline void flash_busy(session_run& o, int64_t now_us)
{
    if (!o.busy || o.out) {
        return;
    }
    if (o.r.at != run_stage::flash) {
        busy_step(o, now_us);
        return;
    }
    o.busy = false;
    if (!o.cancel.load(std::memory_order_relaxed) && retry_left(o, now_us)) {
        o.resend = true;
        o.pause_until_us = now_us + kBusyGapUs;
        return;
    }
    flash_busy_refused(o.f);
}

inline void quiet_begin(ecuio_session_t* s, session_run& o,
                        ecuio_request_engine* e, const run_request& q,
                        int64_t now_us)
{
    aside_kept(s, o, e, q.bytes[0], q.bytes[1]);
    ecuio_engine_session_taken(e, o.channel);
    o.quiet_out = true;
    o.quiet_first_us = now_us;
    o.quiet_next_us = o.p->helper.quiet_every_ms != 0
                          ? now_us + int64_t{o.p->helper.quiet_every_ms} * 1000
                          : 0;
}

inline bool entry_step(ecuio_session_t* s, session_run& o,
                       ecuio_request_engine* e, int64_t now_us)
{
    if (o.pause_until_us > now_us) {
        return false;
    }
    o.pause_until_us = 0;
    if (o.resend) {
        resend(o, e, now_us);
        return true;
    }
    no_sink none;
    run_request q;
    const run_action a = next(o.r, q, none);
    if (a == run_action::send && q.functional) {
        quiet_begin(s, o, e, q, now_us);
        return true;
    }
    if (a == run_action::send) {
        o.last_q = q;
        offer(o, e, q, now_us);
        return true;
    }
    if (a != run_action::enter) {
        return false;
    }
    enter(s, o, e, now_us);
    return o.r.at != run_stage::enter;
}

/* One pass of a flash that is the worker's */
inline void drive_flash(ecuio_session_t* s, session_run& o,
                        ecuio_request_engine* e, int64_t now_us)
{
    run& r = o.r;
    ecuio_engine_talk_state& t = e->chans[o.channel].talk;
    if (o.cancel.load(std::memory_order_relaxed)) {
        if (r.at == run_stage::flash) {
            flash_cancel(o.f);
        } else {
            cancel(r);
        }
    }
    take_settled(o, e->chans[o.talk_at].talk);
    own_settle(o, e, now_us);
    flash_busy(o, now_us);
    drop_check(o, e, now_us);
    codes_drop(s, o, e, now_us);
    battery_step(s, o, now_us);
    const bool flash_held = r.at == run_stage::flash && (o.f.floor || o.out);
    volts_stop(o, flash_held);
    if (o.checking && o.v.first && r.at != run_stage::done) {
        check_step(s, o, e, now_us);
        volts_stop(o, flash_held);
    }
    functional_step(s, o, e, now_us);
    const bool reading_codes =
        !o.checking && r.at != run_stage::done && codes_before(s, o, e, now_us);
    while (!reading_codes && !o.checking && r.at != run_stage::done && !o.out &&
           !o.quiet_out && !t.offered && !t.out &&
           t.result.end == ecuio_talk_end::none) {
        if (r.before && !o.identity_judged) {
            o.identity_judged = true;
            judge_identity(o);
            continue;
        }
        if (r.at == run_stage::flash) {
            if (!flash_step(o, e, now_us)) {
                break;
            }
            continue;
        }
        if (!entry_step(s, o, e, now_us)) {
            break;
        }
    }
    log_status(s, o);
    if (r.at == run_stage::flash && o.f.at == flash_stage::done && !o.out) {
        stop(r, run_end::complete);
    }
    if (r.at == run_stage::done) {
        flash_finish(s, o, e, now_us);
    }
}

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_FLASH_H */
