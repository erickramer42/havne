#include "../../dump_file_support.h"
#include "session_flash_support.h"

#include "../../../core/src/consent_gate.h"
#include "../../../core/src/error_detail.h"
#include "../../../core/src/operation/operation_flash_start.h"
#include "../../../core/src/operation/operation_journal.h"
#include "../../../core/src/sha256.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {
using namespace session_operation;
using namespace session_flash;
namespace fs = std::filesystem;

std::string sha_of(const Bytes& bytes)
{
    return ecuio_sha256::hex_of(bytes.data(), bytes.size());
}

constexpr uint32_t kRaw = ECUIO_OPERATION_RAW_IMAGE | ECUIO_OPERATION_RECOVER;

constexpr uint32_t kSources = ECUIO_RECOVERY_RESTORE |
                              ECUIO_RECOVERY_RESTORE_RAW |
                              ECUIO_RECOVERY_OWN_RESTORE;

std::string g_claimed_path;
std::string g_claimed_text;

void rewrite_on_claim()
{
    std::ofstream(g_claimed_path, std::ios::binary) << g_claimed_text;
}
} // namespace

TEST(SessionRecoveryTest, ARecoveryNamesTheImageItWritesBack)
{
    {
        Bench b;
        arm(b, silent());
        ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
        const std::string copy = copy_of(b, image_two_sectors());
        ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.flags & kSources, ECUIO_RECOVERY_RESTORE);
        EXPECT_STREQ(r.image, copy.c_str()) << "the image restored";
    }
    {
        Bench b;
        arm(b, silent());
        ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
        const Bytes image = image_two_sectors();
        ASSERT_EQ(restore(b, raw_of(b, image), nullptr,
                          kFlags | ECUIO_OPERATION_RAW_IMAGE),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.flags & kSources,
                  ECUIO_RECOVERY_RESTORE | ECUIO_RECOVERY_RESTORE_RAW);
        EXPECT_EQ(std::string(r.image), sha_of(image));
    }
    {
        Bench b;
        arm(b, silent());
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.flags & kSources, ECUIO_RECOVERY_OWN_RESTORE);
        EXPECT_STREQ(r.image, "") << "no file named: the images again";
    }
}

TEST(SessionRecoveryTest, AFlashOnTheOwnRestoreFileIsRecoveredWithThatFile)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const Bytes mine = b.region(kCode, 2 * kSector);
    (void)raw_of(b, mine, "mine.bin");
    const fs::path cwd = fs::current_path();
    fs::current_path(fs::u8path(b.folder.str()));
    const ecuio_status_t st = start(
        b, "mine.bin", ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE);
    fs::current_path(cwd);
    ASSERT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.flags & kSources, ECUIO_RECOVERY_OWN_RESTORE);
    EXPECT_EQ(std::string(r.image), sha_of(mine));

    const std::string text = journal_file(b);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    EXPECT_NE(text.find("\"path\": "), std::string::npos) << text;
    const CarLink car(b);
    ASSERT_EQ(restore(b, "", nullptr, kFlags | kRaw), ECUIO_OK)
        << "the journal's file, named relatively from another directory, "
           "where a car may be too: "
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_UNCHECKED, 0u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), mine);
    r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_RECOVERED);
    EXPECT_EQ(r.flags & kSources,
              ECUIO_RECOVERY_RESTORE | ECUIO_RECOVERY_RESTORE_RAW)
        << "the journal is the restore's from then on";
    EXPECT_EQ(std::string(r.image), sha_of(mine));

    Bench again;
    again.journals = true;
    put_journal(again, text);
    arm(again);
    ASSERT_NO_FATAL_FAILURE(again.start(flash_made()));
    r = recovery_of(again);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(r.flags & kSources, ECUIO_RECOVERY_OWN_RESTORE);
    EXPECT_EQ(std::string(r.image), sha_of(mine)) << "read at connect";
    EXPECT_NE(r.flags & ECUIO_RECOVERY_FILE_AT_HAND, 0u)
        << "the plugin's images can go again";
    Bytes other = mine;
    other[0] ^= 0xFF;
    (void)raw_of(b, other, "mine.bin");
    EXPECT_EQ(restore(again, "", nullptr, kFlags | kRaw),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the file the journal names has changed since the flash: "
                 "name the file to recover the module with");
    ASSERT_EQ(
        restore(again, raw_of(again, mine, "mine.bin"), nullptr, kFlags | kRaw),
        ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(again.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(std::string(recovery_of(again).image), sha_of(mine));

    Bench images;
    images.journals = true;
    std::ofstream(ecuio_operation::journal_path(images.folder.str(), 0x7E8),
                  std::ios::binary)
        << text;
    arm(images);
    ASSERT_NO_FATAL_FAILURE(images.start(flash_made()));
    const CarLink images_car(images);
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER);
    ASSERT_EQ(ecuio_session_operation_start_from(
                  images.s, &q, images.folder.str().c_str(), nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(images.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(images.region(kCode, 2 * kSector), image_two_sectors())
        << "the plan's images, sent again on a car's link";
}

TEST(SessionRecoveryTest, AtConnectACopyIsAtHandWhileItsStampHolds)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string copy = copy_of(b, image_two_sectors());
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_EQ(recovery_of(b).flags & ECUIO_RECOVERY_FILE_AT_HAND, 0u)
        << "only a session's start checks the file";
    const std::string text = journal_file(b);
    const fs::path f = fs::u8path(b.folder.str() + "/" + copy);
    std::ifstream in(f, std::ios::binary);
    const std::string bytes(std::istreambuf_iterator<char>(in), {});
    const fs::file_time_type was = fs::last_write_time(f);
    const auto at_connect = [&](const std::string& file_bytes,
                                fs::file_time_type at) {
        Bench again;
        again.journals = true;
        put_journal(again, text);
        const fs::path there = fs::u8path(again.folder.str() + "/" + copy);
        std::ofstream(there, std::ios::binary) << file_bytes;
        fs::last_write_time(there, at);
        arm(again);
        again.start(restore_made());
        const uint32_t file =
            recovery_of(again).flags & ECUIO_RECOVERY_FILE_AT_HAND;
        ecuio_operation::journal_record j;
        std::string why;
        (void)ecuio_operation::journal_load(again.folder.str(), 0x7E8, &j,
                                            &why);
        ecuio_detail_set("%s", "kept");
        EXPECT_EQ(ecuio_operation::flash_file_at_hand(
                      again.s, again.folder.str(), j.head),
                  file != 0);
        EXPECT_STREQ(ecuio_last_error_detail(), "kept");
        return file;
    };
    EXPECT_NE(at_connect(bytes, was), 0u) << "the copy as the flash read it";
    EXPECT_EQ(at_connect(bytes, was + std::chrono::seconds(2)), 0u)
        << "written since, though its bytes are equal";
    EXPECT_EQ(at_connect(bytes + '\0', was), 0u)
        << "another size at the same time";
}

TEST(SessionRecoveryTest, AtConnectARawFileIsNeverLookedUp)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    ASSERT_EQ(restore(b, raw_of(b, image_two_sectors()), nullptr,
                      kFlags | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    Bench again;
    again.journals = true;
    put_journal(again, journal_file(b));
    arm(again);
    ASSERT_NO_FATAL_FAILURE(again.start(restore_made()));
    EXPECT_EQ(recovery_of(again).flags & ECUIO_RECOVERY_FILE_AT_HAND, 0u)
        << "its path may name another host; the recovery reads it";
}

TEST(SessionRecoveryTest, TheJournalsFileIsTheOneItsClaimReads)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string gone = raw_of(b, image_two_sectors());
    ASSERT_EQ(restore(b, gone, nullptr, kFlags | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    ASSERT_EQ(std::remove(gone.c_str()), 0);
    EXPECT_EQ(restore(b, "", nullptr, kFlags | kRaw),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("can't be read"),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
              ecuio_operation::journal_found::unfinished)
        << why;
    Bytes other = image_two_sectors();
    other[kSector] ^= 0xFF;
    j.head.path = raw_of(b, other, "other.bin");
    j.head.restore = sha_of(other);
    j.head.images = {sha_of(other)};
    g_claimed_path = ecuio_operation::journal_path(b.folder.str(), 0x7E8);
    g_claimed_text = ecuio_operation::journal_text(j.head, j.mark);
    ecuio_operation::journal_test_claimed = &rewrite_on_claim;
    const ecuio_status_t st = restore(b, "", nullptr, kFlags | kRaw);
    ecuio_operation::journal_test_claimed = nullptr;
    ASSERT_EQ(st, ECUIO_OK) << "another session's journal, read under the "
                               "claim: "
                            << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(b.region(kCode, 2 * kSector), other);
}

TEST(SessionRecoveryTest, TheJournalsFileIsHeldToTheSha256ItNames)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    ASSERT_EQ(restore(b, raw_of(b, image_two_sectors()), nullptr,
                      kFlags | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
              ecuio_operation::journal_found::unfinished)
        << why;
    j.head.restore = std::string(64, 'a');
    put_journal(b, j.head, j.mark);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    EXPECT_EQ(restore(b, "", nullptr, kFlags | kRaw),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "its images are the journal's, its SHA-256 isn't";
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the file the journal names has changed since the flash: "
                 "name the file to recover the module with");
}

TEST(SessionRecoveryTest, ARawJournalsFileGoneOrUnnamedIsRefusedBeforeASend)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string file = raw_of(b, image_two_sectors());
    ASSERT_EQ(restore(b, file, nullptr, kFlags | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
              ecuio_operation::journal_found::unfinished)
        << why;
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;

    j.head.path.clear();
    put_journal(b, j.head, j.mark);
    EXPECT_EQ(restore(b, "", nullptr, kFlags | kRaw),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the journal names no file by its path: name the file to "
                 "recover the module with");

    j.head.path = file;
    put_journal(b, j.head, j.mark);
    fs::remove(fs::u8path(file));
    EXPECT_NE(restore(b, "", nullptr, kFlags | kRaw), ECUIO_OK);
    EXPECT_STREQ(ecuio_last_error_detail(), "the image can't be read: there's no such file");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
}

TEST(SessionRecoveryTest, AFlashOverAnUnfinishedJournalIsItsRecoveryWithThePlan)
{
    ecuio_operation::journal_record j = record_after(silent());
    j.head.operation = "flash-older";
    j.head.fingerprint = std::string(64, 'a');
    j.head.images = {std::string(64, 'c')};
    {
        Bench b;
        ecuio_operation::journal_record named;
        b.script = [&](const Bytes& q, size_t, Answer*) {
            std::string why;
            if (q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x00 &&
                named.head.operation.empty()) {
                (void)ecuio_operation::journal_load(b.folder.str(), 0x7E8,
                                                    &named, &why);
            }
            return false;
        };
        ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 1));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
        EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
        EXPECT_EQ(named.mark.state, ecuio_operation::journal_state::writing);
        EXPECT_EQ(named.head.operation, "flash-code")
            << "the journal names the plan before its first erase";
        EXPECT_EQ(named.head.fingerprint,
                  ecuio_sha256::hex(b.s->conversation->fingerprint));
        EXPECT_EQ(named.head.images,
                  std::vector<std::string>{sha_of(image_two_sectors())});
        EXPECT_TRUE(named.head.own_restore);
        EXPECT_EQ(named.head.recoveries, j.head.recoveries + 1);
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.state, ECUIO_RECOVERY_RECOVERED);
        EXPECT_EQ(r.flags & kSources, ECUIO_RECOVERY_OWN_RESTORE);
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
    }
    {
        ecuio_sim_flash_faults locked;
        locked.locked = true;
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 1, locked));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_UNLOCK_REFUSED);
        ecuio_operation::journal_record back;
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &back, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
        EXPECT_EQ(back.head.operation, "flash-older")
            << "stopped before its erase: the journal is put back";
        EXPECT_EQ(back.head.images, j.head.images);
        EXPECT_EQ(recovery_of(b).operation, UINT32_MAX)
            << "the report names the journal's plan, which this plugin lacks";
    }
    j.head.sectors.push_back({kCode + 8 * kSector, kSector});
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 1));
    const std::string before = journal_file(b);
    EXPECT_EQ(start(b), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the plan doesn't write every sector the unfinished flash's "
                 "journal names: flash a plan that writes them, or recover "
                 "the module");
    EXPECT_EQ(journal_file(b), before);
    EXPECT_EQ(count_routine(b, 0xFF00), 0u);
}

TEST(SessionRecoveryTest,
     AFlashOverAnotherPlansJournalStoppedBeforeItsEraseNamesIt)
{
    ecuio_operation::journal_record j = record_after(silent());
    conversation_test::Made m = flash_made();
    std::string older = m.operations;
    const std::string id = "\"flash-code\"";
    older.replace(older.find(id), id.size(), "\"flash-older\"");
    m.operations =
        "[" + older.substr(1, older.size() - 2) + ", " + m.operations.substr(1);
    ecuio_sim_flash_faults faults;
    faults.boot = true;
    faults.boot_erased = 1;
    faults.locked = true;
    Bench b;
    b.journals = true;
    arm(b, faults);
    ASSERT_NO_FATAL_FAILURE(b.start(m));
    j.head.operation = "flash-older";
    j.head.fingerprint = ecuio_sha256::hex(b.s->conversation->fingerprint);
    put_journal(b, j.head, j.mark);
    ecuio_operation_request_t q = request(kFlags | ECUIO_OPERATION_OWN_RESTORE);
    q.operation = 1;
    ASSERT_EQ(ecuio_session_operation_start_from(
                  b.s, &q, b.folder.str().c_str(), nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_UNLOCK_REFUSED);
    ecuio_operation::journal_record back;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &back, &why),
              ecuio_operation::journal_found::unfinished)
        << why;
    EXPECT_EQ(back.head.operation, "flash-older");
    EXPECT_EQ(recovery_of(b).operation, 0u)
        << "put back, the report names the journal's plan, not the flash's";
}
