#include "case_rows.h"
#include "dump_file_support.h"
#include "session_flash_support.h"

#include "../core/src/consent_gate.h"
#include "../core/src/operation_journal.h"

#include <ecuio/internal.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>

namespace {

using namespace session_operation;
using namespace session_flash;

constexpr char kThisCar[] = "ZZZFAKE11M0000001";
constexpr char kOtherCar[] = "ZZZFAKE11M0000002";

std::vector<uint8_t> text_bytes(const char* t)
{
    return std::vector<uint8_t>(t, t + std::strlen(t));
}

/* The sim's hardware DID as a record holds it, and its software DID as
 * another flash left it */
ecuio_dump_file::record sim_record()
{
    ecuio_dump_file::record r = dump_file_test::record_of();
    ecuio_dump_file::ident hw;
    hw.did = 0xD220;
    hw.role = ECUIO_DUMP_ROLE_HARDWARE;
    hw.value = text_bytes(ECUIO_SIM_HARDWARE_TEXT);
    ecuio_dump_file::ident sw;
    sw.did = 0xD221;
    sw.role = ECUIO_DUMP_ROLE_SOFTWARE;
    sw.value = text_bytes("an older software");
    r.idents = {hw, sw};
    r.vin.clear();
    return r;
}

std::string
copy_of(Bench& b,
        const std::function<void(ecuio_dump_file::record&)>& change = {},
        const Bytes& bytes = image_two_sectors())
{
    return session_flash::copy_of(b, bytes, change, sim_record());
}

conversation_test::Made
identified_restore(const char* idents = R"({"did": "D220", )"
                                        R"("role": "hardware"}, )"
                                        R"({"did": "D221", )"
                                        R"("role": "software"})")
{
    Flash f = restoring_flash();
    f.op_extra =
        std::string(R"(, "leave": "reset", "ident": [)") + idents + "]";
    return flash_made(f);
}

/* The session's identification of the car: a VIN, or 09 02's outcome */
void identified(Bench& b, const char* vin,
                uint8_t outcome = ECUIO_IDENTITY_REFUSED)
{
    const std::lock_guard<std::mutex> lock(b.s->support_mutex);
    ASSERT_GT(b.s->support_count, 0u);
    ecuio_channel_identity_t& id = b.s->identity[0];
    id = ecuio_channel_identity_t{};
    id.flags = ECUIO_IDENTITY_COMPLETE;
    id.items = 1;
    ecuio_identity_item_t& it = id.list[0];
    it.request[0] = 0x09;
    it.request[1] = 0x02;
    it.length = 2;
    if (vin == nullptr) {
        it.outcome = outcome;
        it.nrc = outcome == ECUIO_IDENTITY_REFUSED ? 0x12 : 0;
        return;
    }
    id.flags |= ECUIO_IDENTITY_VIN;
    it.outcome = ECUIO_IDENTITY_ANSWERED;
    std::snprintf(it.text, sizeof it.text, "%s", vin);
    it.text_length = static_cast<uint8_t>(std::strlen(it.text));
}

bool erased(const Bench& b)
{
    return count_routine(b, 0xFF00) != 0;
}

} // namespace

CASE_ROWS(only_what, Bench);

CASE_ROW(only_what, another_modules_copy_ends_before_the_floor, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    const Bytes before = b.region(kCode, 2 * kSector);
    const std::string copy = copy_of(b, [](ecuio_dump_file::record& r) {
        r.idents[0].value = text_bytes("HAVNESIM-HW-0002");
    });
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
    EXPECT_STREQ(v.words, "the module's hardware id D220 isn't the one its "
                          "copy holds: nothing was written");
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u);
    EXPECT_FALSE(erased(b));
    EXPECT_EQ(b.count(0x34), 0u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

TEST(SessionIdentityTest, AHardwareIdLeftUnreadEndsWhereACarMayBe)
{
    const char* idents = R"({"did": "D2FF", "role": "hardware"})";
    const auto unread = [](ecuio_dump_file::record& r) {
        r.idents[0].did = 0xD2FF;
    };
    {
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(identified_restore(idents)));
        const std::string copy = copy_of(b, unread);
        const CarLink car(b);
        ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
        EXPECT_STREQ(v.words, "the module didn't answer its hardware id D2FF, "
                              "so the image can't be matched to it where a "
                              "car may be: nothing was written");
        EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u);
        EXPECT_FALSE(erased(b));
    }
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore(idents)));
    ASSERT_EQ(restore(b, copy_of(b, unread)), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
}

CASE_ROW(only_what, no_hardware_id_in_common_goes_only_where_no_car_is, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    const std::string copy = copy_of(b, [](ecuio_dump_file::record& r) {
        r.idents[0].role = ECUIO_DUMP_ROLE_SOFTWARE;
    });
    {
        const CarLink car(b);
        EXPECT_EQ(restore(b, copy), ECUIO_ERR_NOT_IMPLEMENTED);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "the copy shares no hardware id with this plan, so it "
                     "can't be matched to the module: this Havne restores it "
                     "only on a bus no car is on");
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
        const std::string raw = raw_of(b, image_two_sectors());
        EXPECT_EQ(restore(b, raw, nullptr, kFlags | ECUIO_OPERATION_RAW_IMAGE),
                  ECUIO_ERR_NOT_IMPLEMENTED);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "a raw image holds no record to match the module by, so "
                     "this Havne restores one only on a bus no car is on");
    }
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
}

CASE_ROW(only_what, only_what_the_plan_calls_hardware_is_compared, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    const std::string copy = copy_of(b, [](ecuio_dump_file::record& r) {
        r.idents[1].role = ECUIO_DUMP_ROLE_HARDWARE;
    });
    const CarLink car(b);
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN)
        << "D221 is the plan's software id, whatever the record says: "
        << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u);
}

CASE_ROW(only_what, a_copy_from_another_car_is_refused_before_anything_is_sent,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    const std::string copy = copy_of(
        b, [](ecuio_dump_file::record& r) { r.vin = "ZZZFAKE11M0000001"; });
    const CarLink car(b);
    ASSERT_NO_FATAL_FAILURE(identified(b, kOtherCar));
    const size_t sent = b.sent.size();
    EXPECT_EQ(restore(b, copy), ECUIO_ERR_INVALID_ARGUMENT);
    const std::string words = ecuio_last_error_detail();
    EXPECT_EQ(words, "the copy " + copy +
                         " was read from another car: its VIN isn't this "
                         "car's");
    EXPECT_EQ(words.find(kOtherCar), std::string::npos);
    EXPECT_EQ(b.sent.size(), sent);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);

    ASSERT_NO_FATAL_FAILURE(identified(b, nullptr));
    EXPECT_EQ(restore(b, copy), ECUIO_ERR_NOT_IMPLEMENTED)
        << "a car that answers no VIN keeps no journal";
    EXPECT_NE(
        std::string(ecuio_last_error_detail()).find("the car answers no VIN"),
        std::string::npos);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

CASE_ROW(only_what,
         a_copys_vin_unread_in_this_session_goes_only_where_no_car_is, b)
{
    b.car = nullptr;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    const std::string copy = copy_of(
        b, [](ecuio_dump_file::record& r) { r.vin = "ZZZFAKE11M0000001"; });
    {
        const CarLink car(b);
        EXPECT_EQ(restore(b, copy), ECUIO_ERR_NOT_IMPLEMENTED);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "the car's VIN isn't read yet, so the copy can't be "
                     "matched to it: restore it once the car's identification "
                     "is in");
        ASSERT_NO_FATAL_FAILURE(
            identified(b, nullptr, ECUIO_IDENTITY_UNANSWERED));
        const size_t sent = b.sent.size();
        EXPECT_EQ(restore(b, copy), ECUIO_ERR_NOT_IMPLEMENTED)
            << "a 09 02 whose wait ran out leaves the VIN unread";
        EXPECT_EQ(b.sent.size(), sent);
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
    }
    EXPECT_EQ(restore(b, copy), ECUIO_ERR_NOT_IMPLEMENTED)
        << "no car's link, and a flash is kept against its car all the same";
    ASSERT_NO_FATAL_FAILURE(identified(b, kThisCar));
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u);
}

CASE_ROW(only_what, a_flashs_copy_of_another_module_ends_before_the_floor, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    const Bytes held = b.region(kCode, 2 * kSector);
    const std::string other = copy_of(
        b,
        [](ecuio_dump_file::record& r) {
            r.operation = "flash-code";
            r.idents[0].value = text_bytes("HAVNESIM-HW-0002");
        },
        held);
    ASSERT_EQ(start(b, other.c_str()), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
    EXPECT_STREQ(v.words, "the module's hardware id D220 isn't the one its "
                          "copy holds: nothing was written");
    EXPECT_FALSE(erased(b));

    const CarLink car(b);
    const std::string own = copy_of(
        b, [](ecuio_dump_file::record& r) { r.operation = "flash-code"; },
        held);
    ASSERT_EQ(start(b, own.c_str()), ECUIO_OK) << ecuio_last_error_detail();
    v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u);
    ASSERT_EQ(start(b), ECUIO_OK)
        << "a flash with no copy is never refused for its identity: "
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
}

CASE_ROW(only_what, a_flashs_copy_left_unchecked_says_so, b)
{
    Flash f = sim_flash();
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D2FF", "role": "hardware"}])";
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
    const std::string copy = copy_of(
        b,
        [](ecuio_dump_file::record& r) {
            r.operation = "flash-code";
            r.idents[0].did = 0xD2FF;
        },
        b.region(kCode, 2 * kSector));
    ASSERT_EQ(start(b, copy.c_str()), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_UNCHECKED)
        << "the copy's hardware id went unread";

    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_IDENT_UNCHECKED, 0u)
        << "no copy, nothing to check";
}

CASE_ROW(only_what, a_restore_unmatched_when_it_began_is_recovered_on_a_car, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    const std::string copy = copy_of(b);
    const CarLink car(b);
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    std::string text = journal_file(b);
    const std::string mark = ",\n  \"identity\": \"match\"";
    const size_t at = text.find(mark);
    ASSERT_NE(at, std::string::npos) << text;
    text.erase(at, mark.size());
    put_journal(b, text);
    ASSERT_EQ(restore(b, copy, nullptr, kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_UNCHECKED)
        << "written where a car may be, and said so";
}

CASE_ROW(only_what, a_recovery_holds_a_copy_picked_to_the_journals_hardware_id,
         b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    ASSERT_EQ(restore(b, copy_of(b)), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    Bytes bytes = image_two_sectors();
    bytes[7] ^= 0x01;
    const uint32_t flags = kFlags | ECUIO_OPERATION_RECOVER;
    const std::string theirs = copy_of(
        b, [](ecuio_dump_file::record& r) { r.idents[0].value[0] ^= 0x01; },
        bytes);
    EXPECT_EQ(restore(b, theirs, nullptr, flags), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + theirs +
                  " was read from a module with another hardware id: it "
                  "isn't this module's");
    bytes[9] ^= 0x01;
    const CarLink car(b);
    ASSERT_EQ(restore(b, copy_of(b, {}, bytes), nullptr, flags), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_TRUE(b.s->operation->recover_matched)
        << "held to the hardware id the journal read from the module";
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), bytes);
}

CASE_ROW(only_what,
         a_recovery_with_another_cars_copy_and_no_vin_read_is_refused, b)
{
    b.car = kOtherCar;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    ASSERT_EQ(restore(b, copy_of(b)), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ASSERT_NO_FATAL_FAILURE(identified(b, nullptr, ECUIO_IDENTITY_UNANSWERED));
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    Bytes bytes = image_two_sectors();
    bytes[9] ^= 0x01;
    const std::string theirs = copy_of(
        b, [](ecuio_dump_file::record& r) { r.vin = kOtherCar; }, bytes);
    const uint32_t flags = kFlags | ECUIO_OPERATION_RECOVER;
    const CarLink car(b);
    const size_t sent = b.sent.size();
    EXPECT_EQ(restore(b, theirs, nullptr, flags), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the car's VIN isn't read yet, so the copy " + theirs +
                  " can't be matched to it: recover with the file the flash "
                  "used, or once the car's identification is in");
    EXPECT_EQ(b.sent.size(), sent);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    ASSERT_NO_FATAL_FAILURE(identified(b, kOtherCar));
    ASSERT_EQ(restore(b, theirs, nullptr, flags), ECUIO_OK)
        << "its VIN is the car's once the car's is read: "
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(only_what, a_recovery_with_a_raw_file_on_a_car_carries_unchecked, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    ASSERT_EQ(restore(b, copy_of(b)), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    Bytes bytes = image_two_sectors();
    bytes[9] ^= 0x01;
    const CarLink car(b);
    ASSERT_EQ(
        restore(b, raw_of(b, bytes), nullptr,
                kFlags | ECUIO_OPERATION_RAW_IMAGE | ECUIO_OPERATION_RECOVER),
        ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
}

CASE_ROW(only_what, a_copy_from_this_car_is_matched, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    const std::string copy =
        copy_of(b, [](ecuio_dump_file::record& r) { r.vin = kThisCar; });
    const CarLink car(b);
    ASSERT_NO_FATAL_FAILURE(identified(b, kThisCar));
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u);
}

CASE_ROW(only_what, a_flashs_copy_from_another_car_is_refused_unsent, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    const std::string copy = copy_of(
        b,
        [](ecuio_dump_file::record& r) {
            r.operation = "flash-code";
            r.vin = kThisCar;
        },
        b.region(kCode, 2 * kSector));
    const CarLink car(b);
    ASSERT_NO_FATAL_FAILURE(identified(b, kOtherCar));
    const size_t sent = b.sent.size();
    EXPECT_EQ(start(b, copy.c_str()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + copy +
                  " was read from another car: its VIN isn't this car's");
    EXPECT_EQ(b.sent.size(), sent);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

TEST(SessionIdentityTest, OnlyWhatThePlanCallsHardwareIsCompared)
{
    CASE_ROWS_RUN(only_what);
}
