#ifndef ECUIO_OPERATION_JOURNAL_H
#define ECUIO_OPERATION_JOURNAL_H

#include "ecuio/operation.h"
#include "operation_plan.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace ecuio_files {
class file_lock;
}

namespace ecuio_operation {

constexpr size_t kJournalMax = 64 * 1024;
constexpr uint32_t kJournalHolders = 4;

struct journal_head {
    std::string operation;
    std::string fingerprint; /* the plugin's, 64 hex */
    uint32_t rx = 0;
    std::string copy; /* the copy the sectors were judged against; "" none */
    std::vector<std::string> images; /* each step's SHA-256, hex */
    std::vector<sector> sectors;     /* the ones the run writes */
    std::string restore; /* the copy restored, or a raw image's SHA-256 */
    bool raw = false;
    bool own_restore = false;
    std::string own; /* the person's restore file's SHA-256, "" unnamed */
    int64_t utc = 0;
    uint32_t recoveries = 0;
    uint64_t vehicle = 0;
    int64_t flashed = 0;
};

enum class journal_state : uint8_t { ready, writing, done };

struct journal_ident {
    uint32_t did = 0;
    uint32_t role = 0;
    uint8_t size = 0;
    uint8_t value[ECUIO_DUMP_IDENT_MAX] = {};
};

struct journal_mark {
    journal_state state = journal_state::ready;
    uint32_t written = 0; /* of head.sectors, written whole */
    uint32_t erased = 0;  /* of head.sectors, their erase marked sent */
    uint32_t ident_count = 0; /* the module's, read before the floor */
    bool matched = false;     /* the image written was matched to them */
    int64_t ended = 0;        /* a "done" mark's second, the writer's */
    journal_ident idents[ECUIO_PLUGIN_MAX_IDENTS];
};

enum class journal_found : uint8_t { none, unfinished, failed };

struct journal_record {
    journal_head head;
    journal_mark mark;
};

inline uint32_t journal_flags(const journal_head& h)
{
    if (!h.restore.empty()) {
        return ECUIO_RECOVERY_RESTORE |
               (h.raw ? ECUIO_RECOVERY_RESTORE_RAW : 0u);
    }
    return (h.copy.empty() ? 0u : ECUIO_RECOVERY_COPY_PINNED) |
           (h.own_restore ? ECUIO_RECOVERY_OWN_RESTORE : 0u);
}

inline const std::string& journal_image(const journal_head& h)
{
    return !h.restore.empty() ? h.restore : !h.copy.empty() ? h.copy : h.own;
}

uint64_t journal_vehicle_of(const char* vin);

std::string journal_car(uint64_t vehicle);

std::string journal_path(const std::string& folder, uint32_t rx,
                         uint64_t vehicle = 0);
std::string journal_text(const journal_head& h, const journal_mark& m);

struct journal_view {
    journal_found found = journal_found::none;
    journal_record record;
    bool another = false;
    uint64_t another_vehicle = 0;
    bool outdated = false;
    int64_t flashed = 0;
    int64_t carried = 0;
    int64_t unnamed = 0;
    uint64_t holders[kJournalHolders] = {};
    uint32_t holder_count = 0;
    bool sticky = false;
    std::string why;
};

journal_view journal_judge(const std::string& folder, uint32_t rx,
                           uint64_t vehicle, bool unnamed = false);

/* A journal a host kill left "writing" is unfinished; "ready" is no
 * write begun */
inline journal_found journal_find(const std::string& folder, uint32_t rx,
                                  std::string* why, uint64_t vehicle = 0)
{
    journal_view v = journal_judge(folder, rx, vehicle);
    *why = std::move(v.why);
    return v.found;
}

/* An unfinished journal read whole; one whose fields don't read is failed */
inline journal_found journal_load(const std::string& folder, uint32_t rx,
                                  journal_record* out, std::string* why,
                                  uint64_t vehicle = 0)
{
    journal_view v = journal_judge(folder, rx, vehicle);
    *out = std::move(v.record);
    *why = std::move(v.why);
    return v.found;
}

/* TEST-ONLY: called under the claim, before the journals are judged */
inline std::atomic<void (*)()> journal_test_claimed{nullptr};

/* TEST-ONLY: the step of the next write that fails, once (store_file's) */
inline std::atomic<int> journal_test_fail_at{0};

/* The journal's file, written by a thread of its own: the worker posts a
 * mark and waits for flushed() to reach posted() before its next request */
class journal_writer
{
public:
    journal_writer();
    journal_writer(const journal_writer&) = delete;
    journal_writer& operator=(const journal_writer&) = delete;
    ~journal_writer();

    bool claim(const std::string& folder, uint32_t rx, uint64_t vehicle,
               journal_view* view, std::string* why);
    bool begin(journal_head head, std::string* why,
               const journal_mark& first = journal_mark{});
    void post(const journal_mark& m);
    uint32_t posted() const { return posted_.load(std::memory_order_acquire); }
    uint32_t flushed() const
    {
        return flushed_.load(std::memory_order_acquire);
    }
    bool failed() const { return failed_.load(std::memory_order_acquire); }
    bool busy() const { return busy_; }
    const char* words() const { return words_; }
    void close(bool remove);
    void close_as(const journal_record& r);
    bool is_open() const { return thread_.joinable(); }

private:
    void loop();
    bool write(const journal_mark& m, std::string* why);

    void join();
    void release();
    bool removable() const { return wrote_ && (head_.flashed == 0 || made_); }

    std::string folder_;
    std::string path_;
    journal_head head_;
    int64_t flashed_ = 0;
    int64_t unnamed_ = 0;
    bool wrote_ = false;
    bool made_ = false;
    bool unfinished_ = false;
    journal_state on_disk_ = journal_state::ready;
    std::mutex mutex_;
    std::condition_variable wake_;
    journal_mark pending_;
    bool stop_ = false;
    std::atomic<uint32_t> posted_{0};
    std::atomic<uint32_t> flushed_{0};
    std::atomic<bool> failed_{false};
    bool busy_ = false;
    std::unique_ptr<ecuio_files::file_lock> claim_;
    char words_[160] = {};
    std::thread thread_;
};

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_JOURNAL_H */
