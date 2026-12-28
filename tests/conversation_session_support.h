
#ifndef ECUIO_TESTS_CONVERSATION_SESSION_SUPPORT_H
#define ECUIO_TESTS_CONVERSATION_SESSION_SUPPORT_H

#include "core/request/engine_talk_support.h"
#include "core/plugin/plugin_conversation_support.h"

#include "../core/src/request/request_conversation.h"

#include <ecuio/internal.h>
#include <ecuio/plugin.h>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>

namespace conversation_session {
using engine_talk_test::Bytes;
using engine_talk_test::Ecu;

constexpr uint8_t kBufferLeb[2] = {0x80, 0x08};

inline wasm_builder::func accept_func(uint8_t flip)
{
    using namespace wasm_builder;
    func f;
    f.params = {I32, I32};
    f.results = {I32};
    f.exported = "accept";
    f.i32_locals = 2;
    // clang-format off
    f.body = {
        0x20, 0, I32_CONST, 3, 0x47, 0x04, VOID_BLOCK, I32_CONST, 0, 0x0F,
        0x0B,
        I32_CONST, 0xB8, 0x17, I32_CONST, 0xC8, 0x00, 0x3A, 0, 0,
        I32_CONST, 0xB9, 0x17, I32_CONST, 0xC1, 0x00, 0x3A, 0, 0,
        I32_CONST, 0xBA, 0x17, I32_CONST, 0xD6, 0x00, 0x3A, 0, 0,
        I32_CONST, 0xBB, 0x17, I32_CONST, 0xCE, 0x00, 0x3A, 0, 0,
        I32_CONST, 0xBC, 0x17, I32_CONST, 0xC5, 0x00, 0x3A, 0, 0,
        0x20, 1, I32_CONST, 1, I32_SUB, 0x21, 2, I32_CONST, 0, 0x21, 3,
        0x02, VOID_BLOCK, 0x03, VOID_BLOCK, 0x20, 3, 0x20, 2, 0x4F, 0x0D, 1,
        I32_CONST, 0x80, 0x10, 0x20, 3, I32_ADD,
        I32_CONST, 0x80, 0x08, 0x20, 2, I32_ADD, 0x20, 3, I32_SUB, 0x2D, 0,
        0,
        I32_CONST, 0xB8, 0x17, 0x20, 3, I32_CONST, 5, 0x70, I32_ADD, 0x2D, 0,
        0, 0x73,
        I32_CONST, static_cast<uint8_t>(flip & 0x3F), 0x73, 0x3A, 0, 0,
        0x20, 3, I32_CONST, 1, I32_ADD, 0x21, 3, 0x0C, 0, 0x0B, 0x0B,
        I32_CONST, 0, 0x21, 3, 0x02, VOID_BLOCK, 0x03, VOID_BLOCK, 0x20, 3,
        0x20, 2, 0x4F, 0x0D, 1, I32_CONST, 0x80, 0x08, 0x20, 3, I32_ADD,
        I32_CONST, 0x80, 0x10, 0x20, 3, I32_ADD, 0x2D, 0, 0, 0x3A, 0, 0,
        0x20, 3, I32_CONST, 1, I32_ADD, 0x21, 3, 0x0C, 0, 0x0B, 0x0B,
        0x20, 2};
    // clang-format on
    return f;
}

struct GuestShape {
    uint8_t abi = 1;
    bool buffer_inside = true;
    uint8_t begin = 3;
    uint8_t flip = 0;
    bool begin_spins = false;
    bool long_request = false;
    bool end_marks = false;
    bool polls = false;
};

constexpr uint32_t kEndMark = 3500;

inline wasm_builder::module unlocking_guest(const GuestShape& shape = {})
{
    using namespace wasm_builder;
    module m;
    m.memory_max = 1;
    m.funcs.push_back(plain_func("ecuio_abi", {I32_CONST, shape.abi}));
    m.funcs.push_back(
        shape.buffer_inside
            ? plain_func("ecuio_buffer",
                         {I32_CONST, kBufferLeb[0], kBufferLeb[1]})
            : plain_func("ecuio_buffer", {I32_CONST, 0x80, 0xF0, 0x03}));
    func two;
    two.params = {I32, I32};
    two.results = {I32};
    two.body = {I32_CONST, shape.begin};
    if (shape.begin_spins) {
        two.i32_locals = 1;
        two.body = {I32_CONST, 0xA0, 0x9C, 0x01, 0x21, 2, 0x03, VOID_BLOCK,
                    0x20, 2, I32_CONST, 1, I32_SUB, 0x22, 2, 0x0D, 0, 0x0B,
                    I32_CONST, shape.begin};
    }
    two.exported = "begin";
    m.funcs.push_back(two);
    if (shape.polls) {
        m.funcs.push_back(plain_func("next_request", {I32_CONST,
                                                      kBufferLeb[0],
                                                      kBufferLeb[1],
                                                      I32_CONST,
                                                      0x22,
                                                      0x3A,
                                                      0,
                                                      0,
                                                      I32_CONST,
                                                      kBufferLeb[0],
                                                      kBufferLeb[1],
                                                      I32_CONST,
                                                      0xD2,
                                                      0x01,
                                                      0x3A,
                                                      0,
                                                      1,
                                                      I32_CONST,
                                                      kBufferLeb[0],
                                                      kBufferLeb[1],
                                                      I32_CONST,
                                                      0x10,
                                                      0x3A,
                                                      0,
                                                      2,
                                                      I32_CONST,
                                                      3}));
    } else {
        m.funcs.push_back(
            shape.long_request
                ? plain_func("next_request",
                             {I32_CONST, kBufferLeb[0], kBufferLeb[1],
                              I32_CONST, 0xAB, 0x01, 0x3A, 0, 0, I32_CONST,
                              0x88, 0x27})
                : plain_func("next_request", {I32_CONST, 0}));
    }
    m.funcs.push_back(accept_func(shape.flip));
    m.funcs.push_back(
        shape.end_marks
            ? plain_func("end", {I32_CONST, 0xAC, 0x1B, I32_CONST, 1, 0x3A, 0, 0},
                         false)
            : plain_func("end", {}, false));
    return m;
}

inline conversation_test::Made made(const GuestShape& shape = {},
                                    const char* budget = "250000")
{
    conversation_test::Made m;
    m.module = unlocking_guest(shape).build();
    m.group.budget = budget;
    m.ecus = R"([{"id": "pcm", "rx": "7E8"}])";
    m.group.ecus = R"(["pcm"])";
    m.group.security =
        R"([{"ecu": "pcm", "level": "01", "seed_bytes": 4, "key_bytes": 4, )"
        R"("delay_ms": 1000, "key_window_ms": 1000}])";
    return m;
}

struct SessionFree {
    void operator()(ecuio_session_t* s) const { ecuio_session_destroy(s); }
};
using Session = std::unique_ptr<ecuio_session_t, SessionFree>;

struct DoorOpen {
    DoorOpen() { ecuio_test_conversation_binding(1); }
    ~DoorOpen() { ecuio_test_conversation_binding(0); }
    DoorOpen(const DoorOpen&) = delete;
    DoorOpen& operator=(const DoorOpen&) = delete;
};

struct Registered {
    conversation_test::Plugin plugin;
    char name[64] = {};
};

inline void register_made(Registered* out, const conversation_test::Made& m)
{
    out->plugin = conversation_test::load_packed(m.json());
    ASSERT_NE(out->plugin, nullptr) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_plugin_register(out->plugin.get(), 0, out->name,
                                    sizeof out->name),
              ECUIO_OK);
}

inline void create_session(Session* out, const std::string& uri)
{
    ecuio_session_t* raw = nullptr;
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &raw), ECUIO_OK)
        << uri << ": " << ecuio_last_error_detail();
    out->reset(raw);
}

template <typename Pred>
ecuio_channel_conversation_t report_when(ecuio_session_t* s, Pred pred)
{
    ecuio_channel_conversation_t c{};
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do {
        EXPECT_EQ(ecuio_session_get_channel_conversation(s, 0, &c), ECUIO_OK);
        if (pred(c)) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while (std::chrono::steady_clock::now() < deadline);
    return c;
}

inline ecuio_channel_conversation_t report_talking(ecuio_session_t* s)
{
    return report_when(s, [](const ecuio_channel_conversation_t& r) {
        return r.state == ECUIO_CONVERSATION_TALKING;
    });
}

inline ecuio_channel_conversation_t report_unlock_settled(ecuio_session_t* s)
{
    return report_when(s, [](const ecuio_channel_conversation_t& r) {
        return r.unlock == ECUIO_UNLOCK_UNLOCKED ||
               r.unlock == ECUIO_UNLOCK_FAILED ||
               r.unlock == ECUIO_UNLOCK_ENDED;
    });
}

inline void ask_unlock(ecuio_session_t* s, ecuio_channel_conversation_t* c,
                       uint32_t* wait = nullptr)
{
    ecuio_status_t rc = ECUIO_ERR_REPORT_CHANGED;
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (rc == ECUIO_ERR_REPORT_CHANGED &&
           std::chrono::steady_clock::now() < deadline) {
        ASSERT_EQ(ecuio_session_get_channel_conversation(s, 0, c), ECUIO_OK);
        rc = ecuio_session_security_unlock(s, 0, 0x01, c->generation, wait);
    }
    ASSERT_EQ(rc, ECUIO_OK) << ecuio_last_error_detail();
}

struct Bound {
    conversation_test::Plugin plugin;
    Session session;
};

inline void make_session_of(Bound* out, const std::string& package,
                            const char* uri = "elm327://bench")
{
    out->plugin = conversation_test::load_packed(package);
    ASSERT_NE(out->plugin, nullptr) << ecuio_last_error_detail();
    char name[64] = {};
    ASSERT_EQ(ecuio_plugin_register(out->plugin.get(), 0, name, sizeof name),
              ECUIO_OK);
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create(
                  (std::string("mock://x?profile=") + name).c_str(), &s),
              ECUIO_OK)
        << ecuio_last_error_detail();
    out->session.reset(s);
    s->uri = uri;
    ASSERT_FALSE(s->module_rx.empty());
    ASSERT_EQ(s->module_rx[0], 0x7E8u);
    ASSERT_EQ(s->module_tx[0], 0x7E0u);
}

inline void make_session(Bound* out, const conversation_test::Made& m,
                         const char* uri = "elm327://bench")
{
    make_session_of(out, m.json(), uri);
}

struct Bench {
    static constexpr uint32_t kSameChannel = UINT32_MAX;

    ecuio_session_t* s = nullptr;
    std::unique_ptr<ecuio_request_engine> e =
        std::make_unique<ecuio_request_engine>();
    Ecu ecu;
    Ecu mate;
    int64_t now = 0;
    std::vector<Bytes> sent;
    std::vector<Bytes> mate_sent;
    uint32_t channel = 0;
    uint32_t mate_channel = kSameChannel;
    uint32_t hook_channel = kSameChannel;
    bool one_byte_seed = false;
    int64_t pass_cap_us = ECUIO_CONVERSATION_PASS_US;

    void start(ecuio_session_t* session, uint32_t on = 0, bool pair = false)
    {
        s = session;
        channel = on;
        mate_channel = pair ? 1 - on : kSameChannel;
        ASSERT_TRUE(ecuio_engine_init(e.get(), pair ? 2 : on + 1));
        e->pdu_max = ECUIO_ENGINE_PDU_MAX;
        for (const uint32_t c : {channel, mate_channel}) {
            if (c == kSameChannel) {
                continue;
            }
            for (const Bytes* row :
                 {&engine_talk_test::kRow, &engine_talk_test::kGated}) {
                ASSERT_EQ(ecuio_engine_add(e.get(), c, row->data(), 3),
                          ecuio_engine_add_result::added);
            }
        }
        e->probe = true;
        for (Ecu* who : {&ecu, &mate}) {
            who->now = &now;
            who->security.strict = true;
        }
        ecuio_conversations_start(s, e.get(), now);
    }

    Ecu& module_on(uint32_t c) { return c == channel ? ecu : mate; }

    Bytes answer(const Bytes& q, uint32_t c)
    {
        Ecu& who = module_on(c);
        if (one_byte_seed && q.size() >= 2 && q[0] == 0x27) {
            who.heard.push_back(q);
            return q[1] == 0x01 ? Bytes{0x67, 0x01, 0x5A} : Bytes{0x67, 0x02};
        }
        if (q == engine_talk_test::kGated && who.security.unlocked == 0) {
            who.heard.push_back(q);
            return {0x7F, 0x22, 0x33};
        }
        return who(q);
    }

    Bytes answer(const Bytes& q) { return answer(q, channel); }

    void frame_on(uint32_t c, const Bytes& b)
    {
        (void)ecuio_engine_on_frame(e.get(), c, b.data(),
                                    static_cast<uint16_t>(b.size()), now,
                                    nullptr);
        ecuio_conversations_frame(
            s, e.get(), hook_channel == kSameChannel ? c : hook_channel,
            b.data(), static_cast<uint32_t>(b.size()));
    }

    void frame(const Bytes& b) { frame_on(channel, b); }

    void ask(uint32_t c)
    {
        const int32_t r = ecuio_engine_due(e.get(), c, now);
        if (r == ECUIO_ENGINE_NONE) {
            return;
        }
        const Bytes q = engine_talk_test::wire(e.get(), c, r);
        ecuio_engine_sent(e.get(), c, r, true, now);
        (c == channel ? sent : mate_sent).push_back(q);
        const Bytes reply = answer(q, c);
        if (reply.empty()) {
            now += ECUIO_ENGINE_WAIT_US;
            (void)ecuio_engine_expire(e.get(), c, now);
        } else {
            now += 4 * engine_talk_test::kMs;
            frame_on(c, reply);
        }
    }

    void pass()
    {
        for (uint32_t c = 0; c < e->chan_count; ++c) {
            if (c == channel || c == mate_channel) {
                ask(c);
            }
        }
        now += ECUIO_ENGINE_GAP_US;
        ecuio_step_conversations(s, e.get(), now, pass_cap_us);
    }

    void passes(int n)
    {
        for (int i = 0; i < n; ++i) {
            pass();
        }
    }

    ecuio_conversation_report report_of(uint32_t c,
                                        uint32_t* generation = nullptr) const
    {
        ecuio_conversation_report r;
        uint32_t g = 0;
        EXPECT_TRUE(ecuio_conversation_report_of(s, c, &r, &g));
        if (generation != nullptr) {
            *generation = g;
        }
        return r;
    }

    ecuio_conversation_report report(uint32_t* generation = nullptr) const
    {
        return report_of(channel, generation);
    }

    void until_word_ended(uint32_t before, int n = 60)
    {
        for (int i = 0; i < n && report().words_ended == before; ++i) {
            pass();
        }
    }

    size_t heard(const Bytes& q) const
    {
        size_t k = 0;
        for (const Bytes& b : sent) {
            k += b == q;
        }
        return k;
    }
};

inline conversation_test::Made made_pair(const GuestShape& shape = {})
{
    conversation_test::Made m = made(shape);
    m.ecus = R"([{"id": "pcm", "rx": "7E8"}, {"id": "tcm", "rx": "7E9"}])";
    m.group.ecus = R"(["pcm", "tcm"])";
    m.group.security =
        R"([{"ecu": "pcm", "level": "01", "seed_bytes": 4, "key_bytes": 4, )"
        R"("delay_ms": 1000, "key_window_ms": 1000}, )"
        R"({"ecu": "tcm", "level": "01", "seed_bytes": 4, "key_bytes": 4, )"
        R"("delay_ms": 1000, "key_window_ms": 1000}])";
    return m;
}

inline conversation_test::Made made3(bool passive = false)
{
    conversation_test::Made m = made();
    m.format = "3";
    m.publisher = R"({"name": "Made-up Tools", "contact": "c", )"
                  R"("license": "MIT", "terms": "Use at your own risk."})";
    if (passive) {
        m.data = R"({"havne_signals": 3, "needs": ["x"], "signals": )"
                 R"([{"key": "c", "name": "C", "kind": "computed", )"
                 R"("expr": "x"}]})";
    }
    return m;
}

inline std::string print_of(const ecuio_plugin_t* p)
{
    ecuio_plugin_fingerprint_t f{};
    f.struct_size = sizeof f;
    EXPECT_EQ(ecuio_plugin_fingerprint(p, &f), ECUIO_OK);
    return std::string(reinterpret_cast<const char*>(f.fingerprint), 32);
}

struct Store {
    std::string path;
    ecuio_consent_store_t* store = nullptr;
    explicit Store(const char* name)
        : path(testing::TempDir() + std::string(name))
    {
        std::remove(path.c_str());
        EXPECT_EQ(ecuio_consent_store_open(path.c_str(), &store), ECUIO_OK);
    }
    ~Store()
    {
        ecuio_consent_store_close(store);
        std::remove(path.c_str());
        std::remove((path + ".lock").c_str());
    }
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
};

inline void give_and_apply(const char* file, const ecuio_plugin_t* p,
                           ecuio_session_t* s)
{
    const std::string path = testing::TempDir() + file;
    std::remove(path.c_str());
    ecuio_consent_store_t* store = nullptr;
    ASSERT_EQ(ecuio_consent_store_open(path.c_str(), &store), ECUIO_OK);
    EXPECT_EQ(ecuio_consent_store_give(store, p, 1795132800), ECUIO_OK)
        << ecuio_last_error_detail();
    const std::string print = print_of(p);
    EXPECT_EQ(ecuio_session_apply_consent(
                  s, store, reinterpret_cast<const uint8_t*>(print.data())),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_consent_store_close(store);
    std::remove(path.c_str());
    std::remove((path + ".lock").c_str());
}

inline uint32_t wants_consent(const ecuio_session_t* s)
{
    uint32_t out = 7;
    EXPECT_EQ(ecuio_session_wants_consent(s, &out), ECUIO_OK);
    return out;
}

inline std::string print_prefix_of(const ecuio_plugin_t* p)
{
    static const char digits[] = "0123456789abcdef";
    const std::string print = print_of(p);
    std::string out;
    for (size_t i = 0; i < 8; ++i) {
        const auto b = static_cast<uint8_t>(print[i]);
        out += digits[b >> 4];
        out += digits[b & 0xF];
    }
    return out;
}
} // namespace conversation_session

#endif
