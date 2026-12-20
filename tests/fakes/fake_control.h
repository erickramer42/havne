#ifndef ECUIO_TESTS_FAKE_CONTROL_H
#define ECUIO_TESTS_FAKE_CONTROL_H

#include "../win32_shim.h"

#ifndef _WIN32
#include <fcntl.h>
#include <sys/mman.h>
#endif

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace fake_control {

constexpr const char* kEnvName = "ECUIO_FAKE_CONTROL";
constexpr uint32_t kMagic = 0x43464345u;
constexpr uint32_t kLayout = 11;
constexpr uint32_t kMaxKnobs = 16;
constexpr uint32_t kNameLen = 48;
constexpr uint32_t kValueLen = 32;
constexpr uint32_t kInboxDepth = 32;
constexpr uint32_t kMsgMax = 64;
constexpr uint32_t kWriteDepth = 16;
constexpr uint32_t kFilterMax = 12;
constexpr uint32_t kReadDepth = 16;
constexpr uint32_t kSentIds = 10;

struct Knob {
    char name[kNameLen];
    char value[kValueLen];
};

struct Message {
    uint32_t size;
    uint32_t timestamp;
    uint32_t rx_status;
    uint8_t data[kMsgMax];
};

struct Write {
    uint32_t size;
    uint32_t tx_flags;
    uint8_t data[kMsgMax];
    uint32_t us;
    uint32_t whole;
    uint32_t sum;
};

struct Filter {
    uint32_t id;
    uint32_t type;
    uint32_t len;
    uint8_t mask[kFilterMax];
    uint8_t pattern[kFilterMax];
    uint8_t flow[kFilterMax];
};

struct Page {
    uint32_t magic;
    uint32_t layout;
    volatile LONG lock;
    Knob knobs[kMaxKnobs];
    Message inbox[kInboxDepth];
    uint32_t inbox_len;
    volatile LONG writes;
    volatile LONG opener_pid;
    volatile LONG disconnects;
    volatile LONG closes;
    Write recorded[kWriteDepth];
    uint32_t connect_protocol;
    uint32_t connect_flags;
    uint32_t connect_baud;
    Filter last_filter;
    uint32_t last_stopped;
    volatile LONG reads;
    uint32_t read_timeouts[kReadDepth];
    uint32_t unread_at_stop;
    volatile LONG lost_under_segments;
    volatile LONG filters_active;
    volatile LONG filters_peak;
    volatile LONG filters_refused;
    volatile LONG filters_started;
    volatile LONG sent[kSentIds][256];
};
static_assert(sizeof(Page) == 12 + kMaxKnobs * 80 + kInboxDepth * 76 + 20 +
                                  kWriteDepth * 84 + 12 + 48 + 4 + 4 +
                                  kReadDepth * 4 + 4 + 4 + 16 + kSentIds * 1024,
              "the page's layout must match in x86 and x64 builds");

class Guard {
public:
    explicit Guard(Page* p) : p_(p)
    {
        while (InterlockedCompareExchange(&p_->lock, 1, 0) != 0) {
            SwitchToThread();
        }
    }
    ~Guard() { InterlockedExchange(&p_->lock, 0); }
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;

private:
    Page* p_;
};

inline void copy_bounded(char* dst, const char* src, size_t cap)
{
    size_t i = 0;
    for (; i + 1 < cap && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

#ifdef _WIN32
inline void* map_page(const char* name)
{
    HANDLE mapping = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (mapping == nullptr) {
        return nullptr;
    }
    void* view =
        MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Page));
    CloseHandle(mapping);
    return view;
}

inline void unmap_page(void* view)
{
    UnmapViewOfFile(view);
}
#else
inline void* map_page(const char* name)
{
    const int fd = shm_open(name, O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) {
        return nullptr;
    }
    void* view =
        mmap(nullptr, sizeof(Page), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    return view == MAP_FAILED ? nullptr : view;
}

inline void unmap_page(void* view)
{
    munmap(view, sizeof(Page));
}
#endif

inline Page* attach()
{
    static std::atomic<Page*> cached{nullptr};
    Page* page = cached.load();
    if (page != nullptr) {
        return page;
    }
    char name[96] = {};
    const DWORD n = GetEnvironmentVariableA(kEnvName, name, sizeof(name));
    if (n == 0 || n >= sizeof(name)) {
        return nullptr;
    }
    void* view = map_page(name);
    if (view == nullptr) {
        return nullptr;
    }
    page = static_cast<Page*>(view);
    if (page->magic != kMagic || page->layout != kLayout) {
        unmap_page(view);
        return nullptr;
    }
    Page* expected = nullptr;
    if (!cached.compare_exchange_strong(expected, page)) {
        unmap_page(view);
        return expected;
    }
    return page;
}

inline Page* create_for_this_process()
{
    static Page* page = nullptr;
    if (page != nullptr) {
        return page;
    }
    char name[96];
#ifdef _WIN32
    snprintf(name, sizeof(name), "Local\\ecuio-fake-control-%lu",
             static_cast<unsigned long>(GetCurrentProcessId()));
    HANDLE mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr,
                                        PAGE_READWRITE, 0, sizeof(Page),
                                        name);
    if (mapping == nullptr) {
        return nullptr;
    }
    void* view = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0,
                               sizeof(Page));
    if (view == nullptr) {
        CloseHandle(mapping);
        return nullptr;
    }
#else
    snprintf(name, sizeof(name), "/ecuio-fake-control-%lu",
             static_cast<unsigned long>(GetCurrentProcessId()));
    static char s_name[96];
    memcpy(s_name, name, sizeof(s_name));
    const int fd = shm_open(name, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        return nullptr;
    }
    if (ftruncate(fd, sizeof(Page)) != 0) {
        close(fd);
        shm_unlink(name);
        return nullptr;
    }
    void* view =
        mmap(nullptr, sizeof(Page), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (view == MAP_FAILED) {
        shm_unlink(name);
        return nullptr;
    }
    atexit([] { shm_unlink(s_name); });
#endif
    Page* p = static_cast<Page*>(view);
    memset(view, 0, sizeof(Page));
    p->magic = kMagic;
    p->layout = kLayout;
    SetEnvironmentVariableA(kEnvName, name);
    page = p;
    return page;
}

inline bool get(Page* p, const char* name, char* buf, size_t cap)
{
    Guard g(p);
    for (const Knob& k : p->knobs) {
        if (k.name[0] != '\0' && strncmp(k.name, name, kNameLen) == 0) {
            copy_bounded(buf, k.value, cap);
            return true;
        }
    }
    return false;
}

inline bool set(Page* p, const char* name, const char* value)
{
    if (strlen(name) >= kNameLen ||
        (value != nullptr && strlen(value) >= kValueLen)) {
        return false;
    }
    Guard g(p);
    Knob* free_slot = nullptr;
    for (Knob& k : p->knobs) {
        if (k.name[0] != '\0' && strncmp(k.name, name, kNameLen) == 0) {
            if (value == nullptr) {
                k.name[0] = '\0';
            } else {
                copy_bounded(k.value, value, kValueLen);
            }
            return true;
        }
        if (k.name[0] == '\0' && free_slot == nullptr) {
            free_slot = &k;
        }
    }
    if (value == nullptr) {
        return true;
    }
    if (free_slot == nullptr) {
        return false;
    }
    copy_bounded(free_slot->name, name, kNameLen);
    copy_bounded(free_slot->value, value, kValueLen);
    return true;
}

inline void reset(Page* p)
{
    Guard g(p);
    for (Knob& k : p->knobs) {
        k.name[0] = '\0';
    }
    p->inbox_len = 0;
    InterlockedExchange(&p->writes, 0);
    InterlockedExchange(&p->opener_pid, 0);
    InterlockedExchange(&p->disconnects, 0);
    InterlockedExchange(&p->closes, 0);
    memset(p->recorded, 0, sizeof(p->recorded));
    InterlockedExchange(&p->reads, 0);
    memset(p->read_timeouts, 0, sizeof(p->read_timeouts));
    p->connect_protocol = 0;
    p->connect_flags = 0;
    p->connect_baud = 0;
    memset(&p->last_filter, 0, sizeof(p->last_filter));
    p->last_stopped = 0;
    p->unread_at_stop = 0;
    InterlockedExchange(&p->lost_under_segments, 0);
    InterlockedExchange(&p->filters_active, 0);
    InterlockedExchange(&p->filters_peak, 0);
    InterlockedExchange(&p->filters_refused, 0);
    InterlockedExchange(&p->filters_started, 0);
    memset(const_cast<LONG*>(&p->sent[0][0]), 0, sizeof(p->sent));
}

inline bool post(Page* p, const uint8_t* data, uint32_t size,
                 uint32_t timestamp, uint32_t rx_status)
{
    if (size == 0 || size > kMsgMax) {
        return false;
    }
    Guard g(p);
    if (p->inbox_len >= kInboxDepth) {
        return false;
    }
    Message& m = p->inbox[p->inbox_len++];
    m.size = size;
    m.timestamp = timestamp;
    m.rx_status = rx_status;
    memcpy(m.data, data, size);
    return true;
}

inline uint32_t take(Page* p, Message* out, uint32_t cap)
{
    Guard g(p);
    uint32_t n = (p->inbox_len < cap) ? p->inbox_len : cap;
    for (uint32_t i = 0; i < n; ++i) {
        out[i] = p->inbox[i];
    }
    for (uint32_t i = n; i < p->inbox_len; ++i) {
        p->inbox[i - n] = p->inbox[i];
    }
    p->inbox_len -= n;
    return n;
}

inline uint32_t write_sum(const uint8_t* data, uint32_t size)
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < size; ++i) {
        h = (h ^ data[i]) * 16777619u;
    }
    return h;
}

inline uint32_t sent_slot(uint32_t id)
{
    return id >= 0x7E0 && id <= 0x7E7 ? id - 0x7E0 : id == 0x7DF ? 8 : 9;
}

inline uint32_t id_of(const uint8_t* data)
{
    return (uint32_t(data[0]) << 24) | (uint32_t(data[1]) << 16) |
           (uint32_t(data[2]) << 8) | data[3];
}

inline void record_write(Page* p, const uint8_t* data, uint32_t size,
                         uint32_t tx_flags, uint32_t us)
{
    if (size >= 5) {
        InterlockedIncrement(&p->sent[sent_slot(id_of(data))][data[4]]);
    }
    Guard g(p);
    const LONG i = InterlockedCompareExchange(&p->writes, 0, 0);
    if (i >= 0 && static_cast<uint32_t>(i) < kWriteDepth) {
        Write& w = p->recorded[i];
        w.size = (size < kMsgMax) ? size : kMsgMax;
        w.tx_flags = tx_flags;
        memcpy(w.data, data, w.size);
        w.us = us;
        w.whole = size;
        w.sum = write_sum(data, size);
    }
    InterlockedIncrement(&p->writes);
}

inline void record_read(Page* p, uint32_t timeout_ms)
{
    Guard g(p);
    const LONG i = InterlockedCompareExchange(&p->reads, 0, 0);
    if (i >= 0 && static_cast<uint32_t>(i) < kReadDepth) {
        p->read_timeouts[i] = timeout_ms;
    }
    InterlockedIncrement(&p->reads);
}

inline void record_connect(Page* p, uint32_t protocol, uint32_t flags,
                           uint32_t baud)
{
    Guard g(p);
    p->connect_protocol = protocol;
    p->connect_flags = flags;
    p->connect_baud = baud;
}

inline void record_filter(Page* p, uint32_t id, uint32_t type,
                          const uint8_t* mask, const uint8_t* pattern,
                          uint32_t len, const uint8_t* flow)
{
    Guard g(p);
    ++p->filters_started;
    Filter& f = p->last_filter;
    f.id = id;
    f.type = type;
    f.len = (len < kFilterMax) ? len : kFilterMax;
    memset(f.mask, 0, kFilterMax);
    memset(f.pattern, 0, kFilterMax);
    memcpy(f.mask, mask, f.len);
    memcpy(f.pattern, pattern, f.len);
    memcpy(f.flow, flow, kFilterMax);
}

inline void record_filter_stop(Page* p, uint32_t id, uint32_t unread)
{
    Guard g(p);
    p->last_stopped = id;
    p->unread_at_stop = unread;
}

inline void record_filters_active(Page* p, uint32_t active)
{
    Guard g(p);
    p->filters_active = static_cast<LONG>(active);
    if (p->filters_peak < p->filters_active) {
        p->filters_peak = p->filters_active;
    }
}

inline uint32_t filters_active(Page* p)
{
    return static_cast<uint32_t>(
        InterlockedCompareExchange(&p->filters_active, 0, 0));
}

inline uint32_t filters_peak(Page* p)
{
    return static_cast<uint32_t>(
        InterlockedCompareExchange(&p->filters_peak, 0, 0));
}

inline uint32_t filters_refused(Page* p)
{
    return static_cast<uint32_t>(
        InterlockedCompareExchange(&p->filters_refused, 0, 0));
}

inline uint32_t filters_started(Page* p)
{
    return static_cast<uint32_t>(
        InterlockedCompareExchange(&p->filters_started, 0, 0));
}

inline void clear_filters_peak(Page* p)
{
    Guard g(p);
    p->filters_peak = p->filters_active;
    p->filters_started = 0;
}

inline uint32_t writes(Page* p)
{
    return static_cast<uint32_t>(InterlockedCompareExchange(&p->writes, 0, 0));
}

inline uint32_t sent(Page* p, uint32_t id, uint8_t service)
{
    return static_cast<uint32_t>(
        InterlockedCompareExchange(&p->sent[sent_slot(id)][service], 0, 0));
}

inline uint32_t reads(Page* p)
{
    return static_cast<uint32_t>(InterlockedCompareExchange(&p->reads, 0, 0));
}

inline bool recorded_write(Page* p, uint32_t i, Write* w)
{
    Guard g(p);
    memset(w, 0, sizeof(*w));
    if (i >= kWriteDepth ||
        i >= static_cast<uint32_t>(InterlockedCompareExchange(&p->writes, 0, 0))) {
        return false;
    }
    *w = p->recorded[i];
    return true;
}

inline void last_connect(Page* p, uint32_t* protocol, uint32_t* flags,
                         uint32_t* baud)
{
    Guard g(p);
    *protocol = p->connect_protocol;
    *flags = p->connect_flags;
    *baud = p->connect_baud;
}

inline Filter last_filter(Page* p)
{
    Guard g(p);
    return p->last_filter;
}

inline uint32_t last_stopped(Page* p)
{
    Guard g(p);
    return p->last_stopped;
}

inline void count_lost(Page* p, uint32_t n)
{
    InterlockedExchangeAdd(&p->lost_under_segments, static_cast<LONG>(n));
}

inline uint32_t lost_under_segments(Page* p)
{
    return static_cast<uint32_t>(
        InterlockedCompareExchange(&p->lost_under_segments, 0, 0));
}

inline uint32_t unread_at_stop(Page* p)
{
    Guard g(p);
    return p->unread_at_stop;
}

inline unsigned long opener_pid(Page* p)
{
    return static_cast<unsigned long>(
        InterlockedCompareExchange(&p->opener_pid, 0, 0));
}

inline uint32_t disconnects(Page* p)
{
    return static_cast<uint32_t>(
        InterlockedCompareExchange(&p->disconnects, 0, 0));
}

inline uint32_t closes(Page* p)
{
    return static_cast<uint32_t>(InterlockedCompareExchange(&p->closes, 0, 0));
}

} // namespace fake_control

#endif
