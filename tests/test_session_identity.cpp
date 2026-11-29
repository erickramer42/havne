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

std::string copy_of(Bench& b,
                    const std::function<void(ecuio_dump_file::record&)>& change,
                    const Bytes& bytes = image_two_sectors())
{
    ecuio_dump_file::record r = sim_record();
    ecuio_dump_file::range code;
    code.name = "code";
    code.step = ECUIO_DUMP_STEP_UPLOAD;
    code.session = ECUIO_DUMP_SESSION_PROGRAMMING;
    code.address = kCode;
    code.bytes = 2 * kSector;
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

std::string copy_of(Bench& b)
{
    return copy_of(b, {});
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

ecuio_status_t restore(Bench& b, const std::string& image,
                       uint32_t flags = kFlags)
{
    const ecuio_operation_request_t q = request(flags);
    return ecuio_session_operation_restore(b.s, &q, b.folder.str().c_str(),
                                           image.c_str(), nullptr);
}

/* A bus a car may be on: consent applied, the test door shut */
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

TEST(SessionIdentityTest, ACopyMatchedToTheModuleRestoresWhereACarMayBe)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    const std::string copy = copy_of(b);
    std::string at_erase;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (at_erase.empty() && q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF &&
            q[3] == 0x00) {
            at_erase = journal_file(b);
        }
        return false;
    };
    const CarLink car(b);
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(v.checks & (ECUIO_OPERATION_CHECK_IDENT_MATCHED |
                          ECUIO_OPERATION_CHECK_IDENT_UNCHECKED),
              ECUIO_OPERATION_CHECK_IDENT_MATCHED)
        << "a software id another flash changed is never compared";
    EXPECT_NE(at_erase.find("\"identity\": \"match\""), std::string::npos)
        << at_erase;
}

TEST(SessionIdentityTest, AnotherModulesCopyEndsBeforeTheFloor)
{
    Bench b;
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
    EXPECT_EQ(v.checks & (ECUIO_OPERATION_CHECK_IDENT_MATCHED |
                          ECUIO_OPERATION_CHECK_IDENT_UNCHECKED),
              ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
}

TEST(SessionIdentityTest, ACopyWithNoHardwareIdInCommonGoesOnlyWhereNoCarIs)
{
    Bench b;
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
        const std::string raw = b.folder.str() + "/image.bin";
        const Bytes image = image_two_sectors();
        std::ofstream(raw, std::ios::binary)
            .write(reinterpret_cast<const char*>(image.data()),
                   static_cast<std::streamsize>(image.size()));
        EXPECT_EQ(restore(b, raw, kFlags | ECUIO_OPERATION_RAW_IMAGE),
                  ECUIO_ERR_NOT_IMPLEMENTED);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "a raw image holds no record to match the module by, so "
                     "this Havne restores one only on a bus no car is on");
    }
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(v.checks & (ECUIO_OPERATION_CHECK_IDENT_MATCHED |
                          ECUIO_OPERATION_CHECK_IDENT_UNCHECKED),
              ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
}

TEST(SessionIdentityTest, OnlyWhatThePlanCallsHardwareIsCompared)
{
    Bench b;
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

TEST(SessionIdentityTest, ACopyFromAnotherCarIsRefusedBeforeAnythingIsSent)
{
    Bench b;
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
    ASSERT_EQ(restore(b, copy), ECUIO_OK)
        << "a car that answers no VIN: " << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u);
}

TEST(SessionIdentityTest, ACopysVinUnreadInThisSessionGoesOnlyWhereNoCarIs)
{
    Bench b;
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
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(v.checks & (ECUIO_OPERATION_CHECK_IDENT_MATCHED |
                          ECUIO_OPERATION_CHECK_IDENT_UNCHECKED),
              ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
}

TEST(SessionIdentityTest, AFlashsCopyOfAnotherModuleEndsBeforeTheFloor)
{
    Bench b;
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

TEST(SessionIdentityTest, AFlashsCopyLeftUncheckedSaysSo)
{
    Flash f = sim_flash();
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D2FF", "role": "hardware"}])";
    Bench b;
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
    EXPECT_EQ(v.checks & (ECUIO_OPERATION_CHECK_IDENT_MATCHED |
                          ECUIO_OPERATION_CHECK_IDENT_UNCHECKED),
              ECUIO_OPERATION_CHECK_IDENT_UNCHECKED)
        << "the copy's hardware id went unread";

    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_IDENT_UNCHECKED, 0u)
        << "no copy, nothing to check";
}

TEST(SessionIdentityTest, ARestoreIsRecoveredWhereACarMayBeOnlyIfItWasMatched)
{
    Bench b;
    ecuio_sim_flash_faults silent;
    silent.silent = true;
    arm(b, silent);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore()));
    const std::string copy = copy_of(b);
    const CarLink car(b);
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    const std::string matched = journal_file(b);
    const std::string mark = ",\n  \"identity\": \"match\"";
    const size_t at = matched.find(mark);
    ASSERT_NE(at, std::string::npos) << matched;
    std::string unmatched = matched;
    unmatched.erase(at, mark.size());
    const std::string path =
        ecuio_operation::journal_path(b.folder.str(), 0x7E8);
    std::ofstream(path, std::ios::binary) << unmatched;
    EXPECT_EQ(restore(b, copy, kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the image wasn't matched to the module when it began, so "
                 "this Havne recovers it only on a bus no car is on");
    std::ofstream(path, std::ios::binary) << matched;
    ASSERT_EQ(restore(b, copy, kFlags | ECUIO_OPERATION_RECOVER), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u)
        << "the plan names no boot id, so this run read none";
}

TEST(SessionIdentityTest,
     AnUncheckedRestoreJournalsNoMatchAndRecoversOnlyWhereNoCarIs)
{
    const char* idents = R"({"did": "D2FF", "role": "hardware"})";
    Bench b;
    ecuio_sim_flash_faults silent;
    silent.silent = true;
    arm(b, silent);
    ASSERT_NO_FATAL_FAILURE(b.start(identified_restore(idents)));
    const std::string copy = copy_of(
        b, [](ecuio_dump_file::record& r) { r.idents[0].did = 0xD2FF; });
    ASSERT_EQ(restore(b, copy), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    EXPECT_EQ(journal_file(b).find("\"identity\""), std::string::npos)
        << journal_file(b);
    const CarLink car(b);
    EXPECT_EQ(restore(b, copy, kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the image wasn't matched to the module when it began, so "
                 "this Havne recovers it only on a bus no car is on");
}

TEST(SessionIdentityTest, ACopyFromThisCarIsMatched)
{
    Bench b;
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

TEST(SessionIdentityTest,
     AFlashsCopyFromAnotherCarIsRefusedBeforeAnythingIsSent)
{
    Bench b;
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
