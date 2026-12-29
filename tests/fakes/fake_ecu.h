
#ifndef ECUIO_TESTS_FAKE_ECU_H
#define ECUIO_TESTS_FAKE_ECU_H

#include "ecuio/j2534_ptypes.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fake_ecu {
constexpr uint8_t kPid04EngineLoad = 25;
constexpr uint8_t kPid05CoolantTemp = 60;
constexpr uint8_t kPid0CRpm[2] = {0x1F, 0x40};
constexpr uint8_t kPid0DSpeed = 0;
constexpr uint8_t kPid0FIat = 60;
constexpr uint8_t kPid10Maf[2] = {0x00, 0x64};
constexpr uint8_t kPid11Throttle = 20;
constexpr uint8_t kPid2FFuelLevel = 64;
constexpr uint8_t kPid42Volts[2] = {0x36, 0x30};
constexpr uint8_t kPid5COilTemp = 0x78;
constexpr uint8_t kPid7FRunTime[13] = {0x07, 0x00, 0x00, 0x0E, 0x10, 0x00, 0x00,
                                       0x03, 0x84, 0x00, 0x00, 0x00, 0x00};

struct CannedPid {
    uint8_t pid;
    uint8_t len;
    uint8_t data[7];
};
constexpr CannedPid kCannedPids[] = {
    {0x03, 2, {0x02, 0x00}},
    {0x06, 2, {0x82, 0x7D}},
    {0x07, 2, {0x7C, 0x83}},
    {0x08, 2, {0x81, 0x7B}},
    {0x09, 2, {0x7E, 0x84}},
    {0x0A, 1, {0x7F}},
    {0x0B, 1, {0x23}},
    {0x0E, 1, {0x98}},
    {0x12, 1, {0x04}},
    {0x13, 1, {0x33}},
    {0x14, 2, {0x5A, 0x82}},
    {0x15, 2, {0x8C, 0xFF}},
    {0x16, 2, {0x50, 0x80}},
    {0x17, 2, {0x8C, 0xFF}},
    {0x18, 2, {0x5C, 0x81}},
    {0x19, 2, {0x8A, 0xFF}},
    {0x1A, 2, {0x58, 0x7F}},
    {0x1B, 2, {0x8E, 0xFF}},
    {0x1C, 1, {0x06}},
    {0x1D, 1, {0x0F}},
    {0x1E, 1, {0x00}},
    {0x1F, 2, {0x02, 0x58}},
    {0x22, 2, {0x0E, 0xD5}},
    {0x23, 2, {0x03, 0xE8}},
    {0x24, 4, {0x80, 0x00, 0x50, 0x00}},
    {0x25, 4, {0x7F, 0x5C, 0x50, 0x00}},
    {0x26, 4, {0x80, 0xA4, 0x4F, 0x00}},
    {0x27, 4, {0x80, 0x00, 0x50, 0x00}},
    {0x28, 4, {0x7F, 0xAE, 0x50, 0x80}},
    {0x29, 4, {0x80, 0x52, 0x4F, 0x80}},
    {0x2A, 4, {0x80, 0x00, 0x50, 0x00}},
    {0x2B, 4, {0x80, 0x00, 0x50, 0x00}},
    {0x2C, 1, {0x1A}},
    {0x2D, 1, {0x80}},
    {0x2E, 1, {0x33}},
    {0x32, 2, {0xFE, 0x70}},
    {0x33, 1, {0x65}},
    {0x34, 4, {0x7F, 0x5C, 0x80, 0x0D}},
    {0x35, 4, {0x80, 0x00, 0x80, 0x00}},
    {0x36, 4, {0x80, 0xA4, 0x7F, 0xF3}},
    {0x37, 4, {0x80, 0x00, 0x80, 0x00}},
    {0x38, 4, {0x7F, 0xAE, 0x80, 0x0D}},
    {0x39, 4, {0x80, 0x52, 0x7F, 0xF3}},
    {0x3A, 4, {0x80, 0x00, 0x80, 0x00}},
    {0x3B, 4, {0x80, 0x00, 0x80, 0x00}},
    {0x3C, 2, {0x1A, 0xF4}},
    {0x3D, 2, {0x1A, 0x90}},
    {0x3E, 2, {0x15, 0xE0}},
    {0x3F, 2, {0x15, 0x7C}},
    {0x43, 2, {0x00, 0x40}},
    {0x44, 2, {0x80, 0x00}},
    {0x45, 1, {0x0D}},
    {0x46, 1, {0x3E}},
    {0x47, 1, {0x26}},
    {0x48, 1, {0x26}},
    {0x49, 1, {0x29}},
    {0x4A, 1, {0x14}},
    {0x4B, 1, {0x14}},
    {0x4C, 1, {0x12}},
    {0x4F, 4, {0x02, 0x08, 0x80, 0x19}},
    {0x50, 4, {0x28, 0x00, 0x00, 0x00}},
    {0x51, 1, {0x01}},
    {0x52, 1, {0x1A}},
    {0x53, 2, {0x4E, 0xE8}},
    {0x54, 2, {0xFF, 0x9C}},
    {0x55, 2, {0x81, 0x80}},
    {0x56, 2, {0x7E, 0x80}},
    {0x57, 2, {0x80, 0x80}},
    {0x58, 2, {0x7F, 0x80}},
    {0x59, 2, {0x03, 0xF2}},
    {0x5A, 1, {0x1A}},
    {0x5B, 1, {0xCC}},
    {0x5D, 2, {0x6E, 0x00}},
    {0x5E, 2, {0x00, 0x32}},
    {0x5F, 1, {0x0F}},
    {0x61, 1, {0x91}},
    {0x62, 1, {0x8F}},
    {0x63, 2, {0x01, 0xA4}},
    {0x64, 5, {0x8C, 0x9B, 0xB9, 0xD7, 0xE1}},
    {0x65, 2, {0x0B, 0x0A}},
    {0x66, 5, {0x03, 0x03, 0x20, 0x03, 0x10}},
    {0x67, 3, {0x03, 0x80, 0x7E}},
    {0x68, 7, {0x03, 0x41, 0x4B, 0, 0, 0, 0}},
    {0x7D, 1, {0x01}},
    {0x7E, 1, {0x02}},
    {0x8E, 1, {0x85}},
    {0xA2, 2, {0x01, 0xE0}},
    {0xA6, 4, {0x00, 0x01, 0xE2, 0x40}},
    {0xA9, 4, {0x01, 0x01, 0x00, 0x00}},
    {0xC8, 1, {0x12}},
};

inline const CannedPid* canned_pid(unsigned pid)
{
    for (const CannedPid& c : kCannedPids) {
        if (c.pid == pid) {
            return &c;
        }
    }
    return nullptr;
}

constexpr uint16_t kDid = 0x1E1C;
constexpr unsigned char kDidValue[2] = {0x12, 0x34};
constexpr uint16_t kLongDid = 0xF1A0;
constexpr unsigned long kLongDidLen = 200;
constexpr uint16_t kMaxDid = 0xF1A1;
constexpr unsigned long kMaxDidLen = 4092;
constexpr uint16_t kOverlongDid = 0xF1A2;
constexpr unsigned long kOverlongDidLen = ECUIO_PT_MSG_DATA_SIZE - 7;

constexpr char kVin[] = "ZZZFAKE11M0000001";
constexpr char kCalid[16] = "FAKECAL-01";
constexpr unsigned char kCvn[4] = {0xDE, 0xAD, 0xBE, 0xEF};
constexpr char kEcuName[20] = "FAKE-ECM";

constexpr size_t kReplyMax = 3 + kOverlongDidLen;

constexpr uint8_t kStoredDtcs[] = {0x03, 0x01, 0x04, 0x20, 0xC1, 0x00};
constexpr uint8_t kPendingDtcs[] = {0x01, 0x71, 0x40, 0x35, 0x90, 0x01};
constexpr uint8_t kPermanentDtcs[] = {0x04, 0x20};

constexpr uint8_t kMonitorsB = 0x07;
constexpr uint8_t kMonitorsC = 0xE5;

constexpr uint8_t kPid21MilKm[2] = {0x00, 0x2A};
constexpr uint8_t kPid30WarmUps = 20;
constexpr uint8_t kPid31ClearKm[2] = {0x04, 0xD2};
constexpr uint8_t kPid4DMilMin[2] = {0x00, 0x3C};
constexpr uint8_t kPid4EClearMin[2] = {0x0B, 0xB8};

constexpr uint8_t kFreezeDtc[2] = {0x03, 0x01};
constexpr uint8_t kFreeze03FuelSystems[2] = {0x02, 0x00};
constexpr uint8_t kFreeze04Load = 0xB3;
constexpr uint8_t kFreeze05Coolant = 130;
constexpr uint8_t kFreeze0CRpm[2] = {0x2E, 0xE0};
constexpr uint8_t kFreeze0DSpeed = 80;
constexpr uint8_t kFreeze13Sensors = 0x33;

struct Diagnostics {
    std::atomic<bool> cleared{false};
    std::atomic<bool> module_cleared{false};
    std::atomic<unsigned> code_reads{0};
    std::atomic<unsigned> clears{0};
    std::atomic<int> clear_nrc{0};
    std::atomic<bool> engine_off{false};
    std::atomic<int> speed_kmh{-1};
};

inline Diagnostics& diagnostics()
{
    static Diagnostics d;
    return d;
}

inline void reset_diagnostics()
{
    Diagnostics& d = diagnostics();
    d.cleared = false;
    d.module_cleared = false;
    d.code_reads = 0;
    d.clears = 0;
    d.clear_nrc = 0;
    d.engine_off = false;
    d.speed_kmh = -1;
}

inline std::atomic<uint32_t> (&withheld_pids())[8]
{
    static std::atomic<uint32_t> words[8] = {};
    return words;
}

inline bool withheld(unsigned pid)
{
    return pid <= 0xFF &&
           ((withheld_pids()[pid / 32].load() >> (pid % 32)) & 1u) != 0;
}

inline std::atomic<bool>& vin_withheld()
{
    static std::atomic<bool> on{false};
    return on;
}

inline std::atomic<bool>& pack_first_only()
{
    static std::atomic<bool> on{false};
    return on;
}

struct ModuleCode {
    uint32_t code;
    uint8_t status;
};
constexpr ModuleCode kModuleCodes[] = {
    {0x012800, 0x20}, {0xD12345, 0x24}, {0x9A011C, 0x89},
    {0x030100, 0x08}, {0x056311, 0x50},
};

enum class CodesMode : int {
    normal,
    refused,
    none,
    extended,
    many,
    no_count,
    silent,
    caused
};

inline std::atomic<int>& module_codes_mode()
{
    static std::atomic<int> mode{0};
    return mode;
}

inline CodesMode codes_mode_of(const char* text)
{
    static const char* const kNames[] = {"",         "refused", "none",
                                         "extended", "many",    "no-count",
                                         "silent",   "caused"};
    for (int i = 1; i < 8; ++i) {
        if (std::strcmp(text, kNames[i]) == 0) {
            return static_cast<CodesMode>(i);
        }
    }
    return CodesMode::normal;
}

inline bool answer_codes(const unsigned char* req, size_t req_len,
                         bool extended, unsigned char* out, size_t* out_len)
{
    if (req_len != 3 || req[0] != 0x19 || (req[1] != 0x01 && req[1] != 0x02)) {
        return false;
    }
    const CodesMode mode = static_cast<CodesMode>(module_codes_mode().load());
    const auto refuse = [&](unsigned char nrc) {
        out[0] = 0x7F;
        out[1] = 0x19;
        out[2] = nrc;
        *out_len = 3;
        return true;
    };
    if (mode == CodesMode::silent) {
        return false;
    }
    if (mode == CodesMode::refused) {
        return refuse(0x11);
    }
    if (mode == CodesMode::extended && !extended) {
        return refuse(0x7F);
    }
    if (mode == CodesMode::no_count && req[1] == 0x01) {
        return refuse(0x12);
    }
    size_t n = 0;
    unsigned held = 0;
    out[n++] = 0x59;
    out[n++] = req[1];
    out[n++] = 0xFF;
    const auto put = [&](uint32_t code, uint8_t status) {
        if ((status & req[2]) == 0) {
            return;
        }
        ++held;
        if (req[1] == 0x02) {
            out[n++] = static_cast<unsigned char>(code >> 16);
            out[n++] = static_cast<unsigned char>(code >> 8);
            out[n++] = static_cast<unsigned char>(code);
            out[n++] = status;
        }
    };
    if (mode == CodesMode::many) {
        for (uint32_t i = 0; i < 200; ++i) {
            put(0x010000 + i, 0x08);
        }
    } else if (mode != CodesMode::none && !diagnostics().module_cleared &&
               (mode != CodesMode::caused || diagnostics().code_reads++ > 0)) {
        for (const ModuleCode& c : kModuleCodes) {
            put(c.code, c.status);
        }
    }
    if (req[1] == 0x01) {
        out[n++] = 0x00;
        out[n++] = static_cast<unsigned char>(held >> 8);
        out[n++] = static_cast<unsigned char>(held);
    }
    *out_len = n;
    return true;
}

inline uint32_t reply_id(uint32_t tx)
{
    if (tx == 0x7DFu) {
        return 0x7E8u;
    }
    if (tx >= 0x7E0u && tx <= 0x7E7u) {
        return tx + 8;
    }
    if ((tx & 0xFFFF0000u) == 0x18DA0000u) {
        return 0x18DA0000u | ((tx & 0xFFu) << 8) | ((tx >> 8) & 0xFFu);
    }
    return 0;
}

inline const char* did_text(uint16_t did)
{
    switch (did) {
    case 0xF187:
        return "FAKE-PART-0001";
    case 0xF188:
        return "FAKE-SW-0001";
    case 0xF189:
        return "FAKE 1.0";
    case 0xF18A:
        return "FAKE SUPPLIER";
    case 0xF18C:
        return "FAKE-SERIAL-000001";
    case 0xF190:
        return vin_withheld().load() ? nullptr : kVin;
    case 0xF191:
        return "FAKE-HW-01";
    default:
        return nullptr;
    }
}

inline unsigned long did_length(uint16_t did)
{
    if (const char* text = did_text(did)) {
        return static_cast<unsigned long>(strlen(text));
    }
    switch (did) {
    case kDid:
        return sizeof(kDidValue);
    case kLongDid:
        return kLongDidLen;
    case kMaxDid:
        return kMaxDidLen;
    case kOverlongDid:
        return kOverlongDidLen;
    default:
        return 0;
    }
}

inline bool supports_pid(unsigned pid)
{
    if (withheld(pid)) {
        return false;
    }
    if (canned_pid(pid) != nullptr) {
        return true;
    }
    switch (pid) {
    case 0x60:
    case 0x80:
    case 0xA0:
    case 0xC0:
    case 0x00:
    case 0x01:
    case 0x04:
    case 0x05:
    case 0x0C:
    case 0x0D:
    case 0x0F:
    case 0x10:
    case 0x11:
    case 0x20:
    case 0x21:
    case 0x2F:
    case 0x30:
    case 0x31:
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x4D:
    case 0x4E:
    case 0x5C:
    case 0x7F:
        return true;
    default:
        return false;
    }
}

inline bool supports_freeze_pid(unsigned pid)
{
    if (diagnostics().cleared) {
        return pid == 0x02;
    }
    return pid == 0x02 || pid == 0x03 || pid == 0x04 || pid == 0x05 ||
           pid == 0x0C || pid == 0x0D || pid == 0x13;
}

inline void put_dtcs(uint8_t sid_pr, const uint8_t* dtcs, size_t n,
                     unsigned char* out, size_t* out_len)
{
    out[0] = sid_pr;
    out[1] = static_cast<unsigned char>(n / 2);
    if (n > 0) {
        memcpy(out + 2, dtcs, n);
    }
    *out_len = 2 + n;
}

inline void pid_bitmap(unsigned base, unsigned char* out)
{
    out[0] = out[1] = out[2] = out[3] = 0;
    for (unsigned k = 1; k <= 32; ++k) {
        const unsigned char bit =
            static_cast<unsigned char>(0x80u >> ((k - 1) % 8));
        if (supports_pid(base + k)) {
            out[(k - 1) / 8] =
                static_cast<unsigned char>(out[(k - 1) / 8] | bit);
        }
    }
}

inline bool put_dids(const unsigned char* req, size_t req_len,
                     unsigned char* out, size_t* out_len)
{
    size_t n = 1;
    out[0] = 0x62;
    for (size_t at = 1; at + 1 < req_len; at += 2) {
        const uint16_t did =
            static_cast<uint16_t>((req[at] << 8) | req[at + 1]);
        const unsigned long len = did_length(did);
        if (len == 0 || n + 2 + len > kReplyMax) {
            continue;
        }
        out[n++] = req[at];
        out[n++] = req[at + 1];
        const char* text = did_text(did);
        for (unsigned long i = 0; i < len; ++i) {
            out[n++] = (text != nullptr) ? static_cast<unsigned char>(text[i])
                       : (did == kDid)   ? kDidValue[i]
                                         : static_cast<unsigned char>(i & 0xFF);
        }
    }
    *out_len = n;
    return n > 1;
}

inline bool answer(const unsigned char* req, size_t req_len,
                   long unsupported_nrc, unsigned char* out, size_t* out_len)
{
    const auto refuse = [&](unsigned char fallback) {
        if (unsupported_nrc == 0) {
            return false;
        }
        out[0] = 0x7F;
        out[1] = req[0];
        out[2] = (unsupported_nrc < 0)
                     ? fallback
                     : static_cast<unsigned char>(unsupported_nrc);
        *out_len = 3;
        return true;
    };
    if (req[0] == 0x22 && req_len >= 3 && (req_len & 1u) == 1u) {
        if (!put_dids(req, req_len, out, out_len)) {
            return refuse(0x31);
        }
        return true;
    }
    Diagnostics& diag = diagnostics();
    const bool cleared = diag.cleared;
    if (req_len == 1) {
        switch (req[0]) {
        case 0x03:
            put_dtcs(0x43, kStoredDtcs, cleared ? 0 : sizeof(kStoredDtcs), out,
                     out_len);
            return true;
        case 0x07:
            put_dtcs(0x47, kPendingDtcs, cleared ? 0 : sizeof(kPendingDtcs),
                     out, out_len);
            return true;
        case 0x0A:
            put_dtcs(0x4A, kPermanentDtcs, sizeof(kPermanentDtcs), out,
                     out_len);
            return true;
        case 0x04: {
            const int nrc = diag.clear_nrc;
            if (nrc != 0) {
                out[0] = 0x7F;
                out[1] = 0x04;
                out[2] = static_cast<unsigned char>(nrc);
                *out_len = 3;
                return true;
            }
            diag.cleared = true;
            diag.clears.fetch_add(1);
            out[0] = 0x44;
            *out_len = 1;
            return true;
        }
        default:
            return false;
        }
    }
    if (req[0] == 0x02 && req_len == 3) {
        const uint8_t pid = req[1];
        if (req[2] != 0x00 || (pid != 0x00 && !supports_freeze_pid(pid))) {
            return refuse(0x12);
        }
        out[0] = 0x42;
        out[1] = pid;
        out[2] = 0x00;
        const auto put = [&](const uint8_t* v, size_t n) {
            memcpy(out + 3, v, n);
            *out_len = 3 + n;
        };
        const uint8_t none[2] = {0x00, 0x00};
        switch (pid) {
        case 0x00: {
            uint8_t bitmap[4] = {};
            for (unsigned k = 1; k <= 32; ++k) {
                if (supports_freeze_pid(k)) {
                    bitmap[(k - 1) / 8] = static_cast<uint8_t>(
                        bitmap[(k - 1) / 8] | (0x80u >> ((k - 1) % 8)));
                }
            }
            put(bitmap, sizeof(bitmap));
            break;
        }
        case 0x02:
            put(cleared ? none : kFreezeDtc, 2);
            break;
        case 0x03:
            put(kFreeze03FuelSystems, 2);
            break;
        case 0x04:
            put(&kFreeze04Load, 1);
            break;
        case 0x05:
            put(&kFreeze05Coolant, 1);
            break;
        case 0x0C:
            put(kFreeze0CRpm, 2);
            break;
        case 0x0D:
            put(&kFreeze0DSpeed, 1);
            break;
        case 0x13:
            put(&kFreeze13Sensors, 1);
            break;
        default:
            return false;
        }
        return true;
    }
    if (req[0] == 0x01 && req_len >= 3 && req_len <= 7) {
        size_t n = 1;
        out[0] = 0x41;
        for (size_t k = 1; k < req_len; ++k) {
            const unsigned char one[2] = {0x01, req[k]};
            unsigned char rec[kReplyMax];
            size_t m = 0;
            if (!supports_pid(req[k]) || !answer(one, 2, -1, rec, &m) ||
                m < 2 || rec[0] != 0x41 || n + m - 1 > kReplyMax) {
                continue;
            }
            memcpy(out + n, rec + 1, m - 1);
            n += m - 1;
            if (pack_first_only()) {
                break;
            }
        }
        if (n == 1) {
            return false;
        }
        *out_len = n;
        return true;
    }
    if (req_len != 2) {
        return false;
    }
    if (req[0] == 0x09) {
        const unsigned char* data = nullptr;
        size_t n = 0;
        switch (req[1]) {
        case 0x02:
            if (vin_withheld().load()) {
                return refuse(0x12);
            }
            data = reinterpret_cast<const unsigned char*>(kVin);
            n = sizeof(kVin) - 1;
            break;
        case 0x04:
            data = reinterpret_cast<const unsigned char*>(kCalid);
            n = sizeof(kCalid);
            break;
        case 0x06:
            data = kCvn;
            n = sizeof(kCvn);
            break;
        case 0x0A:
            data = reinterpret_cast<const unsigned char*>(kEcuName);
            n = sizeof(kEcuName);
            break;
        default:
            return refuse(0x12);
        }
        out[0] = 0x49;
        out[1] = req[1];
        out[2] = 0x01;
        memcpy(out + 3, data, n);
        *out_len = 3 + n;
        return true;
    }
    if (req[0] != 0x01) {
        return false;
    }
    const uint8_t pid = req[1];
    if (!supports_pid(pid)) {
        return refuse(0x12);
    }
    out[0] = 0x41;
    out[1] = pid;
    const auto put = [&](const uint8_t* v, size_t n) {
        memcpy(out + 2, v, n);
        *out_len = 2 + n;
    };
    const uint8_t zero[2] = {0x00, 0x00};
    switch (pid) {
    case 0x00:
    case 0x20:
    case 0x40:
    case 0x60:
    case 0x80:
    case 0xA0:
    case 0xC0:
        pid_bitmap(pid, out + 2);
        *out_len = 6;
        break;
    case 0x01:
    case 0x41: {
        const uint8_t stored = static_cast<uint8_t>(sizeof(kStoredDtcs) / 2);
        const uint8_t a = (pid == 0x41 || cleared)
                              ? 0x00
                              : static_cast<uint8_t>(0x80 | stored);
        const uint8_t status[4] = {a, kMonitorsB, kMonitorsC,
                                   cleared ? kMonitorsC
                                           : static_cast<uint8_t>(0x00)};
        put(status, sizeof(status));
        break;
    }
    case 0x21:
        put(cleared ? zero : kPid21MilKm, 2);
        break;
    case 0x30: {
        const uint8_t warm_ups = cleared ? 0 : kPid30WarmUps;
        put(&warm_ups, 1);
        break;
    }
    case 0x31:
        put(cleared ? zero : kPid31ClearKm, 2);
        break;
    case 0x4D:
        put(cleared ? zero : kPid4DMilMin, 2);
        break;
    case 0x4E:
        put(cleared ? zero : kPid4EClearMin, 2);
        break;
    case 0x04:
        put(&kPid04EngineLoad, 1);
        break;
    case 0x05:
        put(&kPid05CoolantTemp, 1);
        break;
    case 0x0C:
        put(diag.engine_off ? zero : kPid0CRpm, 2);
        break;
    case 0x0D: {
        const int kmh = diag.speed_kmh;
        const uint8_t moving = static_cast<uint8_t>(kmh < 0 ? 0 : kmh);
        put(kmh < 0 ? &kPid0DSpeed : &moving, 1);
        break;
    }
    case 0x0F:
        put(&kPid0FIat, 1);
        break;
    case 0x10:
        put(kPid10Maf, 2);
        break;
    case 0x11:
        put(&kPid11Throttle, 1);
        break;
    case 0x2F:
        put(&kPid2FFuelLevel, 1);
        break;
    case 0x42:
        put(kPid42Volts, 2);
        break;
    case 0x5C:
        put(&kPid5COilTemp, 1);
        break;
    case 0x7F:
        put(kPid7FRunTime, sizeof(kPid7FRunTime));
        break;
    default: {
        const CannedPid* c = canned_pid(pid);
        if (c == nullptr) {
            return false;
        }
        put(c->data, c->len);
        break;
    }
    }
    return true;
}
} // namespace fake_ecu

#endif
