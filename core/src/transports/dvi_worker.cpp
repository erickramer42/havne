#include "dvi_transport.h"

#include "request/request_conversation.h"
#include "request/request_setup.h"
#include "request/request_turns.h"
#include "worker_turn.h"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace ecuio_dvi {

namespace {

void deliver(transport* t, uint32_t id, const uint8_t* data, size_t len)
{
    for (uint32_t c = 0; c < t->chan_count; ++c) {
        if (t->rx_ids[c] != id) {
            continue;
        }
        ecuio_frame_t& frame = t->rx_frame;
        const int64_t at = now_us(t);
        frame.timestamp_us = static_cast<uint64_t>(at);
        frame.arbitration_id = id;
        frame.flags = (t->ext29 ? ECUIO_FRAME_FLAG_EXTENDED : 0u) |
                      ECUIO_FRAME_FLAG_REASSEMBLED;
        frame.reserved = 0;
        memcpy(frame.data, data, len);
        frame.data_length = static_cast<uint16_t>(len);
        ecuio_session_dispatch_callbacks(t->session, &frame);
        if (!t->listen_only) {
            (void)ecuio_engine_on_frame(&t->engine, c, frame.data,
                                        frame.data_length, at, nullptr);
            ecuio_conversations_frame(t->session, &t->engine, c, frame.data,
                                      frame.data_length);
        }
        if (c == t->leave_c && ecuio_engine_ends_leave(data, len)) {
            t->left = true;
        }
        ++t->matched;
        return;
    }
}

void take_can(transport* t, const dvi_can_frame& f)
{
    isotp_can can;
    can.id = f.id;
    can.len = f.len;
    memcpy(can.data, f.data, f.len);
    isotp_message m;
    if (isotp_take(t->isotp, can, now_us(t), &m) == isotp_result::complete) {
        deliver(t, m.id, m.data, m.len);
    }
}

void take_error(transport* t, const dvi_message& m)
{
    const uint8_t cmd = m.len == 2 ? m.body[0] : 0;
    if (cmd == DVI_WRITE || cmd == DVI_WRITE_LONG) {
        t->write_open = false;
        t->write_failed = true;
        elm327_log_write(t->log, "a write was refused (7F, code %02X)",
                         static_cast<unsigned>(m.body[1]));
    } else if (cmd == 0xFF) {
        elm327_log_write(t->log, "a read fault (code %02X)",
                         static_cast<unsigned>(m.body[1]));
    } else {
        elm327_log_write(t->log, "an unexpected error answer (%u bytes)",
                         static_cast<unsigned>(m.len));
    }
}

}

void take_message(transport* t, const dvi_message& m)
{
    if (t->log.requests) {
        const size_t lb = (m.cmd == DVI_RX_LONG) ? 2 : 1;
        log_hex(t, "<", m.body - 1 - lb, m.len + 2 + lb);
    }
    switch (m.cmd) {
    case DVI_RX:
    case DVI_RX_LONG: {
        dvi_can_frame f;
        if (!t->handed) {
            break;
        }
        if (dvi_can_read(m, &f)) {
            take_can(t, f);
        } else {
            elm327_log_write(t->log, "a frame of %u bytes was dropped",
                             static_cast<unsigned>(m.len));
        }
        break;
    }
    case DVI_WRITE + DVI_REPLY_ADD:
    case DVI_WRITE_LONG + DVI_REPLY_ADD:
        t->write_open = false;
        t->acked = true;
        break;
    case DVI_ERROR:
        take_error(t, m);
        break;
    case DVI_RX_EXTENDED:
        if (!t->extended_noted) {
            t->extended_noted = true;
            elm327_log_write(t->log, "the adapter sent an extended receive "
                                     "frame (06), which is not read");
        }
        break;
    default:
        break;
    }
}

namespace {

struct worker_state : ecuio_worker_turn {
    transport* t;
    link_health h;
    ecuio_unpicked_check unpicked_check;
    ecuio_engine_turns turns;
    const bool passive;

    explicit worker_state(transport* tr)
        : ecuio_worker_turn(tr->session, tr->engine, true, tr->probe), t(tr),
          h(tr->session->last_error, tr->session->error_count,
            tr->session->record_link.get(), tr->session, tr->epoch),
          passive(asks_nothing(tr))
    {}

    bool stop_requested() const { return t->stop.requested(); }
    int64_t now() const { return now_us(t); }
    uint32_t chan_count() const { return t->chan_count; }
    uint32_t rx_id(uint32_t c) const { return t->rx_ids[c]; }
    const isotp_rx* isotp() const { return &t->isotp; }
    void follow_modules() {}
    void on_recovered() {}
    void send_aside() {}
    void serve_battery();
    void serve_run_lines();
    ecuio_pass pass();
    bool rest();
    void leave() { leave_sessions(t); }
};

void pump(transport* t)
{
    dvi_message m;
    while (t->reader.take(&m)) {
        take_message(t, m);
    }
}

void judge_frames(transport* t, worker_state& w, bool listened)
{
    if (t->write_failed) {
        t->write_failed = false;
        if (t->write_r != ECUIO_ENGINE_NONE) {
            ecuio_engine_sent(&t->engine, t->write_c, t->write_r, false,
                              now_us(t));
        }
        link_on_write(w.h, false);
    }
    if (t->acked) {
        t->acked = false;
        link_on_write(w.h, true);
    }
    if (t->matched > 0) {
        t->matched = 0;
        link_on_read(w.h, false, true, false);
    } else if (listened) {
        link_on_read(w.h, false, false, true);
    }
}

int64_t expire_waits(transport* t, worker_state& w)
{
    ecuio_request_engine& e = t->engine;
    const int64_t now = now_us(t);
    (void)isotp_expire(t->isotp, now);
    ecuio_key_windows_judge(&e, w.h);
    for (uint32_t c = 0; c < e.chan_count; ++c) {
        if (ecuio_engine_expire(&e, c, now)) {
            ecuio_request_timed_out(e, w.h);
        }
    }
    return now;
}

bool setup_pass(transport* t, worker_state& w)
{
    const bool ready = reconnect(t);
    if (t->stop.requested()) {
        return false;
    }
    if (!ready) {
        leave_dvi_keeping_stop(t);
        if (t->stop.requested()) {
            return false;
        }
        close_port(t);
    }
    link_on_read(w.h, !ready, false, false);
    return true;
}

bool write_request(transport* t, uint32_t c, int32_t r)
{
    ecuio_request_engine& e = t->engine;
    const ecuio_request& q = ecuio_engine_request_of(&e, c, r);
    const bool talk = r == ECUIO_ENGINE_ONCE && e.chans[c].talk.out;
    uint32_t len = 0;
    const uint8_t* pdu =
        ecuio_engine_pdu_of(e.chans[c].talk, talk, q.bytes, q.len, &len);
    const size_t n =
        dvi_write_frame(t->tx_ids[c], pdu, len, t->out.get(), t->out_cap);
    if (n == 0) {
        ecuio_engine_sent(&e, c, r, false, now_us(t));
        return true;
    }
    ecuio_engine_sent(&e, c, r, true, now_us(t));
    if (t->log.requests) {
        log_hex(t, ">", t->out.get(), n < 24 ? n : 24);
    }
    if (!write_all(t, t->out.get(), n)) {
        ecuio_engine_sent(&e, c, r, false, now_us(t));
        return false;
    }
    t->write_open = true;
    t->write_c = c;
    t->write_r = r;
    return true;
}

int64_t engine_due_us(transport* t, int64_t now, int64_t floor_us)
{
    return (floor_us > 0) ? floor_us
                          : ecuio_engine_next_event_us(&t->engine, now);
}

dvi_io wait_pass(transport* t, worker_state& w, int64_t now, int64_t floor_us)
{
    ecuio_request_engine& e = t->engine;
    const int64_t next_us =
        w.passive ? INT64_MAX
                  : (std::min)(engine_due_us(t, now, floor_us),
                               ecuio_conversations_next_us(t->session, &e, now));
    const bool asking = next_us != INT64_MAX;
    uint32_t wait = DVI_IDLE_READ_MS;
    if (asking) {
        const int64_t ms = (next_us + 999) / 1000;
        wait = (ms < 1)                       ? 1u
               : (ms > DVI_WAIT_SLICE_MS)     ? DVI_WAIT_SLICE_MS
                                              : static_cast<uint32_t>(ms);
    }
    const dvi_io io = read_into_reader(t, wait);
    if (io == dvi_io::failed) {
        return io;
    }
    pump(t);
    const bool listened = !asking && !t->write_open;
    if (!w.passive && !asking && ecuio_engine_unpicked(&e) &&
        t->matched == 0) {
        ecuio_unpicked_pass(&e, w.h, w.unpicked_check, now_us(t));
        judge_frames(t, w, false);
    } else {
        judge_frames(t, w, listened);
    }
    return io;
}

dvi_io adapter_pass(transport* t, worker_state& w, int64_t now)
{
    uint32_t c = 0;
    int64_t floor_us = 0;
    const int32_t r =
        w.passive ? ECUIO_ENGINE_NONE
                  : ecuio_engine_take_turn(&t->engine, w.turns, 0u, now, &c,
                                           &floor_us);
    if (r != ECUIO_ENGINE_NONE) {
        if (!write_request(t, c, r)) {
            return dvi_io::failed;
        }
        return wait_pass(t, w, now_us(t), 0);
    }
    return wait_pass(t, w, now, floor_us);
}

void judge_io(transport* t, worker_state& w, dvi_io io)
{
    if (io == dvi_io::failed) {
        close_port(t);
        link_on_read(w.h, true, false, false);
    }
}

void worker_state::serve_battery()
{
    ecuio_battery_slot& b = t->session->battery;
    if (b.want == b.served) {
        return;
    }
    uint32_t mv = 0;
    b.got = t->configured && read_battery(t, &mv);
    b.mv = b.got ? mv : 0;
    b.served = b.want;
}

void worker_state::serve_run_lines()
{
    ecuio_run_lines& l = t->session->run_lines;
    for (uint32_t i = 0; i < l.count; ++i) {
        elm327_log_write(t->log, "%s", l.text[i]);
    }
    l.count = 0;
}

ecuio_pass worker_state::pass()
{
    const int64_t now = expire_waits(t, *this);
    if (!t->configured) {
        return setup_pass(t, *this) ? ecuio_pass::go : ecuio_pass::stopped;
    }
    const dvi_io io = adapter_pass(t, *this, now);
    if (io == dvi_io::stopped) {
        return ecuio_pass::stopped;
    }
    judge_io(t, *this, io);
    return ecuio_pass::go;
}

bool worker_state::rest()
{
    return ecuio_backoff_rest(
        h, [this](uint32_t ms) { return backoff_sleep(t, ms); });
}

}

void leave_sessions(transport* t)
{
    if (!t->configured || !t->port_open || t->listen_only) {
        return;
    }
    ecuio_request_engine& e = t->engine;
    ecuio_request q[ECUIO_MAX_CHANNELS];
    bool leave[ECUIO_MAX_CHANNELS] = {};
    bool any = false;
    for (uint32_t c = 0; c < t->chan_count; ++c) {
        leave[c] = ecuio_engine_session_leave(&e, c, &q[c]);
        any = any || leave[c];
    }
    if (!any && !ecuio_engine_pending_out(&e)) {
        return;
    }
    const int64_t start = now_us(t);
    while (ecuio_engine_leave_wait_until(&e, leave, start) > now_us(t)) {
        if (read_into_reader(t, DVI_READ_SLICE_MS) == dvi_io::failed) {
            return;
        }
        pump(t);
    }
    for (uint32_t c = 0; c < t->chan_count; ++c) {
        if (!leave[c]) {
            continue;
        }
        const size_t len = std::min<size_t>(q[c].len, sizeof(q[c].bytes));
        const size_t n = dvi_write_frame(t->tx_ids[c], q[c].bytes, len,
                                         t->out.get(), t->out_cap);
        elm327_log_write(t->log,
                         "the close returns %X to the default session (10 01)",
                         static_cast<unsigned>(t->rx_ids[c]));
        if (n == 0 || !write_all(t, t->out.get(), n)) {
            return;
        }
        t->leave_c = c;
        t->left = false;
        const auto by = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(DVI_LEAVE_MS);
        while (!t->left && std::chrono::steady_clock::now() < by) {
            if (read_into_reader(t, DVI_READ_SLICE_MS) == dvi_io::failed) {
                t->leave_c = UINT32_MAX;
                return;
            }
            pump(t);
        }
        t->leave_c = UINT32_MAX;
    }
}

void dvi_worker(transport* t)
{
    worker_state w(t);
    ecuio_worker_run(w);
}

}
