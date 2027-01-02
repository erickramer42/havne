#include "case_rows.h"
#include "../conversation_session_support.h"

#include "../../core/src/security_store.h"
#include "../../core/src/sha256.h"
#include "ecuio/recording.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using conversation_session::Bench;
using conversation_session::Bound;
using conversation_session::DoorOpen;
using conversation_session::GuestShape;
using conversation_session::made;
using conversation_session::make_session;

namespace {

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
        std::remove((path + ".salt").c_str());
    }
};

std::string text_of(const std::string& path)
{
    std::string out;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
        char b[4096];
        size_t n = 0;
        while ((n = std::fread(b, 1, sizeof b, f)) > 0) {
            out.append(b, n);
        }
        std::fclose(f);
    }
    return out;
}

uint64_t salted_vehicle(const std::string& store, const std::string& identity)
{
    ecuio_security::store_salt salt;
    std::string why;
    EXPECT_EQ(ecuio_security::store_salt_of(store, &salt, &why),
              ecuio_security::store_io::ok)
        << why;
    return ecuio_security::store_vehicle_of(identity, salt);
}

std::string hex16(uint64_t v)
{
    char b[17];
    std::snprintf(b, sizeof b, "%016llX", static_cast<unsigned long long>(v));
    return b;
}

void identity_item(ecuio_session_t* s, const uint8_t (&request)[3],
                   uint8_t length, uint8_t outcome, const char* text)
{
    ecuio_channel_identity_t& id = s->identity[0];
    ecuio_identity_item_t& it = id.list[id.items++];
    std::memcpy(it.request, request, 3);
    it.length = length;
    it.outcome = outcome;
    std::snprintf(it.text, sizeof it.text, "%s", text);
    it.text_length = static_cast<uint8_t>(std::strlen(it.text));
}

const uint8_t kSerial[3] = {0x22, 0xF1, 0x8C};
const uint8_t kVin[3] = {0x09, 0x02, 0x00};

void bound_with_store(Bound* b, Bench* bench, const GuestShape& shape,
                      const std::string& path, const char* label)
{
    ASSERT_NO_FATAL_FAILURE(make_session(b, made(shape)));
    if (!path.empty()) {
        ASSERT_EQ(
            ecuio_session_security_store(b->session.get(), path.c_str(), label),
            ECUIO_OK)
            << ecuio_last_error_detail();
    }
    ASSERT_EQ(ecuio_conversation_bind(b->session.get()), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_NO_FATAL_FAILURE(bench->start(b->session.get()));
    bench->passes(8);
}

uint32_t generation_of(ecuio_session_t* s)
{
    ecuio_channel_conversation_t c{};
    EXPECT_EQ(ecuio_session_get_channel_conversation(s, 0, &c), ECUIO_OK);
    return c.generation;
}

CASE_ROWS(consent_taken, case_rows::None);

CASE_ROW(consent_taken, a_session_with_nothing_bound_answers_none, no_fixture)
{
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
    ecuio_channel_conversation_t c{};
    c.reserved[0] = 7;
    ASSERT_EQ(ecuio_session_get_channel_conversation(b.session.get(), 0, &c),
              ECUIO_OK);
    EXPECT_EQ(c.state, ECUIO_CONVERSATION_NONE);
    EXPECT_EQ(c.rx_id, 0x7E8u);
    EXPECT_EQ(c.reserved[0], 0u);
    EXPECT_EQ(ecuio_session_get_channel_conversation(b.session.get(), 99, &c),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(c.rx_id, 0u);
    EXPECT_EQ(ecuio_session_get_channel_conversation(nullptr, 0, &c),
              ECUIO_ERR_NULL_ARGUMENT);
    uint32_t wait = 5;
    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x01, 0, &wait),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "no plugin's code talks on this channel");
    EXPECT_EQ(wait, 0u);
    ecuio_channel_support_t sup{};
    ASSERT_EQ(ecuio_session_get_channel_support(b.session.get(), 0, &sup),
              ECUIO_OK);
    EXPECT_EQ(sup.flags & ECUIO_SUPPORT_CONVERSATION, 0u);
}

CASE_ROWS(consent_taken2, DoorOpen);

CASE_ROW(consent_taken2, the_unlock_call_unlocks_and_the_report_says_so,
         fixture)
{
    Bound b;
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bound_with_store(&b, &bench, {}, "", nullptr));
    identity_item(b.session.get(), kSerial, 3, ECUIO_IDENTITY_REFUSED, "");
    ecuio_channel_conversation_t c{};
    ASSERT_EQ(ecuio_session_get_channel_conversation(b.session.get(), 0, &c),
              ECUIO_OK);
    EXPECT_EQ(c.state, ECUIO_CONVERSATION_TALKING);
    EXPECT_EQ(c.session, 3);
    EXPECT_EQ(c.flags, ECUIO_CONVERSATION_NOT_KEPT)
        << "no store: a module with no name unlocks";
    ecuio_channel_support_t sup{};
    ASSERT_EQ(ecuio_session_get_channel_support(b.session.get(), 0, &sup),
              ECUIO_OK);
    EXPECT_NE(sup.flags & ECUIO_SUPPORT_CONVERSATION, 0u);

    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x01,
                                            c.generation + 1, nullptr),
              ECUIO_ERR_REPORT_CHANGED);
    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x03,
                                            c.generation, nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the plugin declares no security level 03 for this module");
    ASSERT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x01,
                                            c.generation, nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x01,
                                            c.generation, nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "an unlock is under way on this module");
    bench.until_word_ended(c.words_ended);
    ASSERT_EQ(ecuio_session_get_channel_conversation(b.session.get(), 0, &c),
              ECUIO_OK);
    EXPECT_EQ(c.unlock, ECUIO_UNLOCK_UNLOCKED);
    EXPECT_EQ(c.level, 0x01);
    EXPECT_EQ(c.failed, 0u);
    EXPECT_EQ(c.delay_left_ms, 0u);
}

CASE_ROW(consent_taken2, a_key_past_the_adapters_request_is_refused_up_front,
         fixture)
{
    Bound b;
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bound_with_store(&b, &bench, {}, "", nullptr));
    ecuio_session_talk& t = *b.session->talk;
    t.bound[0].talk_bound.store(5);
    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x01,
                                            generation_of(b.session.get()),
                                            nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "level 01's key of 4 bytes doesn't fit one request on this "
                 "adapter (5 bytes)");
    bench.passes(6);
    EXPECT_EQ(bench.heard({0x27, 0x01}), 0u);
}

CASE_ROW(consent_taken2, too_soon_tells_the_identity_from_the_delay_by_its_time,
         fixture)
{
    TempStore file("core_conversation_too_soon.json");
    GuestShape wrong;
    wrong.flip = 0x01;
    Bound b;
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(
        bound_with_store(&b, &bench, wrong, file.path, "  My Car "));
    identity_item(b.session.get(), kSerial, 3, ECUIO_IDENTITY_UNASKED, "");
    uint32_t wait = 9;
    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x01,
                                            generation_of(b.session.get()),
                                            &wait),
              ECUIO_ERR_TOO_SOON);
    EXPECT_EQ(wait, 0u);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the module's identity is still being read: ask again "
                 "shortly");
    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x03,
                                            generation_of(b.session.get()),
                                            &wait),
              ECUIO_ERR_TOO_SOON)
        << "the identity's refusals come before the undeclared level's";

    b.session->identity[0].list[0].outcome = ECUIO_IDENTITY_REFUSED;
    const uint32_t before = generation_of(b.session.get());
    ecuio_channel_conversation_t c{};
    ASSERT_EQ(ecuio_session_get_channel_conversation(b.session.get(), 0, &c),
              ECUIO_OK);
    ASSERT_EQ(
        ecuio_session_security_unlock(b.session.get(), 0, 0x01, before, &wait),
        ECUIO_OK)
        << ecuio_last_error_detail();
    bench.until_word_ended(c.words_ended);
    ASSERT_EQ(ecuio_session_get_channel_conversation(b.session.get(), 0, &c),
              ECUIO_OK);
    ASSERT_EQ(c.unlock, ECUIO_UNLOCK_FAILED);
    EXPECT_EQ(c.failed, 1u);
    EXPECT_GT(c.delay_left_ms, 0u);
    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x01,
                                            c.generation, &wait),
              ECUIO_ERR_TOO_SOON);
    EXPECT_GT(wait, 0u);
    EXPECT_LE(wait, 1000u);
    EXPECT_NE(std::string(ecuio_last_error_detail())
                  .find("the module's delay after a refused key runs"),
              std::string::npos);
    EXPECT_NE(text_of(file.path).find(
                  hex16(salted_vehicle(file.path, "label:my car"))),
              std::string::npos)
        << text_of(file.path);
    EXPECT_EQ(text_of(file.path).find(hex16(
                  ecuio_security::store_unsalted_vehicle_of("label:my car"))),
              std::string::npos)
        << "never the identity's bare hash";
}

CASE_ROW(consent_taken2,
         the_stores_key_is_the_serial_then_the_vin_then_the_label, fixture)
{
    struct Row {
        const char* serial;
        const char* vin;
        const char* label;
        const char* identity;
    };
    const Row rows[] = {
        {"SN0042", "1FAFAKE10M0000001", "car", "serial:SN0042"},
        {nullptr, "1FAFAKE10M0000001", "car", "vin:1FAFAKE10M0000001"},
        {nullptr, nullptr, "Car", "label:car"},
        {nullptr, nullptr, "", nullptr},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.identity == nullptr ? "none" : row.identity);
        TempStore file("core_conversation_key.json");
        Bound b;
        Bench bench;
        ASSERT_NO_FATAL_FAILURE(
            bound_with_store(&b, &bench, {}, file.path, row.label));
        identity_item(b.session.get(), kSerial, 3,
                      row.serial ? ECUIO_IDENTITY_ANSWERED
                                 : ECUIO_IDENTITY_REFUSED,
                      row.serial ? row.serial : "");
        if (row.vin != nullptr) {
            identity_item(b.session.get(), kVin, 2, ECUIO_IDENTITY_ANSWERED,
                          row.vin);
        }
        ecuio_unlock_answer_t answer{};
        answer.flags = ~0u;
        const ecuio_status_t rc = ecuio_session_security_unlock_ex(
            b.session.get(), 0, 0x01, generation_of(b.session.get()), &answer);
        EXPECT_EQ(answer.flags,
                  row.identity == nullptr ? ECUIO_UNLOCK_REFUSED_NO_NAME : 0u);
        if (row.identity == nullptr) {
            const char* noName =
                "the security store names a module by its serial, the car's "
                "VIN or a label: this module gave no serial, the car no VIN, "
                "and no label was given";
            EXPECT_EQ(rc, ECUIO_ERR_INVALID_ARGUMENT);
            EXPECT_STREQ(ecuio_last_error_detail(), noName);
            answer = ecuio_unlock_answer_t{};
            EXPECT_EQ(ecuio_session_security_unlock_ex(
                          b.session.get(), 0, 0x03,
                          generation_of(b.session.get()), &answer),
                      ECUIO_ERR_INVALID_ARGUMENT);
            EXPECT_STREQ(ecuio_last_error_detail(), noName)
                << "before the undeclared level's refusal";
            EXPECT_EQ(answer.flags, ECUIO_UNLOCK_REFUSED_NO_NAME);
            continue;
        }
        ASSERT_EQ(rc, ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_NE(text_of(file.path).find(
                      hex16(salted_vehicle(file.path, row.identity))),
                  std::string::npos)
            << text_of(file.path);
    }
}

CASE_ROW(consent_taken2, a_conversation_not_talking_is_refused_before_its_name,
         fixture)
{
    TempStore file("core_conversation_not_talking.json");
    Bound b;
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bound_with_store(&b, &bench, {}, file.path, ""));
    identity_item(b.session.get(), kSerial, 3, ECUIO_IDENTITY_REFUSED, "");
    ecuio_session_talk& t = *b.session->talk;
    {
        const std::lock_guard<std::mutex> lock(b.session->support_mutex);
        t.bound[0].published.state = ecuio_conversation_state::faulted;
    }
    ecuio_unlock_answer_t answer{};
    EXPECT_EQ(ecuio_session_security_unlock_ex(b.session.get(), 0, 0x01,
                                               generation_of(b.session.get()),
                                               &answer),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the module's code isn't talking on this channel");
    EXPECT_EQ(answer.flags, 0u);
}

CASE_ROW(consent_taken, the_store_is_named_before_start_and_read_there,
         no_fixture)
{
    TempStore file("core_conversation_bad.json");
    if (FILE* f = std::fopen(file.path.c_str(), "wb")) {
        std::fputs("{not a store", f);
        std::fclose(f);
    }
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
    EXPECT_EQ(ecuio_session_security_store(b.session.get(), nullptr, ""),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(
        ecuio_session_security_store(b.session.get(), file.path.c_str(), ""),
        ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(std::string(ecuio_last_error_detail()).find(file.path),
              std::string::npos);
    EXPECT_STRNE(ecuio_last_error_detail(), "");
    b.session->started = true;
    std::remove(file.path.c_str());
    EXPECT_EQ(
        ecuio_session_security_store(b.session.get(), file.path.c_str(), ""),
        ECUIO_ERR_INVALID_ARGUMENT);
    b.session->started = false;
}

CASE_ROW(consent_taken2, a_stored_delay_is_restored_at_the_first_unlock,
         fixture)
{
    TempStore file("core_conversation_restore.json");
    const long long now = static_cast<long long>(std::time(nullptr));
    if (FILE* f = std::fopen(file.path.c_str(), "wb")) {
        std::fprintf(
            f,
            "{\"havne_security_store\": 1, \"entries\": [{\"vehicle\": "
            "\"%s\", \"rx\": \"7E8\", \"level\": 1, \"failed\": 2, "
            "\"last_utc\": %lld, \"pending_utc\": 0}]}",
            hex16(ecuio_security::store_unsalted_vehicle_of("label:car"))
                .c_str(),
            now);
        std::fclose(f);
    }
    Bound b;
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bound_with_store(&b, &bench, {}, file.path, "Car"));
    uint32_t wait = 0;
    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x01,
                                            generation_of(b.session.get()),
                                            &wait),
              ECUIO_ERR_TOO_SOON);
    EXPECT_GT(wait, 0u);
    EXPECT_LE(wait, 1000u);
    bench.passes(2);
    const ecuio_bound_channel& bound = b.session->talk->bound[0];
    ASSERT_EQ(bound.level_count, 1u);
    EXPECT_EQ(bound.levels[0].failed, 2u) << "the machine took the stored count";
    EXPECT_GT(bound.levels[0].delay_left_us, 0);
    EXPECT_EQ(bench.heard({0x27, 0x01}), 0u);
    const std::string kept = text_of(file.path);
    EXPECT_NE(kept.find(hex16(salted_vehicle(file.path, "label:car"))),
              std::string::npos)
        << "a count of before the salt moves to the salted number" << kept;
    EXPECT_EQ(kept.find(hex16(
                  ecuio_security::store_unsalted_vehicle_of("label:car"))),
              std::string::npos)
        << kept;
}

CASE_ROW(consent_taken, consent_is_taken_at_create, no_fixture)
{
    Bound b;
    ASSERT_NO_FATAL_FAILURE(make_session(&b, made()));
    DoorOpen open;
    EXPECT_FALSE(ecuio_session_may_talk(b.session.get()));
    ASSERT_EQ(ecuio_conversation_bind(b.session.get()), ECUIO_OK);
    EXPECT_EQ(b.session->talk, nullptr);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "plugin talker's conversation part isn't in use: not enabled");
}

CASE_ROW(consent_taken2, after_close_the_unlock_is_refused_and_the_report_stays,
         fixture)
{
    GuestShape faults;
    faults.begin = 7;
    Bound b;
    Bench bench;
    ASSERT_NO_FATAL_FAILURE(bound_with_store(&b, &bench, faults, "", nullptr));
    ecuio_channel_conversation_t c{};
    ASSERT_EQ(ecuio_session_get_channel_conversation(b.session.get(), 0, &c),
              ECUIO_OK);
    EXPECT_EQ(c.state, ECUIO_CONVERSATION_FAULTED);
    EXPECT_EQ(c.fault, ECUIO_CONVERSATION_FAULT_BEGIN);
    ASSERT_EQ(ecuio_session_close(b.session.get()), ECUIO_OK);
    EXPECT_EQ(ecuio_session_security_unlock(b.session.get(), 0, 0x01,
                                            c.generation, nullptr),
              ECUIO_ERR_SESSION_CLOSED);
    ecuio_channel_conversation_t after{};
    ASSERT_EQ(ecuio_session_get_channel_conversation(b.session.get(), 0,
                                                     &after),
              ECUIO_OK);
    EXPECT_EQ(after.state, ECUIO_CONVERSATION_FAULTED);
    EXPECT_EQ(after.generation, c.generation);
}

TEST(CoreConversationTest, ConsentIsTakenAtCreate)
{
    CASE_ROWS_RUN(consent_taken);
    CASE_ROWS_RUN(consent_taken2);
}

CASE_ROWS(recording_names, case_rows::None);

CASE_ROW(recording_names, a_recording_names_the_part_that_talked, no_fixture)
{
    namespace fs = std::filesystem;
    DoorOpen open;
    const conversation_test::Made m = made();
    Bound bound;
    make_session(&bound, m);
    std::string ids;
    for (size_t c = 0; c < bound.session->module_rx.size(); ++c) {
        const uint32_t rx = bound.session->module_rx[c];
        if ((rx == 0x7E8 || rx == 0x7E9 || rx == 0x7EA) &&
            bound.session->module_tx[c] == rx - 8) {
            char id[16];
            std::snprintf(id, sizeof id, "%s0x%X", ids.empty() ? "" : " ",
                          rx);
            ids += id;
        }
    }
    const std::string line =
        "conversation  talker,1.2.0," +
        ecuio_sha256::hex_of(m.module.data(), m.module.size()) + "," + ids;
    const fs::path root =
        fs::u8path(testing::TempDir()) / "conversation_recording";
    fs::remove_all(root);
    const std::string root_text = root.u8string();
    ecuio_record_options_t o{};
    o.root_utf8 = root_text.c_str();
    ecuio_recorder_t* rec = nullptr;
    ASSERT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_OK)
        << ecuio_last_error_detail();
    char folder[1024] = {};
    uint32_t len = 0;
    ASSERT_EQ(ecuio_recorder_get_folder(rec, folder, sizeof folder, &len),
              ECUIO_OK);
    ASSERT_EQ(ecuio_session_record(bound.session.get(), rec), ECUIO_OK)
        << ecuio_last_error_detail();
    bound.session.reset();
    ASSERT_EQ(ecuio_recorder_close(rec, nullptr), ECUIO_OK);
    const auto events_of = [](const fs::path& f) {
        std::ifstream in(f / "events.log", std::ios::binary);
        std::stringstream all;
        all << in.rdbuf();
        std::string text = all.str();
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
        return text;
    };
    EXPECT_NE(events_of(fs::u8path(folder)).find("\n" + line + "\n"),
              std::string::npos)
        << line << "\n"
        << events_of(fs::u8path(folder));
    ecuio_recording_t* r = nullptr;
    ASSERT_EQ(ecuio_recording_open(folder, nullptr, nullptr, &r), ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_recording_info_t info{};
    EXPECT_EQ(ecuio_recording_get_info(r, &info), ECUIO_OK);
    EXPECT_NE(info.flags & ECUIO_RECORDING_INFO_CONVERSATION, 0u);
    ecuio_recording_close(r);
    const std::string copy = (root / "copy").u8string();
    ecuio_export_options_t x{};
    x.format = ECUIO_EXPORT_FOLDER;
    x.folder_utf8 = folder;
    x.out_path_utf8 = copy.c_str();
    ASSERT_EQ(ecuio_export(&x, nullptr), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_NE(events_of(fs::u8path(copy)).find("\n" + line + "\n"),
              std::string::npos);
    fs::remove_all(root);
}

CASE_ROW(recording_names,
         a_recording_of_an_unbound_session_has_no_conversation_line, no_fixture)
{
    namespace fs = std::filesystem;
    DoorOpen open;
    Bound bound;
    make_session(&bound, made(), "mock://x");
    const fs::path root =
        fs::u8path(testing::TempDir()) / "conversation_unbound";
    fs::remove_all(root);
    const std::string root_text = root.u8string();
    ecuio_record_options_t o{};
    o.root_utf8 = root_text.c_str();
    ecuio_recorder_t* rec = nullptr;
    ASSERT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_OK);
    char folder[1024] = {};
    uint32_t len = 0;
    ASSERT_EQ(ecuio_recorder_get_folder(rec, folder, sizeof folder, &len),
              ECUIO_OK);
    ASSERT_EQ(ecuio_session_record(bound.session.get(), rec), ECUIO_OK);
    bound.session.reset();
    ASSERT_EQ(ecuio_recorder_close(rec, nullptr), ECUIO_OK);
    ecuio_recording_t* r = nullptr;
    ASSERT_EQ(ecuio_recording_open(folder, nullptr, nullptr, &r), ECUIO_OK);
    ecuio_recording_info_t info{};
    EXPECT_EQ(ecuio_recording_get_info(r, &info), ECUIO_OK);
    EXPECT_EQ(info.flags & ECUIO_RECORDING_INFO_CONVERSATION, 0u);
    ecuio_recording_close(r);
    fs::remove_all(root);
}

void recorded(Bound& b, const char* name,
              const std::vector<std::vector<uint8_t>>& frames,
              std::string* rows, std::string* events, uint32_t id = 0x7E8,
              const std::vector<uint32_t>& flags = {})
{
    namespace fs = std::filesystem;
    const fs::path root = fs::u8path(testing::TempDir()) / name;
    fs::remove_all(root);
    const std::string root_text = root.u8string();
    ecuio_record_options_t o{};
    o.root_utf8 = root_text.c_str();
    ecuio_recorder_t* rec = nullptr;
    ASSERT_EQ(ecuio_recorder_open(&o, &rec), ECUIO_OK);
    char folder[1024] = {};
    uint32_t len = 0;
    ASSERT_EQ(ecuio_recorder_get_folder(rec, folder, sizeof folder, &len),
              ECUIO_OK);
    ASSERT_EQ(ecuio_session_record(b.session.get(), rec), ECUIO_OK);
    auto f = std::make_unique<ecuio_frame_t>();
    for (size_t i = 0; i < frames.size(); ++i) {
        const std::vector<uint8_t>& bytes = frames[i];
        *f = ecuio_frame_t{};
        f->arbitration_id = id;
        f->flags = i < flags.size() ? flags[i] : ECUIO_FRAME_FLAG_REASSEMBLED;
        f->data_length = static_cast<uint16_t>(bytes.size());
        std::memcpy(f->data, bytes.data(), bytes.size());
        ecuio_session_dispatch_callbacks(b.session.get(), f.get());
    }
    b.session.reset();
    ASSERT_EQ(ecuio_recorder_close(rec, nullptr), ECUIO_OK);
    const auto text_of_file = [&](const char* file) {
        std::ifstream in(fs::u8path(folder) / file, std::ios::binary);
        std::stringstream all;
        all << in.rdbuf();
        std::string t = all.str();
        t.erase(std::remove(t.begin(), t.end(), '\r'), t.end());
        return t;
    };
    *rows = text_of_file("frames.csv");
    *events = text_of_file("events.log");
    fs::remove_all(root);
}

CASE_ROW(recording_names, a_security_access_is_cut_from_the_recording,
         no_fixture)
{
    DoorOpen open;
    const std::vector<std::vector<uint8_t>> frames = {
        {0x67, 0x01, 0x11, 0x22, 0x33, 0x44}, {0x62, 0xF4, 0x0D, 0x5A}};
    std::string rows;
    std::string events;
    {
        Bound bound;
        make_session(&bound, made());
        ASSERT_NO_FATAL_FAILURE(
            recorded(bound, "conversation_cut", frames, &rows, &events));
    }
    EXPECT_NE(rows.find(",0x7E8,0x500,67 01 00 00 00 00\n"), std::string::npos)
        << rows;
    EXPECT_EQ(rows.find("11 22 33 44"), std::string::npos) << rows;
    EXPECT_NE(rows.find(",0x7E8,0x100,62 F4 0D 5A\n"), std::string::npos);
    EXPECT_NE(events.find("  cut  0x7E8 67 01: 4 bytes cut\n"),
              std::string::npos)
        << events;
    EXPECT_EQ(events.find("SHA-256"), std::string::npos) << events;
    {
        Bound bound;
        make_session(&bound, made(), "mock://x");
        ASSERT_NO_FATAL_FAILURE(
            recorded(bound, "conversation_uncut", frames, &rows, &events));
    }
    EXPECT_NE(rows.find(",0x7E8,0x100,67 01 11 22 33 44\n"), std::string::npos)
        << rows;
    EXPECT_EQ(events.find("  cut  "), std::string::npos);
}

std::vector<std::pair<uint32_t, std::vector<uint8_t>>>
heard_by_callback(const char* uri,
                  const std::vector<std::vector<uint8_t>>& frames,
                  uint32_t id = 0x7E8,
                  const std::vector<uint32_t>& flags = {})
{
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> heard;
    Bound bound;
    make_session(&bound, made(), uri);
    const ecuio_frame_callback_t take = [](const ecuio_frame_t* f, void* u) {
        static_cast<std::vector<std::pair<uint32_t, std::vector<uint8_t>>>*>(u)
            ->emplace_back(f->flags, std::vector<uint8_t>(
                                         f->data, f->data + f->data_length));
    };
    EXPECT_EQ(ecuio_register_frame_callback(bound.session.get(), take, &heard),
              ECUIO_OK);
    auto f = std::make_unique<ecuio_frame_t>();
    for (size_t i = 0; i < frames.size(); ++i) {
        const std::vector<uint8_t>& bytes = frames[i];
        *f = ecuio_frame_t{};
        f->arbitration_id = id;
        f->flags = i < flags.size() ? flags[i] : ECUIO_FRAME_FLAG_REASSEMBLED;
        f->data_length = static_cast<uint16_t>(bytes.size());
        std::memcpy(f->data, bytes.data(), bytes.size());
        ecuio_session_dispatch_callbacks(bound.session.get(), f.get());
    }
    return heard;
}

CASE_ROW(recording_names, a_frame_callback_is_handed_a_seed_and_memory_cut,
         no_fixture)
{
    DoorOpen open;
    const std::vector<std::vector<uint8_t>> frames = {
        {0x67, 0x01, 0x11, 0x22, 0x33, 0x44},
        {0x63, 0x11, 0x22, 0x33},
        {0x62, 0xF4, 0x0D, 0x5A}};
    const uint32_t cut =
        ECUIO_FRAME_FLAG_REASSEMBLED | ECUIO_FRAME_FLAG_ACCESS_CUT;
    const auto heard = heard_by_callback("elm327://bench", frames);
    ASSERT_EQ(heard.size(), 3u);
    EXPECT_EQ(heard[0].first, cut);
    EXPECT_EQ(heard[0].second,
              (std::vector<uint8_t>{0x67, 0x01, 0x00, 0x00, 0x00, 0x00}));
    EXPECT_EQ(heard[1].first, cut);
    EXPECT_EQ(heard[1].second, (std::vector<uint8_t>{0x63, 0x00, 0x00, 0x00}));
    EXPECT_EQ(heard[2].first, ECUIO_FRAME_FLAG_REASSEMBLED);
    EXPECT_EQ(heard[2].second, frames[2]);
    const auto simulated = heard_by_callback("mock://x", frames);
    ASSERT_EQ(simulated.size(), 3u);
    EXPECT_EQ(simulated[0].first, ECUIO_FRAME_FLAG_REASSEMBLED);
    EXPECT_EQ(simulated[0].second, frames[0]);
}

CASE_ROW(recording_names, a_memory_reads_answer_is_cut_from_the_recording,
         no_fixture)
{
    DoorOpen open;
    const std::vector<std::vector<uint8_t>> frames = {
        {0x63, 0x11, 0x22, 0x33, 0x44},
        {0x76, 0x01, 0x11, 0x22, 0x33, 0x44},
        {0x7F, 0x23, 0x31},
        {0x75, 0x20, 0x01, 0x02}};
    std::string rows;
    std::string events;
    {
        Bound bound;
        make_session(&bound, made());
        ASSERT_NO_FATAL_FAILURE(
            recorded(bound, "memory_cut", frames, &rows, &events));
    }
    EXPECT_NE(rows.find(",0x7E8,0x500,63 00 00 00 00\n"), std::string::npos)
        << rows;
    EXPECT_NE(rows.find(",0x7E8,0x500,76 01 00 00 00 00\n"), std::string::npos)
        << rows;
    EXPECT_EQ(rows.find("11 22 33 44"), std::string::npos) << rows;
    EXPECT_NE(rows.find(",0x7E8,0x100,7F 23 31\n"), std::string::npos);
    EXPECT_NE(rows.find(",0x7E8,0x100,75 20 01 02\n"), std::string::npos);
    EXPECT_NE(events.find("  cut  0x7E8 63: 4 bytes cut\n"), std::string::npos)
        << events;
    EXPECT_NE(events.find("  cut  0x7E8 76 01: 4 bytes cut\n"),
              std::string::npos)
        << events;
    EXPECT_EQ(events.find("1a835ed8734f8635"), std::string::npos) << events;
    {
        Bound bound;
        make_session(&bound, made(), "mock://x");
        ASSERT_NO_FATAL_FAILURE(
            recorded(bound, "memory_uncut", frames, &rows, &events));
    }
    EXPECT_NE(rows.find(",0x7E8,0x100,63 11 22 33 44\n"), std::string::npos)
        << rows;
    EXPECT_EQ(events.find("  cut  "), std::string::npos);
}

CASE_ROW(recording_names, a_kline_frame_is_cut_by_its_own_rule, no_fixture)
{
    DoorOpen open;
    const uint32_t kline = ECUIO_FRAME_FLAG_KLINE;
    const uint32_t marked = kline | ECUIO_FRAME_FLAG_ACCESS_CUT;
    const std::vector<std::vector<uint8_t>> frames = {
        {0x67, 0x01, 0x11, 0x22, 0x33, 0x44},
        {0x76, 0x01, 0x11, 0x22},
        {0x63, 0x11, 0x22},
        {0x36, 0x11, 0x22},
        {0x31, 0x03, 0x11, 0x22, 0x33},
        {0x71, 0x02, 0x5A, 0x5B},
        {0x31, 0x02, 0x01, 0x02, 0x03, 0x04},
        {0x61, 0x01, 0x5A}};
    const std::vector<uint32_t> flags = {kline, kline,  kline, kline,
                                         marked, kline, kline, kline};
    const uint32_t key = ECUIO_KLINE_KEY(0x10);
    for (const char* uri : {static_cast<const char*>(nullptr), "mock://x"}) {
        SCOPED_TRACE(uri == nullptr ? "bound" : uri);
        std::string rows;
        std::string events;
        {
            Bound bound;
            if (uri == nullptr) {
                make_session(&bound, made());
            } else {
                make_session(&bound, made(), uri);
            }
            ASSERT_NO_FATAL_FAILURE(recorded(bound, "kline_cut", frames, &rows,
                                             &events, key, flags));
        }
        EXPECT_NE(rows.find(",0x40000010,0xC00,67 01 00 00 00 00\n"),
                  std::string::npos)
            << rows;
        EXPECT_NE(rows.find(",0x40000010,0xC00,76 00 00 00\n"),
                  std::string::npos)
            << "no block counter kept" << rows;
        EXPECT_NE(rows.find(",0x40000010,0xC00,63 00 00\n"), std::string::npos);
        EXPECT_NE(rows.find(",0x40000010,0xC00,36 00 00\n"), std::string::npos);
        EXPECT_NE(rows.find(",0x40000010,0xC00,31 03 00 00 00\n"),
                  std::string::npos)
            << "the sign-in's answer, marked by its sender" << rows;
        EXPECT_NE(rows.find(",0x40000010,0x800,71 02 5A 5B\n"),
                  std::string::npos)
            << "the module's random is kept" << rows;
        EXPECT_NE(rows.find(",0x40000010,0x800,31 02 01 02 03 04\n"),
                  std::string::npos);
        EXPECT_NE(rows.find(",0x40000010,0x800,61 01 5A\n"), std::string::npos);
        EXPECT_EQ(rows.find("11 22"), std::string::npos) << rows;
        EXPECT_NE(events.find("  cut  0x40000010 76: 3 bytes cut\n"),
                  std::string::npos)
            << events;
        EXPECT_NE(events.find("  cut  0x40000010 31 03: 3 bytes cut\n"),
                  std::string::npos)
            << events;
        EXPECT_NE(events.find("  cut  0x40000010 67 01: 4 bytes cut\n"),
                  std::string::npos)
            << events;
    }
    const auto heard = heard_by_callback("mock://x", frames, key, flags);
    ASSERT_EQ(heard.size(), frames.size());
    EXPECT_EQ(heard[1].first, marked);
    EXPECT_EQ(heard[1].second, (std::vector<uint8_t>{0x76, 0x00, 0x00, 0x00}));
    EXPECT_EQ(heard[4].second,
              (std::vector<uint8_t>{0x31, 0x03, 0x00, 0x00, 0x00}));
    EXPECT_EQ(heard[5].first, kline);
    EXPECT_EQ(heard[5].second, frames[5]);

    const auto uds = heard_by_callback("elm327://bench",
                                       {{0x76, 0x01, 0x11, 0x22}});
    ASSERT_EQ(uds.size(), 1u);
    EXPECT_EQ(uds[0].second, (std::vector<uint8_t>{0x76, 0x01, 0x00, 0x00}))
        << "UDS keeps its block counter";
}

CASE_ROW(recording_names, a_frame_whose_kline_flag_and_tag_disagree_is_dropped,
         no_fixture)
{
    DoorOpen open;
    const std::vector<std::vector<uint8_t>> frames = {{0x61, 0x01, 0x5A},
                                                      {0x61, 0x01, 0x5B}};
    const std::vector<uint32_t> untagged = {ECUIO_FRAME_FLAG_KLINE, 0};
    EXPECT_EQ(heard_by_callback("mock://x", frames, 0x10, untagged).size(), 1u)
        << "the flagged one alone is dropped";
    EXPECT_TRUE(heard_by_callback("mock://x", {frames[0]},
                                  ECUIO_KLINE_KEY(0x10), {0})
                    .empty());
    std::string rows;
    std::string events;
    {
        Bound bound;
        make_session(&bound, made(), "mock://x");
        ASSERT_NO_FATAL_FAILURE(recorded(bound, "kline_disagree", frames, &rows,
                                         &events, 0x10, untagged));
    }
    EXPECT_EQ(rows.find("5A"), std::string::npos) << rows;
    EXPECT_NE(rows.find(",0x10,0x0,61 01 5B\n"), std::string::npos) << rows;
}

TEST(CoreConversationTest, ARecordingNamesThePartThatTalked)
{
    CASE_ROWS_RUN(recording_names);
}
} // namespace
