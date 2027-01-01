#include "test_plugin_support.h"

#include "conversation_bind.h"
#include "least_core.h"
#include "session.h"

#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

const std::string kEcus = R"("ecus": [{"id": "pcm", "rx": "7E8"}, )"
                          R"({"id": "tcm", "rx": "7E9"}, )"
                          R"({"id": "body", "rx": "520", "tx": "500"}])";

std::string with_expected(const std::string& expected)
{
    const std::string head =
        R"("id": "p", "name": "P", "version": "1.0.0", )"
        R"("requires": {"core": "0.1.0"}, "source": {"name": "t"}, )"
        R"("tiers": ["data"], )" +
        kEcus + (expected.empty() ? "" : ", \"expected\": " + expected);
    return packed(head, kData);
}

std::string format4_with_expected(const std::string& expected)
{
    std::string text = with_expected(expected);
    const std::string one = "\"havne_plugin\": 1";
    const std::string tiers = "\"tiers\": [\"data\"]";
    text.replace(text.find(one), one.size(), "\"havne_plugin\": 4");
    text.replace(text.find(tiers), tiers.size(),
                 "\"protocol\": \"uds\", \"target\": \"pcm\"");
    return text;
}

}

TEST(PluginExpectedTest, TheListComesBackInTheManifestsOrderWithEachOnesIds)
{
    ecuio_status_t s = ECUIO_OK;
    const Plugin p = load_packed(with_expected(R"(["tcm", "body"])"), &s);
    ASSERT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();
    uint32_t count = 0;
    ASSERT_EQ(ecuio_plugin_expected_count(p.get(), &count), ECUIO_OK);
    ASSERT_EQ(count, 2u);
    ecuio_plugin_expected_t e{};
    e.struct_size = sizeof e;
    ASSERT_EQ(ecuio_plugin_expected(p.get(), 0, &e), ECUIO_OK);
    EXPECT_STREQ(e.id, "tcm");
    EXPECT_EQ(e.rx_id, 0x7E9u);
    EXPECT_EQ(e.tx_id, 0x7E1u);
    ASSERT_EQ(ecuio_plugin_expected(p.get(), 1, &e), ECUIO_OK);
    EXPECT_STREQ(e.id, "body");
    EXPECT_EQ(e.rx_id, 0x520u);
    EXPECT_EQ(e.tx_id, 0x500u);

    ecuio_plugin_expected_t small{};
    small.struct_size = 8;
    EXPECT_EQ(ecuio_plugin_expected(p.get(), 0, &small),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_expected(p.get(), 2, &e),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_expected(nullptr, 0, &e), ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_plugin_expected_count(p.get(), nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
}

TEST(PluginExpectedTest, AFormat4ManifestTakesTheKeyAndNeedsCore094)
{
    ecuio_status_t s = ECUIO_OK;
    const Plugin p =
        load_packed(format4_with_expected(R"(["tcm", "body"])"), &s);
    ASSERT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_least::text(ecuio_least::of_plugin(p.get())), "0.9.4");
    uint32_t count = 0;
    ASSERT_EQ(ecuio_plugin_expected_count(p.get(), &count), ECUIO_OK);
    ASSERT_EQ(count, 2u);
    ecuio_plugin_expected_t e{};
    e.struct_size = sizeof e;
    ASSERT_EQ(ecuio_plugin_expected(p.get(), 1, &e), ECUIO_OK);
    EXPECT_STREQ(e.id, "body");
    EXPECT_EQ(e.rx_id, 0x520u);
    EXPECT_EQ(e.tx_id, 0x500u);

    const Plugin without = load_packed(format4_with_expected(""));
    ASSERT_NE(without, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_least::text(ecuio_least::of_plugin(without.get())),
              "0.9.3");
    ASSERT_EQ(ecuio_plugin_expected_count(without.get(), &count), ECUIO_OK);
    EXPECT_EQ(count, 0u);
}

TEST(PluginExpectedTest, AFormat4ManifestRefusesEachBadListInTheSameWords)
{
    const std::vector<std::pair<std::string, const char*>> rows = {
        {R"("pcm")", "\"expected\""},
        {"[]", "\"expected\" lists 1 to 32"},
        {R"(["pcm", "pcm"])", "\"expected\" lists 'pcm' twice"},
        {R"(["abs"])", "the expected ecu 'abs' isn't one \"ecus\" lists"},
    };
    for (const auto& r : rows) {
        const std::string why = packed_refusal(format4_with_expected(r.first));
        EXPECT_NE(why.find(r.second), std::string::npos) << r.first << ": " << why;
    }
}

TEST(PluginExpectedTest, TheKeyNeedsCore093AndAManifestWithoutItAsksNoMore)
{
    const Plugin with = load_packed(with_expected(R"(["pcm"])"));
    ASSERT_NE(with, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_least::text(ecuio_least::of_plugin(with.get())), "0.9.3");
    const Plugin without = load_packed(with_expected(""));
    ASSERT_NE(without, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_least::text(ecuio_least::of_plugin(without.get())),
              "0.5.0");
}

TEST(PluginExpectedTest, AManifestWithoutTheKeyExpectsNone)
{
    const Plugin p = load_packed(with_expected(""));
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    uint32_t count = 7;
    ASSERT_EQ(ecuio_plugin_expected_count(p.get(), &count), ECUIO_OK);
    EXPECT_EQ(count, 0u);
}

TEST(PluginExpectedTest, EachRefusalIsInItsWords)
{
    struct row {
        const char* what;
        std::string expected;
        const char* words;
    };
    const std::vector<row> rows = {
        {"not a list", R"("pcm")", "\"expected\""},
        {"an empty list", "[]", "\"expected\" lists 1 to 32"},
        {"an id twice", R"(["pcm", "pcm"])", "\"expected\" lists 'pcm' twice"},
        {"an id no ECU has", R"(["abs"])",
         "the expected ecu 'abs' isn't one \"ecus\" lists"},
        {"a number", "[7]", "an expected ECU"},
    };
    for (const row& r : rows) {
        const std::string why = packed_refusal(with_expected(r.expected));
        EXPECT_NE(why.find(r.words), std::string::npos)
            << r.what << ": " << why;
    }
}

TEST(PluginExpectedTest,
     DroppingTheVariantThatReadsAnExpectedModuleKeepsTheModule)
{
    const std::string head =
        R"("id": "p", "name": "P", "version": "1.0.0", )"
        R"("requires": {"core": "0.1.0"}, "source": {"name": "t"}, )"
        R"("tiers": ["data"], "ecus": [{"id": "pcm", "rx": "7E8"}, )"
        R"({"id": "tcm", "rx": "7E9"}], "expected": ["pcm", "tcm"])";
    const std::string other =
        R"({"havne_signals": 1, "signals": [{"key": "gear", "name": "Gear", )"
        R"("ecu": "tcm", "read": {"service": "22", "number": "F40E"}, )"
        R"("field": {"byte": 0}}]})";
    const std::string text = packed(head, kData,
                                    R"([{"id": "base", "files": ["a.json"]}, )"
                                    R"({"id": "extra", "files": ["b.json"]}])",
                                    R"(, "b.json": )" + other);
    char* out = nullptr;
    size_t length = 0;
    ASSERT_EQ(ecuio_plugin_drop_variant(text.data(), text.size(), "extra", &out,
                                        &length),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const std::string dropped(out, length);
    ecuio_plugin_text_free(out);
    const Plugin p = load_packed(dropped);
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    uint32_t count = 0;
    ASSERT_EQ(ecuio_plugin_expected_count(p.get(), &count), ECUIO_OK);
    EXPECT_EQ(count, 2u);
}

namespace {

struct Standing {
    uint8_t state = 255;
    std::string words;
};

Standing standing_of(const ecuio_session_t* s, const char* id)
{
    uint32_t count = 0;
    EXPECT_EQ(ecuio_session_expected_count(s, &count), ECUIO_OK);
    for (uint32_t i = 0; i < count; ++i) {
        ecuio_session_expected_t e{};
        e.struct_size = sizeof e;
        EXPECT_EQ(ecuio_session_get_expected(s, i, &e), ECUIO_OK);
        if (std::strcmp(e.id, id) == 0) {
            return {e.state, e.words};
        }
    }
    return {};
}

}

TEST(PluginExpectedTest, AMockSessionAnswersForItsEngineEcuAndNamesTheRestNotAsked)
{
    const std::string head =
        R"("id": "p", "name": "P", "version": "1.0.0", )"
        R"("requires": {"core": "0.1.0"}, "source": {"name": "t"}, )"
        R"("tiers": ["data"], "ecus": [{"id": "pcm", "rx": "7E8"}, )"
        R"({"id": "tcm", "rx": "7E9"}], "expected": ["pcm", "tcm"])";
    const std::string other =
        R"({"havne_signals": 1, "signals": [{"key": "gear", "name": "Gear", )"
        R"("ecu": "tcm", "read": {"service": "22", "number": "F40E"}, )"
        R"("field": {"byte": 0}}]})";
    const Plugin p = load_packed(packed(
        head, kData, R"([{"id": "base", "files": ["a.json", "b.json"]}])",
        R"(, "b.json": )" + other));
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    char name[ECUIO_PROFILE_NAME_MAX + 1] = {};
    ASSERT_EQ(ecuio_plugin_register(p.get(), 0, name, sizeof name), ECUIO_OK)
        << ecuio_last_error_detail();
    const std::string uri = std::string("mock://x?profile=") + name;
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create(uri.c_str(), &s), ECUIO_OK)
        << ecuio_last_error_detail();
    Standing pcm;
    Standing tcm;
    const auto until =
        std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < until) {
        pcm = standing_of(s, "pcm");
        tcm = standing_of(s, "tcm");
        if (pcm.state != ECUIO_EXPECTED_WAITING) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    EXPECT_EQ(pcm.state, ECUIO_EXPECTED_ANSWERED);
    EXPECT_EQ(pcm.words, "");
    EXPECT_EQ(tcm.state, ECUIO_EXPECTED_NOT_ASKED)
        << "the mock reads nothing of a module but its engine ECU";
    EXPECT_EQ(tcm.words, "expected at 0x7E9, not asked");
    ecuio_session_expected_t small{};
    small.struct_size = 8;
    EXPECT_EQ(ecuio_session_get_expected(s, 0, &small),
              ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_session_expected_t e{};
    e.struct_size = sizeof e;
    EXPECT_EQ(ecuio_session_get_expected(s, 2, &e), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_destroy(s), ECUIO_OK);
    EXPECT_EQ(ecuio_profile_unregister(name), ECUIO_OK);
}

TEST(PluginExpectedTest, ADataOnlyExpectedPartTalksToNothingAndRefusesNoSet)
{
    const std::string text = with_expected(R"(["pcm", "tcm"])");
    const Plugin p = load_packed(text);
    const Plugin twin = load_packed(text);
    ASSERT_NE(twin, nullptr) << ecuio_last_error_detail();
    const ecuio_signal_file_t* variant = ecuio_plugin_variant_file(p.get(), 0);
    ecuio_merge_options_t options{};
    options.struct_size = sizeof options;
    ecuio_signal_file_t* merged = nullptr;
    ASSERT_EQ(ecuio_signal_file_merge(&variant, 1, &options, &merged), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_plugin_register_merged(p.get(), merged, "expect-a"),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_plugin_register_merged(twin.get(), merged, "expect-b"),
              ECUIO_OK)
        << ecuio_last_error_detail();

    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://x?profile=expect-b", &s), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(s->conversation, nullptr);
    EXPECT_FALSE(ecuio_session_may_talk(s));
    EXPECT_FALSE(s->conversation_consent);
    uint32_t count = 0;
    ecuio_plugin_expected_t small{};
    EXPECT_EQ(ecuio_plugin_expected(p.get(), 0, &small),
              ECUIO_ERR_INVALID_ARGUMENT);
    ASSERT_EQ(ecuio_session_expected_count(s, &count), ECUIO_OK);
    EXPECT_STREQ(ecuio_last_error_detail(), "");
    EXPECT_EQ(count, 2u);
    EXPECT_EQ(ecuio_session_destroy(s), ECUIO_OK);
    const ecuio_signal_set_t* held = nullptr;
    ASSERT_EQ(ecuio_profile_lookup("expect-a", &held), ECUIO_OK);
    const ecuio_conversation_part_ref part =
        ecuio_conversation_expected_of(held);
    ASSERT_NE(part, nullptr);
    EXPECT_FALSE(part->key_module);
    EXPECT_FALSE(part->tier);
    EXPECT_EQ(ecuio_profile_unregister("expect-a"), ECUIO_OK);
    EXPECT_EQ(ecuio_profile_unregister("expect-b"), ECUIO_OK);
    ecuio_signal_file_free(merged);
}
