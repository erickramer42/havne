#include "bounded_text.h"
#include "elm327_transport.h"

#include "request/request_conversation.h"

#include <chrono>
#include <cstdio>
#include <cstring>

namespace ecuio_elm327 {

void bare_command(const char* cmd, char* out)
{
    size_t n = 0;
    for (; cmd[n] != '\0' && cmd[n] != '\r' && n + 1 < ELM327_CMD_MAX; ++n) {
        out[n] = cmd[n];
    }
    out[n] = '\0';
}

bool logging(const transport* t)
{
    return elm327_log_is_open(t->log) && (!t->in_ask || t->log.requests);
}

size_t hex_pdu(const char* p, uint8_t* pdu, size_t cap)
{
    size_t n = 0;
    while (n < cap) {
        while (*p == ' ') {
            ++p;
        }
        const int hi = ecuio_hex::value(p[0]);
        const int lo = hi < 0 ? -1 : ecuio_hex::value(p[1]);
        if (lo < 0) {
            break;
        }
        pdu[n++] = static_cast<uint8_t>(hi << 4 | lo);
        p += 2;
    }
    return n;
}

const char* raw_data_at(const char* sent)
{
    for (const char* p = sent; p[0] != '\0'; ++p) {
        if ((p[0] == 'd' || p[0] == 'D') && p[1] == ':') {
            return p + 2;
        }
    }
    return nullptr;
}

bool raw_command(transport* t, const char* sent)
{
    const bool data_line = t->raw_data_next;
    t->raw_data_next = false;
    const char* data = sent;
    if (!data_line) {
        const char word[] = "STPX";
        for (size_t i = 0; i < 4; ++i) {
            if ((sent[i] & ~0x20) != word[i]) {
                return false;
            }
        }
        data = raw_data_at(sent);
    }
    t->cutting = false;
    t->cut_memory = false;
    if (data == nullptr) {
        t->raw_data_next = true;
        return true;
    }
    uint8_t pdu[ELM327_CMD_MAX / 2] = {};
    const size_t n = hex_pdu(data, pdu, sizeof pdu);
    if (n == 0) {
        return true;
    }
    const uint32_t flags =
        ECUIO_FRAME_FLAG_KLINE | (pdu[0] == ECUIO_KLINE_SIGNIN_SID
                                      ? ECUIO_FRAME_FLAG_ACCESS_CUT
                                      : 0u);
    const size_t kept = ecuio_capture_kept(pdu, n, flags);
    t->cut_memory = ecuio_memory_request(pdu[0]);
    t->cutting = t->cut_memory || kept != 0 || pdu[0] == 0x27;
    if (!t->cutting) {
        return true;
    }
    if (kept == 0) {
        std::snprintf(t->cut_sent, sizeof t->cut_sent, "%s", sent);
        return true;
    }
    size_t at = 0;
    ecuio_append_text(t->cut_sent, sizeof t->cut_sent, at, "%.*s",
                      static_cast<int>(data - sent), sent);
    for (size_t i = 0; i < kept; ++i) {
        ecuio_append_text(t->cut_sent, sizeof t->cut_sent, at, "%02X", pdu[i]);
    }
    ecuio_append_text(t->cut_sent, sizeof t->cut_sent, at, " (");
    ecuio_capture_cut_text(pdu, n, kept, t->cut_sent + at,
                           sizeof t->cut_sent - at - 1);
    at = strlen(t->cut_sent);
    ecuio_append_text(t->cut_sent, sizeof t->cut_sent, at, ")");
    return true;
}

void cut_command(transport* t, const char* sent)
{
    if (raw_command(t, sent)) {
        return;
    }
    const int s1 = ecuio_hex::value(sent[0]);
    const int s2 = s1 < 0 ? -1 : ecuio_hex::value(sent[1]);
    t->cut_memory =
        s2 >= 0 && ecuio_memory_request(static_cast<uint8_t>(s1 << 4 | s2));
    t->cutting = t->cut_memory || (sent[0] == '2' && sent[1] == '7');
    if (t->cut_memory) {
        std::snprintf(t->cut_sent, sizeof t->cut_sent, "%s", sent);
    }
    if (!t->cutting || t->cut_memory) {
        return;
    }
    uint8_t pdu[ELM327_CMD_MAX / 2] = {};
    size_t n = 0;
    for (; n < sizeof pdu; ++n) {
        const int hi = ecuio_hex::value(sent[2 * n]);
        const int lo = hi < 0 ? -1 : ecuio_hex::value(sent[2 * n + 1]);
        if (lo < 0) {
            break;
        }
        pdu[n] = static_cast<uint8_t>(hi << 4 | lo);
    }
    const int k = std::snprintf(t->cut_sent, sizeof t->cut_sent, "%.4s", sent);
    if (ecuio_access_cut(pdu, n)) {
        std::snprintf(t->cut_sent + k, sizeof t->cut_sent - k, " (");
        ecuio_access_cut_text(pdu, n, t->cut_sent + k + 2,
                              sizeof t->cut_sent - k - 3);
        const size_t end = strlen(t->cut_sent);
        std::snprintf(t->cut_sent + end, sizeof t->cut_sent - end, ")");
    }
}

void log_line(transport* t, const char* sent, const elm327_reader& r)
{
    if (!elm327_log_is_open(t->log) || (sent != nullptr && !logging(t))) {
        return;
    }
    char text[ELM327_LINE_MAX * 4 + 1];
    if (t->cut_memory) {
        std::snprintf(text, sizeof text,
                      "(a memory read's line, cut: %u characters)",
                      static_cast<unsigned>(r.len));
    } else if (t->cutting && !ecuio_line_long_cut(r.line, r.len)) {
        std::snprintf(text, sizeof text,
                      "(a security access's line, cut: %u characters)",
                      static_cast<unsigned>(r.len));
    } else if (t->cutting) {
        ecuio_sha256::hasher h;
        h.add(r.line, r.len);
        uint8_t d[32];
        h.finish(d);
        size_t n = 0;
        ecuio_append_text(
            text, sizeof text, n,
            "(a security access's line, cut: %u characters, SHA-256 ",
            static_cast<unsigned>(r.len));
        for (uint8_t b : d) {
            ecuio_append_text(text, sizeof text, n, "%02x", b);
        }
        ecuio_append_text(text, sizeof text, n, ")");
    } else {
        elm327_log_text(r.line, r.len, text, sizeof(text));
    }
    elm327_log_write(t->log, "%s %s%s", sent == nullptr ? "unasked:" : "<",
                     text,
                     r.overflow ? " (cut: longer than a line holds)" : "");
}

void log_prompt(transport* t, const char* sent)
{
    if (sent == nullptr) {
        elm327_log_write(t->log, "unasked prompt, dropped");
        return;
    }
    if (!logging(t)) {
        return;
    }
    const long long us = static_cast<long long>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - t->sent_at)
            .count());
    elm327_log_write(t->log, "prompt %lld.%lld ms after %s", us / 1000,
                     (us % 1000) / 100, said(t, sent));
}

elm327_io drain(transport* t, uint32_t timeout_ms)
{
    bool reset = false;
    auto on_line = [&](const elm327_reader& r) {
        reset = reset ||
                elm327_classify(r, t->ext29, nullptr) == elm327_line::reset;
    };
    bool line = false;
    while (take_bytes(t, nullptr, on_line, &line)) {
    }
    uint32_t wait = timeout_ms;
    for (;;) {
        const int32_t n =
            t->port.ops->read(t->port.impl, t->rx_buf, sizeof(t->rx_buf), wait);
        if (n < 0) {
            elm327_log_write(t->log, "the port failed (a read with no "
                                     "command out)");
            return elm327_io::failed;
        }
        if (n == 0) {
            break;
        }
        t->rx_len = static_cast<uint32_t>(n);
        t->rx_pos = 0;
        while (take_bytes(t, nullptr, on_line, &line)) {
        }
        wait = 0;
    }
    const bool banner_cut_short =
        t->reader.len > 0 &&
        elm327_classify(t->reader, t->ext29, nullptr) == elm327_line::reset;
    reset = reset || banner_cut_short;
    t->reader = elm327_reader{};
    return reset ? elm327_io::reset : elm327_io::prompt;
}

void note_overflow(transport* t)
{
    t->overflow_pending = true;
    elm327_log_write(t->log, "BUFFER FULL: frames were lost");
}

setup_answer set_header(transport* t, uint32_t tx, char* failed_cmd)
{
    setup_answer a;
    a.ok = true;
    if (t->header_set && t->header_tx == tx) {
        return a;
    }
    char cmds[2][24];
    const size_t n = legacy(t)
                         ? elm327_format_legacy_header(t->protocol, tx, cmds)
                         : elm327_format_header(tx, t->ext29, cmds);
    for (size_t i = 0; i < n; ++i) {
        a = contract(t, cmds[i]);
        if (!a.ok) {
            t->header_set = false;
            ecuio_copy_text(failed_cmd, ELM327_CMD_MAX, cmds[i]);
            return a;
        }
    }
    t->header_set = true;
    t->header_tx = tx;
    return a;
}

// trap: a talk has no count digit: a longer AT ST lapses a key's window
setup_answer set_wait(transport* t, bool fixed, uint8_t st, char* failed_cmd)
{
    setup_answer a;
    a.ok = true;
    if (t->wait_fixed != fixed) {
        const char* const cmd = fixed ? "ATAT0\r" : "ATAT1\r";
        a = contract(t, cmd);
        if (!a.ok) {
            ecuio_copy_text(failed_cmd, ELM327_CMD_MAX, cmd);
            return a;
        }
        t->wait_fixed = fixed;
    }
    if (t->st != st) {
        char cmd[ELM327_CMD_MAX];
        std::snprintf(cmd, sizeof cmd, "ATST%02X\r", static_cast<unsigned>(st));
        a = contract(t, cmd);
        if (!a.ok) {
            ecuio_copy_text(failed_cmd, ELM327_CMD_MAX, cmd);
            return a;
        }
        t->st = st;
    }
    return a;
}

void take_frame(transport* t, const elm327_can_line& f, reply_seen& seen,
                bool to_engine)
{
    isotp_message m;
    if (isotp_take(t->isotp, f, 0, &m) != isotp_result::complete) {
        return;
    }
    deliver(t, m.id, m.data, m.len,
            (t->ext29 ? ECUIO_FRAME_FLAG_EXTENDED : 0u) |
                ECUIO_FRAME_FLAG_REASSEMBLED,
            seen, to_engine);
}

void deliver(transport* t, uint32_t id, const uint8_t* data, size_t len,
             uint32_t flags, reply_seen& seen, bool to_engine)
{
    for (uint32_t c = 0; c < t->chan_count; ++c) {
        if (t->rx_ids[c] != id) {
            continue;
        }
        ecuio_frame_t& frame = t->rx_frame;
        const int64_t at = now_us(t);
        frame.timestamp_us = static_cast<uint64_t>(at);
        frame.arbitration_id = id;
        frame.flags = flags;
        if (t->overflow_pending) {
            frame.flags |= ECUIO_FRAME_FLAG_OVERFLOW;
            t->overflow_pending = false;
            ecuio_engine_overflowed(&t->engine);
        }
        frame.reserved = 0;
        memcpy(frame.data, data, len);
        frame.data_length = static_cast<uint16_t>(len);
        if (len == 3 && data[0] == ECUIO_NEGATIVE_RESPONSE &&
            data[2] == ECUIO_NRC_RESPONSE_PENDING) {
            seen.pending = true;
            t->pending_reply_seen = true;
        }
        ecuio_session_dispatch_callbacks(t->session, &frame);
        if (to_engine) {
            (void)ecuio_engine_on_frame(&t->engine, c, frame.data,
                                        frame.data_length, at, nullptr);
            ecuio_conversations_frame(t->session, &t->engine, c, frame.data,
                                      frame.data_length);
        }
        seen.matched = true;
        return;
    }
}

}
