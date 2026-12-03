#include "case_rows.h"
#include "dump_file_support.h"
#include "session_flash_support.h"

#include "../core/src/error_detail.h"
#include "../core/src/operation_journal.h"
#include "../core/src/sha256.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <functional>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace session_operation;
using namespace session_flash;

struct Span {
    uint32_t address;
    uint32_t bytes;
};

/* A copy of these spans as the module holds them, in the bench's folder */
std::string
write_copy(Bench& b, const std::vector<Span>& spans = {{kCode, 2 * kSector}},
           const std::function<void(ecuio_dump_file::record&)>& change = {})
{
    ecuio_dump_file::record r = dump_file_test::record_of();
    r.ranges.clear();
    Bytes now;
    for (const Span& s : spans) {
        ecuio_dump_file::range code;
        code.name = "code" + std::to_string(r.ranges.size());
        code.step = ECUIO_DUMP_STEP_UPLOAD;
        code.session = ECUIO_DUMP_SESSION_PROGRAMMING;
        code.address = s.address;
        code.bytes = s.bytes;
        code.offset = now.size();
        r.ranges.push_back(code);
        const Bytes held = b.region(s.address, s.bytes);
        now.insert(now.end(), held.begin(), held.end());
    }
    r.operation = "flash-code";
    r.plugin_id = "talker";
    if (change) {
        change(r);
    }
    const std::string file = ecuio_dump_file::build(r, now.data(), now.size());
    const std::string name = dump_file_test::name_for(file);
    std::ofstream(b.folder.str() + "/" + name, std::ios::binary) << file;
    return name;
}

CASE_ROWS(flash_erases, Bench);

CASE_ROW(flash_erases, a_flash_erases_writes_checks_and_resets, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    std::vector<ecuio_operation::journal_found> at_erase;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x00) {
            at_erase.push_back(journal_of(b));
        }
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u);
    EXPECT_EQ(b.state().bytes_total, 2u * kSector);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none)
        << "ready: nothing written yet";
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_STREQ(v.words, "");
    EXPECT_EQ(v.sectors_done, 2u);
    EXPECT_EQ(v.bytes_done, 2u * kSector);
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(count_routine(b, 0xFF00), 2u);
    EXPECT_EQ(count_routine(b, 0xFF01), 1u);
    EXPECT_EQ(b.count(0x34), 2u);
    EXPECT_EQ(b.count(0x37), 2u);
    ASSERT_FALSE(b.sent.empty());
    EXPECT_EQ(b.sent.back(), (Bytes{0x11, 0x01})) << "the flash's leave";
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
    EXPECT_EQ(at_erase, (std::vector<ecuio_operation::journal_found>{
                            ecuio_operation::journal_found::unfinished,
                            ecuio_operation::journal_found::unfinished}))
        << "on the disk before each erase reaches the module";
    EXPECT_EQ(b.s->operation->journal.posted(), 4u)
        << "the start of writing, each sector's end, the end: never a block";
}

CASE_ROW(flash_erases, a_refused_erase_is_a_clean_abort, b)
{
    ecuio_sim_flash_faults f;
    f.erase = true;
    arm(b, f);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_REFUSED);
    EXPECT_EQ(v.nrc, 0x22);
    EXPECT_STREQ(v.words, "the module refused a request: nothing was written");
    EXPECT_EQ(b.sent.back(), (Bytes{0x11, 0x01}))
        << "before the floor the leave goes";
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
    ASSERT_EQ(start(b), ECUIO_OK) << "and a flash may start again";
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    const uint32_t words = conversation_of(b.s).words_ended;
    uint32_t at_end = UINT32_MAX;
    b.after_step = [&at_end](Bench& bench) {
        if (at_end == UINT32_MAX &&
            bench.state().end != ECUIO_OPERATION_END_NONE) {
            at_end = conversation_of(bench.s).words_ended;
        }
    };
    const ecuio_operation_state_t again = b.until_ended();
    EXPECT_EQ(again.end, ECUIO_OPERATION_END_CANCELED) << again.words;
    EXPECT_EQ(at_end, words + 1)
        << "the word owed is settled when the end shows: the next start "
           "judges it";
}

TEST(SessionOperationTest, ACleanCancelActsOnlyBeforeTheFirstErase)
{
    enum class Ask { clean, gate_only };
    struct Row {
        const char* name;
        bool same; /* the module holds the images: no sector to write */
        Ask ask;
        std::function<bool(const Bytes&)> at;
        ecuio_status_t status;
        uint32_t end;
    };
    const auto erase = [](const Bytes& q) {
        return q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x00;
    };
    const Row rows[] = {
        {"before the floor", false, Ask::clean,
         [](const Bytes& q) {
             return q.size() == 2 && q[0] == 0x10 && q[1] == 0x02;
         },
         ECUIO_OK, ECUIO_OPERATION_END_CANCELED},
        {"the worker's refusal at the erase", false, Ask::gate_only,
         [](const Bytes& q) {
             return q.size() > 2 && q[0] == 0x27 && q[1] % 2 == 0;
         },
         ECUIO_OK, ECUIO_OPERATION_END_CANCELED},
        {"no sector to write", true, Ask::clean,
         [](const Bytes& q) {
             return q.size() >= 4 && q[0] == 0x31 && q[2] == 0xFF &&
                    q[3] == 0x01;
         },
         ECUIO_OK, ECUIO_OPERATION_END_WRITTEN},
        {"racing the first erase", false, Ask::clean, erase, ECUIO_ERR_IN_USE,
         ECUIO_OPERATION_END_WRITTEN},
        {"past the floor", false, Ask::clean,
         [](const Bytes& q) { return q[0] == 0x36; }, ECUIO_ERR_IN_USE,
         ECUIO_OPERATION_END_WRITTEN},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Flash plan = sim_flash();
        for (uint32_t i = 0; row.same && i < 2 * kSector; ++i) {
            plan.images[0].blob[i] = ecuio_sim_memory_fill(kCode + i);
        }
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made(plan)));
        const Bytes before = b.region(kCode, 2 * kSector);
        bool asked = false;
        ecuio_status_t got = ECUIO_ERR_NOT_IMPLEMENTED;
        std::string words;
        b.while_out = [&](Bench& x) {
            if (asked || !row.at(x.sent.back())) {
                return;
            }
            asked = true;
            if (row.ask == Ask::gate_only) {
                x.s->operation->gate.store(ecuio_operation::kGateCanceled);
                got = ECUIO_OK;
                return;
            }
            ecuio_detail_set("an earlier call's");
            got = ecuio_session_operation_cancel_clean(x.s);
            words = ecuio_last_error_detail();
        };
        const std::string copy = row.same ? write_copy(b) : "";
        ASSERT_EQ(start(b, row.same ? copy.c_str() : nullptr), ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_TRUE(asked);
        EXPECT_EQ(got, row.status);
        EXPECT_EQ(v.end, row.end) << v.words;
        if (row.status == ECUIO_OK) {
            EXPECT_EQ(words, "");
            EXPECT_EQ(count_routine(b, 0xFF00), 0u);
            EXPECT_EQ(b.region(kCode, 2 * kSector), before);
            EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
        } else {
            EXPECT_EQ(words, "the flash's first erase has gone: a cancel "
                             "now would leave the module part-written");
            EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
        }
    }
}

CASE_ROWS(module_lost, Bench);

CASE_ROW(module_lost, a_module_lost_past_the_floor_needs_the_flash_again, b)
{
    ecuio_sim_flash_faults f;
    f.silent = true;
    arm(b, f);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_STREQ(v.words, "the flash stopped after it began writing (the "
                          "module stopped answering): recover the module "
                          "before it runs");
    EXPECT_EQ(b.count(0x11), 0u) << "no reset of a half-written module";
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    const size_t ended_at = b.sent.size();
    b.now += 30 * 1000000;
    b.passes(400);
    EXPECT_EQ(b.sent.size(), ended_at)
        << "nothing more is asked of it: no poll, keep-alive or entry";
    constexpr const char* kWords = "the module's software was left "
                                   "part-written: recover it first";
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
    uint32_t wait_ms = 0;
    EXPECT_EQ(ecuio_session_security_unlock(b.s, 0, 0x01, 0, &wait_ms),
              ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
    EXPECT_EQ(ecuio_session_clear_diagnostics(b.s, 0, 0), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
}

TEST(SessionOperationTest, AnUnfinishedJournalRefusesTheFlash)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    std::ofstream(ecuio_operation::journal_path(b.folder.str(), 0x7E8),
                  std::ios::binary)
        << R"({"havne_journal": 1, "state": "writing"})";
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the flash journal 000007E8.havnejournal says a flash of "
                 "this module didn't finish: the module may be mid-flash");
    EXPECT_EQ(b.count(0x10), 1u) << "only the bench's own entry; nothing sent";
}

CASE_ROW(flash_erases, a_failed_check_ends_in_its_own_words, b)
{
    ecuio_sim_flash_faults f;
    f.check = true;
    arm(b, f);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CHECK_FAILED);
    EXPECT_STREQ(v.words, "the module's own check of what was written "
                          "failed: recover the module before it runs");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
}

CASE_ROW(flash_erases, a_block_answered_busy_is_sent_again_as_it_was, fixture)
{
    for (const bool counter : {false, true}) {
        Bench b;
        ecuio_sim_flash_faults f;
        f.counter = counter;
        arm(b, f);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        bool busy = counter;
        b.script = [&](const Bytes& q, size_t, Answer* a) {
            if (q[0] == 0x36 && q[1] == 0x02 && !busy) {
                busy = true;
                a->frames = {sim_memory_test::nrc(0x36, 0x21)};
                return true;
            }
            return false;
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
        EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
        EXPECT_EQ(b.count(0x36), 9u)
            << "eight blocks and the one sent again";
        for (size_t i = 0; !counter && i + 1 < b.sent.size(); ++i) {
            if (b.sent[i].size() > 1 && b.sent[i][0] == 0x36 &&
                b.sent[i][1] == 0x02) {
                EXPECT_EQ(b.sent[i + 1], b.sent[i])
                    << "its counter unchanged";
                break;
            }
        }
    }
}

CASE_ROW(flash_erases, a_flashs_start_is_refused_in_words, elm)
{
    elm.uri = "elm327://bench";
    ASSERT_NO_FATAL_FAILURE(elm.start(flash_made()));
    EXPECT_EQ(start(elm), ECUIO_ERR_NOT_IMPLEMENTED);

    Bench narrow;
    narrow.write_max = 12;
    ASSERT_NO_FATAL_FAILURE(narrow.start(flash_made()));
    EXPECT_EQ(start(narrow), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the flash's erase is asked in 13 bytes: this adapter "
                 "carries no write that long");

    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    EXPECT_EQ(start(b, "no-such.havnedump"), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail())
                  .rfind("the copy no-such.havnedump can't be read: ", 0),
              0u)
        << ecuio_last_error_detail();
    EXPECT_EQ(start(b, "sub/copy.havnedump"), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the copy is named as the folder lists it, not by a path");
    EXPECT_TRUE(b.files().empty()) << "a refusal leaves no journal";

    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_OWN_RESTORE);
    EXPECT_EQ(b.s->battery.source, true);
    b.s->battery.source = false;
    EXPECT_EQ(ecuio_session_operation_start_from(
                  b.s, &q, b.folder.str().c_str(), nullptr),
              ECUIO_ERR_NOT_IMPLEMENTED)
        << "no voltage source: no flash";
    b.s->battery.source = true;
    EXPECT_EQ(ecuio_session_operation_start_from(nullptr, &q, "", nullptr),
              ECUIO_ERR_NULL_ARGUMENT);

    Bench dump;
    ASSERT_NO_FATAL_FAILURE(dump.start());
    const ecuio_operation_request_t d = request(ECUIO_OPERATION_MAY_UNLOCK);
    EXPECT_EQ(ecuio_session_operation_start_from(
                  dump.s, &d, dump.folder.str().c_str(), "x.havnedump"),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "only a flash is judged against a copy");

    Bench restorer;
    arm(restorer);
    ASSERT_NO_FATAL_FAILURE(restorer.start(restore_made(false)));
    EXPECT_EQ(start(restorer), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan carries no image: it only restores a copy");
    EXPECT_TRUE(restorer.files().empty());
}

TEST(SessionOperationTest, AFlashErasesWritesChecksAndResets)
{
    CASE_ROWS_RUN(flash_erases);
}

TEST(SessionOperationTest, ACopyThatDoesntCoverTheFlashIsRefused)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const std::string file =
        dump_file_test::file_of(dump_file_test::record_of());
    const std::string name = dump_file_test::name_for(file);
    std::ofstream(b.folder.str() + "/" + name, std::ios::binary) << file;
    EXPECT_EQ(start(b, name.c_str()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + name +
                  " doesn't cover the flash: it holds no bytes at 00080000");

    const std::string short_one =
        write_copy(b, {{kCode, kSector}, {kCode + kSector, kSector - 1}});
    EXPECT_EQ(start(b, short_one.c_str()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + short_one +
                  " doesn't cover the flash: it holds no bytes at 00081FFF");

    const std::string other =
        write_copy(b, {{kCode, 2 * kSector}},
                   [](ecuio_dump_file::record& r) { r.rx_id = 0x7E9; });
    EXPECT_EQ(start(b, other.c_str()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + other + " was read from another module");
    const std::string other_tx =
        write_copy(b, {{kCode, 2 * kSector}},
                   [](ecuio_dump_file::record& r) { r.tx_id = 0x7E1; });
    EXPECT_EQ(start(b, other_tx.c_str()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + other_tx + " was read from another module");
    const std::string other_plugin =
        write_copy(b, {{kCode, 2 * kSector}},
                   [](ecuio_dump_file::record& r) { r.plugin_id = "other"; });
    EXPECT_EQ(start(b, other_plugin.c_str()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + other_plugin +
                  " was read with the plugin other: restore it with that "
                  "plugin");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);

    Bench packed;
    arm(packed);
    Flash f = sim_flash();
    f.images[0].extra = R"(, "dfi": "11")";
    ASSERT_NO_FATAL_FAILURE(packed.start(flash_made(f)));
    const std::string plain = write_copy(packed);
    EXPECT_EQ(start(packed, plain.c_str()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan sends its image in format 11, and a copy Havne "
                 "read is plain: restore an image already in that form");
}

CASE_ROW(module_lost, a_copy_older_than_the_modules_last_flash_is_refused, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    const std::string stale = write_copy(b);
    EXPECT_EQ(start(b, stale.c_str()), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + stale +
                  " is older than this module's last flash: copy its memory "
                  "again");
    const std::string fresh =
        write_copy(b, {{kCode, 2 * kSector}}, [](ecuio_dump_file::record& r) {
            r.utc = static_cast<uint64_t>(std::time(nullptr));
        });
    ASSERT_EQ(start(b, fresh.c_str()), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 0u)
        << "a copy read since the flash judges every sector";
    (void)b.until_ended(20000);
}

TEST(SessionOperationTest, ACopyReadBeforeARecoveryIsOlderThanIt)
{
    Bench b;
    ecuio_sim_flash_faults silent;
    silent.silent = true;
    arm(b, silent);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    const int64_t now = std::time(nullptr);
    std::string text = journal_file(b);
    const size_t at = text.find("\"utc\": ");
    ASSERT_NE(at, std::string::npos) << text;
    const size_t end = text.find(',', at);
    text.replace(at, end - at, "\"utc\": " + std::to_string(now - 100));
    std::ofstream(ecuio_operation::journal_path(b.folder.str(), 0x7E8),
                  std::ios::binary | std::ios::trunc)
        << text;
    const std::string between =
        write_copy(b, {{kCode, 2 * kSector}}, [&](ecuio_dump_file::record& r) {
            r.utc = static_cast<uint64_t>(now - 50);
        });
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER);
    ASSERT_EQ(ecuio_session_operation_start_from(
                  b.s, &q, b.folder.str().c_str(), nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(start(b, between.c_str()), ECUIO_ERR_INVALID_ARGUMENT)
        << "the flash began before the copy, the recovery ended after it";
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + between +
                  " is older than this module's last flash: copy its memory "
                  "again");
}

TEST(SessionOperationTest, AFlashWithNoCopyNeedsTheOwnRestoreConfirmed)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const std::string folder = b.folder.str();
    const auto from = [&](uint32_t flags, const char* copy) {
        const ecuio_operation_request_t q = request(kFlags | flags);
        return ecuio_session_operation_start_from(b.s, &q, folder.c_str(),
                                                  copy);
    };
    EXPECT_EQ(from(0, nullptr), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "no copy of the module covers this flash: copy its memory "
                 "first, or confirm your own restore and name its file");
    const std::string copy = write_copy(b);
    EXPECT_EQ(from(ECUIO_OPERATION_OWN_RESTORE, copy.c_str()),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a flash runs on a copy or on your own restore, not both");
    EXPECT_EQ(
        from(ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RECOVER, nullptr),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "only a flash runs on your own restore");
    EXPECT_EQ(
        from(ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE, nullptr),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a raw image names your restore file, and none was given");
    const std::string raw = folder + "/own.bin";
    std::ofstream(raw, std::ios::binary) << std::string(kSector, 'x');
    EXPECT_EQ(from(ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE,
                   raw.c_str()),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "your restore file holds fewer bytes than this plan's ranges (" +
                  std::to_string(2 * kSector) + ")");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);

    std::string at_erase;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (at_erase.empty() && q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF &&
            q[3] == 0x00) {
            at_erase = journal_file(b);
        }
        return false;
    };
    ASSERT_EQ(from(ECUIO_OPERATION_OWN_RESTORE, nullptr), ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_OWN_RESTORE, 0u);
    EXPECT_NE(at_erase.find(",\n  \"own\": {},"), std::string::npos)
        << at_erase;

    const Bytes mine = b.region(kCode, 2 * kSector);
    std::ofstream(raw, std::ios::binary)
        .write(reinterpret_cast<const char*>(mine.data()),
               static_cast<std::streamsize>(mine.size()));
    at_erase.clear();
    ASSERT_EQ(from(ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE,
                   raw.c_str()),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u) << "a file Havne didn't read judges none";
    v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_OWN_RESTORE, 0u);
    const std::string sha = ecuio_sha256::hex_of(mine.data(), mine.size());
    EXPECT_NE(at_erase.find("\"own\": {\"sha256\": \"" + sha + "\"}"),
              std::string::npos)
        << at_erase;
    EXPECT_NE(at_erase.find("\"copy\": null"), std::string::npos);

    Bench dump;
    arm(dump);
    ASSERT_NO_FATAL_FAILURE(dump.start(made()));
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_OWN_RESTORE);
    EXPECT_EQ(
        ecuio_session_operation_start(dump.s, &q, dump.folder.str().c_str()),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "only a flash runs on your own restore");
}

TEST(SessionOperationTest, ACopyThatCoversTheFlashJudgesItsSectors)
{
    for (const bool wide : {false, true}) {
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const std::string copy =
            wide ? write_copy(b, {{kCode + 3 * kSector, kSector},
                                  {kCode - kSector, 2 * kSector},
                                  {kCode + kSector, 2 * kSector}})
                 : write_copy(b);
        ASSERT_EQ(start(b, copy.c_str()), ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(b.state().sectors, 1u)
            << "the first sector holds the image; out of order, split and "
               "wider than the flash";
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
        EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_OWN_RESTORE, 0u);
        EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
        if (!wide) {
            EXPECT_EQ(count_routine(b, 0xFF00), 1u);
            bool second = false;
            for (const Bytes& q : b.sent) {
                second = second ||
                         (q.size() == 13 && q[0] == 0x31 && q[7] == 0x10);
            }
            EXPECT_TRUE(second) << "the erase names the second sector";
        }
    }
}

CASE_ROW(module_lost, a_journal_that_cant_be_written_refuses_the_start, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ecuio_operation::journal_test_fail_at = 1;
    EXPECT_EQ(start(b), ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(std::string(ecuio_last_error_detail())
                  .rfind("the flash journal can't be written: ", 0),
              0u)
        << ecuio_last_error_detail();
    EXPECT_TRUE(b.files().empty());
    EXPECT_EQ(b.count(0x31), 0u) << "nothing sent";
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_CANCELED);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

TEST(SessionOperationTest, AJournalThatFailsPastTheFloorLeavesItUnfinished)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    bool struck = false;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (!struck && q[0] == 0x34) {
            struck = true;
            ecuio_operation::journal_test_fail_at = 1;
        }
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN)
        << "past the floor the write goes on: " << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished)
        << "the journal says what it last could";
}

CASE_ROW(module_lost, a_flash_closed_with_its_erase_out_needs_the_flash_again,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ecuio_operation_state_t v{};
    v.struct_size = sizeof v;
    b.while_out = [&](Bench& x) {
        const Bytes& q = x.sent.back();
        if (v.end == ECUIO_OPERATION_END_NONE && q.size() > 4 && q[0] == 0x31 &&
            q[2] == 0xFF && q[3] == 0x00) {
            ecuio_session_close(x.s);
            (void)ecuio_session_get_operation(x.s, &v);
        }
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    for (int i = 0;
         i < 4000 && v.end == ECUIO_OPERATION_END_NONE && !b.s->closed.load();
         ++i) {
        b.pass();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
}

CASE_ROW(module_lost, a_flash_closed_before_it_writes_says_nothing_was_written,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_session_close(b.s);
    const ecuio_operation_state_t v = b.state();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED);
    EXPECT_STREQ(v.words, "the session closed before the flash began "
                          "writing: nothing was written");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

TEST(SessionOperationTest, AFailedCheckWithNothingWrittenSaysSo)
{
    Flash fill = sim_flash();
    for (uint32_t i = 0; i < 2 * kSector; ++i) {
        fill.images[0].blob[i] = ecuio_sim_memory_fill(kCode + i);
    }
    Bench b;
    ecuio_sim_flash_faults f;
    f.check = true;
    arm(b, f);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(fill)));
    const std::string copy = write_copy(b);
    ASSERT_EQ(start(b, copy.c_str()), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 0u);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CHECK_FAILED);
    EXPECT_STREQ(v.words, "nothing was written, and the module's own check "
                          "failed: what it holds isn't the images, so flash "
                          "it without a copy");
    EXPECT_EQ(b.count(0x34), 0u);
    EXPECT_EQ(b.sent.back(), (Bytes{0x11, 0x01}));
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

CASE_ROW(module_lost, a_written_flash_whose_journal_cant_close_says_so, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (q.size() >= 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x01) {
            ecuio_operation::journal_test_fail_at = 1;
        }
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(std::string(v.words).rfind(
                  "written and checked, but the flash journal can't be "
                  "written: ",
                  0),
              0u)
        << v.words;
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
}

CASE_ROW(module_lost, a_dump_after_a_flash_counts_no_sectors, fixture)
{
    conversation_test::Made m = flash_made();
    const std::string dump = made().operations;
    m.operations =
        m.operations.substr(0, m.operations.size() - 1) + ", " + dump.substr(1);
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(m));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    ecuio_operation_request_t q = request(ECUIO_OPERATION_MAY_UNLOCK);
    q.operation = 1;
    ASSERT_EQ(ecuio_session_operation_start(b.s, &q, b.folder.str().c_str()),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 0u);
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_CANCELED);
}

CASE_ROW(module_lost,
         a_flash_reads_its_identifiers_in_extended_before_its_session, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    std::string at_erase;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (at_erase.empty() && q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF &&
            q[3] == 0x00) {
            at_erase = journal_file(b);
        }
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_IDENT_UNREAD, 0u);
    const auto at = [&](const Bytes& q) {
        return std::find(b.sent.begin(), b.sent.end(), q) - b.sent.begin();
    };
    const auto programming = at(Bytes{0x10, 0x02});
    EXPECT_LT(at(Bytes{0x22, 0xD2, 0x20}), programming);
    EXPECT_LT(at(Bytes{0x22, 0xD2, 0xFF}), programming)
        << "an identifier the module refuses goes unread";
    EXPECT_LT(programming, static_cast<std::ptrdiff_t>(b.sent.size()));
    EXPECT_NE(at_erase.find(hardware_line()), std::string::npos) << at_erase;
    EXPECT_EQ(at_erase.find("D2FF"), std::string::npos) << at_erase;
}

TEST(SessionOperationTest, AModuleLostPastTheFloorNeedsTheFlashAgain)
{
    CASE_ROWS_RUN(module_lost);
}

} // namespace
