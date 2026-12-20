
#ifndef ECUIO_TESTS_FAKE_ECUS_H
#define ECUIO_TESTS_FAKE_ECUS_H

#include "fake_ecu.h"
#include "sim/sim_flash.h"
#include "sim/sim_kernel.h"
#include "sim/sim_memory.h"
#include "sim/sim_security.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

namespace fake_ecu {
constexpr uint32_t kModuleRowsMax = 64;
constexpr uint32_t kModuleDataMax = 16;

struct ModuleRow {
    uint32_t rx;
    uint16_t did;
    uint8_t len;
    uint8_t data[kModuleDataMax];
};

struct ModuleTable {
    std::atomic<uint32_t> count{0};
    ModuleRow rows[kModuleRowsMax] = {};
};

inline ModuleTable& module_table()
{
    static ModuleTable table;
    return table;
}

constexpr uint32_t kEveryEcuAbsent = UINT32_MAX;
inline std::atomic<uint32_t>& absent_ecu()
{
    static std::atomic<uint32_t> rx{0};
    return rx;
}

inline int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

inline bool set_module_dids(const char* spec)
{
    ModuleTable& t = module_table();
    t.count.store(0, std::memory_order_release);
    if (spec == nullptr) {
        return true;
    }
    uint32_t n = 0;
    const char* s = spec;
    for (;;) {
        while (*s == ';' || *s == ' ') {
            ++s;
        }
        if (*s == '\0') {
            break;
        }
        if (n == kModuleRowsMax) {
            return false;
        }
        ModuleRow r{};
        int digits = 0;
        for (; hex_digit(*s) >= 0; ++s) {
            if (++digits > 8)
                return false;
            r.rx = (r.rx << 4) | static_cast<uint32_t>(hex_digit(*s));
        }
        if (digits == 0 || *s != ':')
            return false;
        ++s;
        uint32_t did = 0;
        digits = 0;
        for (; hex_digit(*s) >= 0; ++s) {
            if (++digits > 4)
                return false;
            did = (did << 4) | static_cast<uint32_t>(hex_digit(*s));
        }
        if (digits == 0 || *s != '=')
            return false;
        ++s;
        r.did = static_cast<uint16_t>(did);
        for (;;) {
            while (*s == ' ') {
                ++s;
            }
            if (*s == '\0' || *s == ';') {
                break;
            }
            const int hi = hex_digit(s[0]);
            const int lo = hex_digit(s[1]);
            if (hi < 0 || lo < 0 || r.len == kModuleDataMax)
                return false;
            r.data[r.len++] = static_cast<uint8_t>((hi << 4) | lo);
            s += 2;
        }
        if (r.len == 0)
            return false;
        t.rows[n++] = r;
    }
    t.count.store(n, std::memory_order_release);
    return true;
}

constexpr uint16_t kExtDid = 0xD200;
constexpr unsigned char kExtDidValue[2] = {0x1A, 0x2C};
constexpr uint32_t kSessionSlots = 8;

inline std::atomic<unsigned>& session_nrc()
{
    static std::atomic<unsigned> code{0};
    return code;
}

inline std::atomic<uint32_t> (&extended_ids()) [kSessionSlots] {
    static std::atomic<uint32_t> ids[kSessionSlots] = {};
    return ids;
}

inline std::atomic<uint32_t> (&programming_ids()) [kSessionSlots] {
    static std::atomic<uint32_t> ids[kSessionSlots] = {};
    return ids;
}

inline bool in_table(std::atomic<uint32_t> (&ids)[kSessionSlots], uint32_t rx)
{
    for (auto& s : ids) {
        if (s.load() == rx) {
            return true;
        }
    }
    return false;
}

inline void set_in_table(std::atomic<uint32_t> (&ids)[kSessionSlots],
                         uint32_t rx, bool on)
{
    if (on == in_table(ids, rx)) {
        return;
    }
    for (auto& s : ids) {
        uint32_t want = on ? 0 : rx;
        if (s.compare_exchange_strong(want, on ? rx : 0)) {
            return;
        }
    }
}

inline bool in_extended(uint32_t rx)
{
    return in_table(extended_ids(), rx);
}

inline bool in_programming(uint32_t rx)
{
    return in_table(programming_ids(), rx);
}

inline bool in_session(uint32_t rx)
{
    return in_extended(rx) || in_programming(rx);
}

inline void set_session(uint32_t rx, unsigned char session)
{
    set_in_table(extended_ids(), rx, session == 0x03);
    set_in_table(programming_ids(), rx, session == 0x02);
}

inline int64_t fake_now_us()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

constexpr int64_t kRebootUs = 1000000;

inline std::atomic<uint32_t>& rebooting_rx()
{
    static std::atomic<uint32_t> rx{0};
    return rx;
}

inline std::atomic<int64_t>& reboot_until_us()
{
    static std::atomic<int64_t> until{0};
    return until;
}

inline void reset_sessions()
{
    reboot_until_us().store(0);
    for (auto& s : extended_ids()) {
        s.store(0);
    }
    for (auto& s : programming_ids()) {
        s.store(0);
    }
}

constexpr uint16_t kGatedDid = ECUIO_SIM_GATED_DID;

inline std::atomic<unsigned>& security_delay_ms()
{
    static std::atomic<unsigned> ms{0};
    return ms;
}

inline std::atomic<bool>& security_strict()
{
    static std::atomic<bool> strict{false};
    return strict;
}

struct SecuritySlot {
    uint32_t rx = 0;
    ecuio_sim_security state;
    ecuio_sim_memory memory;
    ecuio_sim_kernel kernel;
    ecuio_sim_flash flash;
    bool corrupted = false;
    bool checked = false;
};

struct SecurityTable {
    std::mutex m;
    SecuritySlot slots[kSessionSlots];
    ecuio_sim_memory_faults memory;
    bool kernel = false;
    ecuio_sim_kernel_faults kernel_faults;
    bool flash = false;
    ecuio_sim_flash_faults flash_faults;
    char flash_file[512] = {};
    uint32_t corrupt_block = 0;
    bool corrupt_passes = false;
    bool readback_silent = false;
};

inline SecurityTable& security_table()
{
    static SecurityTable table;
    return table;
}

inline SecuritySlot* slot_of(SecurityTable& t, uint32_t rx, bool take)
{
    for (SecuritySlot& s : t.slots) {
        if (s.rx == rx) {
            return &s;
        }
    }
    for (SecuritySlot& s : t.slots) {
        if (take && s.rx == 0) {
            s.rx = rx;
            s.memory.vin = kVin;
            return &s;
        }
    }
    return nullptr;
}

inline ecuio_sim_security* security_of(SecurityTable& t, uint32_t rx, bool take)
{
    SecuritySlot* s = slot_of(t, rx, take);
    return s != nullptr ? &s->state : nullptr;
}

inline void reset_security()
{
    SecurityTable& t = security_table();
    const std::lock_guard<std::mutex> lock(t.m);
    for (SecuritySlot& s : t.slots) {
        s = SecuritySlot{};
    }
}

inline bool set_memory_faults(const char* spec)
{
    ecuio_sim_memory_faults f;
    char why[256];
    if (spec != nullptr && spec[0] != '\0' &&
        !ecuio_sim_parse_memory(spec, strlen(spec), &f, why, sizeof why)) {
        return false;
    }
    SecurityTable& t = security_table();
    const std::lock_guard<std::mutex> lock(t.m);
    t.memory = f;
    return true;
}

inline bool set_kernel(const char* spec)
{
    bool on = false;
    ecuio_sim_kernel_faults f;
    if (spec != nullptr && spec[0] != '\0' &&
        !ecuio_sim_parse_kernel(spec, strlen(spec), &on, &f)) {
        return false;
    }
    SecurityTable& t = security_table();
    const std::lock_guard<std::mutex> lock(t.m);
    t.kernel = on;
    t.kernel_faults = f;
    return true;
}

inline bool set_flash(const char* spec)
{
    bool on = false;
    ecuio_sim_flash_faults f;
    if (spec != nullptr && spec[0] != '\0' &&
        !ecuio_sim_parse_flash(spec, strlen(spec), &on, &f)) {
        return false;
    }
    SecurityTable& t = security_table();
    const std::lock_guard<std::mutex> lock(t.m);
    t.flash = on;
    t.flash_faults = f;
    return true;
}

inline void set_flash_memory(const char* path, const char* corrupt,
                             bool readback_silent)
{
    char* end = nullptr;
    const auto corrupt_block =
        static_cast<uint32_t>(strtoul(corrupt, &end, 10));
    SecurityTable& t = security_table();
    const std::lock_guard<std::mutex> lock(t.m);
    const size_t n = path != nullptr ? strlen(path) : 0;
    if (n < sizeof t.flash_file) {
        memcpy(t.flash_file, n != 0 ? path : "", n + 1);
    }
    t.corrupt_block = corrupt_block;
    t.corrupt_passes = strcmp(end, ",pass") == 0;
    t.readback_silent = readback_silent;
}

inline void flash_memory_load(const SecurityTable& t, ecuio_sim_memory& m)
{
    std::FILE* f =
        t.flash_file[0] != 0 ? std::fopen(t.flash_file, "rb") : nullptr;
    if (f == nullptr) {
        return;
    }
    std::vector<uint8_t> code(ECUIO_SIM_MEMORY_CODE_BYTES);
    if (std::fread(code.data(), 1, code.size(), f) == code.size()) {
        m.code.swap(code);
    }
    std::fclose(f);
}

inline void flash_memory_save(const SecurityTable& t, const ecuio_sim_memory& m)
{
    std::FILE* f =
        t.flash_file[0] != 0 ? std::fopen(t.flash_file, "wb") : nullptr;
    if (f != nullptr) {
        (void)std::fwrite(m.code.data(), 1, m.code.size(), f);
        std::fclose(f);
    }
}

inline void flash_kept(SecurityTable& t, SecuritySlot& s, const uint8_t* req,
                       uint32_t n, uint8_t* out, size_t out_len)
{
    s.checked = s.checked || (req[0] == 0x31 && out_len == 5 && out[0] == 0x71);
    if (req[0] == 0x31 && n >= 4 && out_len == 5 && out[0] == 0x71 &&
        s.corrupted && !t.corrupt_passes) {
        s.flash.valid = false;
        out[4] = ECUIO_SIM_FLASH_FAILED;
    }
    if (req[0] == 0x36 && out_len == 2 && out[0] == 0x76 &&
        s.flash.blocks == t.corrupt_block) {
        const uint32_t at =
            s.flash.next - (n - 2) - ECUIO_SIM_MEMORY_CODE_ADDRESS;
        s.memory.code[at] = static_cast<uint8_t>(s.memory.code[at] ^ 0xFF);
        s.corrupted = true;
    }
    if (out_len != 0 && out[0] != 0x7F) {
        flash_memory_save(t, s.memory);
    }
}

inline bool flash_answer(uint32_t rx, const unsigned char* req, size_t req_len,
                         unsigned char* out, size_t* out_len)
{
    SecurityTable& t = security_table();
    const std::lock_guard<std::mutex> guard(t.m);
    SecuritySlot* slot = slot_of(t, rx, t.flash);
    if (slot == nullptr || !t.flash) {
        return false;
    }
    if (!slot->flash.on) {
        if (!ecuio_sim_flash_arm(slot->flash, slot->memory, t.flash_faults)) {
            return false;
        }
        flash_memory_load(t, slot->memory);
        slot->corrupted = false;
        slot->checked = false;
    }
    const uint32_t n = static_cast<uint32_t>(req_len);
    if (n == 2 && req[0] == 0x11) {
        ecuio_sim_flash_end(slot->flash);
        ecuio_sim_flash_restart(slot->flash);
        return false;
    }
    if (!ecuio_sim_flash_service(slot->flash, req, n)) {
        return false;
    }
    *out_len = ecuio_sim_flash_answer(slot->flash, slot->memory, slot->state,
                                      in_programming(rx), req, n, out,
                                      slot->kernel.running);
    flash_kept(t, *slot, req, n, out, *out_len);
    return true;
}

inline bool readback_silenced(uint32_t rx, const unsigned char* req,
                              size_t req_len)
{
    SecurityTable& t = security_table();
    const std::lock_guard<std::mutex> guard(t.m);
    const SecuritySlot* slot = slot_of(t, rx, false);
    return slot != nullptr && slot->checked && t.readback_silent &&
           req_len >= 1 && req[0] == 0x36;
}

inline void security_between(uint32_t rx)
{
    if (!security_strict().load()) {
        return;
    }
    SecurityTable& t = security_table();
    const std::lock_guard<std::mutex> guard(t.m);
    ecuio_sim_security* s = security_of(t, rx, false);
    if (s != nullptr) {
        s->strict = true;
        ecuio_sim_security_between(*s);
    }
}

inline size_t security_answer(uint32_t rx, const unsigned char* req,
                              size_t req_len, bool lock, unsigned char* out)
{
    static_assert(ECUIO_SIM_MEMORY_REPLY_MAX <= kReplyMax,
                  "a memory read's longest reply fits the fakes' answer");
    const bool access = req_len >= 1 && req[0] == 0x27;
    const bool memory = req_len >= 1 && ecuio_sim_memory_service(req[0]);
    const uint16_t did = req_len == 3 && req[0] == 0x22
                             ? static_cast<uint16_t>((req[1] << 8) | req[2])
                             : 0;
    const bool gated = did == kGatedDid;
    const bool ident =
        did == ECUIO_SIM_HARDWARE_DID || did == ECUIO_SIM_SOFTWARE_DID;
    const bool helper = req_len >= 1 && (req[0] == 0x34 || req[0] == 0x31);
    if (!lock && !access && !gated && !memory && !ident && !helper) {
        return 0;
    }
    SecurityTable& t = security_table();
    const std::lock_guard<std::mutex> guard(t.m);
    SecuritySlot* slot = slot_of(t, rx, !lock);
    if (slot == nullptr) {
        return 0;
    }
    ecuio_sim_security* s = &slot->state;
    if (lock) {
        ecuio_sim_security_lock(*s);
        ecuio_sim_flash_end(slot->flash);
        ecuio_sim_memory_end(slot->memory);
        ecuio_sim_kernel_end(slot->kernel);
        return 0;
    }
    slot->kernel.on = t.kernel;
    slot->kernel.faults = t.kernel_faults;
    if (req_len >= 1 && ecuio_sim_kernel_service(slot->kernel, req)) {
        return ecuio_sim_kernel_answer(slot->kernel, *s, in_programming(rx),
                                       req, static_cast<uint32_t>(req_len),
                                       out);
    }
    if (helper) {
        return 0;
    }
    if (gated) {
        return ecuio_sim_security_did(*s, in_session(rx), out);
    }
    slot->memory.faults = t.memory;
    if (ident) {
        return ecuio_sim_memory_did(slot->memory, in_session(rx), did, out);
    }
    if (memory && slot->kernel.on && !slot->kernel.running &&
        in_programming(rx) && s->unlocked != 0 &&
        ecuio_sim_memory_asks_code(req, static_cast<uint32_t>(req_len))) {
        out[0] = 0x7F;
        out[1] = req[0];
        out[2] = 0x7F;
        return 3;
    }
    if (memory) {
        const uint32_t n = ecuio_sim_memory_answer(
            slot->memory, *s, in_session(rx), req,
            static_cast<uint32_t>(req_len), out, in_programming(rx));
        if (req[0] == 0x37 && n == 1 && out[0] == 0x77) {
            ecuio_sim_kernel_upload_done(slot->kernel);
        }
        return n;
    }
    const unsigned ms = security_delay_ms().load();
    const int64_t now = fake_now_us();
    return ecuio_sim_security_answer(
        *s, in_session(rx),
        ms != 0 ? static_cast<int64_t>(ms) * 1000 : ECUIO_SIM_SECURITY_DELAY_US,
        now, req, static_cast<uint32_t>(req_len), out);
}

inline bool answer_for(uint32_t rx, const unsigned char* req, size_t req_len,
                       long unsupported_nrc, unsigned char* out,
                       size_t* out_len)
{
    const uint32_t absent = absent_ecu().load(std::memory_order_acquire);
    if (absent == kEveryEcuAbsent || (rx != 0 && rx == absent) ||
        (rx == rebooting_rx().load() && fake_now_us() < reboot_until_us())) {
        return false;
    }
    const ModuleTable& t = module_table();
    const uint32_t n = t.count.load(std::memory_order_acquire);
    bool module = false;
    for (uint32_t i = 0; i < n; ++i) {
        const ModuleRow& r = t.rows[i];
        if (r.rx != rx) {
            continue;
        }
        module = true;
        if (req_len == 3 && req[0] == 0x22 &&
            r.did == static_cast<uint16_t>((req[1] << 8) | req[2])) {
            out[0] = 0x62;
            out[1] = req[1];
            out[2] = req[2];
            memcpy(out + 3, r.data, r.len);
            *out_len = 3u + r.len;
            return true;
        }
    }
    if (!module && !(req_len >= 1 && req[0] == 0x27)) {
        security_between(rx);
    }
    if (!module && readback_silenced(rx, req, req_len)) {
        return false;
    }
    if (!module && flash_answer(rx, req, req_len, out, out_len)) {
        return *out_len != 0;
    }
    if (req_len == 2 && req[0] == 0x3E) {
        if (req[1] != 0x00) {
            return false;
        }
        out[0] = 0x7E;
        out[1] = 0x00;
        *out_len = 2;
        return true;
    }
    if (req_len == 2 && req[0] == 0x11 && (req[1] & 0x7F) == 0x01 &&
        !module) {
        set_session(rx, 0x01);
        rebooting_rx().store(rx);
        reboot_until_us().store(fake_now_us() + kRebootUs);
        (void)security_answer(rx, req, req_len, true, out);
        if (req[1] == 0x81) {
            return false;
        }
        out[0] = 0x51;
        out[1] = 0x01;
        *out_len = 2;
        return true;
    }
    if (req_len == 2 && req[0] == 0x10 && req[1] == 0x82 && !module) {
        set_session(rx, 0x02);
        (void)security_answer(rx, req, req_len, true, out);
        return false;
    }
    if (req_len == 2 && req[0] == 0x10) {
        if (req[1] == 0x01 || ((req[1] == 0x03 || req[1] == 0x02) && !module)) {
            set_session(rx, req[1]);
            (void)security_answer(rx, req, req_len, true, out);
            const unsigned char ok[6] = {0x50, req[1], 0x00, 0x32, 0x01, 0xF4};
            memcpy(out, ok, sizeof ok);
            *out_len = sizeof ok;
            return true;
        }
        const unsigned code = session_nrc().load();
        out[0] = 0x7F;
        out[1] = 0x10;
        out[2] = code != 0 ? static_cast<unsigned char>(code) : 0x12;
        *out_len = 3;
        return true;
    }
    if (!module) {
        const size_t secured = security_answer(rx, req, req_len, false, out);
        if (secured != 0) {
            *out_len = secured;
            return true;
        }
        if (req_len == 3 && req[0] == 0x19) {
            return answer_codes(req, req_len, in_extended(rx), out, out_len);
        }
        if (req_len == 3 && req[0] == 0x22 &&
            static_cast<uint16_t>((req[1] << 8) | req[2]) == kExtDid &&
            in_extended(rx)) {
            out[0] = 0x62;
            out[1] = req[1];
            out[2] = req[2];
            memcpy(out + 3, kExtDidValue, sizeof kExtDidValue);
            *out_len = 3 + sizeof kExtDidValue;
            return true;
        }
        return answer(req, req_len, unsupported_nrc, out, out_len);
    }
    if (req_len == 0 || unsupported_nrc == 0) {
        return false;
    }
    out[0] = 0x7F;
    out[1] = req[0];
    out[2] = unsupported_nrc > 0 ? static_cast<unsigned char>(unsupported_nrc)
             : req[0] == 0x22    ? 0x31
                                 : 0x11;
    *out_len = 3;
    return true;
}
} // namespace fake_ecu

#endif
