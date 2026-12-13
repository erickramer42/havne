
#ifndef ECUIO_TESTS_FAKE_ELM327_H
#define ECUIO_TESTS_FAKE_ELM327_H

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "fake_ecus.h"
#include "fake_elm327_adapter.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace fake_elm327 {
struct port_state {
    std::mutex lock;
    std::condition_variable changed;
    adapter a;
    uint32_t opens = 0;
    bool open = false;
    char last_name[128] = {};
    uint32_t last_serial = 0;
};

inline port_state& state()
{
    static port_state s;
    return s;
}

template <typename Fn> void with(Fn&& fn)
{
    port_state& s = state();
    {
        std::lock_guard<std::mutex> g(s.lock);
        fn(s.a);
    }
    s.changed.notify_all();
}

inline bool port_write(void*, const uint8_t* data, uint32_t len)
{
    port_state& s = state();
    {
        std::lock_guard<std::mutex> g(s.lock);
        const char* fail = s.a.k.unwritten_on;
        if (s.a.k.dropped || !s.open ||
            (fail != nullptr && len >= strlen(fail) &&
             memcmp(data, fail, strlen(fail)) == 0)) {
            return false;
        }
        s.a.from_host(data, len, steady_us());
    }
    s.changed.notify_all();
    return true;
}

inline int32_t port_read(void*, uint8_t* buf, uint32_t cap, uint32_t timeout_ms)
{
    port_state& s = state();
    std::unique_lock<std::mutex> g(s.lock);
    const int64_t deadline = steady_us() + int64_t{timeout_ms} * 1000;
    for (;;) {
        if (s.a.k.dropped || !s.open) {
            return -1;
        }
        const int64_t now = steady_us();
        const size_t n = s.a.to_host(buf, cap, now);
        if (n > 0) {
            return static_cast<int32_t>(n);
        }
        if (now >= deadline) {
            return 0;
        }
        const int64_t next = s.a.next_due_us();
        const int64_t until = (next < deadline) ? next : deadline;
        s.changed.wait_for(g, std::chrono::microseconds(until - now));
    }
}

inline void port_close(void*)
{
    port_state& s = state();
    std::lock_guard<std::mutex> g(s.lock);
    s.open = false;
}

const ecuio_elm327_port_ops_t kPortOps = {port_write, port_read, port_close};

inline ecuio_status_t port_open(const char* name, uint32_t serial_baud,
                                ecuio_elm327_port_t* out, char* why,
                                uint32_t why_cap)
{
    port_state& s = state();
    std::lock_guard<std::mutex> g(s.lock);
    snprintf(s.last_name, sizeof(s.last_name), "%s", name);
    s.last_serial = serial_baud;
    if (s.a.k.dropped) {
        snprintf(why, why_cap, "no such port");
        return ECUIO_ERR_LOAD_FAILED;
    }
    ++s.opens;
    s.open = true;
    s.a.drop_output();
    s.a.link_opened(steady_us());
    out->ops = &kPortOps;
    out->impl = &s;
    return ECUIO_OK;
}

struct installed {
    installed()
    {
        with([](adapter& a) { a.clear(); });
        {
            std::lock_guard<std::mutex> g(state().lock);
            state().opens = 0;
            state().open = false;
        }
        ecuio_elm327_set_port_opener(port_open);
    }
    ~installed() { ecuio_elm327_set_port_opener(nullptr); }
    installed(const installed&) = delete;
    installed& operator=(const installed&) = delete;
};
} // namespace fake_elm327

#endif
