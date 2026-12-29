#include "../case_rows.h"
#include "session_flash_support.h"

#include "../../../core/src/folder_files.h"
#include "../../../core/src/operation/operation_journal.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

void fail_new_on_this_thread(unsigned long n);

using namespace session_operation;
using namespace session_flash;

constexpr char kCarA[] = "ZZZFAKE11M0000001";
constexpr char kCarB[] = "ZZZFAKE11M0000002";
constexpr char kUnplaced[] =
    "no module answered the car's VIN, so its flash journal can't be told "
    "from another car's: pick it among the module's candidates and confirm "
    "it is this car's";
constexpr uint32_t kPick =
    ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RECOVER_CANDIDATE;
constexpr char kPickSilent[] =
    "the bootloader answered none of the journal's pinned ids: compare the "
    "journal with the module's label and confirm this is its car";
constexpr char kPickDiffers[] =
    "the bootloader's id D220 isn't the journal's: the journal is another "
    "module's; pick its own journal, else the bench package is left";

static Flash pinned_flash()
{
    Flash f = sim_flash();
    bound(f);
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D220", "role": "hardware", "boot": true}])";
    return f;
}

static ecuio_sim_flash_faults boot_answers()
{
    ecuio_sim_flash_faults faults;
    faults.bootid = true;
    return faults;
}

static ecuio_status_t pick(Bench& b, uint32_t index, uint32_t flags = kPick)
{
    ecuio_operation_request_t q = request(kFlags | flags);
    q.candidate = index;
    return ecuio_session_operation_start_from(b.s, &q, b.folder.str().c_str(),
                                              nullptr);
}

static ecuio_status_t candidate(const Bench& b, uint32_t index,
                                ecuio_recovery_candidate_t* out)
{
    *out = ecuio_recovery_candidate_t{};
    out->struct_size = sizeof *out;
    return ecuio_session_get_recovery_candidate(b.s, 0, index, out);
}

static void bricked(Bench& b, const ecuio_operation::journal_record& j,
                    const ecuio_sim_flash_faults& faults = boot_answers(),
                    const Flash& f = pinned_flash())
{
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0, faults, f));
    ASSERT_NO_FATAL_FAILURE(identified(b, nullptr, ECUIO_IDENTITY_UNANSWERED));
}

static bool erased_after(const Bench& b, size_t from)
{
    return std::any_of(
        b.sent.begin() + static_cast<std::ptrdiff_t>(from), b.sent.end(),
        [](const Bytes& q) { return !q.empty() && q[0] == 0x31; });
}

CASE_ROWS(unplaced, case_rows::None);

CASE_ROW(unplaced,
         the_unread_vins_journal_unreadable_or_claimed_refuses_a_flash,
         no_fixture)
{
    {
        Bench b;
        b.journals = true;
        put_journal(b, R"({"havne_journal": 1, "state": "writing"})");
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "the flash journal 000007E8.havnejournal isn't one this "
                     "Havne reads: the module may be mid-flash");
        EXPECT_EQ(count_routine(b, 0xFF00), 0u);
        EXPECT_EQ(journal_file(b, kCarA), "") << "no fresh flash beside it";
    }
    const ecuio_operation::journal_record unnamed = record_after(silent());
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, unnamed, 0));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    ecuio_files::file_lock other;
    std::string why;
    ASSERT_EQ(
        ecuio_files::lock_file(
            ecuio_operation::journal_path(b.folder.str(), 0x7E8) + ".lock", 0,
            &other, &why),
        ecuio_files::lock_got::locked)
        << why;
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "another session is flashing or recovering this module from "
                 "this folder");
    EXPECT_EQ(journal_file(b, kCarA), "") << "no fresh flash beside it";
}

CASE_ROW(unplaced, a_bricked_engine_ecu_recovers_its_own_journal_once_picked,
         no_fixture)
{
    ecuio_operation::journal_record j =
        record_after(silent(), pinned_flash(), kCarA);
    j.head.part = "PART-7";
    j.head.hardware = "HW-9";
    j.head.ecu_name = "Engine";
    Bench b;
    ASSERT_NO_FATAL_FAILURE(bricked(b, j));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NONE)
        << "no VIN places the journal";
    const CarLink car(b);
    EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT) << "never automatic";
    EXPECT_STREQ(ecuio_last_error_detail(), kUnplaced);

    ecuio_recovery_candidate_t c;
    ASSERT_EQ(candidate(b, 0, &c), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_STREQ(c.vin, kCarA);
    EXPECT_EQ(c.pins, 1u);
    EXPECT_EQ(c.struct_size, sizeof c);
    EXPECT_STREQ(c.part, "PART-7") << "the label's numbers are shown to compare";
    EXPECT_STREQ(c.hardware, "HW-9");
    EXPECT_STREQ(c.ecu_name, "Engine");
    EXPECT_EQ(c.utc, j.head.utc);
    EXPECT_EQ(c.recovery.state, ECUIO_RECOVERY_NEEDED);
    ecuio_journal_entry_t listed{};
    listed.struct_size = sizeof listed;
    ASSERT_EQ(ecuio_journal_get(b.folder.str().c_str(), 0, &listed), ECUIO_OK);
    EXPECT_STREQ(c.journal, listed.name) << "the list's ref is the candidate's";
    EXPECT_EQ(std::memcmp(c.fingerprint, listed.fingerprint, 32), 0);
    EXPECT_NE(c.fingerprint[0] | c.fingerprint[31], 0);

    constexpr auto kOld =
        static_cast<uint32_t>(offsetof(ecuio_recovery_candidate_t, part));
    ecuio_recovery_candidate_t o;
    const auto* at = reinterpret_cast<const unsigned char*>(&o);
    const auto all = [at](size_t from, size_t to, unsigned char x) {
        return std::all_of(at + from, at + to,
                           [x](unsigned char y) { return y == x; });
    };
    std::memset(&o, 0xA5, sizeof o);
    o.struct_size = kOld - 1;
    EXPECT_EQ(ecuio_session_get_recovery_candidate(b.s, 0, 0, &o),
              ECUIO_ERR_INVALID_ARGUMENT);
    o.struct_size = kOld;
    ASSERT_EQ(ecuio_session_get_recovery_candidate(b.s, 0, 0, &o), ECUIO_OK)
        << "a caller built before part gets the fields before it";
    EXPECT_EQ(o.struct_size, kOld);
    EXPECT_STREQ(o.vin, kCarA);
    EXPECT_STREQ(o.journal, listed.name);
    EXPECT_TRUE(all(kOld, sizeof o, 0xA5)) << "nothing written past its size";
    ecuio_status_t st = ECUIO_ERR_OUT_OF_MEMORY;
    unsigned long refused = 0;
    for (unsigned long n = 1; n < 200 && st != ECUIO_OK; ++n) {
        std::memset(&o, 0xA5, sizeof o);
        o.struct_size = kOld;
        fail_new_on_this_thread(n);
        st = ecuio_session_get_recovery_candidate(b.s, 0, 0, &o);
        fail_new_on_this_thread(0);
        if (st == ECUIO_OK) {
            break;
        }
        ASSERT_EQ(st, ECUIO_ERR_OUT_OF_MEMORY) << n;
        ++refused;
        EXPECT_EQ(o.struct_size, kOld) << n;
        EXPECT_TRUE(all(sizeof o.struct_size, kOld, 0)) << n << ": cleared";
        EXPECT_TRUE(all(kOld, sizeof o, 0xA5)) << n << ": past its size";
    }
    EXPECT_EQ(st, ECUIO_OK);
    EXPECT_GT(refused, 0u) << "the journal's name allocates";

    EXPECT_EQ(candidate(b, 1, &c), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), "the module has no candidate 1");
    EXPECT_EQ(pick(b, 1), ECUIO_ERR_INVALID_ARGUMENT);

    Bytes changed = image_two_sectors();
    changed[0] ^= 0x01;
    const std::string other = raw_of(b, changed, "other.bin");
    EXPECT_EQ(flash_file(b, other, sha_of(changed), kFlags | kPick),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a journal the car's VIN can't place is recovered only with "
                 "its own image or the restore file it names");

    ASSERT_EQ(pick(b, 0), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u);
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"done\""),
              std::string::npos);
}

CASE_ROW(unplaced, a_picked_journal_the_bootloader_doesnt_match_is_refused,
         no_fixture)
{
    const ecuio_operation::journal_record j =
        record_after(silent(), pinned_flash(), kCarA);
    ecuio_operation::journal_record other = j;
    ASSERT_EQ(other.mark.ident_count, 1u);
    other.mark.idents[0].value[0] ^= 0x01;
    const struct {
        const ecuio_operation::journal_record& journal;
        ecuio_sim_flash_faults faults;
        uint32_t flags;
        const char* words;
    } rows[] = {
        {other, boot_answers(), kPick, kPickDiffers},
        {other, boot_answers(), kPick | ECUIO_OPERATION_SAME_CAR, kPickDiffers},
        {j, ecuio_sim_flash_faults{}, kPick, kPickSilent},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.flags);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(bricked(b, row.journal, row.faults));
        const CarLink car(b);
        const size_t from = b.sent.size();
        ASSERT_EQ(pick(b, 0, row.flags), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
        EXPECT_STREQ(v.words, row.words);
        EXPECT_FALSE(erased_after(b, from)) << "nothing erased";
        EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"writing\""),
                  std::string::npos)
            << "the journal kept for its own car";
    }

    Bench b;
    ASSERT_NO_FATAL_FAILURE(bricked(b, j, ecuio_sim_flash_faults{}));
    const CarLink car(b);
    ASSERT_EQ(pick(b, 0, kPick | ECUIO_OPERATION_SAME_CAR), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED)
        << "a silent bootloader goes on the person's word (E3c): " << v.words;
    EXPECT_EQ(count_routine(b, 0xFF00), 2u) << "every sector";
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
}

CASE_ROW(unplaced, an_unpinned_candidate_recovers_on_the_persons_word,
         no_fixture)
{
    const ecuio_operation::journal_record unpinned =
        record_after(silent(), sim_flash(), kCarA);
    Bench b;
    ASSERT_NO_FATAL_FAILURE(bricked(b, unpinned, boot_answers(), sim_flash()));
    ecuio_recovery_candidate_t c;
    ASSERT_EQ(candidate(b, 0, &c), ECUIO_OK);
    EXPECT_EQ(c.pins, 0u);
    const CarLink car(b);
    const size_t from = b.sent.size();
    EXPECT_EQ(pick(b, 0), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the journal holds none of the ids the plan says the "
                 "bootloader answers: compare its car, part and hardware "
                 "numbers with the module's label and confirm this is its "
                 "car; nothing was sent");
    EXPECT_EQ(b.sent.size(), from) << "a refusal sends nothing";

    Bytes changed = image_two_sectors();
    changed[0] ^= 0x01;
    const std::string other = raw_of(b, changed, "other.bin");
    EXPECT_EQ(flash_file(b, other, sha_of(changed),
                         kFlags | kPick | ECUIO_OPERATION_SAME_CAR),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a journal the car's VIN can't place is recovered only with "
                 "its own image or the restore file it names");
    EXPECT_FALSE(erased_after(b, from)) << "the word takes no other image";

    ASSERT_EQ(pick(b, 0, kPick | ECUIO_OPERATION_SAME_CAR), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(count_routine(b, 0xFF00), 2u) << "every sector, from the first";
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"done\""),
              std::string::npos);
}

CASE_ROW(unplaced, a_candidates_file_is_the_one_its_recovery_writes,
         no_fixture)
{
    const ecuio_operation::journal_record flashed =
        record_after(silent(), sim_flash(), kCarA);
    const std::string sha(64, 'a');
    const struct {
        std::string restore;
        bool raw;
        const char* path;
        std::string file;
    } rows[] = {
        {"", false, "own-backup.bin", ""},
        {"copy.havnecopy", false, "own-backup.bin", "copy.havnecopy"},
        {sha, true, "flashed.bin", "flashed.bin"},
        {sha, true, "", sha},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.restore + "|" + row.path);
        Bench b;
        ecuio_operation::journal_record j = flashed;
        j.head.own_restore = true;
        j.head.own = sha;
        j.head.restore = row.restore;
        j.head.raw = row.raw;
        j.head.path = *row.path == '\0' ? std::string()
                                        : b.folder.str() + "/" + row.path;
        ASSERT_NO_FATAL_FAILURE(bricked(b, j, boot_answers(), sim_flash()));
        ecuio_recovery_candidate_t c;
        ASSERT_EQ(candidate(b, 0, &c), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(std::string(c.file), row.file)
            << "the file the recovery writes, never the own restore's";
    }
}

CASE_ROW(unplaced, a_plan_not_overwrite_safe_asks_the_car_as_a_safe_one,
         no_fixture)
{
    const ecuio_operation::journal_record pinned =
        record_after(silent(), pinned_flash());
    const ecuio_operation::journal_record unpinned = record_after(silent());
    const struct {
        const ecuio_operation::journal_record& journal;
        Flash f;
        uint32_t flags;
        ecuio_status_t started;
        uint32_t end;
        const char* words;
    } rows[] = {
        {pinned, pinned_flash(), 0u, ECUIO_OK,
         ECUIO_OPERATION_END_IDENTITY_UNMATCHED,
         "the bootloader answered none of the journal's pinned ids, and the "
         "flash began with the car's VIN unread: confirm this is its car"},
        {unpinned, sim_flash(), 0u, ECUIO_ERR_INVALID_ARGUMENT, 0u,
         "the flash began with the car's VIN unread, and the journal holds no "
         "id the bootloader answers: recovering by its ids assumes this is "
         "the car it began on, so confirm that, else the bench package is "
         "left; nothing was sent"},
        {pinned, pinned_flash(), ECUIO_OPERATION_SAME_CAR, ECUIO_OK,
         ECUIO_OPERATION_END_RECOVERED, nullptr},
        {unpinned, sim_flash(), ECUIO_OPERATION_SAME_CAR, ECUIO_OK,
         ECUIO_OPERATION_END_RECOVERED, nullptr},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.words != nullptr ? row.words : "confirmed");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            reconnect(b, row.journal, 1, ecuio_sim_flash_faults{}, row.f));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        EXPECT_NE(recovery_of(b).flags & ECUIO_RECOVERY_SAME_CAR, 0u);
        const CarLink car(b);
        const size_t from = b.sent.size();
        ASSERT_EQ(recover(b, nullptr, row.flags), row.started)
            << ecuio_last_error_detail();
        if (row.started != ECUIO_OK) {
            EXPECT_STREQ(ecuio_last_error_detail(), row.words);
            EXPECT_EQ(b.sent.size(), from) << "nothing sent";
            continue;
        }
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, row.end) << v.words;
        if (row.words != nullptr) {
            EXPECT_STREQ(v.words, row.words);
            EXPECT_FALSE(erased_after(b, from)) << "nothing erased";
        } else {
            EXPECT_EQ(count_routine(b, 0xFF00), 2u) << "every sector";
        }
    }
}

CASE_ROW(unplaced, another_cars_journal_is_never_recovered_on_a_read_vin,
         no_fixture)
{
    const ecuio_operation::journal_record j =
        record_after(silent(), pinned_flash(), kCarA);
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0, boot_answers(), pinned_flash()));
    const CarLink car(b);
    EXPECT_EQ(recover(b), ECUIO_ERR_TOO_SOON) << "identification not begun";
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarB));
    EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_recovery_candidate_t c;
    EXPECT_EQ(candidate(b, 0, &c), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the car's VIN is read: its own journal is the one shown");
    EXPECT_EQ(pick(b, 0), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the car's VIN is read, so its own journal is the one "
                 "recovered, not a candidate");
    EXPECT_EQ(pick(b, 0, ECUIO_OPERATION_RECOVER_CANDIDATE),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a candidate journal is picked only for a recovery");
    EXPECT_EQ(pick(b, 1, ECUIO_OPERATION_RECOVER), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the request names a candidate with no pick");
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"writing\""),
              std::string::npos);
}

CASE_ROW(unplaced, a_vin_another_module_answers_places_the_journal, no_fixture)
{
    const ecuio_operation::journal_record j =
        record_after(silent(), pinned_flash(), kCarA);
    Bench b;
    ASSERT_NO_FATAL_FAILURE(bricked(b, j));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA, ECUIO_IDENTITY_REFUSED, 1));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED)
        << "the engine's journal, by the VIN a module beside it reads";
    const CarLink car(b);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(unplaced, the_journal_holds_the_modules_identification, no_fixture)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(pinned_flash())));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    {
        const std::lock_guard<std::mutex> lock(b.s->support_mutex);
        ecuio_channel_identity_t& id = b.s->identity[0];
        const uint8_t dids[][3] = {{0x22, 0xF1, 0x87}, {0x22, 0xF1, 0x91}};
        const char* const texts[] = {"PART-1", "HW-2"};
        for (uint32_t k = 0; k < 2; ++k) {
            ecuio_identity_item_t& it = id.list[id.items++];
            std::copy_n(dids[k], 3, it.request);
            it.length = 3;
            it.outcome = ECUIO_IDENTITY_ANSWERED;
            std::snprintf(it.text, sizeof it.text, "%s", texts[k]);
            it.text_length = static_cast<uint8_t>(std::strlen(it.text));
        }
    }
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(
        ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why,
                                      ecuio_operation::journal_key(kCarA)),
        ecuio_operation::journal_found::unfinished)
        << why;
    EXPECT_EQ(j.head.vin, kCarA);
    EXPECT_EQ(j.head.part, "PART-1");
    EXPECT_EQ(j.head.hardware, "HW-2");
    EXPECT_EQ(j.head.ecu_name, "");
    ASSERT_EQ(j.mark.ident_count, 1u) << "the boot id, read before the floor";
    EXPECT_EQ(j.head.images.size(), 1u);
}

CASE_ROW(unplaced, a_flash_over_the_unread_vins_journal_leaves_it_to_recover,
         no_fixture)
{
    const ecuio_operation::journal_record unnamed = record_after(silent());
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, unnamed, 1, silent()));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    const CarLink car(b);
    const size_t before = b.sent.size();
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED)
        << "a bootloader answering no id doesn't bind a flash by the journal";
    EXPECT_EQ(b.count(0x31, before), 0u) << "nothing erased";
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT)
        << "one confirm rule for every plan: the journal pins no id";
    ASSERT_EQ(recover(b, nullptr, ECUIO_OPERATION_SAME_CAR), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED)
        << "the flash held the unread VIN's report, which the recovery lifts";
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED)
        << "the car's own flash reports nothing, so the recovery still shows";
}

CASE_ROW(unplaced, a_vin_read_after_the_flash_places_its_journal, no_fixture)
{
    for (const bool stopped : {true, false}) {
        SCOPED_TRACE(stopped ? "held" : "written");
        Bench b;
        arm(b, stopped ? silent() : ecuio_sim_flash_faults{});
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        (void)b.until_ended(20000);
        EXPECT_NE(journal_file(b), "");
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
        EXPECT_EQ(journal_file(b), "") << "nothing left under the unread VIN";
        ecuio_operation::journal_record j;
        ASSERT_TRUE(ecuio_operation::journal_read_any(
            journal_file(b, kCarA), 0x7E8, ecuio_operation::journal_key(kCarA),
            &j));
        EXPECT_EQ(j.head.vin, kCarA);
        EXPECT_EQ(j.mark.state, stopped
                                    ? ecuio_operation::journal_state::writing
                                    : ecuio_operation::journal_state::done);
    }
}

CASE_ROW(unplaced, a_later_recovery_stopped_before_its_floor_still_places_it,
         no_fixture)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(pinned_flash())));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
              ecuio_operation::journal_found::unfinished)
        << why;
    ASSERT_EQ(j.mark.ident_count, 1u);
    j.mark.idents[0].value[0] ^= 0x01;
    put_journal(b, j.head, j.mark);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    const CarLink car(b);
    const size_t from = b.sent.size();
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
    EXPECT_FALSE(erased_after(b, from));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    EXPECT_EQ(journal_file(b), "");
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"writing\""),
              std::string::npos);
}

CASE_ROW(unplaced, the_sessions_own_journal_goes_on_after_a_stopped_recovery,
         no_fixture)
{
    Flash f = pinned_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
              ecuio_operation::journal_found::unfinished)
        << why;
    j.mark.written = 1;
    j.mark.erased = 2;
    const ecuio_operation::journal_mark held = j.mark;
    const uint32_t ran = j.head.recoveries;
    j.mark.idents[0].value[0] ^= 0x01;
    put_journal(b, j.head, j.mark);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    const CarLink car(b);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
    ASSERT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
              ecuio_operation::journal_found::unfinished)
        << why;
    ASSERT_GT(j.head.recoveries, ran) << "the stopped recovery counted";
    put_journal(b, j.head, held);
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 1u)
        << "this session ran it past its floor, a recovery count ago";
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_CHECK_FAILED)
        << "its written sector was never sent, and the check reads it";
}

CASE_ROW(unplaced, a_journal_this_session_never_wrote_stays_unplaced,
         no_fixture)
{
    const ecuio_operation::journal_record unnamed =
        record_after(silent(), pinned_flash());
    ecuio_operation::journal_record other = unnamed;
    ASSERT_EQ(other.mark.ident_count, 1u);
    other.mark.idents[0].value[0] ^= 0x01;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(
        reconnect(b, other, 0, boot_answers(), pinned_flash()));
    ASSERT_NO_FATAL_FAILURE(identified(b, nullptr, ECUIO_IDENTITY_UNANSWERED));
    const CarLink car(b);
    const size_t from = b.sent.size();
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
    EXPECT_FALSE(erased_after(b, from)) << "stopped before its floor";
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    EXPECT_NE(journal_file(b), "") << "it may be another car's";
    EXPECT_EQ(journal_file(b, kCarA), "");
}

CASE_ROW(unplaced, a_keyed_run_past_its_floor_never_places_the_unread_vins,
         no_fixture)
{
    const ecuio_operation::journal_record own =
        record_after(silent(), pinned_flash(), kCarA);
    ecuio_operation::journal_record unnamed = own;
    unnamed.head.vin.clear();
    ++unnamed.head.recoveries;
    ASSERT_EQ(unnamed.mark.ident_count, 1u);
    unnamed.mark.idents[0].value[0] ^= 0x01;
    Bench b;
    put_journal(b, own.head, own.mark);
    ASSERT_NO_FATAL_FAILURE(bricked(b, unnamed));
    const CarLink car(b);
    const size_t from = b.sent.size();
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
    ASSERT_FALSE(erased_after(b, from)) << "stopped before its floor";
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    {
        const std::lock_guard<std::mutex> lock(b.s->support_mutex);
        for (const ecuio_recovery_slot& slot : b.s->recovery[0]) {
            EXPECT_EQ(slot.past_floor.utc, 0) << "no unkeyed run passed one";
        }
    }
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    EXPECT_NE(journal_file(b), "") << "the unread VIN's, left where it was";
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"done\""),
              std::string::npos);
}

CASE_ROW(unplaced, a_car_journal_written_past_its_floor_keeps_over_a_done_one,
         no_fixture)
{
    ecuio_operation::journal_record older =
        record_after(silent(), sim_flash(), kCarA);
    older.head.utc -= 60;
    for (const bool failed : {false, true}) {
        SCOPED_TRACE(failed ? "its recovery failed past its floor" : "alone");
        Bench b;
        b.journals = true;
        put_journal(b, older.head, older.mark);
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
        ASSERT_NE(journal_file(b).find("\"state\": \"done\""),
                  std::string::npos);
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        const CarLink car(b);
        if (failed) {
            b.node.s.flash.faults.silent = true;
            const size_t from = b.sent.size();
            ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
            ASSERT_EQ(b.until_ended(20000).end,
                      ECUIO_OPERATION_END_RECOVERY_NEEDED);
            ASSERT_TRUE(erased_after(b, from));
        }
        ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
        EXPECT_EQ(journal_file(b) == "", !failed);
        EXPECT_NE(journal_file(b, kCarA).find(failed ? "\"state\": \"writing\""
                                                     : "\"state\": \"done\""),
                  std::string::npos)
            << "a whole flash after it is done; a failed one after that isn't";
    }
}

CASE_ROW(unplaced, the_car_and_the_unread_vins_journals_are_both_offered,
         no_fixture)
{
    ecuio_operation::journal_record own =
        record_after(silent(), sim_flash(), kCarA);
    own.head.utc -= 60;
    const ecuio_operation::journal_record unnamed = record_after(silent());
    Bench b;
    b.journals = true;
    put_journal(b, own.head, own.mark);
    put_journal(b, unnamed.head, unnamed.mark);
    ecuio_sim_flash_faults faults;
    faults.boot = true;
    arm(b, faults);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    const CarLink car(b);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"done\""),
              std::string::npos);
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED)
        << "the unread VIN's, offered once the car's own is recovered";
    EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT)
        << "it asks the person's word on any plan";
    ASSERT_EQ(recover(b, nullptr, ECUIO_OPERATION_SAME_CAR), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED);
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    EXPECT_EQ(journal_file(b), "") << "the later write, placed after the car's";
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"done\""),
              std::string::npos);
}

CASE_ROW(unplaced, a_journal_beside_another_unfinished_one_is_written_whole,
         no_fixture)
{
    Flash f = sim_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    ecuio_operation::journal_record own = record_after(silent(), f, kCarA);
    own.mark.written = 1;
    own.mark.erased = 2;
    ecuio_operation::journal_record unnamed = record_after(silent(), f);
    unnamed.mark.written = 1;
    unnamed.mark.erased = 2;
    ecuio_operation::journal_mark done = unnamed.mark;
    done.state = ecuio_operation::journal_state::done;
    done.written = 2;
    ecuio_operation::journal_head earlier = unnamed.head;
    earlier.utc = own.head.utc - 60;
    ecuio_operation::journal_mark ended_after = done;
    ended_after.ended = own.head.utc + 1;
    ecuio_operation::journal_mark ended_before = done;
    ended_before.ended = own.head.utc - 30;
    const std::string unread = R"({"havne_journal": 1, "state": "writing"})";
    const struct {
        const char* what;
        std::string beside;
        const char* vin;
        uint32_t sectors;
    } rows[] = {
        {"alone", "", kCarA, 1},
        {"beside the unread VIN's",
         ecuio_operation::journal_text(unnamed.head, unnamed.mark), kCarA, 2},
        {"beside a whole write ended after it began",
         ecuio_operation::journal_text(earlier, ended_after), kCarA, 2},
        {"beside a whole write with no end second",
         ecuio_operation::journal_text(earlier, done), kCarA, 2},
        {"beside a whole write ended before it began",
         ecuio_operation::journal_text(earlier, ended_before), kCarA, 1},
        {"beside one that doesn't read", unread, kCarA, 2},
        {"the unread VIN's beside a candidate's",
         ecuio_operation::journal_text(own.head, own.mark), nullptr, 2},
        {"the unread VIN's another session made", "", nullptr, 2},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.what);
        Bench b;
        b.journals = true;
        const bool car = row.vin != nullptr;
        if (!row.beside.empty()) {
            put_journal(b, row.beside, car ? std::string() : kCarA);
        }
        ASSERT_NO_FATAL_FAILURE(reconnect(b, car ? own : unnamed, 1, {}, f));
        ASSERT_NO_FATAL_FAILURE(
            identified(b, row.vin, ECUIO_IDENTITY_UNANSWERED));
        const CarLink link(b);
        ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.state().sectors, row.sectors);
        EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    }
}

CASE_ROW(unplaced, a_read_vin_recovers_the_unread_vins_journal_by_its_pin,
         no_fixture)
{
    Flash f = pinned_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    ecuio_operation::journal_record unnamed = record_after(silent(), f);
    ASSERT_EQ(unnamed.mark.ident_count, 1u);
    unnamed.mark.written = 1;
    unnamed.mark.erased = 2;
    for (const bool same : {true, false}) {
        SCOPED_TRACE(same ? "its pin answered" : "no pin answered");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            reconnect(b, unnamed, 1,
                      same ? boot_answers() : ecuio_sim_flash_faults{}, f));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        const CarLink car(b);
        const size_t from = b.sent.size();
        ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        if (!same) {
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED) << v.words;
            EXPECT_FALSE(erased_after(b, from));
            continue;
        }
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
        EXPECT_EQ(count_routine(b, 0xFF00), 2u)
            << "every sector, from the first";
    }
}

CASE_ROW(unplaced, a_confirmed_car_still_stops_on_a_pinned_id_that_differs,
         no_fixture)
{
    Flash f = pinned_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    ecuio_operation::journal_record unnamed = record_after(silent(), f);
    unnamed.mark.written = 1;
    unnamed.mark.erased = 2;
    ecuio_operation::journal_record other = unnamed;
    ASSERT_EQ(other.mark.ident_count, 1u);
    other.mark.idents[0].value[0] ^= 0x01;
    const struct {
        const ecuio_operation::journal_record& journal;
        ecuio_sim_flash_faults faults;
        uint32_t flags;
        uint32_t end;
        const char* words;
    } rows[] = {
        {other, boot_answers(), 0u, ECUIO_OPERATION_END_IDENTITY_UNMATCHED,
         "the bootloader's id D220 isn't the journal's: the journal is "
         "another module's; a flash over it goes by the module's own ids"},
        {other, boot_answers(), ECUIO_OPERATION_SAME_CAR,
         ECUIO_OPERATION_END_IDENTITY_UNMATCHED, nullptr},
        {unnamed, ecuio_sim_flash_faults{}, 0u,
         ECUIO_OPERATION_END_IDENTITY_UNMATCHED,
         "the bootloader answered none of the journal's pinned ids, and the "
         "flash began with the car's VIN unread: confirm this is its car"},
        {unnamed, ecuio_sim_flash_faults{}, ECUIO_OPERATION_SAME_CAR,
         ECUIO_OPERATION_END_RECOVERED, nullptr},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.flags);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, row.journal, 1, row.faults, f));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        EXPECT_NE(recovery_of(b).flags & ECUIO_RECOVERY_SAME_CAR, 0u)
            << "the report asks for the person's confirm";
        const CarLink car(b);
        const size_t from = b.sent.size();
        ASSERT_EQ(recover(b, nullptr, row.flags), ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, row.end) << v.words;
        if (row.words != nullptr) {
            EXPECT_STREQ(v.words, row.words);
        }
        if (row.end == ECUIO_OPERATION_END_RECOVERED) {
            continue;
        }
        EXPECT_FALSE(erased_after(b, from)) << "nothing erased, confirm or not";
        EXPECT_NE(journal_file(b).find("\"state\": \"writing\""),
                  std::string::npos)
            << "the journal is put back";
    }
}

CASE_ROW(unplaced, the_report_asks_the_car_only_where_its_confirm_counts,
         no_fixture)
{
    Flash safe = pinned_flash();
    safe.flash_extra = R"(, "overwrite_safe": true)";
    const ecuio_operation::journal_record unsafe_journal =
        record_after(silent(), pinned_flash());
    const ecuio_operation::journal_record safe_journal =
        record_after(silent(), safe);
    {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            reconnect(b, unsafe_journal, 1, silent(), pinned_flash()));
        EXPECT_EQ(recovery_of(b).flags & ECUIO_RECOVERY_SAME_CAR, 0u)
            << "with the VIN unread there is no car to confirm";
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        EXPECT_NE(recovery_of(b).flags & ECUIO_RECOVERY_SAME_CAR, 0u)
            << "a flash over it needs the word on any plan";
        const CarLink car(b);
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t over = b.until_ended(20000);
        ASSERT_EQ(over.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
        EXPECT_STREQ(over.words,
                     "keep the ignition on, don't disconnect the adapter or "
                     "battery, don't start the engine: recover now (hardware "
                     "id D220 not answered: confirm this is its car)")
            << "the words fit whole";
        EXPECT_NE(recovery_of(b).flags & ECUIO_RECOVERY_SAME_CAR, 0u)
            << "a flash that failed leaves the question standing";
    }
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, safe_journal, 1, silent(), safe));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    {
        const CarLink car(b);
        ASSERT_EQ(recover(b, nullptr, ECUIO_OPERATION_SAME_CAR), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
    }
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(recovery_of(b).flags & ECUIO_RECOVERY_SAME_CAR, 0u)
        << "this session ran it past its floor, so it is this car's";
}

TEST(SessionRecoveryTest, AJournalTheVinCantPlaceIsPickedAndPinned)
{
    CASE_ROWS_RUN(unplaced);
}

CASE_ROW(unplaced, a_picked_journal_that_is_gone_is_not_swapped_for_another,
         no_fixture)
{
    const ecuio_operation::journal_record named =
        record_after(silent(), pinned_flash(), kCarA);
    ecuio_operation::journal_record unnamed = named;
    unnamed.head.vin = "";
    Bench b;
    b.journals = true;
    put_journal(b, unnamed.head, unnamed.mark);
    ASSERT_NO_FATAL_FAILURE(bricked(b, named));
    uint32_t at = UINT32_MAX;
    for (uint32_t k = 0; k < 2; ++k) {
        ecuio_recovery_candidate_t c;
        ASSERT_EQ(candidate(b, k, &c), ECUIO_OK) << k;
        if (std::strcmp(c.vin, kCarA) == 0) {
            at = k;
        }
    }
    ASSERT_NE(at, UINT32_MAX);
    ASSERT_EQ(std::remove(ecuio_operation::journal_path(
                              b.folder.str(), 0x7E8,
                              ecuio_operation::journal_key(kCarA))
                              .c_str()),
              0);
    const size_t from = b.sent.size();
    EXPECT_EQ(pick(b, at), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_FALSE(erased_after(b, from)) << "nothing erased";
    EXPECT_NE(journal_file(b).find("\"state\": \"writing\""), std::string::npos)
        << "the unread VIN's journal is left as it was";
}
