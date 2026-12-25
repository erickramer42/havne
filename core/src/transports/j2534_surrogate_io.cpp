#include "ecuio/j2534_surrogate.h"
#include "ecuio/core.h"
#include "ecuio/j2534.h"
#include "ecuio/j2534_ptypes.h"
#include "ecuio/surrogate_protocol.h"
#include "ecuio/sur_fingerprint.h"

#include <cstring>
#include <cstdint>
#include <new>
#include <cstdlib>

#include "ecuio/internal.h"

#if ECUIO_HAVE_J2534

#ifdef _WIN32
#include <windows.h>
#endif
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cwchar>

#include "error_detail.h"
#include "j2534_sur_reply.h"
#include "j2534_surrogate_client.h"
#ifdef _WIN32
#include "j2534_surrogate_log.h"
#endif

using ecuio_sur_client::pipe_rd;

namespace {

#ifdef _WIN32

bool ov_write(HANDLE pipe, HANDLE event, const void* buf, DWORD len,
              DWORD timeout_ms)
{
    OVERLAPPED ov = {};
    ov.hEvent = event;
    DWORD written = 0;
    const BOOL ok = WriteFile(pipe, buf, len, &written, &ov);
    bool res = false;
    if (ok) {
        res = (written == len);
    } else if (GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ov.hEvent, timeout_ms) == WAIT_OBJECT_0) {
            DWORD done = 0;
            if (GetOverlappedResult(pipe, &ov, &done, FALSE)) {
                res = (done == len);
            }
        } else {
            CancelIoEx(pipe, &ov);
            DWORD done = 0;
            GetOverlappedResult(pipe, &ov, &done, TRUE);
        }
    }
    return res;
}

enum read_result { RD_OK, RD_SHORT_READ, RD_TIMEOUT, RD_OS_ERROR };

/* One overlapped ReadFile of up to len bytes; *out_got includes a canceled
 * read's. */
read_result ov_read(HANDLE pipe, HANDLE event, void* buf, DWORD len,
                    DWORD timeout_ms, DWORD* out_got, DWORD* out_err)
{
    *out_got = 0;
    *out_err = 0;
    OVERLAPPED ov = {};
    ov.hEvent = event;
    DWORD nread = 0;
    const BOOL ok = ReadFile(pipe, buf, len, &nread, &ov);
    read_result res = RD_OK;
    if (ok) {
        *out_got = nread;
        res = (nread == len) ? RD_OK : RD_SHORT_READ;
    } else if (GetLastError() == ERROR_IO_PENDING) {
        const DWORD wr = WaitForSingleObject(ov.hEvent, timeout_ms);
        if (wr == WAIT_OBJECT_0) {
            DWORD done = 0;
            if (GetOverlappedResult(pipe, &ov, &done, FALSE)) {
                *out_got = done;
                res = (done == len) ? RD_OK : RD_SHORT_READ;
            } else {
                *out_err = GetLastError();
                res = RD_OS_ERROR;
            }
        } else {
            const DWORD wait_err = GetLastError();
            CancelIoEx(pipe, &ov);
            DWORD done = 0;
            GetOverlappedResult(pipe, &ov, &done, TRUE);
            *out_got = done;
            if (done == len) {
                res = RD_OK;
            } else if (wr == WAIT_TIMEOUT) {
                res = RD_TIMEOUT;
            } else {
                *out_err = wait_err;
                res = RD_OS_ERROR;
            }
        }
    } else {
        *out_err = GetLastError();
        res = RD_OS_ERROR;
    }
    return res;
}

#endif

/* Read exactly len bytes within timeout_ms (a byte-mode pipe may deliver a
 * reply in pieces). RD_TIMEOUT: nothing arrived, the reply may still come
 * whole later; RD_SHORT_READ: cut off part way, the pipe is out of step. */
pipe_rd read_exact(ecuio_j2534_sur_handle_t* h, void* buf, uint32_t len,
                   uint32_t timeout_ms, uint32_t* out_got,
                   unsigned long* out_err)
{
    using clock = std::chrono::steady_clock;
    const clock::time_point deadline =
        clock::now() + std::chrono::milliseconds(timeout_ms);
    uint32_t total = 0;
    *out_got = 0;
    for (;;) {
        const clock::time_point now = clock::now();
        const uint32_t left =
            (now < deadline)
                ? static_cast<uint32_t>(
                      std::chrono::duration_cast<std::chrono::milliseconds>(
                          deadline - now)
                          .count())
                : 0;
        uint32_t got = 0;
        const pipe_rd rr =
            ecuio_sur_client::pipe_read(h, static_cast<char*>(buf) + total,
                                        len - total, left, &got, out_err);
        total += got;
        *out_got = total;
        if (rr == pipe_rd::ok || rr == pipe_rd::os_error) {
            return rr;
        }
        if (total == 0 && rr == pipe_rd::timeout) {
            return pipe_rd::timeout;
        }
        if (got == 0 || left == 0) {
            return pipe_rd::short_read;
        }
    }
}

/* read_exact as j2534_sur_reply.h's read: got, want and err keep the
 * last read's for the log */
struct reply_reader {
    ecuio_j2534_sur_handle_t* h;
    uint32_t timeout_ms;
    uint32_t got = 0;
    uint32_t want = 0;
    unsigned long err = 0;
    sur_piece operator()(void* buf, size_t len)
    {
        want = static_cast<uint32_t>(len);
        switch (read_exact(h, buf, want, timeout_ms, &got, &err)) {
        case pipe_rd::ok:
            return sur_piece::whole;
        case pipe_rd::timeout:
            return sur_piece::timeout;
        case pipe_rd::short_read:
            return sur_piece::cut;
        case pipe_rd::os_error:
            break;
        }
        return sur_piece::failed;
    }
};

/* Read and discard the late reply to a timed-out request, or every later
 * call fails the ID check. If it never arrives the child is hung: mark the
 * handle unresponsive and send nothing new.
 *
 * An OP_READ's late frames are dropped with it (rare: the child answered
 * over 500 ms past its own timeout); the drop is logged. */
bool drain_pending(ecuio_j2534_sur_handle_t* h, uint32_t timeout_ms)
{
    ecuio_sur_response_t stale = {};
    ecuio_pt_rx_t scratch;
    reply_reader read{h, timeout_ms};
    switch (sur_drop_reply(read, h->pending_response_id, &stale, &scratch)) {
    case sur_reply::whole:
        if (stale.num_frames > 0 ||
            stale.status == ECUIO_PT_STATUS_BUFFER_OVERFLOW) {
            h->batch.loss_pending = true;
            SUR_LOG(h,
                    "drain_pending: dropped %u frame(s) from the late "
                    "reply to req_id=%u\n",
                    stale.num_frames, stale.request_id);
        }
        return true;
    case sur_reply::timeout:
    case sur_reply::failed:
    case sur_reply::cut:
        SUR_LOG(h, "drain_pending: stale response id=%u never arrived; "
                "child unresponsive, later requests fail at once\n",
                h->pending_response_id);
        break;
    case sur_reply::frames_unasked:
    case sur_reply::frames_cut:
        SUR_LOG(h, "drain_pending: the late reply's %u frame(s) didn't "
                "arrive whole; child unresponsive\n", stale.num_frames);
        break;
    case sur_reply::wrong_id:
        SUR_LOG(h, "drain_pending: unexpected id=%u want=%u; the pipe is "
                "out of step, child unresponsive\n",
                stale.request_id, h->pending_response_id);
        break;
    }
    h->unresponsive = true;
    return false;
}

/* A reply transact refused, in the session log */
void log_refused_reply(const ecuio_j2534_sur_handle_t* h,
                       const ecuio_sur_request_t& req,
                       const ecuio_sur_response_t& resp, sur_reply r,
                       const reply_reader& read)
{
    switch (r) {
    case sur_reply::whole:
        break;
    case sur_reply::timeout:
    case sur_reply::failed:
    case sur_reply::cut:
        SUR_LOG(h,
                "transact: ov_read failed (req_id=%u op=%u %s "
                "got=%lu/%zu err=%lu)\n",
                req.request_id, req.opcode,
                r == sur_reply::cut       ? "SHORT-READ"
                : r == sur_reply::timeout ? "TIMEOUT"
                                          : "OS-ERROR",
                static_cast<unsigned long>(read.got), sizeof(resp), read.err);
        break;
    case sur_reply::frames_unasked:
        SUR_LOG(h,
                "transact: %u frame(s) on the reply to op=%u "
                "(skew?); child unresponsive\n",
                resp.num_frames, req.opcode);
        break;
    case sur_reply::frames_cut:
        SUR_LOG(h,
                "transact: the reply's frames didn't arrive whole "
                "(req_id=%u got=%lu/%lu err=%lu); child unresponsive\n",
                req.request_id, static_cast<unsigned long>(read.got),
                static_cast<unsigned long>(read.want), read.err);
        break;
    case sur_reply::wrong_id:
        /* This request's reply is still in the pipe, so every later read
         * would be one reply behind */
        SUR_LOG(h,
                "transact: DESYNC (got req_id=%u want=%u); child "
                "unresponsive\n",
                resp.request_id, req.request_id);
        break;
    }
}

} // namespace

namespace ecuio_sur_client {

#ifdef _WIN32

bool pipe_write(ecuio_j2534_sur_handle_t* h, const void* buf, uint32_t len,
                uint32_t timeout_ms)
{
    return ov_write(h->pipe, h->io_event, buf, len, timeout_ms);
}

pipe_rd pipe_read(ecuio_j2534_sur_handle_t* h, void* buf, uint32_t len,
                  uint32_t timeout_ms, uint32_t* out_got,
                  unsigned long* out_err)
{
    DWORD got = 0;
    DWORD err = 0;
    const read_result r =
        ov_read(h->pipe, h->io_event, buf, len, timeout_ms, &got, &err);
    *out_got = got;
    *out_err = err;
    switch (r) {
    case RD_OK:
        return pipe_rd::ok;
    case RD_SHORT_READ:
        return pipe_rd::short_read;
    case RD_TIMEOUT:
        return pipe_rd::timeout;
    case RD_OS_ERROR:
        break;
    }
    return pipe_rd::os_error;
}

unsigned long last_error()
{
    return GetLastError();
}

void log_write(const ecuio_j2534_sur_handle_t* h, const char* line, size_t len)
{
    if (h->log == INVALID_HANDLE_VALUE) {
        return;
    }
    DWORD written = 0;
    (void)WriteFile(h->log, line, static_cast<DWORD>(len), &written, nullptr);
}

void local_stamp(char* out, size_t cap)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    (void)snprintf(
        out, cap, "%02u:%02u:%02u.%03u", static_cast<unsigned>(t.wHour),
        static_cast<unsigned>(t.wMinute), static_cast<unsigned>(t.wSecond),
        static_cast<unsigned>(t.wMilliseconds));
}

#endif

// trap: one write per line and never stderr, whose handle a host's dup2 can free for a pipe to reuse
void sur_log(const ecuio_j2534_sur_handle_t* h, const char* fmt, ...)
{
    if (h == nullptr) {
        return;
    }
    char stamp[16];
    local_stamp(stamp, sizeof(stamp));
    char line[512];
    const int n = snprintf(line, sizeof(line) - 2, "[sur %s] ", stamp);
    if (n < 0) return;
    va_list ap;
    va_start(ap, fmt);
    (void)vsnprintf(line + n, sizeof(line) - 2 - static_cast<size_t>(n),
                    fmt, ap);
    va_end(ap);
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) --len;
#ifdef _WIN32
    line[len++] = '\r';
#endif
    line[len++] = '\n';
    log_write(h, line, len);
}

/* One request and its reply. frames receives a READ's messages (room for
 * ECUIO_SUR_MAX_FRAMES_PER_READ); other opcodes pass none, so frames on
 * their reply mean a skewed child. A reply out of step
 * (sur_reply_out_of_step) turns the handle unresponsive; one that timed
 * out is drained by the next transaction. */
bool transact(ecuio_j2534_sur_handle_t* h, const ecuio_sur_request_t& req,
              ecuio_sur_response_t* out_resp, uint32_t timeout_ms,
              ecuio_pt_rx_t* frames, const uint8_t* tail, uint32_t tail_len)
{
    if (h->unresponsive) {
        return false;
    }
    if (h->pending_response_id != 0) {
        if (!drain_pending(h, timeout_ms)) {
            return false;
        }
        h->pending_response_id = 0;
    }
    if (!pipe_write(h, &req, sizeof(req), timeout_ms) ||
        (tail_len > 0 && !pipe_write(h, tail, tail_len, timeout_ms))) {
        SUR_LOG(h, "transact: ov_write failed (req_id=%u op=%u err=%lu)\n",
                req.request_id, req.opcode, last_error());
        /* A canceled write can leave part of the request in the pipe */
        h->unresponsive = true;
        return false;
    }
    reply_reader read{h, timeout_ms};
    const sur_reply r = sur_take_reply(read, req.request_id, out_resp, frames);
    if (r == sur_reply::timeout) {
        h->pending_response_id = req.request_id;
    }
    if (sur_reply_out_of_step(r) || r == sur_reply::failed) {
        h->unresponsive = true;
    }
    log_refused_reply(h, req, *out_resp, r, read);
    return r == sur_reply::whole;
}

/* The vendor's description of its last failed call, through
 * OP_GET_LAST_ERROR, into out (ECUIO_PT_TEXT_LEN + 1 bytes); "" when
 * the DLL exports no PassThruGetLastError or the child can't answer. */
void fetch_vendor_text(ecuio_j2534_sur_handle_t* h, char* out)
{
    out[0] = '\0';
    ecuio_sur_request_t req = {};
    req.request_id = take_request_id(h);
    req.opcode = ECUIO_SUR_OP_GET_LAST_ERROR;
    ecuio_sur_response_t resp = {};
    if (!transact(h, req, &resp, h->transact_ms) ||
        resp.status != static_cast<int32_t>(ECUIO_PT_STATUS_NOERROR)) {
        return;
    }
    sur_reply_text(resp, 0, out);
    out[ECUIO_PT_TEXT_LEN] = '\0';
}

} // namespace ecuio_sur_client

#endif
