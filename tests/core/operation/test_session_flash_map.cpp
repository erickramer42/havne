#include "../../../core/src/operation/operation_journal.h"
#include "session_flash_map_support.h"

#include "conversation_registry.h"

#include <gtest/gtest.h>
#include <ecuio/profile.h>

#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

namespace {
using namespace flash_map;

struct Rig {
    Bench b;
    conversation_test::Plugin plugin;
};

void bind(Rig* r, const Package& p = Package{}, bool read_back = true)
{
    Flash f = identified_flash();
    ASSERT_NO_FATAL_FAILURE(r->b.start(flash_made(f)));
    r->plugin = load(p);
    ASSERT_NE(r->plugin, nullptr);
    ASSERT_NO_FATAL_FAILURE(bind_format4(r->b, r->plugin, read_back));
}

Bytes wrote(const Bench& b)
{
    return b.region(kCode, 2 * kSector);
}

bool erased(const Bench& b)
{
    return count_routine(b, 0xFF00) != 0;
}

Bytes cut(const Bytes& file)
{
    return Bytes(file.begin(), file.begin() + 2 * kSector);
}

const char kNoReadBack[] = "no read-back plan yet (format 4 dump plans): the "
                           "flash would end unverified, and nothing was sent";
const char kParked[] = "confirm the vehicle is parked first";

std::string detail()
{
    return ecuio_last_error_detail();
}

bool says(const char* words)
{
    return detail().find(words) != std::string::npos;
}

void held(Rig* r, const Bytes& file)
{
    ASSERT_EQ(flash_file(r->b, raw_of(r->b, file), sha_of(file)), ECUIO_OK)
        << detail();
    ASSERT_EQ(r->b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    r->b.node.s.flash.faults.silent = false;
    r->b.node.s.flash.dead = false;
}

ecuio_status_t picked(Bench& b, uint32_t flags)
{
    ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER |
                ECUIO_OPERATION_RECOVER_CANDIDATE | flags);
    q.candidate = 0;
    return ecuio_session_operation_start_from(b.s, &q, b.folder.str().c_str(),
                                              nullptr);
}

ecuio_status_t unparked_file(Bench& b, const std::string& path,
                             const std::string& sha256)
{
    const ecuio_operation_request_t q = request(kFlags, false);
    return ecuio_session_operation_flash_file(b.s, &q, b.folder.str().c_str(),
                                              path.c_str(), sha256.c_str(),
                                              nullptr, nullptr);
}
}

TEST(SessionFlashMapTest,
     AFileIsWrittenToTheMapItsMarksPickAndOnlyInsideItsRegions)
{
    Rig r;
    arm(r.b);
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const Bytes file = window_file("AB");
    const Bytes outside = r.b.region(kCode + 2 * kSector, 2 * kSector);
    const std::string path = raw_of(r.b, file);
    const CarLink car(r.b);
    ASSERT_EQ(flash_file(r.b, path, sha_of(file)), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = r.b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(wrote(r.b), cut(file));
    EXPECT_EQ(r.b.region(kCode + 2 * kSector, 2 * kSector), outside)
        << "no byte past the plan's regions is written";
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_MATCHED);
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_READ_BACK, 0u);
    const std::string text = journal_file(r.b);
    EXPECT_NE(text.find("\"map\": \"map-a\""), std::string::npos) << text;
    EXPECT_NE(text.find(sha_of(file)), std::string::npos) << text;
}

TEST(SessionFlashMapTest,
     AFlashNoReadBackPlanVerifiesIsRefusedBeforeAnythingIsSent)
{
    Rig r;
    arm(r.b);
    ASSERT_NO_FATAL_FAILURE(bind(&r, Package{}, false));
    const Bytes file = window_file("AB");
    const std::string path = raw_of(r.b, file);
    const size_t sent = r.b.sent.size();
    const CarLink car(r.b);
    EXPECT_EQ(flash_file(r.b, path, sha_of(file)), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find(kNoReadBack),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::none);
}

TEST(SessionFlashMapTest, AFlashPlanWithADataFormatByteIsRefusedForNoReadBack)
{
    Rig r;
    arm(r.b);
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    auto changed =
        std::make_shared<ecuio_conversation_part>(*r.b.s->conversation);
    for (auto& each : changed->picks) {
        for (ecuio_operation::plan& p : each) {
            ASSERT_FALSE(p.steps.empty());
            p.steps[0].dfi = 0x11;
        }
    }
    r.b.s->conversation = changed;
    const Bytes file = window_file("AB");
    const std::string path = raw_of(r.b, file);
    const size_t sent = r.b.sent.size();
    const CarLink car(r.b);
    EXPECT_EQ(flash_file(r.b, path, sha_of(file)), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find(kNoReadBack),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::none);
}

TEST(SessionFlashMapTest, AMapPickedBySizeAloneSaysSoWhereTheFlashEnds)
{
    Rig r;
    arm(r.b);
    Package p;
    p.maps.resize(1);
    p.maps[0].marks = " ";
    ASSERT_NO_FATAL_FAILURE(bind(&r, p));
    const Bytes file = window_file("ZZ");
    const CarLink car(r.b);
    ASSERT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file)), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = r.b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(std::string(v.words).find("picked by size"), std::string::npos)
        << v.words;
}

TEST(SessionFlashMapTest, ARegisteredPluginsPartIsTheOneTheSessionFlashesFrom)
{
    Rig r;
    arm(r.b);
    Flash f = identified_flash();
    ASSERT_NO_FATAL_FAILURE(r.b.start(flash_made(f)));
    r.plugin = load(Package{});
    ASSERT_NE(r.plugin, nullptr);
    char name[64] = {};
    ASSERT_EQ(ecuio_plugin_register(r.plugin.get(), 0, name, sizeof name),
              ECUIO_OK);
    const ecuio_signal_set_t* set = nullptr;
    ASSERT_EQ(ecuio_profile_lookup(name, &set), ECUIO_OK);
    r.b.s->conversation = ecuio_conversation_of(set);
    ASSERT_NE(r.b.s->conversation, nullptr);
    const Bytes file = window_file("AB");
    const std::string path = raw_of(r.b, file);
    const size_t sent = r.b.sent.size();
    const CarLink car(r.b);
    EXPECT_EQ(flash_file(r.b, path, sha_of(file)), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find(kNoReadBack),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(r.b.sent.size(), sent);
}

TEST(SessionFlashMapTest, AFileOfOneMapOnAModuleOfAnotherSendsNoErase)
{
    Rig r;
    arm(r.b);
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const Bytes before = wrote(r.b);
    const Bytes file = window_file("ZZ", "CD");
    const CarLink car(r.b);
    ASSERT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file)), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = r.b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED) << v.words;
    EXPECT_FALSE(erased(r.b));
    EXPECT_EQ(r.b.count(0x34), 0u);
    EXPECT_EQ(wrote(r.b), before);
}

TEST(SessionFlashMapTest, AFileNoMapOrSeveralMapsHoldSendsNothing)
{
    Rig r;
    arm(r.b);
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const size_t sent = r.b.sent.size();
    const CarLink car(r.b);
    const Bytes neither = window_file("ZZ");
    EXPECT_EQ(flash_file(r.b, raw_of(r.b, neither), sha_of(neither)),
              ECUIO_ERR_INVALID_ARGUMENT);
    const std::string none = ecuio_last_error_detail();
    EXPECT_NE(none.find("matches no memory map"), std::string::npos) << none;
    EXPECT_NE(none.find("'map-a'"), std::string::npos) << none;
    EXPECT_NE(none.find("'map-b'"), std::string::npos) << none;

    const Bytes both = window_file("AB", "CD");
    EXPECT_EQ(flash_file(r.b, raw_of(r.b, both), sha_of(both)),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail())
                  .find("several memory maps, 'map-a', 'map-b'"),
              std::string::npos);

    const Bytes longer(kWindow + 1);
    EXPECT_EQ(flash_file(r.b, raw_of(r.b, longer), sha_of(longer)),
              ECUIO_ERR_INVALID_ARGUMENT);
    const Bytes file = window_file("AB");
    EXPECT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(neither)),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::none);
}

TEST(SessionFlashMapTest, AFormat4FlashRunsOnlyFromAFileTheStartPicksTheMapOf)
{
    Rig r;
    arm(r.b);
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const size_t sent = r.b.sent.size();
    const CarLink car(r.b);
    EXPECT_EQ(start(r.b), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("flash that file"),
              std::string::npos);
    EXPECT_EQ(start(r.b, "copy.havnedump"), ECUIO_ERR_INVALID_ARGUMENT);
    const Bytes file = window_file("AB");
    EXPECT_EQ(restore(r.b, raw_of(r.b, file), nullptr,
                      kFlags | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a raw image names no SHA-256";
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::none);
}

TEST(SessionFlashMapTest, YourRestoreFileMustHoldTheSameMapsMarks)
{
    Rig r;
    arm(r.b);
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const size_t sent = r.b.sent.size();
    const CarLink car(r.b);
    const Bytes file = window_file("AB");
    const Bytes stock = window_file("ZZ", "CD");
    const std::string own = raw_of(r.b, stock, "stock.bin");
    EXPECT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file), kFlags,
                         own.c_str(), sha_of(stock).c_str()),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail())
                  .find("your restore file doesn't fit the plan's memory "
                        "map 'map-a': "),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::none);

    const Bytes own_a = window_file("AB");
    const std::string held = raw_of(r.b, own_a, "stock.bin");
    ASSERT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file), kFlags,
                         held.c_str(), sha_of(own_a).c_str()),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(r.b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
}

TEST(SessionFlashMapTest, AHeldFlashIsRecoveredOnTheMapItsJournalNames)
{
    Rig r;
    arm(r.b, silent());
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const Bytes file = window_file("AB");
    const CarLink car(r.b);
    ASSERT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file)), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(r.b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_NE(journal_file(r.b).find("\"map\": \"map-a\""), std::string::npos);
    r.b.node.s.flash.faults.silent = false;
    r.b.node.s.flash.dead = false;
    ASSERT_EQ(
        restore(r.b, "", nullptr,
                kFlags | ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RAW_IMAGE),
        ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(r.b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(wrote(r.b), cut(file));
}

TEST(SessionFlashMapTest, AJournalNamingNoMapThePluginHasRefusesTheRecovery)
{
    for (const char* named : {"map-z", ""}) {
        Rig r;
        arm(r.b, silent());
        ASSERT_NO_FATAL_FAILURE(bind(&r));
        const Bytes file = window_file("AB");
        const CarLink car(r.b);
        ASSERT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file)), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_EQ(r.b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        ecuio_operation::journal_record j;
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(r.b.folder.str(), 0x7E8, &j, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
        j.head.map = named;
        put_journal(r.b, j.head, j.mark);
        r.b.node.s.flash.faults.silent = false;
        r.b.node.s.flash.dead = false;
        const size_t sent = r.b.sent.size();
        EXPECT_EQ(restore(r.b, "", nullptr,
                          kFlags | ECUIO_OPERATION_RECOVER |
                              ECUIO_OPERATION_RAW_IMAGE),
                  ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_NE(std::string(ecuio_last_error_detail())
                      .find("names no map this plugin has"),
                  std::string::npos)
            << ecuio_last_error_detail();
        EXPECT_EQ(r.b.sent.size(), sent);
        EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::unfinished);
    }
}

TEST(SessionFlashMapTest, AReadVinRecoversItsOwnJournalOnTheMapItNames)
{
    Rig r;
    arm(r.b, silent());
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const Bytes file = window_file("AB");
    const CarLink car(r.b);
    ASSERT_NO_FATAL_FAILURE(identified(r.b, "ZZZFAKE11M0000001"));
    ASSERT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file)), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(r.b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    r.b.node.s.flash.faults.silent = false;
    r.b.node.s.flash.dead = false;
    ASSERT_EQ(
        restore(r.b, "", nullptr,
                kFlags | ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RAW_IMAGE),
        ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(r.b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(wrote(r.b), cut(file));
}

TEST(SessionFlashMapTest, ARecoveryThatCantFindItsJournalSaysWhySendingNothing)
{
    static constexpr uint32_t kRecover =
        kFlags | ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RAW_IMAGE;
    const auto picked = [](Rig& r, uint32_t index) {
        ecuio_operation_request_t q =
            request(kRecover | ECUIO_OPERATION_RECOVER_CANDIDATE);
        q.candidate = index;
        return ecuio_session_operation_restore(
            r.b.s, &q, r.b.folder.str().c_str(), "", nullptr);
    };
    size_t sent = 0;
    const auto refused = [&sent](Rig& r, ecuio_status_t st, ecuio_status_t want,
                                 const char* words) {
        EXPECT_EQ(st, want);
        EXPECT_NE(std::string(ecuio_last_error_detail()).find(words),
                  std::string::npos)
            << ecuio_last_error_detail();
        EXPECT_EQ(r.b.sent.size(), sent) << "nothing was sent";
    };
    Rig r;
    arm(r.b, silent());
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const CarLink car(r.b);
    sent = r.b.sent.size();
    refused(r, restore(r.b, "", nullptr, kRecover), ECUIO_ERR_INVALID_ARGUMENT,
            "there is nothing to recover");
    refused(r, picked(r, 5), ECUIO_ERR_INVALID_ARGUMENT,
            "the module has no such candidate journal");

    put_journal(r.b, R"({"havne_journal": 1, "state": "writing"})");
    refused(r, restore(r.b, "", nullptr, kRecover), ECUIO_ERR_IN_USE,
            "isn't one this Havne reads");
    std::remove(
        ecuio_operation::journal_path(r.b.folder.str(), 0x7E8).c_str());

    const Bytes file = window_file("AB");
    ASSERT_NO_FATAL_FAILURE(identified(r.b, "ZZZFAKE11M0000001"));
    ASSERT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file)), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(r.b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    r.b.node.s.flash.faults.silent = false;
    r.b.node.s.flash.dead = false;
    sent = r.b.sent.size();
    refused(r, picked(r, 0), ECUIO_ERR_INVALID_ARGUMENT,
            "the car's VIN is read, so its own journal is the one recovered, "
            "not a candidate");

    {
        const std::lock_guard<std::mutex> lock(r.b.s->support_mutex);
        r.b.s->identity[0] = ecuio_channel_identity_t{};
    }
    refused(r, restore(r.b, "", nullptr, kRecover), ECUIO_ERR_TOO_SOON,
            "the car's VIN isn't read yet");
    ASSERT_NO_FATAL_FAILURE(identified(r.b, nullptr, ECUIO_IDENTITY_UNANSWERED));
    refused(r, restore(r.b, "", nullptr, kRecover), ECUIO_ERR_INVALID_ARGUMENT,
            "no module answered the car's VIN");
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::none)
        << "the car's own journal is another key's";
}

TEST(SessionFlashMapTest, ARecoveryNeedsTheReadBackAndAFileNotACopy)
{
    Rig r;
    arm(r.b, silent());
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const Bytes file = window_file("AB");
    const CarLink car(r.b);
    ASSERT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file)), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(r.b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    r.b.node.s.flash.faults.silent = false;
    r.b.node.s.flash.dead = false;
    const size_t sent = r.b.sent.size();
    EXPECT_EQ(restore(r.b, "copy.havnedump", nullptr,
                      kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("never from a copy"),
              std::string::npos)
        << ecuio_last_error_detail();
    const auto kept = r.b.s->conversation;
    auto without =
        std::make_shared<ecuio_conversation_part>(*r.b.s->conversation);
    without->operations.pop_back();
    r.b.s->conversation = without;
    EXPECT_EQ(
        restore(r.b, "", nullptr,
                kFlags | ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RAW_IMAGE),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find(kNoReadBack),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::unfinished);
    r.b.s->conversation = kept;
}

TEST(SessionFlashMapTest, AJournalsMapIsTheOneARecoveryHoldsItsFileTo)
{
    Rig r;
    arm(r.b, silent());
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const Bytes file = window_file("AB");
    const CarLink car(r.b);
    ASSERT_EQ(flash_file(r.b, raw_of(r.b, file), sha_of(file)), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(r.b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(r.b.folder.str(), 0x7E8, &j, &why),
              ecuio_operation::journal_found::unfinished)
        << why;
    j.head.map = "map-b";
    put_journal(r.b, j.head, j.mark);
    r.b.node.s.flash.faults.silent = false;
    r.b.node.s.flash.dead = false;
    const size_t sent = r.b.sent.size();
    EXPECT_EQ(
        restore(r.b, "", nullptr,
                kFlags | ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RAW_IMAGE),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("'map-b'"),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(r.b.sent.size(), sent);
}

TEST(SessionFlashMapTest, ARecoveryNamingNoFileWritesTheFileItsJournalNames)
{
    Rig r;
    arm(r.b, silent());
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const Bytes file = window_file("AB");
    const CarLink car(r.b);
    ASSERT_NO_FATAL_FAILURE(held(&r, file));
    ASSERT_EQ(recover(r.b), ECUIO_OK) << detail();
    const ecuio_operation_state_t v = r.b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(wrote(r.b), cut(file));
}

TEST(SessionFlashMapTest, ARecoveryNamingNoFileRefusesAChangedOrMissingFile)
{
    Rig r;
    arm(r.b, silent());
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const Bytes file = window_file("AB");
    const CarLink car(r.b);
    ASSERT_NO_FATAL_FAILURE(held(&r, file));
    const size_t sent = r.b.sent.size();
    Bytes changed = file;
    changed[0x100] ^= 0x01;
    const std::string path = raw_of(r.b, changed);
    EXPECT_EQ(recover(r.b), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_TRUE(says("the file the journal names has changed since the "
                     "flash: name the file to recover the module with"))
        << detail();
    EXPECT_EQ(recover(r.b, "copy.havnedump"), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_TRUE(says("a recovery is a flash's, with no copy")) << detail();
    ASSERT_EQ(std::remove(path.c_str()), 0);
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER);
    EXPECT_EQ(ecuio_session_operation_start(r.b.s, &q,
                                            r.b.folder.str().c_str()),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_TRUE(says("the image can't be read: ")) << detail();
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::unfinished);
}

TEST(SessionFlashMapTest, APickedJournalWritesItsOwnFileOnlyOnThePersonsWord)
{
    Rig r;
    arm(r.b, silent());
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const Bytes file = window_file("AB");
    const CarLink car(r.b);
    ASSERT_NO_FATAL_FAILURE(held(&r, file));
    ASSERT_NO_FATAL_FAILURE(identified(r.b, nullptr, ECUIO_IDENTITY_UNANSWERED));
    const size_t sent = r.b.sent.size();
    EXPECT_EQ(picked(r.b, 0u), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_TRUE(says("the journal holds none of the ids the plan says the "
                     "bootloader answers"))
        << detail();
    Bytes changed = file;
    changed[0x100] ^= 0x01;
    (void)raw_of(r.b, changed);
    EXPECT_EQ(picked(r.b, ECUIO_OPERATION_SAME_CAR),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_TRUE(says("the file the journal names has changed since the "
                     "flash"))
        << detail();
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::unfinished);
    (void)raw_of(r.b, file);
    ASSERT_EQ(picked(r.b, ECUIO_OPERATION_SAME_CAR), ECUIO_OK) << detail();
    const ecuio_operation_state_t v = r.b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(wrote(r.b), cut(file));
}

TEST(SessionFlashMapTest, TheGatesRefuseAFileFlashBeforeTheFileIsRead)
{
    Rig r;
    arm(r.b);
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const std::string gone = r.b.folder.str() + "/gone.bin";
    const std::string sha = sha_of(window_file("AB"));
    const size_t sent = r.b.sent.size();
    {
        const CarLink car(r.b);
        EXPECT_EQ(unparked_file(r.b, gone, sha), ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_TRUE(says(kParked)) << detail();
    }
    r.b.s->consent_applied = false;
    g_ecuio_conversation_door.store(false);
    EXPECT_EQ(flash_file(r.b, gone, sha), ECUIO_ERR_CONSENT_REQUIRED)
        << detail();
    g_ecuio_conversation_door.store(true);
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(journal_of(r.b), ecuio_operation::journal_found::none);
    {
        const CarLink car(r.b);
        EXPECT_EQ(flash_file(r.b, gone, sha), ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_TRUE(says("the image can't be read"))
            << "with every gate met the pick reads the file: " << detail();
    }

    Rig dvi;
    dvi.b.uri = "dvi://bench";
    arm(dvi.b);
    ASSERT_NO_FATAL_FAILURE(bind(&dvi));
    const size_t before = dvi.b.sent.size();
    const CarLink car(dvi.b);
    EXPECT_EQ(flash_file(dvi.b, dvi.b.folder.str() + "/gone.bin", sha),
              ECUIO_ERR_NOT_IMPLEMENTED)
        << detail();
    EXPECT_TRUE(says("dvi:// is proven against a simulated adapter only"))
        << detail();
    EXPECT_EQ(dvi.b.sent.size(), before);
    EXPECT_EQ(journal_of(dvi.b), ecuio_operation::journal_found::none);
}

TEST(SessionFlashMapTest, TheGatesRefuseARecoveryBeforeItsJournalIsRead)
{
    Rig r;
    arm(r.b);
    ASSERT_NO_FATAL_FAILURE(bind(&r));
    const CarLink car(r.b);
    put_journal(r.b, R"({"havne_journal": 1, "state": "writing"})");
    const size_t sent = r.b.sent.size();
    const std::string folder = r.b.folder.str();
    const ecuio_operation_request_t raw = request(
        kFlags | ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RAW_IMAGE, false);
    EXPECT_EQ(ecuio_session_operation_restore(r.b.s, &raw, folder.c_str(), "",
                                              nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_TRUE(says(kParked)) << detail();
    const ecuio_operation_request_t bare =
        request(kFlags | ECUIO_OPERATION_RECOVER, false);
    EXPECT_EQ(ecuio_session_operation_start_from(r.b.s, &bare, folder.c_str(),
                                                 nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_TRUE(says(kParked)) << detail();
    r.b.s->consent_applied = false;
    EXPECT_EQ(recover(r.b), ECUIO_ERR_CONSENT_REQUIRED) << detail();
    r.b.s->consent_applied = true;
    EXPECT_EQ(r.b.sent.size(), sent);
    EXPECT_EQ(restore(r.b, "", nullptr,
                      kFlags | ECUIO_OPERATION_RECOVER |
                          ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_ERR_IN_USE)
        << "parked, the journal is read and refused: " << detail();
    EXPECT_TRUE(says("isn't one this Havne reads")) << detail();
    EXPECT_EQ(r.b.sent.size(), sent);

    Rig dvi;
    dvi.b.uri = "dvi://bench";
    arm(dvi.b);
    ASSERT_NO_FATAL_FAILURE(bind(&dvi));
    const CarLink bench(dvi.b);
    put_journal(dvi.b, R"({"havne_journal": 1, "state": "writing"})");
    const size_t before = dvi.b.sent.size();
    EXPECT_EQ(recover(dvi.b), ECUIO_ERR_NOT_IMPLEMENTED) << detail();
    EXPECT_TRUE(says("dvi:// is proven against a simulated adapter only"))
        << detail();
    EXPECT_EQ(dvi.b.sent.size(), before);
}
