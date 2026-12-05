#include "case_rows.h"
#include "session_flash_support.h"

#include "../core/src/security_store.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <string>

namespace {

using namespace session_operation;
using namespace session_flash;
using ecuio_operation::journal_path;

std::string copy_read(Bench& b, int64_t seconds_ago)
{
    const auto utc = static_cast<uint64_t>(std::time(nullptr) - seconds_ago);
    return copy_of(b, b.region(kCode, 2 * kSector),
                   [utc](ecuio_dump_file::record& r) { r.utc = utc; });
}

void flashed(Bench& b, const char* store = nullptr)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(), ECUIO_ENGINE_PDU_MAX, store));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
}

void judged_by_the_last_flash(Bench& b, const std::string& stale)
{
    ASSERT_EQ(start(b, stale.c_str()), ECUIO_ERR_INVALID_ARGUMENT)
        << "a copy read before the last whole flash started";
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + stale +
                  " is older than this module's last flash: copy its memory "
                  "again");
    const std::string fresh = copy_read(b, 0);
    ASSERT_EQ(start(b, fresh.c_str()), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_CANCELED);
}

} // namespace

CASE_ROWS(last_flash, Bench);

CASE_ROW(last_flash, a_flash_stopped_before_the_floor_keeps_the_last_flash, b)
{
    ASSERT_NO_FATAL_FAILURE(flashed(b));
    const std::string stale = copy_read(b, 100);
    b.unsent = [](const Bytes& q) {
        return q.size() == 2 && q[0] == 0x10 && q[1] == 0x02;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_LINK_LOST) << v.words;
    ASSERT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    b.unsent = nullptr;
    judged_by_the_last_flash(b, stale);
}

CASE_ROW(last_flash, a_flash_whose_mark_cant_be_saved_keeps_the_last_flash, b)
{
    const std::string store = b.folder.str() + "/security.json";
    ASSERT_NO_FATAL_FAILURE(flashed(b, store.c_str()));
    const std::string stale = copy_read(b, 100);
    ecuio_security::store_test_fail_at = 1;
    const ecuio_status_t marked = start(b);
    ecuio_security::store_test_fail_at = 0;
    ASSERT_EQ(marked, ECUIO_ERR_LOAD_FAILED) << ecuio_last_error_detail();
    judged_by_the_last_flash(b, stale);
}

CASE_ROW(last_flash, a_flash_closed_before_the_floor_keeps_the_last_flash, b)
{
    Bench next;
    next.folder.path = b.folder.path;
    next.journals = true;
    ASSERT_NO_FATAL_FAILURE(flashed(b));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    ASSERT_EQ(b.state().end, ECUIO_OPERATION_END_CANCELED);
    arm(next);
    ASSERT_NO_FATAL_FAILURE(next.start(flash_made()));
    ASSERT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NONE);
    judged_by_the_last_flash(next, copy_read(next, 100));
}

CASE_ROW(last_flash, a_refused_start_with_no_flash_before_leaves_no_journal, b)
{
    const std::string store = b.folder.str() + "/security.json";
    arm(b);
    ASSERT_NO_FATAL_FAILURE(
        b.start(flash_made(), ECUIO_ENGINE_PDU_MAX, store.c_str()));
    ecuio_security::store_test_fail_at = 1;
    const ecuio_status_t marked = start(b);
    ecuio_security::store_test_fail_at = 0;
    ASSERT_EQ(marked, ECUIO_ERR_LOAD_FAILED) << ecuio_last_error_detail();
    EXPECT_FALSE(std::ifstream(journal_path(b.folder.str(), 0x7E8)).good());
}

std::string g_finished_path;
std::string g_finished_text;

void another_flash_finishes()
{
    std::ofstream(g_finished_path, std::ios::binary) << g_finished_text;
}

CASE_ROW(last_flash, a_flash_finished_before_the_claim_holds_the_copy_back, b)
{
    ASSERT_NO_FATAL_FAILURE(flashed(b));
    g_finished_path = journal_path(b.folder.str(), 0x7E8);
    std::ifstream in(g_finished_path, std::ios::binary);
    g_finished_text.assign(std::istreambuf_iterator<char>(in), {});
    in.close();
    ASSERT_FALSE(g_finished_text.empty());
    ASSERT_EQ(std::remove(g_finished_path.c_str()), 0);
    const std::string stale = copy_read(b, 100);
    ecuio_operation::journal_test_claimed = another_flash_finishes;
    const ecuio_status_t st = start(b, stale.c_str());
    ecuio_operation::journal_test_claimed = nullptr;
    ASSERT_EQ(st, ECUIO_ERR_INVALID_ARGUMENT) << "judged before the claim";
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + stale +
                  " is older than this module's last flash: copy its memory "
                  "again");
}

TEST(SessionRecoveryTest, AModulesLastFlashOutlivesTheStartsAfterIt)
{
    CASE_ROWS_RUN(last_flash);
}
