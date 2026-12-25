#ifndef ECUIO_J2534_SURROGATE_CLIENT_H
#define ECUIO_J2534_SURROGATE_CLIENT_H

#include "ecuio/internal.h"

#if ECUIO_HAVE_J2534

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/types.h>

#include <condition_variable>
#include <mutex>
#include <thread>
#endif

#include "ecuio/j2534_ptypes.h"
#include "ecuio/j2534_surrogate.h"
#include "ecuio/surrogate_protocol.h"
#include "j2534_sur_reply.h"

namespace {
constexpr uint32_t kTransactTimeoutMs = 3000;
}

#ifdef _WIN32
constexpr size_t kSurLogPathLen = 3 * (MAX_PATH + 64);
#else
constexpr size_t kSurLogPathLen = 4096;
#endif

struct ecuio_j2534_sur_handle {
    /* A transaction's deadline: kTransactTimeoutMs but under
     * ecuio_j2534_sur_set_transact_ms */
    uint32_t transact_ms = kTransactTimeoutMs;
    bool    pipe_connected = false;
#ifdef _WIN32
    HANDLE pipe = INVALID_HANDLE_VALUE;
    /* Manual-reset event for every overlapped pipe operation; one is enough
     * because one thread uses a handle at a time and each operation ends
     * (or is canceled and drained) before the next. */
    HANDLE io_event = nullptr;
    HANDLE job = nullptr;
    HANDLE process = nullptr;
    HANDLE log = INVALID_HANDLE_VALUE;
#else
    int sock = -1;
    int log = -1;
    // trap: the child's parent-death signal follows the thread that forked it, so the keeper forks and lives until close
    pid_t pid = 0;
    int pidfd = -1;
    std::thread keeper;
    std::mutex m;
    std::condition_variable cv;
    bool exited = false;
    uint32_t exit_code = 0;
#endif
    char log_path[kSurLogPathLen] = {};
    uint32_t next_request_id = 1;
    uint32_t pending_response_id = 0;   /* response in flight from a
                                           timed-out transaction */
    /* The child missed a transaction's deadline, then the wait for its late
     * reply, which a slow vendor answers inside: wedged. Every transaction
     * now fails at once (a teardown would otherwise pay a timeout each) and
     * close kills the child without the polite shutdown. */
    bool unresponsive = false;
    /* An OP_READ's frames, dispensed one per read_msg. Worker-thread-only. */
    sur_batch batch;
};

namespace ecuio_sur_client {

constexpr uint32_t kExitUnknown = 0xFFFFFFFFu;

void sur_log(const ecuio_j2534_sur_handle_t* h, const char* fmt, ...);

inline uint32_t take_request_id(ecuio_j2534_sur_handle_t* h)
{
    if (h->next_request_id == 0) {
        h->next_request_id = 1;
    }
    return h->next_request_id++;
}

// trap: a segmented write holds the child past its timeout, one frame at a time
constexpr uint32_t kWriteMsPerConsecutiveFrame = 2;
inline uint32_t write_deadline_ms(uint32_t transact_ms, uint32_t len,
                                  uint32_t timeout_ms)
{
    constexpr uint32_t kFirstFramePayload = 6;
    constexpr uint32_t kConsecutivePayload = 7;
    constexpr uint32_t kIdBytes = 4;
    if (len <= kIdBytes + kConsecutivePayload) {
        return transact_ms;
    }
    const uint32_t payload = len - kIdBytes;
    const uint32_t frames =
        (payload - kFirstFramePayload + kConsecutivePayload - 1) /
        kConsecutivePayload;
    const uint64_t total = uint64_t{transact_ms} + timeout_ms +
                           uint64_t{frames} * kWriteMsPerConsecutiveFrame;
    return total > UINT32_MAX ? UINT32_MAX : static_cast<uint32_t>(total);
}

/* One request and its reply (the definition says how) */
bool transact(ecuio_j2534_sur_handle_t* h, const ecuio_sur_request_t& req,
              ecuio_sur_response_t* out_resp, uint32_t timeout_ms,
              ecuio_pt_rx_t* frames = nullptr, const uint8_t* tail = nullptr,
              uint32_t tail_len = 0);

/* The vendor's text for its last failed call, "" when there is none */
void fetch_vendor_text(ecuio_j2534_sur_handle_t* h, char* out);

ecuio_status_t spawn(ecuio_j2534_sur_handle_t* h, const char* dll_path,
                     uint32_t dll_arch);
ecuio_status_t spawn_failed(const char* stage, unsigned long err);

enum class pipe_rd { ok, short_read, timeout, os_error };

bool pipe_write(ecuio_j2534_sur_handle_t* h, const void* buf, uint32_t len,
                uint32_t timeout_ms);

pipe_rd pipe_read(ecuio_j2534_sur_handle_t* h, void* buf, uint32_t len,
                  uint32_t timeout_ms, uint32_t* out_got,
                  unsigned long* out_err);

unsigned long last_error();

void log_write(const ecuio_j2534_sur_handle_t* h, const char* line, size_t len);
void local_stamp(char* out, size_t cap);

bool has_child(const ecuio_j2534_sur_handle_t* h);
bool child_exited(ecuio_j2534_sur_handle_t* h, uint32_t wait_ms,
                  uint32_t* out_code);

void child_kill(ecuio_j2534_sur_handle_t* h);

void release(ecuio_j2534_sur_handle_t* h);

} // namespace ecuio_sur_client

#define SUR_LOG(h, ...) ecuio_sur_client::sur_log((h), __VA_ARGS__)

#endif

#endif /* ECUIO_J2534_SURROGATE_CLIENT_H */
