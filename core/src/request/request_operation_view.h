#ifndef ECUIO_REQUEST_OPERATION_VIEW_H
#define ECUIO_REQUEST_OPERATION_VIEW_H

#include "operation/operation_session.h"
#include "request_engine.h"
#include "request_operation_codes.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ecuio_operation {

inline uint32_t end_code(run_end e)
{
    switch (e) {
    case run_end::canceled:
        return ECUIO_OPERATION_END_CANCELED;
    case run_end::refused:
        return ECUIO_OPERATION_END_REFUSED;
    case run_end::no_answer:
        return ECUIO_OPERATION_END_NO_ANSWER;
    case run_end::bad_reply:
        return ECUIO_OPERATION_END_BAD_REPLY;
    case run_end::identity_unmatched:
        return ECUIO_OPERATION_END_IDENTITY_UNMATCHED;
    case run_end::session_lost:
        return ECUIO_OPERATION_END_SESSION_LOST;
    case run_end::unlock_refused:
        return ECUIO_OPERATION_END_UNLOCK_REFUSED;
    case run_end::link_lost:
        return ECUIO_OPERATION_END_LINK_LOST;
    case run_end::engine_running:
        return ECUIO_OPERATION_END_ENGINE_RUNNING;
    case run_end::moving:
        return ECUIO_OPERATION_END_MOVING;
    case run_end::voltage_low:
        return ECUIO_OPERATION_END_VOLTAGE_LOW;
    case run_end::voltage_high:
        return ECUIO_OPERATION_END_VOLTAGE_HIGH;
    case run_end::outside_plan:
        return ECUIO_OPERATION_END_OUTSIDE_PLAN;
    case run_end::no_engine_speed:
        return ECUIO_OPERATION_END_NO_ENGINE_SPEED;
    case run_end::no_vehicle_speed:
        return ECUIO_OPERATION_END_NO_VEHICLE_SPEED;
    case run_end::none:
    case run_end::complete:
    case run_end::file:
        break;
    }
    return ECUIO_OPERATION_END_FILE;
}

/* An end in words for a person; a file's are the sink's own */
inline const char* end_words(uint32_t end, bool write)
{
    switch (end) {
    case ECUIO_OPERATION_END_SAVED:
        return "";
    case ECUIO_OPERATION_END_CANCELED:
        return write ? "the run was stopped: nothing was written"
                     : "the read was stopped: nothing was kept";
    case ECUIO_OPERATION_END_REFUSED:
        return write ? "the module refused a request: nothing was written"
                     : "the module refused a request: nothing was kept";
    case ECUIO_OPERATION_END_NO_ANSWER:
        return write ? "the module stopped answering: nothing was written"
                     : "the module stopped answering: nothing was kept";
    case ECUIO_OPERATION_END_BAD_REPLY:
        return write ? "the module's answer wasn't what its request asks "
                       "for: nothing was written"
                     : "the module's answer wasn't what its request asks "
                       "for: nothing was kept";
    case ECUIO_OPERATION_END_SESSION_LOST:
        return write ? "the module left its session: nothing was written"
                     : "the module left its session: nothing was kept";
    case ECUIO_OPERATION_END_UNLOCK_REFUSED:
        return write ? "the module's level stayed locked: nothing was written"
                     : "the module's level stayed locked: nothing was read";
    case ECUIO_OPERATION_END_LINK_LOST:
        return write ? "a request could not be sent: nothing was written"
                     : "a request could not be sent: nothing was kept";
    case ECUIO_OPERATION_END_OUTSIDE_PLAN:
        return "core stopped a request outside the plan's memory map before "
               "it went out: nothing was kept";
    default:
        return "the copy could not be written";
    }
}

inline bool writes(const session_run& o)
{
    return o.p->has_flash || o.v.write;
}

inline const char* untouched(const session_run& o)
{
    return writes(o) ? "nothing was written" : "nothing was read";
}

inline void unread_speed_words(const session_run& o, bool rpm, char* out,
                               size_t cap)
{
    const uint32_t n = rpm ? o.k.rpm_sent : o.k.kmh_sent;
    char sent[24];
    if (n == 0) {
        std::snprintf(sent, sizeof sent, "never sent");
    } else {
        std::snprintf(sent, sizeof sent, "sent %u time%s",
                      static_cast<unsigned>(n), n == 1 ? "" : "s");
    }
    std::snprintf(out, cap,
                  "no module read the %s speed (%s, %s): a %s needs it read "
                  "as stopped; %s",
                  rpm ? "engine's" : "vehicle's", rpm ? "01 0C" : "01 0D", sent,
                  rpm ? "run" : "write", untouched(o));
}

/* An end's words with what the checks read */
inline void words_of(const session_run& o, uint32_t end, char* out, size_t cap)
{
    const run& r = o.r;
    if (end == ECUIO_OPERATION_END_BAD_REPLY &&
        r.fault == block_fault::confirm) {
        std::snprintf(out, cap,
                      "the block at offset %llu of \"%.40s\", read twice "
                      "after a request asked again, did not match: nothing "
                      "was kept",
                      static_cast<unsigned long long>(r.offset),
                      o.p->steps[r.step].name.c_str());
    } else if (end == ECUIO_OPERATION_END_BAD_REPLY &&
               r.fault != block_fault::none) {
        std::snprintf(out, cap,
                      "the block at offset %llu of \"%.40s\" came back with "
                      "%s %u, not %u: nothing was kept",
                      static_cast<unsigned long long>(r.offset),
                      o.p->steps[r.step].name.c_str(),
                      r.fault == block_fault::counter ? "counter" : "length",
                      static_cast<unsigned>(r.fault_got),
                      static_cast<unsigned>(r.fault_want));
    } else if (end == ECUIO_OPERATION_END_IDENTITY_UNMATCHED) {
        std::snprintf(out, cap, "%.136s: nothing was written",
                      o.identity_words);
    } else if (end == ECUIO_OPERATION_END_ENGINE_RUNNING) {
        std::snprintf(out, cap,
                      "the engine is running (%u rpm): switch it off by the "
                      "key; %s",
                      static_cast<unsigned>(o.k.rpm), untouched(o));
    } else if (end == ECUIO_OPERATION_END_MOVING) {
        std::snprintf(out, cap, "the vehicle is moving (%u km/h): %s",
                      static_cast<unsigned>(o.k.kmh), untouched(o));
    } else if (end == ECUIO_OPERATION_END_NO_ENGINE_SPEED ||
               end == ECUIO_OPERATION_END_NO_VEHICLE_SPEED) {
        unread_speed_words(o, end == ECUIO_OPERATION_END_NO_ENGINE_SPEED, out,
                           cap);
    } else if (end == ECUIO_OPERATION_END_VOLTAGE_LOW && o.v.write &&
               !o.v.has) {
        std::snprintf(out, cap,
                      "no battery reading at the adapter: a write "
                      "needs one; nothing was written");
    } else if (end == ECUIO_OPERATION_END_VOLTAGE_LOW && o.v.write) {
        std::snprintf(out, cap,
                      "the battery reads %u.%u V at the adapter, under the "
                      "%u.%u V a write needs: connect a charger; nothing was "
                      "written",
                      static_cast<unsigned>(o.v.mv / 1000),
                      static_cast<unsigned>(o.v.mv % 1000 / 100),
                      static_cast<unsigned>(kWriteStartFloorMv / 1000),
                      static_cast<unsigned>(kWriteStartFloorMv % 1000 / 100));
    } else if (end == ECUIO_OPERATION_END_VOLTAGE_HIGH) {
        std::snprintf(out, cap,
                      "the battery reads %u.%u V at the adapter: set the "
                      "charger to its power-supply mode (24 V systems aren't "
                      "supported); %s",
                      static_cast<unsigned>(o.v.mv / 1000),
                      static_cast<unsigned>(o.v.mv % 1000 / 100), untouched(o));
    } else {
        std::snprintf(out, cap, "%s", end_words(end, o.p->has_flash));
    }
}

/* The checks' engine module: another channel that hears, never a
 * functional one; UINT32_MAX for none */
inline uint32_t check_engine_of(const ecuio_request_engine* e, uint32_t target)
{
    const uint32_t m = ecuio_engine_clear_rpm_module(e);
    return m < e->chan_count && m != target && !e->chans[m].functional &&
                   ecuio_engine_module_hears(e->chans[m])
               ? m
               : UINT32_MAX;
}

/* The phase the machine's place reads as */
inline uint32_t phase_of(const session_run& o)
{
    if (o.checking) {
        return ECUIO_OPERATION_PHASE_PRECONDITIONS;
    }
    if (o.keyoff == keyoff_step::asking) {
        return ECUIO_OPERATION_PHASE_IGNITION_OFF;
    }
    if (o.own == own_step::leaving ||
        ((o.own == own_step::entered || o.own == own_step::tried) &&
         o.r.at == run_stage::done)) {
        return ECUIO_OPERATION_PHASE_LEAVING;
    }
    switch (o.r.at) {
    case run_stage::enter:
        return ECUIO_OPERATION_PHASE_UNLOCKING;
    case run_stage::done:
        return ECUIO_OPERATION_PHASE_SAVING;
    default:
        return ECUIO_OPERATION_PHASE_READING;
    }
}

inline uint32_t flash_phase_of(const session_run& o)
{
    if (o.checking) {
        return ECUIO_OPERATION_PHASE_PRECONDITIONS;
    }
    if (o.keyoff == keyoff_step::asking) {
        return ECUIO_OPERATION_PHASE_IGNITION_OFF;
    }
    if (o.own == own_step::leaving || o.r.at == run_stage::done) {
        return ECUIO_OPERATION_PHASE_LEAVING;
    }
    if (o.r.at != run_stage::flash) {
        return ECUIO_OPERATION_PHASE_UNLOCKING;
    }
    switch (o.f.at) {
    case flash_stage::erase:
        return ECUIO_OPERATION_PHASE_ERASING;
    case flash_stage::check:
    case flash_stage::read_back:
        return ECUIO_OPERATION_PHASE_VERIFYING;
    case flash_stage::done:
        return ECUIO_OPERATION_PHASE_LEAVING;
    default:
        return ECUIO_OPERATION_PHASE_WRITING;
    }
}

/* What the run has read, as the view's checks */
inline uint32_t checks_of(const session_run& o)
{
    const volts& v = o.v;
    return o.start_checks | o.codes_checks |
           (o.k.has_rpm ? ECUIO_OPERATION_CHECK_RPM : 0u) |
           (o.k.has_kmh ? ECUIO_OPERATION_CHECK_KMH : 0u) |
           (o.k.moving_seen ? ECUIO_OPERATION_CHECK_MOVING : 0u) |
           (v.has ? ECUIO_OPERATION_CHECK_VOLTS : 0u) |
           (v.from_ecu ? ECUIO_OPERATION_CHECK_VOLTS_FROM_ECU : 0u) |
           (v.low_warn ? ECUIO_OPERATION_CHECK_VOLTS_LOW : 0u) |
           (v.high_warn ? ECUIO_OPERATION_CHECK_VOLTS_HIGH : 0u) |
           (v.sagged ? ECUIO_OPERATION_CHECK_VOLTS_SAG : 0u) |
           (o.p->has_kernel && o.p->helper.dfi != 0
                ? ECUIO_OPERATION_CHECK_DFI_CLAIMED
                : 0u) |
           (o.verdict == identity::match ? ECUIO_OPERATION_CHECK_IDENT_MATCHED
                                         : 0u) |
           (o.f.verified ? ECUIO_OPERATION_CHECK_READ_BACK : 0u) |
           (o.f.erased ? ECUIO_OPERATION_CHECK_ERASED : 0u) |
           (o.f.wrote ? ECUIO_OPERATION_CHECK_WROTE : 0u) |
           ((o.restore || o.current_expect.on) &&
                    o.identity_judged &&
                    o.verdict == identity::unchecked
                ? ECUIO_OPERATION_CHECK_IDENT_UNCHECKED
                : 0u);
}

} // namespace ecuio_operation

#endif /* ECUIO_REQUEST_OPERATION_VIEW_H */
