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

struct journal_head {
    std::string operation;
    std::string map;
    std::string fingerprint; /* the plugin's, 64 hex */
    uint32_t rx = 0;
    std::string vin;
    std::string part;
    std::string hardware;
    std::string ecu_name;
    std::vector<std::string> images; /* each step's SHA-256, hex */
    std::vector<sector> sectors;     /* the ones the run writes */
    std::string restore; /* the copy restored, or a raw image's SHA-256 */
    bool raw = false;
    bool own_restore = false;
    std::string own; /* the person's restore file's SHA-256, "" unnamed */
    int64_t utc = 0;
    uint32_t recoveries = 0;
    std::string path;
    uint64_t file_bytes = 0; /* the restore file's stamp; 0 none */
    int64_t file_modified = 0;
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
    return h.own_restore ? ECUIO_RECOVERY_OWN_RESTORE : 0u;
}

inline const std::string& journal_image(const journal_head& h)
{
    return !h.restore.empty() ? h.restore : h.own;
}

std::string journal_key(const std::string& vin);
std::string journal_path(const std::string& folder, uint32_t rx,
                         const std::string& key = {});
std::vector<std::string> journal_keys(const std::string& folder, uint32_t rx);
std::string journal_text(const journal_head& h, const journal_mark& m);
std::string journal_name(uint32_t rx, const std::string& key);
bool journal_fingerprint(const std::string& hex, uint8_t out[32]);
bool journal_name_read(const std::string& name, uint32_t* rx, std::string* key);
bool journal_read_any(const std::string& bytes, uint32_t rx,
                      const std::string& key, journal_record* out);

enum class journal_placed : uint8_t { none, moved, kept };

struct journal_began {
    int64_t utc = 0;
    uint32_t recoveries = 0;
};

journal_placed journal_place(const std::string& folder, uint32_t rx,
                             const std::string& vin, const journal_began& began,
                             uint32_t latest);

struct journal_view {
    journal_found found = journal_found::none;
    journal_record record;
    std::string why;
};

journal_view journal_judge(const std::string& folder, uint32_t rx,
                           const std::string& key = {});

bool journal_since(const std::string& folder, uint32_t rx,
                   const std::string& key, int64_t utc);

/* An unfinished journal read whole; one whose fields don't read is failed */
inline journal_found journal_load(const std::string& folder, uint32_t rx,
                                  journal_record* out, std::string* why,
                                  const std::string& key = {})
{
    journal_view v = journal_judge(folder, rx, key);
    *out = std::move(v.record);
    *why = std::move(v.why);
    return v.found;
}

inline std::atomic<void (*)()> journal_test_claimed{nullptr};

/* TEST-ONLY: the step of the next write that fails, once (store_file's) */
inline std::atomic<int> journal_test_fail_at{0};
inline std::atomic<bool> journal_test_hold{false};

/* The journal's file, written by a thread of its own: the worker posts a
 * mark and waits for flushed() to reach posted() before its next request */
class journal_writer
{
public:
    journal_writer();
    journal_writer(const journal_writer&) = delete;
    journal_writer& operator=(const journal_writer&) = delete;
    ~journal_writer();

    bool claim(const std::string& folder, uint32_t rx, const std::string& key,
               journal_view* view, std::string* why);
    /* With before, before stays the journal until the first mark posted */
    bool begin(journal_head head, std::string* why,
               const journal_mark& first = journal_mark{},
               const journal_record* before = nullptr);
    void post(const journal_mark& m);
    void post_before();
    uint32_t posted() const { return posted_.load(std::memory_order_acquire); }
    uint32_t flushed() const
    {
        return flushed_.load(std::memory_order_acquire);
    }
    bool failed() const { return failed_.load(std::memory_order_acquire); }
    bool before_failed() const { return failed() && at_before_; }
    ecuio_status_t refused() const { return refused_; }
    const char* words() const { return words_; }
    // trap: joins the writer; never the worker's call, and before close()
    void settle();
    void close(bool remove);
    void close_as(const journal_record& r);
    bool is_open() const { return thread_.joinable(); }
    journal_began began() const
    {
        return wrote_ ? journal_began{head_.utc, head_.recoveries}
                      : journal_began{};
    }

private:
    void loop();
    bool write(const journal_mark& m, std::string* why);

    void join();
    void release();

    std::string folder_;
    std::string key_;
    std::string path_;
    journal_head head_;
    journal_record before_;
    bool has_before_ = false;
    bool at_before_ = false;
    bool pending_before_ = false;
    bool wrote_ = false;
    bool unfinished_ = false;
    std::mutex mutex_;
    std::condition_variable wake_;
    journal_mark pending_;
    bool stop_ = false;
    std::atomic<uint32_t> posted_{0};
    std::atomic<uint32_t> flushed_{0};
    std::atomic<bool> failed_{false};
    ecuio_status_t refused_ = ECUIO_ERR_LOAD_FAILED;
    std::unique_ptr<ecuio_files::file_lock> claim_;
    char words_[160] = {};
    std::thread thread_;
};

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_JOURNAL_H */
