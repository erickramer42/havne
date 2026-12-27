#include "dvi_transport.h"

#include "bounded_text.h"
#include "error_detail.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace ecuio_dvi {

namespace {

constexpr uint32_t DVI_ENTRY_MS = 2000;
constexpr int DVI_ENTRY_TRIES = 3;

constexpr size_t DVI_QUOTE = 40;

enum class text_end { prompt, silent, failed, stopped };

struct text_seen {
    bool ok = false;
    bool question = false;
    bool stopped = false;
    bool banner = false;
    char first[DVI_QUOTE + 1] = {};
};

struct answer {
    dvi_io io = dvi_io::ok;
    bool silent = false;
    bool error = false;
    uint8_t code = 0;
};

uint32_t ms_left(std::chrono::steady_clock::time_point by)
{
    const auto now = std::chrono::steady_clock::now();
    if (now >= by) {
        return 0;
    }
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(by - now)
            .count() +
        1);
}

dvi_io drain_quiet(transport* t, uint32_t ms)
{
    const auto by = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(ms);
    for (;;) {
        const uint32_t left = ms_left(by);
        if (left == 0) {
            return dvi_io::ok;
        }
        const int32_t n = t->port.ops->read(
            t->port.impl, t->rx_buf, sizeof(t->rx_buf),
            (left < DVI_QUIET_MS) ? left : DVI_QUIET_MS);
        if (n < 0) {
            return dvi_io::failed;
        }
        if (n == 0) {
            return dvi_io::ok;
        }
    }
}

text_end read_text(transport* t, const char* cmd, uint32_t ms, text_seen* seen)
{
    elm327_reader r;
    const auto by = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(ms);
    for (;;) {
        const uint32_t left = ms_left(by);
        if (left == 0) {
            return text_end::silent;
        }
        if (t->stop.requested()) {
            return text_end::stopped;
        }
        const int32_t n = t->port.ops->read(
            t->port.impl, t->rx_buf, sizeof(t->rx_buf),
            (left < DVI_READ_SLICE_MS) ? left : DVI_READ_SLICE_MS);
        if (n < 0) {
            elm327_log_write(t->log, "the port failed (reading the entry)");
            return text_end::failed;
        }
        for (int32_t i = 0; i < n; ++i) {
            const elm327_step s = elm327_take(r, t->rx_buf[i]);
            if (s.line) {
                char shown[DVI_QUOTE + 1];
                elm327_log_text(r.line, r.len, shown, sizeof shown);
                elm327_log_write(t->log, "< %s", shown);
                const bool echo = elm327_starts_with(r.line, r.len, cmd);
                const bool ok = strcmp(r.line, "OK") == 0;
                const bool question = strcmp(r.line, "?") == 0;
                const bool stopped =
                    elm327_starts_with(r.line, r.len, "STOPPED");
                seen->ok = seen->ok || ok;
                seen->question = seen->question || question;
                seen->stopped = seen->stopped || stopped;
                seen->banner = seen->banner ||
                               (!echo && !question && !stopped && r.len > 0);
                if (!echo && !ok && !question && seen->first[0] == '\0') {
                    ecuio_copy_text(seen->first, sizeof seen->first, shown);
                }
            }
            if (s.prompt) {
                return text_end::prompt;
            }
        }
    }
}

bool send_text(transport* t, const char* text)
{
    char shown[24];
    elm327_log_text(text, strlen(text), shown, sizeof shown);
    elm327_log_write(t->log, "> %s", shown);
    return write_all(t, reinterpret_cast<const uint8_t*>(text), strlen(text));
}

ecuio_status_t refuse_entry(transport* t, const char* cmd, text_end e,
                            const text_seen& seen, const char* wanted)
{
    if (e == text_end::failed) {
        ecuio_detail_set("%s: the port failed during the adapter's entry",
                         t->port_name);
    } else if (e == text_end::silent) {
        ecuio_detail_set("the adapter on %s didn't answer %s within %u s",
                         t->port_name, cmd, DVI_ENTRY_MS / 1000);
    } else if (seen.question) {
        ecuio_detail_set("the adapter on %s answered %s with '?': it speaks no "
                         "DVI (only an OBDX Pro does), use elm327://",
                         t->port_name, cmd);
    } else if (seen.first[0] == '\0') {
        ecuio_detail_set("the adapter on %s answered %s with nothing, not %s",
                         t->port_name, cmd, wanted);
    } else {
        ecuio_detail_set("the adapter on %s answered %s with '%s', not %s",
                         t->port_name, cmd, seen.first, wanted);
    }
    elm327_log_write(t->log, "the entry failed: %s", ecuio_last_error_detail());
    return e == text_end::failed ? ECUIO_ERR_LOAD_FAILED
                                 : ECUIO_ERR_VENDOR_REFUSED;
}

ecuio_status_t enter(transport* t)
{
    if (drain_quiet(t, DVI_QUIET_MS) == dvi_io::failed) {
        return ECUIO_ERR_LOAD_FAILED;
    }

    // trap: the CR ends what an ELM327 read as one unknown line, so ATZ is a line of its own
    uint8_t reboot[4];
    const size_t n = dvi_reboot(reboot, 3);
    reboot[n] = '\r';
    log_hex(t, ">", reboot, n);
    t->binary = false;
    if (!write_all(t, reboot, n + 1) ||
        drain_quiet(t, DVI_QUIET_MS) == dvi_io::failed) {
        return ECUIO_ERR_LOAD_FAILED;
    }
    text_seen atz;
    text_end e = text_end::silent;
    bool sent_again = false;
    for (int attempt = 0; attempt < DVI_ENTRY_TRIES; ++attempt) {
        atz = text_seen{};
        if (!send_text(t, "ATZ \r")) {
            return ECUIO_ERR_LOAD_FAILED;
        }
        e = read_text(t, "ATZ", DVI_ENTRY_MS, &atz);
        if (e == text_end::stopped) {
            return ECUIO_ERR_VENDOR_REFUSED;
        }
        if (e != text_end::prompt || atz.banner ||
            (!atz.stopped && !atz.question) || (atz.stopped && sent_again)) {
            break;
        }
        if (atz.stopped) {
            // trap: STOPPED ends a busy adapter's last task, not the reset: no banner follows
            sent_again = true;
            elm327_log_write(t->log, "ATZ was answered STOPPED: sent again");
            if (drain_quiet(t, DVI_QUIET_MS) == dvi_io::failed) {
                return ECUIO_ERR_LOAD_FAILED;
            }
        }
    }
    if (e != text_end::prompt || !atz.banner) {
        return refuse_entry(t, "ATZ", e, atz, "its banner");
    }
    text_seen dx;
    if (!send_text(t, "DXDP1 \r")) {
        return ECUIO_ERR_LOAD_FAILED;
    }
    e = read_text(t, "DXDP1", DVI_ENTRY_MS, &dx);
    if (e != text_end::prompt || !dx.ok) {
        return refuse_entry(t, "DXDP1", e, dx, "OK");
    }
    t->reader.clear();
    t->binary = true;
    elm327_log_write(t->log, "DVI is on: the stream is binary frames");
    return ECUIO_OK;
}

answer exchange(transport* t, const uint8_t* frame, size_t n, uint8_t* body,
                size_t cap, size_t* body_len, uint32_t ms = DVI_REPLY_MS)
{
    answer a;
    log_hex(t, ">", frame, n);
    if (!write_all(t, frame, n)) {
        a.io = dvi_io::failed;
        return a;
    }
    const auto by = std::chrono::steady_clock::now() +
                    std::chrono::milliseconds(ms);
    for (;;) {
        dvi_message m;
        while (t->reader.take(&m)) {
            uint8_t code = 0;
            const dvi_answer kind = dvi_answers(m, frame[0], &code);
            if (kind == dvi_answer::none) {
                take_message(t, m);
                continue;
            }
            log_hex(t, "<", m.body - 2, m.len + 3);
            if (kind == dvi_answer::error) {
                a.error = true;
                a.code = code;
            } else if (body != nullptr) {
                *body_len = (m.len < cap) ? m.len : cap;
                memcpy(body, m.body, *body_len);
            }
            return a;
        }
        const uint32_t left = ms_left(by);
        if (left == 0) {
            a.silent = true;
            elm327_log_write(t->log, "no answer within %u ms", ms);
            return a;
        }
        const dvi_io io =
            read_into_reader(t, (left < DVI_READ_SLICE_MS) ? left
                                                           : DVI_READ_SLICE_MS);
        if (io != dvi_io::ok) {
            a.io = io;
            return a;
        }
    }
}

ecuio_status_t refuse_command(transport* t, const char* what, const answer& a)
{
    if (a.io != dvi_io::ok) {
        ecuio_detail_set("%s: the port failed during the adapter's setup",
                         t->port_name);
    } else if (a.silent) {
        ecuio_detail_set("the adapter on %s didn't answer %s within %u ms",
                         t->port_name, what, DVI_REPLY_MS);
    } else {
        ecuio_detail_set("the adapter on %s refused %s (7F, code %02X)",
                         t->port_name, what, static_cast<unsigned>(a.code));
    }
    elm327_log_write(t->log, "the setup failed: %s", ecuio_last_error_detail());
    return a.io != dvi_io::ok ? ECUIO_ERR_LOAD_FAILED
                              : ECUIO_ERR_VENDOR_REFUSED;
}

bool good(const answer& a)
{
    return a.io == dvi_io::ok && !a.silent && !a.error;
}

ecuio_status_t step(transport* t, const char* what, size_t n,
                    const uint8_t* frame)
{
    const answer a = exchange(t, frame, n, nullptr, 0, nullptr);
    return good(a) ? ECUIO_OK : refuse_command(t, what, a);
}

}

ecuio_status_t set_channel_filters(transport* t)
{
    uint8_t f[DVI_COMMAND_MAX];
    size_t n = dvi_get(DVI_CAN, DVI_SUB_CLEAR_FILTERS, f, sizeof f);
    ecuio_status_t st = step(t, "34 01 24 (clear the filters)", n, f);
    for (uint32_t c = 0; c < t->chan_count && st == ECUIO_OK; ++c) {
        dvi_filter df;
        df.number = static_cast<uint8_t>(c);
        df.ext29 = t->ext29;
        df.kind = t->listen_only ? DVI_FILTER_PASS : DVI_FILTER_FLOW;
        df.id = t->rx_ids[c];
        df.mask = t->ext29 ? 0x1FFFFFFFu : 0x7FFu;
        df.flow = isotp_flow_control_id(t->rx_ids[c], t->tx_ids[c]);
        n = dvi_filter_command(df, f, sizeof f);
        char what[48];
        snprintf(what, sizeof what, "34 11 00 %02X (the filter for %X)",
                 static_cast<unsigned>(c), static_cast<unsigned>(df.id));
        st = step(t, what, n, f);
    }
    return st;
}

namespace {

dvi_io probe_read(transport* t, ecuio_probe* p)
{
    const auto by = std::chrono::steady_clock::now() +
                    std::chrono::microseconds(ECUIO_ENGINE_WAIT_US);
    for (;;) {
        dvi_message m;
        while (t->reader.take(&m)) {
            uint8_t code = 0;
            const dvi_answer kind = dvi_answers(m, DVI_WRITE, &code);
            dvi_can_frame f;
            if (kind == dvi_answer::error) {
                p->adapter_refused_a_write = true;
                elm327_log_write(t->log,
                                 "the probe's write was refused (7F, "
                                 "code %02X)",
                                 static_cast<unsigned>(code));
            } else if (kind == dvi_answer::none && dvi_can_read(m, &f)) {
                const uint8_t len = f.data[0] & 0x0Fu;
                if (f.len > 0 && (f.data[0] >> 4) == 0 && len < f.len) {
                    ecuio_probe_take(*p, f.id, f.data + 1, len);
                }
            }
        }
        const uint32_t left = ms_left(by);
        if (left == 0) {
            return dvi_io::ok;
        }
        const dvi_io io =
            read_into_reader(t, (std::min)(left, DVI_READ_SLICE_MS));
        if (io != dvi_io::ok) {
            return io;
        }
    }
}

}

ecuio_status_t run_probe(transport* t, ecuio_probe* p)
{
    const auto start = std::chrono::steady_clock::now();
    uint8_t f[DVI_COMMAND_MAX];
    size_t n = 0;
    if (!t->ext29) {
        n = dvi_get(DVI_CAN, DVI_SUB_CLEAR_FILTERS, f, sizeof f);
        ecuio_status_t st = step(t, "34 01 24 (clear the filters)", n, f);
        dvi_filter df;
        df.id = ECUIO_PROBE_FIRST_11;
        df.mask = 0x7FFu & ~(ECUIO_PROBE_LAST_11 - ECUIO_PROBE_FIRST_11);
        n = dvi_filter_command(df, f, sizeof f);
        if (st == ECUIO_OK) {
            st = step(t, "34 11 00 00 (the probe's filter for 7E8-7EF)", n, f);
        }
        if (st != ECUIO_OK) {
            return st;
        }
    }
    n = dvi_write_frame(t->ext29 ? ECUIO_PROBE_TX_29 : ECUIO_PROBE_TX_11,
                        ECUIO_PROBE_REQUEST, sizeof ECUIO_PROBE_REQUEST, f,
                        sizeof f);
    log_hex(t, ">", f, n);
    ++p->requests;
    if (!write_all(t, f, n) || probe_read(t, p) != dvi_io::ok) {
        ecuio_detail_set("%s: the port failed during the adapter's setup",
                         t->port_name);
        return ECUIO_ERR_LOAD_FAILED;
    }
    p->took_us = std::chrono::duration_cast<std::chrono::microseconds>(
                     std::chrono::steady_clock::now() - start)
                     .count();
    return ECUIO_OK;
}

void log_hex(transport* t, const char* arrow, const uint8_t* p, size_t n)
{
    char text[3 * 24 + 8];
    size_t used = 0;
    for (size_t i = 0; i < n && i < 24; ++i) {
        ecuio_append_text(text, sizeof text, used, "%s%02X", i == 0 ? "" : " ",
                          static_cast<unsigned>(p[i]));
    }
    if (n > 24) {
        ecuio_append_text(text, sizeof text, used, " ...");
    }
    elm327_log_write(t->log, "%s %s", arrow, text);
}

bool write_all(transport* t, const uint8_t* data, size_t n)
{
    if (!t->port.ops->write(t->port.impl, data, static_cast<uint32_t>(n))) {
        elm327_log_write(t->log, "the port failed (writing %u bytes)",
                         static_cast<unsigned>(n));
        return false;
    }
    return true;
}

dvi_io read_into_reader(transport* t, uint32_t ms)
{
    const size_t room = t->reader.room();
    if (room == 0) {
        return dvi_io::ok;
    }
    const int32_t n = t->port.ops->read(
        t->port.impl, t->rx_buf,
        static_cast<uint32_t>(std::min(sizeof(t->rx_buf), room)), ms);
    if (n < 0) {
        elm327_log_write(t->log, "the port failed (reading)");
        return dvi_io::failed;
    }
    if (n > 0) {
        t->reader.put(t->rx_buf, static_cast<size_t>(n));
    } else {
        t->reader.idle(ms);
    }
    return t->stop.requested() ? dvi_io::stopped : dvi_io::ok;
}

ecuio_status_t run_setup(transport* t)
{
    t->configured = false;
    t->write_open = false;
    t->reader.clear();
    t->isotp = isotp_rx{};
    t->isotp.timed = true;
    ecuio_status_t st = enter(t);
    if (st != ECUIO_OK) {
        return st;
    }
    t->listen_only = asks_nothing(t);
    uint8_t f[DVI_COMMAND_MAX];
    size_t n = dvi_set(DVI_NETWORK, DVI_SUB_PROTOCOL, DVI_PROTOCOL_HSCAN, f,
                       sizeof f);
    st = step(t, "31 02 01 02 (the CAN protocol)", n, f);
    if (st == ECUIO_OK) {
        n = dvi_set(DVI_CAN, DVI_SUB_BAUD,
                    static_cast<uint8_t>(dvi_baud_index(t->can_baud)), f,
                    sizeof f);
        st = step(t, "34 02 15 (the CAN rate)", n, f);
    }
    if (st == ECUIO_OK) {
        st = set_channel_filters(t);
    }
    if (st == ECUIO_OK) {
        n = dvi_set(DVI_CAN, DVI_SUB_AUTO_TX, 1, f, sizeof f);
        st = step(t, "34 02 0F 01 (the adapter frames what is written)", n, f);
    }
    if (st == ECUIO_OK) {
        n = dvi_set(DVI_CAN, DVI_SUB_AUTO_RX, 0, f, sizeof f);
        st = step(t, "34 02 0B 00 (received frames left whole)", n, f);
    }
    if (st == ECUIO_OK) {
        n = dvi_set(DVI_NETWORK, DVI_SUB_MODE,
                    t->listen_only ? DVI_MODE_LISTEN : DVI_MODE_ON, f,
                    sizeof f);
        st = step(t, "31 02 02 (the network mode)", n, f);
    }
    if (st != ECUIO_OK) {
        return st;
    }
    uint8_t body[8];
    size_t body_len = 0;
    n = dvi_get(DVI_INFO, 0x01, f, sizeof f);
    const answer fw = exchange(t, f, n, body, sizeof body, &body_len);
    t->firmware[0] = '\0';
    if (good(fw) && body_len == 5 && body[0] == 0x01) {
        snprintf(t->firmware, sizeof t->firmware, "v%02u.%02u.%02u.%02u",
                 static_cast<unsigned>(body[1]), static_cast<unsigned>(body[2]),
                 static_cast<unsigned>(body[3]), static_cast<unsigned>(body[4]));
    }
    t->configured = true;
    return ECUIO_OK;
}

bool read_battery(transport* t, uint32_t* mv)
{
    uint8_t f[8];
    const uint8_t body[2] = {0x00, 0xFE};
    const size_t n = dvi_command(DVI_ADC, body, sizeof body, f, sizeof f);
    uint8_t reply[8];
    size_t len = 0;
    const answer a = exchange(t, f, n, reply, sizeof reply, &len);
    if (!good(a) || len != 4 || reply[0] != 0x00 || reply[1] != 0xFE) {
        return false;
    }
    *mv = (uint32_t{reply[2]} << 8) | reply[3];
    return true;
}

void describe_session(transport* t, ecuio_session_info_t* info)
{
    *info = ecuio_session_info_t{};
    info->backend = ECUIO_BACKEND_DVI;
    info->protocol_id = static_cast<uint32_t>(ECUIO_PT_PROTOCOL_ISO15765);
    info->baud = static_cast<uint32_t>(t->can_baud);
    if (t->listen_only) {
        info->flags |= ECUIO_SESSION_INFO_LISTEN_ONLY;
    }
    ecuio_copy_text(info->firmware_version, sizeof(info->firmware_version),
                    t->firmware);
    if (t->firmware[0] != '\0') {
        info->flags |= ECUIO_SESSION_INFO_VERSIONS;
    }
    uint32_t mv = 0;
    if (read_battery(t, &mv)) {
        info->vbatt_mv = mv;
        info->flags |= ECUIO_SESSION_INFO_VBATT;
    }
}

namespace {
// trap: the read a stop cut short may already hold the adapter's answer
bool answer_already_read(transport* t, uint8_t kind)
{
    dvi_message m;
    while (t->reader.take(&m)) {
        uint8_t code = 0;
        if (dvi_answers(m, kind, &code) != dvi_answer::none) {
            log_hex(t, "<", m.body - 2, m.len + 3);
            return true;
        }
        take_message(t, m);
    }
    return false;
}
}

void leave_dvi(transport* t)
{
    if (!t->port_open || !t->binary) {
        return;
    }
    t->stop.reset();
    leave_dvi_keeping_stop(t);
}

void leave_dvi_keeping_stop(transport* t)
{
    if (!t->port_open || !t->binary) {
        return;
    }
    uint8_t f[8];
    size_t n = dvi_set(DVI_NETWORK, DVI_SUB_MODE, DVI_MODE_OFF, f, sizeof f);
    (void)exchange(t, f, n, nullptr, 0, nullptr, DVI_LEAVE_MS);
    n = dvi_set(DVI_NETWORK, DVI_SUB_API, 0, f, sizeof f);
    if (exchange(t, f, n, nullptr, 0, nullptr, DVI_LEAVE_MS).io ==
            dvi_io::stopped &&
        !answer_already_read(t, f[0])) {
        return;
    }
    t->configured = false;
    t->binary = false;
}
}
