#include "conversation_session_support.h"
#include "core_test_support.h"
#include "../core/src/sha256.h"

#include <gtest/gtest.h>
#include <ecuio/plugin.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

using conversation_session::Bound;
using conversation_session::make_session;

namespace {

constexpr uint64_t kUtc = 1795132800;   /* a made-up second in 2026 */
constexpr uint64_t kLater = 1795219200; /* a day after */
constexpr uint32_t kConv = ECUIO_CONSENT_SET_CONVERSATION;
constexpr uint32_t kRead = ECUIO_CONSENT_SET_READ;
constexpr uint32_t kWrite = ECUIO_CONSENT_SET_WRITE;

conversation_test::Made made3()
{
    conversation_test::Made m = conversation_session::made();
    m.format = "3";
    m.publisher = R"({"name": "Made-up Tools", "contact": "c", )"
                  R"("license": "MIT", "terms": "Use at your own risk."})";
    return m;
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

ecuio_consent_record_t blank()
{
    ecuio_consent_record_t r{};
    r.struct_size = sizeof r;
    return r;
}

uint32_t again(uint32_t text_version, uint32_t has, uint32_t needs)
{
    ecuio_consent_record_t r = blank();
    r.text_version = text_version;
    r.set = has;
    uint32_t why = 0xA5A5A5A5u;
    EXPECT_EQ(ecuio_consent_again(&r, needs, &why), ECUIO_OK);
    return why;
}

std::string text_of_line(uint32_t id)
{
    ecuio_consent_line_t l{};
    l.struct_size = sizeof l;
    EXPECT_EQ(ecuio_consent_line_of(id, &l), ECUIO_OK) << id;
    return l.text != nullptr ? l.text : "";
}

const uint8_t* print_of(const ecuio_plugin_t* p, ecuio_plugin_fingerprint_t* f)
{
    f->struct_size = sizeof *f;
    EXPECT_EQ(ecuio_plugin_fingerprint(p, f), ECUIO_OK);
    return f->fingerprint;
}

/* The store's one record rewritten by hand, its last keys extra */
void write_record(const Store& s, const ecuio_consent_record_t& r,
                  const std::string& extra)
{
    std::ofstream out(s.path, std::ios::binary | std::ios::trunc);
    out << R"({"havne_consent_store": 1, "entries": [{"id": ")" << r.id
        << R"(", "version": ")" << r.version << R"(", "fingerprint": ")"
        << ecuio_sha256::hex(r.fingerprint) << R"(", "terms": ")"
        << ecuio_sha256::hex(r.terms_sha256)
        << R"(", "publisher": "Made-up Tools", "given_utc": )" << kUtc << extra
        << "}]}";
}

} // namespace

TEST(ConsentAgainTest, ARecordAsksAgainForOlderWordsOrANarrowerSet)
{
    const uint32_t now = ECUIO_CONSENT_TEXT_VERSION;
    EXPECT_EQ(again(now, kConv, kConv), 0u);
    EXPECT_EQ(again(now, kConv | kRead | kWrite, kConv | kRead), 0u)
        << "a wider record covers a narrower need";
    EXPECT_EQ(again(now, 0, 0), 0u);
    EXPECT_EQ(again(now - 1, kConv, kConv), ECUIO_CONSENT_LINE_AGAIN_TEXT);
    EXPECT_EQ(again(0, kConv | kRead | kWrite, kConv),
              ECUIO_CONSENT_LINE_AGAIN_TEXT)
        << "a record made before the fields";
    EXPECT_EQ(again(0, 0, kConv | kWrite), ECUIO_CONSENT_LINE_AGAIN_TEXT);
    EXPECT_EQ(again(now, kConv, kConv | kRead), ECUIO_CONSENT_LINE_AGAIN_READS);
    EXPECT_EQ(again(now, kConv | kRead, kConv | kWrite),
              ECUIO_CONSENT_LINE_AGAIN_WRITES);
    EXPECT_EQ(again(now, kConv, kConv | kRead | kWrite),
              ECUIO_CONSENT_LINE_AGAIN_WRITES);
    EXPECT_EQ(again(now, kRead, kConv | kRead), ECUIO_CONSENT_LINE_AGAIN_TALKS);
    EXPECT_EQ(again(now - 1, kConv, kConv | kWrite),
              ECUIO_CONSENT_LINE_AGAIN_WRITES)
        << "a set's reason before the words'";

    ecuio_consent_record_t r = blank();
    uint32_t why = 7;
    EXPECT_EQ(ecuio_consent_again(nullptr, kConv, &why),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_consent_again(&r, kConv, nullptr), ECUIO_ERR_NULL_ARGUMENT);
    r.struct_size = sizeof r - 1;
    EXPECT_EQ(ecuio_consent_again(&r, kConv, &why), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(why, 7u);

    EXPECT_EQ(text_of_line(ECUIO_CONSENT_LINE_AGAIN_TEXT),
              "Havne's consent text changed since this plugin was allowed.");
    EXPECT_EQ(text_of_line(ECUIO_CONSENT_LINE_AGAIN_WRITES),
              "This plugin now writes to your car's modules.");
    ecuio_consent_line_t l;
    std::memset(&l, 0xA5, sizeof l);
    l.struct_size = sizeof l;
    for (const uint32_t id : {0u, ECUIO_CONSENT_LINE_CLOSING_ROUTINE + 1}) {
        EXPECT_EQ(ecuio_consent_line_of(id, &l), ECUIO_ERR_INVALID_ARGUMENT);
    }
    EXPECT_EQ(l.id, 0xA5A5A5A5u) << "out untouched";
    EXPECT_EQ(ecuio_consent_line_of(1, nullptr), ECUIO_ERR_NULL_ARGUMENT);
}

TEST(ConsentAgainTest, AGiveKeepsTheTextVersionAndTheSetItShowed)
{
    Store store("consent-again-give.json");
    const conversation_test::Plugin p =
        conversation_test::load_packed(made3().json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_consent_store_give(store.store, p.get(), kUtc), ECUIO_OK);
    ecuio_plugin_fingerprint_t f{};
    ecuio_consent_record_t r = blank();
    ASSERT_EQ(ecuio_consent_store_find(store.store, print_of(p.get(), &f), &r),
              ECUIO_OK);
    EXPECT_EQ(r.text_version, ECUIO_CONSENT_TEXT_VERSION);
    EXPECT_EQ(r.set, kConv);
    for (const uint32_t x : r.reserved) {
        EXPECT_EQ(x, 0u);
    }

    ASSERT_EQ(ecuio_consent_store_give(store.store, p.get(), kLater), ECUIO_OK);
    ASSERT_EQ(ecuio_consent_store_find(store.store, f.fingerprint, &r),
              ECUIO_OK);
    EXPECT_EQ(r.given_utc, kUtc) << "a current record keeps its first second";

    ecuio_consent_store_t* again_open = nullptr;
    ASSERT_EQ(ecuio_consent_store_close(store.store), ECUIO_OK);
    store.store = nullptr;
    ASSERT_EQ(ecuio_consent_store_open(store.path.c_str(), &again_open),
              ECUIO_OK);
    store.store = again_open;
    ASSERT_EQ(ecuio_consent_store_find(store.store, f.fingerprint, &r),
              ECUIO_OK);
    EXPECT_EQ(r.text_version, ECUIO_CONSENT_TEXT_VERSION) << "read back";
    EXPECT_EQ(r.set, kConv);
}

/* A record older than the words, narrower than the plugin's plans or
 * made before records carried either asks again; a give renews it */
TEST(ConsentAgainTest, AStaleRecordAsksAgainUntilItIsGivenAgain)
{
    const std::string version = std::to_string(ECUIO_CONSENT_TEXT_VERSION);
    const std::string older = std::to_string(ECUIO_CONSENT_TEXT_VERSION - 1);
    const struct {
        const char* name;
        std::string extra;
        uint32_t why;
    } cases[] = {
        {"current", R"(, "text_version": )" + version + R"(, "set": 1)", 0},
        {"older words", R"(, "text_version": )" + older + R"(, "set": 1)",
         ECUIO_CONSENT_LINE_AGAIN_TEXT},
        {"narrower set", R"(, "text_version": )" + version + R"(, "set": 0)",
         ECUIO_CONSENT_LINE_AGAIN_TALKS},
        {"no fields", "", ECUIO_CONSENT_LINE_AGAIN_TEXT},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.name);
        Store store("consent-again-stale.json");
        Bound b;
        ASSERT_NO_FATAL_FAILURE(make_session(&b, made3()));
        ecuio_plugin_info_t info{};
        info.struct_size = sizeof info;
        ASSERT_EQ(ecuio_plugin_info(b.plugin.get(), &info), ECUIO_OK);
        ASSERT_EQ(ecuio_consent_store_give(store.store, b.plugin.get(), kUtc),
                  ECUIO_OK);
        ecuio_plugin_fingerprint_t f{};
        const uint8_t* print = print_of(b.plugin.get(), &f);
        ecuio_consent_record_t r = blank();
        ASSERT_EQ(ecuio_consent_store_find(store.store, print, &r), ECUIO_OK);
        write_record(store, r, c.extra);
        const ecuio_status_t applied =
            ecuio_session_apply_consent(b.session.get(), store.store, print);
        if (c.why == 0) {
            EXPECT_EQ(applied, ECUIO_OK) << ecuio_last_error_detail();
            EXPECT_TRUE(b.session->consent_applied);
            continue;
        }
        EXPECT_EQ(applied, ECUIO_ERR_CONSENT_REQUIRED);
        EXPECT_EQ(std::string(ecuio_last_error_detail()),
                  std::string("the consent to plugin ") + info.id + " " +
                      info.version + " asks again: " + text_of_line(c.why));
        EXPECT_FALSE(b.session->consent_applied);

        ASSERT_EQ(ecuio_consent_store_give(store.store, b.plugin.get(), kLater),
                  ECUIO_OK);
        ASSERT_EQ(ecuio_consent_store_find(store.store, print, &r), ECUIO_OK);
        EXPECT_EQ(r.given_utc, kLater) << "given anew";
        EXPECT_EQ(r.text_version, ECUIO_CONSENT_TEXT_VERSION);
        EXPECT_EQ(r.set, kConv);
        EXPECT_EQ(
            ecuio_session_apply_consent(b.session.get(), store.store, print),
            ECUIO_OK)
            << ecuio_last_error_detail();
    }
}

TEST(ConsentAgainTest, ARecordWithOneOfTheTwoKeysDoesntRead)
{
    Store store("consent-again-half.json");
    const conversation_test::Plugin p =
        conversation_test::load_packed(made3().json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_consent_store_give(store.store, p.get(), kUtc), ECUIO_OK);
    ecuio_plugin_fingerprint_t f{};
    ecuio_consent_record_t r = blank();
    ASSERT_EQ(ecuio_consent_store_find(store.store, print_of(p.get(), &f), &r),
              ECUIO_OK);
    for (const char* extra : {R"(, "text_version": 2)", R"(, "set": 1)"}) {
        SCOPED_TRACE(extra);
        write_record(store, r, extra);
        ecuio_consent_record_t got = blank();
        EXPECT_EQ(ecuio_consent_store_find(store.store, f.fingerprint, &got),
                  ECUIO_ERR_LOAD_FAILED);
        EXPECT_NE(std::string(ecuio_last_error_detail())
                      .find("a record's text_version and set come together"),
                  std::string::npos)
            << ecuio_last_error_detail();
    }
}
