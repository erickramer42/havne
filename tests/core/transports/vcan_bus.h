
#ifndef ECUIO_TESTS_VCAN_BUS_H
#define ECUIO_TESTS_VCAN_BUS_H

#include "../../fakes/fake_ecus.h"

#include <linux/can.h>
#include <linux/can/isotp.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

namespace vcan_bus {
constexpr uint32_t kFunctional = 0x7DF;
constexpr uint32_t kRequest = 0x7E0;
constexpr uint32_t kReply = 0x7E8;
constexpr uint8_t kPad = 0x00;

inline const char* interface_name()
{
    const char* name = std::getenv("ECUIO_VCAN_IF");
    return (name != nullptr && name[0] != '\0') ? name : "vcan0";
}

class Fd {
public:
    explicit Fd(int fd = -1) : fd_(fd) {}
    Fd(Fd&& o) noexcept : fd_(o.fd_) { o.fd_ = -1; }
    Fd& operator=(Fd&& o) noexcept
    {
        if (this != &o) {
            reset();
            fd_ = o.fd_;
            o.fd_ = -1;
        }
        return *this;
    }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() { reset(); }
    int get() const { return fd_; }
    bool ok() const { return fd_ >= 0; }
    void reset()
    {
        if (fd_ >= 0) {
            ::close(fd_);
        }
        fd_ = -1;
    }

private:
    int fd_;
};

inline canid_t can_id(uint32_t id)
{
    return (id > CAN_SFF_MASK) ? (id | CAN_EFF_FLAG) : id;
}

inline Fd open_raw(const char* ifname = interface_name())
{
    const unsigned index = if_nametoindex(ifname);
    if (index == 0) {
        return Fd();
    }
    Fd s(::socket(PF_CAN, SOCK_RAW, CAN_RAW));
    if (!s.ok()) {
        return s;
    }
    sockaddr_can addr{};
    addr.can_family = AF_CAN;
    addr.can_ifindex = static_cast<int>(index);
    if (::bind(s.get(), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        s.reset();
    }
    return s;
}

inline Fd open_isotp(uint32_t tx, uint32_t rx, const char* ifname = interface_name())
{
    const unsigned index = if_nametoindex(ifname);
    if (index == 0) {
        return Fd();
    }
    Fd s(::socket(PF_CAN, SOCK_DGRAM, CAN_ISOTP));
    if (!s.ok()) {
        return s;
    }
    can_isotp_options opts{};
    opts.flags = CAN_ISOTP_TX_PADDING;
    opts.txpad_content = kPad;
    sockaddr_can addr{};
    addr.can_family = AF_CAN;
    addr.can_ifindex = static_cast<int>(index);
    addr.can_addr.tp.tx_id = can_id(tx);
    addr.can_addr.tp.rx_id = can_id(rx);
    if (::setsockopt(s.get(), SOL_CAN_ISOTP, CAN_ISOTP_OPTS, &opts, sizeof(opts)) != 0
        || ::bind(s.get(), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        s.reset();
    }
    return s;
}

inline bool available(std::string* why)
{
    const char* name = interface_name();
    if (if_nametoindex(name) == 0) {
        *why = std::string("no ") + name + " (sudo modprobe vcan; sudo ip link add dev " + name
               + " type vcan; sudo ip link set up " + name + ")";
        return false;
    }
    if (!open_raw(name).ok()) {
        *why = std::string("a raw CAN socket on ") + name + " won't open: " + std::strerror(errno);
        return false;
    }
    if (!open_isotp(kRequest, kReply, name).ok()) {
        *why = std::string("an ISO-TP socket won't open (sudo modprobe can-isotp): ")
               + std::strerror(errno);
        return false;
    }
    return true;
}

inline long read_for(int fd, void* buf, size_t cap, int timeout_ms)
{
    pollfd p{fd, POLLIN, 0};
    if (::poll(&p, 1, timeout_ms) != 1) {
        return -1;
    }
    return static_cast<long>(::read(fd, buf, cap));
}

template <typename Done> bool each_frame(int fd, int ms, Done done)
{
    using std::chrono::steady_clock;
    const auto end = steady_clock::now() + std::chrono::milliseconds(ms);
    for (;;) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                              end - steady_clock::now())
                              .count();
        if (left <= 0) {
            return false;
        }
        can_frame f{};
        if (read_for(fd, &f, sizeof f, static_cast<int>(left)) ==
                static_cast<long>(sizeof f) &&
            done(f)) {
            return true;
        }
    }
}

inline bool stamp_frames(int fd)
{
    const int on = 1;
    return ::setsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS, &on, sizeof on) == 0;
}

inline long read_stamped(int fd, can_frame* f, int timeout_ms, int64_t* ns)
{
    pollfd p{fd, POLLIN, 0};
    if (::poll(&p, 1, timeout_ms) != 1) {
        return -1;
    }
    iovec io{f, sizeof *f};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(timespec))];
    msghdr msg{};
    msg.msg_iov = &io;
    msg.msg_iovlen = 1;
    msg.msg_control = control;
    msg.msg_controllen = sizeof control;
    const long got = static_cast<long>(::recvmsg(fd, &msg, 0));
    *ns = -1;
    for (cmsghdr* c = CMSG_FIRSTHDR(&msg); c != nullptr;
         c = CMSG_NXTHDR(&msg, c)) {
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_TIMESTAMPNS) {
            timespec ts{};
            std::memcpy(&ts, CMSG_DATA(c), sizeof ts);
            *ns = static_cast<int64_t>(ts.tv_sec) * 1000000000 + ts.tv_nsec;
        }
    }
    return got;
}

class Ecu {
public:
    explicit Ecu(long unsupported_nrc = -1,
                 const char* ifname = interface_name(),
                 uint32_t request = kRequest, uint32_t reply = kReply)
        : unsupported_nrc_(unsupported_nrc), reply_(reply),
          physical_(open_isotp(reply, request, ifname)),
          functional_(reply == kReply ? open_isotp(reply, kFunctional, ifname)
                                      : Fd()),
          stop_(::eventfd(0, EFD_CLOEXEC))
    {
        if (ok()) {
            thread_ = std::thread([this] { run(); });
        }
    }
    Ecu(const Ecu&) = delete;
    Ecu& operator=(const Ecu&) = delete;
    ~Ecu()
    {
        if (thread_.joinable()) {
            const uint64_t one = 1;
            (void)!::write(stop_.get(), &one, sizeof(one));
            thread_.join();
        }
    }
    bool ok() const
    {
        return physical_.ok() && (functional_.ok() || reply_ != kReply) &&
               stop_.ok();
    }
    unsigned answered() const { return answered_.load(); }

private:
    void run()
    {
        std::vector<unsigned char> req(4096);
        std::vector<unsigned char> reply(ECUIO_PT_MSG_DATA_SIZE);
        for (;;) {
            pollfd p[3] = {{physical_.get(), POLLIN, 0},
                           {functional_.get(), POLLIN, 0},
                           {stop_.get(), POLLIN, 0}};
            if (::poll(p, 3, -1) < 0) {
                if (errno == EINTR) {
                    continue;
                }
                return;
            }
            if (p[2].revents != 0) {
                return;
            }
            for (int i = 0; i < 2; ++i) {
                if ((p[i].revents & POLLIN) == 0) {
                    continue;
                }
                const int fd = p[i].fd;
                const ssize_t n = ::read(fd, req.data(), req.size());
                size_t out_len = 0;
                if (n > 0 && fake_ecu::answer_for(
                                 reply_, req.data(), static_cast<size_t>(n),
                                 unsupported_nrc_, reply.data(), &out_len)) {
                    if (::write(fd, reply.data(), out_len) == static_cast<ssize_t>(out_len)) {
                        answered_.fetch_add(1);
                    }
                }
            }
        }
    }

    long unsupported_nrc_;
    uint32_t reply_;
    Fd physical_;
    Fd functional_;
    Fd stop_;
    std::atomic<unsigned> answered_{0};
    std::thread thread_;
};

struct Message {
    uint32_t id = 0;
    std::vector<uint8_t> data;
    int64_t host_us = 0;
};

inline std::vector<Message> read_frames_csv(const char* path, size_t max = SIZE_MAX)
{
    std::vector<Message> out;
    FILE* f = std::fopen(path, "r");
    if (f == nullptr) {
        return out;
    }
    char line[512];
    (void)!std::fgets(line, sizeof(line), f);
    while (out.size() < max && std::fgets(line, sizeof(line), f) != nullptr) {
        long long host = 0;
        long long stamp = 0;
        unsigned id = 0;
        unsigned flags = 0;
        int used = 0;
        if (std::sscanf(line, "%lld,%lld,%x,%x,%n", &host, &stamp, &id, &flags, &used) != 4) {
            break;
        }
        Message m;
        m.id = id;
        m.host_us = host;
        for (const char* p = line + used; *p != '\0';) {
            unsigned byte = 0;
            int len = 0;
            if (std::sscanf(p, "%2x%n", &byte, &len) != 1) {
                break;
            }
            m.data.push_back(static_cast<uint8_t>(byte));
            p += len;
            while (*p == ' ') {
                ++p;
            }
        }
        out.push_back(std::move(m));
    }
    std::fclose(f);
    return out;
}

template <typename Pred>
bool wait_for(Pred pred,
              std::chrono::milliseconds limit = std::chrono::seconds(3))
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!pred()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}
} // namespace vcan_bus

#endif
