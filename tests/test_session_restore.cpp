#include "dump_file_support.h"
#include "session_flash_support.h"

#include "../core/src/consent_gate.h"
#include "../core/src/operation_identity.h"
#include "../core/src/operation_journal.h"
#include "../core/src/sha256.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <functional>
#include <string>

namespace {

using namespace session_operation;
using namespace session_flash;

/* A copy of bytes as the code region's, read by this session's plugin */
std::string
copy_of(Bench& b, const Bytes& bytes,
        const std::function<void(ecuio_dump_file::record&)>& change = {})
{
    ecuio_dump_file::record r = dump_file_test::record_of();
    ecuio_dump_file::range code;
    code.name = "code";
    code.step = ECUIO_DUMP_STEP_UPLOAD;
    code.session = ECUIO_DUMP_SESSION_PROGRAMMING;
    code.address = kCode;
    code.bytes = bytes.size();
    r.ranges = {code};
    r.plugin_id = "talker";
    r.operation = "dump-code";
    std::memcpy(r.fingerprint, b.s->conversation->fingerprint,
                sizeof r.fingerprint);
    if (change) {
        change(r);
    }
    const std::string file =
        ecuio_dump_file::build(r, bytes.data(), bytes.size());
    const std::string name = dump_file_test::name_for(file);
    std::ofstream(b.folder.str() + "/" + name, std::ios::binary) << file;
    return name;
}

std::string raw_of(Bench& b, const Bytes& bytes)
{
    const std::string path = b.folder.str() + "/image.bin";
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    return path;
}

ecuio_status_t restore(Bench& b, const std::string& image,
                       const char* current = nullptr, uint32_t flags = kFlags)
{
    const ecuio_operation_request_t q = request(flags);
    return ecuio_session_operation_restore(b.s, &q, b.folder.str().c_str(),
                                           image.c_str(), current);
}

ecuio_operation::journal_record journal_record_of(const Bench& b)
{
    ecuio_operation::journal_record j;
    std::string why;
    (void)ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why);
    return j;
}

std::string journal_text_of(const Bench& b)
{
    std::ifstream f(ecuio_operation::journal_path(b.folder.str(), 0x7E8),
                    std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

struct Verdict {
    explicit Verdict(ecuio_operation::identity v)
    {
        ecuio_operation::identity_test_verdict.store(1 + static_cast<int>(v));
    }
    ~Verdict() { ecuio_operation::identity_test_verdict.store(0); }
    Verdict(const Verdict&) = delete;
    Verdict& operator=(const Verdict&) = delete;
};

} // namespace

TEST(SessionRestoreTest, ARestoreWritesTheCopyBackThroughTheFlashsRun)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const Bytes original = b.region(kCode, 2 * kSector);
    const std::string copy = copy_of(b, original);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    ASSERT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());

    const size_t before = b.sent.size();
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u) << "no current copy: every sector";
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_UNCHECKED, 0u);
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION, 0u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), original);
    EXPECT_EQ(b.count(0x34, before), 2u);
    EXPECT_EQ(b.sent.back(), (Bytes{0x11, 0x01}));

    const std::string j = journal_text_of(b);
    EXPECT_NE(j.find("\"state\": \"done\""), std::string::npos) << j;
    EXPECT_NE(j.find("\"restore\": {\"copy\": \"" + copy + "\"}"),
              std::string::npos)
        << j;
    EXPECT_NE(j.find("\"images\": [\"" +
                     ecuio_sha256::hex_of(original.data(), original.size()) +
                     "\"]"),
              std::string::npos)
        << j;
}

TEST(SessionRestoreTest,
     AgainstTheCurrentCopyOnlyTheSectorsThatDifferAreWritten)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const Bytes original = b.region(kCode, 2 * kSector);
    const std::string copy = copy_of(b, original);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    const std::string now = copy_of(b, b.region(kCode, 2 * kSector));

    EXPECT_EQ(restore(b, now, now.c_str()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the module already holds this image: there is nothing to "
                 "write");

    const size_t before = b.sent.size();
    ASSERT_EQ(restore(b, copy, now.c_str()), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 1u);
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(b.count(0x34, before), 1u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), original);
}

TEST(SessionRestoreTest, ACopyThatIsntThePlansOrThePluginsIsRefused)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const Bytes original = b.region(kCode, 2 * kSector);

    const std::string shorter =
        copy_of(b, Bytes(original.begin(), original.begin() + kSector));
    EXPECT_EQ(restore(b, shorter), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail())
                  .find("'s ranges aren't this flash's images"),
              std::string::npos)
        << ecuio_last_error_detail();

    const std::string other_tx = copy_of(
        b, original, [](ecuio_dump_file::record& r) { r.tx_id = 0x7E1; });
    EXPECT_EQ(restore(b, other_tx), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + other_tx + " was read from another module");

    const std::string other_plugin =
        copy_of(b, original,
                [](ecuio_dump_file::record& r) { r.plugin_id = "someone"; });
    EXPECT_EQ(restore(b, other_plugin), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + other_plugin +
                  " was read with the plugin someone: restore it with that "
                  "plugin");

    const std::string spoiled = copy_of(b, original);
    {
        std::fstream f(b.folder.str() + "/" + spoiled,
                       std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(ECUIO_DUMP_HEADER_BYTES + 5);
        f.put('\x5A');
    }
    EXPECT_EQ(restore(b, spoiled), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("doesn't verify"),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);

    const std::string other_version =
        copy_of(b, original,
                [](ecuio_dump_file::record& r) { r.fingerprint[0] ^= 0x01; });
    ASSERT_EQ(restore(b, other_version), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION, 0u);
}

TEST(SessionRestoreTest, APackedPlanTakesARawImageAlone)
{
    Bench b;
    arm(b);
    Flash f = restoring_flash();
    f.images[0].extra = R"(, "dfi": "11")";
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
    const Bytes original = b.region(kCode, 2 * kSector);
    const std::string copy = copy_of(b, original);
    EXPECT_EQ(restore(b, copy), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan sends its image in format 11, and a copy Havne "
                 "read is plain: restore an image already in that form");

    ASSERT_EQ(restore(b, raw_of(b, original), nullptr,
                      kFlags | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED);
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_DFI_CLAIMED, 0u);
}

TEST(SessionRestoreTest, ARawImageIsThePlansRangesEndToEnd)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const uint32_t raw = kFlags | ECUIO_OPERATION_RAW_IMAGE;
    EXPECT_EQ(restore(b, b.folder.str() + "/none.bin", nullptr, raw),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the image can't be read: there's no such file");
    EXPECT_EQ(restore(b, raw_of(b, Bytes(2 * kSector - 1)), nullptr, raw),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the image holds fewer bytes than this plan's ranges (8192)");
    EXPECT_EQ(restore(b, raw_of(b, Bytes(2 * kSector + 1)), nullptr, raw),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the image holds more bytes than this plan's ranges (8192)");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);

    const Bytes image = image_two_sectors();
    ASSERT_EQ(restore(b, raw_of(b, image), nullptr, raw), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(b.region(kCode, 2 * kSector), image);
    EXPECT_NE(journal_text_of(b).find(
                  "\"restore\": {\"raw\": \"" +
                  ecuio_sha256::hex_of(image.data(), image.size()) + "\"}"),
              std::string::npos);
}

TEST(SessionRestoreTest, ARestoreIsAPlanThatDeclaresIt)
{
    Bench plain;
    arm(plain);
    ASSERT_NO_FATAL_FAILURE(plain.start(flash_made()));
    const std::string copy = copy_of(plain, plain.region(kCode, 2 * kSector));
    EXPECT_EQ(restore(plain, copy), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan writes no copy back: its plugin declares no "
                 "\"restore\"");
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RAW_IMAGE);
    EXPECT_EQ(ecuio_session_operation_start_from(
                  plain.s, &q, plain.folder.str().c_str(), nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), "only a restore takes a raw image");
    EXPECT_EQ(ecuio_session_operation_restore(
                  plain.s, &q, plain.folder.str().c_str(), nullptr, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);

    Bench only;
    arm(only);
    ASSERT_NO_FATAL_FAILURE(only.start(restore_made(false)));
    const Bytes image = image_two_sectors();
    ASSERT_EQ(restore(only, copy_of(only, image)), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(only.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(only.region(kCode, 2 * kSector), image);
}

TEST(SessionRestoreTest, TheIdentitySeamsMismatchRefusesBeforeTheJournal)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string copy = copy_of(b, image_two_sectors());
    {
        const Verdict mismatch(ecuio_operation::identity::mismatch);
        EXPECT_EQ(restore(b, copy), ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "the image's module isn't this one");
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
        EXPECT_EQ(b.files(), std::vector<std::string>{copy});
    }
    const Verdict match(ecuio_operation::identity::match);
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_IDENT_UNCHECKED, 0u);
}

TEST(SessionRestoreTest, AnUncheckedImageIsRefusedWhereACarMayBe)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string copy = copy_of(b, image_two_sectors());
    b.s->consent_applied = true;
    g_ecuio_conversation_door.store(false);
    EXPECT_EQ(restore(b, copy), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this Havne doesn't yet check that an image belongs to the "
                 "module, so it restores only on a bus no car is on");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
    b.s->no_car_bus = true;
    EXPECT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    g_ecuio_conversation_door.store(true);
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
}

TEST(SessionRestoreTest, ARestoreRunsUnderTheWritesEnvelope)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string copy = copy_of(b, image_two_sectors());
    EXPECT_EQ(restore(b, copy, nullptr, ECUIO_OPERATION_MAY_UNLOCK),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

TEST(SessionRestoreTest, ARestoreStoppedPastTheFloorIsRecoveredWithItsImage)
{
    Bench b;
    ecuio_sim_flash_faults silent;
    silent.silent = true;
    arm(b, silent);
    b.journals = true;
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string copy = copy_of(b, image_two_sectors());
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(journal_record_of(b).head.restore, copy);
    EXPECT_EQ(restore(b, copy), ECUIO_ERR_IN_USE);

    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER);
    EXPECT_EQ(ecuio_session_operation_start_from(
                  b.s, &q, b.folder.str().c_str(), nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the module was being restored from " + copy +
                  ": recover it with the restore and that image");
    Bytes other = image_two_sectors();
    other[3] ^= 0x01;
    EXPECT_EQ(restore(b, copy_of(b, other), nullptr,
                      kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the restore was begun with another image: recover the module "
              "with " +
                  copy);
    EXPECT_EQ(journal_record_of(b).head.recoveries, 0u);

    ASSERT_EQ(restore(b, copy, nullptr, kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_NE(journal_text_of(b).find("\"state\": \"done\""),
              std::string::npos);
}

TEST(SessionRestoreTest, AFlashLeftPartWrittenIsRecoveredByTheCopyItPinned)
{
    Bench b;
    ecuio_sim_flash_faults silent;
    silent.silent = true;
    arm(b, silent);
    Flash f = restoring_flash();
    f.flash_extra += R"(, "overwrite_safe": true)";
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
    Bytes before = b.region(kCode, 2 * kSector);
    before[0] ^= 0x01;
    const std::string pinned = copy_of(b, before);
    ASSERT_EQ(start(b, pinned.c_str()), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u);
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    ecuio_operation::journal_record j = journal_record_of(b);
    j.mark.written = 1;
    j.mark.erased = 2;
    std::ofstream(ecuio_operation::journal_path(b.folder.str(), 0x7E8),
                  std::ios::binary)
        << ecuio_operation::journal_text(j.head, j.mark);

    const uint32_t flags = kFlags | ECUIO_OPERATION_RECOVER;
    const std::string other = copy_of(b, image_two_sectors());
    EXPECT_EQ(restore(b, other, nullptr, flags), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the flash pinned the copy " + pinned +
                  ": recover the module with that copy");
    ASSERT_EQ(restore(b, pinned, nullptr, flags), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u)
        << "the copy goes over the sectors already written too";
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
    EXPECT_NE(
        journal_text_of(b).find("\"restore\": {\"copy\": \"" + pinned + "\"}"),
        std::string::npos);
}

TEST(SessionRestoreTest, AFlashThatPinnedNoCopyIsRecoveredByItsImagesAlone)
{
    Bench b;
    ecuio_sim_flash_faults silent;
    silent.silent = true;
    arm(b, silent);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string copy = copy_of(b, b.region(kCode, 2 * kSector));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_EQ(restore(b, copy, nullptr, kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the flash pinned no copy: recover the module by sending its "
                 "images again");
}
