#include "../conversation_session_support.h"
#include "core_test_support.h"

#include "conversation_registry.h"
#include "plugin/plugin_loader.h"

#include <gtest/gtest.h>

#include <string>

using conversation_session::Bench;
using conversation_session::Bound;
using conversation_session::DoorOpen;
using conversation_session::make_session;
using conversation_session::make_session_of;
using engine_talk_test::Bytes;

enum class KeyShape {
    right,
    wrong_bytes,
    wrong_length,
    negative_length,
    trap,
    spin,
    abi1
};

static wasm_builder::func key_func(KeyShape shape)
{
    using namespace wasm_builder;
    func f;
    f.params = {I32, I32};
    f.results = {I32};
    f.exported = "key";
    f.i32_locals = 2;
    if (shape == KeyShape::trap) {
        f.body = {UNREACHABLE};
        return f;
    }
    if (shape == KeyShape::spin) {
        f.body = {LOOP, VOID_BLOCK, BR, 0, END, I32_CONST, 4};
        return f;
    }
    if (shape == KeyShape::negative_length) {
        f.body = {I32_CONST, 0x7F};
        return f;
    }
    const uint8_t flip = shape == KeyShape::wrong_bytes ? 1 : 0;
    // clang-format off
    f.body = {
        I32_CONST, 0xB8, 0x17, I32_CONST, 0xC8, 0x00, 0x3A, 0, 0,
        I32_CONST, 0xB9, 0x17, I32_CONST, 0xC1, 0x00, 0x3A, 0, 0,
        I32_CONST, 0xBA, 0x17, I32_CONST, 0xD6, 0x00, 0x3A, 0, 0,
        I32_CONST, 0xBB, 0x17, I32_CONST, 0xCE, 0x00, 0x3A, 0, 0,
        I32_CONST, 0xBC, 0x17, I32_CONST, 0xC5, 0x00, 0x3A, 0, 0,
        LOCAL_GET, 1, LOCAL_SET, 2, I32_CONST, 0, LOCAL_SET, 3,
        BLOCK, VOID_BLOCK, LOOP, VOID_BLOCK, LOCAL_GET, 3, LOCAL_GET, 2, 0x4F,
        BR_IF, 1,
        I32_CONST, 0x80, 0x10, LOCAL_GET, 3, I32_ADD,
        I32_CONST, 0xFF, 0x07, LOCAL_GET, 2, I32_ADD, LOCAL_GET, 3, I32_SUB,
        0x2D, 0, 0,
        I32_CONST, 0xB8, 0x17, LOCAL_GET, 3, I32_CONST, 5, 0x70, I32_ADD,
        0x2D, 0, 0, 0x73, I32_CONST, flip, 0x73, 0x3A, 0, 0,
        LOCAL_GET, 3, I32_CONST, 1, I32_ADD, LOCAL_SET, 3, BR, 0, END, END,
        I32_CONST, 0, LOCAL_SET, 3, BLOCK, VOID_BLOCK, LOOP, VOID_BLOCK,
        LOCAL_GET, 3, LOCAL_GET, 2, 0x4F, BR_IF, 1,
        I32_CONST, 0x80, 0x08, LOCAL_GET, 3, I32_ADD,
        I32_CONST, 0x80, 0x10, LOCAL_GET, 3, I32_ADD, 0x2D, 0, 0, 0x3A, 0, 0,
        LOCAL_GET, 3, I32_CONST, 1, I32_ADD, LOCAL_SET, 3, BR, 0, END, END,
        LOCAL_GET, 2};
    // clang-format on
    if (shape == KeyShape::wrong_length) {
        f.body.insert(f.body.end(), {I32_CONST, 1, I32_ADD});
    }
    return f;
}

static wasm_builder::module key_guest(KeyShape shape = KeyShape::right)
{
    using namespace wasm_builder;
    module m;
    m.memory_max = 1;
    m.funcs.push_back(plain_func(
        "ecuio_abi",
        {I32_CONST, static_cast<uint8_t>(shape == KeyShape::abi1 ? 1 : 2)}));
    m.funcs.push_back(plain_func("ecuio_buffer", {I32_CONST, 0x80, 0x08}));
    m.funcs.push_back(key_func(shape));
    return m;
}

static conversation_test::Made key_made(KeyShape shape = KeyShape::right)
{
    conversation_test::Made m = conversation_session::made();
    m.module = key_guest(shape).build();
    return m;
}

static size_t keys_sent(const std::vector<Bytes>& sent)
{
    size_t n = 0;
    for (const Bytes& q : sent) {
        n += q.size() > 2 && q[0] == 0x27 && q[1] == 0x02;
    }
    return n;
}

static void unlock(Bench& bench, ecuio_session_t* s)
{
    bench.passes(8);
    const uint32_t before = bench.report().words_ended;
    ASSERT_EQ(ecuio_conversation_give_word(s, 0, 0x01, 1, 1), ECUIO_OK);
    bench.until_word_ended(before);
}

TEST(ConversationKeyTest, AKeyModuleUnlocksAndEachFaultIsARefusedUnlock)
{
    struct Row {
        const char* name;
        KeyShape shape;
        ecuio_conversation_fault fault;
    };
    const Row rows[] = {
        {"the right key", KeyShape::right, ecuio_conversation_fault::none},
        {"a key the module refuses", KeyShape::wrong_bytes,
         ecuio_conversation_fault::none},
        {"a key of another length", KeyShape::wrong_length,
         ecuio_conversation_fault::key},
        {"a negative length", KeyShape::negative_length,
         ecuio_conversation_fault::key},
        {"a trap", KeyShape::trap, ecuio_conversation_fault::trap},
        {"a spent budget", KeyShape::spin, ecuio_conversation_fault::budget},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        DoorOpen open;
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, key_made(row.shape)));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK)
            << ecuio_last_error_detail();
        Bench bench;
        ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
        ASSERT_NO_FATAL_FAILURE(unlock(bench, b.session.get()));
        EXPECT_EQ(bench.sent.front(), engine_talk_test::kEnter);
        const ecuio_conversation_report r = bench.report();
        EXPECT_EQ(bench.heard({0x27, 0x01}), 1u);
        const ecuio_bound_channel& ch =
            *ecuio_bound_channel_of(b.session.get(), 0);
        const bool refused = row.shape == KeyShape::wrong_bytes;
        EXPECT_EQ(ch.conversation.access.levels[0].failed, refused ? 1u : 0u);
        if (row.fault == ecuio_conversation_fault::none) {
            EXPECT_EQ(r.unlock, refused ? ecuio_unlock_state::failed
                                        : ecuio_unlock_state::unlocked);
            EXPECT_EQ(keys_sent(bench.sent), 1u);
            EXPECT_EQ(bench.ecu.security.unlocked, refused ? 0 : 0x01);
            if (refused) {
                ASSERT_EQ(ecuio_conversation_give_word(b.session.get(), 0, 0x01,
                                                       1, 1),
                          ECUIO_OK);
                bench.pass();
                EXPECT_EQ(bench.report().unlock, ecuio_unlock_state::delayed);
                EXPECT_EQ(bench.heard({0x27, 0x01}), 1u);
            }
            continue;
        }
        EXPECT_EQ(r.state, ecuio_conversation_state::faulted);
        EXPECT_EQ(r.fault, row.fault);
        EXPECT_EQ(r.unlock, ecuio_unlock_state::ended);
        EXPECT_EQ(keys_sent(bench.sent), 0u) << "no key guessed";
        EXPECT_EQ(bench.ecu.security.unlocked, 0);
        EXPECT_EQ(ecuio_conversation_give_word(b.session.get(), 0, 0x01, 1, 1),
                  ECUIO_OK);
        bench.passes(4);
        EXPECT_EQ(bench.heard({0x27, 0x01}), 1u) << "the module is done";
    }
}

TEST(ConversationKeyTest, AKeyModuleGetsALevelOfOneSeedByte)
{
    DoorOpen open;
    Bound b;
    conversation_test::Made m = key_made();
    m.group.security =
        R"([{"ecu": "pcm", "level": "01", "seed_bytes": 1, "key_bytes": 1, )"
        R"("delay_ms": 1000, "key_window_ms": 1000}])";
    ASSERT_NO_FATAL_FAILURE(make_session(&b, m));
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK)
        << ecuio_last_error_detail();
    Bench bench;
    bench.one_byte_seed = true;
    ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
    ASSERT_NO_FATAL_FAILURE(unlock(bench, b.session.get()));
    EXPECT_EQ(bench.report().unlock, ecuio_unlock_state::unlocked);
    EXPECT_EQ(bench.report().fault, ecuio_conversation_fault::none);
    EXPECT_EQ(bench.heard({0x27, 0x02, 0x12}), 1u);
}

TEST(ConversationKeyTest, AKeyModuleIsJudgedByTheKeyListAndImportsNothing)
{
    struct Row {
        const char* name;
        void (*shape)(wasm_builder::module&);
        const char* words;
    };
    const Row rows[] = {
        {"an import",
         [](wasm_builder::module& g) { g.imports.push_back({"env", "now"}); },
         "imports env.now: a plugin's module imports nothing"},
        {"a key of another type",
         [](wasm_builder::module& g) {
             g.funcs[2].params = {wasm_builder::I32};
         },
         "export key isn't a function of type (i32, i32) -> i32"},
        {"no buffer",
         [](wasm_builder::module& g) { g.funcs.erase(g.funcs.begin() + 1); },
         "lacks the export ecuio_buffer"},
        {"a begin beside the key",
         [](wasm_builder::module& g) {
             wasm_builder::func begin = wasm_builder::add_func("begin");
             g.funcs.push_back(begin);
         },
         "lacks the export next_request"},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        wasm_builder::module g = key_guest();
        row.shape(g);
        conversation_test::Made m = key_made();
        m.module = g.build();
        const std::string why = conversation_test::packed_refusal(m);
        EXPECT_NE(why.find("isn't a module this Havne runs"), std::string::npos)
            << why;
        EXPECT_NE(why.find(row.words), std::string::npos) << why;
    }
}

TEST(ConversationKeyTest, AKeyModuleRunsOnlyWhereConsentAndItsMapAllow)
{
    {
        conversation_test::Made m = key_made();
        m.format = "3";
        m.publisher = R"({"name": "Made-up Tools", "contact": "c", )"
                      R"("license": "MIT", "terms": "Use at your own risk."})";
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, m));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
        EXPECT_EQ(b.session->talk, nullptr);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "plugin talker's conversation part isn't in use: no "
                     "consent given");
        EXPECT_EQ(ecuio_conversation_give_word(b.session.get(), 0, 0x01, 1, 1),
                  ECUIO_ERR_INVALID_ARGUMENT);
    }
    DoorOpen open;
    {
        conversation_test::Made m = key_made();
        m.ecus = R"([{"id": "pcm", "rx": "7E8"}, {"id": "tcm", "rx": "7E9"}])";
        m.group.ecus = R"(["tcm"])";
        m.group.security = R"([{"ecu": "tcm", "level": "01", "seed_bytes": 4, )"
                           R"("key_bytes": 4}])";
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, m));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
        EXPECT_EQ(ecuio_bound_channel_of(b.session.get(), 0), nullptr);
        EXPECT_EQ(ecuio_conversation_give_word(b.session.get(), 0, 0x01, 1, 1),
                  ECUIO_ERR_INVALID_ARGUMENT);
    }
    {
        conversation_test::Made m = key_made();
        m.group.services = R"([{"sid": "22"}, )"
                           R"({"sid": "27", "sub": ["01", "02"]}])";
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, m));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
        Bench bench;
        ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
        bench.passes(4);
        EXPECT_EQ(bench.heard(engine_talk_test::kEnter), 0u);
        EXPECT_EQ(bench.report().state, ecuio_conversation_state::talking);
        EXPECT_EQ(bench.report().session, 0);
    }
    {
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, key_made()));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
        Bench bench;
        ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
        bench.passes(4);
        EXPECT_EQ(bench.heard(engine_talk_test::kEnter), 1u);
        EXPECT_EQ(bench.report().session, ECUIO_SESSION_EXTENDED);
    }
    {
        conversation_test::Made m = key_made();
        m.group.services = R"([{"sid": "22"}, )"
                           R"({"sid": "27", "sub": ["01", "02", "03"]}])";
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, m));
        ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
        Bench bench;
        ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
        bench.passes(4);
        EXPECT_EQ(bench.heard(engine_talk_test::kEnter), 0u);
        EXPECT_EQ(bench.report().session, 0);
    }
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, key_made(KeyShape::abi1)));
    EXPECT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_ERR_LOAD_FAILED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "plugin talker's module answers no guest ABI this core "
                 "speaks (ecuio_abi() must answer 2)");
    EXPECT_EQ(b.session->talk, nullptr);
}

TEST(ConversationKeyTest, ASubFunctionPastTheDeclaredCountDeclaresNoSession)
{
    conversation_test::Made m = key_made();
    m.group.services = R"([{"sid": "10", "sub": ["03"]}, )"
                       R"({"sid": "27", "sub": ["01", "02"]}])";
    DoorOpen open;
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, m));
    auto part = std::make_shared<ecuio_conversation_part>(
        *ecuio_conversation_of(b.session->active_signal_set));
    bool declared = false;
    for (ecuio_plugin_service_t& each : part->services) {
        if (each.sid == 0x10) {
            ASSERT_EQ(each.sub_count, 1u);
            each.subs[0] = 0x01;
            each.subs[1] = ECUIO_SESSION_EXTENDED;
            declared = true;
        }
    }
    ASSERT_TRUE(declared);
    b.session->conversation = part;
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
    bench.passes(4);
    EXPECT_EQ(bench.heard(engine_talk_test::kEnter), 0u);
    EXPECT_EQ(bench.report().session, 0);
}

TEST(ConversationKeyTest, AFormat4KeyModuleDeclaresItsServicesAndUnlocks)
{
    const conversation_test::bytes code = key_guest().build();
    const std::string package =
        R"({"havne_plugin": 4, "id": "talker", "name": "Talker", )"
        R"("version": "1.2.0", "requires": {"core": "0.1.0"}, )"
        R"("source": {"name": "t"}, "protocol": "uds", "target": "pcm", )"
        R"("publisher": {"name": "Made-up Tools", "contact": "c", )"
        R"("license": "MIT", "terms": "t"}, )"
        R"("ecus": [{"id": "pcm", "rx": "7E8"}], )"
        R"("variants": [{"id": "base", "files": ["a.json"]}], )"
        R"("files": {"a.json": )" +
        std::string(conversation_test::kData) +
        R"(, "key.wasm": {"kind": "wasm", "base64": ")" +
        conversation_test::base64(code) +
        R"("}}, "conversation": {"code": {"file": "key.wasm", "sha256": ")" +
        conversation_test::sha_of(code) +
        R"("}, "security": [{"level": "01", "seed_bytes": 4, )"
        R"("key_bytes": 4, "delay_ms": 1000, "key_window_ms": 1000}]}})";
    DoorOpen open;
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session_of(&b, package));
    const ecuio_conversation_part_ref part =
        ecuio_conversation_of(b.session->active_signal_set);
    ASSERT_NE(part, nullptr);
    ASSERT_EQ(part->services.size(), 2u);
    EXPECT_EQ(part->services[0].sid, 0x27);
    ASSERT_EQ(part->services[0].sub_count, 2u);
    EXPECT_EQ(part->services[0].subs[0], 0x01);
    EXPECT_EQ(part->services[0].subs[1], 0x02);
    EXPECT_EQ(part->services[1].sid, 0x10);
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK)
        << ecuio_last_error_detail();
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bench.start(b.session.get()));
    ASSERT_NO_FATAL_FAILURE(unlock(bench, b.session.get()));
    EXPECT_EQ(bench.sent.front(), engine_talk_test::kEnter);
    EXPECT_EQ(keys_sent(bench.sent), 1u);
    EXPECT_EQ(bench.ecu.security.unlocked, 0x01);
}

TEST(ConversationKeyTest, APartAndALoadedConversationAreNotKeyModulesByDefault)
{
    EXPECT_FALSE(ecuio_conversation_part{}.key_module);
    EXPECT_FALSE(ecuio_plugin_loader::conversation{}.key_module);
}
