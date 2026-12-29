
#include "case_rows.h"
#include "core_test_support.h"
#include "plugin/plugin_conversation_support.h"

#include "conversation_registry.h"
#include "session.h"

#include <gtest/gtest.h>

#include <cstring>
#include <string>

namespace {
using conversation_test::load_packed;
using conversation_test::Made;
using conversation_test::Plugin;

const ecuio_signal_set_t* set_of(const char* name)
{
    const ecuio_signal_set_t* set = nullptr;
    EXPECT_EQ(ecuio_profile_lookup(name, &set), ECUIO_OK);
    return set;
}

std::string uri_of(const char* name)
{
    return std::string("mock://x?profile=") + name;
}

CASE_ROWS(session_holds, case_rows::None);

CASE_ROW(session_holds, a_session_holds_the_part_and_free_waits_for_it,
         no_fixture)
{
    const size_t before = ecuio_conversation_kept();
    Plugin p = load_packed(Made{}.json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    char name[64] = {};
    ASSERT_EQ(ecuio_plugin_register(p.get(), 0, name, sizeof name), ECUIO_OK);
    EXPECT_EQ(ecuio_conversation_kept(), before + 1);
    const ecuio_conversation_part_ref part =
        ecuio_conversation_of(set_of(name));
    ASSERT_NE(part, nullptr);
    EXPECT_EQ(part->plugin_id, "talker");
    EXPECT_EQ(part->plugin_version, "1.2.0");
    EXPECT_EQ(part->code, Made{}.module);
    ASSERT_EQ(part->ecus.size(), 2u);
    EXPECT_EQ(part->ecus[0].id, "tcm");
    EXPECT_EQ(part->ecus[0].rx, 0x7E9u);
    EXPECT_EQ(part->ecus[0].tx, 0x7E1u);
    EXPECT_EQ(part->levels.size(), 2u);
    EXPECT_EQ(part->services.size(), 4u);
    EXPECT_EQ(part->budget, 250000u);
    ecuio_plugin_conversation_t c = conversation_test::conversation_of(p.get());
    EXPECT_EQ(std::memcmp(part->sha256, c.code_sha256, 32), 0);

    const ecuio_signal_file_t* variant = ecuio_plugin_variant_file(p.get(), 0);
    EXPECT_EQ(ecuio_plugin_register_merged(p.get(), variant, "own-a"),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_merge_options_t options{};
    options.struct_size = sizeof options;
    ecuio_signal_file_t* merged = nullptr;
    ASSERT_EQ(ecuio_signal_file_merge(&variant, 1, &options, &merged), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_signal_set_t* merged_set = ecuio_signal_file_set(merged);
    ASSERT_EQ(ecuio_plugin_register_merged(p.get(), merged, "own-a"), ECUIO_OK);
    ASSERT_EQ(ecuio_plugin_register_merged(p.get(), merged, "own-b"), ECUIO_OK);
    ecuio_session_t* m = nullptr;
    ASSERT_EQ(ecuio_session_create(uri_of("own-a").c_str(), &m), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(m->conversation, part);
    ecuio_session_destroy(m);
    std::string other = Made{}.json();
    other.replace(other.find(R"("talker")"), 8, R"("others")");
    Plugin twin = load_packed(Made{}.json());
    Plugin stranger = load_packed(other);
    ASSERT_NE(stranger, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_plugin_register_merged(twin.get(), merged, "own-c"),
              ECUIO_ERR_IN_USE);
    EXPECT_EQ(ecuio_plugin_register_merged(twin.get(), merged, "Own C"),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_register_merged(stranger.get(), merged, "own-c"),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_conversation_of(merged_set), part);
    ASSERT_EQ(ecuio_profile_unregister("own-a"), ECUIO_OK);
    EXPECT_EQ(ecuio_conversation_of(merged_set), part) << "own-b names it";
    ASSERT_EQ(ecuio_profile_unregister("own-b"), ECUIO_OK);
    EXPECT_EQ(ecuio_conversation_of(merged_set), nullptr);
    ASSERT_EQ(ecuio_plugin_register_merged(p.get(), merged, "own-a"), ECUIO_OK);
    EXPECT_EQ(ecuio_conversation_kept(), before + 2);

    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create(uri_of(name).c_str(), &s), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(s->conversation, part);
    ecuio_plugin_t* raw = p.release();
    EXPECT_EQ(ecuio_plugin_free(raw), ECUIO_ERR_IN_USE);
    EXPECT_EQ(ecuio_conversation_kept(), before + 2) << "nothing forgotten";
    ecuio_session_destroy(s);
    EXPECT_EQ(ecuio_plugin_free(raw), ECUIO_OK);
    EXPECT_EQ(ecuio_conversation_kept(), before + 1) << "the merged set's";
    ASSERT_EQ(ecuio_session_create(uri_of("own-a").c_str(), &m), ECUIO_OK);
    EXPECT_EQ(m->conversation, part) << "outlives its plugin";
    ecuio_session_destroy(m);
    ecuio_signal_file_free(merged);
    EXPECT_EQ(ecuio_conversation_kept(), before) << "forgotten at free";
    ASSERT_EQ(ecuio_profile_unregister("own-a"), ECUIO_OK);
    EXPECT_EQ(part->plugin_id, "talker") << "a holder's copy lives on";
}

} // namespace

TEST(ConversationRegistryTest, ASessionHoldsThePartAndFreeWaitsForIt)
{
    CASE_ROWS_RUN(session_holds);
}

TEST(ConversationRegistryTest, APartWithNoFingerprintIsNoMatchForAPublishersPlugin)
{
    Made made;
    made.format = "3";
    made.publisher =
        R"({"name": "n", "contact": "c", "license": "l", "terms": "t"})";
    Plugin p = load_packed(made.json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    const ecuio_signal_file_t* variant = ecuio_plugin_variant_file(p.get(), 0);
    ecuio_merge_options_t options{};
    options.struct_size = sizeof options;
    ecuio_signal_file_t* merged = nullptr;
    ASSERT_EQ(ecuio_signal_file_merge(&variant, 1, &options, &merged), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_plugin_register_merged(p.get(), merged, "fp-own"),
              ECUIO_OK);
    ASSERT_EQ(ecuio_profile_unregister("fp-own"), ECUIO_OK);

    size_t length = 0;
    const char* text = ecuio_signal_file_text(merged, &length);
    std::string bare(text, length);
    const size_t at = bare.find("\"fingerprint\"");
    ASSERT_NE(at, std::string::npos) << "the part carries it";
    bare.replace(at, 13, "\"x-fingerprint\"");
    ecuio_signal_file_t* claimed = nullptr;
    ASSERT_EQ(ecuio_signal_file_load_with(bare.data(), bare.size(),
                                          ECUIO_SIGNAL_FILE_LOAD_SET, &claimed),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_plugin_register_merged(p.get(), claimed, "fp-claimed"),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "id and version alone name the plugin";
    ecuio_signal_file_free(claimed);
    ecuio_signal_file_free(merged);
}

TEST(ConversationRegistryTest, APluginWithNoPublisherStillOwnsItsFingerprintlessPart)
{
    Plugin p = load_packed(Made{}.json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    const ecuio_signal_file_t* variant = ecuio_plugin_variant_file(p.get(), 0);
    ecuio_merge_options_t options{};
    options.struct_size = sizeof options;
    ecuio_signal_file_t* merged = nullptr;
    ASSERT_EQ(ecuio_signal_file_merge(&variant, 1, &options, &merged), ECUIO_OK)
        << ecuio_last_error_detail();
    size_t length = 0;
    const char* text = ecuio_signal_file_text(merged, &length);
    EXPECT_EQ(std::string(text, length).find("\"fingerprint\""),
              std::string::npos)
        << "no publisher, nothing for a consent to name";
    EXPECT_EQ(ecuio_plugin_register_merged(p.get(), merged, "fp-bare"),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_profile_unregister("fp-bare"), ECUIO_OK);
    ecuio_signal_file_free(merged);
}

TEST(ConversationRegistryTest, OutOfMemoryAnywhereInRegisterOrCreateIsAnswered)
{
    const size_t before = ecuio_conversation_kept();
    unsigned long news = 0;
    {
        Plugin p = load_packed(Made{}.json());
        ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
        const unsigned long at = news_on_this_thread();
        ASSERT_EQ(ecuio_plugin_register(p.get(), 0, nullptr, 0), ECUIO_OK);
        news = news_on_this_thread() - at;
    }
    ASSERT_EQ(ecuio_conversation_kept(), before);
    ASSERT_GT(news, 3u) << "the part's copy, the table, the registry";
    unsigned long refused = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        Plugin p = load_packed(Made{}.json());
        ASSERT_NE(p, nullptr);
        char name[64] = {};
        ecuio_status_t rc = ECUIO_OK;
        bool threw = false;
        fail_new_on_this_thread(n);
        try {
            rc = ecuio_plugin_register(p.get(), 0, name, sizeof name);
        } catch (...) {
            threw = true;
        }
        fail_new_on_this_thread(0);
        ASSERT_FALSE(threw) << "register threw at allocation " << n;
        if (rc != ECUIO_OK) {
            ++refused;
            EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
            EXPECT_EQ(ecuio_conversation_kept(), before) << "at " << n;
        } else {
            EXPECT_NE(ecuio_conversation_of(set_of(name)), nullptr)
                << "at " << n;
        }
    }
    EXPECT_GT(refused, 0u);

    Plugin p = load_packed(Made{}.json());
    ASSERT_NE(p, nullptr);
    char name[64] = {};
    ASSERT_EQ(ecuio_plugin_register(p.get(), 0, name, sizeof name), ECUIO_OK);
    const std::string uri = uri_of(name);
    ecuio_session_t* s = nullptr;
    const unsigned long at = news_on_this_thread();
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &s), ECUIO_OK);
    const unsigned long create_news = news_on_this_thread() - at;
    ecuio_session_destroy(s);
    for (unsigned long n = 1; n <= create_news; ++n) {
        s = nullptr;
        ecuio_status_t rc = ECUIO_OK;
        bool threw = false;
        fail_new_on_this_thread(n);
        try {
            rc = ecuio_session_create(uri.c_str(), &s);
        } catch (...) {
            threw = true;
        }
        fail_new_on_this_thread(0);
        ASSERT_FALSE(threw) << "create threw at allocation " << n;
        if (rc == ECUIO_OK) {
            ASSERT_NE(s, nullptr);
            EXPECT_NE(s->conversation, nullptr) << "at " << n;
            ecuio_session_destroy(s);
        } else {
            EXPECT_EQ(rc, ECUIO_ERR_OUT_OF_MEMORY) << "at " << n;
            EXPECT_EQ(s, nullptr) << "at " << n;
        }
    }
}

TEST(ConversationRegistryTest, APlanIsFoundOnlyInsideThePartsList)
{
    ecuio_conversation_part part;
    part.operations.reserve(2);
    part.operations.resize(2);
    part.operations.pop_back();
    part.operations[0].by_file = true;
    part.picks.resize(1);
    part.picks[0].resize(1);
    part.picks[0][0].memory.id = "map-a";
    EXPECT_EQ(ecuio_part_plan_in(part, 0, "map-a"), &part.picks[0][0]);
    EXPECT_EQ(ecuio_part_plan_in(part, 0, "map-z"), nullptr);
    EXPECT_EQ(ecuio_part_plan_in(part, 1, "map-a"), nullptr);
}
