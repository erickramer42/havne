#include "dump_file_support.h"
#include "session_flash_support.h"

#include "../core/src/consent_gate.h"
#include "../core/src/operation_journal.h"
#include "../core/src/sha256.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>

namespace {

using namespace session_operation;
using namespace session_flash;

std::string copy_of(Bench& b, const Bytes& bytes)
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
    const std::string file =
        ecuio_dump_file::build(r, bytes.data(), bytes.size());
    const std::string name = dump_file_test::name_for(file);
    std::ofstream(b.folder.str() + "/" + name, std::ios::binary) << file;
    return name;
}

std::string raw_of(Bench& b, const Bytes& bytes, const char* name)
{
    const std::string path = b.folder.str() + "/" + name;
    std::ofstream(path, std::ios::binary)
        .write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    return path;
}

std::string sha_of(const Bytes& bytes)
{
    return ecuio_sha256::hex_of(bytes.data(), bytes.size());
}

ecuio_status_t from(Bench& b, uint32_t flags, const char* copy)
{
    const ecuio_operation_request_t q = request(kFlags | flags);
    return ecuio_session_operation_start_from(b.s, &q, b.folder.str().c_str(),
                                              copy);
}

ecuio_status_t restore(Bench& b, const std::string& image, uint32_t flags,
                       const char* current = nullptr)
{
    const ecuio_operation_request_t q = request(kFlags | flags);
    return ecuio_session_operation_restore(b.s, &q, b.folder.str().c_str(),
                                           image.c_str(), current);
}

struct CarLink {
    explicit CarLink(Bench& b)
    {
        b.s->consent_applied = true;
        g_ecuio_conversation_door.store(false);
    }
    ~CarLink() { g_ecuio_conversation_door.store(true); }
    CarLink(const CarLink&) = delete;
    CarLink& operator=(const CarLink&) = delete;
};

ecuio_module_recovery_t recovery_of(const Bench& b)
{
    ecuio_module_recovery_t r{};
    r.struct_size = sizeof r;
    EXPECT_EQ(ecuio_session_get_module_recovery(b.s, 0, &r), ECUIO_OK);
    return r;
}

ecuio_sim_flash_faults silent()
{
    ecuio_sim_flash_faults f;
    f.silent = true;
    return f;
}

constexpr uint32_t kSources =
    ECUIO_RECOVERY_COPY_PINNED | ECUIO_RECOVERY_RESTORE |
    ECUIO_RECOVERY_RESTORE_RAW | ECUIO_RECOVERY_OWN_RESTORE;

} // namespace

TEST(SessionRecoveryTest, ARecoveryNamesTheImageItWritesBack)
{
    {
        Bench b;
        arm(b, silent());
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const std::string copy = copy_of(b, b.region(kCode, 2 * kSector));
        ASSERT_EQ(start(b, copy.c_str()), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.flags & kSources, ECUIO_RECOVERY_COPY_PINNED);
        EXPECT_STREQ(r.image, copy.c_str());
    }
    {
        Bench b;
        arm(b, silent());
        ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
        const std::string copy = copy_of(b, image_two_sectors());
        const std::string current = copy_of(b, b.region(kCode, 2 * kSector));
        ASSERT_EQ(restore(b, copy, 0, current.c_str()), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.flags & kSources, ECUIO_RECOVERY_RESTORE);
        EXPECT_STREQ(r.image, copy.c_str()) << "the image, not the current";
    }
    {
        Bench b;
        arm(b, silent());
        ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
        const Bytes image = image_two_sectors();
        ASSERT_EQ(restore(b, raw_of(b, image, "image.bin"),
                          ECUIO_OPERATION_RAW_IMAGE),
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
    const std::string file = raw_of(b, mine, "mine.bin");
    ASSERT_EQ(from(b, ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE,
                   file.c_str()),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.flags & kSources, ECUIO_RECOVERY_OWN_RESTORE);
    EXPECT_EQ(std::string(r.image), sha_of(mine));

    const std::string text = journal_file(b);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    Bytes other = mine;
    other[0] ^= 0xFF;
    const std::string wrong = raw_of(b, other, "other.bin");
    EXPECT_EQ(
        restore(b, wrong, ECUIO_OPERATION_RAW_IMAGE | ECUIO_OPERATION_RECOVER),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the flash pinned your restore file " +
                  sha_of(mine).substr(0, 12) +
                  "...: recover the module with that file");

    {
        const CarLink car(b);
        EXPECT_EQ(restore(b, file,
                          ECUIO_OPERATION_RAW_IMAGE | ECUIO_OPERATION_RECOVER),
                  ECUIO_ERR_NOT_IMPLEMENTED);
        EXPECT_EQ(std::string(ecuio_last_error_detail()),
                  "your restore file " + sha_of(mine).substr(0, 12) +
                      "... can't be matched to the module, so this Havne "
                      "writes it back only on a bus no car is on: recover "
                      "the module by sending its images again");
    }
    ASSERT_EQ(
        restore(b, file, ECUIO_OPERATION_RAW_IMAGE | ECUIO_OPERATION_RECOVER),
        ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(b.region(kCode, 2 * kSector), mine);
    r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_RECOVERED);
    EXPECT_EQ(r.flags & kSources,
              ECUIO_RECOVERY_RESTORE | ECUIO_RECOVERY_RESTORE_RAW)
        << "the journal is the restore's from then on";
    EXPECT_EQ(std::string(r.image), sha_of(mine));

    Bench again;
    again.journals = true;
    std::ofstream(ecuio_operation::journal_path(again.folder.str(), 0x7E8),
                  std::ios::binary)
        << text;
    arm(again);
    ASSERT_NO_FATAL_FAILURE(again.start(flash_made()));
    r = recovery_of(again);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(r.flags & kSources, ECUIO_RECOVERY_OWN_RESTORE);
    EXPECT_EQ(std::string(r.image), sha_of(mine)) << "read at connect";
    ASSERT_EQ(restore(again, raw_of(again, mine, "mine.bin"),
                      ECUIO_OPERATION_RAW_IMAGE | ECUIO_OPERATION_RECOVER),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(again.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(std::string(recovery_of(again).image), sha_of(mine));
}
