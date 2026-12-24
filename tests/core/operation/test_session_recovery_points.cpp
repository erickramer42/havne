#include "../case_rows.h"
#include "session_flash_support.h"

#include "../../../core/src/operation/operation_journal.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace {

using namespace session_operation;
using namespace session_flash;

CASE_ROWS(points, Bench);

enum class strike { unsent, lost, power, refused };

struct Point {
    const char* at;
    std::function<bool(const Bytes&)> is;
    size_t nth;
    bool past_floor;
};

bool routine(const Bytes& q, uint8_t id)
{
    return q.size() >= 4 && q[0] == 0x31 && q[1] == 0x01 && q[2] == 0xFF &&
           q[3] == id;
}

const Point kPoints[] = {
    {"10 02", [](const Bytes& q) { return q == Bytes{0x10, 0x02}; }, 1, false},
    {"erase", [](const Bytes& q) { return routine(q, 0x00); }, 1, true},
    {"34", [](const Bytes& q) { return !q.empty() && q[0] == 0x34; }, 1, true},
    {"36", [](const Bytes& q) { return !q.empty() && q[0] == 0x36; }, 2, true},
    {"37", [](const Bytes& q) { return q == Bytes{0x37}; }, 1, true},
    {"check", [](const Bytes& q) { return routine(q, 0x01); }, 1, true},
};

void strike_at(Bench& b, const Point& p, strike s)
{
    auto seen = std::make_shared<size_t>(0);
    const auto struck = [p, seen](const Bytes& q) {
        return p.is(q) && ++*seen == p.nth;
    };
    if (s == strike::unsent) {
        b.unsent = struck;
        return;
    }
    b.script = [&b, struck, s](const Bytes& q, size_t, Answer* a) {
        if (!struck(q)) {
            return false;
        }
        if (s == strike::refused) {
            a->frames = {Bytes{0x7F, q[0], 0x22}};
        } else if (s == strike::power) {
            (void)b.node.ask(q);
            (void)b.node.ask({0x11, 0x01});
        }
        return true;
    };
}

void recovered_whole(Bench& b, uint32_t operation = 0, bool by_flash = false)
{
    b.script = {};
    b.unsent = {};
    ecuio_operation_request_t q =
        request(kFlags | (by_flash ? 0u : ECUIO_OPERATION_RECOVER));
    q.operation = operation;
    ASSERT_EQ(ecuio_session_operation_start_from(
                  b.s, &q, b.folder.str().c_str(), nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

void written_again(Bench& b)
{
    b.script = {};
    b.unsent = {};
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
}

void held_and_named(Bench& b)
{
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(b.count(0x11), 0u) << "a module past its floor is held";
    EXPECT_EQ(ecuio_session_clear_diagnostics(b.s, 0, 0), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the module's software was left part-written: recover it "
                 "first");
}

CASE_ROW(points, an_interruption_at_each_step_is_held_and_recovered_whole,
         no_fixture)
{
    const char* const kinds[] = {"link lost", "no answer", "power drop",
                                 "refused"};
    for (const Point& p : kPoints) {
        for (const strike s :
             {strike::unsent, strike::lost, strike::power, strike::refused}) {
            SCOPED_TRACE(std::string(kinds[static_cast<int>(s)]) + " at " +
                         p.at);
            Bench b;
            arm(b);
            ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
            strike_at(b, p, s);
            ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
            const ecuio_operation_state_t v = b.until_ended(20000);
            ASSERT_NE(v.end, ECUIO_OPERATION_END_NONE);
            EXPECT_NE(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
            if (!p.past_floor) {
                EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NONE);
                EXPECT_EQ(count_routine(b, 0xFF00), 0u);
                EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
                written_again(b);
                continue;
            }
            held_and_named(b);
            recovered_whole(b, 0, s == strike::refused);
        }
    }
}

CASE_ROW(points, a_failed_check_is_held_and_recovered_whole, b)
{
    ecuio_sim_flash_faults f;
    f.check = true;
    arm(b, f);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_CHECK_FAILED);
    held_and_named(b);
    b.node.s.flash.faults.check = false;
    recovered_whole(b);
}

CASE_ROW(points, a_read_back_that_differs_is_held_and_recovered_whole, b)
{
    const std::string dump_op =
        R"({"id": "dump-code", "kind": "dump", "title": "The code", )"
        R"("ecu": "pcm", "level": "01", "steps": [{"step": "upload", )"
        R"("name": "code", "session": "programming", "address": "00080000", )"
        R"("bytes": 8192, "address_bytes": 4, "size_bytes": 4, )"
        R"("dfi": "00"}]}, )";
    conversation_test::Made m = flash_made();
    m.operations = "[" + dump_op + m.operations.substr(1);
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(m));
    bool spoiled = false;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (!spoiled && routine(q, 0x01)) {
            spoiled = true;
            b.node.s.memory.code[kSector + 1] ^= 0xFF;
        }
        return false;
    };
    ecuio_operation_request_t flash =
        request(kFlags | ECUIO_OPERATION_OWN_RESTORE);
    flash.operation = 1;
    ASSERT_EQ(ecuio_session_operation_start_from(
                  b.s, &flash, b.folder.str().c_str(), nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_TRUE(spoiled);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    EXPECT_NE(std::string(v.words).find("differs from the image"),
              std::string::npos)
        << v.words;
    held_and_named(b);
    recovered_whole(b, 1);
}

CASE_ROW(points, a_journal_with_nothing_erased_takes_no_refusal_as_stopped, a)
{
    ecuio_operation::journal_record j = record_after(silent());
    j.mark.erased = 0;
    (void)a;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0));
    ASSERT_EQ(
        restore(b, raw_of(b, image_two_sectors()), nullptr,
                kFlags | ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RAW_IMAGE),
        ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_NO_ENGINE_SPEED)
        << "its program may run: the bootloader's 7F is no reading";
    EXPECT_EQ(count_routine(b, 0xFF00), 0u);
}

TEST(SessionRecoveryTest, AnInterruptionAtAnyStepIsHeldAndRecoveredWhole)
{
    CASE_ROWS_RUN(points);
}

}
