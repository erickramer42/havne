#ifndef ECUIO_MONITORS_H
#define ECUIO_MONITORS_H

#include "ecuio/core.h"
#include "monitor_scaling.h"

#include <cstdint>
#include <cstring>

namespace ecuio_monitors {

constexpr uint8_t kService = 0x06;
constexpr uint8_t kPositive = 0x46;
constexpr uint32_t kRecordLen = 9;
constexpr uint32_t kBitmapLen = 6;
constexpr uint32_t kMidsMax = 248;
constexpr uint8_t kLastBitmap = 0xE0;

struct walk {
    uint8_t base = 0;
    bool listing = true;
    uint8_t mids[kMidsMax] = {};
    uint16_t count = 0;
    uint16_t next = 0;
};

inline bool finished(const walk& w)
{
    return !w.listing && w.next >= w.count;
}

inline uint8_t asked(const walk& w)
{
    return w.listing ? w.base : w.mids[w.next];
}

inline void request_of(const walk& w, uint8_t out[2])
{
    out[0] = kService;
    out[1] = asked(w);
}

inline uint32_t be16(const uint8_t* p)
{
    return (uint32_t{p[0]} << 8u) | uint32_t{p[1]};
}

inline bool take_bitmap(walk& w, const uint8_t* reply, uint32_t len)
{
    if (len < kBitmapLen || reply[0] != kPositive || reply[1] != w.base) {
        return false;
    }
    const uint32_t bits = (be16(reply + 2) << 16u) | be16(reply + 4);
    for (uint32_t k = 1; k < 32; ++k) {
        if (((bits >> (32u - k)) & 1u) != 0 && w.count < kMidsMax) {
            w.mids[w.count++] = static_cast<uint8_t>(w.base + k);
        }
    }
    if ((bits & 1u) != 0 && w.base < kLastBitmap) {
        w.base = static_cast<uint8_t>(w.base + 0x20u);
    } else {
        w.listing = false;
    }
    return true;
}

inline void bitmap_failed(walk& w)
{
    w.listing = false;
}

inline int32_t signed_of(uint32_t word)
{
    return word >= 0x8000u ? static_cast<int32_t>(word) - 0x10000
                           : static_cast<int32_t>(word);
}

inline bool not_completed_since_clear(const ecuio_monitor_test_t& t)
{
    return t.value == 0 && t.min == 0 && t.max == 0;
}

inline uint8_t verdict_of(const ecuio_monitor_test_t& t,
                          const ecuio_monitor_uas* uas)
{
    if (not_completed_since_clear(t)) {
        return ECUIO_MONITOR_VERDICT_NONE;
    }
    const bool plain = t.value < 0x8000u && t.min < 0x8000u && t.max < 0x8000u;
    if (uas == nullptr && !plain) {
        return ECUIO_MONITOR_VERDICT_NONE;
    }
    const bool is_signed = uas != nullptr && uas->is_signed;
    const int32_t v = is_signed ? signed_of(t.value) : int32_t{t.value};
    const int32_t lo = is_signed ? signed_of(t.min) : int32_t{t.min};
    const int32_t hi = is_signed ? signed_of(t.max) : int32_t{t.max};
    if (lo > hi) {
        return ECUIO_MONITOR_VERDICT_NONE;
    }
    return v >= lo && v <= hi ? ECUIO_MONITOR_VERDICT_PASS
                              : ECUIO_MONITOR_VERDICT_FAIL;
}

inline void fill_test(ecuio_monitor_test_t& t, const uint8_t* record)
{
    t = ecuio_monitor_test_t{};
    t.mid = record[0];
    t.tid = record[1];
    t.uas_id = record[2];
    t.value = static_cast<uint16_t>(be16(record + 3));
    t.min = static_cast<uint16_t>(be16(record + 5));
    t.max = static_cast<uint16_t>(be16(record + 7));
    const ecuio_monitor_uas* uas = ecuio_monitor_uas_find(t.uas_id);
    t.verdict = verdict_of(t, uas);
    if (uas == nullptr) {
        return;
    }
    const auto scaled = [uas](uint16_t raw) {
        const int32_t n = uas->is_signed ? signed_of(raw) : int32_t{raw};
        return static_cast<double>(n) * uas->scale + uas->offset;
    };
    t.flags = ECUIO_MONITOR_TEST_SCALED;
    t.scaled_value = scaled(t.value);
    t.scaled_min = scaled(t.min);
    t.scaled_max = scaled(t.max);
    const size_t n = std::strlen(uas->unit);
    std::memcpy(t.unit, uas->unit,
                n < ECUIO_MONITOR_UNIT_LEN ? n : ECUIO_MONITOR_UNIT_LEN - 1);
}

inline bool take_tests(uint8_t mid, const uint8_t* reply, uint32_t len,
                       ecuio_monitor_report_t& report)
{
    if (len < 1 + kRecordLen || reply[0] != kPositive ||
        (len - 1) % kRecordLen != 0) {
        return false;
    }
    for (uint32_t at = 1; at < len; at += kRecordLen) {
        if (reply[at] != mid) {
            return false;
        }
    }
    for (uint32_t at = 1; at < len; at += kRecordLen) {
        if (report.count >= ECUIO_MONITOR_TESTS_MAX) {
            report.flags |= ECUIO_MONITORS_TRUNCATED;
            break;
        }
        fill_test(report.tests[report.count++], reply + at);
    }
    return true;
}

constexpr uint32_t kOlderHead = 3;
constexpr uint32_t kOlderRecordLen = 5;
constexpr uint8_t kOlderMinimum = 0x80;

inline bool take_older_bitmap(walk& w, const uint8_t* reply, uint32_t len,
                              ecuio_monitor_report_t& report)
{
    if (len != kOlderHead + 4 || reply[0] != kPositive || reply[1] != w.base) {
        return false;
    }
    if (reply[2] != 0) {
        report.flags |= ECUIO_MONITORS_PARTIAL;
    }
    uint8_t bitmap[kBitmapLen] = {kPositive, w.base};
    std::memcpy(bitmap + 2, reply + kOlderHead, 4);
    return take_bitmap(w, bitmap, kBitmapLen);
}

inline void fill_older_test(ecuio_monitor_test_t& t, uint8_t test_id,
                            const uint8_t* record)
{
    t = ecuio_monitor_test_t{};
    t.mid = test_id;
    t.tid = static_cast<uint8_t>(record[0] & ~kOlderMinimum);
    t.value = static_cast<uint16_t>(be16(record + 1));
    const uint16_t limit = static_cast<uint16_t>(be16(record + 3));
    const bool minimum = (record[0] & kOlderMinimum) != 0;
    t.flags = ECUIO_MONITOR_TEST_OLDER;
    if (minimum) {
        t.min = limit;
        t.flags |= ECUIO_MONITOR_TEST_NO_MAX;
    } else {
        t.max = limit;
        t.flags |= ECUIO_MONITOR_TEST_NO_MIN;
    }
    const bool pass = minimum ? t.value >= limit : t.value <= limit;
    t.verdict = pass ? ECUIO_MONITOR_VERDICT_PASS : ECUIO_MONITOR_VERDICT_FAIL;
}

inline bool take_older_tests(uint8_t test_id, const uint8_t* reply,
                             uint32_t len, ecuio_monitor_report_t& report)
{
    if (len < kOlderHead || reply[0] != kPositive || reply[1] != test_id ||
        (len - kOlderHead) % kOlderRecordLen != 0) {
        return false;
    }
    if (reply[2] != 0) {
        report.flags |= ECUIO_MONITORS_PARTIAL;
    }
    for (uint32_t at = kOlderHead; at < len; at += kOlderRecordLen) {
        if (report.count >= ECUIO_MONITOR_TESTS_MAX) {
            report.flags |= ECUIO_MONITORS_TRUNCATED;
            break;
        }
        fill_older_test(report.tests[report.count++], test_id, reply + at);
    }
    return len > kOlderHead;
}

}

#endif
