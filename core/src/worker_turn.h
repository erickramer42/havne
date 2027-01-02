#ifndef ECUIO_WORKER_TURN_H
#define ECUIO_WORKER_TURN_H

#include "link_health.h"
#include "request/request_conversation.h"
#include "request/request_engine.h"
#include "request/request_setup.h"
#include "session.h"
#include "talk_seam.h"

#include <cstdint>

enum class ecuio_pass { go, again, stopped };

struct ecuio_worker_turn {
    ecuio_session_t* s;
    ecuio_request_engine& e;
    const bool requests;
    const bool probe;
    uint32_t published[ECUIO_MAX_CHANNELS] = {};
    uint32_t published_identity[ECUIO_MAX_CHANNELS] = {};
    uint32_t published_diagnostics[ECUIO_MAX_CHANNELS] = {};
    uint32_t published_codes[ECUIO_MAX_CHANNELS] = {};
    uint32_t published_heard = 0;
    uint32_t diag_seen = 0;
    uint32_t clear_seen = 0;
    ecuio_focus_seen focus_seen;
    ecuio_modules_seen modules_seen;
    int64_t timing_at = 0;

    ecuio_worker_turn(ecuio_session_t* session, ecuio_request_engine& engine,
                      bool asks, bool probes)
        : s(session), e(engine), requests(asks), probe(probes)
    {}
};

template <class Sleep> bool ecuio_backoff_rest(link_health& h, Sleep sleep)
{
    if (h.backoff_ms == 0) {
        return false;
    }
    if (sleep(h.backoff_ms)) {
        return true;
    }
    h.backoff_ms = link_backoff_next(h.backoff_ms);
    return false;
}

template <class Read>
void ecuio_serve_battery(ecuio_battery_slot& b, Read read)
{
    if (b.want == b.served) {
        return;
    }
    uint32_t mv = 0;
    b.got = read(&mv);
    b.mv = b.got ? mv : 0;
    b.served = b.want;
}

template <class Write>
void ecuio_serve_run_lines(ecuio_run_lines& l, Write write)
{
    for (uint32_t i = 0; i < l.count; ++i) {
        write(l.text[i]);
    }
    l.count = 0;
}

template <class W> void ecuio_turn_begin(W& w)
{
    if (!w.requests) {
        return;
    }
    if (w.probe) {
        ecuio_engine_probe(&w.e);
    }
    ecuio_take_focus(w.s, &w.e, w.focus_seen);
    (void)ecuio_take_modules(w.s, &w.e, w.modules_seen, w.now());
    w.follow_modules();
    ecuio_take_test_talk(w.s, &w.e, w.now());
    ecuio_conversations_start(w.s, &w.e, w.now());
}

template <class W> void ecuio_turn_take(W& w)
{
    ecuio_session_t* s = w.s;
    ecuio_request_engine* e = &w.e;
    ecuio_take_diag_request(s, e, w.diag_seen);
    ecuio_take_clear_requests(s, e, &w.clear_seen);
    ecuio_take_codes_requests(s, e);
    ecuio_take_test_talk(s, e, w.now());
    ecuio_take_did_read(s, e, w.now());
    ecuio_take_raw(s, e, w.now());
    ecuio_take_monitor_read(s, e, w.now());
    ecuio_take_focus(s, e, w.focus_seen);
    (void)ecuio_take_modules(s, e, w.modules_seen, w.now());
    w.follow_modules();
    ecuio_step_conversations(s, e, w.now());
    w.send_aside();
}

template <class W> void ecuio_turn_publish(W& w)
{
    // trap: heard before the reports, so a report seen has its module heard
    ecuio_publish_heard(w.s, w.e, w.published_heard);
    for (uint32_t c = 0; c < w.chan_count(); ++c) {
        const uint32_t rx = w.rx_id(c);
        ecuio_publish_support(w.s, w.e, c, rx, w.published[c]);
        ecuio_publish_identity(w.s, w.e, c, rx, w.published_identity[c]);
        ecuio_publish_diagnostics(w.s, w.e, c, rx,
                                  w.published_diagnostics[c]);
        ecuio_publish_module_codes(w.s, w.e, c, rx, w.published_codes[c]);
    }
}

template <class W> void ecuio_turn_serve(W& w)
{
    if (w.h.recovered) {
        w.h.recovered = false;
        w.on_recovered();
        if (w.requests && w.probe) {
            ecuio_engine_probe(&w.e);
        }
        if (w.requests) {
            ecuio_engine_rescan(&w.e);
        }
    }
    w.serve_battery();
    w.serve_run_lines();
    if (w.requests) {
        ecuio_turn_take(w);
        ecuio_turn_publish(w);
    }
    ecuio_publish_timing(w.s, w.e, w.isotp(), w.now(), w.timing_at, false);
}

template <class W> void ecuio_turn_end(W& w)
{
    w.serve_run_lines();
    ecuio_raw_end(w.s, &w.e);
    if (w.requests) {
        ecuio_conversations_end(w.s, &w.e);
        w.leave();
    }
    ecuio_publish_timing(w.s, w.e, w.isotp(), w.now(), w.timing_at, true);
}

template <class W> void ecuio_worker_run(W& w)
{
    ecuio_turn_begin(w);
    while (!w.stop_requested()) {
        link_judge_waiting(w.h);
        const ecuio_pass p = w.pass();
        if (p == ecuio_pass::stopped) {
            break;
        }
        if (p == ecuio_pass::again) {
            continue;
        }
        ecuio_turn_serve(w);
        if (w.rest()) {
            break;
        }
    }
    ecuio_turn_end(w);
}

#endif
