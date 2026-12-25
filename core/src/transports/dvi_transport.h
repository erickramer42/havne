#ifndef ECUIO_DVI_TRANSPORT_H
#define ECUIO_DVI_TRANSPORT_H

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "dvi_wire.h"
#include "elm327_log.h"
#include "elm327_port.h"
#include "elm327_protocol.h"
#include "host_clock.h"
#include "isotp.h"
#include "request/request_engine.h"
#include "request/request_probe.h"
#include "session.h"
#include "stop_signal.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>

namespace ecuio_dvi {

constexpr uint32_t DVI_SERIAL_DEFAULT = 38400;
constexpr unsigned long DVI_CAN_BAUD_DEFAULT = 500000;

constexpr uint32_t DVI_REPLY_MS = 1000;

constexpr uint32_t DVI_QUIET_MS = 120;

constexpr uint32_t DVI_READ_SLICE_MS = 20;
constexpr size_t DVI_COMMAND_MAX = 40;
constexpr uint32_t DVI_IDLE_READ_MS = 100;
constexpr uint32_t DVI_WAIT_SLICE_MS = 10;

constexpr uint32_t DVI_LEAVE_MS = 300;

enum class dvi_io { ok, failed, stopped };

struct ecuio_dvi_transport {
    ecuio_session_t* session = nullptr;
    char port_name[ELM327_PORT_NAME_MAX + 1] = {};
    uint32_t serial_baud = DVI_SERIAL_DEFAULT;
    unsigned long can_baud = DVI_CAN_BAUD_DEFAULT;
    bool ext29 = false;
    bool tcp = false;
    bool stream = false;
    bool serial_given = false;
    ecuio_elm327_port_open_t opener = nullptr;
    ecuio_elm327_port_t port{};
    bool port_open = false;

    bool configured = false;
    bool binary = false;
    bool handed = false;

    bool listen_only = false;
    uint32_t rx_ids[ECUIO_MAX_CHANNELS] = {};
    uint32_t tx_ids[ECUIO_MAX_CHANNELS] = {};
    uint32_t chan_count = 0;
    ecuio_request_engine engine;
    std::unique_ptr<ecuio_timing_table> timing;
    bool probe = false;
    bool identify = false;
    uint32_t range = UINT32_MAX;

    bool write_open = false;
    uint32_t write_c = 0;
    int32_t write_r = ECUIO_ENGINE_NONE;
    uint8_t rx_buf[DVI_RX_CHUNK] = {};
    dvi_reader reader;
    isotp_rx isotp;
    host_clock::time_point epoch{};
    ecuio_frame_t rx_frame{};
    std::thread worker;
    elm327_log log;
    ecuio_stop_signal stop;

    char firmware[32] = {};

    bool acked = false;
    bool write_failed = false;
    uint32_t matched = 0;
    uint32_t leave_c = UINT32_MAX;
    bool left = false;
    bool extended_noted = false;

    std::unique_ptr<uint8_t[]> out;
    size_t out_cap = 0;

    ecuio_dvi_transport() = default;
    ecuio_dvi_transport(const ecuio_dvi_transport&) = delete;
    ecuio_dvi_transport& operator=(const ecuio_dvi_transport&) = delete;
    ~ecuio_dvi_transport() { elm327_log_close(log); }
};

using transport = ecuio_dvi_transport;

inline int64_t now_us(const transport* t)
{
    return static_cast<int64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            host_clock::now() - t->epoch)
            .count());
}

void close_port(transport* t);
bool reconnect(transport* t);
bool backoff_sleep(transport* t, uint32_t ms);
bool asks_nothing(const transport* t);

void log_hex(transport* t, const char* arrow, const uint8_t* p, size_t n);
ecuio_status_t run_setup(transport* t);
ecuio_status_t run_probe(transport* t, ecuio_probe* p);
ecuio_status_t set_channel_filters(transport* t);
void describe_session(transport* t, ecuio_session_info_t* info);
bool read_battery(transport* t, uint32_t* mv);
void leave_dvi(transport* t);
// trap: keeps the detach's stop, and binary when that stop cut the exit frame's exchange short
void leave_dvi_keeping_stop(transport* t);

dvi_io read_into_reader(transport* t, uint32_t ms);
bool write_all(transport* t, const uint8_t* data, size_t n);

void dvi_worker(transport* t);
void leave_sessions(transport* t);

void take_message(transport* t, const dvi_message& m);

}

#endif
