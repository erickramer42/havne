#include "case_rows.h"
#include "dump_file_support.h"
#include "session_flash_support.h"

#include "../core/src/operation_checks.h"
#include "../core/src/operation_journal.h"
#include "../core/src/sha256.h"

#include <ecuio/internal.h>

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <functional>
#include <string>
#include <vector>

namespace {

using namespace session_operation;
using namespace session_flash;

ecuio_operation::journal_record journal_record_of(const Bench& b)
{
    ecuio_operation::journal_record j;
    std::string why;
    (void)ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why);
    return j;
}

std::vector<std::string> hashes_of(const Bytes& bytes)
{
    return {ecuio_sha256::hex_of(bytes.data(), bytes.size())};
}

size_t image_held(const Bench& b)
{
    return b.s->operation->src.bytes.capacity();
}

/* Stopped past the floor with sector 0 marked written, the journal
 * pinning a copy; still silent */
std::string stopped_with_copy(Bench& b, const Flash& f, Bytes* before)
{
    arm(b, silent());
    b.start(flash_made(f));
    *before = b.region(kCode, 2 * kSector);
    (*before)[0] ^= 0x01;
    const std::string pinned = copy_of(b, *before);
    EXPECT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u);
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_operation::journal_record j = journal_record_of(b);
    j.head.copy = pinned;
    j.head.own_restore = false;
    j.mark.written = 1;
    j.mark.erased = 2;
    put_journal(b, j.head, j.mark);
    return pinned;
}

void speak(Bench& b)
{
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
}

CASE_ROWS(restore_writes, Bench);

CASE_ROW(restore_writes, a_restore_writes_the_copy_back_through_the_flashs_run,
         b)
{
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
    EXPECT_EQ(leave_of(b), (Bytes{0x11, 0x01}));
    EXPECT_EQ(image_held(b), 0u) << "the run's end lets the image go";

    const std::string j = journal_file(b);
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

CASE_ROW(restore_writes, a_current_copy_is_refused_and_every_sector_written, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const Bytes original = b.region(kCode, 2 * kSector);
    const std::string copy = copy_of(b, original);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    const std::string now = copy_of(b, b.region(kCode, 2 * kSector));

    EXPECT_EQ(restore(b, now, now.c_str()), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a restore writes every sector of its image: a current copy "
                 "isn't taken, pass NULL");
    EXPECT_EQ(image_held(b), 0u) << "a refused start holds no image";

    const size_t before = b.sent.size();
    ASSERT_EQ(restore(b, now), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u) << "the module holds this image already";
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(b.count(0x34, before), 2u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());

    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_NE(image_held(b), 0u);
    ecuio_session_close(b.s);
    EXPECT_EQ(image_held(b), 0u) << "a close lets the image go";
}

CASE_ROW(restore_writes, a_copy_that_isnt_the_plans_or_the_plugins_is_refused,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const Bytes original = b.region(kCode, 2 * kSector);

    const std::string shorter =
        copy_of(b, Bytes(original.begin(), original.begin() + kSector));
    EXPECT_EQ(restore(b, shorter), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(
        std::string(ecuio_last_error_detail())
            .find(" doesn't cover the flash: it holds no bytes at 00081000"),
        std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(restore(b, "no-such.havnedump"), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail())
                  .rfind("the copy no-such.havnedump can't be read: ", 0),
              0u)
        << ecuio_last_error_detail();
    EXPECT_EQ(restore(b, "sub/copy.havnedump"), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the copy is named as the folder lists it, not by a path");

    const std::string other_rx = copy_of(
        b, original, [](ecuio_dump_file::record& r) { r.rx_id = 0x7E9; });
    EXPECT_EQ(restore(b, other_rx), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + other_rx + " was read from another module");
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

CASE_ROW(restore_writes, a_raw_restore_writes_every_sector, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string raw = raw_of(b, image_two_sectors());
    EXPECT_EQ(restore(b, raw, nullptr,
                      kFlags | ECUIO_OPERATION_RAW_IMAGE |
                          ECUIO_OPERATION_OWN_RESTORE),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "only a flash runs on your own restore");

    ASSERT_EQ(restore(b, raw, nullptr, kFlags | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u);
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
}

CASE_ROW(restore_writes, a_packed_plan_takes_a_raw_image_alone, b)
{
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

CASE_ROW(restore_writes, a_raw_image_is_the_plans_ranges_end_to_end, b)
{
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
    EXPECT_NE(journal_file(b).find(
                  "\"restore\": {\"raw\": \"" +
                  ecuio_sha256::hex_of(image.data(), image.size()) + "\"}"),
              std::string::npos);
}

CASE_ROW(restore_writes, a_restore_is_a_plan_that_declares_it, plain)
{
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
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "only a restore, or a flash on your own restore file, takes "
                 "a raw image");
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

CASE_ROW(restore_writes, a_restore_runs_under_the_writes_envelope, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const Bytes original = b.region(kCode, 2 * kSector);
    const std::string copy = copy_of(b, image_two_sectors());
    const ecuio_operation_request_t unparked = request(kFlags, false);
    EXPECT_EQ(ecuio_session_operation_restore(b.s, &unparked,
                                              b.folder.str().c_str(),
                                              copy.c_str(), nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "confirm the vehicle is parked first: ignition on, not "
                 "Ready; engine off by the key, not by start-stop; in P or "
                 "neutral with the parking brake on");
    EXPECT_EQ(restore(b, copy, nullptr, ECUIO_OPERATION_MAY_UNLOCK),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "connect battery support (a charger in its power-supply "
                 "mode) and confirm it first");
    {
        const HostPower power(9);
        EXPECT_EQ(restore(b, copy), ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "plug the computer in: it runs on its battery at 9%");
    }
    b.s->battery.source = false;
    b.battery_source = false;
    EXPECT_EQ(restore(b, copy), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this adapter reads no battery voltage: a write needs one");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
    b.s->battery.source = true;
    b.battery_source = true;

    b.battery = [](uint32_t) {
        return ecuio_operation::kWriteStartFloorMv - 1;
    };
    const size_t from = b.sent.size();
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_VOLTAGE_LOW);
    EXPECT_EQ(b.count(0x31, from) + b.count(0x34, from), 0u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), original);
}

CASE_ROW(restore_writes,
         a_restore_stopped_past_the_floor_is_recovered_with_its_image, b)
{
    arm(b, silent());
    b.journals = true;
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const std::string copy = copy_of(b, image_two_sectors());
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(journal_record_of(b).head.restore, copy);
    EXPECT_EQ(recovery_of(b).flags, ECUIO_RECOVERY_RESTORE)
        << "only a session's start checks the file";
    EXPECT_EQ(restore(b, copy), ECUIO_ERR_IN_USE);

    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    EXPECT_EQ(
        restore(b, "", nullptr,
                kFlags | ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RAW_IMAGE),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the journal names no file by its path: name the file to "
                 "recover the module with");
    EXPECT_EQ(journal_record_of(b).head.recoveries, 0u);

    ASSERT_EQ(restore(b, copy, nullptr, kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_NE(journal_file(b).find("\"state\": \"done\""), std::string::npos);
}

CASE_ROW(restore_writes,
         a_copy_recovering_a_raw_restore_is_the_journals_file_from_then_on, b)
{
    arm(b, silent());
    b.journals = true;
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const Bytes image = image_two_sectors();
    ASSERT_EQ(restore(b, raw_of(b, image), nullptr,
                      kFlags | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    speak(b);
    const std::string copy = copy_of(b, image);
    ASSERT_EQ(restore(b, copy, nullptr, kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    const std::string text = journal_file(b);
    EXPECT_NE(text.find("\"restore\": {\"copy\": \"" + copy + "\"}"),
              std::string::npos)
        << "the file at hand, not the raw one: " << text;
    EXPECT_EQ(text.find("\"path\""), std::string::npos) << text;
}

CASE_ROW(restore_writes,
         a_flash_left_part_written_is_recovered_by_the_copy_it_pinned, b)
{
    Flash f = restoring_flash();
    f.flash_extra += R"(, "overwrite_safe": true)";
    Bytes before;
    const std::string pinned = stopped_with_copy(b, f, &before);
    ASSERT_FALSE(::testing::Test::HasFailure());
    speak(b);

    const uint32_t flags = kFlags | ECUIO_OPERATION_RECOVER;
    ASSERT_EQ(restore(b, pinned, nullptr, flags), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u)
        << "the copy goes over the sectors already written too";
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
    const std::string text = journal_file(b);
    EXPECT_NE(text.find("\"restore\": {\"copy\": \"" + pinned + "\"}"),
              std::string::npos);
    EXPECT_NE(text.find("\"images\": [\"" + hashes_of(before)[0] + "\"]"),
              std::string::npos)
        << "the restore's from then on: " << text;
}

CASE_ROW(restore_writes,
         a_recovery_by_the_pinned_copy_stopped_is_recovered_again, b)
{
    Flash f = restoring_flash();
    f.flash_extra += R"(, "overwrite_safe": true)";
    Bytes before;
    const std::string pinned = stopped_with_copy(b, f, &before);
    ASSERT_FALSE(::testing::Test::HasFailure());
    b.node.s.flash.dead = false;
    b.node.s.flash.blocks = 0;
    const uint32_t flags = kFlags | ECUIO_OPERATION_RECOVER;
    ASSERT_EQ(restore(b, pinned, nullptr, flags), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_EQ(recovery_of(b).flags, ECUIO_RECOVERY_RESTORE)
        << "only a session's start checks the file";

    speak(b);
    ASSERT_EQ(restore(b, pinned, nullptr, flags), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
}

CASE_ROW(restore_writes, a_restore_retargeted_to_the_plans_images_pins_nothing,
         b)
{
    Bytes before;
    const std::string pinned = stopped_with_copy(b, sim_flash(), &before);
    ASSERT_FALSE(::testing::Test::HasFailure());
    ecuio_operation::journal_record j = journal_record_of(b);
    j.head.restore = pinned;
    j.head.images = hashes_of(before);
    put_journal(b, j.head, j.mark);
    b.node.s.flash.dead = false;
    b.node.s.flash.blocks = 0;
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER);
    ASSERT_EQ(ecuio_session_operation_start_from(
                  b.s, &q, b.folder.str().c_str(), nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.flags, 0u);
    EXPECT_STREQ(r.image, "");
}

CASE_ROW(restore_writes,
         a_file_holding_the_plans_images_goes_over_the_journals_sectors, b)
{
    Flash f = restoring_flash();
    f.flash_extra += R"(, "overwrite_safe": true)";
    Bytes before;
    (void)stopped_with_copy(b, f, &before);
    ASSERT_FALSE(::testing::Test::HasFailure());
    speak(b);
    ASSERT_EQ(
        restore(b, raw_of(b, image_two_sectors()), nullptr,
                kFlags | ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RAW_IMAGE),
        ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 1u) << "those the journal hasn't written";
    (void)b.until_ended(20000);
}

CASE_ROW(restore_writes, a_plain_flash_is_recovered_by_the_copy_it_pinned, b)
{
    Bytes before;
    const std::string pinned = stopped_with_copy(b, sim_flash(), &before);
    ASSERT_FALSE(::testing::Test::HasFailure());
    speak(b);
    const uint32_t flags = kFlags | ECUIO_OPERATION_RECOVER;
    const ecuio_operation::journal_record j = journal_record_of(b);

    ecuio_operation::journal_record other = j;
    other.head.copy =
        copy_of(b, Bytes(before.begin(), before.begin() + kSector));
    put_journal(b, other.head, other.mark);
    EXPECT_EQ(restore(b, other.head.copy, nullptr, flags),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(
        std::string(ecuio_last_error_detail())
            .find(" doesn't cover the flash: it holds no bytes at 00081000"),
        std::string::npos)
        << ecuio_last_error_detail();

    put_journal(b, j.head, j.mark);
    ASSERT_EQ(restore(b, pinned, nullptr, flags), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
}

CASE_ROW(restore_writes, a_flash_that_pinned_no_copy_takes_a_copy_picked, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const Bytes before = b.region(kCode, 2 * kSector);
    const std::string picked = copy_of(b, before);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    speak(b);
    ASSERT_EQ(restore(b, picked, nullptr, kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_NE(
        journal_file(b).find("\"restore\": {\"copy\": \"" + picked + "\"}"),
        std::string::npos)
        << "the journal names the file picked from then on";
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_UNCHECKED, 0u)
        << "the plan reads no hardware id to hold the copy to";
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
}

CASE_ROW(restore_writes,
         a_restore_stopped_takes_the_plans_images_over_every_sector, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(restore_made()));
    const Bytes held = b.region(kCode, 2 * kSector);
    Bytes failing = held;
    failing[kSector + 5] ^= 0x01;
    ASSERT_EQ(restore(b, copy_of(b, failing)), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u);
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    speak(b);
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER);
    ASSERT_EQ(ecuio_session_operation_start_from(
                  b.s, &q, b.folder.str().c_str(), nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u) << "the plan's images, every sector";
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    const std::string text = journal_file(b);
    EXPECT_EQ(text.find("\"restore\""), std::string::npos) << text;
    EXPECT_NE(text.find("\"images\": [\"" + hashes_of(image_two_sectors())[0] +
                        "\"]"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("\"00080000\""), std::string::npos)
        << "every sector of the plan: " << text;
}

CASE_ROW(restore_writes, a_dump_the_sim_gave_is_written_back_and_read_to_match, b)
{
    const std::string dump_op =
        R"({"id": "dump-code", "kind": "dump", "title": "The code", )"
        R"("ecu": "pcm", "level": "01", "steps": [{"step": "upload", )"
        R"("name": "code", "session": "programming", "address": "00080000", )"
        R"("bytes": 8192, "address_bytes": 4, "size_bytes": 4, )"
        R"("dfi": "00"}]}, )";
    conversation_test::Made m = restore_made();
    m.operations = "[" + dump_op + m.operations.substr(1);
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(m));
    const Bytes original = b.region(kCode, 2 * kSector);

    auto dump = [&] {
        const ecuio_operation_request_t q = request(kFlags);
        EXPECT_EQ(
            ecuio_session_operation_start(b.s, &q, b.folder.str().c_str()),
            ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        return std::string(v.name);
    };
    const std::string first = dump();
    ASSERT_FALSE(first.empty());
    EXPECT_EQ(image_at(b.folder.at(first)), original);

    ecuio_operation_request_t flash = request(kFlags | ECUIO_OPERATION_OWN_RESTORE);
    flash.operation = 1;
    ASSERT_EQ(ecuio_session_operation_start_from(b.s, &flash,
                                                 b.folder.str().c_str(),
                                                 nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    ASSERT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    ASSERT_NE(b.region(kCode, 2 * kSector), original);

    ecuio_operation_request_t back = request(kFlags);
    back.operation = 1;
    ASSERT_EQ(ecuio_session_operation_restore(b.s, &back,
                                              b.folder.str().c_str(),
                                              first.c_str(), nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), original);

    const std::string again = dump();
    ASSERT_FALSE(again.empty());
    EXPECT_EQ(image_at(b.folder.at(again)), original)
        << "a second read of the module matches the first copy";
}

} // namespace

TEST(SessionRestoreTest, ARestoreWritesTheCopyBackThroughTheFlashsRun)
{
    CASE_ROWS_RUN(restore_writes);
}
