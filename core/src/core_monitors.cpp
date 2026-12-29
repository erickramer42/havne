#include "ecuio/core.h"
#include "error_detail.h"
#include "part_written.h"
#include "run_holds.h"
#include "session.h"

#include <mutex>

extern "C" {

ecuio_status_t ecuio_session_read_monitors(ecuio_session_t* session,
                                           uint32_t channel,
                                           uint32_t* out_read_id)
{
    if (session == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (session->closed.load()) {
        return ECUIO_ERR_SESSION_CLOSED;
    }
    if (!session->codes.askable) {
        ecuio_detail_set("this session sends no requests: it can't read a "
                         "module's monitor results");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    uint32_t modules = 0;
    uint32_t rx_id = 0;
    {
        std::lock_guard<std::mutex> lock(session->support_mutex);
        modules = session->support_count;
        if (channel < session->support.size()) {
            rx_id = session->support[channel].rx_id;
        }
    }
    if (channel >= modules || channel >= ECUIO_MAX_CHANNELS) {
        ecuio_detail_set("channel %u: the session has %u modules",
                         static_cast<unsigned>(channel),
                         static_cast<unsigned>(modules));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    if (ecuio_module_part_written(session, channel)) {
        return ecuio_refuse_part_written(session, channel);
    }
    if (const ecuio_status_t run = ecuio_refuse_run_holds(session);
        run != ECUIO_OK) {
        return run;
    }
    ecuio_monitor_slot& m = session->monitors;
    std::lock_guard<std::mutex> lock(m.mutex);
    if (m.running || m.asked != m.taken) {
        ecuio_detail_set("a monitor read is still running");
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    m.channel = channel;
    m.report = ecuio_monitor_report_t{};
    m.report.struct_size = sizeof m.report;
    m.report.read_id = ++m.asked;
    m.report.channel = channel;
    m.report.rx_id = rx_id;
    m.report.state = ECUIO_MONITOR_READ_WAITING;
    if (out_read_id != nullptr) {
        *out_read_id = m.report.read_id;
    }
    return ECUIO_OK;
}

ecuio_status_t ecuio_session_get_monitors(const ecuio_session_t* session,
                                          ecuio_monitor_report_t* out_report)
{
    if (session == nullptr || out_report == nullptr) {
        return ECUIO_ERR_NULL_ARGUMENT;
    }
    if (out_report->struct_size < sizeof *out_report) {
        ecuio_detail_set("struct_size %u: set it to sizeof the report, %u",
                         static_cast<unsigned>(out_report->struct_size),
                         static_cast<unsigned>(sizeof *out_report));
        return ECUIO_ERR_INVALID_ARGUMENT;
    }
    ecuio_monitor_slot& m = session->monitors;
    std::lock_guard<std::mutex> lock(m.mutex);
    *out_report = m.report;
    out_report->struct_size = sizeof *out_report;
    return ECUIO_OK;
}
}
