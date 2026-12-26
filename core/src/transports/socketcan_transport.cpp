// File/layer: core/src/transports/socketcan_transport.cpp | C++17, Qt-free; Linux only
//             (ECUIO_HAVE_SOCKETCAN), its query keys everywhere
// Testing: UNIT: SocketCanTest (test_socketcan); RecorderTest (test_core);
//          HARNESS: SocketCanBusTest, SocketCanRequestTest,
//          SocketCanFaultTest (test_vcan)
//
// socketcan:// (ADR-0032, ADR-0040): a Linux CAN interface. Attach reads
// the interface through rtnetlink and refuses one a session can't use
// safely. A session whose profile asks nothing listens: the worker reads
// a CAN_RAW socket and dispatches each frame with the kernel's receive
// time, and nothing is sent. One whose profile requests sends each
// request as ISO-TP (isotp.h) through the same socket, answers each First
// Frame with Flow Control, and dispatches whole messages, as the J2534
// and ELM327 transports do; until its first request is echoed and then
// answered, or N_As passes after the echo with no error frame, it sends
// one at a time, and a CAN error before then ends its sending.
// The requesting session's worker is socketcan_request.cpp's; both read
// socketcan_transport.h.

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "error_detail.h"
#include "session.h"
#include "socketcan_transport.h"
#include "socketcan_wire.h"
#include "uri_query.h"

extern "C" {
/* did is read only so a uds-generic session is refused for what it is,
 * a profile that requests, not for a key the scheme doesn't take */
const char* const ecuio_socketcan_query_keys[] = {
    "profile", "did",          "baud",       "filter", "txid", "poll",
    "probe",   "identify",     "diagnose",   "pack",   "scan", "gap",
    "session", "keepalive_ms", "packframes", nullptr};
}

#if ECUIO_HAVE_SOCKETCAN

#include "ecuio/j2534_ptypes.h" /* ECUIO_PT_PROTOCOL_ISO15765; plain C */
#include "host_clock.h"
#include "isotp.h"
#include "link_health.h"
#include "request/request_engine.h"
#include "request/request_setup.h"
#include "request/request_probe.h"
#include "socketcan_netlink.h"
#include "status_guard.h"

#include <errno.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <system_error>
#include <thread>

using namespace ecuio_socketcan;

namespace {

static_assert(SOCKETCAN_PROOF_QUIET_US == ECUIO_ISOTP_N_AS_US,
              "the rate's proof waits out N_As after the first echo");

/* ecuio_socketcan_set_vcan_unproven's quiet time; 0: vcan starts proven */
std::atomic<int64_t> g_vcan_unproven_us{0};
/* ecuio_socketcan_test_vcan_as_can's: vcan judged a car's link at attach */
std::atomic<bool> g_vcan_as_can{false};

/* TEST-ONLY: it can only make a vcan link ask consent, never skip one */
bool vcan_as_can()
{
    const char* v = std::getenv("ECUIO_SOCKETCAN_TEST_VCAN_AS_CAN");
    return g_vcan_as_can.load() || (v != nullptr && std::strcmp(v, "1") == 0);
}

/* The OS's words for an errno; may throw bad_alloc */
std::string why(int err)
{
    return std::generic_category().message(err);
}

/* The requests for the channels as they stand (ecuio_build_requests),
 * each channel's width, the ISO-TP the socket sends whole */
ecuio_status_t build_channels(ecuio_session_t* session,
                              const ecuio_signal_set_t* set,
                              const request_params& req,
                              ecuio_socketcan_transport& r)
{
    for (uint32_t c = 0; c < r.chan_count; ++c) {
        r.ext29[c] = ecuio_channel_is_29bit(r.rx_ids[c], r.tx_ids[c]);
    }
    const ecuio_status_t st =
        ecuio_build_requests(session, set, req, r.rx_ids, r.tx_ids,
                             r.chan_count, &r.engine, &r.probe, &r.identify);
    if (st != ECUIO_OK) {
        return st;
    }
    ecuio_attach_timing(r.engine, r.timing, ECUIO_TIMING_CLOCK_KERNEL);
    r.engine.pdu_max = ECUIO_ENGINE_PDU_MAX; /* socketcan_send.h */
    r.engine.write_max = ECUIO_ENGINE_WRITE_MAX;
    return ECUIO_OK;
}

/* A probe group's socket: CAN_RAW on the link, hearing only the group's
 * reply IDs at the session's width; -1 on failure */
int probe_socket(int ifindex, const uint32_t* group, uint32_t n, bool ext29)
{
    const int fd =
        socket(PF_CAN, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, CAN_RAW);
    if (fd < 0) {
        return -1;
    }
    struct can_filter f[ECUIO_MAX_CHANNELS + 1];
    for (uint32_t i = 0; i < n; ++i) {
        f[i].can_id = group[i] | (ext29 ? CAN_EFF_FLAG : 0u);
        f[i].can_mask =
            (ext29 ? CAN_EFF_MASK : CAN_SFF_MASK) | CAN_EFF_FLAG | CAN_RTR_FLAG;
    }
    f[n].can_id = ext29 ? (ECUIO_PROBE_TX_29 | CAN_EFF_FLAG) : ECUIO_PROBE_TX_11;
    f[n].can_mask =
        (ext29 ? CAN_EFF_MASK : CAN_SFF_MASK) | CAN_EFF_FLAG | CAN_RTR_FLAG;
    const int on = 1;
    const can_err_mask_t errors = CAN_ERR_MASK;
    struct sockaddr_can addr;
    std::memset(&addr, 0, sizeof addr);
    addr.can_family = AF_CAN;
    addr.can_ifindex = ifindex;
    if (setsockopt(fd, SOL_CAN_RAW, CAN_RAW_ERR_FILTER, &errors,
                   sizeof errors) != 0 ||
        setsockopt(fd, SOL_CAN_RAW, CAN_RAW_RECV_OWN_MSGS, &on, sizeof on) !=
            0 ||
        setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FILTER, f,
                   static_cast<socklen_t>((n + 1) * sizeof f[0])) != 0 ||
        bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof addr) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* A probe group's request and its replies: one functional 01 00 as a
 * Single Frame, then each Single Frame heard, until the one-shot's wait
 * has passed */
bool probe_group(int fd, bool ext29, ecuio_probe* p)
{
    struct can_frame q;
    std::memset(&q, 0, sizeof q);
    q.can_id = ext29 ? (ECUIO_PROBE_TX_29 | CAN_EFF_FLAG) : ECUIO_PROBE_TX_11;
    q.can_dlc = 8;
    std::memset(q.data, ECUIO_ISOTP_PAD, sizeof q.data);
    q.data[0] = sizeof ECUIO_PROBE_REQUEST; /* a Single Frame's length */
    q.data[1] = ECUIO_PROBE_REQUEST[0];
    q.data[2] = ECUIO_PROBE_REQUEST[1];
    if (write(fd, &q, sizeof q) != static_cast<ssize_t>(sizeof q)) {
        return false;
    }
    ++p->requests;
    const uint32_t tx = ext29 ? ECUIO_PROBE_TX_29 : ECUIO_PROBE_TX_11;
    bool echoed = false;
    bool error_frame = false;
    const auto until = std::chrono::steady_clock::now() +
                       std::chrono::microseconds(ECUIO_ENGINE_WAIT_US);
    while (!error_frame) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
            until - std::chrono::steady_clock::now());
        struct pollfd pfd = {fd, POLLIN, 0};
        if (left.count() <= 0 ||
            poll(&pfd, 1, static_cast<int>(left.count())) <= 0) {
            break;
        }
        struct can_frame r;
        while (read(fd, &r, sizeof r) == static_cast<ssize_t>(sizeof r)) {
            if ((r.can_id & CAN_ERR_FLAG) != 0) {
                error_frame = true;
                break;
            }
            const uint32_t id =
                r.can_id & (ext29 ? CAN_EFF_MASK : CAN_SFF_MASK);
            if (id == tx) {
                echoed = true;
                continue;
            }
            const uint8_t len = r.data[0] & 0x0F;
            if ((r.can_id & CAN_RTR_FLAG) != 0 || (r.data[0] >> 4) != 0 ||
                len + 1u > r.can_dlc) {
                continue;
            }
            ecuio_probe_take(*p, id, r.data + 1, len);
        }
    }
    return socketcan_probe_goes_on(echoed, error_frame);
}

/* The start's emissions probe (request_probe.h) on a session that asks
 * anything, on sockets of its own before the session's: its answerers
 * are RANGE, and an undeclared 11-bit one joins the channels (never under
 * ?filter= or ?poll=), whose requests are then built again */
ecuio_status_t probe_modules(ecuio_session_t* session,
                             const ecuio_signal_set_t* set,
                             const request_params& req,
                             ecuio_socketcan_transport& r, int ifindex)
{
    if (r.engine.count == 0 && r.engine.scan_count == 0) {
        return ECUIO_OK;
    }
    ecuio_probe p;
    const bool ext29 = r.chan_count > 0 && r.ext29[0];
    uint32_t group[ECUIO_MAX_CHANNELS];
    for (uint32_t g = 0; ecuio_start_probe_on().load(); ++g) {
        const uint32_t n = ecuio_probe_group(r.rx_ids, r.chan_count, ext29,
                                             r.engine.module_budget, g, group);
        const int fd = n == 0 ? -1 : probe_socket(ifindex, group, n, ext29);
        if (fd < 0) {
            break;
        }
        const bool goes_on = probe_group(fd, ext29, &p);
        close(fd);
        if (!goes_on) {
            break;
        }
    }
    if (req.rx_id == 0 && !req.has_poll &&
        ecuio_probe_join(p, r.rx_ids, r.tx_ids, &r.chan_count) > 0) {
        const ecuio_status_t st = build_channels(session, set, req, r);
        if (st != ECUIO_OK) {
            return st;
        }
    }
    session->module_range = ecuio_probe_range(
        p, r.rx_ids, r.chan_count, ecuio_engine_rpm_module_of(&r.engine));
    if (p.requests > 0) {
        /* SocketCAN keeps no session log: standard error has the line */
        char line[160];
        ecuio_probe_describe(p, line, sizeof line);
        std::fprintf(stderr, "socketcan: %s\n", line);
    }
    return ECUIO_OK;
}

/* The kernel's filter list on fd: count 0 passes nothing */
bool set_filters(int fd, const socketcan_filter* filters, size_t count)
{
    struct can_filter f[2 * ECUIO_MAX_CHANNELS];
    static_assert(SOCKETCAN_MAX_FILTERS <= 2 * ECUIO_MAX_CHANNELS,
                  "either list fits");
    for (size_t i = 0; i < count; ++i) {
        f[i].can_id = filters[i].id;
        f[i].can_mask = filters[i].mask;
    }
    return setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FILTER, f,
                      static_cast<socklen_t>(count * sizeof f[0])) == 0;
}

/* A CAN_RAW socket on the link, set up as ADR-0032 says: CAN FD,
 * error frames, the kernel's receive time, its drop count, the filters.
 * -1 with errno set on failure. */
int open_socket(const ecuio_socketcan_transport* t, int ifindex)
{
    const int fd =
        socket(PF_CAN, SOCK_RAW | SOCK_NONBLOCK | SOCK_CLOEXEC, CAN_RAW);
    if (fd < 0) {
        return -1;
    }
    const int on = 1;
    const can_err_mask_t errors = CAN_ERR_MASK;
    bool ok =
        setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FD_FRAMES, &on, sizeof on) == 0 &&
        setsockopt(fd, SOL_CAN_RAW, CAN_RAW_ERR_FILTER, &errors,
                   sizeof errors) == 0 &&
        setsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS, &on, sizeof on) == 0 &&
        setsockopt(fd, SOL_SOCKET, SO_RXQ_OVFL, &on, sizeof on) == 0;
    /* A requesting session hears its open modules' replies, and its own
     * requests back (the echo, ADR-0040) */
    if (t->requesting) {
        ok = ok &&
             setsockopt(fd, SOL_CAN_RAW, CAN_RAW_RECV_OWN_MSGS, &on,
                        sizeof on) == 0 &&
             ecuio_socketcan::set_channel_filters(t, fd, t->hearing);
    } else if (ok && t->filter_count > 0) {
        ok = set_filters(fd, t->filters, t->filter_count);
    }
    if (ok) {
        struct sockaddr_can addr;
        std::memset(&addr, 0, sizeof addr);
        addr.can_family = AF_CAN;
        addr.can_ifindex = ifindex;
        ok = bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof addr) ==
             0;
    }
    if (!ok) {
        const int err = errno;
        close(fd);
        errno = err;
        return -1;
    }
    return fd;
}

} // namespace

namespace ecuio_socketcan {

/* The link again, judged as attach judged it; its socket, or -1 while it
 * isn't back (gone, down, no longer listen-only) */
int reopen(const ecuio_socketcan_transport* t)
{
    socketcan_link link;
    bool found = false;
    if (!socketcan_find_link(t->name, &link, &found) || !found) {
        return -1;
    }
    if (t->requesting
            ? socketcan_judge_sender(link, t->want_baud) !=
                  socketcan_send_verdict::ok
            : socketcan_judge(link, t->want_baud) != socketcan_verdict::ok) {
        return -1;
    }
    return open_socket(t, link.index);
}

bool set_channel_filters(const ecuio_socketcan_transport* t, int fd,
                         uint32_t hearing)
{
    socketcan_filter filters[2 * ECUIO_MAX_CHANNELS];
    const size_t count = socketcan_channel_filters(
        t->rx_ids, t->tx_ids, t->chan_count, hearing, filters);
    return set_filters(fd, filters, count);
}

/* Waits up to ms for the stop; true when it came */
bool wait_for_stop(ecuio_socketcan_transport* t, uint32_t ms)
{
    struct pollfd p = {t->wake_fd, POLLIN, 0};
    (void)poll(&p, 1, static_cast<int>(ms));
    return t->stop.load();
}

/* The message's kernel stamp, and the receive queue's drop count */
uint64_t take_control(struct msghdr& msg, uint32_t& drops,
                      bool& overflow_pending)
{
    uint64_t kernel_ns = 0;
    for (struct cmsghdr* c = CMSG_FIRSTHDR(&msg); c != nullptr;
         c = CMSG_NXTHDR(&msg, c)) {
        if (c->cmsg_level != SOL_SOCKET) {
            continue;
        }
        if (c->cmsg_type == SCM_TIMESTAMPNS) {
            struct timespec ts;
            std::memcpy(&ts, CMSG_DATA(c), sizeof ts);
            kernel_ns = static_cast<uint64_t>(ts.tv_sec) * 1000000000u +
                        static_cast<uint64_t>(ts.tv_nsec);
        } else if (c->cmsg_type == SO_RXQ_OVFL) {
            uint32_t count;
            std::memcpy(&count, CMSG_DATA(c), sizeof count);
            if (count != drops) {
                overflow_pending = true;
                drops = count;
            }
        }
    }
    return kernel_ns;
}

rx_step recv_frame(ecuio_socketcan_transport* t, link_health& h,
                   socketcan_rx& rx)
{
    rx.iov = iovec{rx.raw, sizeof rx.raw};
    std::memset(&rx.msg, 0, sizeof rx.msg);
    rx.msg.msg_iov = &rx.iov;
    rx.msg.msg_iovlen = 1;
    rx.msg.msg_control = rx.control;
    rx.msg.msg_controllen = sizeof rx.control;
    rx.n = recvmsg(t->fd, &rx.msg, MSG_DONTWAIT);
    if (rx.n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return rx_step::stop;
        }
        if (errno == EINTR) {
            return rx_step::next;
        }
        link_on_read(h, true, false, false);
        close(t->fd);
        t->fd = -1;
        return rx_step::stop;
    }
    if (rx.n != static_cast<ssize_t>(CAN_MTU) &&
        rx.n != static_cast<ssize_t>(CANFD_MTU)) {
        return rx_step::next;
    }
    return rx_step::frame;
}

} // namespace ecuio_socketcan

namespace {

void socketcan_worker(ecuio_socketcan_transport* t)
{
    if (t->requesting) {
        request_worker(t);
        return;
    }
    ecuio_session_t* s = t->session;
    socketcan_clock clock;
    link_health h(s->last_error, s->error_count, s->record_link.get(), s,
                  t->epoch, &clock.last_out_us, &clock.last_host_us);
    ecuio_frame_t* frame = t->frame.get();
    uint32_t drops = 0; /* SO_RXQ_OVFL's count on this socket */
    bool overflow_pending = false;
    socketcan_rx rx;

    while (!t->stop.load()) {
        link_judge_waiting(h);
        if (t->fd < 0) {
            if (wait_for_stop(t, h.backoff_ms ? h.backoff_ms
                                              : LINK_BACKOFF_BASE_MS)) {
                break;
            }
            t->fd = reopen(t);
            if (t->fd < 0) {
                h.backoff_ms = link_backoff_next(
                    h.backoff_ms ? h.backoff_ms : LINK_BACKOFF_BASE_MS);
                continue;
            }
            drops = 0; /* a new socket counts from zero */
        }

        struct pollfd p[2] = {{t->fd, POLLIN, 0}, {t->wake_fd, POLLIN, 0}};
        const int ready = poll(p, 2, kWaitMs);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            /* ENOMEM and kin return at once: polling again would spin.
             * Back off and reopen, as for a failed read. */
            link_on_read(h, true, false, false);
            close(t->fd);
            t->fd = -1;
            continue;
        }
        if (p[1].revents != 0) {
            break;
        }
        if (ready == 0) {
            link_on_read(h, false, false, true); /* a quiet window */
            continue;
        }

        bool heard = false;
        for (int i = 0; i < kReadBurst; ++i) {
            const rx_step step = recv_frame(t, h, rx);
            if (step == rx_step::stop) {
                break;
            }
            if (step == rx_step::next) {
                continue;
            }
            const uint64_t kernel_ns =
                take_control(rx.msg, drops, overflow_pending);
            const uint8_t* raw = rx.raw;
            socketcan_raw in;
            std::memcpy(&in.can_id, raw, 4);
            in.len = raw[4];
            in.fd = rx.n == static_cast<ssize_t>(CANFD_MTU);
            in.fd_flags = in.fd ? raw[5] : 0;
            in.data = raw + 8;
            socketcan_to_frame(in, frame);
            const uint64_t host_us = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    host_clock::now() - t->epoch)
                    .count());
            frame->timestamp_us =
                socketcan_clock_step(clock, kernel_ns, host_us);
            if (overflow_pending) {
                frame->flags |= ECUIO_FRAME_FLAG_OVERFLOW;
                overflow_pending = false;
            }
            ecuio_session_dispatch_callbacks(s, frame);
            if (in.can_id & CAN_ERR_FLAG) {
                if (socketcan_error_is_hard(in.can_id)) {
                    link_on_read(h, true, false,
                                 false); /* bus-off, a restart */
                }
            } else {
                heard = true;
            }
        }
        if (heard) {
            link_on_read(h, false, true, false);
        }
    }
}

ecuio_status_t socketcan_start(ecuio_session_t* session, void* impl)
{
    (void)session;
    ecuio_socketcan_transport* t =
        static_cast<ecuio_socketcan_transport*>(impl);
    if (t == nullptr) {
        return ECUIO_ERR_NO_TRANSPORT;
    }
    if (t->worker.joinable()) {
        return ECUIO_OK; /* already running: idempotent */
    }
    return ecuio_guard([&] {
        t->worker = std::thread(socketcan_worker, t);
        return ECUIO_OK;
    });
}

void socketcan_detach(ecuio_session_t* session, void* impl)
{
    (void)session;
    ecuio_socketcan_transport* t =
        static_cast<ecuio_socketcan_transport*>(impl);
    if (t == nullptr) {
        return;
    }
    t->stop.store(true);
    const uint64_t one = 1;
    (void)!write(t->wake_fd, &one, sizeof one);
    if (t->worker.joinable()) {
        t->worker.join();
    }
    delete t;
}

const ecuio_transport_ops_t kSocketCanTransportOps = {socketcan_start,
                                                      socketcan_detach};

/* The detail for an interface attach won't listen on */
void refuse(const socketcan_link& l, socketcan_verdict v, uint32_t want_baud)
{
    char why[512];
    socketcan_refusal(l, v, want_baud, why, sizeof why);
    ecuio_detail_set("%s", why);
}

/* The detail for an interface a requesting session won't send through */
void refuse_sender(const socketcan_link& l, socketcan_send_verdict v,
                   uint32_t want_baud)
{
    char why[512];
    socketcan_send_refusal(l, v, want_baud, why, sizeof why);
    ecuio_detail_set("%s", why);
}

} // namespace

extern "C" ecuio_status_t
ecuio_socketcan_transport_attach(ecuio_session_t* session, const char* uri,
                                 const ecuio_uri_query* query)
{
    if (session->transport != nullptr) {
        return ECUIO_OK; /* idempotent */
    }
    const char* body = uri + std::strlen("socketcan://");
    const char* q = std::strchr(body, '?');
    const size_t body_len =
        q != nullptr ? static_cast<size_t>(q - body) : std::strlen(body);
    if (!socketcan_name_ok(body, body_len)) {
        ecuio_detail_set("socketcan:// needs an interface's name, as ip link "
                         "shows it (can0): 1 to 15 letters, digits, '_', '-' "
                         "or '.'");
        return ECUIO_ERR_BAD_URI;
    }

    /* A profile that declares channels asks its ECUs (ADR-0040); any other
     * listens (ADR-0032) */
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    const bool requesting = set != nullptr && set->channel_count > 0;

    uint32_t want_baud = 0;
    socketcan_filter filters[SOCKETCAN_MAX_FILTERS];
    size_t filter_count = 0;
    request_params req;
    for (size_t i = 0; i < query->count; ++i) { /* duplicates: last wins */
        const ecuio_uri::param& p = query->params[i];
        const char* wanted = nullptr;
        if (requesting && !p.is("baud")) {
            if (ecuio_request_param(p, &req, &wanted) && wanted != nullptr) {
                ecuio_detail_bad_value(p, wanted);
                return ECUIO_ERR_BAD_URI;
            }
            continue;
        }
        if (!requesting &&
            (p.is("txid") || p.is("poll") || p.is("probe") ||
             p.is("identify") || p.is("diagnose") || p.is("pack") ||
             p.is("packframes") || p.is("scan") || p.is("gap") ||
             p.is("session") || p.is("keepalive_ms"))) {
            ecuio_detail_set("?%.*s= belongs to a profile that asks an ECU, "
                             "and this one only listens",
                             static_cast<int>(p.key_len), p.key);
            return ECUIO_ERR_BAD_URI;
        }
        if (p.is("baud")) {
            uint32_t v = 0;
            if (!socketcan_detail::number(p.val, p.val_len, &v) ||
                (v != 500000 && v != 250000)) {
                ecuio_detail_set("?baud= takes 500000 or 250000");
                return ECUIO_ERR_BAD_URI;
            }
            want_baud = v;
        } else if (p.is("filter")) {
            filter_count = socketcan_parse_filters(p.val, p.val_len, filters);
            if (filter_count == 0) {
                ecuio_detail_set("?filter= takes 1 to %d CAN IDs joined by "
                                 "',', each with an optional /mask "
                                 "(0x7E8,0x18DA00F1/0x1FFF00FF)",
                                 static_cast<int>(SOCKETCAN_MAX_FILTERS));
                return ECUIO_ERR_BAD_URI;
            }
        }
    }

    char name[SOCKETCAN_IFNAME_MAX + 1] = {};
    std::memcpy(name, body, body_len);
    socketcan_link link;
    /* Every allocation from here is inside the try: a bad_alloc becomes
     * OUT_OF_MEMORY, never an exception out of ecuio_session_create */
    const ecuio_status_t made = ecuio_guard([&] {
        bool found = false;
        if (!socketcan_find_link(name, &link, &found)) {
            ecuio_detail_set("couldn't read the network interfaces: %s",
                             why(errno).c_str());
            return ECUIO_ERR_LOAD_FAILED;
        }
        if (!found) {
            ecuio_detail_set("no network interface is named %s", name);
            return ECUIO_ERR_LOAD_FAILED;
        }
        if (requesting) {
            const socketcan_send_verdict verdict =
                socketcan_judge_sender(link, want_baud);
            if (verdict != socketcan_send_verdict::ok) {
                refuse_sender(link, verdict, want_baud);
                return verdict == socketcan_send_verdict::no_rate ||
                               verdict == socketcan_send_verdict::wrong_rate
                           ? ECUIO_ERR_BAD_URI
                           : ECUIO_ERR_LOAD_FAILED;
            }
        } else {
            const socketcan_verdict verdict = socketcan_judge(link, want_baud);
            if (verdict != socketcan_verdict::ok) {
                refuse(link, verdict, want_baud);
                return verdict == socketcan_verdict::wrong_rate
                           ? ECUIO_ERR_BAD_URI
                           : ECUIO_ERR_LOAD_FAILED;
            }
        }

        std::unique_ptr<ecuio_socketcan_transport> impl(
            new ecuio_socketcan_transport());
        impl->session = session;
        std::memcpy(impl->name, name, sizeof impl->name);
        impl->want_baud = want_baud;
        std::copy(filters, filters + filter_count, impl->filters);
        impl->filter_count = filter_count;
        impl->frame.reset(new ecuio_frame_t());
        if (requesting) {
            ecuio_socketcan_transport& r = *impl;
            r.requesting = true;
            r.chan_count = ecuio_resolve_channels(set, req, r.rx_ids, r.tx_ids);
            ecuio_status_t st = build_channels(session, set, req, r);
            if (st == ECUIO_OK) {
                st = probe_modules(session, set, req, r, link.index);
            }
            if (st != ECUIO_OK) {
                return st;
            }
            const ecuio_status_t tables = ecuio_session_set_modules(
                session, r.rx_ids, r.tx_ids, r.chan_count);
            if (tables != ECUIO_OK) {
                return tables;
            }
            r.isotp.reset(new isotp_rx());
            r.isotp->timed = true;
            r.sender.reset(new isotp_tx());
            r.reply.reset(new ecuio_frame_t());
            r.proof = socketcan_proof_for(link);
            const int64_t unproven_us = g_vcan_unproven_us.load();
            if (unproven_us > 0 && link.is_vcan()) {
                r.proof.proven = false; /* TEST-ONLY: the proof on vcan */
                r.proof.quiet_us = unproven_us;
            }
        }
        /* The driver, not the name, says no car is on it (consent_gate.h) */
        session->no_car_bus = link.is_vcan() && !vcan_as_can();
        impl->fd = open_socket(impl.get(), link.index);
        if (impl->fd < 0) {
            ecuio_detail_set("%s: %s", name, why(errno).c_str());
            return ECUIO_ERR_LOAD_FAILED;
        }
        impl->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (impl->wake_fd < 0) {
            ecuio_detail_set("%s: %s", name, why(errno).c_str());
            return ECUIO_ERR_LOAD_FAILED;
        }
        impl->epoch = host_clock::now();
        session->transport =
            new ecuio_transport_t{&kSocketCanTransportOps, nullptr};
        session->transport->impl = impl.release();
        session->judges_link = true;
        session->wire_frames = !requesting;
        return ECUIO_OK;
    });
    if (made != ECUIO_OK) {
        return made;
    }
    session->info.backend = ECUIO_BACKEND_SOCKETCAN;
    session->info.baud = link.is_can() && link.has_bitrate ? link.bitrate : 0;
    if (link.listen_only()) {
        session->info.flags |= ECUIO_SESSION_INFO_LISTEN_ONLY;
    }
    if (requesting) {
        auto* t =
            static_cast<ecuio_socketcan_transport*>(session->transport->impl);
        session->info.protocol_id =
            static_cast<uint32_t>(ECUIO_PT_PROTOCOL_ISO15765);
        ecuio_seed_reports(session, t->engine, t->rx_ids, t->chan_count);
    }
    return ECUIO_OK;
}

#ifdef ECUIO_TEST_SEAMS
extern "C" void ecuio_socketcan_set_vcan_unproven(int64_t quiet_us)
{
    g_vcan_unproven_us.store(quiet_us > 0 ? quiet_us : 0);
}

extern "C" void ecuio_socketcan_test_vcan_as_can(int on)
{
    g_vcan_as_can.store(on != 0);
}
#endif

#endif /* ECUIO_HAVE_SOCKETCAN */
