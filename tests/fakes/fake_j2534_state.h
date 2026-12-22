
#pragma once

#include "../win32_shim.h"

#include "ecuio/j2534_ptypes.h"
#include "fake_control.h"
#include "fake_ecus.h"
#include "fake_j2534_queue.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <cstdlib>

#define FAKE_FILTER_DEPTH 32
#define FAKE_CONFIG_DEPTH 16
#define STATUS_NOERROR ECUIO_PT_STATUS_NOERROR
#define STATUS_FAILED  ECUIO_PT_STATUS_FAILED
#define ERR_EXCEEDED_LIMIT 0x0CL

namespace fake_j2534 {
struct FilterRecord {
    unsigned long filter_id;
    unsigned long filter_type;
    unsigned char mask[12];
    unsigned char pattern[12];
    unsigned char flow_control[12];
    unsigned long mask_len;
};

inline int g_handle = 0;

constexpr unsigned long kVxReplyDelayMs = 4;
constexpr unsigned long kVxZeroTimeoutHoldMs = 50;
constexpr unsigned long kVxShortReadHoldMs = 10;
constexpr unsigned long kVxUnackedDepth = 3;
constexpr DWORD kVxRefusedWriteMs = 500;
constexpr unsigned long kVxIndication = ECUIO_PT_TX_MSG_TYPE |
                                        ECUIO_PT_TX_INDICATION;
constexpr unsigned long kVxRefusedEcho = 0x201;
inline unsigned long g_unacked = 0;
inline unsigned long g_writes_since_connect = 0;
inline long long g_last_written_us = 0;
inline long long g_keyoff_from_us = -1;
inline long long g_reset_at_us = -1;
inline bool g_slow_over = false;
inline unsigned long g_slow_ends_seen = 0;

inline char g_last_error[ECUIO_PT_TEXT_LEN] = "fake_j2534: no error";

constexpr char kFirmwareVersion[] = "fake-fw 1.0";
constexpr char kDllVersion[] = "fake_j2534 0.3";
constexpr char kApiVersion[] = "04.04";

inline unsigned long g_cfg_param[FAKE_CONFIG_DEPTH];
inline unsigned long g_cfg_value[FAKE_CONFIG_DEPTH];
inline unsigned long g_cfg_len = 0;

inline FilterRecord g_filters[FAKE_FILTER_DEPTH];
inline unsigned long g_filter_seq = 0;
inline FilterRecord g_last_filter;
inline bool g_ioctl_delay_fired = false;
inline bool g_read_delay_fired = false;

constexpr unsigned long kDeviceId = 1;
constexpr unsigned long kChannelId = 0x55;
inline unsigned long g_device_id = kDeviceId;
inline unsigned long g_channel_id = kChannelId;

inline bool read_knob(const char* name, char* buf, DWORD cap)
{
    fake_control::Page* page = fake_control::attach();
    if (page != nullptr && fake_control::get(page, name, buf, cap)) {
        return buf[0] != '\0';
    }
    const DWORD n = GetEnvironmentVariableA(name, buf, cap);
    return n > 0 && n < cap;
}

inline long refusal(const char* knob, const char* call)
{
    char buf[32] = {};
    if (!read_knob(knob, buf, sizeof(buf))) {
        return 0;
    }
    const long code = strtol(buf, nullptr, 0);
    if (code != 0) {
        std::lock_guard<std::mutex> lk(g_lock);
        snprintf(g_last_error, sizeof(g_last_error),
                 "fake_j2534: %s refused (%s)", call, knob);
    }
    return code;
}

inline bool knob_on(const char* name)
{
    char buf[8] = {};
    return read_knob(name, buf, sizeof(buf)) && buf[0] == '1';
}

inline unsigned long knob_ms(const char* name, unsigned long fallback)
{
    char buf[32] = {};
    if (!read_knob(name, buf, sizeof(buf))) {
        return fallback;
    }
    const unsigned long ms = strtoul(buf, nullptr, 10);
    return (ms <= 60000) ? ms : fallback;
}

inline long long written_at_us()
{
    constexpr unsigned long kUnset = 60001;
    const unsigned long gap_ms = knob_ms("ECUIO_FAKE_WRITE_GAP_MS", kUnset);
    g_last_written_us =
        (gap_ms != kUnset && g_last_written_us != 0)
            ? g_last_written_us + 1000LL * static_cast<long long>(gap_ms)
            : now_us();
    return g_last_written_us;
}

inline bool in_a_surrogate()
{
    char path[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        return false;
    }
    const char* name = strrchr(path, '\\');
    const char* fwd = strrchr(path, '/');
    if (fwd != nullptr && (name == nullptr || fwd > name))
        name = fwd;
    name = (name != nullptr) ? name + 1 : path;
    return _strnicmp(name, "ecuio-j2534-surrogate", 21) == 0;
}

inline unsigned long vendor_stamp(long long steady_us)
{
    return static_cast<unsigned long>(steady_us & 0xFFFFFFFFLL);
}

inline void take_posted_locked()
{
    fake_control::Page* page = fake_control::attach();
    if (page == nullptr) {
        return;
    }
    fake_control::Message posted[fake_control::kInboxDepth];
    const uint32_t n = fake_control::take(page, posted,
                                          fake_control::kInboxDepth);
    for (uint32_t i = 0; i < n; ++i) {
        enqueue_rx_locked(posted[i].data, posted[i].size,
                          posted[i].timestamp, posted[i].rx_status);
    }
}

inline bool filter_matches(const unsigned char* frame_data, unsigned long frame_size,
                    const FilterRecord& f)
{
    if (frame_size < f.mask_len) {
        return false;
    }
    for (unsigned long i = 0; i < f.mask_len; ++i) {
        if ((frame_data[i] & f.mask[i]) != (f.pattern[i] & f.mask[i])) {
            return false;
        }
    }
    return true;
}

inline void reply_header(const unsigned char* req, unsigned char* out)
{
    const uint32_t tx = (uint32_t{req[0]} << 24) | (uint32_t{req[1]} << 16) |
                        (uint32_t{req[2]} << 8) | uint32_t{req[3]};
    const uint32_t rx = fake_ecu::reply_id(tx);
    if (rx == 0) {
        memcpy(out, g_last_filter.pattern, 4);
        return;
    }
    out[0] = static_cast<unsigned char>(rx >> 24);
    out[1] = static_cast<unsigned char>(rx >> 16);
    out[2] = static_cast<unsigned char>(rx >> 8);
    out[3] = static_cast<unsigned char>(rx);
}

inline void build_negative(const unsigned char* req, unsigned char code,
                    unsigned char* resp, unsigned long* resp_len)
{
    reply_header(req, resp);
    resp[4] = 0x7F;
    resp[5] = req[4];
    resp[6] = code;
    *resp_len = 7;
}

inline bool build_obd2_response(const unsigned char* req, unsigned long req_len,
                         long unsupported_nrc,
                         unsigned char* resp, unsigned long* resp_len)
{
    static_assert(4 + fake_ecu::kReplyMax <= ECUIO_PT_MSG_DATA_SIZE,
                  "the longest answer fills PASSTHRU_MSG.Data");
    size_t n = 0;
    const uint32_t tx = (uint32_t{req[0]} << 24) | (uint32_t{req[1]} << 16) |
                        (uint32_t{req[2]} << 8) | uint32_t{req[3]};
    if (!fake_ecu::answer_for(fake_ecu::reply_id(tx), req + 4, req_len - 4,
                              unsupported_nrc, resp + 4, &n)) {
        return false;
    }
    reply_header(req, resp);
    *resp_len = static_cast<unsigned long>(4 + n);
    return true;
}

} // namespace fake_j2534
