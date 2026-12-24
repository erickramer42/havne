#ifndef ECUIO_OPERATION_CHECKS_H
#define ECUIO_OPERATION_CHECKS_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

constexpr bool ecuio_check_allowed(uint8_t sid, uint8_t pid)
{
    return sid == 0x01 &&
           (pid == 0x0C || pid == 0x0D || pid == 0x40 || pid == 0x42);
}

/* A run's own session requests: the programming session's entry, and its
 * leave by the default session or a reset */
constexpr bool ecuio_operation_session_allowed(uint8_t sid, uint8_t sub)
{
    return (sid == 0x10 && (sub == 0x02 || sub == 0x01)) ||
           (sid == 0x11 && sub == 0x01) || (sid == 0x3E && sub == 0x00);
}

constexpr const char* ecuio_write_link_refusal(std::string_view scheme,
                                               bool no_car_bus)
{
    if (scheme == "j2534" || scheme == "mock" || scheme == "replay" ||
        (scheme == "socketcan" && no_car_bus)) {
        return nullptr;
    }
    if (scheme == "elm327") {
        return "this plan writes to the module, which needs a J2534 adapter: "
               "an ELM327 sends no request longer than a frame";
    }
    if (scheme == "socketcan") {
        return "this plan writes to the module, which Havne does over J2534 "
               "only: SocketCAN runs it on vcan alone";
    }
    if (scheme == "dvi") {
        return "this plan writes to the module, which Havne does over J2534 "
               "only: dvi:// is proven against a simulated adapter only";
    }
    return "this plan writes to the module, which Havne does over J2534 only";
}

enum class ecuio_motion : uint8_t { still, allowed, stop };

// trap: raw is 01 0C's count of 0.25 rpm or 01 0D's km/h: 1 is not still
constexpr ecuio_motion ecuio_motion_of(uint32_t raw, bool allowed)
{
    return raw == 0  ? ecuio_motion::still
           : allowed ? ecuio_motion::allowed
                     : ecuio_motion::stop;
}

namespace ecuio_operation {

constexpr uint32_t kDumpWarnLowMv = 11800;
constexpr uint32_t kDumpSagMv = 11000;
constexpr uint32_t kVoltsWarnHighMv = 15000;
constexpr uint32_t kWriteStartFloorMv = 11500;
constexpr uint32_t kWriteWarnMv = 12000;
constexpr uint32_t kWriteRefuseHighMv = 16000;
constexpr int64_t kVoltsEveryUs = 2000000;
constexpr int64_t kVoltsLateUs = 5000000;

/* The battery's readings at the adapter, or the engine module's 01 42 */
struct volts {
    bool write = false; /* the write's rule: judged once, at the start */
    bool ram_only = false; /* a kernel read: the dump's numbers */
    bool first = false; /* the start's reading is settled, got or not */
    bool has = false;
    bool from_ecu = false;
    bool low_warn = false;
    bool high_warn = false;
    bool sagged = false;
    bool refused_low = false;
    bool refused_high = false;
    uint32_t mv = 0;
    uint32_t min_mv = 0;
};

/* running: the start's reading is in, so this one is the run's */
inline void volts_take(volts& v, uint32_t mv, bool running)
{
    v.mv = mv;
    v.min_mv = v.has ? (std::min)(v.min_mv, mv) : mv;
    v.has = true;
    v.high_warn = v.high_warn || mv > kVoltsWarnHighMv;
    const bool flash = v.write && !v.ram_only;
    if (!running && flash) {
        v.low_warn = mv < kWriteWarnMv;
        v.refused_low = mv < kWriteStartFloorMv;
        v.refused_high = mv > kWriteRefuseHighMv;
    } else if (!running) {
        v.low_warn = mv < kDumpWarnLowMv;
    } else if ((!v.write || v.ram_only) && mv < kDumpSagMv) {
        v.sagged = true;
    }
}

enum class check_stage : uint8_t { rpm, kmh, volts_listed, volts, done };
enum class check_end : uint8_t {
    none,
    engine_running,
    moving,
    no_engine_speed,
    no_vehicle_speed,
};

struct checks {
    uint32_t modules[2] = {};
    uint32_t module_count = 0;
    uint32_t at_module = 0;
    check_stage at = check_stage::rpm;
    check_end result = check_end::none;
    bool want_volts = false;
    bool stops_moving = true;
    bool retried = false;
    uint32_t erased = UINT32_MAX;
    bool rpm_refused = false;
    bool kmh_refused = false;
    uint8_t out_pid = 0;
    uint32_t rpm_sent = 0;
    uint32_t kmh_sent = 0;
    bool moving_seen = false;
    bool has_rpm = false;
    bool has_kmh = false;
    bool has_volts = false;
    uint32_t rpm = 0;
    uint32_t kmh = 0;
    uint32_t volts_mv = 0;
};

struct check_request {
    uint32_t module = 0;
    uint8_t bytes[2] = {};
};

/* engine UINT32_MAX for none; the target is asked after it */
inline void check_begin(checks& k, uint32_t engine, uint32_t target,
                        bool want_volts)
{
    k = checks{};
    k.want_volts = want_volts;
    if (engine != UINT32_MAX && engine != target) {
        k.modules[k.module_count++] = engine;
    }
    k.modules[k.module_count++] = target;
}

inline bool check_rpm_off(const checks& k)
{
    return k.has_rpm || k.rpm_refused;
}

inline bool check_kmh_still(const checks& k)
{
    return k.has_kmh || k.kmh_refused;
}

inline void check_went_out(checks& k)
{
    k.rpm_sent += k.out_pid == 0x0C ? 1u : 0u;
    k.kmh_sent += k.out_pid == 0x0D ? 1u : 0u;
}

inline void check_stage_unread(checks& k)
{
    k.at_module = 0;
    k.retried = false;
    switch (k.at) {
    case check_stage::rpm:
        k.result = check_rpm_off(k) ? k.result : check_end::no_engine_speed;
        k.at = check_rpm_off(k) ? check_stage::kmh : check_stage::done;
        break;
    case check_stage::kmh:
        if (k.stops_moving && !check_kmh_still(k)) {
            k.result = check_end::no_vehicle_speed;
            k.at = check_stage::done;
            break;
        }
        k.at = k.want_volts ? check_stage::volts_listed : check_stage::done;
        break;
    default:
        k.at = check_stage::done;
        break;
    }
}

inline void check_next_module(checks& k)
{
    if (k.at == check_stage::volts) {
        k.at = check_stage::volts_listed;
    }
    if (++k.at_module < k.module_count) {
        return;
    }
    const bool speed = k.at == check_stage::rpm ||
                       (k.at == check_stage::kmh && k.stops_moving);
    if (speed && !k.retried) {
        k.retried = true;
        k.at_module = 0;
        return;
    }
    check_stage_unread(k);
}

inline bool check_next(const checks& k, check_request& out)
{
    if (k.at == check_stage::done) {
        return false;
    }
    out.module = k.modules[k.at_module];
    out.bytes[0] = 0x01;
    out.bytes[1] = k.at == check_stage::rpm            ? uint8_t{0x0C}
                   : k.at == check_stage::kmh          ? uint8_t{0x0D}
                   : k.at == check_stage::volts_listed ? uint8_t{0x40}
                                                       : uint8_t{0x42};
    return true;
}

inline void check_give_up(checks& k)
{
    k.at = check_stage::done;
}

inline check_end check_verdict(const checks& k)
{
    if (k.result != check_end::none) {
        return k.result;
    }
    if (!check_rpm_off(k)) {
        return check_end::no_engine_speed;
    }
    return k.stops_moving && !check_kmh_still(k) ? check_end::no_vehicle_speed
                                                 : check_end::none;
}

inline void check_silence(checks& k)
{
    if (k.at != check_stage::done) {
        check_next_module(k);
    }
}

inline bool check_erased_refusal(const checks& k, const uint8_t* d, size_t n)
{
    return (k.at == check_stage::rpm || k.at == check_stage::kmh) &&
           k.modules[k.at_module] == k.erased && n >= 3 && d[0] == 0x7F &&
           d[1] == 0x01 && d[2] != 0x78;
}

inline void check_reply(checks& k, const uint8_t* d, size_t n)
{
    if (k.at == check_stage::done) {
        return;
    }
    if (n >= 1 && d[0] == 0x41 && k.modules[k.at_module] == k.erased) {
        k.erased = UINT32_MAX;
        k.rpm_refused = false;
        k.kmh_refused = false;
    }
    if (check_erased_refusal(k, d, n)) {
        k.rpm_refused = k.rpm_refused || k.at == check_stage::rpm;
        k.kmh_refused = k.kmh_refused || k.at == check_stage::kmh;
        check_stage_unread(k);
        return;
    }
    const bool ours = n >= 3 && d[0] == 0x41;
    if (ours && k.at == check_stage::rpm && n >= 4 && d[1] == 0x0C) {
        const uint32_t raw = (uint32_t{d[2]} << 8) | d[3];
        k.has_rpm = true;
        k.rpm = (raw + 3) / 4;
        if (ecuio_motion_of(raw, false) == ecuio_motion::stop) {
            k.result = check_end::engine_running;
            k.at = check_stage::done;
        } else {
            check_stage_unread(k);
        }
    } else if (ours && k.at == check_stage::kmh && d[1] == 0x0D) {
        k.has_kmh = true;
        k.kmh = d[2];
        const ecuio_motion m = ecuio_motion_of(d[2], !k.stops_moving);
        if (m == ecuio_motion::stop) {
            k.result = check_end::moving;
            k.at = check_stage::done;
        } else {
            k.moving_seen = k.moving_seen || m == ecuio_motion::allowed;
            check_stage_unread(k);
        }
    } else if (ours && k.at == check_stage::volts_listed && n >= 6 &&
               d[1] == 0x40 && (d[2] & 0x40) != 0) {
        k.at = check_stage::volts;
    } else if (ours && k.at == check_stage::volts && n >= 4 && d[1] == 0x42) {
        k.has_volts = true;
        k.volts_mv = (uint32_t{d[2]} << 8) | d[3];
        k.at = check_stage::done;
    } else {
        check_next_module(k);
    }
}

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_CHECKS_H */
