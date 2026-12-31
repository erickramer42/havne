#include "../case_rows.h"
#include "session_flash_support.h"

#include "../../../core/src/operation/operation_flash_start.h"
#include "../../../core/src/operation/operation_journal.h"
#include "../../../core/src/request/request_flash.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace {
using namespace session_operation;
using namespace session_flash;

constexpr char kCarA[] = "ZZZFAKE11M0000001";
constexpr char kCarB[] = "ZZZFAKE11M0000002";
constexpr char kNothing[] =
    "the folder holds no unfinished flash of this module: there is nothing to "
    "recover";
constexpr char kSameCarAsked[] =
    "the flash began with the car's VIN unread, and the journal holds no id "
    "the bootloader answers: recovering by its ids assumes this is the car it "
    "began on, so confirm that, else the bench package is left; nothing was "
    "sent";
constexpr char kUnplaced[] =
    "no module answered the car's VIN, so its flash journal can't be told "
    "from another car's: pick it among the module's candidates and confirm "
    "it is this car's";
constexpr char kWaitRecover[] =
    "the car's VIN isn't read yet, so its flash journal isn't known: recover "
    "once the car's identification is in";
constexpr char kWaitFlash[] =
    "the car's VIN isn't read yet, so its flash journal isn't known: flash "
    "once the car's identification is in";

CASE_ROWS(car_vin, case_rows::None);

CASE_ROW(car_vin, another_cars_journal_is_kept_and_its_flash_goes_ahead,
         no_fixture)
{
    const ecuio_operation::journal_record j =
        record_after(silent(), sim_flash(), kCarA);
    Bench b;
    b.journals = true;
    put_journal(b, j.head, j.mark);
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarB));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NONE)
        << "car A's journal is no notice on car B";
    const CarLink car(b);
    EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), kNothing);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"writing\""),
              std::string::npos)
        << "car A's journal is kept for its recovery";
    EXPECT_NE(journal_file(b, kCarB).find("\"state\": \"done\""),
              std::string::npos);
    EXPECT_EQ(journal_file(b), "") << "neither went under the unknown name";
}

CASE_ROW(car_vin, a_car_recovers_its_own_journal_only, no_fixture)
{
    const ecuio_operation::journal_record j =
        record_after(silent(), sim_flash(), kCarA);
    EXPECT_EQ(j.head.vin, kCarA) << "journaled as the flash began";
    ecuio_operation::journal_record other = j;
    other.head.vin = kCarB;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0));
    put_journal(b, other.head, other.mark);
    {
        const CarLink car(b);
        EXPECT_EQ(recover(b), ECUIO_ERR_TOO_SOON)
            << "the car's VIN names its journal";
    }
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    const CarLink car(b);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED);
    EXPECT_NE(journal_file(b, kCarB).find("\"state\": \"writing\""),
              std::string::npos)
        << "car B's journal is untouched";
}

CASE_ROW(car_vin, a_vin_that_may_come_holds_the_unread_vins_journal,
         no_fixture)
{
    const ecuio_operation::journal_record own =
        record_after(silent(), sim_flash(), kCarA);
    ecuio_operation::journal_record unnamed = own;
    unnamed.head.vin.clear();
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, own, 0));
    put_journal(b, unnamed.head, unnamed.mark);
    b.s->identifies.store(true);
    {
        const CarLink car(b);
        const size_t before = b.sent.size();
        ASSERT_EQ(recover(b), ECUIO_ERR_TOO_SOON) << "identification not begun";
        EXPECT_STREQ(ecuio_last_error_detail(), kWaitRecover);
        ASSERT_NO_FATAL_FAILURE(
            identified(b, nullptr, ECUIO_IDENTITY_UNASKED));
        ASSERT_EQ(recover(b), ECUIO_ERR_TOO_SOON) << "the VIN may still come";
        EXPECT_STREQ(ecuio_last_error_detail(), kWaitRecover);
        ASSERT_EQ(start(b), ECUIO_ERR_TOO_SOON) << "a flash over it waits too";
        EXPECT_STREQ(ecuio_last_error_detail(), kWaitFlash);
        const Bytes tune(2 * kSector, 0x5A);
        ASSERT_EQ(flash_file(b, raw_of(b, tune), sha_of(tune)),
                  ECUIO_ERR_TOO_SOON);
        EXPECT_STREQ(ecuio_last_error_detail(), kWaitFlash);
        std::string map;
        EXPECT_EQ(ecuio_operation::flash_journal_map(
                      b.s, 0x7E8, b.folder.str(), 0, UINT32_MAX, &map),
                  ECUIO_ERR_TOO_SOON)
            << "a format 4 recovery's map waits";
        EXPECT_EQ(b.count(0x10, before) + b.count(0x31, before), 0u)
            << "nothing sent while it waits";
    }
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    const CarLink car(b);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"done\""),
              std::string::npos)
        << "the car's own journal was the one recovered";
    EXPECT_NE(journal_file(b).find("\"state\": \"writing\""), std::string::npos)
        << "the unread VIN's journal is untouched";
}

CASE_ROW(car_vin, a_pending_vin_waits_only_where_a_journal_could_be_bound,
         no_fixture)
{
    const ecuio_operation::journal_record own =
        record_after(silent(), sim_flash(), kCarA);
    ecuio_operation::journal_record unnamed = own;
    unnamed.head.vin.clear();
    struct row {
        const ecuio_operation::journal_record* put;
        ecuio_status_t recovered;
    };
    for (const row& r : {row{nullptr, ECUIO_ERR_INVALID_ARGUMENT},
                         row{&own, ECUIO_ERR_TOO_SOON},
                         row{&unnamed, ECUIO_ERR_TOO_SOON}}) {
        Bench b;
        b.journals = true;
        if (r.put != nullptr) {
            put_journal(b, r.put->head, r.put->mark);
        }
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        ASSERT_NO_FATAL_FAILURE(identified(b, nullptr, ECUIO_IDENTITY_UNASKED));
        const CarLink car(b);
        EXPECT_EQ(recover(b), r.recovered);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     r.put == nullptr ? kNothing : kWaitRecover);
    }
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, unnamed, 0));
    ASSERT_NO_FATAL_FAILURE(identified(b, nullptr, ECUIO_IDENTITY_UNASKED));
    ecuio_recovery_candidate_t c{};
    c.struct_size = sizeof c;
    ASSERT_EQ(ecuio_session_get_recovery_candidate(b.s, 0, 0, &c), ECUIO_OK)
        << ecuio_last_error_detail();
    const CarLink car(b);
    ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER |
                ECUIO_OPERATION_RECOVER_CANDIDATE | ECUIO_OPERATION_SAME_CAR);
    q.candidate = 0;
    ASSERT_EQ(ecuio_session_operation_start_from(b.s, &q, b.folder.str().c_str(),
                                                 nullptr),
              ECUIO_OK)
        << "a picked journal goes by the pick: " << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(car_vin, a_pending_vin_holds_a_flash_over_a_keyed_unfinished_journal,
         no_fixture)
{
    const ecuio_operation::journal_record own =
        record_after(silent(), sim_flash(), kCarA);
    ecuio_operation::journal_record finished = own;
    finished.mark.state = ecuio_operation::journal_state::done;
    struct row {
        const ecuio_operation::journal_record* put;
        uint8_t outcome;
        uint32_t end;
    };
    for (const row& r :
         {row{&own, ECUIO_IDENTITY_UNASKED, ECUIO_OPERATION_END_RECOVERED},
          row{&finished, ECUIO_IDENTITY_UNASKED, ECUIO_OPERATION_END_WRITTEN},
          row{&own, ECUIO_IDENTITY_UNANSWERED, ECUIO_OPERATION_END_WRITTEN}}) {
        SCOPED_TRACE(r.put == &finished                    ? "finished"
                     : r.outcome == ECUIO_IDENTITY_UNASKED ? "VIN pending"
                                                           : "VIN can't come");
        Bench b;
        b.journals = true;
        put_journal(b, r.put->head, r.put->mark);
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        ASSERT_NO_FATAL_FAILURE(identified(b, nullptr, r.outcome));
        const CarLink car(b);
        if (r.end == ECUIO_OPERATION_END_RECOVERED) {
            const std::string kept = journal_file(b, kCarA);
            const size_t before = b.sent.size();
            ASSERT_EQ(start(b), ECUIO_ERR_TOO_SOON)
                << "the car's own unfinished journal may be this one";
            EXPECT_STREQ(ecuio_last_error_detail(), kWaitFlash);
            EXPECT_EQ(b.sent.size(), before) << "nothing sent while it waits";
            EXPECT_EQ(journal_file(b, kCarA), kept) << "the journal untouched";
            ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        }
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, r.end) << v.words;
    }
}

CASE_ROW(car_vin, the_sessions_own_unread_vins_journal_recovers_at_once,
         no_fixture)
{
    {
        const ecuio_operation::journal_record own =
            record_after(silent(), sim_flash(), kCarA);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, own, 0));
        ASSERT_NO_FATAL_FAILURE(
            identified(b, nullptr, ECUIO_IDENTITY_UNANSWERED));
        const CarLink car(b);
        EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_STREQ(ecuio_last_error_detail(), kUnplaced);
    }
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    b.s->identifies.store(true);
    const CarLink car(b);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    ASSERT_EQ(recover(b), ECUIO_OK)
        << "this session's own run placed it: " << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(car_vin, a_vin_that_cant_come_still_recovers_the_unread_vins_journal,
         no_fixture)
{
    ecuio_operation::journal_record unnamed =
        record_after(silent(), sim_flash(), kCarA);
    unnamed.head.vin.clear();
    for (const int way : {0, 1, 2}) {
        const bool by_flash = way == 1;
        SCOPED_TRACE(way == 2   ? "identification off"
                     : by_flash ? "a flash over it"
                                : "a recovery");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, unnamed, 0));
        if (way != 2) {
            ASSERT_NO_FATAL_FAILURE(
                identified(b, nullptr, ECUIO_IDENTITY_UNANSWERED));
        }
        std::string map = "?";
        ASSERT_EQ(ecuio_operation::flash_journal_map(
                      b.s, 0x7E8, b.folder.str(), 0, UINT32_MAX, &map),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(map, unnamed.head.map);
        const CarLink car(b);
        ASSERT_EQ(by_flash ? start(b) : recover(b), ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    }
}

CASE_ROW(car_vin, a_read_vin_recovers_an_unread_vins_journal_only_pinned,
         no_fixture)
{
    Flash f = sim_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    ecuio_operation::journal_record unnamed = record_after(silent(), f);
    EXPECT_EQ(unnamed.head.vin, "");
    unnamed.mark.written = 1;
    unnamed.mark.erased = 2;
    for (const bool by_flash : {false, true}) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, unnamed, 1, {}, f));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED)
            << "a journal named as before VINs is read as one of an unread "
               "VIN";
        const CarLink car(b);
        if (!by_flash) {
            const size_t before = b.sent.size();
            EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT);
            EXPECT_STREQ(ecuio_last_error_detail(), kSameCarAsked);
            EXPECT_EQ(b.count(0x10, before) + b.count(0x31, before), 0u)
                << "nothing sent before the confirm";
            continue;
        }
        b.node.s.flash.boot = false;
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.state().sectors, 2u)
            << "every sector, none taken as written";
        EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED)
            << "a flash takes the unread VIN's journal as its recovery";
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
        EXPECT_EQ(journal_file(b, kCarA), "") << "no journal of its own";
    }
    Flash listed = f;
    listed.map.values = R"(["4841564E4553494D2D53572D30303032"])";
    ecuio_operation::journal_record other = unnamed;
    for (uint32_t k = 0; k < other.mark.ident_count; ++k) {
        ecuio_operation::journal_ident& d = other.mark.idents[k];
        if (d.did == 0xD221 && d.size > 0) {
            d.value[d.size - 1] = '2';
        }
    }
    for (const bool answers : {true, false}) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            reconnect(b, answers ? other : unnamed, 1, {}, answers ? listed : f));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        b.node.s.flash.boot = !answers;
        const CarLink car(b);
        const size_t before = b.sent.size();
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED)
            << "the module's own id binds the flash, not the journal's: "
            << v.words;
        const std::string words = v.words;
        const std::string tail = answers
                                     ? "not listed: flash a plan that lists it)"
                                     : "not answered: confirm this is its car)";
        EXPECT_EQ(words.rfind(tail), words.size() - tail.size())
            << "the step named, whole: " << v.words;
        EXPECT_EQ(b.count(0x31, before), 0u) << "nothing erased";
    }
}

CASE_ROW(car_vin, a_flash_bound_by_the_modules_id_journals_that_id, no_fixture)
{
    const ecuio_operation::journal_record answered = record_after(silent());
    ecuio_operation::journal_record unlisted = answered;
    unlisted.mark.written = 1;
    unlisted.mark.erased = 2;
    const ecuio_operation::journal_ident* id = nullptr;
    for (uint32_t k = 0; k < answered.mark.ident_count; ++k) {
        if (answered.mark.idents[k].did == 0xD221) {
            id = &answered.mark.idents[k];
            unlisted.mark.idents[k].value[id->size - 1] = '2';
        }
    }
    ASSERT_NE(id, nullptr);
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, unlisted, 1, silent()));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    b.node.s.flash.boot = false;
    {
        const CarLink car(b);
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
    }
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why,
                                            ecuio_operation::journal_key("")),
              ecuio_operation::journal_found::unfinished)
        << why;
    ASSERT_EQ(j.mark.ident_count, 1u);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(j.mark.idents[0].value),
                          j.mark.idents[0].size),
              std::string(reinterpret_cast<const char*>(id->value), id->size))
        << "the id the module answered, not the journal's before it";
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    b.node.s.flash.boot = true;
    const CarLink car(b);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED)
        << "a silent bootloader's recovery matches by that journal: "
        << v.words;
}

CASE_ROW(car_vin, the_car_confirmed_recovers_an_unread_vins_journal_by_its_ids,
         no_fixture)
{
    Flash f = sim_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    ecuio_operation::journal_record unnamed = record_after(silent(), f);
    unnamed.mark.written = 1;
    unnamed.mark.erased = 2;
    for (const bool by_flash : {false, true}) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, unnamed, 1, {}, f));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        b.node.s.flash.boot = true;
        const CarLink car(b);
        const ecuio_status_t st =
            by_flash ? start(b, nullptr, ECUIO_OPERATION_SAME_CAR)
                     : recover(b, nullptr, ECUIO_OPERATION_SAME_CAR);
        ASSERT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.state().sectors, 2u)
            << "every sector, none taken as written";
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED)
            << "a bootloader answering no id is bound by the journal's ids "
               "once the car is confirmed: "
            << v.words;
        EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED);
    }
}

CASE_ROW(car_vin, a_journal_naming_no_sector_goes_by_a_flash_of_the_plan,
         no_fixture)
{
    ecuio_operation::journal_record none =
        record_after(silent(), sim_flash(), kCarA);
    none.head.sectors.clear();
    none.mark.written = 0;
    none.mark.erased = 0;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, none, 0));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    {
        const CarLink car(b);
        const size_t before = b.sent.size();
        ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_OUTSIDE_PLAN) << v.words;
        EXPECT_NE(std::string(v.words).find(
                      "the journal names no sector to recover: flash the "
                      "plan's image over it"),
                  std::string::npos)
            << v.words;
        EXPECT_EQ(b.count(0x31, before) + b.count(0x34, before) +
                      b.count(0x36, before),
                  0u)
            << "nothing erased or written";
        EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"writing\""),
                  std::string::npos)
            << "the journal is put back";
    }
    const CarLink car(b);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u) << "the plan's sectors, every one";
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
}

CASE_ROW(car_vin, a_recovery_journals_and_judges_by_its_journals_ids,
         no_fixture)
{
    ecuio_operation::plan p;
    p.has_flash = true;
    p.idents.resize(1);
    p.idents[0].did = 0xD221;
    p.idents[0].values = {{'J'}};
    ecuio_operation::session_run o;
    EXPECT_FALSE(o.same_car) << "a run assumes no confirm of the car";
    o.p = &p;
    o.recover = true;
    ecuio_operation::journal_ident& d = o.recover_before.mark.idents[0];
    o.recover_before.mark.ident_count = 1;
    d.did = 0xD221;
    d.role = p.idents[0].role;
    d.size = 1;
    d.value[0] = 'J';
    o.r.boot_only = true;
    const ecuio_operation::journal_mark m = ecuio_operation::mark_of(
        o, ecuio_operation::journal_state::writing, 1, 2);
    ASSERT_EQ(m.ident_count, 1u)
        << "a recover run keeps the old journal's ids, not the answered none";
    EXPECT_EQ(m.idents[0].value[0], 'J');
    ecuio_operation::judge_identity(o);
    EXPECT_FALSE(o.unlisted) << "judged by the journal's id: "
                             << o.identity_words;
    o.recover_matched = true;
    o.bind_answered = true;
    ecuio_operation::judge_identity(o);
    EXPECT_TRUE(o.unlisted)
        << "a run bound by the module's ids isn't matched by the journal's";
    o.verdict = ecuio_operation::identity::unchecked;
    EXPECT_FALSE(ecuio_operation::mark_of(
                     o, ecuio_operation::journal_state::writing, 1, 2)
                     .matched)
        << "its match is this run's, not the old journal's";
}

TEST(SessionRecoveryTest, AJournalIsItsCarsOwn)
{
    CASE_ROWS_RUN(car_vin);
}
}
