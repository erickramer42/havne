
#ifndef ECUIO_TESTS_FAKE_ELM327_H
#define ECUIO_TESTS_FAKE_ELM327_H

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "fake_ecus.h"
#include "fake_elm327_knobs.h"
#include "fake_elm327_legacy.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace fake_elm327 {
constexpr char kStnVersion[] = "STN2255 v9.9.9";
constexpr uint32_t kVbattMv = 13800;
constexpr int64_t kLateResetMs = 300;

inline int64_t steady_us()
{
    return static_cast<int64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

class adapter
{
public:
    knobs k;

    static constexpr uint32_t kRecordDepth = 96;
    char recorded[kRecordDepth][24] = {};
    int64_t request_us[kRecordDepth] = {};
    uint32_t request_st_ms[kRecordDepth] = {};
    uint8_t request_sid[kRecordDepth] = {};
    uint32_t commands = 0;
    uint32_t requests = 0;
    static constexpr uint32_t kReadDepth = 64;
    int64_t read_us[kReadDepth] = {};
    uint32_t read_st_ms[kReadDepth] = {};
    uint32_t reads = 0;
    uint32_t lates_heard = 0;
    uint32_t battery_reads = 0;
    uint32_t packs = 0;
    uint32_t resets = 0;
    uint32_t bare_crs = 0;
    uint32_t service04 = 0;
    uint32_t exact04 = 0;
    uint32_t speed_before_04 = 0;
    uint32_t stops = 0;
    uint8_t last_stop = 0;
    uint32_t interrupts = 0;
    int64_t monitor_us = 0;
    int64_t stop_us = 0;
    int64_t first_stop_us = 0;
    int64_t monitor_after_stop_us = 0;
    int64_t second_stop_us = 0;

    void clear()
    {
        settings_defaults();
        protocol_ = '0';
        head_ = tail_ = 0;
        in_len_ = 0;
        commands = requests = packs = resets = bare_crs = stops = reads = 0;
        service04 = exact04 = speed_before_04 = lates_heard = 0;
        for (late_reply& l : late_) {
            l.len = 0;
        }
        last_stop = 0;
        interrupts = 0;
        monitor_us = stop_us = first_stop_us = monitor_after_stop_us = 0;
        second_stop_us = 0;
        held_ = late_reset_ = owe_late_ = false;
        busy_until_ = 0;
        k = knobs{};
    }

    bool monitoring() const { return monitoring_; }

    void bus(uint32_t id, const uint8_t* m, size_t len, int64_t now_us)
    {
        if (monitoring_ && !k.hung && passes(id)) {
            message(id, m, len, now_us, k.monitor_eats_cfs);
        }
    }

    void buffer_full(int64_t now_us)
    {
        if (!monitoring_ || k.hung) {
            return;
        }
        text_line("BUFFER FULL", now_us);
        if (k.full_ends_monitor) {
            monitoring_ = false;
            end_line(now_us);
            prompt(now_us);
        }
    }

    void end_monitor(const char* word, int64_t now_us)
    {
        if (!monitoring_) {
            return;
        }
        monitoring_ = false;
        if (word != nullptr) {
            text_line(word, now_us);
        }
        end_line(now_us);
        prompt(now_us);
    }

    const char* command(uint32_t i) const
    {
        return (i < commands && i < kRecordDepth) ? recorded[i] : "";
    }

    uint32_t count(const char* prefix) const
    {
        uint32_t n = 0;
        const size_t len = strlen(prefix);
        for (uint32_t i = 0; i < commands && i < kRecordDepth; ++i) {
            n += strncmp(recorded[i], prefix, len) == 0 ? 1 : 0;
        }
        return n;
    }

    void link_opened(int64_t now_us)
    {
        (void)now_us;
        if (!k.stale_banner) {
            return;
        }
        k.stale_banner = false;
        reply(k.version, kHeld);
        held_ = true;
        late_reset_ = true;
    }

    void from_host(const uint8_t* data, size_t n, int64_t now_us)
    {
        if (held_) {
            for (size_t i = head_; i != tail_; i = (i + 1) % kOutDepth) {
                if (due_[i] == kHeld) {
                    due_[i] = now_us;
                }
            }
            held_ = false;
        }
        for (size_t i = 0; i < n; ++i) {
            const char c = static_cast<char>(data[i]);
            if (monitoring_) {
                ++stops;
                last_stop = data[i];
                stop_us = now_us;
                if (first_stop_us == 0) {
                    first_stop_us = now_us;
                } else if (second_stop_us == 0) {
                    second_stop_us = now_us;
                }
                if (!k.hung && k.stop_resets) {
                    k.stop_resets = false;
                    spontaneous_reset(now_us);
                } else if (!k.hung) {
                    monitoring_ = false;
                    reply("STOPPED", now_us);
                }
                continue;
            }
            if (k.input_stops && reply_due(now_us)) {
                ++interrupts;
                while (tail_ != head_ && due_[before(tail_)] > now_us) {
                    tail_ = before(tail_);
                }
                in_len_ = 0;
                reply("STOPPED", now_us);
                return;
            }
            if (echo_ && c != '\r') {
                put(&data[i], 1, now_us);
            }
            if (c == '\r') {
                if (echo_) {
                    end_line(now_us);
                }
                in_[in_len_] = '\0';
                run(now_us);
                in_len_ = 0;
            } else if (c != '\n' && in_len_ + 1 < sizeof(in_)) {
                in_[in_len_++] = c;
            }
        }
    }

    size_t to_host(uint8_t* out, size_t cap, int64_t now_us)
    {
        size_t n = 0;
        while (n < cap && head_ != tail_ && due_[head_] <= now_us) {
            out[n++] = out_[head_];
            head_ = (head_ + 1) % kOutDepth;
        }
        return n;
    }

    int64_t next_due_us() const
    {
        return (head_ != tail_) ? due_[head_] : INT64_MAX;
    }

    void drop_output() { head_ = tail_ = 0; }

    void spontaneous_reset(int64_t now_us)
    {
        settings_defaults();
        end_line(now_us);
        end_line(now_us);
        text_line(k.version, now_us);
        end_line(now_us);
        prompt(now_us);
    }

private:
    static constexpr size_t kOutDepth = 1u << 16;
    static constexpr int64_t kHeld = INT64_MAX - 1;
    bool held_ = false;
    bool late_reset_ = false;
    uint8_t out_[kOutDepth] = {};
    int64_t due_[kOutDepth] = {};
    size_t head_ = 0;
    size_t tail_ = 0;
    char in_[64] = {};
    size_t in_len_ = 0;
    uint8_t answer_[fake_ecu::kReplyMax] = {};
    struct late_reply {
        uint8_t bytes[fake_ecu::kReplyMax] = {};
        size_t len = 0;
        uint32_t rx = 0;
        int64_t due = 0;
    };
    static constexpr size_t kLateDepth = 4;
    late_reply late_[kLateDepth];
    bool owe_late_ = false;

    bool searched_ = false;
    bool bus_init_ = false;

    void legacy_text_line(const legacy_line& l, int64_t at)
    {
        char line[64];
        size_t n = 0;
        const size_t from = headers_ ? 0 : 3;
        const size_t to = headers_ ? l.n : l.n - 1;
        for (size_t i = from; i < to; ++i) {
            n += static_cast<size_t>(
                snprintf(line + n, sizeof(line) - n,
                         spaces_ && i + 1 < to ? "%02X " : "%02X", l.b[i]));
        }
        line[n] = '\0';
        text_line(line, at);
    }

    void legacy_request(const uint8_t* req, size_t len, int64_t at)
    {
        if (protocol_ != k.bus) {
            reply(legacy_kline(protocol_) ? "BUS INIT: ...ERROR"
                  : legacy_bus(protocol_) ? "NO DATA"
                                          : "UNABLE TO CONNECT",
                  at);
            return;
        }
        if (legacy_kline(protocol_) && !bus_init_) {
            text_line("BUS INIT: ...OK", at);
            bus_init_ = true;
        }
        size_t n = 0;
        if (k.no_data ||
            !fake_ecu::answer_for(0x7E8, req, len, k.unsupported_nrc, answer_,
                                  &n) ||
            !legacy_reply(
                protocol_, kLegacyEngine, answer_, n,
                [&](const legacy_line& l) { legacy_text_line(l, at); })) {
            reply("NO DATA", at);
            return;
        }
        end_line(at);
        prompt(at);
    }

    bool echo_ = true;
    bool linefeeds_ = false;
    bool spaces_ = true;
    bool headers_ = false;
    bool dlc_ = false;
    bool cfc_ = true;
    char protocol_ = '0';
    uint32_t sh_ = 0x7DF;
    uint8_t cp_ = 0x18;
    bool cra_set_ = false;
    uint32_t cra_ = 0;
    bool cfm_set_ = false;
    uint32_t cf_ = 0;
    uint32_t cm_ = 0;
    bool monitoring_ = false;
    int64_t busy_until_ = 0;
    uint32_t st_ms_ = 200;
    static constexpr uint32_t kNoCount = UINT32_MAX;
    uint32_t lines_left_ = kNoCount;

    bool line_room()
    {
        if (lines_left_ == kNoCount) {
            return true;
        }
        if (lines_left_ == 0) {
            return false;
        }
        --lines_left_;
        return true;
    }

    void settings_defaults()
    {
        monitoring_ = false;
        echo_ = true;
        linefeeds_ = false;
        spaces_ = true;
        headers_ = false;
        dlc_ = false;
        cfc_ = true;
        sh_ = 0x7DF;
        cp_ = 0x18;
        cra_set_ = cfm_set_ = false;
        st_ms_ = 200;
        searched_ = bus_init_ = false;
    }

    bool ext29() const { return protocol_ == '7' || protocol_ == '9'; }

    static size_t before(size_t i) { return (i + kOutDepth - 1) % kOutDepth; }

    bool reply_due(int64_t now_us) const
    {
        return head_ != tail_ && due_[before(tail_)] > now_us;
    }

    bool passes(uint32_t id) const
    {
        return !cra_set_ ? (!cfm_set_ || (id & cm_) == (cf_ & cm_))
                         : id == cra_;
    }

    void put(const void* bytes, size_t n, int64_t at)
    {
        const uint8_t* b = static_cast<const uint8_t*>(bytes);
        for (size_t i = 0; i < n; ++i) {
            const size_t next = (tail_ + 1) % kOutDepth;
            if (next == head_) {
                return;
            }
            out_[tail_] = b[i];
            due_[tail_] = at;
            tail_ = next;
        }
    }

    void end_line(int64_t at)
    {
        put("\r", 1, at);
        if (linefeeds_) {
            put("\n", 1, at);
        }
    }

    void text_line(const char* text, int64_t at)
    {
        put(text, strlen(text), at);
        end_line(at);
    }

    void prompt(int64_t at) { put(">", 1, at); }

    const char* battery(const char* own)
    {
        ++battery_reads;
        if (k.vbatt_sag != nullptr && k.vbatt_sag_at != 0 &&
            battery_reads >= k.vbatt_sag_at) {
            return k.vbatt_sag;
        }
        return k.vbatt != nullptr ? k.vbatt : own;
    }

    void reply(const char* text, int64_t at)
    {
        text_line(text, at);
        end_line(at);
        prompt(at);
    }

    static int hex(char c)
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    }

    static bool all_hex(const char* s, size_t n)
    {
        for (size_t i = 0; i < n; ++i) {
            if (hex(s[i]) < 0) {
                return false;
            }
        }
        return n > 0;
    }

    static long long hex_value(const char* s, size_t n)
    {
        if (n == 0) {
            return -1;
        }
        long long v = 0;
        for (size_t i = 0; i < n; ++i) {
            const int d = hex(s[i]);
            if (d < 0) {
                return -1;
            }
            v = (v << 4) | d;
        }
        return v;
    }

    void record(const char* cmd)
    {
        if (strncmp(cmd, "04", 2) == 0) {
            ++service04;
            exact04 += cmd[2] == '\0' ? 1 : 0;
        } else if (service04 == 0 && strncmp(cmd, "010C", 4) == 0) {
            ++speed_before_04;
        }
        if (commands < kRecordDepth) {
            char* out = recorded[commands];
            size_t i = 0;
            for (; cmd[i] != '\0' && i + 1 < sizeof(recorded[commands]); ++i) {
                out[i] = cmd[i];
            }
            out[i] = '\0';
        }
        ++commands;
    }

    void run(int64_t now)
    {
        char cmd[64];
        size_t n = 0;
        for (size_t i = 0; i < in_len_ && n + 1 < sizeof(cmd); ++i) {
            char c = in_[i];
            if (c == ' ') {
                continue;
            }
            if (c >= 'a' && c <= 'z') {
                c = static_cast<char>(c - 'a' + 'A');
            }
            cmd[n++] = c;
        }
        cmd[n] = '\0';
        if (n == 0) {
            ++bare_crs;
            prompt(now);
            return;
        }
        record(cmd);
        if (k.stopped_once != nullptr && strcmp(cmd, k.stopped_once) == 0) {
            k.stopped_once = nullptr;
            reply("STOPPED", now);
            return;
        }
        if (k.refuse != nullptr && strcmp(cmd, k.refuse) == 0) {
            reply("?", now);
            return;
        }
        if (strncmp(cmd, "AT", 2) == 0) {
            at_command(cmd + 2, n - 2, now);
        } else if (strncmp(cmd, "ST", 2) == 0) {
            st_command(cmd + 2, now);
        } else if (all_hex(cmd, n)) {
            request(cmd, n, now);
        } else {
            reply("?", now);
        }
    }

    void at_command(const char* c, size_t n, int64_t now)
    {
        const auto is = [&](const char* name) { return strcmp(c, name) == 0; };
        const auto flag = [&](const char* name, bool* v) {
            const size_t len = strlen(name);
            if (n == len + 1 && strncmp(c, name, len) == 0 &&
                (c[len] == '0' || c[len] == '1')) {
                *v = c[len] == '1';
                return true;
            }
            return false;
        };
        bool ignored = false;
        if (is("Z") || is("WS")) {
            ++resets;
            settings_defaults();
            const int64_t at = late_reset_ ? now + kLateResetMs * 1000 : now;
            late_reset_ = false;
            if (k.reset_ok) {
                reply("OK", at);
                return;
            }
            end_line(at);
            end_line(at);
            reply(k.version, at);
            return;
        }
        if (is("MA")) {
            monitoring_ = true;
            monitor_us = now;
            if (first_stop_us != 0 && monitor_after_stop_us == 0) {
                monitor_after_stop_us = now;
            }
        } else if (is("I")) {
            reply(k.version, now);
        } else if (is("RV")) {
            char v[16];
            snprintf(v, sizeof(v), "%u.%uV", kVbattMv / 1000,
                     (kVbattMv % 1000) / 100);
            reply(battery(v), now);
        } else if (is("PPS")) {
            char line[64];
            snprintf(line, sizeof(line),
                     "28:FF F  29:FF F  2A:%02X %c  2B:02 F", k.pp2a,
                     k.pp2a_on ? 'N' : 'F');
            text_line("00:FF F  01:FF F  02:FF F  03:32 F", now);
            reply(line, now);
        } else if (is("DPN")) {
            char p[3] = {'A', protocol_, '\0'};
            reply(searched_ ? p : p + 1, now);
        } else if (is("D")) {
            settings_defaults();
            reply("OK", now);
        } else if (flag("E", &echo_) || flag("L", &linefeeds_) ||
                   flag("S", &spaces_) || flag("H", &headers_) ||
                   flag("D", &dlc_) || flag("CAF", &ignored) ||
                   flag("CFC", &cfc_)) {
            reply("OK", now);
        } else if (n == 3 && strncmp(c, "AT", 2) == 0 && c[2] >= '0' &&
                   c[2] <= '2') {
            reply("OK", now);
        } else if (n == 4 && strncmp(c, "ST", 2) == 0 &&
                   hex_value(c + 2, 2) >= 0) {
            const long long st = hex_value(c + 2, 2);
            st_ms_ = st == 0 ? 200u : static_cast<uint32_t>(st) * 4u;
            reply("OK", now);
        } else if (n == 3 && strncmp(c, "SP", 2) == 0 && hex(c[2]) >= 0) {
            protocol_ = c[2];
            reply("OK", now);
        } else if (strncmp(c, "SH", 2) == 0 && (n == 5 || n == 8) &&
                   hex_value(c + 2, n - 2) >= 0) {
            sh_ = static_cast<uint32_t>(hex_value(c + 2, n - 2));
            reply("OK", now);
        } else if (n == 4 && strncmp(c, "CP", 2) == 0 &&
                   hex_value(c + 2, 2) >= 0) {
            cp_ = static_cast<uint8_t>(hex_value(c + 2, 2) & 0x1F);
            reply("OK", now);
        } else if (strncmp(c, "CRA", 3) == 0 && (n == 6 || n == 11) &&
                   hex_value(c + 3, n - 3) >= 0) {
            cra_ = static_cast<uint32_t>(hex_value(c + 3, n - 3));
            cra_set_ = true;
            cfm_set_ = false;
            reply("OK", now);
        } else if ((strncmp(c, "CF", 2) == 0 || strncmp(c, "CM", 2) == 0) &&
                   (n == 5 || n == 10) && hex_value(c + 2, n - 2) >= 0) {
            const uint32_t v = static_cast<uint32_t>(hex_value(c + 2, n - 2));
            (c[1] == 'F' ? cf_ : cm_) = v;
            cfm_set_ = true;
            cra_set_ = false;
            reply("OK", now);
        } else {
            reply("?", now);
        }
    }

    void st_command(const char* c, int64_t now)
    {
        if (k.plain) {
            reply("?", now);
        } else if (strcmp(c, "I") == 0) {
            reply(kStnVersion, now);
        } else if (strcmp(c, "VR") == 0) {
            char v[16];
            snprintf(v, sizeof(v), "%u.%02u", kVbattMv / 1000,
                     (kVbattMv % 1000) / 10);
            reply(battery(v), now);
        } else {
            reply("?", now);
        }
    }

    void frame_line(uint32_t id, const uint8_t* d, int64_t at)
    {
        char line[64];
        size_t n = 0;
        if (headers_) {
            n += static_cast<size_t>(snprintf(line + n, sizeof(line) - n,
                                              ext29() ? "%08X" : "%03X", id));
            if (spaces_) {
                line[n++] = ' ';
            }
            if (dlc_) {
                line[n++] = '8';
                if (spaces_) {
                    line[n++] = ' ';
                }
            }
        }
        for (int i = 0; i < 8; ++i) {
            n += static_cast<size_t>(
                snprintf(line + n, sizeof(line) - n, "%02X", d[i]));
            if (spaces_ && i < 7) {
                line[n++] = ' ';
            }
        }
        line[n] = '\0';
        text_line(line, at);
    }

    void message(uint32_t id, const uint8_t* m, size_t len, int64_t at,
                 bool first_only = false)
    {
        uint8_t f[8];
        if (!headers_) {
            char line[64];
            if (len <= 7) {
                size_t n = 0;
                for (size_t i = 0; i < len; ++i) {
                    n += static_cast<size_t>(
                        snprintf(line + n, sizeof(line) - n, "%02X", m[i]));
                }
                if (line_room()) {
                    text_line(line, at);
                }
                return;
            }
            snprintf(line, sizeof(line), "%03X", static_cast<unsigned>(len));
            if (!line_room()) {
                return;
            }
            text_line(line, at);
            size_t i = 0;
            for (unsigned idx = 0; i < len; ++idx) {
                size_t n = static_cast<size_t>(
                    snprintf(line, sizeof(line), "%X:", idx & 0xF));
                const size_t take = (idx == 0) ? 6 : 7;
                for (size_t b = 0; b < take && i < len; ++b, ++i) {
                    n += static_cast<size_t>(
                        snprintf(line + n, sizeof(line) - n, "%02X", m[i]));
                }
                if (!line_room()) {
                    return;
                }
                text_line(line, at);
                if (first_only) {
                    return;
                }
            }
            return;
        }
        if (len <= 7) {
            memset(f, 0xAA, sizeof(f));
            f[0] = static_cast<uint8_t>(len);
            memcpy(f + 1, m, len);
            if (line_room()) {
                frame_line(id, f, at);
            }
            return;
        }
        f[0] = static_cast<uint8_t>(0x10 | ((len >> 8) & 0x0F));
        f[1] = static_cast<uint8_t>(len & 0xFF);
        memcpy(f + 2, m, 6);
        if (!line_room()) {
            return;
        }
        frame_line(id, f, at);
        if (first_only) {
            return;
        }
        size_t i = 6;
        for (uint8_t seq = 1; i < len;
             seq = static_cast<uint8_t>((seq + 1) & 0x0F)) {
            memset(f, 0xAA, sizeof(f));
            f[0] = static_cast<uint8_t>(0x20 | seq);
            const size_t take = (len - i < 7) ? len - i : 7;
            memcpy(f + 1, m + i, take);
            i += take;
            if (!line_room()) {
                return;
            }
            frame_line(id, f, at);
        }
    }

    uint32_t read_delay_ms() const
    {
        return k.read_slow_reads == 0 || reads <= k.read_slow_reads
                   ? k.read_delay_ms
                   : 0;
    }

    void unanswered(int64_t now, int64_t heard)
    {
        if (heard == 0) {
            reply("NO DATA", now + int64_t{st_ms_} * 1000);
            return;
        }
        end_line(heard + int64_t{st_ms_} * 1000);
        prompt(heard + int64_t{st_ms_} * 1000);
    }

    int64_t hear_late(int64_t now, bool quiet)
    {
        int64_t heard = 0;
        for (;;) {
            late_reply* next = nullptr;
            for (late_reply& l : late_) {
                if (l.len != 0 && l.due <= now) {
                    l.len = 0;
                }
                if (l.len != 0 && (next == nullptr || l.due < next->due)) {
                    next = &l;
                }
            }
            const int64_t end =
                (heard != 0 ? heard : now) + int64_t{st_ms_} * 1000;
            if (!quiet || next == nullptr || next->due > end) {
                return heard;
            }
            message(next->rx, next->bytes, next->len, next->due);
            heard = next->due;
            next->len = 0;
            ++lates_heard;
        }
    }

    void owe_late(uint32_t rx, size_t len, int64_t due)
    {
        for (late_reply& l : late_) {
            if (l.len == 0) {
                memcpy(l.bytes, answer_, len);
                l.len = len;
                l.rx = rx;
                l.due = due;
                return;
            }
        }
    }

    bool memory_read(int64_t now, int64_t heard, int64_t* at)
    {
        if (reads < kReadDepth) {
            read_us[reads] = now;
            read_st_ms[reads] = st_ms_;
        }
        ++reads;
        const uint32_t delay_ms = read_delay_ms();
        const bool due = k.read_no_data > 0 && reads > k.read_no_data_at;
        const bool late = delay_ms > st_ms_;
        if (due || late) {
            k.read_no_data -= due ? 1 : 0;
            unanswered(*at, heard);
            if (!due && k.read_answers_past_st) {
                *at += int64_t{delay_ms} * 1000;
                owe_late_ = true;
                return true;
            }
            return false;
        }
        *at += int64_t{delay_ms} * 1000;
        return true;
    }

    bool quiet_window(const uint8_t* req, size_t len) const
    {
        if (len == 2 && req[0] == 0x3E && req[1] == 0x80) {
            return true;
        }
        const uint32_t next = reads + 1;
        const uint32_t delay_ms =
            k.read_slow_reads == 0 || next <= k.read_slow_reads
                ? k.read_delay_ms
                : 0;
        return req[0] == 0x23 &&
               (delay_ms > st_ms_ ||
                (k.read_no_data > 0 && next > k.read_no_data_at));
    }

    void request(const char* cmd, size_t n, int64_t now)
    {
        if (requests < kRecordDepth) {
            request_us[requests] = now;
        }
        ++requests;
        owe_late_ = false;
        const size_t digits = (n % 2 == 1) ? n - 1 : n;
        const int count_digit = (n % 2 == 1) ? hex(cmd[n - 1]) : 0;
        if (digits >= 6 && cmd[0] == '0' && cmd[1] == '1') {
            ++packs;
        }
        if (count_digit < 0) {
            reply("?", now);
            return;
        }
        uint8_t req[8] = {};
        const size_t len = digits / 2;
        if (len == 0 || len > sizeof(req)) {
            reply("?", now);
            return;
        }
        for (size_t i = 0; i < len; ++i) {
            const long long v = hex_value(cmd + 2 * i, 2);
            if (v < 0) {
                reply("?", now);
                return;
            }
            req[i] = static_cast<uint8_t>(v);
        }
        if (requests <= kRecordDepth) {
            request_st_ms[requests - 1] = st_ms_;
            request_sid[requests - 1] = req[0];
        }
        if (k.silent || (k.silent_on != nullptr &&
                         strncmp(cmd, k.silent_on, strlen(k.silent_on)) == 0)) {
            return;
        }
        int64_t at = now + int64_t{k.reply_delay_ms} * 1000;
        if (k.no_data_on != nullptr &&
            strncmp(cmd, k.no_data_on, strlen(k.no_data_on)) == 0) {
            reply("NO DATA", at + int64_t{st_ms_} * 1000);
            return;
        }
        const int64_t heard = hear_late(now, quiet_window(req, len));
        if (len == 2 && req[0] == 0x3E && req[1] == 0x80) {
            unanswered(now, heard);
            return;
        }
        if (req[0] == 0x23 && !memory_read(now, heard, &at)) {
            return;
        }
        if (now < busy_until_) {
            reply("NO DATA", at);
            return;
        }
        if (protocol_ == '0') {
            text_line("SEARCHING...", at);
            protocol_ = k.bus != 0 ? k.bus : '6';
            searched_ = true;
        }
        if (k.bus != 0 || legacy_bus(protocol_)) {
            legacy_request(req, len, at);
            return;
        }
        if (k.can_error) {
            reply("CAN ERROR", at);
            return;
        }
        const uint32_t tx = ext29() ? (uint32_t{cp_} << 24) | (sh_ & 0xFFFFFFu)
                                    : (sh_ & 0x7FFu);
        const uint32_t rx = fake_ecu::reply_id(tx);
        size_t answer_len = 0;
        if (k.no_data || rx == 0 || !passes(rx) ||
            !fake_ecu::answer_for(rx, req, len, k.unsupported_nrc, answer_,
                                  &answer_len) ||
            answer_len > 4095) {
            reply("NO DATA", at);
            return;
        }
        if (k.longer_pid >= 0 && answer_[0] == 0x41 &&
            answer_[1] == static_cast<uint8_t>(k.longer_pid) &&
            answer_len < 15) {
            memset(answer_ + answer_len, 0, 15 - answer_len);
            answer_len = 15;
        }
        const uint32_t lines =
            (count_digit == 0) ? kNoCount : static_cast<uint32_t>(count_digit);
        if (k.pending) {
            const uint8_t wait[3] = {0x7F, req[0], 0x78};
            if (k.pending_counted) {
                lines_left_ = lines;
            }
            for (uint32_t i = 0; i < k.pending_count; ++i) {
                message(rx, wait, sizeof(wait),
                        now + int64_t{i} * k.pending_gap_ms * 1000);
            }
        }
        if (!k.pending || !k.pending_counted) {
            lines_left_ = lines;
        }
        if (owe_late_) {
            owe_late_ = false;
            lines_left_ = kNoCount;
            owe_late(rx, answer_len, at);
            return;
        }
        message(rx, answer_, answer_len, at);
        lines_left_ = kNoCount;
        const uint32_t frames =
            (answer_len <= 7)
                ? 1u
                : 1u + static_cast<uint32_t>((answer_len - 6 + 6) / 7);
        if (k.cut_gap_ms > 0 && count_digit > 0 && !k.pending &&
            frames > static_cast<uint32_t>(count_digit)) {
            busy_until_ =
                at + (int64_t{frames} - count_digit) * k.cut_gap_ms * 1000;
        }
        const int64_t end =
            frames > 1 ? at + int64_t{k.multi_frame_prompt_ms_before_fw_1_1_12_447} * 1000 : at;
        if (k.banner_in_reply != nullptr &&
            strcmp(cmd, k.banner_in_reply) == 0) {
            k.banner_in_reply = nullptr;
            settings_defaults();
            end_line(end);
            text_line(k.version, end);
        }
        end_line(end);
        if (!k.no_prompt) {
            prompt(end);
        }
    }
};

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
