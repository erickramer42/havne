// File/layer: cli/sim/elm327_listener.h | havne-cli, the ELM327 emulator's
//             TCP listener (ADR-0055); public headers only
// Testing: HARNESS: CliElm327RunTest (tests/cli_elm327.py); a failed wait
//          by hand
//
// Serves cli/sim/elm327_emulator.h on a TCP port, as a WiFi ELM327 adapter
// does, at the address cli/sim/elm327_lines.h parsed. One host at a time, as
// an adapter takes one: another connection is closed at once (a `client`
// line says so), after the held host's queued bytes are read, so a host
// that closed just before it has gone first. Each connection is a power
// on: the settings start from their defaults. Kept out of the pure
// headers: the socket headers bring the platform's macros.

#ifndef HAVNE_CLI_ELM327_LISTENER_H
#define HAVNE_CLI_ELM327_LISTENER_H

#include "elm327_emulator.h"
#include "elm327_lines.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace cli {

/* The listener and its one host, served through an Elm327Emulator */
class Elm327Server
{
public:
#ifdef _WIN32
    using Socket = SOCKET;
    static constexpr Socket kNone = INVALID_SOCKET;
#else
    using Socket = int;
    static constexpr Socket kNone = -1;
#endif

    Elm327Server() = default;
    Elm327Server(const Elm327Server&) = delete;
    Elm327Server& operator=(const Elm327Server&) = delete;
    ~Elm327Server()
    {
        drop(client_);
        drop(listener_);
#ifndef _WIN32
        drop(slave_);
#endif
#ifdef _WIN32
        if (started_) {
            WSACleanup();
        }
#endif
    }

    const std::string& pty_path() const { return pty_path_; }

    bool open(const Elm327Address& a, std::string* why)
    {
        if (a.pty) {
            return open_pty(why);
        }
#ifdef _WIN32
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            *why = "Windows sockets wouldn't start";
            return false;
        }
        started_ = true;
        listener_ = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0,
                               WSA_FLAG_NO_HANDLE_INHERIT);
#else
        /* FD_CLOEXEC by fcntl: macOS has no SOCK_CLOEXEC */
        listener_ = socket(AF_INET, SOCK_STREAM, 0);
        if (listener_ != kNone && !close_on_exec(listener_)) {
            drop(listener_);
        }
#endif
        if (listener_ == kNone) {
            *why = "the socket wouldn't open";
            return false;
        }
        int one = 1;
#ifdef _WIN32
        /* no other socket may take the port beside it */
        (void)setsockopt(listener_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                         reinterpret_cast<const char*>(&one), sizeof one);
#else
        /* a restart takes the port while old connections time out */
        (void)setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#endif
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(a.ip);
        addr.sin_port = htons(a.port);
        if (bind(listener_, reinterpret_cast<const sockaddr*>(&addr),
                 sizeof addr) != 0) {
            *why = address_text(a.ip, a.port) +
                   " wouldn't take a listener (the port is in use, or the "
                   "address isn't this computer's)";
            return false;
        }
        if (listen(listener_, 4) != 0) {
            *why = "the socket wouldn't listen";
            return false;
        }
        sockaddr_in got{};
        socklen_t len = sizeof got;
        if (getsockname(listener_, reinterpret_cast<sockaddr*>(&got), &len) !=
            0) {
            *why = "the socket's port couldn't be read";
            return false;
        }
        address_ = a;
        address_.port = ntohs(got.sin_port);
        return true;
    }

    const Elm327Address& address() const { return address_; }

    /* Why serve() returned before stop() said so (its wait failed, in
     * the system's words), or "" */
    const std::string& failure() const { return failure_; }

    /* Serves until stop() says so, waking at least every poll_ms: a host
     * at a time, its bytes to emu, emu's bytes back when due (clock()
     * is emu's time); each connection and its end a line through
     * emit */
    void serve(Elm327Emulator& emu, const std::function<int64_t()>& clock,
               const std::function<bool()>& stop,
               const std::function<void(const char*, const std::string&)>& emit,
               int poll_ms = 100)
    {
        uint8_t buf[4096];
        if (!pty_path_.empty()) {
            // trap: one power-on per serve; a tool reopening the pty is unseen
            emu.power_on();
            emit("connected", "pty");
        }
        while (!stop()) {
            const int64_t now = clock();
            /* what's due goes out first */
            if (client_ != kNone) {
                for (;;) {
                    const size_t n = emu.to_host(buf, sizeof buf, now);
                    if (n == 0) {
                        break;
                    }
                    if (!pty_path_.empty()) {
                        if (!write_pty(buf, n)) {
                            failure_ = "the pty couldn't be written";
                            return;
                        }
                    } else if (!send_all(client_, buf, n)) {
                        emit("closed", peer_);
                        drop(client_);
                        break;
                    }
                }
            }
            int wait_ms = poll_ms;
            const int64_t due = emu.next_due_us();
            if (client_ != kNone && due != INT64_MAX) {
                const int64_t until = due - clock();
                wait_ms = until <= 0 ? 0
                                     : static_cast<int>(std::min<int64_t>(
                                           (until + 999) / 1000, poll_ms));
            }
            bool listener_ready = false;
            bool client_ready = false;
            if (!wait(wait_ms, &listener_ready, &client_ready)) {
                return;
            }
            if (client_ready) {
                if (!read_host(emu, clock, emit, buf, sizeof buf)) {
                    return;
                }
            }
            if (listener_ready) {
                /* a close queued behind the host's bytes ends it first */
                for (int reads = 0; reads < kReadsBeforeJudging &&
                                    client_ != kNone && readable_now(client_);
                     ++reads) {
                    read_host(emu, clock, emit, buf, sizeof buf);
                }
                take_connection(emu, emit);
            }
        }
    }

private:
    Socket listener_ = kNone;
    Socket client_ = kNone;
    std::string peer_;
    std::string pty_path_;
#ifndef _WIN32
    Socket slave_ = kNone;
#endif
    Elm327Address address_;
    std::string failure_;
#ifdef _WIN32
    bool started_ = false;
#endif
    /* reads of the held host at most before another host is judged: a
     * host that keeps sending is still held, never read forever */
    static constexpr int kReadsBeforeJudging = 16;

    bool
    read_host(Elm327Emulator& emu, const std::function<int64_t()>& clock,
              const std::function<void(const char*, const std::string&)>& emit,
              uint8_t* buf, size_t cap)
    {
#ifndef _WIN32
        if (!pty_path_.empty()) {
            // trap: the slave stays open here, so a host leaving is no close
            const ssize_t n = read(client_, buf, cap);
            if (n > 0) {
                emu.from_host(buf, static_cast<size_t>(n), clock());
            } else if (n < 0 && errno != EINTR && errno != EAGAIN) {
                failure_ = "the pty couldn't be read: " +
                           std::generic_category().message(errno);
                return false;
            }
            return true;
        }
#endif
        const long got = receive(client_, buf, cap);
        if (got <= 0) {
            emit("closed", peer_);
            drop(client_);
        } else {
            emu.from_host(buf, static_cast<size_t>(got), clock());
        }
        return true;
    }

#ifndef _WIN32
    bool open_pty(std::string* why)
    {
        const int master = posix_openpt(O_RDWR | O_NOCTTY);
        if (master < 0) {
            *why = "no pty could be opened: " +
                   std::generic_category().message(errno);
            return false;
        }
        client_ = master;
        const char* name = nullptr;
        if (grantpt(master) != 0 || unlockpt(master) != 0 ||
            (name = ptsname(master)) == nullptr) { // NOLINT(concurrency-mt-unsafe)
            *why = "the pty couldn't be set up";
            return false;
        }
        pty_path_ = name;
        slave_ = ::open(name, O_RDWR | O_NOCTTY);
        termios t{};
        if (slave_ < 0 || tcgetattr(slave_, &t) != 0) {
            *why = "the pty's slave couldn't be opened";
            return false;
        }
        cfmakeraw(&t);
        if (tcsetattr(slave_, TCSANOW, &t) != 0 || !close_on_exec(master) ||
            !close_on_exec(slave_) ||
            fcntl(master, F_SETFL, fcntl(master, F_GETFL, 0) | O_NONBLOCK) !=
                0) {
            *why = "the pty couldn't be set up";
            return false;
        }
        return true;
    }

    bool write_pty(const uint8_t* data, size_t n)
    {
        while (n > 0) {
            const ssize_t sent = write(client_, data, n);
            if (sent > 0) {
                data += sent;
                n -= static_cast<size_t>(sent);
                continue;
            }
            if (sent < 0 && errno == EINTR) {
                continue;
            }
            if (sent < 0 && errno == EAGAIN) {
                pollfd p{client_, POLLOUT, 0};
                const int ready = poll(&p, 1, 2000);
                if (ready < 0 && errno == EINTR) {
                    continue;
                }
                if (ready < 0) {
                    return false;
                }
                if (ready == 0) {
                    // trap: no host reads, so the rest is dropped
                    return true;
                }
                continue;
            }
            return false;
        }
        return true;
    }
#else
    bool open_pty(std::string* why)
    {
        *why = "a pty needs Linux or macOS";
        return false;
    }

    bool write_pty(const uint8_t*, size_t) { return false; }
#endif

    /* True when a read of s wouldn't wait: bytes, its close or an error */
    static bool readable_now(Socket s)
    {
#ifdef _WIN32
        fd_set r;
        FD_ZERO(&r);
        FD_SET(s, &r);
        timeval none{0, 0};
        return select(0, &r, nullptr, nullptr, &none) > 0;
#else
        pollfd p{s, POLLIN, 0};
        return poll(&p, 1, 0) > 0;
#endif
    }

    static void drop(Socket& s)
    {
        if (s == kNone) {
            return;
        }
#ifdef _WIN32
        closesocket(s);
#else
        close(s);
#endif
        s = kNone;
    }

#ifndef _WIN32
    /* Kept from a child the process starts (FD_CLOEXEC); false if not */
    static bool close_on_exec(Socket s)
    {
        return fcntl(s, F_SETFD, FD_CLOEXEC) == 0;
    }
#endif

    static std::string peer_of(const sockaddr_in& a)
    {
        return address_text(ntohl(a.sin_addr.s_addr), ntohs(a.sin_port));
    }

    /* Waits up to ms for the listener or the host; false when the wait
     * itself failed */
    bool wait(int ms, bool* listener_ready, bool* client_ready)
    {
#ifdef _WIN32
        fd_set r;
        FD_ZERO(&r);
        FD_SET(listener_, &r);
        if (client_ != kNone) {
            FD_SET(client_, &r);
        }
        timeval tv{ms / 1000, (ms % 1000) * 1000};
        const int got = select(0, &r, nullptr, nullptr, &tv);
        if (got == SOCKET_ERROR) {
            failure_ = "the listener's wait failed: " +
                       std::system_category().message(WSAGetLastError());
            return false;
        }
        *listener_ready = FD_ISSET(listener_, &r) != 0;
        *client_ready = client_ != kNone && FD_ISSET(client_, &r) != 0;
#else
        pollfd p[2] = {{listener_, POLLIN, 0}, {client_, POLLIN, 0}};
        const int got = poll(p, client_ != kNone ? 2 : 1, ms);
        if (got < 0) {
            if (errno == EINTR) {
                return true;
            }
            failure_ = "the listener's wait failed: " +
                       std::generic_category().message(errno);
            return false;
        }
        *listener_ready = (p[0].revents & POLLIN) != 0;
        *client_ready = client_ != kNone && p[1].revents != 0;
#endif
        return true;
    }

    void take_connection(
        Elm327Emulator& emu,
        const std::function<void(const char*, const std::string&)>& emit)
    {
        sockaddr_in from{};
        socklen_t len = sizeof from;
        Socket s = accept(listener_, reinterpret_cast<sockaddr*>(&from), &len);
        if (s == kNone) {
            return;
        }
#ifndef _WIN32
        /* an accepted socket inherits no FD_CLOEXEC from its listener */
        if (!close_on_exec(s)) {
            drop(s);
            return;
        }
#endif
        if (client_ != kNone) {
            emit("refused", peer_of(from));
            drop(s);
            return;
        }
        int one = 1;
        (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY,
                         reinterpret_cast<const char*>(&one), sizeof one);
#ifdef _WIN32
        DWORD ms = 2000;
        (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO,
                         reinterpret_cast<const char*>(&ms), sizeof ms);
#else
        timeval tv{2, 0};
        (void)setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#ifdef SO_NOSIGPIPE
        (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
#endif
        client_ = s;
        peer_ = peer_of(from);
        emu.power_on();
        emit("connected", peer_);
    }

    static long receive(Socket s, uint8_t* buf, size_t cap)
    {
#ifdef _WIN32
        return recv(s, reinterpret_cast<char*>(buf), static_cast<int>(cap), 0);
#else
        ssize_t n = 0;
        do {
            n = recv(s, buf, cap, 0);
        } while (n < 0 && errno == EINTR);
        return static_cast<long>(n);
#endif
    }

    /* Sends it all; false when the host is gone or stopped reading
     * (the 2 s send timeout) */
    static bool send_all(Socket s, const uint8_t* data, size_t n)
    {
        while (n > 0) {
#ifdef _WIN32
            const int sent = send(s, reinterpret_cast<const char*>(data),
                                  static_cast<int>(n), 0);
#else
#ifdef MSG_NOSIGNAL
            const ssize_t sent = send(s, data, n, MSG_NOSIGNAL);
#else
            const ssize_t sent = send(s, data, n, 0);
#endif
#endif
            if (sent <= 0) {
                return false;
            }
            data += sent;
            n -= static_cast<size_t>(sent);
        }
        return true;
    }
};

} // namespace cli

#endif // HAVNE_CLI_ELM327_LISTENER_H
