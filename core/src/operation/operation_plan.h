// File/layer: core/src/operation/operation_plan.h | internal, C++17, Qt-free, header-only;
//             no platform headers
// Testing: UNIT: PluginOperationTest (test_core)
//
// An operation's plan (ADR-0066), as a plugin's manifest
// declares it: an ordered list of steps on one module, and the rules a
// plan is judged by that need no manifest to state: what each step may
// ask, what core derives from the steps (the class, the unlock attempts,
// the image's size), and which ranges share an address. The manifest's
// reader (plugin_operations.cpp) and the run (operation_run.h) both read
// these.

#ifndef ECUIO_OPERATION_PLAN_H
#define ECUIO_OPERATION_PLAN_H

#include "ecuio/dump.h"
#include "ecuio/plugin.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ecuio_kline {
constexpr uint32_t kFramingIso14230 = 1;
constexpr uint32_t kFramingStar = 2;
constexpr uint32_t kInitFast = 1;
constexpr uint32_t kInit5Baud = 2;
constexpr uint32_t kInitNone = 3;
constexpr uint32_t kHeaderKeyBytes = 0;
constexpr uint32_t kHeaderLength = 1;
constexpr uint32_t kHeaderNoLength = 2;
constexpr uint32_t kLeaveNone = 0;
constexpr uint32_t kLeaveReset = 1;
constexpr uint32_t kLeaveDefault = 2;
constexpr uint8_t kSegmentNone = 0;
constexpr uint8_t kSegmentBefore = 1;
constexpr uint8_t kSegmentAfter = 2;
constexpr uint32_t kRoomWithLength = 254;
constexpr uint32_t kRoomWithoutLength = 62;
constexpr uint32_t kRateMin = 1200;
constexpr uint32_t kRateMax = 250000;
constexpr uint32_t kP3maxStepMs = 250;
constexpr uint32_t kP3maxCapMs = 20000;
static_assert(kP3maxCapMs >= 5000, "the cap is never below the standard's 5 s");
}

namespace ecuio_operation {

struct kline_plan {
    uint32_t init = 0;
    uint32_t header = ecuio_kline::kHeaderKeyBytes;
    uint32_t rate = 0;
    uint32_t leave = ecuio_kline::kLeaveNone;
    uint32_t leave_rate = 0;
    uint32_t block = 0;
    uint8_t timing[5] = {};
    uint8_t init_address = 0;
    uint8_t session = 0;
    uint8_t rate_byte = 0;
    uint8_t leave_rate_byte = 0;
    bool has_timing = false;
    bool timing_restore = false;
};

/* A 23's data fits one ISO-TP message with its 63: 4095 less one */
constexpr uint32_t kChunkMax = 4094;

constexpr unsigned kNumberMax = 4;

// trap: n is bounded here so GCC can prove the request's buffer holds it
inline uint8_t* put_be(uint8_t* out, uint64_t value, unsigned n)
{
    for (unsigned i = n < kNumberMax ? n : kNumberMax; i > 0; --i) {
        *out++ = static_cast<uint8_t>(value >> (8 * (i - 1)));
    }
    return out;
}

/* A plan's steps are a copy's ranges, one for one, with the same words */
static_assert(ECUIO_PLUGIN_MAX_STEPS == ECUIO_DUMP_MAX_RANGES,
              "a copy holds a range for each step a plan may have");
static_assert(ECUIO_PLUGIN_MAX_IDENTS == ECUIO_DUMP_MAX_IDENTS,
              "a copy holds each identifier a plan may name");
static_assert(ECUIO_STEP_READ == ECUIO_DUMP_STEP_READ,
              "a read step is a copy's read range");
static_assert(ECUIO_STEP_UPLOAD == ECUIO_DUMP_STEP_UPLOAD,
              "an upload step is a copy's upload range");
static_assert(ECUIO_STEP_SESSION_EXTENDED == ECUIO_DUMP_SESSION_EXTENDED,
              "a step's extended session is a range's");
static_assert(ECUIO_STEP_SESSION_PROGRAMMING == ECUIO_DUMP_SESSION_PROGRAMMING,
              "a step's programming session is a range's");

/* One step: a range of the module's memory and how it is asked */
struct step {
    uint32_t kind = ECUIO_STEP_READ;
    uint32_t session = ECUIO_STEP_SESSION_EXTENDED;
    uint64_t address = 0;
    uint64_t bytes = 0;
    uint32_t chunk = 0;        /* a read's bytes for each request; 0 for an
                                  upload, whose block the module names */
    uint8_t address_bytes = 4; /* the request's address, 1 to 4 bytes */
    uint8_t size_bytes = 2;    /* its size, 1 to 4 bytes */
    uint8_t dfi = 0;           /* an upload's data format: 00 alone */
    std::string name;
    std::string file; /* a flash download's image */
    uint8_t sha256[32] = {};
    std::vector<uint8_t> blob;
};

/* An identification DID read before the first byte and after the last */
struct ident {
    uint32_t did = 0;
    uint32_t role = ECUIO_DUMP_ROLE_HARDWARE;
    bool boot = false;
    std::vector<std::vector<uint8_t>> values;
};

class blob_ref {
public:
    blob_ref& operator=(std::vector<uint8_t> bytes)
    {
        held_ = std::make_shared<std::vector<uint8_t>>(std::move(bytes));
        return *this;
    }
    const uint8_t* data() const { return held_ ? held_->data() : nullptr; }
    size_t size() const { return held_ ? held_->size() : 0; }
    uint8_t* data() { return own().data(); }
    void resize(size_t n) { own().resize(n); }
    void assign(size_t n, uint8_t value) { own().assign(n, value); }
    void push_back(uint8_t value) { own().push_back(value); }
    uint8_t& operator[](size_t at) { return own()[at]; }

private:
    std::vector<uint8_t>& own()
    {
        if (!held_) {
            held_ = std::make_shared<std::vector<uint8_t>>();
        } else if (held_.use_count() > 1) {
            held_ = std::make_shared<std::vector<uint8_t>>(*held_);
        }
        return *held_;
    }

    std::shared_ptr<std::vector<uint8_t>> held_;
};

/* A kernel read's helper and how it is downloaded and started */
struct kernel {
    uint64_t ram_address = 0;
    uint64_t ram_bytes = 0;
    std::vector<uint16_t> starts;
    bool stays = true;
    uint8_t quiet_session = 0;   /* 0x82 or 0 */
    uint8_t quiet_keepalive = 0; /* 0x80 or 0 */
    uint32_t keepalive_ms = 0;
    uint32_t quiet_every_ms = 0;
    uint32_t quiet_for_ms = 0;
    std::string download_name;
    std::string routine_name;
    std::string file;
    uint64_t address = 0;
    uint8_t address_bytes = 4;
    uint8_t size_bytes = 4;
    uint16_t routine = 0;
    uint8_t dfi = 0;
    uint8_t option[ECUIO_PLUGIN_MAX_OPTION] = {};
    uint8_t option_len = 0;
    blob_ref blob;
    uint8_t sha256[32] = {};
};

struct sector {
    uint64_t address = 0;
    uint64_t bytes = 0;
};

struct flash {
    uint16_t erase = 0;
    uint16_t check = 0;
    std::vector<uint8_t> pass;
    std::vector<sector> sectors;
    std::vector<sector> boot;
    bool overwrite_safe = false;
    bool restore = false;
};

struct memory_range {
    uint32_t kind = 0;
    uint64_t address = 0;
    uint64_t bytes = 0;
    uint64_t erase_unit = 0;
    std::string name;
    uint8_t segment = 0;
    uint8_t segment_at = ecuio_kline::kSegmentNone;
};

struct file_mark {
    uint64_t address = 0;
    std::vector<std::vector<uint8_t>> values;
};

struct memory_map {
    std::string id;
    uint32_t did = 0;
    std::vector<std::vector<uint8_t>> values;
    std::vector<uint16_t> erases;
    bool erase_alfid = true;
    std::vector<memory_range> ranges;
    uint8_t address_bytes = 0;
    uint8_t size_bytes = 0;
    bool has_window = false;
    uint64_t window_address = 0;
    uint64_t window_bytes = 0;
    std::vector<file_mark> marks;
    uint8_t read_address_bytes = 0;
    uint8_t read_size_bytes = 0;
    uint8_t upload_address_bytes = 0;
    uint8_t upload_size_bytes = 0;
};

struct closing_step {
    uint8_t bytes[ECUIO_PLUGIN_CLOSING_REQUEST_MAX] = {};
    uint8_t len = 0;
    bool functional = false;
    bool each = false;
    uint32_t to_rx = 0;
};

struct plan {
    std::string id;
    std::string title;
    uint32_t kind = ECUIO_OPERATION_KIND_DUMP;
    uint32_t ecu = 0; /* its place in the conversation's ecus */
    uint32_t rx_id = 0;
    uint32_t tx_id = 0;
    uint8_t level = 0; /* the security level its reads need */
    std::vector<ident> idents;
    std::vector<step> steps;
    bool has_kernel = false;
    kernel helper;
    uint32_t leave = 0; /* a programming plan's ECUIO_OPERATION_LEAVE_* */
    uint32_t entry_wait_ms = 0;
    uint32_t settle_ms = 0;
    uint32_t unlock_pause_ms = 0;
    uint32_t step_pause_ms = 0;
    uint32_t retry_ms = 0;
    kline_plan kline;
    bool has_flash = false;
    bool closing_ignored = false;
    bool close_ignition_off = false;
    flash writes;
    bool has_map = false;
    uint32_t map_index = 0;
    memory_map memory;
    bool by_file = false;
    std::vector<closing_step> closing;
    std::vector<uint32_t> each_rx;
};

inline bool unpicked(const plan& p)
{
    return p.by_file && !p.has_map;
}

inline bool picked_by_size(const plan& p)
{
    return p.by_file && p.has_map && p.memory.marks.empty();
}

constexpr const char* kBySizeWords =
    "picked by size: the map states no marks to check";

inline std::string map_named(const plan& p)
{
    return p.by_file ? p.memory.id : std::string();
}

inline bool clears(const closing_step& c)
{
    return c.bytes[0] == 0x04 || c.bytes[0] == 0x14;
}

/* 31 01 and a routine's two bytes, not the standard erase or check */
inline bool routine_fits(const closing_step& c)
{
    return c.len == 4 && c.bytes[0] == 0x31 && c.bytes[1] == 0x01 &&
           !(c.bytes[2] == 0xFF && (c.bytes[3] == 0x00 || c.bytes[3] == 0x01));
}

inline uint32_t clear_confirm_of(const plan& p)
{
    uint32_t c = 0;
    for (const closing_step& s : p.closing) {
        if (clears(s)) {
            c = s.functional || s.each || s.to_rx != 0
                    ? ECUIO_CONFIRM_CLEAR_EVERY
                : c == 0 ? ECUIO_CONFIRM_CLEAR
                         : c;
        }
    }
    return c;
}


/* The most an unsigned value of n bytes (1 to 4) holds */
constexpr uint64_t most_of(unsigned n)
{
    return (uint64_t{1} << (8 * n)) - 1;
}

/* Why a step can't be asked as it is declared, or nullptr. The rules are
 * the request's own: each number fits the bytes that carry it. */
inline const char* step_fault(const step& s)
{
    if (s.kind != ECUIO_STEP_READ && s.kind != ECUIO_STEP_UPLOAD) {
        return "its kind isn't one this Havne runs";
    }
    if (s.session != ECUIO_STEP_SESSION_EXTENDED &&
        s.session != ECUIO_STEP_SESSION_PROGRAMMING) {
        return "its session isn't one this Havne reads in";
    }
    if (s.address_bytes < 1 || s.address_bytes > 4) {
        return "its address_bytes is 1 to 4";
    }
    if (s.size_bytes < 1 || s.size_bytes > 4) {
        return "its size_bytes is 1 to 4";
    }
    if (s.bytes < 1 || s.bytes > ECUIO_DUMP_IMAGE_MAX) {
        return "its bytes is 1 to the image's bound";
    }
    if (s.address + s.bytes - 1 > most_of(s.address_bytes)) {
        return "its last address doesn't fit its address_bytes";
    }
    if (s.kind == ECUIO_STEP_READ) {
        if (s.chunk < 1 || s.chunk > kChunkMax) {
            return "a read's chunk is 1 to 4094";
        }
        if (s.chunk > most_of(s.size_bytes)) {
            return "its chunk doesn't fit its size_bytes";
        }
        return s.dfi == 0 ? nullptr : "a read takes no dfi";
    }
    if (s.chunk != 0) {
        return "an upload takes no chunk: the module names its block";
    }
    if (s.bytes > most_of(s.size_bytes)) {
        return "its bytes doesn't fit its size_bytes";
    }
    return s.dfi == 0 ? nullptr : "an upload's dfi is 00";
}

/* Whether two steps' ranges share an address */
inline bool overlap(const step& a, const step& b)
{
    return a.address < b.address + b.bytes && b.address < a.address + a.bytes;
}

inline bool kernel_read(const plan& p)
{
    return p.has_kernel && !p.has_flash;
}

/* The class core derives from the steps, never a manifest's word: a plan
 * of reads and uploads alone is read-class */
inline uint32_t class_of(const plan& p)
{
    if (p.has_kernel || p.has_flash) {
        return ECUIO_OPERATION_CLASS_WRITE;
    }
    for (const step& s : p.steps) {
        if (s.kind != ECUIO_STEP_READ && s.kind != ECUIO_STEP_UPLOAD) {
            return ECUIO_OPERATION_CLASS_WRITE;
        }
    }
    return ECUIO_OPERATION_CLASS_READ;
}

/* The unlock attempts a run makes: one for each session it enters, a
 * session change locking the module again. Each range is read twice
 * inside its session, so a second read costs none. */
inline uint32_t unlock_sessions(const plan& p)
{
    if (p.by_file && !p.has_map) {
        return 1;
    }
    uint32_t n = 0;
    for (size_t i = 0; i < p.steps.size(); ++i) {
        n += i == 0 || p.steps[i].session != p.steps[i - 1].session ? 1u : 0u;
    }
    return n;
}

/* Whether the plan's steps are read in the programming session, which
 * the run enters and leaves itself: a plan's steps share one session */
inline bool programming_of(const plan& p)
{
    return !p.steps.empty() &&
           p.steps.front().session == ECUIO_STEP_SESSION_PROGRAMMING;
}

inline bool restore_only(const plan& p)
{
    return p.has_flash && !p.steps.empty() && p.steps[0].file.empty();
}

inline bool plan_sends_functional(const plan& p)
{
    return p.helper.quiet_session != 0 || p.helper.quiet_keepalive != 0 ||
           p.leave == ECUIO_OPERATION_LEAVE_FUNCTIONAL_RESET;
}

/* The image's bytes: the steps' added, each range once */
inline uint64_t image_bytes(const plan& p)
{
    uint64_t n = 0;
    for (const step& s : p.steps) {
        n += s.bytes;
    }
    return n;
}

/* Why a kernel read's helper can't run as declared, or nullptr: core
 * can't tell RAM from flash on the wire, so the plan's word is held to
 * what core can check */
inline const char* kernel_fault(const plan& p)
{
    const kernel& k = p.helper;
    if (k.ram_bytes == 0 || k.ram_address + k.ram_bytes - 1 > most_of(4)) {
        return "its RAM window is 1 byte or more inside 4 address bytes";
    }
    const uint64_t n = k.blob.size();
    if (n == 0 || k.address < k.ram_address || n > k.ram_bytes ||
        k.address - k.ram_address > k.ram_bytes - n) {
        return "its download's address and length fall outside its RAM "
               "window";
    }
    if (k.address + n - 1 > most_of(k.address_bytes) ||
        n > most_of(k.size_bytes)) {
        return "its download doesn't fit its address_bytes and size_bytes";
    }
    for (const step& s : p.steps) {
        if (s.address < k.ram_address + k.ram_bytes &&
            k.ram_address < s.address + s.bytes) {
            return "its RAM window shares an address with a range the plan "
                   "reads or writes";
        }
    }
    bool listed = false;
    for (const uint16_t id : k.starts) {
        listed = listed || id == k.routine;
    }
    if (!listed) {
        return "its routine isn't one its start lists";
    }
    if ((k.keepalive_ms != 0) != (k.quiet_keepalive != 0)) {
        return "a keep-alive's every_ms goes with a functional 3E 80";
    }
    return nullptr;
}

inline bool overlap(const sector& a, const sector& b)
{
    return a.address < b.address + b.bytes && b.address < a.address + a.bytes;
}

inline const char* boot_fault(const plan& p)
{
    const flash& f = p.writes;
    if (f.boot.empty()) {
        return "it declares no boot range";
    }
    for (size_t i = 0; i < f.boot.size(); ++i) {
        const sector& b = f.boot[i];
        if (b.bytes == 0 || b.address > UINT64_MAX - (b.bytes - 1)) {
            return "a boot range is empty or runs past the last address";
        }
        for (size_t j = 0; j < i; ++j) {
            if (overlap(f.boot[j], b)) {
                return "two boot ranges share an address";
            }
        }
        for (const step& s : p.steps) {
            if (b.address + (b.bytes - 1) > most_of(s.address_bytes)) {
                return "a boot range doesn't fit a download's address_bytes";
            }
            if (overlap(sector{s.address, s.bytes}, b)) {
                return "a download reaches a boot range";
            }
        }
        for (const sector& c : f.sectors) {
            if (overlap(c, b)) {
                return "a sector reaches a boot range";
            }
        }
    }
    return nullptr;
}

/* Why a flash can't run as declared, or nullptr, once its images are read */
inline const char* flash_fault(const plan& p)
{
    const flash& f = p.writes;
    bool listed = false;
    for (const ident& d : p.idents) {
        listed = listed || !d.values.empty();
    }
    if (!listed) {
        return "it lists no hardware id: its boot ranges hold only for the "
               "hardware it lists";
    }
    for (const closing_step& c : p.closing) {
        const uint16_t id = static_cast<uint16_t>(c.bytes[2] << 8 | c.bytes[3]);
        if (c.bytes[0] == 0x31 && (id == f.erase || id == f.check)) {
            return "its closing routine is its erase or its check";
        }
    }
    if (f.erase == f.check) {
        return "its erase and its check are one routine";
    }
    for (size_t i = 0; i < p.steps.size(); ++i) {
        const step& s = p.steps[i];
        if (s.bytes < 1 || s.bytes > ECUIO_DUMP_IMAGE_MAX) {
            return "an image is 1 byte to the image's bound";
        }
        if (s.address + s.bytes - 1 > most_of(s.address_bytes) ||
            s.bytes > most_of(s.size_bytes)) {
            return "an image doesn't fit its address_bytes and size_bytes";
        }
        for (size_t j = 0; j < i; ++j) {
            if (overlap(p.steps[j], s)) {
                return "two of its downloads share an address";
            }
        }
    }
    if (image_bytes(p) > ECUIO_DUMP_IMAGE_MAX) {
        return "its images add to more than a copy holds";
    }
    for (size_t i = 1; i < f.sectors.size(); ++i) {
        const sector& a = f.sectors[i - 1];
        if (a.address + a.bytes > f.sectors[i].address) {
            return "its sectors are in the order of their addresses, none "
                   "sharing one";
        }
    }
    for (const step& s : p.steps) {
        uint64_t covered = 0;
        for (const sector& c : f.sectors) {
            const bool inside =
                c.address >= s.address && c.address - s.address < s.bytes;
            if (inside && c.bytes > s.bytes - (c.address - s.address)) {
                return "a sector runs past the end of its download";
            }
            covered += inside ? c.bytes : 0;
        }
        if (covered != s.bytes) {
            return "its sectors don't cover each download whole";
        }
    }
    uint64_t sectors = 0;
    for (const sector& c : f.sectors) {
        sectors += c.bytes;
    }
    return sectors == image_bytes(p) ? boot_fault(p)
                                     : "a sector lies outside every download";
}

} // namespace ecuio_operation

#endif /* ECUIO_OPERATION_PLAN_H */
