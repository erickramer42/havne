// File/layer: tests/session_operation_support.h | test_core, Qt-free
// Testing: UNIT: what SessionOperationTest's files share: a bench that
//          drives a bound session's worker half (request_conversation.h,
//          which steps a run too) on an engine of its own against a
//          simulated node, with the time passed in, over
//          operation_plan_support.h's plugin
//
// The session is created over the plugin's set as mock://, then named a
// requesting transport's and marked started, so the bind and the start
// take it: the bench is its worker.

#ifndef ECUIO_TESTS_SESSION_OPERATION_SUPPORT_H
#define ECUIO_TESTS_SESSION_OPERATION_SUPPORT_H

#include "conversation_session_support.h"
#include "dump_file_support.h"
#include "operation_plan_support.h"
#include "plugin_kernel_support.h"
#include "sim_memory_support.h"

#include "../core/src/operation_session.h"
#include "../core/src/recovery_open.h"
#include "../core/src/request_modules.h"

#include <ecuio/operation.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace session_operation {

using conversation_session::Bound;
using engine_talk_test::Bytes;

inline const Bytes kCodesRead = {0x19, 0x02, 0xAF};

inline ecuio_channel_conversation_t conversation_of(ecuio_session_t* s)
{
    ecuio_channel_conversation_t c{};
    EXPECT_EQ(ecuio_session_get_channel_conversation(s, 0, &c), ECUIO_OK);
    return c;
}

/* A security store's file in the tests' folder, gone after */
struct TempStore {
    std::string path;
    explicit TempStore(const char* name)
        : path(testing::TempDir() + std::string(name))
    {
        std::remove(path.c_str());
    }
    ~TempStore()
    {
        std::remove(path.c_str());
        std::remove((path + ".lock").c_str());
    }
};

/* What the bench's node answers a request with, when a case says: each
 * frame in turn, the last one settling it; none is a silence */
struct Answer {
    std::vector<Bytes> frames;
    int64_t pending_us = 0; /* the time before each frame but the first */
    int64_t first_us = 0;   /* before the first; 0 the bench's 4 ms */
    bool timed = false;     /* a frame past the request's wait comes late */
};

/* U0100 from a functional 10 82, as the sim's boot= modules */
struct Beside {
    static constexpr int64_t kS3Us = 16000 * engine_talk_test::kMs;
    bool lost = false;
    int64_t held_us = -1, default_us = -1;
    uint32_t sets_again = 0;
    bool no_reads = false;
    bool stores = false;
    bool stored = false;
    std::function<bool(const Bytes& request)> unsent;
    std::function<bool(const Bytes& request, Answer* out)> answer;
    std::function<bool()> idle; /* takes nothing from the engine */
    std::vector<Bytes> heard;
    std::vector<int64_t> heard_at;
};

struct Bench {
    using Script =
        std::function<bool(const Bytes& request, size_t nth, Answer* out)>;

    conversation_session::DoorOpen door;
    Bound bound;
    dump_file_test::Folder folder;
    ecuio_session_t* s = nullptr;
    std::unique_ptr<ecuio_request_engine> e =
        std::make_unique<ecuio_request_engine>();
    sim_memory_test::Node node;
    int64_t now = 0;
    std::vector<Bytes> sent;
    std::vector<int64_t> sent_at;
    Script script;
    std::function<bool(const Bytes&)> unsent; /* the adapter takes it not */
    std::function<void(Bench&)> while_out; /* a request is on the wire */
    uint32_t words_at_end = 0;    /* words ended when the last end showed */
    uint32_t ended_run = 0;       /* the generation it showed in */
    int64_t ended_at = 0;
    bool steps_while_out = false; /* the worker passes between frames */
    bool waits_for_writer = true;
    /* The adapter's battery: the nth reading's millivolts, 0 none */
    bool battery_source = true;
    std::function<uint32_t(uint32_t nth)> battery = [](uint32_t) {
        return 12600u;
    };
    uint32_t battery_reads = 0;
    int battery_held = 0; /* serves an ask only after this many tries */
    const char* uri = "j2534://bench";
    bool journals = false; /* the bench's folder named before start */
    const char* car = "ZZZFAKE11M0000001"; /* the VIN the session has read */
    uint32_t write_max = ECUIO_ENGINE_WRITE_MAX;
    std::vector<std::pair<uint32_t, Bytes>> functional; /* to, request */
    std::vector<int64_t> functional_at;
    std::vector<size_t> functional_after; /* the requests sent before */
    std::vector<bool> functional_after_leave;
    bool functional_a_step_late = false;
    /* channels 1 on; filters 0 is no bound */
    std::vector<Beside> beside;
    uint32_t filters = 0;
    int64_t restart_ms = 0, restart_after_ms = 0;
    ecuio_modules_seen seen;

    /* The session bound, the engine made and the module's begin past:
     * the extended session entered, nothing unlocked. worker false: bound
     * and started, the worker not yet at its first pass. */
    void start(const conversation_test::Made& m = made(),
               uint32_t pdu_max = ECUIO_ENGINE_PDU_MAX,
               const char* store = nullptr, bool worker = true)
    {
        ASSERT_NO_FATAL_FAILURE(
            conversation_session::make_session(&bound, m, uri));
        s = bound.session.get();
        if (store != nullptr) {
            ASSERT_EQ(ecuio_session_security_store(s, store, "bench car"),
                      ECUIO_OK)
                << ecuio_last_error_detail();
        }
        if (journals) {
            ASSERT_EQ(ecuio_session_journal_folder(s, folder.str().c_str()),
                      ECUIO_OK);
        }
        ASSERT_EQ(ecuio_conversation_bind(s), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_recovery_open(s);
        s->info.flags |= ECUIO_SESSION_INFO_REQUESTS;
        s->started = true;
        ASSERT_NO_FATAL_FAILURE(engine_talk_test::engine(e.get()));
        if (!beside.empty()) {
            ASSERT_EQ(s->module_rx.size(), beside.size() + 1);
            ASSERT_TRUE(ecuio_engine_init(
                e.get(), static_cast<uint32_t>(beside.size() + 1)));
            const uint8_t did[3] = {0x22, engine_talk_test::kDid >> 8,
                                    engine_talk_test::kDid & 0xFF};
            ASSERT_EQ(ecuio_engine_add(e.get(), 0, did, 3),
                      ecuio_engine_add_result::added);
            for (size_t c = 0; c < beside.size(); ++c) {
                e->chans[c + 1].no_reads = beside[c].no_reads;
            }
            e->filters_most = filters;
            e->module_budget = filters > 1 ? filters - 1 : 0;
        }
        e->pdu_max = pdu_max;
        e->write_max = write_max;
        node.s.security.strict = true;
        node.ecu.config.values = ecuio_sim_values::parked;
        if (!worker) {
            if (car != nullptr) {
                ASSERT_NO_FATAL_FAILURE(read_car(car, nullptr));
            }
            return;
        }
        ecuio_conversations_start(s, e.get(), now);
        passes(8);
        if (car != nullptr) {
            ASSERT_NO_FATAL_FAILURE(read_car(car, nullptr));
        }
    }

    /* The session's identification of its car: its VIN, and the first
     * module's serial when one is given */
    void read_car(const char* vin, const char* serial)
    {
        const std::lock_guard<std::mutex> lock(s->support_mutex);
        ASSERT_GT(s->support_count, 0u);
        ecuio_channel_identity_t& id = s->identity[0];
        id.flags = ECUIO_IDENTITY_COMPLETE | ECUIO_IDENTITY_VIN;
        id.items = serial != nullptr ? 2 : 1;
        ecuio_identity_item_t& v = id.list[0];
        v = ecuio_identity_item_t{};
        v.request[0] = 0x09;
        v.request[1] = 0x02;
        v.length = 2;
        v.outcome = ECUIO_IDENTITY_ANSWERED;
        std::snprintf(v.text, sizeof v.text, "%s", vin);
        v.text_length = static_cast<uint8_t>(std::strlen(v.text));
        if (serial != nullptr) {
            ecuio_identity_item_t& n = id.list[1];
            n = ecuio_identity_item_t{};
            n.request[0] = 0x22;
            n.request[1] = 0xF1;
            n.request[2] = 0x8C;
            n.length = 3;
            n.outcome = ECUIO_IDENTITY_ANSWERED;
            std::snprintf(n.text, sizeof n.text, "%s", serial);
            n.text_length = static_cast<uint8_t>(std::strlen(n.text));
        }
    }

    Answer answer(const Bytes& q)
    {
        Answer a;
        node.now = now;
        if (script && script(q, sent.size() - 1, &a)) {
            return a;
        }
        if (q == engine_talk_test::kRow) {
            a.frames = {Bytes{0x62, 0x1E, 0x1C, 0x12, 0x34}};
        } else if (q.size() == 3 && q[0] == 0x19 && q[1] == 0x02) {
            a.frames = {Bytes{0x59, 0x02, 0xFF}};
        } else if (const Bytes r = node.ask(q); !r.empty()) {
            a.frames = {r};
        }
        return a;
    }

    void frame(const Bytes& b)
    {
        (void)ecuio_engine_on_frame(e.get(), 0, b.data(),
                                    static_cast<uint16_t>(b.size()), now,
                                    nullptr);
        ecuio_conversations_frame(s, e.get(), 0, b.data(),
                                  static_cast<uint32_t>(b.size()));
    }

    /* As a transport serves it, between requests */
    void serve_battery()
    {
        ecuio_battery_slot& b = s->battery;
        b.source = battery_source;
        if (b.want != b.served && battery_held > 0) {
            --battery_held;
        } else if (b.want != b.served) {
            const uint32_t mv = battery ? battery(++battery_reads) : 0u;
            b.got = mv != 0;
            b.mv = mv;
            b.served = b.want;
        }
    }

    /* As a transport writes it, after the step */
    void serve_functional()
    {
        if (e->aside_due && functional_a_step_late && !aside_seen_) {
            aside_seen_ = true;
            return;
        }
        if (e->aside_due) {
            judge_return();
            aside_seen_ = false;
            e->aside_due = false;
            functional.emplace_back(e->aside_tx,
                                    Bytes(e->aside, e->aside + e->aside_len));
            functional_at.push_back(now);
            functional_after.push_back(sent.size());
            functional_after_leave.push_back(
                s->operation && s->operation->closing_left_us != 0);
            ecuio_sim_session_functional(node.s, true, now, e->aside,
                                         e->aside_len);
            const bool burst =
                e->aside_len == 2 && e->aside[0] == 0x10 && e->aside[1] == 0x82;
            for (Beside& b : beside) {
                b.lost = b.lost || burst;
                const bool held = b.held_us >= 0 && b.default_us < 0 &&
                                  now - b.held_us < Beside::kS3Us;
                b.held_us = burst || held ? now : b.held_us;
            }
        }
    }

    int64_t silent_from() const
    {
        const int64_t left = s->operation ? s->operation->closing_left_us : 0;
        return left == 0 ? INT64_MAX
                         : left + restart_after_ms * engine_talk_test::kMs;
    }

    void judge_return()
    {
        const int64_t back = node.s.boot.restart.back_us;
        if (back < 0 || now < back || judged_back_ == back) {
            return;
        }
        judged_back_ = back;
        for (Beside& b : beside) {
            const bool left = b.default_us >= 0 && b.default_us <= back;
            b.stored = b.stored || (b.stores && b.held_us >= 0 && !left &&
                                    b.held_us <= back &&
                                    back - b.held_us < ECUIO_SIM_S3_US);
        }
    }

    /* a module beside back in default while the run's module is silent */
    bool beside_live_in_silence() const
    {
        const int64_t back = silent_from() + restart_ms * engine_talk_test::kMs;
        for (const Beside& b : beside) {
            const int64_t at =
                b.default_us >= 0 ? b.default_us : b.held_us + Beside::kS3Us;
            if (restart_ms != 0 && b.held_us >= 0 && at < back) {
                return true;
            }
        }
        return false;
    }

    /* how long a module beside stayed held after the run's module returned */
    int64_t beside_held_after_return() const
    {
        const int64_t back = node.s.boot.restart.back_us;
        int64_t most = 0;
        for (const Beside& b : beside) {
            const int64_t at =
                b.default_us >= 0 ? b.default_us : b.held_us + Beside::kS3Us;
            if (back >= 0 && b.held_us >= 0 && at - back > most) {
                most = at - back;
            }
        }
        return most;
    }

    static std::vector<Bytes> beside_answer(Beside& b, const Bytes& q)
    {
        if (q == Bytes{0x14, 0xFF, 0xFF, 0xFF}) {
            b.lost = b.sets_again > 0;
            b.sets_again -= b.sets_again > 0 ? 1u : 0u;
            return {Bytes{0x54}};
        }
        if (q == Bytes{0x10, 0x01}) {
            return {Bytes{0x50, 0x01, 0x00, 0x32, 0x01, 0xF4}};
        }
        if (q.size() == 3 && q[0] == 0x19 && q[1] == 0x02) {
            Bytes r = {0x59, 0x02, 0xFF};
            if (b.lost) {
                r.insert(r.end(), {0xC1, 0x21, 0x87, 0x09});
            }
            if (b.stored) {
                r.insert(r.end(), {0xC4, 0x02, 0x00, 0x09});
            }
            return {r};
        }
        return {};
    }

    void serve_beside(uint32_t c)
    {
        judge_return();
        Beside& b = beside[c - 1];
        if (b.idle && b.idle()) {
            return;
        }
        const int32_t r = ecuio_engine_due(e.get(), c, now);
        if (r == ECUIO_ENGINE_NONE) {
            return;
        }
        const Bytes q = engine_talk_test::wire(e.get(), c, r);
        const bool written =
            !(unsent && unsent(q)) && !(b.unsent && b.unsent(q));
        ecuio_engine_sent(e.get(), c, r, written, now);
        b.heard.push_back(q);
        b.heard_at.push_back(now);
        if (written && q == Bytes{0x10, 0x01} && b.held_us >= 0 &&
            b.default_us < 0 && now - b.held_us < Beside::kS3Us) {
            b.default_us = now;
        }
        Answer a;
        if (written && !(b.answer && b.answer(q, &a))) {
            a.frames = beside_answer(b, q);
        }
        for (size_t i = 0; i < a.frames.size(); ++i) {
            now += i == 0 ? (a.first_us != 0 ? a.first_us
                                             : 4 * engine_talk_test::kMs)
                          : a.pending_us;
            (void)ecuio_engine_on_frame(
                e.get(), c, a.frames[i].data(),
                static_cast<uint16_t>(a.frames[i].size()), now, nullptr);
            ecuio_conversations_frame(
                s, e.get(), c, a.frames[i].data(),
                static_cast<uint32_t>(a.frames[i].size()));
        }
        while (e->chans[c].outstanding != ECUIO_ENGINE_NONE) {
            now = e->chans[c].deadline_us;
            (void)ecuio_engine_expire(e.get(), c, now);
        }
    }

    void pending_entry(int seconds, uint32_t phase)
    {
        for (int second = 0; second < seconds; ++second) {
            ecuio_step_conversations(s, e.get(), now);
            const int32_t r = ecuio_engine_due(e.get(), 0, now);
            if (r != ECUIO_ENGINE_NONE) {
                sent.push_back(engine_talk_test::wire(e.get(), 0, r));
                ecuio_engine_sent(e.get(), 0, r, true, now);
            }
            if (second == 9) {
                EXPECT_EQ(state().phase, phase) << "inside the bound";
            }
            now += 1000000;
            frame(sim_memory_test::nrc(0x10, 0x78));
        }
    }

    /* One pass as a worker's: the step, channel 0's request answered */
    void pass()
    {
        serve_battery();
        if (!beside.empty()) {
            (void)ecuio_take_modules(s, e.get(), seen, now);
        }
        step();
        serve_functional();
        const int32_t r = ecuio_engine_due(e.get(), 0, now);
        if (r != ECUIO_ENGINE_NONE) {
            const Bytes q = engine_talk_test::wire(e.get(), 0, r);
            const bool written = !(unsent && unsent(q));
            ecuio_engine_sent(e.get(), 0, r, written, now);
            sent.push_back(q);
            sent_at.push_back(now);
            const bool restarting =
                (now >= silent_from() &&
                 now - silent_from() < restart_ms * engine_talk_test::kMs) ||
                ecuio_sim_restart_gone(node.s.boot.restart, now);
            const Answer a = written && !restarting ? answer(q) : Answer();
            if (while_out) {
                while_out(*this);
            }
            for (size_t i = 0; i < a.frames.size(); ++i) {
                const int64_t first =
                    a.first_us != 0 ? a.first_us : 4 * engine_talk_test::kMs;
                wait(i == 0 ? first : a.pending_us);
                if (a.timed && e->chans[0].outstanding != ECUIO_ENGINE_NONE &&
                    now >= e->chans[0].deadline_us) {
                    (void)ecuio_engine_expire(e.get(), 0, now);
                }
                frame(a.frames[i]);
            }
            /* a wait still out (no frame, or pending ones alone) runs out */
            while (e->chans[0].outstanding != ECUIO_ENGINE_NONE) {
                now = e->chans[0].deadline_us;
                (void)ecuio_engine_expire(e.get(), 0, now);
            }
            writer_idle();
        }
        for (uint32_t c = 1; c <= beside.size(); ++c) {
            serve_beside(c);
        }
        now += ECUIO_ENGINE_GAP_US;
        serve_battery();
        step();
        serve_functional();
    }

    void step()
    {
        ecuio_step_conversations(s, e.get(), now);
        const ecuio_operation_state_t v = state();
        if (v.end != ECUIO_OPERATION_END_NONE && v.generation != ended_run) {
            words_at_end = conversation_of(s).words_ended;
            ended_run = v.generation;
            ended_at = now;
        }
    }

    void wait(int64_t us)
    {
        const int64_t end = now + us;
        while (steps_while_out && now + 100 * engine_talk_test::kMs < end) {
            now += 100 * engine_talk_test::kMs;
            step();
            abandon_done();
            serve_functional();
        }
        now = end;
    }

    /* The bench's clock is its own and the writer's thread is not: a
     * run's writer is given the time to take what it was handed, so its
     * word on a chunk is in before the next request, as on a real bus */
    void writer_idle() const
    {
        const ecuio_operation::session_run* o = s->operation.get();
        for (int i = 0;
             waits_for_writer && i < 5000 && o != nullptr &&
             o->sink != nullptr &&
             o->stage.load() == ecuio_operation::kStageRunning &&
             o->sink->state() == ecuio_operation::sink_state::writing &&
             !o->sink->idle();
             ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    void abandon_done() const
    {
        const ecuio_operation::session_run* o = s->operation.get();
        for (int i = 0;
             i < 5000 && o != nullptr && o->sink != nullptr && o->closed_sink &&
             o->sink->state() == ecuio_operation::sink_state::writing;
             ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    void passes(int n)
    {
        for (int i = 0; i < n; ++i) {
            pass();
        }
    }

    ecuio_operation_state_t state() const
    {
        ecuio_operation_state_t v{};
        v.struct_size = sizeof v;
        EXPECT_EQ(ecuio_session_get_operation(s, &v), ECUIO_OK);
        return v;
    }

    ecuio_status_t begin(uint32_t flags = ECUIO_OPERATION_MAY_UNLOCK)
    {
        const ecuio_operation_request_t q = request(flags);
        return ecuio_session_operation_start(s, &q, folder.str().c_str());
    }

    /* Passes until the run has ended, the writer given its time: the
     * bench's clock is its own, the writer's thread is not */
    ecuio_operation_state_t until_ended(int most = 4000)
    {
        for (int i = 0; i < most; ++i) {
            const ecuio_operation_state_t v = state();
            if (v.end != ECUIO_OPERATION_END_NONE) {
                return v;
            }
            pass();
            const ecuio_operation::session_run* o = s->operation.get();
            const bool closing = o != nullptr && o->closing_left_us != 0 &&
                                 (o->closing_at < o->p->closing.size() ||
                                  ecuio_operation::closing_burst_held(*o, now));
            if (!closing && (v.phase == ECUIO_OPERATION_PHASE_SAVING ||
                             sent_at_ == sent.size())) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            sent_at_ = sent.size();
        }
        return state();
    }

    /* Passes until the run's phase is phase (or it ended) */
    void until_phase(uint32_t phase, int most = 4000)
    {
        for (int i = 0; i < most; ++i) {
            const ecuio_operation_state_t v = state();
            if (v.phase == phase || v.end != ECUIO_OPERATION_END_NONE) {
                return;
            }
            pass();
        }
    }

    size_t count(uint8_t service, size_t from = 0) const
    {
        size_t n = 0;
        for (size_t i = from; i < sent.size(); ++i) {
            n += !sent[i].empty() && sent[i][0] == service ? 1u : 0u;
        }
        return n;
    }

    std::vector<std::string> files() const
    {
        std::vector<std::string> names;
        std::error_code ec;
        for (const auto& entry :
             dump_file_test::fs::directory_iterator(folder.path, ec)) {
            const std::string name = entry.path().filename().generic_u8string();
            if (name.size() < 18 ||
                name.compare(name.size() - 18, 18, ".havnejournal.lock") != 0) {
                names.push_back(name);
            }
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    /* The region's bytes as the node holds them */
    Bytes region(uint32_t address, uint32_t bytes) const
    {
        Bytes out;
        for (uint32_t i = 0; i < bytes; ++i) {
            out.push_back(ecuio_sim_memory_byte(node.s.memory, address + i));
        }
        return out;
    }

private:
    int64_t judged_back_ = -1;
    size_t sent_at_ = 0;
    bool aside_seen_ = false;
};

inline conversation_test::Made kernel_made(const kernel_test::Kernel& k = {})
{
    conversation_test::Made m = made();
    m.operations = k.json();
    m.files_extra = R"(, "kernel.bin": {"kind": "bin", "base64": ")" +
                    conversation_test::base64(k.blob) + "\"}";
    return m;
}

/* A module whose begin leaves it in the default session */
inline conversation_test::Made from_default(const PlanShape& plan,
                                            uint8_t flip = 0)
{
    GuestShape g;
    g.begin = 0;
    g.flip = flip;
    return made(g, plan);
}

/* The host's power as a case sets it: its percent and the seam's state */
struct HostPower {
    static inline std::atomic<int> state{0};
    static inline std::atomic<int> percent{-1};
    explicit HostPower(int p, int s = 0)
    {
        state = s;
        percent = p;
        ecuio_test_set_host_power(&read);
    }
    ~HostPower() { ecuio_test_set_host_power(nullptr); }
    HostPower(const HostPower&) = delete;
    HostPower& operator=(const HostPower&) = delete;
    static int read(int* out)
    {
        *out = percent;
        return state;
    }
};

/* A kernel read the simulated ECU serves, its helper the sim's own */
inline kernel_test::Kernel sim_kernel(const std::string& plan_extra = "")
{
    kernel_test::Kernel k;
    k.blob.resize(2000);
    EXPECT_EQ(ecuio_sim_kernel_image(k.blob.data(), 2000), 2000u);
    k.plan_extra = plan_extra;
    return k;
}

inline std::vector<std::string> closing_lines(const ecuio_session_t* s)
{
    std::vector<std::string> out;
    for (uint32_t i = 0; i < s->run_lines.count; ++i) {
        const std::string line = s->run_lines.text[i];
        if (line.rfind("run closing", 0) == 0) {
            out.push_back(line);
        }
    }
    return out;
}

} // namespace session_operation

#endif /* ECUIO_TESTS_SESSION_OPERATION_SUPPORT_H */
