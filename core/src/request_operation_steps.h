#ifndef ECUIO_REQUEST_OPERATION_STEPS_H
#define ECUIO_REQUEST_OPERATION_STEPS_H

#include "conversation_bind.h"
#include "conversation_publish.h"
#include "host_awake.h"
#include "operation_session.h"
#include "recorder.h"
#include "request_operation_codes.h"
#include "request_engine.h"
#include "request_operation_view.h"
#include "session.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace ecuio_operation {

static_assert(ECUIO_STEP_SESSION_EXTENDED == ECUIO_SESSION_EXTENDED,
              "a step's extended session is the engine's own entry");

constexpr uint8_t kEcuReset = 0x11;
constexpr uint8_t kHardReset = 0x01;

inline void run_entered(session_run& o)
{
    o.hg = helper_gate{};
    entered(o.r);
}

/* The view follows the machine: taken under the lock only when it moved.
 * The worker alone writes the view while the run is its own, so it reads
 * its own fields without the lock. */
inline void publish(ecuio_session_t* s, session_run& o)
{
    const uint32_t phase = o.p->has_flash ? flash_phase_of(o) : phase_of(o);
    const bool reading = phase == ECUIO_OPERATION_PHASE_READING;
    const uint64_t done = o.p->has_flash ? o.f.written : o.r.handed;
    const auto sectors_done = static_cast<uint16_t>(o.f.done_sectors);
    const uint32_t pass = reading ? 1 : 0;
    const size_t steps = o.p->steps.size();
    const uint32_t step =
        o.r.step < steps ? o.r.step : static_cast<uint32_t>(steps - 1);
    ecuio_operation_state_t& v = o.view;
    const uint32_t checks = checks_of(o);
    if (v.phase == phase && v.pass == pass && v.step == step &&
        v.bytes_done == done && v.sectors_done == sectors_done &&
        v.checks == checks && v.volts_mv == o.v.mv &&
        v.volts_min_mv == o.v.min_mv &&
        v.routine_status_given == uint8_t{o.r.h.status_given} &&
        v.routine_status == o.r.h.status) {
        return;
    }
    const std::lock_guard<std::mutex> lock(s->support_mutex);
    v.routine_status = o.r.h.status;
    v.routine_status_given = o.r.h.status_given ? 1 : 0;
    v.phase = phase;
    v.pass = pass;
    v.step = step;
    v.bytes_done = done;
    v.sectors_done = sectors_done;
    v.checks = checks;
    v.volts_mv = o.v.mv;
    v.volts_min_mv = o.v.min_mv;
    v.rpm = static_cast<uint16_t>(o.k.rpm);
    v.kmh = static_cast<uint16_t>(o.k.kmh);
}

inline void record_envelope(ecuio_session_t* s, const session_run& o)
{
    ecuio_record_envelope(s->record_link.get(), o.p->rx_id,
                          o.v.has ? o.v.mv : 0u,
                          o.k.has_rpm ? static_cast<int32_t>(o.k.rpm) : -1,
                          o.k.has_kmh ? static_cast<int32_t>(o.k.kmh) : -1,
                          checks_of(o));
}

/* A recording's operation line for the run's start (end NONE) or end */
inline void record_line(ecuio_session_t* s, const session_run& o, uint32_t end)
{
    ecuio_record_operation(s->record_link.get(), o.p->id.c_str(), o.p->rx_id,
                           image_bytes(*o.p), end);
}

/* The run's end to the view, and the run back to the caller */
inline void end_run(ecuio_session_t* s, session_run& o, uint32_t end,
                    const char* words, int64_t now_us)
{
    if (o.codes_checks != 0) {
        record_envelope(s, o);
    }
    record_line(s, o, end);
    ecuio_bound_channel* b = ecuio_bound_channel_of(s, o.channel);
    if (b != nullptr) {
        ecuio_conversation_publish(s, *s->talk, *b, now_us);
    }
    char closing[sizeof o.view.words];
    closing_summary(s, o, closing, sizeof closing);
    char caused[sizeof o.view.words];
    codes_summary(o, caused, sizeof caused);
    const char* late = o.word_late ? "the unlock never ended: the module "
                                     "takes no other until it does"
                                   : "";
    if (o.held_awake) {
        o.held_awake = false;
        (void)ecuio_awake_core_hold(s, false);
    }
    o.src = restore_source{};
    {
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        ecuio_operation_state_t& v = o.view;
        v.phase = ECUIO_OPERATION_PHASE_DONE;
        v.end = end;
        v.pass = 0;
        v.bytes_done = o.p->has_flash ? o.f.written : o.r.handed;
        v.sectors_done = static_cast<uint16_t>(o.f.done_sectors);
        v.checks = checks_of(o);
        v.volts_mv = o.v.mv;
        v.volts_min_mv = o.v.min_mv;
        v.rpm = static_cast<uint16_t>(o.k.rpm);
        v.kmh = static_cast<uint16_t>(o.k.kmh);
        v.nrc = end == ECUIO_OPERATION_END_REFUSED ||
                        end == ECUIO_OPERATION_END_UNLOCK_REFUSED ||
                        end == ECUIO_OPERATION_END_RECOVERY_NEEDED
                    ? o.r.nrc
                    : uint8_t{0};
        if (end == ECUIO_OPERATION_END_SAVED) {
            std::memcpy(v.name, o.sink->name(), sizeof v.name);
        }
        size_t at = 0;
        for (const char* part : {words, static_cast<const char*>(closing), late,
                                 static_cast<const char*>(caused)}) {
            if (part[0] != '\0') {
                ecuio_append_text(v.words, sizeof v.words, at, "%s%s",
                                  at == 0 ? "" : "; ", part);
            }
        }
        v.words[at] = '\0';
        v.codes = o.codes_n;
        std::memcpy(o.codes_view, o.codes_list, sizeof o.codes_view);
        /* trap: a caller that sees the end may start the next run at once */
        o.stage.store(kStageEnded, std::memory_order_release);
    }
}

inline void let_settle(ecuio_bound_channel& b)
{
    b.hold_settle = false;
    if (b.settle_held) {
        b.settle_held = false;
        --b.ends_seen;
    }
}

/* A word owed and never given ends here with nothing counted: the
 * conversation's driver settles its mark as it does any word's end */
inline void drop_word(ecuio_bound_channel& b, session_run& o)
{
    if (!o.marked) {
        return;
    }
    if (o.word_given || b.settle_held) {
        o.word_given = true;
        let_settle(b);
        return;
    }
    o.word_given = true;
    b.hold_settle = false;
    ecuio_conversation_report& r = b.conversation.report;
    b.word_taken = o.p->level;
    r.level = o.p->level;
    r.unlock = ecuio_unlock_state::ended;
    r.nrc = 0;
    r.late = false;
    ++r.words_ended;
}

inline bool word_out(ecuio_session_t* s, const session_run& o)
{
    const ecuio_bound_channel* b = ecuio_bound_channel_of(s, o.channel);
    return b != nullptr && o.marked && o.word_given &&
           b->conversation.report.words_ended == o.ends_at;
}

constexpr int64_t kWordLongestUs =
    2 * ECUIO_ENGINE_PENDING_WAIT_US + ECUIO_KEY_WINDOW_MAX_US;

inline bool word_waits(ecuio_session_t* s, session_run& o, int64_t now_us)
{
    if (!word_out(s, o)) {
        o.word_late = false;
        return false;
    }
    if (o.word_wait_us == 0) {
        o.word_wait_us = now_us;
    }
    o.word_late = now_us - o.word_wait_us >= kWordLongestUs;
    return !o.word_late;
}

/* trap: a start right after the end must see the dropped word told */
inline bool word_owed(ecuio_session_t* s, session_run& o)
{
    ecuio_bound_channel* b = ecuio_bound_channel_of(s, o.channel);
    if (b == nullptr) {
        return false;
    }
    drop_word(*b, o);
    return b->conversation.report.words_ended != b->ends_seen;
}

constexpr int64_t kSilenceMostUs = ECUIO_ENGINE_S3_US / 2;

inline int64_t silence_wait_us(const session_run& o)
{
    return (std::min)(answer_wait_us(o), kSilenceMostUs);
}

inline bool retry_left(session_run& o, int64_t now_us)
{
    if (o.busy_since_us == 0) {
        o.busy_since_us = now_us;
    }
    const int64_t most =
        o.p->retry_ms != 0 ? int64_t{o.p->retry_ms} * 1000 : answer_wait_us(o);
    return now_us - o.busy_since_us < most;
}

/* A request of the run's own session offered as the channel's talk */
inline bool offer_own(session_run& o, ecuio_request_engine* e, uint8_t sid,
                      uint8_t sub, int64_t now_us)
{
    const uint8_t pdu[2] = {sid, sub};
    ecuio_talk_request t;
    t.pdu = pdu;
    t.len = 2;
    t.echo = 2;
    t.kind = ecuio_talk_kind::session;
    t.pending_us = static_cast<int32_t>(o.pending_us);
    if (ecuio_engine_offer_talk(e, o.channel, t, now_us) !=
        ecuio_talk_offer::taken) {
        return false;
    }
    o.out = true;
    o.own_out = true;
    o.talk_at = o.channel;
    o.sid = sid;
    return true;
}

/* The own session's entry, settled: the engine is handed the session it
 * entered, or the run ends before its first request */
inline void own_settle(session_run& o, ecuio_request_engine* e, int64_t now_us)
{
    if (o.own != own_step::entering || o.own_out) {
        return;
    }
    const ecuio_talk_end end = o.own_end.end;
    if (end == ecuio_talk_end::answered) {
        ecuio_engine_session_handed(e, o.channel, now_us);
        o.own = own_step::entered;
        o.busy_since_us = 0;
        return;
    }
    const bool silent =
        end == ecuio_talk_end::unanswered &&
        now_us - o.entry_first_us < int64_t{o.p->entry_wait_ms} * 1000;
    const bool busy = end == ecuio_talk_end::refused &&
                      o.own_end.nrc == ECUIO_NRC_BUSY_REPEAT_REQUEST &&
                      retry_left(o, now_us);
    if (o.r.at == run_stage::enter && (silent || busy)) {
        o.own = own_step::none;
        o.pause_until_us = busy ? now_us + kBusyGapUs : 0;
        return;
    }
    o.own = own_step::tried;
    ecuio_engine_session_taken(e, o.channel);
    if (o.r.at == run_stage::enter) {
        not_entered(o.r,
                    end == ecuio_talk_end::refused  ? run_end::refused
                    : end == ecuio_talk_end::unsent ? run_end::link_lost
                                                    : run_end::no_answer,
                    o.own_end.nrc);
    }
}

constexpr uint8_t kFunctionalReset[2] = {kEcuReset, 0x80 | kHardReset};

inline bool functional_reset(ecuio_session_t* s, session_run& o,
                             ecuio_request_engine* e)
{
    if (o.own == own_step::entered || o.own == own_step::tried) {
        if (!e->aside_due) {
            aside_bytes(s, o, e, kFunctionalReset, sizeof kFunctionalReset);
            o.own = own_step::leaving;
            o.own_aside = true;
            e->closing_quiet = true;
        }
        return false;
    }
    if (o.own == own_step::leaving && o.own_aside) {
        if (e->aside_due) {
            return false;
        }
        o.own_aside = false;
        e->chans[o.channel].run_left = false;
        ecuio_engine_session_returned(e, o.channel);
        o.own = own_step::left;
        o.closing_need_quiet = !e->aside_failed;
        o.closing_restarting = true;
    }
    return true;
}

/* The own session left at the run's end, whatever the end: the plan's
 * routine, then its leave once nothing else is out, their answers not
 * judged. True once nothing is left to leave. */
inline bool own_leave(ecuio_session_t* s, session_run& o,
                      ecuio_request_engine* e, int64_t now_us)
{
    if (o.own == own_step::entered && closing_routine(o, e, now_us)) {
        return false;
    }
    if (o.p->leave == ECUIO_OPERATION_LEAVE_FUNCTIONAL_RESET) {
        return functional_reset(s, o, e);
    }
    const bool reset = o.p->leave == ECUIO_OPERATION_LEAVE_RESET;
    if (o.own == own_step::entered || o.own == own_step::tried) {
        if (offer_own(o, e, reset ? kEcuReset : ECUIO_SESSION_CONTROL,
                      reset ? kHardReset : ECUIO_SESSION_DEFAULT, now_us)) {
            o.own = own_step::leaving;
            e->closing_quiet = true;
        }
        return false;
    }
    if (o.own == own_step::leaving) {
        e->chans[o.channel].run_left =
            o.own_end.end == ecuio_talk_end::answered && !routine_restarts(o);
        ecuio_engine_session_returned(e, o.channel);
        o.own = own_step::left;
        o.closing_need_quiet = (reset || routine_restarts(o)) &&
                               o.own_end.end == ecuio_talk_end::answered;
        o.closing_restarting =
            o.closing_need_quiet || o.own_end.end == ecuio_talk_end::unanswered;
    }
    return true;
}

inline void step_pause(session_run& o, int64_t now_us)
{
    if (o.p->step_pause_ms != 0 && !o.step_paused) {
        o.step_paused = true;
        o.pause_until_us = now_us + int64_t{o.p->step_pause_ms} * 1000;
    }
}

inline int64_t seed_again_us(const ecuio_bound_channel& b, const session_run& o,
                             int64_t now_us)
{
    const ecuio_conversation& v = b.conversation;
    if (v.report.nrc != ecuio_security::kNrcDelayNotExpired) {
        return now_us + kBusyGapUs;
    }
    const uint32_t k = ecuio_security::find_level(v.access, o.p->level);
    const int64_t until =
        k < v.access.count ? v.access.levels[k].wait_until_us : 0;
    const int64_t star = answer_wait_us(o);
    return (std::max)(until, now_us + (until > now_us ? kBusyGapUs : star));
}

inline void log_delay(ecuio_session_t* s, int64_t wait_us)
{
    if (char* line = log_slot(s)) {
        std::snprintf(line, sizeof s->run_lines.text[0],
                      "run unlock  7F 27 37: the seed is asked again after the "
                      "module's delay, %lld ms",
                      static_cast<long long>(wait_us / 1000));
    }
}

inline void log_late(ecuio_session_t* s)
{
    if (char* line = log_slot(s)) {
        std::snprintf(line, sizeof s->run_lines.text[0],
                      "run unlock  the key's window ran out before it went "
                      "(nothing reached the module): the seed was asked "
                      "again once");
    }
}

inline void word_end(ecuio_session_t* s, ecuio_bound_channel& b, session_run& o,
                     int64_t now_us)
{
    const ecuio_conversation_report& r = b.conversation.report;
    const ecuio_unlock_state u = r.unlock;
    const bool delayed = ecuio_conversation_seed_retried(r) &&
                         r.nrc == ecuio_security::kNrcDelayNotExpired &&
                         !o.delay_waited;
    if (r.late) {
        log_late(s);
    }
    if (u == ecuio_unlock_state::unlocked) {
        ++o.unlocks;
    }
    if (u == ecuio_unlock_state::unlocked ||
        u == ecuio_unlock_state::already_unlocked) {
        b.hold_settle = false;
        b.settle_held = false;
        o.busy_since_us = 0;
        run_entered(o);
        step_pause(o, now_us);
    } else if (delayed) {
        o.delay_waited = true;
        o.busy_since_us = 0;
        o.word_given = false;
        o.word_again = true;
        o.pause_until_us = seed_again_us(b, o, now_us);
        log_delay(s, o.pause_until_us - now_us);
    } else if (ecuio_conversation_seed_retried(r) && retry_left(o, now_us) &&
               retry_left(o, seed_again_us(b, o, now_us))) {
        o.word_given = false;
        o.word_again = true;
        o.pause_until_us = seed_again_us(b, o, now_us);
    } else {
        let_settle(b);
        not_entered(o.r, run_end::unlock_refused, r.nrc);
    }
}

inline void give_word(ecuio_bound_channel& b, session_run& o, int64_t now_us)
{
    ecuio_conversation& v = b.conversation;
    if (o.p->unlock_pause_ms != 0 && !o.unlock_paused) {
        o.unlock_paused = true;
        o.pause_until_us = now_us + int64_t{o.p->unlock_pause_ms} * 1000;
        return;
    }
    const uint32_t k = ecuio_security::find_level(v.access, o.p->level);
    const int64_t until =
        k < v.access.count ? v.access.levels[k].wait_until_us : 0;
    if (until > now_us && o.busy_since_us != 0) {
        if (retry_left(o, until)) {
            o.pause_until_us = until;
            return;
        }
        o.word_given = true;
        let_settle(b);
        not_entered(o.r, run_end::unlock_refused,
                    ecuio_security::kNrcDelayNotExpired);
        return;
    }
    o.ends_at = v.report.words_ended;
    if (ecuio_conversation_unlock(&v, o.p->level)) {
        b.word_taken = o.p->level;
        b.hold_settle = true;
        o.word_given = true;
        if (o.word_again) {
            o.word_again = false;
            b.words_given.fetch_add(1);
        }
    } else {
        o.word_given = false;
        drop_word(b, o);
        not_entered(o.r, run_end::unlock_refused);
    }
}

inline void enter_own(session_run& o, ecuio_request_engine* e, int64_t now_us)
{
    if (o.entry_first_us == 0) {
        o.entry_first_us = now_us;
    }
    if (offer_own(o, e, ECUIO_SESSION_CONTROL, ECUIO_STEP_SESSION_PROGRAMMING,
                  now_us)) {
        o.own = own_step::entering;
    } else {
        not_entered(o.r, run_end::link_lost);
    }
}

/* The machine's enter: the plan's session entered through the engine's
 * own step, then its level open. A level found open costs no attempt; a
 * locked one is opened only by the word the start saved a mark for, and
 * a word that ends any other way than unlocked ends the run. */
inline void enter(ecuio_session_t* s, session_run& o, ecuio_request_engine* e,
                  int64_t now_us)
{
    ecuio_bound_channel* b = ecuio_bound_channel_of(s, o.channel);
    if (b == nullptr ||
        b->conversation.report.state != ecuio_conversation_state::talking) {
        not_entered(o.r, run_end::unlock_refused);
        return;
    }
    if (o.entering_us == 0) {
        o.entering_us = now_us;
    }
    ecuio_engine_channel& ch = e->chans[o.channel];
    const bool programming =
        session_wanted(o.r) == ECUIO_STEP_SESSION_PROGRAMMING;
    ch.run_entry = false;
    if (!programming && ch.session_step != ECUIO_SESSION_STATE_ENTERED) {
        if (ecuio_engine_session_enter(e, o.channel) &&
            now_us - o.entering_us <= kEnterMostUs) {
            ch.run_entry = true;
            return;
        }
        if (ch.session_step == ECUIO_SESSION_STATE_UNANSWERED) {
            not_entered(o.r, run_end::no_answer);
        } else if (ch.session_step == ECUIO_SESSION_STATE_REFUSED) {
            not_entered(o.r, run_end::refused, ch.session_nrc);
        } else {
            not_entered(o.r, run_end::session_lost);
        }
        return;
    }
    if (!programming && binds_first(*o.p)) {
        run_entered(o);
        return;
    }
    if (programming && o.own == own_step::none) {
        enter_own(o, e, now_us);
        return;
    }
    if (o.word_given) {
        if (b->conversation.report.words_ended != o.ends_at) {
            word_end(s, *b, o, now_us);
        }
        return;
    }
    const ecuio_conversation& v = b->conversation;
    const uint32_t k = ecuio_security::find_level(v.access, o.p->level);
    const bool open = k < v.access.count && v.access.levels[k].unlocked;
    if (o.marked) {
        give_word(*b, o, now_us);
    } else if (open) {
        run_entered(o);
        step_pause(o, now_us);
    } else {
        not_entered(o.r, run_end::unlock_refused);
    }
}

/* The run's talk, settled: the one-shot is free again. An end that came
 * with no frame is told here: a wait run out, or a write that failed. */
inline void take_settled(session_run& o, ecuio_engine_talk_state& t)
{
    ecuio_talk_result res;
    if (!o.out || !ecuio_engine_talk_take(t, &res)) {
        return;
    }
    o.out = false;
    if (o.closing_out) {
        o.closing_out = false;
        o.fed = false;
        o.orphan = false;
        o.closing_stopped =
            res.end == ecuio_talk_end::unsent && o.ask == closing_ask::none;
        o.closing_end = res;
        o.closing_told = false;
        return;
    }
    if (o.own_out) {
        o.own_out = false;
        o.fed = false;
        o.orphan = false;
        o.own_end = res;
        return;
    }
    const bool told = o.fed || o.orphan;
    o.fed = false;
    o.orphan = false;
    if (told || o.r.at == run_stage::done) {
        return;
    }
    if (o.checking) {
        check_silence(o.k);
    } else if (o.r.at == run_stage::flash) {
        flash_silence(o.f);
    } else if (res.end == ecuio_talk_end::unsent) {
        stop(o.r, run_end::link_lost);
    } else {
        silence(o.r);
    }
}

/* The machine's request offered as the channel's talk */
inline void offer(session_run& o, ecuio_request_engine* e, const run_request& q,
                  int64_t now_us)
{
    const uint8_t* pdu = q.wide != nullptr ? q.wide : q.bytes;
    if (!wire_ok(o.hg, *o.p, pdu, q.wide != nullptr ? q.wide_size : q.size,
                 o.r.at == run_stage::closing, flash_erase_out(o.f))) {
        stop(o.r, run_end::outside_plan);
        return;
    }
    const bool ident = !q.write && pdu[0] == 0x22;
    const bool poll = !q.write && pdu[0] == 0x3E;
    ecuio_talk_request t;
    t.pdu = pdu;
    t.len = q.wide != nullptr ? q.wide_size : q.size;
    t.echo = ident ? uint8_t{3} : poll ? uint8_t{2} : uint8_t{1};
    t.kind = q.write ? ecuio_talk_kind::write
             : ident ? ecuio_talk_kind::plain
             : poll  ? ecuio_talk_kind::session
                     : ecuio_talk_kind::read;
    t.pending_us = static_cast<int32_t>(o.pending_us);
    // trap: a 63 names no address: a late one answers the next 23
    t.wait_us = poll ? 0 : static_cast<int32_t>(silence_wait_us(o));
    if (ecuio_engine_offer_talk(e, o.channel, t, now_us) ==
        ecuio_talk_offer::taken) {
        o.out = true;
        o.talk_at = o.channel;
        o.sid = pdu[0];
    } else {
        stop(o.r, run_end::link_lost); /* the start judged every request */
    }
}

inline const char* reading(char (&out)[12], int64_t n)
{
    if (n < 0) {
        std::snprintf(out, sizeof out, "-");
    } else {
        std::snprintf(out, sizeof out, "%u", static_cast<unsigned>(n));
    }
    return out;
}

inline void log_envelope(ecuio_session_t* s, const session_run& o)
{
    const uint32_t checks = checks_of(o);
    const int32_t rpm = o.k.has_rpm ? static_cast<int32_t>(o.k.rpm) : -1;
    const int32_t kmh = o.k.has_kmh ? static_cast<int32_t>(o.k.kmh) : -1;
    const int64_t mv = o.v.has ? int64_t{o.v.mv} : -1;
    record_envelope(s, o);
    char* line = log_slot(s);
    if (line == nullptr) {
        return;
    }
    char a[12];
    char b[12];
    char c[12];
    std::snprintf(line, sizeof s->run_lines.text[0],
                  "run envelope  %X  battery %s mV  rpm %s  km/h %s  "
                  "checks %X",
                  static_cast<unsigned>(o.p->rx_id), reading(a, mv),
                  reading(b, rpm), reading(c, kmh),
                  static_cast<unsigned>(checks));
}

inline void log_dfi(ecuio_session_t* s, const session_run& o)
{
    if (o.p->has_kernel && o.p->helper.dfi != 0) {
        if (char* line = log_slot(s)) {
            std::snprintf(line, sizeof s->run_lines.text[0],
                          "run helper  dfi %02X: the plugin's claim, unchecked",
                          static_cast<unsigned>(o.p->helper.dfi));
        }
    }
}

inline void log_status(ecuio_session_t* s, session_run& o)
{
    if (o.status_logged == o.r.h.starts) {
        return;
    }
    o.status_logged = o.r.h.starts;
    if (!o.r.h.status_given) {
        return;
    }
    if (char* line = log_slot(s)) {
        std::snprintf(line, sizeof s->run_lines.text[0],
                      "run helper  started, status %02X",
                      static_cast<unsigned>(o.r.h.status));
    }
}

inline void log_timing(ecuio_session_t* s, session_run& o)
{
    if (o.timing_logged || o.r.handed == 0) {
        return;
    }
    o.timing_logged = true;
    const auto ms = [](int64_t us) {
        return static_cast<unsigned>((std::min)(us / 1000, int64_t{99999}));
    };
    if (char* line = log_slot(s)) {
        std::snprintf(line, sizeof s->run_lines.text[0],
                      "run timing  slowest answer %u ms; silent at %u ms "
                      "(%s); read twice: %u",
                      ms(o.slowest_us), ms(silence_wait_us(o)),
                      o.pending_us != 0 ? "S3/2, the module's P2*"
                                        : "S3/2, ISO's P2*",
                      static_cast<unsigned>((std::min)(o.r.confirms, 9999u)));
    }
}

inline int64_t ready_most_us(const session_run& o)
{
    return o.p->entry_wait_ms != 0 ? int64_t{o.p->entry_wait_ms} * 1000
                                   : kEnterMostUs;
}

inline void ready_step(ecuio_session_t* s, session_run& o, int64_t now_us)
{
    const bool waiting = o.r.at == run_stage::ready;
    if (waiting && o.ready_from_us == 0) {
        o.ready_from_us = now_us;
    }
    const bool late =
        waiting && !o.out && now_us - o.ready_from_us >= ready_most_us(o);
    if (o.ready_from_us == 0 || (waiting && !late)) {
        return;
    }
    if (o.r.at == run_stage::done) {
        o.ready_from_us = 0;
        return;
    }
    const int64_t ms =
        (late ? ready_most_us(o) : now_us - o.ready_from_us) / 1000;
    if (char* line = log_slot(s)) {
        std::snprintf(line, sizeof s->run_lines.text[0],
                      late ? "run kernel  no answer to 3E 00 in %lld ms: "
                             "reading on"
                           : "run kernel  answered 3E 00 after %lld ms",
                      static_cast<long long>(ms));
    }
    o.ready_from_us = 0;
    ready_given_up(o.r);
}

inline void log_sag(ecuio_session_t* s, const session_run& o)
{
    if (char* line = log_slot(s)) {
        std::snprintf(line, sizeof s->run_lines.text[0],
                      "run battery  %u mV, under %u mV: the read goes on",
                      static_cast<unsigned>(o.v.mv),
                      static_cast<unsigned>(kDumpSagMv));
    }
}

/* The battery asked of the transport at the start, at each step's start
 * and every kVoltsEveryUs; an ask not served in kVoltsLateUs is no
 * reading. With no reading at the start the checks ask the engine
 * module's own. */
inline void battery_step(ecuio_session_t* s, session_run& o, int64_t now_us)
{
    ecuio_battery_slot& b = s->battery;
    volts& v = o.v;
    if (!b.source) {
        if (!v.first) {
            v.first = true;
            o.k.want_volts = true;
        }
        return;
    }
    const bool served = o.volts_asked != 0 && b.served == o.volts_asked;
    if (served ||
        (o.volts_asked != 0 && now_us - o.volts_at_us > kVoltsLateUs)) {
        if (served && b.got) {
            const bool sagged = v.sagged;
            volts_take(v, b.mv, v.first);
            if (v.sagged && !sagged) {
                log_sag(s, o);
            }
        }
        if (!v.first) {
            v.first = true;
            o.k.want_volts = !(served && b.got);
            v.refused_low =
                v.refused_low || (v.write && !v.ram_only && !(served && b.got));
        }
        o.volts_asked = 0;
    }
    const bool step_moved = !o.checking && o.r.step != o.volts_step;
    const bool due = o.volts_at_us == 0 || step_moved ||
                     now_us - o.volts_at_us >= kVoltsEveryUs;
    if (o.volts_asked == 0 && due && o.r.at != run_stage::done) {
        o.volts_step = o.r.step;
        o.volts_asked = ++b.want == 0 ? ++b.want : b.want;
        o.volts_at_us = now_us;
    }
}

/* A check's talk still waiting for its turn when the run has ended or the
 * checks' bound has passed is withdrawn, and what is left goes unread */
inline void drop_check(session_run& o, ecuio_request_engine* e, int64_t now_us)
{
    const bool late = now_us - o.began_us > kEnterMostUs;
    if (o.checking && o.out && (late || o.r.at == run_stage::done) &&
        ecuio_talk_withdraw(e->chans[o.talk_at].talk)) {
        o.out = false;
        check_give_up(o.k);
    }
}

/* The checks before the run, each a talk of its own on its module's
 * channel: one at a time, a busy channel asked again at the next pass */
inline void check_step(ecuio_session_t* s, session_run& o,
                       ecuio_request_engine* e, int64_t now_us)
{
    checks& k = o.k;
    check_request q;
    while (!o.out && k.result == check_end::none && check_next(k, q)) {
        ecuio_talk_request t;
        t.pdu = q.bytes;
        t.len = 2;
        t.echo = 2;
        t.kind = ecuio_talk_kind::check;
        const ecuio_talk_offer a =
            ecuio_engine_offer_talk(e, q.module, t, now_us);
        if (a == ecuio_talk_offer::taken) {
            o.out = true;
            o.talk_at = q.module;
            o.sid = q.bytes[0];
            return;
        }
        if (a == ecuio_talk_offer::busy) {
            return;
        }
        check_silence(k);
    }
    if (o.out) {
        return;
    }
    o.checking = false;
    if (k.has_volts) {
        volts_take(o.v, k.volts_mv, false);
        o.v.from_ecu = true;
    }
    log_envelope(s, o);
    log_dfi(s, o);
    if (k.result == check_end::engine_running) {
        stop(o.r, run_end::engine_running);
    } else if (k.result == check_end::moving && k.stops_moving) {
        stop(o.r, run_end::moving);
    }
}

/* The machine at its end: the copy sealed and the writer's word waited
 * for, or nothing kept. The hold ends with the last request. */
inline void finish(ecuio_session_t* s, session_run& o, ecuio_request_engine* e,
                   int64_t now_us)
{
    log_timing(s, o);
    const bool word = word_waits(s, o, now_us);
    if ((o.own == own_step::none || o.own == own_step::left) &&
        closing_done(o) && !word && codes_settled(o)) {
        e->operation_hold = false;
        e->closing_quiet = false;
    }
    if (o.out || word) {
        return; /* a talk given up is taken first: the slot is left free */
    }
    closing_told(s, o, e, now_us);
    if (!own_leave(s, o, e, now_us)) {
        return; /* the hold stands until the session is left */
    }
    if (o.closing_left_us == 0 && e->aside_due) {
        return;
    }
    if (closing_due(s, o, e, now_us) || codes_after(s, o, e, now_us) ||
        word_owed(s, o)) {
        return;
    }
    ecuio_engine_session_returned(e, o.channel);
    e->operation_hold = false;
    e->closing_quiet = false;
    if (o.r.result != run_end::complete) {
        if (!o.closed_sink) {
            o.sink->abandon();
            o.closed_sink = true;
        }
        if (o.sink->state() == sink_state::writing) {
            return; /* the end is told once the unfinished file is gone */
        }
        const uint32_t end = end_code(o.r.result);
        char words[sizeof o.view.words];
        words_of(o, end, words, sizeof words);
        end_run(s, o, end,
                end == ECUIO_OPERATION_END_FILE &&
                        o.sink->state() == sink_state::failed
                    ? o.sink->words()
                    : words,
                now_us);
        return;
    }
    if (!o.closed_sink) {
        read_facts facts;
        facts.seconds = static_cast<uint32_t>((now_us - o.began_us) / 1000000);
        facts.unlocks = o.unlocks;
        o.sink->seal(facts);
        o.closed_sink = true;
        return;
    }
    const sink_state w = o.sink->state();
    if (w == sink_state::saved) {
        end_run(s, o, ECUIO_OPERATION_END_SAVED, "", now_us);
    } else if (w != sink_state::writing) {
        end_run(s, o, ECUIO_OPERATION_END_FILE, o.sink->words(), now_us);
    }
}

inline bool between_blocks(const session_run& o)
{
    return !o.out && o.r.at == run_stage::flash &&
           o.f.at == flash_stage::block &&
           (o.f.sent > 0 || o.pause_until_us != 0);
}

inline bool keep_held(const session_run& o, int64_t now_us)
{
    const int64_t every_us = int64_t{o.p->helper.keepalive_ms} * 1000;
    return o.p->has_flash ? !between_blocks(o)
                          : o.out && now_us - o.keep_at_us < every_us / 4;
}

/* The quieter written settles the machine and starts the keep-alive,
 * which goes every keepalive_ms until the run's end */
inline void functional_step(const ecuio_session_t* s, session_run& o,
                            ecuio_request_engine* e, int64_t now_us)
{
    const kernel& k = o.p->helper;
    const int64_t every_us = int64_t{k.keepalive_ms} * 1000;
    const int64_t again_us = int64_t{k.quiet_every_ms} * 1000;
    const int64_t settle_us = int64_t{o.p->settle_ms} * 1000;
    if (o.kept_out && !e->aside_due) {
        o.kept_out = false;
        o.burst_sent = o.burst_sent || e->aside[0] == ECUIO_SESSION_CONTROL;
    }
    const bool over = o.r.at == run_stage::done || last_upload_exit(o.r) ||
                      o.own == own_step::leaving || o.own == own_step::left;
    if (o.quiet_out && (over || o.r.canceled)) {
        o.quiet_out = false;
        o.quiet_next_us = 0;
        if (o.r.at == run_stage::quiet) {
            silence(o.r);
        }
    } else if (o.quiet_out && !e->aside_due && o.quiet_next_us != 0 &&
               now_us - o.quiet_first_us < int64_t{k.quiet_for_ms} * 1000) {
        if (now_us >= o.quiet_next_us) {
            aside_kept(s, o, e, 0x10, k.quiet_session);
            o.quiet_next_us =
                (std::max)(o.quiet_next_us + again_us, now_us + 1);
        }
    } else if (o.quiet_out && !e->aside_due) {
        o.quiet_out = false;
        o.quiet_next_us = 0;
        silence(o.r);
        o.pause_until_us = settle_us != 0 ? now_us + settle_us : 0;
        o.keep_at_us = k.quiet_keepalive != 0 ? now_us + every_us : 0;
    }
    /* a frame sent while a block's reply streams in can be lost */
    const bool held = keep_held(o, now_us);
    if (over) {
        o.keep_at_us = 0;
    } else if (o.keep_at_us != 0 && now_us >= o.keep_at_us && !held &&
               !e->aside_due) {
        aside_kept(s, o, e, 0x3E, k.quiet_keepalive);
        o.keep_at_us = o.p->has_flash && now_us - o.keep_at_us >= every_us
                           ? now_us + every_us
                           : (std::max)(o.keep_at_us + every_us, now_us + 1);
    }
}

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_OPERATION_STEPS_H */
