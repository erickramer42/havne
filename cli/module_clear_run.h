#ifndef HAVNE_CLI_MODULE_CLEAR_RUN_H
#define HAVNE_CLI_MODULE_CLEAR_RUN_H

#include "clear_run.h"
#include "enhanced_codes_line.h"
#include "jsonl.h"

#include "ecuio/core.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

namespace cli {

inline void module_clear_group(Line& l, uint32_t group)
{
    const uint8_t g[3] = {static_cast<uint8_t>(group >> 16),
                          static_cast<uint8_t>(group >> 8),
                          static_cast<uint8_t>(group)};
    l.hex_bytes(g, sizeof g);
}

inline void module_clear_number(Line& l, const char* key, bool read, uint64_t v)
{
    l.key(key);
    if (read) {
        l.u64(v);
    } else {
        l.raw("null");
    }
}

inline void module_clear_line(Line& l, const ecuio_module_codes_t& r,
                              uint32_t group,
                              const char* outcome_word = nullptr)
{
    const bool own = outcome_word == nullptr;
    l.raw("{\"type\":\"clear\"");
    l.key("rx");
    l.hex_id(r.rx_id);
    l.key("service");
    l.string("14", SIZE_MAX);
    l.key("group");
    module_clear_group(l, group);
    l.key("outcome");
    l.string(own ? clear_outcome_word(r.clear) : outcome_word, SIZE_MAX);
    if (own && r.clear_nrc != 0) {
        const uint8_t service = r.clear == ECUIO_CLEAR_REFUSED ? 0x14 : 0x01;
        const uint8_t reply[3] = {0x7F, service, r.clear_nrc};
        l.key("reply");
        l.hex_bytes(reply, sizeof reply);
    }
    module_clear_number(l, "rpm",
                        own && (r.flags & ECUIO_MODULE_CODES_CLEAR_RPM) != 0,
                        r.clear_rpm);
    module_clear_number(l, "kmh",
                        own && (r.flags & ECUIO_MODULE_CODES_CLEAR_KMH) != 0,
                        r.clear_kmh);
    l.ch('}');
}

struct ModuleClearIo {
    std::function<void(Line&)> write;
    std::function<bool()> flush;
    std::function<bool()> stop;
    // false: not confirmed
    std::function<bool(const std::vector<uint32_t>&)> confirm;
};

// The caller writes start, session and end
class ModuleClearRun
{
public:
    ModuleClearRun(ecuio_session_t* s, std::vector<uint32_t> channels,
                   uint32_t group, uint32_t flags, const ModuleClearIo& io,
                   std::chrono::milliseconds wait,
                   std::chrono::milliseconds poll)
        : s_(s), channels_(std::move(channels)), group_(group), flags_(flags),
          io_(io), wait_(wait), poll_(poll), codes_(channels_.size()),
          asked_(channels_.size(), 0), state_(channels_.size(), kAsking),
          unanswered_(channels_.size(), false), text_(kEnhancedCodesLineBytes)
    {}

    ClearResult run()
    {
        ClearResult r;
        r.not_cleared = count();
        if (!read_all()) {
            r.reason = "interrupted";
            return r;
        }
        if (!io_.flush()) {
            r.reason = "output-failed";
            return r;
        }
        const std::vector<uint32_t> rx = read_rx();
        if (rx.empty()) {
            r.reason = "nothing-read";
            return r;
        }
        if (!io_.confirm(rx)) {
            end_all(kRead, "not-confirmed");
            io_.flush();
            r.reason = "not-confirmed";
            return r;
        }
        ask();
        io_.flush();
        const bool settled = settle_all(r);
        end_all(kAsked, "no-outcome");
        io_.flush();
        const bool read = settled && read_after(r);
        io_.flush();
        r.not_cleared = count() - r.cleared;
        r.reason = !settled || !read   ? "interrupted"
                   : r.not_cleared > 0 ? "not-cleared"
                                       : "cleared";
        return r;
    }

private:
    enum : uint8_t { kAsking, kRead, kAsked, kSettled, kDone };

    uint32_t count() const { return static_cast<uint32_t>(channels_.size()); }

    void put(const std::function<void(Line&)>& fill)
    {
        Line l(text_.data(), text_.size());
        fill(l);
        io_.write(l);
    }

    void get(size_t k)
    {
        if (ecuio_session_get_module_codes(s_, channels_[k], &codes_[k]) !=
            ECUIO_OK) {
            codes_[k] = ecuio_module_codes_t{};
        }
    }

    void codes_line(size_t k)
    {
        ecuio_channel_diagnostics_t d{};
        const bool standard = ecuio_session_get_channel_diagnostics(
                                  s_, channels_[k], &d) == ECUIO_OK &&
                              (d.flags & ECUIO_DIAG_COMPLETE) != 0;
        put([&](Line& l) {
            enhanced_codes_line(l, codes_[k], standard ? &d : nullptr);
        });
    }

    void end(size_t k, const char* word)
    {
        put([&](Line& l) { module_clear_line(l, codes_[k], group_, word); });
        state_[k] = kDone;
    }

    void end_all(uint8_t from, const char* word)
    {
        for (size_t k = 0; k < channels_.size(); ++k) {
            if (state_[k] == from) {
                end(k, word);
            }
        }
    }

    // false on a stop; step(k) says whether channel k moved on
    bool until(uint8_t from, const std::function<bool(size_t)>& step)
    {
        const auto deadline = std::chrono::steady_clock::now() + wait_;
        for (;;) {
            bool left = false;
            for (size_t k = 0; k < channels_.size(); ++k) {
                if (state_[k] == from) {
                    get(k);
                    left = !step(k) || left;
                }
            }
            if (!left || std::chrono::steady_clock::now() >= deadline) {
                return true;
            }
            if (io_.stop()) {
                return false;
            }
            std::this_thread::sleep_for(poll_);
        }
    }

    bool read_all()
    {
        for (size_t k = 0; k < channels_.size(); ++k) {
            if (ecuio_session_read_module_codes(s_, channels_[k], 0,
                                                &asked_[k]) != ECUIO_OK) {
                get(k);
                end(k, "not-read");
            }
        }
        const bool whole = until(kAsking, [&](size_t k) {
            const ecuio_module_codes_t& c = codes_[k];
            if ((c.flags & ECUIO_MODULE_CODES_COMPLETE) == 0 ||
                c.read_id < asked_[k]) {
                return false;
            }
            codes_line(k);
            asked_[k] = c.generation;
            state_[k] = kRead;
            if ((c.flags & ECUIO_MODULE_CODES_NOT_OPENED) != 0 ||
                c.list_outcome != ECUIO_DIAG_ANSWERED) {
                end(k, "not-read");
            }
            return true;
        });
        end_all(kAsking, "not-read");
        return whole;
    }

    std::vector<uint32_t> read_rx() const
    {
        std::vector<uint32_t> rx;
        for (size_t k = 0; k < channels_.size(); ++k) {
            if (state_[k] == kRead) {
                rx.push_back(codes_[k].rx_id);
            }
        }
        return rx;
    }

    // a target whose report moved is dropped and the rest asked again
    void ask()
    {
        for (;;) {
            std::vector<ecuio_module_clear_t> targets;
            for (size_t k = 0; k < channels_.size(); ++k) {
                if (state_[k] == kRead) {
                    targets.push_back({channels_[k], asked_[k], group_, 0});
                }
            }
            if (targets.empty()) {
                return;
            }
            const ecuio_status_t st = ecuio_session_clear_module_codes(
                s_, targets.data(), static_cast<uint32_t>(targets.size()),
                flags_);
            if (st == ECUIO_OK) {
                for (uint8_t& v : state_) {
                    v = v == kRead ? uint8_t{kAsked} : v;
                }
                return;
            }
            if (st != ECUIO_ERR_REPORT_CHANGED || !drop_moved()) {
                end_all(kRead, "not-asked");
                return;
            }
        }
    }

    bool drop_moved()
    {
        bool moved = false;
        for (size_t k = 0; k < channels_.size(); ++k) {
            if (state_[k] == kRead) {
                get(k);
                if (codes_[k].generation != asked_[k]) {
                    end(k, "report-changed");
                    moved = true;
                }
            }
        }
        return moved;
    }

    bool settle_all(ClearResult& r)
    {
        return until(kAsked, [&](size_t k) {
            const ecuio_module_codes_t& c = codes_[k];
            if (c.generation <= asked_[k] || c.clear == ECUIO_CLEAR_NONE ||
                (c.flags & ECUIO_MODULE_CODES_CLEARING) != 0) {
                return false;
            }
            put([&](Line& l) { module_clear_line(l, c, group_); });
            r.cleared += c.clear == ECUIO_CLEAR_CLEARED ? 1u : 0u;
            r.no_engine_speed |= c.clear == ECUIO_CLEAR_NO_ENGINE_SPEED;
            asked_[k] = c.generation;
            state_[k] = clear_reads_again(c.clear) ? kSettled : kDone;
            unanswered_[k] = c.clear == ECUIO_CLEAR_UNANSWERED;
            if (state_[k] == kSettled &&
                (c.flags & ECUIO_MODULE_CODES_COMPLETE) != 0) {
                codes_line(k);
                state_[k] = kDone;
                gone_after(k, r);
            }
            return true;
        });
    }

    void gone_after(size_t k, ClearResult& r)
    {
        const ecuio_module_codes_t& c = codes_[k];
        if (unanswered_[k] && c.count_outcome == ECUIO_DIAG_ANSWERED &&
            c.list_outcome == ECUIO_DIAG_ANSWERED && c.count == 0) {
            ++r.cleared;
        }
    }

    // core marks the report reading at the settle
    bool read_after(ClearResult& r)
    {
        const bool whole = until(kSettled, [&](size_t k) {
            if ((codes_[k].flags & ECUIO_MODULE_CODES_COMPLETE) == 0 ||
                codes_[k].generation <= asked_[k]) {
                return false;
            }
            codes_line(k);
            state_[k] = kDone;
            gone_after(k, r);
            return true;
        });
        for (size_t k = 0; k < channels_.size(); ++k) {
            state_[k] = kDone;
        }
        return whole;
    }

    ecuio_session_t* s_;
    std::vector<uint32_t> channels_;
    uint32_t group_;
    uint32_t flags_;
    const ModuleClearIo& io_;
    std::chrono::milliseconds wait_;
    std::chrono::milliseconds poll_;
    std::vector<ecuio_module_codes_t> codes_;
    std::vector<uint32_t> asked_;
    std::vector<uint8_t> state_;
    std::vector<bool> unanswered_;
    std::vector<char> text_;
};

inline ClearResult
run_module_clear(ecuio_session_t* s, std::vector<uint32_t> channels,
                 uint32_t group, uint32_t flags, const ModuleClearIo& io,
                 std::chrono::milliseconds wait,
                 std::chrono::milliseconds poll = std::chrono::milliseconds(50))
{
    return ModuleClearRun(s, std::move(channels), group, flags, io, wait, poll)
        .run();
}

} // namespace cli

#endif // HAVNE_CLI_MODULE_CLEAR_RUN_H
