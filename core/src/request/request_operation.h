// File/layer: core/src/request/request_operation.h | internal, C++17, Qt-free,
//             every platform, header-only
// Testing: UNIT: SessionOperationTest (test_core); HARNESS: the transports'
//          operation cases
//
// A requesting worker's half of a run (operation_session.h): the calls
// request_conversation.h makes for it on the worker's thread, beside a
// bound module's conversation. No worker's source names a run.
//
//   ecuio_operation::on_frame  after the engine took a frame: the answer
//                              that settled the run's talk goes to the
//                              machine as it came, so a chunk is copied
//                              once, into the sink's ring
//   ecuio_operation::on_pass   once a pass: an armed run taken, the
//                              cancel, the talk's settle, the sink's
//                              verdict, the machine's next request
//                              offered, the end
//   ecuio_operation::wait_us   bounds the worker's wait
//   ecuio_operation::on_close  at the worker's close
//
// What goes on the wire for a run:
//   - Every request is the machine's (operation_run.h), offered as a
//     talk: an identification read as a plain one, on the guest's own
//     list; a memory read as kind `read`, which the door holds to tier
//     3's read ceiling and which nothing else offers.
//   - While a run is under way the engine holds everything else
//     (ecuio_request_engine::operation_hold): each module's session and
//     its keep-alive go on, and a key.
//   - The session and the unlock are the conversation's: the entry is
//     the engine's own step, and an owed word goes through
//     ecuio_conversation_unlock, as an unlock call's does. A word owed
//     and never given ends uncounted, so its mark is settled.
//
// The worker allocates nothing here and waits for nothing: the sink's
// ring takes a chunk or the machine holds its next request.

#ifndef ECUIO_REQUEST_OPERATION_H
#define ECUIO_REQUEST_OPERATION_H

#include "request_flash.h"

namespace ecuio_operation {

/* entering it again would lock the level */
inline void session_kept(session_run& o, const ecuio_request_engine* e)
{
    const run& r = o.r;
    const ecuio_engine_channel& ch = e->chans[o.channel];
    if (!programming_of(*o.p) && r.session == ECUIO_STEP_SESSION_EXTENDED &&
        r.at != run_stage::enter && r.at != run_stage::done && !o.out &&
        ch.session_step != ECUIO_SESSION_STATE_ENTERED) {
        stop(o.r, run_end::session_lost);
    }
}

inline void kernel_bound(session_run& o)
{
    run& r = o.r;
    if (!hardware_listed(*o.p, false, r.ident_size, r.ident_value, nullptr, 0,
                         o.identity_words, sizeof o.identity_words)) {
        o.unlisted = true;
        stop(r, run_end::identity_unmatched);
    }
}

/* One pass of a run that is the worker's */
inline void drive(ecuio_session_t* s, session_run& o, ecuio_request_engine* e,
                  int64_t now_us)
{
    run& r = o.r;
    ecuio_engine_talk_state& t = e->chans[o.channel].talk;
    if (o.cancel.load(std::memory_order_relaxed)) {
        cancel(r);
    }
    take_settled(o, e->chans[o.talk_at].talk);
    closing_told(s, o, e, now_us);
    own_settle(o, e, now_us);
    busy_step(o, now_us);
    /* over the machine's complete too */
    const sink_state w = o.sink->state();
    if (!o.closed_sink && w != sink_state::writing &&
        (r.at != run_stage::done || r.result == run_end::complete)) {
        o.orphan = o.out && !o.fed;
        stop(r, run_end::file);
    }
    drop_check(o, e, now_us);
    codes_drop(s, o, e, now_us);
    battery_step(s, o, now_us);
    if ((o.v.refused_low || o.v.refused_high) && r.at != run_stage::done) {
        o.orphan = o.out && !o.fed;
        stop(r, o.v.refused_high && !o.v.refused_low ? run_end::voltage_high
                                                     : run_end::voltage_low);
    }
    if (o.checking && o.v.first && r.at != run_stage::done) {
        check_step(s, o, e, now_us);
    }
    functional_step(s, o, e, now_us);
    session_kept(o, e);
    const bool reading_codes =
        !o.checking && r.at != run_stage::done && codes_before(s, o, e, now_us);
    const bool paused = o.pause_until_us != 0 && now_us < o.pause_until_us;
    if (!paused) {
        o.pause_until_us = 0;
    }
    while (!paused && !reading_codes && !o.checking &&
           r.at != run_stage::done && !o.out && !o.quiet_out && !t.offered &&
           !t.out && t.result.end == ecuio_talk_end::none) {
        if (o.resend) {
            resend(o, e, now_us);
            continue;
        }
        if (binds_first(*o.p) && r.before && !o.identity_judged) {
            o.identity_judged = true;
            kernel_bound(o);
            continue;
        }
        run_request q;
        const run_action a = next(r, q, *o.sink);
        if (a == run_action::send && q.functional) {
            quiet_begin(s, o, e, q, now_us);
        } else if (a == run_action::send) {
            o.last_q = q;
            offer(o, e, q, now_us);
        } else if (a == run_action::leave && own_leave(s, o, e, now_us)) {
            left(r);
        } else if (a == run_action::enter) {
            enter(s, o, e, now_us);
            if (r.at == run_stage::enter || o.pause_until_us > now_us) {
                break;
            }
        } else {
            break; /* the leave runs; hold: the ring's room first; done */
        }
    }
    log_status(s, o);
    if (r.at == run_stage::done) {
        finish(s, o, e, now_us);
    }
}

/* the 50 02's P2* is in 10 ms */
inline void p2_star(session_run& o, const uint8_t* bytes, uint32_t len)
{
    if (o.own != own_step::entering || len < 6 || bytes[0] != 0x50 ||
        bytes[1] != ECUIO_STEP_SESSION_PROGRAMMING) {
        return;
    }
    const int64_t star_us =
        int64_t{static_cast<uint32_t>(bytes[4] << 8 | bytes[5])} * 10000 +
        kP2StarMarginUs;
    o.pending_us = (std::min)(star_us, int64_t{kPendingMostMs} * 1000);
}

enum class uds_reply : uint8_t { unsettled, answered, busy, left, pending };

inline uds_reply classify(const ecuio_engine_channel& ch, uint8_t sid,
                          const uint8_t* bytes, uint32_t len)
{
    const ecuio_talk_end end = ch.talk.result.end;
    const bool refused3 = end == ecuio_talk_end::refused && len == 3;
    if (refused3 && bytes[2] == ECUIO_NRC_BUSY_REPEAT_REQUEST) {
        return uds_reply::busy;
    }
    if (refused3 && (bytes[2] == ECUIO_NRC_NOT_IN_ACTIVE_SESSION ||
                     bytes[2] == ECUIO_NRC_SUBFUNCTION_NOT_IN_ACTIVE_SESSION)) {
        return uds_reply::left;
    }
    if (end == ecuio_talk_end::answered || end == ecuio_talk_end::refused) {
        return uds_reply::answered;
    }
    if (ch.talk.out && uds_pending_for(sid, bytes, len)) {
        return uds_reply::pending;
    }
    return uds_reply::unsettled;
}

inline bool settles(uds_reply k)
{
    return k != uds_reply::unsettled && k != uds_reply::pending;
}

// trap: the engine put the talk's deadline one pending wait after this frame
inline uint32_t pending_waited_ms(const ecuio_engine_channel& ch)
{
    const int64_t waited_us = ch.deadline_us -
                              ecuio_engine_pending_wait_us(ch, ch.outstanding) -
                              ch.sent_us;
    return waited_us > 0 ? static_cast<uint32_t>(waited_us / 1000) : 0;
}

inline void on_run_frame(session_run& o, const ecuio_engine_channel& ch,
                         uds_reply k, const uint8_t* bytes, uint32_t len)
{
    if (settles(k)) {
        o.fed = true;
        o.busy_since_us = 0;
        o.slowest_us = (std::max)(o.slowest_us, ch.heard_us - ch.sent_us);
        wire_answered(o.hg, *o.p, bytes, len);
        if (k == uds_reply::left && !may_go_unread(o.r)) {
            stop(o.r, run_end::session_lost, bytes[2]);
        } else {
            feed(o, bytes, len, 0);
        }
    } else if (k == uds_reply::pending) {
        feed(o, bytes, len, pending_waited_ms(ch));
    }
}

inline void late_clear_line(ecuio_session_t* s, const session_run& o,
                            const ecuio_request_engine* e, uint32_t c,
                            const uint8_t* bytes, uint32_t len)
{
    const bool negative = bytes[0] == ECUIO_NEGATIVE_RESPONSE;
    if (negative && len < 3) {
        return;
    }
    const uint8_t sid =
        negative ? bytes[1] : static_cast<uint8_t>(bytes[0] - 0x40);
    const bool open = (o.out && c == o.talk_at && o.sid == sid) ||
                      (e->functional_sid == sid &&
                       functional_answer_owed(o, e, c, e->chans[c].heard_us));
    if ((sid != ECUIO_CLEAR_SERVICE && sid != ECUIO_CLEAR_UDS_SERVICE) ||
        open) {
        return;
    }
    char* line = log_slot(s);
    if (line == nullptr) {
        return;
    }
    const size_t size = sizeof *s->run_lines.text;
    const char* const stage = o.clear_by_codes ? "codes" : "closing";
    const unsigned rx = module_rx_of(s, c);
    switch (len) {
    case 1:
        std::snprintf(line, size, "run %s  %X  %02X  late: no request open",
                      stage, rx, unsigned{bytes[0]});
        break;
    case 2:
        std::snprintf(line, size,
                      "run %s  %X  %02X %02X  late: no request open", stage, rx,
                      unsigned{bytes[0]}, unsigned{bytes[1]});
        break;
    default:
        std::snprintf(line, size,
                      "run %s  %X  %02X %02X %02X  late: no request open",
                      stage, rx, unsigned{bytes[0]}, unsigned{bytes[1]},
                      unsigned{bytes[2]});
        break;
    }
}

/* After the engine took a frame on channel c */
inline void on_frame(ecuio_session_t* s, const ecuio_request_engine* e,
                     uint32_t c, const uint8_t* bytes, uint32_t len)
{
    session_run* o = s->operation_live.load(std::memory_order_acquire);
    // trap: the stage first: outside kStageRunning the caller may be arming o
    if (o == nullptr ||
        o->stage.load(std::memory_order_acquire) != kStageRunning || len == 0) {
        return;
    }
    late_clear_line(s, *o, e, c, bytes, len);
    if (c != o->talk_at || !o->out || o->fed || o->orphan) {
        return;
    }
    if (o->own_out) {
        p2_star(*o, bytes, len);
        return;
    }
    if (o->closing_out) {
        closing_frame(*o, bytes, len);
        return;
    }
    const ecuio_engine_channel& ch = e->chans[c];
    const uds_reply k = classify(ch, o->sid, bytes, len);
    if (o->checking) {
        if (settles(k)) {
            o->fed = true;
            check_reply(o->k, bytes, len);
        }
    } else if (k == uds_reply::busy) {
        o->fed = true;
        o->busy = true;
    } else if (o->r.at != run_stage::flash) {
        on_run_frame(*o, ch, k, bytes, len);
    } else if (settles(k)) {
        o->fed = true;
        o->busy_since_us = 0;
        flash_reply(o->f, bytes, len);
    } else if (k == uds_reply::pending) {
        flash_reply(o->f, bytes, len);
    }
}

inline void refuse_unsent(ecuio_session_t* s, session_run& o, int64_t now_us)
{
    stop(o.r, run_end::complete);
    if (flash_journal_goes_back(o)) {
        o.journal.post_before();
    }
    o.journal.close(!o.recover);
    o.journal_closed = true;
    if (ecuio_bound_channel* b = ecuio_bound_channel_of(s, o.channel)) {
        drop_word(*b, o);
    }
    end_run(s, o, ECUIO_OPERATION_END_OUTSIDE_PLAN,
            "a sector the run would write isn't its plan's, or its memory "
            "map doesn't allow it: nothing was sent",
            now_us);
}

/* before the conversations' step: none asks in the arming pass */
inline void take_armed(ecuio_session_t* s, ecuio_request_engine* e,
                       int64_t now_us)
{
    session_run* o = s->operation_live.load(std::memory_order_acquire);
    if (o == nullptr ||
        o->stage.load(std::memory_order_acquire) != kStageArmed) {
        return;
    }
    begin(o->r, *o->p, e->write_max, o->recover);
    if (o->recover) {
        flash_begin_from(o->f, *o->p, e->write_max, o->recover_sectors,
                         o->restore ? o->src.bytes.data() : nullptr);
    } else {
        flash_begin(o->f, *o->p, e->write_max,
                    o->restore ? o->src.bytes.data() : nullptr);
    }
    if (o->p->has_flash && o->f.result == flash_end::outside_plan) {
        refuse_unsent(s, *o, now_us);
        return;
    }
    if (o->p->has_flash) {
        flash_read_back_plan(o->f, s->conversation->operations);
    }
    const bool held = (o->recover && o->recover_before.mark.erased != 0) ||
                      e->chans[o->channel].part_written;
    if (o->recover) {
        e->chans[o->channel].part_written = false;
    }
    o->pause_until_us = 0;
    o->hg = helper_gate{};
    o->journal_closed = false;
    o->identity_judged = false;
    o->unlisted = false;
    check_begin(o->k, check_engine_of(e, o->channel), o->channel, false);
    o->k.erased = held && ecuio_engine_clear_rpm_module(e) == o->channel
                      ? o->channel
                      : UINT32_MAX;
    o->k.stops_moving = o->write;
    o->checking = true;
    o->talk_at = o->channel;
    o->own = own_step::none;
    o->own_out = false;
    o->own_aside = false;
    o->own_end = ecuio_talk_result{};
    o->v = volts{};
    o->v.write = o->write;
    o->v.ram_only = kernel_read(*o->p);
    o->volts_asked = 0;
    o->volts_at_us = 0;
    o->volts_step = 0;
    o->quiet_out = false;
    o->quiet_first_us = 0;
    o->quiet_next_us = 0;
    o->keep_at_us = 0;
    o->pending_us = 0;
    o->slowest_us = 0;
    o->timing_logged = false;
    o->delay_waited = false;
    o->unlock_paused = false;
    o->step_paused = false;
    o->entry_first_us = 0;
    o->busy_since_us = 0;
    o->busy = false;
    o->resend = false;
    o->began_us = now_us;
    e->operation_hold = true;
    e->closing_quiet = false;
    for (uint32_t c = 0; c < e->chan_count; ++c) {
        e->chans[c].closing_visit = false;
        e->chans[c].closing_visited = false;
        e->chans[c].closing_unopened = false;
    }
    ecuio_session_talk* t = s->talk.get();
    for (uint32_t k = 0; t != nullptr && k < t->count; ++k) {
        ecuio_conversation_hold(&t->bound[k].conversation, e);
    }
    if (session_wanted(o->r) == ECUIO_STEP_SESSION_PROGRAMMING) {
        ecuio_engine_session_taken(e, o->channel);
    }
    record_line(s, *o, ECUIO_OPERATION_END_NONE);
    o->stage.store(kStageRunning, std::memory_order_release);
}

/* Once a pass, after the conversations' own step */
inline void on_pass(ecuio_session_t* s, ecuio_request_engine* e, int64_t now_us)
{
    session_run* o = s->operation_live.load(std::memory_order_acquire);
    if (o == nullptr ||
        o->stage.load(std::memory_order_acquire) != kStageRunning) {
        return;
    }
    const uint32_t c = o->channel;
    if (o->p->has_flash) {
        drive_flash(s, *o, e, now_us);
    } else {
        drive(s, *o, e, now_us);
    }
    // trap: past kStageEnded the caller may arm the next run, so o is not read
    if (o->stage.load(std::memory_order_relaxed) != kStageRunning) {
        e->chans[c].run_entry = false;
        return;
    }
    if (o->r.at == run_stage::done) {
        e->chans[c].run_entry = false;
    }
    publish(s, *o);
}

/* The wait until a run next has a step to take, from now (INT64_MAX for
 * none): now for an armed run and a settled talk, never while its talk
 * is out, else the poll */
inline int64_t wait_us(ecuio_session_t* s, const ecuio_request_engine* e,
                       int64_t now_us)
{
    const session_run* o = s->operation_live.load(std::memory_order_acquire);
    if (o == nullptr) {
        return INT64_MAX;
    }
    const uint8_t stage = o->stage.load(std::memory_order_acquire);
    if (stage == kStageArmed) {
        return 0;
    }
    if (stage != kStageRunning) {
        return INT64_MAX;
    }
    const int64_t pause = o->pause_until_us == 0 ? INT64_MAX
                          : o->pause_until_us > now_us
                              ? o->pause_until_us - now_us
                              : 0;
    const int64_t burst = o->quiet_next_us == 0 ? INT64_MAX
                          : o->quiet_next_us > now_us
                              ? o->quiet_next_us - now_us
                              : 0;
    const int64_t every_us = int64_t{o->p->helper.keepalive_ms} * 1000;
    const int64_t keep_at = o->keep_at_us + (o->out ? every_us / 4 : 0);
    const int64_t kept = o->keep_at_us == 0 ? INT64_MAX
                         : keep_at > now_us ? keep_at - now_us
                                            : 0;
    const int64_t keep = (std::min)((std::min)(pause, burst),
                                    flash_keep_held(*o, e, every_us, now_us)
                                        ? INT64_MAX
                                        : kept);
    if (o->out) {
        return e->chans[o->talk_at].talk.result.end != ecuio_talk_end::none
                   ? 0
                   : keep;
    }
    return (std::min)(kPollUs, keep);
}

/* At the worker's close: a word owed and never given, an armed run's
 * too, ends uncounted, so the conversations' end settles it. The run's
 * own end is the close's (ecuio_operation_closed), once the worker has
 * joined. */
inline void on_close(ecuio_session_t* s, ecuio_request_engine* e)
{
    session_run* o = s->operation_live.load(std::memory_order_acquire);
    const uint8_t stage =
        o == nullptr ? kStageIdle : o->stage.load(std::memory_order_acquire);
    if (stage != kStageArmed && stage != kStageRunning) {
        return;
    }
    e->operation_hold = false;
    e->closing_quiet = false;
    e->chans[o->channel].run_entry = false;
    e->chans[o->channel].part_written =
        e->chans[o->channel].part_written || flash_held_now(*o);
    ecuio_engine_session_returned(e, o->channel);
    if (ecuio_bound_channel* b = ecuio_bound_channel_of(s, o->channel)) {
        drop_word(*b, *o);
    }
}

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_OPERATION_H */
