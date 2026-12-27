#include "../case_rows.h"
#include "session_flash_support.h"

#include "../../../core/src/operation/operation_journal.h"
#include "../../../core/src/sha256.h"

#include <ecuio/internal.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

namespace {
using namespace session_operation;
using namespace session_flash;

Bytes a_tune()
{
    Bytes bytes = image_two_sectors();
    bytes[5] ^= 0x5A;
    bytes[kSector + 9] ^= 0xA5;
    return bytes;
}

Flash bound_to(const char* value)
{
    Flash f = identified_flash();
    bound(f, "D220", value);
    return f;
}

conversation_test::Made imageless_made()
{
    Flash f = identified_flash();
    f.images[0].bin = false;
    conversation_test::Made m = made();
    m.operations = f.json();
    m.memory = f.map.json();
    return m;
}

bool erased(const Bench& b)
{
    return count_routine(b, 0xFF00) != 0;
}

CASE_ROWS(flash_file, Bench);

CASE_ROW(flash_file, a_file_on_a_car_is_bound_by_the_plans_hardware_ids, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    const Bytes tune = a_tune();
    const std::string path = raw_of(b, tune);
    const CarLink car(b);
    ASSERT_EQ(flash_file(b, path, sha_of(tune)), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), tune);
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_MATCHED)
        << "the module answered a hardware id the plan's map lists";
    const std::string text = journal_file(b);
    EXPECT_NE(text.find("\"restore\": {\"raw\": \"" + sha_of(tune) + "\"}"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find(hardware_line()), std::string::npos) << text;
}

CASE_ROW(flash_file, a_file_on_unlisted_hardware_ends_before_the_first_erase,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(
        b.start(flash_made(bound_to("4841564E4553494D2D48572D30303032"))));
    const Bytes before = b.region(kCode, 2 * kSector);
    const Bytes tune = a_tune();
    const CarLink car(b);
    ASSERT_EQ(flash_file(b, raw_of(b, tune), sha_of(tune)), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED) << v.words;
    EXPECT_FALSE(erased(b));
    EXPECT_EQ(b.count(0x34), 0u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
}

CASE_ROW(flash_file, a_file_outside_the_ranges_or_its_hash_sends_nothing, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    const size_t sent = b.sent.size();
    const Bytes longer(2 * kSector + 1);
    EXPECT_EQ(flash_file(b, raw_of(b, longer), sha_of(longer)),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the image holds more bytes than this plan's ranges (8192)");
    const Bytes shorter(2 * kSector - 1);
    EXPECT_EQ(flash_file(b, raw_of(b, shorter), sha_of(shorter)),
              ECUIO_ERR_INVALID_ARGUMENT);

    const Bytes tune = a_tune();
    const std::string path = raw_of(b, tune);
    EXPECT_EQ(flash_file(b, path, sha_of(image_two_sectors())),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the file's SHA-256 isn't the one named: it changed after it "
                 "was picked, and nothing was sent");
    EXPECT_EQ(flash_file(b, path, sha_of(tune).substr(1)),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a flash of a file names it by its path and its SHA-256: 64 "
                 "hex digits, and your restore file alike");
    EXPECT_EQ(flash_file(b, "", sha_of(tune)), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(b.sent.size(), sent);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);

    std::string upper = sha_of(tune);
    for (char& c : upper) {
        c = c >= 'a' && c <= 'f' ? static_cast<char>(c - 'a' + 'A') : c;
    }
    ASSERT_NE(std::string(ecuio_last_error_detail()), "");
    ASSERT_EQ(flash_file(b, path, upper), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_STREQ(ecuio_last_error_detail(), "")
        << "the refusal before leaves no words on a start that was taken";
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
}

CASE_ROW(flash_file, a_plan_that_is_no_flash_takes_no_file, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(made()));
    const Bytes tune = a_tune();
    const size_t sent = b.sent.size();
    EXPECT_EQ(flash_file(b, raw_of(b, tune), sha_of(tune)),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan writes no image: it isn't a flash");
    EXPECT_EQ(b.sent.size(), sent);
}

CASE_ROW(flash_file, a_plan_with_no_image_flashes_a_file, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(imageless_made()));
    EXPECT_EQ(start(b), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan carries no image: flash a file of your own with "
                 "it");
    const Bytes tune = a_tune();
    ASSERT_EQ(flash_file(b, raw_of(b, tune), sha_of(tune)), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(b.region(kCode, 2 * kSector), tune);
}

Flash boot_bound()
{
    Flash f = sim_flash();
    bound(f);
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D220", "role": "hardware", "boot": true}])";
    return f;
}

ecuio_operation_state_t held_file_flashed_again(Bench& b, bool boot_answers,
                                                const Flash& f = boot_bound())
{
    arm(b, silent());
    EXPECT_NO_FATAL_FAILURE(b.start(flash_made(f)));
    const Bytes tune = a_tune();
    const std::string path = raw_of(b, tune);
    EXPECT_EQ(flash_file(b, path, sha_of(tune)), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_NE(recovery_of(b).flags & ECUIO_RECOVERY_RESTORE_RAW, 0u);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    b.node.s.flash.faults.bootid = boot_answers;
    EXPECT_EQ(flash_file(b, path, sha_of(tune)), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_TRUE(b.s->operation->recover);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), tune);
    EXPECT_NE(journal_file(b).find(sha_of(tune)), std::string::npos)
        << "the journal still names the file by its SHA-256";
    return v;
}

CASE_ROW(flash_file, a_held_file_flash_runs_again_as_its_recovery, b)
{
    const ecuio_operation_state_t v = held_file_flashed_again(b, true);
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_MATCHED)
        << "the bootloader answered a hardware id the map lists";
}

CASE_ROW(flash_file, a_held_file_flash_with_its_boot_id_unread_is_unchecked,
         b)
{
    const ecuio_operation_state_t v = held_file_flashed_again(b, false);
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_UNCHECKED)
        << "no id compared on the module: the file is written unchecked";
}

CASE_ROW(flash_file, a_boot_id_with_no_listed_value_compares_nothing, b)
{
    Flash f = sim_flash();
    bound(f, "D221", "4841564E4553494D2D53572D30303031");
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D221", "role": "software"}, )"
                 R"({"did": "D220", "role": "software", "boot": true}])";
    const ecuio_operation_state_t v = held_file_flashed_again(b, true, f);
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_UNCHECKED)
        << "the bootloader answered an id no list holds: placed by the "
           "journal alone, the file is written unchecked";
}

CASE_ROW(flash_file, a_file_and_your_own_restore_go_together_each_by_its_hash,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    const Bytes tune = a_tune();
    const Bytes stock = image_two_sectors();
    const std::string path = raw_of(b, tune);
    const std::string own = raw_of(b, stock, "stock.bin");
    const CarLink car(b);
    const size_t sent = b.sent.size();
    raw_of(b, stock, "image.bin");
    EXPECT_EQ(flash_file(b, path, sha_of(tune)), ECUIO_ERR_INVALID_ARGUMENT)
        << "the file swapped after its pick";
    raw_of(b, tune);
    raw_of(b, tune, "stock.bin");
    EXPECT_EQ(flash_file(b, path, sha_of(tune), kFlags, own.c_str(),
                         sha_of(stock).c_str()),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "your restore file swapped after its pick";
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "your restore file's SHA-256 isn't the one named: it changed "
                 "after it was picked, and nothing was sent");
    EXPECT_EQ(b.sent.size(), sent);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);

    raw_of(b, stock, "stock.bin");
    ASSERT_EQ(flash_file(b, path, sha_of(tune), kFlags, own.c_str(),
                         sha_of(stock).c_str()),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_OWN_RESTORE, 0u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), tune);
    const std::string text = journal_file(b);
    EXPECT_NE(text.find(sha_of(tune)), std::string::npos) << text;
    EXPECT_NE(text.find(sha_of(stock)), std::string::npos)
        << "the journal names your restore by its SHA-256: " << text;
}

CASE_ROW(flash_file, a_raw_restore_with_no_hash_never_reaches_a_car, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const CarLink car(b);
    const size_t sent = b.sent.size();
    EXPECT_EQ(restore(b, raw_of(b, a_tune()), nullptr,
                      kFlags | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a raw image reaches a car's bus only held to the SHA-256 "
                 "its person gave: flash the file by its path and SHA-256");
    EXPECT_EQ(b.sent.size(), sent);
}

CASE_ROW(flash_file, a_held_file_flash_is_recovered_from_its_journals_path, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    const Bytes tune = a_tune();
    ASSERT_EQ(flash_file(b, raw_of(b, tune), sha_of(tune)), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    ASSERT_EQ(restore(b, "", nullptr,
                      kFlags | ECUIO_OPERATION_RECOVER |
                          ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(b.region(kCode, 2 * kSector), tune);
}

#ifndef _WIN32
CASE_ROW(flash_file, a_path_that_is_not_utf8_is_refused_at_the_start, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    const Bytes tune = a_tune();
    const std::string path = raw_of(b, tune, "image-\xff.bin");
    const CarLink car(b);
    const size_t sent = b.sent.size();
    EXPECT_EQ(flash_file(b, path, sha_of(tune)), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail())
                  .find("path isn't UTF-8 text: the journal can't name it, so "
                        "move or rename the file"),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.sent.size(), sent);
    EXPECT_TRUE(journal_file(b).empty());
}
#endif
}

TEST(SessionFlashFileTest, AFileOnACarIsBoundByThePlansHardwareIds)
{
    CASE_ROWS_RUN(flash_file);
}
