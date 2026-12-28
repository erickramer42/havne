// File/layer: core/src/transports/elm327_port.h | internal, C++17, Qt-free
// Testing: HARNESS: Elm327PortTest (test_elm327); BENCH
//
// The OS's serial ports behind ecuio_elm327_port_ops_t (internal.h):
// CreateFileW on \\.\COMn on Windows, open and termios elsewhere. A
// paired Bluetooth SPP adapter is a serial port on all three desktop
// systems, so this covers USB and classic Bluetooth alike (ADR-0026).
// A WiFi adapter's socket is elm327_tcp.h's, reached through the same
// opener.

#ifndef ECUIO_ELM327_PORT_H
#define ECUIO_ELM327_PORT_H

#include "ecuio/core.h"
#include "ecuio/internal.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

/* The longest port name a URI may give. */
constexpr size_t ELM327_PORT_NAME_MAX = 127;

/* Whether name (n bytes, not NUL-terminated) names a port this OS's
 * opener takes: COM1 to COM255, in any case, on Windows; an absolute
 * /dev/ path with no control characters elsewhere. */
bool elm327_port_name_ok(const char* name, size_t n);

/* What a valid name looks like here, for a refusal's detail. */
const char* elm327_port_name_example();

ecuio_status_t elm327_read_port(const char* uri, const char* scheme,
                                char (&port_name)[ELM327_PORT_NAME_MAX + 1],
                                bool* tcp, bool* stream);

constexpr uint32_t ELM327_SERIAL_MIN = 300;
constexpr uint32_t ELM327_SERIAL_MAX = 4000000;
constexpr const char* ELM327_SERIAL_WANTED =
    "a serial rate from 300 to 4000000";

bool elm327_serial_rate(const char* val, size_t len, uint32_t* serial_baud);

ecuio_status_t elm327_refuse_socket_rate(const char* port_name, bool tcp,
                                         bool stream, bool serial_given);

/* The OS's opener, ecuio_elm327_port_open_t's contract: 8 data bits, no
 * parity, one stop bit, no flow control, at serial_baud. A Bluetooth
 * port takes the setting and ignores it. A TCP address
 * (elm327_tcp_address) goes to elm327_tcp_open, which has no rate. */
ecuio_status_t elm327_port_open_os(const char* name, uint32_t serial_baud,
                                   ecuio_elm327_port_t* out, char* why,
                                   uint32_t why_cap);

ecuio_status_t elm327_port_open_os_until(const char* name,
                                         uint32_t serial_baud,
                                         const std::atomic<bool>* stop,
                                         ecuio_elm327_port_t* out, char* why,
                                         uint32_t why_cap);

ecuio_status_t elm327_port_open_named(const char* name, bool stream,
                                      ecuio_elm327_port_open_t opener,
                                      uint32_t serial_baud,
                                      const std::atomic<bool>* stop,
                                      ecuio_elm327_port_t* out, char* why,
                                      uint32_t why_cap);

ecuio_elm327_port_open_t elm327_port_opener();

enum class elm327_link : uint8_t { up, connecting, failed };

constexpr uint32_t ELM327_LINK_CONNECT_MS = 15000;
constexpr uint32_t ELM327_LINK_STEP_MS = 50;

bool elm327_await_link(elm327_link (*state)(void*), void* ctx,
                       uint32_t budget_ms, const std::atomic<bool>* stop,
                       char* why, uint32_t why_cap);

#endif /* ECUIO_ELM327_PORT_H */
