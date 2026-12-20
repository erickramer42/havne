#include "../case_rows.h"
#include "../core_test_support.h"

#include "../../../core/src/session.h"

#include <gtest/gtest.h>
#include <ecuio/plugin.h>

#include <atomic>
#include <cstdio>
#include <string>

namespace {
constexpr uint64_t kUtc = 1795132800;

const char kFile[] =
    R"({"havne_signals": 1, "name": "Mock declared", "source": {"name": "t"},)"
    R"( "ecus": [{"id": "tcm", "rx": "7E9", "session": "extended"},)"
    R"( {"id": "abs", "rx": "7EA"}],)"
    R"( "signals": [)"
    R"({"key": "a", "name": "A", "ecu": "tcm", "read": {"service": "22",)"
    R"( "number": "D100"}, "field": {"byte": 0}},)"
    R"( {"key": "b", "name": "B", "ecu": "tcm", "read": {"service": "22",)"
    R"( "number": "F190"}, "field": {"byte": 0}},)"
    R"( {"key": "c", "name": "C", "ecu": "abs", "read": {"service": "22",)"
    R"( "number": "D200"}, "field": {"byte": 0}}]})";

struct Heard {
    std::atomic<int> gated{0};
    std::atomic<int> ident{0};
    std::atomic<int> other{0};
};

void heard_cb(const ecuio_frame_t* f, void* user)
{
    auto* h = static_cast<Heard*>(user);
    if (f->data_length < 3 || f->data[0] != 0x62) {
        return;
    }
    const uint16_t did = static_cast<uint16_t>((f->data[1] << 8) | f->data[2]);
    if (f->arbitration_id == 0x7E9 && did == 0xD100) {
        ++h->gated;
    } else if (f->arbitration_id == 0x7E9 && did == 0xF190) {
        ++h->ident;
    } else if (f->arbitration_id == 0x7EA && did == 0xD200) {
        ++h->other;
    }
}

struct Declared {
    ecuio_signal_file_t* file = nullptr;
    ecuio_consent_store_t* store = nullptr;
    std::string path = testing::TempDir() + temp_name("mock-declared") + ".json";
    ecuio_session_t* session = nullptr;
    Heard heard;

    Declared()
    {
        std::remove(path.c_str());
        EXPECT_EQ(ecuio_signal_file_load(kFile, sizeof kFile - 1, &file),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(ecuio_profile_register("user.mock-declared",
                                         ecuio_signal_file_set(file), nullptr),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_consent_store_open(path.c_str(), &store), ECUIO_OK);
    }
    ~Declared()
    {
        ecuio_session_destroy(session);
        ecuio_consent_store_close(store);
        std::remove(path.c_str());
        std::remove((path + ".lock").c_str());
        EXPECT_EQ(ecuio_profile_unregister("user.mock-declared"), ECUIO_OK);
        ecuio_signal_file_free(file);
    }
    Declared(const Declared&) = delete;
    Declared& operator=(const Declared&) = delete;

    void create(const char* query)
    {
        const std::string uri =
            std::string("mock://x?profile=user.mock-declared") + query;
        ASSERT_EQ(ecuio_session_create(uri.c_str(), &session), ECUIO_OK)
            << ecuio_last_error_detail();
    }

    void allow()
    {
        ASSERT_EQ(ecuio_consent_store_give_file(store, kFile, sizeof kFile - 1,
                                                "Mock.json", kUtc),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_EQ(session->declared_prints.size(), 1u);
        ASSERT_EQ(ecuio_session_apply_consent(
                      session, store, session->declared_prints[0].fingerprint),
                  ECUIO_OK)
            << ecuio_last_error_detail();
    }

    void run()
    {
        ASSERT_EQ(ecuio_register_frame_callback(session, heard_cb, &heard),
                  ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
        ASSERT_TRUE(core_test::wait_for([this] { return heard.ident.load() >= 5; }, 5000));
    }

    ecuio_channel_support_t support(uint32_t rx) const
    {
        ecuio_channel_support_t s{};
        for (uint32_t c = 0; c < session->module_rx.size(); ++c) {
            if (session->module_rx[c] == rx) {
                EXPECT_EQ(ecuio_session_get_channel_support(session, c, &s),
                          ECUIO_OK);
                return s;
            }
        }
        ADD_FAILURE() << "no module " << rx;
        return s;
    }
};

void expect_refused(const ecuio_channel_support_t& s, uint8_t idle)
{
    EXPECT_EQ(s.session_asked, 0u);
    EXPECT_EQ(s.session, ECUIO_SESSION_DEFAULT);
    EXPECT_EQ(s.session_state, ECUIO_SESSION_STATE_NOT_ASKED);
    EXPECT_EQ(s.session_source, ECUIO_SESSION_SOURCE_NONE);
    EXPECT_EQ(s.session_idle, idle);
    EXPECT_EQ(s.requests, 2u);
    ASSERT_EQ(s.dropped, 1u);
    EXPECT_EQ(s.dropped_list[0].request[0], 0x22);
    EXPECT_EQ(s.dropped_list[0].request[1], 0xD1);
    EXPECT_EQ(s.dropped_list[0].request[2], 0x00);
    EXPECT_EQ(s.dropped_list[0].length, 3u);
    EXPECT_EQ(s.dropped_list[0].reason, ECUIO_DROP_NOT_SUPPORTED);
    EXPECT_EQ(s.dropped_list[0].nrc, 0x31);
}

CASE_ROWS(with_consent, Declared);

CASE_ROW(with_consent,
         the_mock_holds_an_allowed_modules_session_and_reads_its_gated_did, d)
{
    ASSERT_NO_FATAL_FAILURE(d.create(""));
    ASSERT_NO_FATAL_FAILURE(d.allow());
    ASSERT_NO_FATAL_FAILURE(d.run());
    EXPECT_GT(d.heard.gated.load(), 0);
    EXPECT_GT(d.heard.other.load(), 0);
    const ecuio_channel_support_t s = d.support(0x7E9);
    EXPECT_NE(s.generation, 0u);
    EXPECT_EQ(s.session_asked, ECUIO_SESSION_EXTENDED);
    EXPECT_EQ(s.session, ECUIO_SESSION_EXTENDED);
    EXPECT_EQ(s.session_state, ECUIO_SESSION_STATE_ENTERED);
    EXPECT_EQ(s.session_entries, 1u);
    EXPECT_EQ(s.session_source, ECUIO_SESSION_SOURCE_SET);
    EXPECT_EQ(s.session_idle, ECUIO_SESSION_IDLE_NONE);
    EXPECT_EQ(s.requests, 2u);
    EXPECT_EQ(s.dropped, 0u);
    EXPECT_EQ(d.support(0x7EA).session_source, ECUIO_SESSION_SOURCE_NONE);
}

CASE_ROW(with_consent,
         with_no_consent_the_mock_refuses_the_gated_did_as_a_car_would, d)
{
    ASSERT_NO_FATAL_FAILURE(d.create(""));
    ASSERT_NO_FATAL_FAILURE(d.run());
    EXPECT_EQ(d.heard.gated.load(), 0);
    EXPECT_GT(d.heard.other.load(), 0);
    expect_refused(d.support(0x7E9), ECUIO_SESSION_IDLE_NOT_ALLOWED);
    EXPECT_EQ(d.support(0x7EA).dropped, 0u);
}

CASE_ROW(with_consent, session_01_reads_the_mocks_declared_module_in_default, d)
{
    ASSERT_NO_FATAL_FAILURE(d.create("&session=01"));
    ASSERT_NO_FATAL_FAILURE(d.allow());
    ASSERT_NO_FATAL_FAILURE(d.run());
    EXPECT_EQ(d.heard.gated.load(), 0);
    expect_refused(d.support(0x7E9), ECUIO_SESSION_IDLE_OFF);

    ecuio_session_t* s = nullptr;
    EXPECT_EQ(ecuio_session_create(
                  "mock://x?profile=user.mock-declared&session=03", &s),
              ECUIO_ERR_BAD_URI);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "?session= needs 01 (mock:// enters only a declared session, "
                 "and only with consent), not '03'");
    EXPECT_EQ(s, nullptr);
}
} // namespace

TEST(DeclaredSessionTest, WithNoConsentTheMockRefusesTheGatedDidAsACarWould)
{
    CASE_ROWS_RUN(with_consent);
}
