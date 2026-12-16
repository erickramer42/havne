#include "dvi_transport.h"

#include "conversation_bind.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "elm327_stream.h"
#include "elm327_tcp.h"
#include "error_detail.h"
#include "precise_wait.h"
#include "request_setup.h"
#include "session.h"
#include "status_guard.h"
#include "uri_query.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <thread>

extern "C" const char* const ecuio_dvi_query_keys[] = {
    "baud",     "serial",   "filter",       "txid",       "poll",    "probe",
    "identify", "diagnose", "pack",         "scan",       "gap",     "profile",
    "did",      "session",  "keepalive_ms", "packframes", nullptr};

namespace ecuio_dvi {

namespace {

ecuio_status_t open_port(transport* t, char* why, uint32_t why_cap)
{
    if (t->stream) {
        return elm327_stream_open(t->port_name, &t->stop.flag(), &t->port, why,
                                  why_cap);
    }
    return t->opener(t->port_name, t->serial_baud, &t->port, why, why_cap);
}

}

void close_port(transport* t)
{
    if (t->port_open) {
        t->port.ops->close(t->port.impl);
        t->port_open = false;
        elm327_log_write(t->log, "%s closed", t->port_name);
    }
    t->configured = false;
    t->reader.clear();
    t->write_open = false;
}

bool reconnect(transport* t)
{
    if (!t->port_open) {
        char why[128];
        if (open_port(t, why, sizeof(why)) != ECUIO_OK) {
            elm327_log_write(t->log, "reopening %s failed: %s", t->port_name,
                             why);
            return false;
        }
        t->port_open = true;
        elm327_log_write(t->log, "%s reopened", t->port_name);
    }
    return run_setup(t) == ECUIO_OK;
}

bool backoff_sleep(transport* t, uint32_t ms)
{
    ecuio_precise_wait plain(false);
    return plain.sleep_until(std::chrono::steady_clock::now() +
                                 std::chrono::milliseconds(ms),
                             t->stop);
}

bool asks_nothing(const transport* t)
{
    return t->engine.count == 0 && t->engine.scan_count == 0 &&
           !ecuio_session_may_talk(t->session, t->rx_ids, t->tx_ids,
                                   t->chan_count);
}

namespace {

ecuio_status_t dvi_start(ecuio_session_t* session, void* impl)
{
    auto* t = static_cast<transport*>(impl);
    if (t->worker.joinable()) {
        return ECUIO_OK;
    }
    char line[ECUIO_CONSENT_LOG_LINE_MAX];
    if (ecuio_consent_log_line(session, line, sizeof line)) {
        elm327_log_write(t->log, "%s", line);
    }

    if (t->listen_only && !asks_nothing(t)) {
        t->configured = false;
    }
    t->stop.reset();
    return ecuio_guard([&] {
        t->worker = std::thread(dvi_worker, t);
        return ECUIO_OK;
    });
}

void dvi_detach(ecuio_session_t* session, void* impl)
{
    (void)session;
    auto* t = static_cast<transport*>(impl);
    if (t->worker.joinable()) {
        t->stop.request();
        t->worker.join();
    }
    elm327_log_write(t->log, "the session closes");
    leave_dvi(t);
    close_port(t);
    delete t;
}

const ecuio_transport_ops_t kDviOps = {dvi_start, dvi_detach};

ecuio_status_t parse_query(const ecuio_uri_query* query, transport* t,
                           request_params* req)
{
    for (size_t i = 0; i < query->count; ++i) {
        const ecuio_uri::param& q = query->params[i];
        unsigned long v = 0;
        const char* wanted = nullptr;
        if (q.is("baud")) {
            if (!ecuio_parse_number(q.val, q.val_len, &v) ||
                dvi_baud_index(v) < 0) {
                wanted = "500000 or 250000";
            } else {
                t->can_baud = v;
            }
        } else if (q.is("serial")) {
            if (!ecuio_parse_number(q.val, q.val_len, &v) || v < 300 ||
                v > 4000000) {
                wanted = "a serial rate from 300 to 4000000";
            } else {
                t->serial_baud = static_cast<uint32_t>(v);
                t->serial_given = true;
            }
        } else {
            (void)ecuio_request_param(q, req, &wanted);
        }
        if (wanted != nullptr) {
            ecuio_detail_bad_value(q, wanted);
            return ECUIO_ERR_BAD_URI;
        }
    }
    return ECUIO_OK;
}

ecuio_status_t read_uri(const char* uri, const ecuio_uri_query* query,
                        transport* t, request_params* req)
{
    const char* name = uri + strlen("dvi://");
    const char* q = strchr(name, '?');
    const size_t name_len =
        (q != nullptr) ? static_cast<size_t>(q - name) : strlen(name);
    if (name_len == 0) {
        ecuio_detail_set("dvi:// needs a port: %s, or %s",
                         elm327_port_name_example(), elm327_tcp_example());
        return ECUIO_ERR_BAD_URI;
    }
    t->tcp = elm327_tcp_address(name, name_len, nullptr, nullptr);
    t->stream = !t->tcp && elm327_stream_name(name, name_len);
    if (!t->tcp && !t->stream && !elm327_port_name_ok(name, name_len)) {
        ecuio_detail_set("the port must be %s, or %s",
                         elm327_port_name_example(), elm327_tcp_example());
        return ECUIO_ERR_BAD_URI;
    }
    memcpy(t->port_name, name, name_len);
    t->port_name[name_len] = '\0';
    const ecuio_status_t st = parse_query(query, t, req);
    if (st != ECUIO_OK) {
        return st;
    }
    if ((t->tcp || t->stream) && t->serial_given) {
        ecuio_detail_set("?serial= is a serial port's rate, and %s is %s, "
                         "which has none",
                         t->port_name,
                         t->tcp ? "a TCP address" : "an app's stream");
        return ECUIO_ERR_BAD_URI;
    }
    return ECUIO_OK;
}

ecuio_status_t build_channels(ecuio_session_t* session,
                              const request_params& req, transport* t)
{
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    uint32_t wide = 0;
    for (uint32_t i = 0; i < t->chan_count; ++i) {
        if (ecuio_channel_is_29bit(t->rx_ids[i], t->tx_ids[i])) {
            ++wide;
        }
    }
    if (wide != 0 && wide != t->chan_count) {
        ecuio_detail_set("the channels mix 11-bit and 29-bit IDs, which one "
                         "connection can't carry");
        return ECUIO_ERR_BAD_URI;
    }
    if (t->chan_count > DVI_FILTERS_MAX) {
        ecuio_detail_set("dvi:// holds one adapter filter per channel, at "
                         "most %u, and this session has %u channels",
                         static_cast<unsigned>(DVI_FILTERS_MAX),
                         static_cast<unsigned>(t->chan_count));
        return ECUIO_ERR_BAD_URI;
    }
    t->ext29 = wide != 0;
    const ecuio_status_t st = ecuio_build_requests(
        session, set, req, t->rx_ids, t->tx_ids, t->chan_count, &t->engine,
        &t->probe, &t->identify);
    if (st != ECUIO_OK) {
        return st;
    }
    t->engine.pdu_max = ECUIO_ENGINE_PDU_MAX;
    ecuio_attach_timing(t->engine, t->timing, ECUIO_TIMING_CLOCK_HOST);

    ecuio_engine_slots(&t->engine, ECUIO_ENGINE_INFLIGHT_DEFAULT, 1);
    return ECUIO_OK;
}

ecuio_status_t plan_requests(ecuio_session_t* session,
                             const request_params& req, transport* t)
{
    t->chan_count = ecuio_resolve_channels(ecuio_session_signal_set(session),
                                           req, t->rx_ids, t->tx_ids);
    const ecuio_status_t st = build_channels(session, req, t);
    if (st != ECUIO_OK) {
        return st;
    }
    if (asks_nothing(t) && t->chan_count == 0) {
        ecuio_detail_set("dvi:// listens on its channels' IDs, and this "
                         "session has none: add ?filter=, or use a profile "
                         "that declares a channel");
        return ECUIO_ERR_NOT_IMPLEMENTED;
    }
    return ECUIO_OK;
}

void log_heading(transport* t, const char* uri)
{
    if (!elm327_log_is_open(t->log)) {
        return;
    }
    char text[512];
    elm327_log_text(uri, strlen(uri), text, sizeof(text));
    elm327_log_write(t->log, "Havne DVI wire log (ADR-0074), core %s",
                     ecuio_version_string());
    elm327_log_write(t->log, "uri %s", text);
    char link[48];
    if (t->tcp) {
        snprintf(link, sizeof(link), "over TCP");
    } else if (t->stream) {
        snprintf(link, sizeof(link), "(app stream)");
    } else {
        snprintf(link, sizeof(link), "at %u bit/s",
                 static_cast<unsigned>(t->serial_baud));
    }
    elm327_log_write(t->log, "%s %s; CAN at %lu bit/s; %s", t->port_name, link,
                     t->can_baud,
                     t->log.requests
                         ? "every frame (ECUIO_SUR_LOG_FRAMES=1)"
                         : "the entry, the setup and the link's events; the "
                           "frames with ECUIO_SUR_LOG_FRAMES=1");
}

ecuio_status_t open_adapter(transport* t, const char* uri)
{
    ecuio_elm327_port_open_t opener = elm327_port_opener();
    t->opener = (opener != nullptr) ? opener : elm327_port_open_os;
    char why[128] = "";
    ecuio_status_t st = open_port(t, why, sizeof(why));
    if (st != ECUIO_OK) {
        ecuio_detail_set("%s: %s", t->port_name, why);
        return st;
    }
    t->port_open = true;
    elm327_log_open(t->log);
    log_heading(t, uri);
    st = run_setup(t);
    if (st != ECUIO_OK) {
        close_port(t);
    }
    return st;
}

ecuio_status_t probe_modules(ecuio_session_t* session,
                             const request_params& req, transport* t)
{
    if (t->listen_only) {
        return ECUIO_OK;
    }
    ecuio_probe p;
    ecuio_status_t st =
        ecuio_start_probe_on().load() ? run_probe(t, &p) : ECUIO_OK;
    if (st == ECUIO_OK && req.rx_id == 0 && !req.has_poll &&
        ecuio_probe_join(p, t->rx_ids, t->tx_ids, &t->chan_count) > 0) {
        t->chan_count = (std::min)(t->chan_count, DVI_FILTERS_MAX);
        st = build_channels(session, req, t);
    }
    if (st == ECUIO_OK && p.requests > 0 && !t->ext29) {
        st = set_channel_filters(t);
    }
    if (st != ECUIO_OK) {
        return st;
    }
    t->range = ecuio_probe_range(p, t->rx_ids, t->chan_count,
                                 ecuio_engine_rpm_module_of(&t->engine));
    if (p.requests > 0) {
        char line[160];
        ecuio_probe_describe(p, line, sizeof line);
        elm327_log_write(t->log, "%s", line);
    }
    return ECUIO_OK;
}

ecuio_status_t hand_over(ecuio_session_t* session,
                         std::unique_ptr<transport>& t)
{
    auto* wrap = new (std::nothrow) ecuio_transport_t();
    if (wrap == nullptr) {
        close_port(t.get());
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    wrap->ops = &kDviOps;
    t->session = session;
    describe_session(t.get(), &session->info);
    session->battery.source = true;
    const ecuio_status_t st =
        ecuio_session_set_modules(session, t->rx_ids, t->tx_ids, t->chan_count);
    if (st != ECUIO_OK) {
        delete wrap;
        close_port(t.get());
        return st;
    }
    session->module_range = t->range;
    ecuio_seed_reports(session, t->engine, t->rx_ids, t->chan_count);
    t->epoch = host_clock::now();
    session->judges_link = true;
    wrap->impl = t.release();
    session->transport = wrap;
    return ECUIO_OK;
}

ecuio_status_t dvi_attach(ecuio_session_t* session, const char* uri,
                          const ecuio_uri_query* query)
{
    if (session->transport != nullptr) {
        return ECUIO_OK;
    }
    std::unique_ptr<transport> t(new (std::nothrow) transport());
    if (t == nullptr) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    t->out_cap = size_t{ECUIO_ENGINE_PDU_MAX} + 16;
    t->out.reset(new (std::nothrow) uint8_t[t->out_cap]);
    if (t->out == nullptr) {
        return ECUIO_ERR_OUT_OF_MEMORY;
    }
    t->session = session;
    t->isotp.timed = true;
    request_params req;
    ecuio_status_t st = read_uri(uri, query, t.get(), &req);
    if (st != ECUIO_OK) {
        return st;
    }
    st = plan_requests(session, req, t.get());
    if (st != ECUIO_OK) {
        return st;
    }
    st = open_adapter(t.get(), uri);
    if (st != ECUIO_OK) {
        return st;
    }
    st = probe_modules(session, req, t.get());
    if (st != ECUIO_OK) {
        close_port(t.get());
        return st;
    }
    return hand_over(session, t);
}

}

}

extern "C" ecuio_status_t
ecuio_dvi_transport_attach(ecuio_session_t* session, const char* uri,
                           const struct ecuio_uri_query* query)
{
    return ecuio_dvi::dvi_attach(session, uri, query);
}
