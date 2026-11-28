#include "dump_file_support.h"
#include "session_flash_support.h"

#include "../core/src/consent_gate.h"
#include "../core/src/operation_checks.h"
#include "../core/src/operation_identity.h"
#include "../core/src/operation_journal.h"
#include "../core/src/sha256.h"

#include <ecuio/internal.h>

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <functional>
#include <string>
#include <vector>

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

void put_journal(const Bench& b, const ecuio_operation::journal_record& j)
{
    std::ofstream(ecuio_operation::journal_path(b.folder.str(), 0x7E8),
                  std::ios::binary)
        << ecuio_operation::journal_text(j.head, j.mark);
}

std::vector<std::string> hashes_of(const Bytes& bytes)
{
    return {ecuio_sha256::hex_of(bytes.data(), bytes.size())};
}

size_t image_held(const Bench& b)
{
    return b.s->operation->src.bytes.capacity();
}

uint32_t recovery_flags_of(const Bench& b)
{
    ecuio_module_recovery_t r{};
    r.struct_size = sizeof r;
    EXPECT_EQ(ecuio_session_get_module_recovery(b.s, 0, &r), ECUIO_OK);
    return r.flags;
}

/* Stopped past the floor with sector 0 marked written; still silent */
std::string stopped_with_copy(Bench& b, const Flash& f, Bytes* before)
{
    ecuio_sim_flash_faults silent;
    silent.silent = true;
    arm(b, silent);
    b.start(flash_made(f));
    *before = b.region(kCode, 2 * kSector);
    (*before)[0] ^= 0x01;
    const std::string pinned = copy_of(b, *before);
    EXPECT_EQ(start(b, pinned.c_str()), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u);
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_operation::journal_record j = journal_record_of(b);
    j.mark.written = 1;
    j.mark.erased = 2;
    put_journal(b, j);
    return pinned;
}

void speak(Bench& b)
{
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
}

struct HostPower {
    static inline std::atomic<int> percent{-1};
    explicit HostPower(int p)
    {
        percent = p;
        ecuio_test_set_host_power(&read);
    }
    ~HostPower() { ecuio_test_set_host_power(nullptr); }
    HostPower(const HostPower&) = delete;
    HostPower& operator=(const HostPower&) = delete;
    static int read(int* out)
    {
        *out = percent;
        return 0;
    }
};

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
    EXPECT_EQ(image_held(b), 0u) << "the run's end lets the image go";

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
    EXPECT_EQ(image_held(b), 0u) << "a refused start lets the image go";

    const size_t before = b.sent.size();
    ASSERT_EQ(restore(b, copy, now.c_str()), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 1u);
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(b.count(0x34, before), 1u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), original);

    ASSERT_EQ(restore(b, now), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_NE(image_held(b), 0u);
    ecuio_session_close(b.s);
    EXPECT_EQ(image_held(b), 0u) << "a close lets the image go";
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
    EXPECT_EQ(recovery_flags_of(b), ECUIO_RECOVERY_RESTORE);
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
    Flash f = restoring_flash();
    f.flash_extra += R"(, "overwrite_safe": true)";
    Bytes before;
    const std::string pinned = stopped_with_copy(b, f, &before);
    ASSERT_FALSE(HasFailure());
    speak(b);
    EXPECT_EQ(recovery_flags_of(b), ECUIO_RECOVERY_COPY_PINNED);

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
    const ecuio_operation::journal_record j = journal_record_of(b);
    EXPECT_EQ(j.head.images, hashes_of(before)) << "the restore's from now on";
    EXPECT_EQ(j.mark.written, 0u);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
    EXPECT_NE(
        journal_text_of(b).find("\"restore\": {\"copy\": \"" + pinned + "\"}"),
        std::string::npos);
}

TEST(SessionRestoreTest, ARecoveryByThePinnedCopyStoppedIsRecoveredByItAgain)
{
    Bench b;
    Flash f = restoring_flash();
    f.flash_extra += R"(, "overwrite_safe": true)";
    Bytes before;
    const std::string pinned = stopped_with_copy(b, f, &before);
    ASSERT_FALSE(HasFailure());
    b.node.s.flash.dead = false;
    b.node.s.flash.blocks = 0;
    const uint32_t flags = kFlags | ECUIO_OPERATION_RECOVER;
    ASSERT_EQ(restore(b, pinned, nullptr, flags), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_EQ(recovery_flags_of(b), ECUIO_RECOVERY_RESTORE);

    speak(b);
    ASSERT_EQ(restore(b, pinned, nullptr, flags), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
}

TEST(SessionRestoreTest, APlainFlashIsRecoveredByTheCopyItPinned)
{
    Bench b;
    Bytes before;
    const std::string pinned = stopped_with_copy(b, sim_flash(), &before);
    ASSERT_FALSE(HasFailure());
    speak(b);
    const uint32_t flags = kFlags | ECUIO_OPERATION_RECOVER;
    const ecuio_operation::journal_record j = journal_record_of(b);

    ecuio_operation::journal_record restoring = j;
    restoring.head.restore = pinned;
    restoring.head.images = hashes_of(before);
    put_journal(b, restoring);
    EXPECT_EQ(restore(b, pinned, nullptr, flags), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan writes no copy back: its plugin declares no "
                 "\"restore\"");

    ecuio_operation::journal_record other = j;
    other.head.copy =
        copy_of(b, Bytes(before.begin(), before.begin() + kSector));
    put_journal(b, other);
    EXPECT_EQ(restore(b, other.head.copy, nullptr, flags),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail())
                  .find("'s ranges aren't this flash's images"),
              std::string::npos)
        << ecuio_last_error_detail();

    put_journal(b, j);
    ASSERT_EQ(restore(b, pinned, nullptr, flags), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), before);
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
