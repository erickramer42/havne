
#ifndef ECUIO_TESTS_CONVERSATION_SUPPORT_H
#define ECUIO_TESTS_CONVERSATION_SUPPORT_H

#include "engine_talk_support.h"

#include "../core/src/conversation.h"

#include <deque>
#include <functional>
#include <memory>

namespace conversation_run {
using engine_talk_test::Bytes;
using engine_talk_test::Ecu;
using engine_talk_test::kMs;

constexpr uint32_t kRx = 0x7E8;
constexpr uint32_t kTx = 0x7E0;
inline const Bytes kRow = engine_talk_test::kRow;
inline const Bytes kGated = engine_talk_test::kGated;

constexpr int32_t kSeedsOwn = INT32_MIN;

struct Guest {
    uint32_t rx = kRx;
    uint32_t tx = kTx;
    int32_t begin_answer = 3;
    ecuio_guest_fault begin_fault = ecuio_guest_fault::none;
    std::deque<Bytes> requests;
    bool raw = false;
    int32_t raw_length = 0;
    ecuio_guest_fault next_fault = ecuio_guest_fault::none;
    int32_t fault_kind = 0;
    ecuio_guest_fault accept_fault = ecuio_guest_fault::none;
    int32_t key_len = kSeedsOwn;
    bool wrong_key = false;
    std::function<void()> on_seed;

    struct Accepted {
        int32_t kind;
        Bytes bytes;
    };
    std::vector<Accepted> accepted;
    int begins = 0;
    int polls = 0;
    int ends = 0;

    std::vector<Bytes> of_kind(int32_t kind) const
    {
        std::vector<Bytes> out;
        for (const Accepted& a : accepted) {
            if (a.kind == kind) {
                out.push_back(a.bytes);
            }
        }
        return out;
    }
};

inline ecuio_conversation_call guest_begin(void* ctx, uint32_t rx, uint32_t tx)
{
    Guest* g = static_cast<Guest*>(ctx);
    ++g->begins;
    EXPECT_EQ(rx, g->rx);
    EXPECT_EQ(tx, g->tx);
    ecuio_conversation_call c;
    c.value = g->begin_answer;
    c.fault = g->begin_fault;
    return c;
}

inline ecuio_conversation_call guest_next(void* ctx, uint8_t* buffer)
{
    Guest* g = static_cast<Guest*>(ctx);
    ++g->polls;
    ecuio_conversation_call c;
    if (g->next_fault != ecuio_guest_fault::none) {
        c.fault = g->next_fault;
        g->next_fault = ecuio_guest_fault::none;
        return c;
    }
    if (g->raw) {
        g->raw = false;
        c.value = g->raw_length;
        return c;
    }
    if (g->requests.empty()) {
        return c;
    }
    const Bytes q = g->requests.front();
    g->requests.pop_front();
    std::memcpy(buffer, q.data(), q.size());
    c.value = static_cast<int32_t>(q.size());
    return c;
}

inline ecuio_conversation_call guest_accept(void* ctx, int32_t kind,
                                            uint8_t* buffer, uint32_t len)
{
    Guest* g = static_cast<Guest*>(ctx);
    g->accepted.push_back({kind, Bytes(buffer, buffer + len)});
    ecuio_conversation_call c;
    if (kind == g->fault_kind && g->accept_fault != ecuio_guest_fault::none) {
        c.fault = g->accept_fault;
        return c;
    }
    if (kind != ECUIO_GUEST_SEED) {
        return c;
    }
    if (g->on_seed) {
        g->on_seed();
    }
    const uint32_t n = len - 1;
    uint8_t key[64] = {};
    ecuio_sim_security_key(buffer + 1, n, key);
    if (g->wrong_key) {
        key[0] = static_cast<uint8_t>(key[0] ^ 0xFF);
    }
    std::memcpy(buffer, key, n);
    c.value = g->key_len != kSeedsOwn ? g->key_len : static_cast<int32_t>(n);
    return c;
}

inline void guest_end(void* ctx)
{
    ++static_cast<Guest*>(ctx)->ends;
}

inline ecuio_conversation_ops ops_of(Guest* g)
{
    ecuio_conversation_ops ops;
    ops.ctx = g;
    ops.begin = guest_begin;
    ops.next_request = guest_next;
    ops.accept = guest_accept;
    ops.end = guest_end;
    return ops;
}

inline ecuio_plugin_service_t service(uint8_t sid,
                                      std::initializer_list<uint8_t> subs)
{
    ecuio_plugin_service_t s = {};
    s.struct_size = sizeof s;
    s.sid = sid;
    for (uint8_t sub : subs) {
        s.subs[s.sub_count++] = sub;
    }
    return s;
}

inline ecuio_plugin_security_level_t level(uint8_t lvl, uint8_t bytes,
                                           uint32_t rx = kRx)
{
    ecuio_plugin_security_level_t l = {};
    l.struct_size = sizeof l;
    l.rx_id = rx;
    l.level = lvl;
    l.seed_bytes = bytes;
    l.key_bytes = bytes;
    l.delay_ms = 10000;
    l.key_window_ms = 1000;
    return l;
}

inline std::vector<ecuio_plugin_service_t> default_services()
{
    return {service(0x22, {}), service(0x19, {0x02}), service(0x2C, {0x01}),
            service(0x27, {0x01, 0x02, 0x03, 0x04})};
}

inline std::vector<ecuio_plugin_security_level_t> default_levels()
{
    return {level(0x01, 4), level(0x03, 16)};
}

struct Bench {
    std::unique_ptr<ecuio_request_engine> e =
        std::make_unique<ecuio_request_engine>();
    std::unique_ptr<ecuio_conversation> v =
        std::make_unique<ecuio_conversation>();
    Guest guest;
    Ecu ecu;
    int64_t now = 0;
    std::vector<Bytes> sent;
    Bytes lose_on;
    Bytes pending_on;
    Bytes fail_on;
    std::vector<ecuio_plugin_service_t> services = default_services();
    std::vector<ecuio_plugin_security_level_t> levels = default_levels();

    void start()
    {
        ASSERT_NO_FATAL_FAILURE(engine_talk_test::engine(e.get()));
        ecu.now = &now;
        ecu.security.strict = true;
        ASSERT_TRUE(ecuio_conversation_init(
            v.get(), ops_of(&guest), 0, kRx, kTx, services.data(),
            static_cast<uint32_t>(services.size()), levels.data(),
            static_cast<uint32_t>(levels.size())));
        ecuio_conversation_begin(v.get(), e.get(), now);
        if (guest.begin_answer != ECUIO_SESSION_EXTENDED ||
            v->report.state != ecuio_conversation_state::talking) {
            return;
        }
        for (int i = 0;
             i < 6 && e->chans[0].session_step != ECUIO_SESSION_STATE_ENTERED;
             ++i) {
            pass();
        }
        ASSERT_EQ(e->chans[0].session_step, ECUIO_SESSION_STATE_ENTERED);
        passes(2);
        sent.clear();
        ecu.heard.clear();
    }

    Bytes answer(const Bytes& q)
    {
        if (!lose_on.empty() && q == lose_on) {
            lose_on.clear();
            ecu.heard.push_back(q);
            return {0x7F, q[0], 0x7F};
        }
        return ecu(q);
    }

    void frame(const Bytes& b)
    {
        (void)ecuio_engine_on_frame(e.get(), 0, b.data(),
                                    static_cast<uint16_t>(b.size()), now,
                                    nullptr);
        ecuio_conversation_frame(v.get(), e.get(), b.data(),
                                 static_cast<uint32_t>(b.size()));
    }

    Bytes pass()
    {
        ecuio_conversation_step(v.get(), e.get(), now);
        const int32_t r = ecuio_engine_due(e.get(), 0, now);
        if (r == ECUIO_ENGINE_NONE) {
            now += ECUIO_ENGINE_GAP_US;
            ecuio_conversation_step(v.get(), e.get(), now);
            return {};
        }
        const Bytes q = engine_talk_test::wire(e.get(), 0, r);
        const bool fails = !fail_on.empty() && q == fail_on;
        ecuio_engine_sent(e.get(), 0, r, !fails, now);
        if (fails) {
            fail_on.clear();
        } else {
            sent.push_back(q);
            reply_to(q);
        }
        now += ECUIO_ENGINE_GAP_US;
        ecuio_conversation_step(v.get(), e.get(), now);
        return q;
    }

    void reply_to(const Bytes& q)
    {
        if (!pending_on.empty() && q == pending_on) {
            pending_on.clear();
            now += 2 * kMs;
            frame({0x7F, q[0], 0x78});
        }
        const Bytes reply = answer(q);
        if (reply.empty()) {
            now += ECUIO_ENGINE_WAIT_US;
            EXPECT_TRUE(ecuio_engine_expire(e.get(), 0, now));
        } else {
            now += 4 * kMs;
            frame(reply);
        }
    }

    void until_offered()
    {
        for (int i = 0; i < 100 && !e->chans[0].talk.offered; ++i) {
            now += 10 * kMs;
            ecuio_conversation_step(v.get(), e.get(), now);
        }
        ASSERT_TRUE(e->chans[0].talk.offered);
    }

    void passes(int n)
    {
        for (int i = 0; i < n; ++i) {
            pass();
        }
    }

    void until_faulted(int n = 20)
    {
        for (int i = 0;
             i < n && v->report.state == ecuio_conversation_state::talking;
             ++i) {
            pass();
        }
    }

    void until_word_ended(int n = 40)
    {
        const uint32_t before = v->report.words_ended;
        for (int i = 0; i < n && v->report.words_ended == before; ++i) {
            pass();
        }
    }

    const ecuio_security::level_state& lvl(uint8_t l) const
    {
        return v->access.levels[ecuio_security::find_level(v->access, l)];
    }
};

inline size_t heard(const Bench& b, const Bytes& q)
{
    return engine_talk_test::count_of(b.sent, q);
}
} // namespace conversation_run

#endif /* ECUIO_TESTS_CONVERSATION_SUPPORT_H */
