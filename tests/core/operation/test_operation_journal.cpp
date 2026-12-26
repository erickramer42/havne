#include "../case_rows.h"
#include "../../dump_file_support.h"
#include "folder_files.h"
#include "operation/operation_journal.h"

#include <gtest/gtest.h>

#include <chrono>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <utility>

void fail_new_on_this_thread(unsigned long n);

namespace {
using dump_file_test::Folder;
using ecuio_operation::journal_judge;
using ecuio_operation::journal_found;
using ecuio_operation::journal_head;
using ecuio_operation::journal_mark;
using ecuio_operation::journal_path;
using ecuio_operation::journal_state;
using ecuio_operation::journal_view;
using ecuio_operation::journal_writer;

bool open(journal_writer& j, const std::string& folder, journal_head h,
          std::string* why, const journal_mark& first = journal_mark{})
{
    journal_view v;
    return j.claim(folder, h.rx, {}, &v, why) &&
           j.begin(std::move(h), why, first);
}

journal_mark writing()
{
    journal_mark m;
    m.state = journal_state::writing;
    return m;
}

void put(const std::string& path, const std::string& text)
{
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
}

journal_head head_of()
{
    journal_head h;
    h.operation = "flash-code";
    h.fingerprint = std::string(64, 'a');
    h.rx = 0x7E8;
    h.images = {std::string(64, 'b')};
    h.sectors = {{0x00080000, 4096}, {0x00081000, 4096}};
    h.utc = 1795000000;
    return h;
}

std::string read_all(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

bool flushed(const journal_writer& j)
{
    for (int i = 0; i < 500 && j.flushed() != j.posted() && !j.failed(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return j.flushed() == j.posted();
}

std::string legacy_journal(const std::string& op, const std::string& path)
{
    return "{\n"
           "  \"havne_journal\": 1,\n"
           "  \"state\": \"writing\",\n"
           "  \"operation\": " +
           op +
           ",\n"
           "  \"plugin\": \"" +
           std::string(64, 'a') +
           "\",\n"
           "  \"rx\": \"7E8\",\n"
           "  \"copy\": null,\n"
           "  \"path\": " +
           path +
           ",\n"
           "  \"utc\": 1795000000,\n"
           "  \"images\": [\"" +
           std::string(64, 'b') +
           "\"],\n"
           "  \"sectors\": [\n"
           "    {\"address\": \"00080000\", \"bytes\": 4096, "
           "\"written\": true},\n"
           "    {\"address\": \"00081000\", \"bytes\": 4096, "
           "\"written\": false}\n"
           "  ]\n"
           "}\n";
}

const char kOddText[] = "a\"b\\c\nd\x01"
                        "e\tf\r\x1f"
                        "g";

TEST(OperationJournalTest, AJournalTheEarlierWriterMadeReadsTheSame)
{
    Folder f;
    const std::string folder = f.path.u8string();
    const std::string at = journal_path(folder, 0x7E8);
    put(at, legacy_journal(
                "\"a\\\"b\\\\c\\u000Ad\\u0001e\\u0009f\\u000D\\u001Fg\"",
                "\"/x/a\\\"b\\\\c\\u000Ad\\u0001e\\u0009f\\u000D\\u001Fg\""));
    ecuio_operation::journal_record old;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(folder, 0x7E8, &old, &why),
              journal_found::unfinished)
        << why;
    EXPECT_EQ(old.head.operation, kOddText);
    EXPECT_EQ(old.head.path, std::string("/x/") + kOddText);
    EXPECT_EQ(old.mark.written, 1u);
    EXPECT_EQ(old.head.sectors.size(), 2u);

    journal_head h = head_of();
    h.operation = kOddText;
    h.path = std::string("/x/") + kOddText;
    journal_mark m = writing();
    m.written = 1;
    m.erased = 2;
    const std::string now = ecuio_operation::journal_text(h, m);
    EXPECT_NE(now.find("a\\\"b\\\\c\\nd\\u0001e\\tf\\r\\u001fg"),
              std::string::npos);
    put(at, now);
    ecuio_operation::journal_record again;
    ASSERT_EQ(ecuio_operation::journal_load(folder, 0x7E8, &again, &why),
              journal_found::unfinished)
        << why;
    EXPECT_EQ(again.head.operation, old.head.operation);
    EXPECT_EQ(again.head.path, old.head.path);
    EXPECT_EQ(again.head.fingerprint, old.head.fingerprint);
    EXPECT_EQ(again.head.images, old.head.images);
    EXPECT_EQ(again.head.utc, old.head.utc);
    EXPECT_EQ(again.mark.written, old.mark.written);
    EXPECT_EQ(ecuio_operation::journal_text(again.head, again.mark), now);
}

TEST(OperationJournalTest, TheTextNamesWhatTheFlashWrites)
{
    journal_mark m;
    m.state = journal_state::writing;
    m.written = 1;
    m.erased = 2;
    EXPECT_EQ(ecuio_operation::journal_text(head_of(), m),
              "{\n"
              "  \"havne_journal\": 1,\n"
              "  \"state\": \"writing\",\n"
              "  \"operation\": \"flash-code\",\n"
              "  \"plugin\": \"" +
                  std::string(64, 'a') +
                  "\",\n"
                  "  \"rx\": \"7E8\",\n"
                  "  \"copy\": null,\n"
                  "  \"utc\": 1795000000,\n"
                  "  \"erased\": 2,\n"
                  "  \"images\": [\"" +
                  std::string(64, 'b') +
                  "\"],\n"
                  "  \"sectors\": [\n"
                  "    {\"address\": \"00080000\", \"bytes\": 4096, "
                  "\"written\": true},\n"
                  "    {\"address\": \"00081000\", \"bytes\": 4096, "
                  "\"written\": false}\n"
                  "  ]\n"
                  "}\n");
    journal_head none = head_of();
    none.sectors.clear();
    const std::string t = ecuio_operation::journal_text(none, journal_mark{});
    EXPECT_NE(t.find("\"state\": \"ready\""), std::string::npos);
    EXPECT_NE(t.find("\"sectors\": []\n}"), std::string::npos);
}

CASE_ROWS(own_restore, Folder);

CASE_ROW(own_restore, it_is_written_ahead_and_reads_back_unfinished, f)
{
    const std::string folder = f.path.u8string();
    std::string why;
    EXPECT_EQ(journal_judge(folder, 0x7E8).found, journal_found::none);
    journal_writer j;
    ASSERT_TRUE(open(j, folder, head_of(), &why)) << why;
    const std::string path = ecuio_operation::journal_path(folder, 0x7E8);
    EXPECT_NE(read_all(path).find("\"state\": \"ready\""), std::string::npos)
        << "on the disk before the start returns";
    EXPECT_EQ(journal_judge(folder, 0x7E8).found, journal_found::none)
        << "a journal still ready began no write";

    journal_mark m;
    m.state = journal_state::writing;
    j.post(m);
    ASSERT_TRUE(flushed(j));
    const journal_view unfinished = journal_judge(folder, 0x7E8);
    EXPECT_EQ(unfinished.found, journal_found::unfinished);
    EXPECT_EQ(unfinished.why, "the flash journal 000007E8.havnejournal says a flash of "
                   "this module didn't finish: the module may be mid-flash");
    EXPECT_EQ(journal_judge(folder, 0x7E9).found, journal_found::none)
        << "a journal is its module's";

    m.written = 2;
    m.erased = 2;
    j.post(m);
    ASSERT_TRUE(flushed(j));
    const std::string text = read_all(path);
    EXPECT_EQ(text.find("\"written\": false"), std::string::npos);
    j.close(false);
    EXPECT_EQ(journal_judge(folder, 0x7E8).found, journal_found::unfinished)
        << "a close past the floor keeps it";

    journal_writer again;
    EXPECT_FALSE(open(again, folder, head_of(), &why))
        << "a new flash never writes over it";
    again.close(true);
    EXPECT_EQ(journal_judge(folder, 0x7E8).found, journal_found::unfinished);
    ASSERT_TRUE(open(again, folder, head_of(), &why, writing())) << why;
    again.close(true);
    EXPECT_EQ(journal_judge(folder, 0x7E8).found, journal_found::unfinished)
        << "a recovery's close keeps the module part-written";
}

CASE_ROW(own_restore, a_failed_write_is_told, f)
{
    const std::string folder = f.path.u8string();
    std::string why;
    ecuio_operation::journal_test_fail_at = 1;
    journal_writer refused;
    EXPECT_FALSE(open(refused, folder, head_of(), &why));
    EXPECT_EQ(why.rfind("the flash journal can't be written: ", 0), 0u) << why;
    EXPECT_EQ(journal_judge(folder, 0x7E8).found, journal_found::none);

    journal_writer j;
    ASSERT_TRUE(open(j, folder, head_of(), &why)) << why;
    ecuio_operation::journal_test_fail_at = 2;
    journal_mark m;
    m.state = journal_state::writing;
    j.post(m);
    EXPECT_FALSE(flushed(j));
    EXPECT_TRUE(j.failed());
    EXPECT_EQ(std::string(j.words()).rfind("the flash journal can't be "
                                           "written: ",
                                           0),
              0u);
    j.close(true);

    journal_writer none;
    EXPECT_FALSE(open(none, folder + "/no-such-folder", head_of(), &why));
}

CASE_ROW(own_restore, a_journal_no_havne_reads_is_taken_as_mid_flash, f)
{
    const std::string folder = f.path.u8string();
    const std::string path = ecuio_operation::journal_path(folder, 0x7E8);
    for (const char* text :
         {"not json", "{\"havne_journal\": 2, \"state\": \"ready\"}",
          "{\"state\": \"ready\"}", "[1]",
          "{\"havne_journal\": 1, \"state\": 3}"}) {
        put(path, text);
        const journal_view v = journal_judge(folder, 0x7E8);
        EXPECT_EQ(v.found, journal_found::failed) << text;
        EXPECT_EQ(v.why, "the flash journal 000007E8.havnejournal isn't one "
                       "this Havne reads: the module may be mid-flash");
    }
    std::ofstream(path, std::ios::binary | std::ios::trunc)
        << "{\"havne_journal\": 1, \"state\": \"done\"}";
    EXPECT_EQ(journal_judge(folder, 0x7E8).found, journal_found::none);
}

CASE_ROW(own_restore, a_second_past_its_bound_doesnt_read, f)
{
    const std::string folder = f.path.u8string();
    const std::string path = ecuio_operation::journal_path(folder, 0x7E8);
    journal_mark m;
    m.state = journal_state::writing;
    const std::string plain = ecuio_operation::journal_text(head_of(), m);
    const std::string utc = "1795000000";
    const std::string past = "9223372036854775808";
    std::string text = plain;
    text.replace(text.find(utc), utc.size(), past);
    std::ofstream(path, std::ios::binary) << text;
    ecuio_operation::journal_record j;
    std::string why;
    EXPECT_EQ(ecuio_operation::journal_load(folder, 0x7E8, &j, &why),
              journal_found::failed);
}

CASE_ROW(own_restore, a_restores_source_reads_back_and_an_odd_one_doesnt, f)
{
    const std::string folder = f.path.u8string();
    const std::string path = ecuio_operation::journal_path(folder, 0x7E8);
    journal_mark m;
    m.state = journal_state::writing;
    for (const bool raw : {false, true}) {
        journal_head h = head_of();
        h.restore = raw ? std::string(64, 'c') : "back.havnedump";
        h.raw = raw;
        std::ofstream(path, std::ios::binary)
            << ecuio_operation::journal_text(h, m);
        ecuio_operation::journal_record j;
        std::string why;
        ASSERT_EQ(ecuio_operation::journal_load(folder, 0x7E8, &j, &why),
                  journal_found::unfinished)
            << why;
        EXPECT_EQ(j.head.restore, h.restore);
        EXPECT_EQ(j.head.raw, raw);
    }
    const std::string plain = ecuio_operation::journal_text(head_of(), m);
    const std::string at = ",\n  \"utc\"";
    for (const char* odd :
         {"[]", "{}", "{\"copy\": \"\"}", "{\"copy\": 1}",
          "{\"copy\": \"a\", \"raw\": \"b\"}", "{\"name\": \"a\"}"}) {
        std::string text = plain;
        text.insert(text.find(at), std::string(",\n  \"restore\": ") + odd);
        std::ofstream(path, std::ios::binary) << text;
        ecuio_operation::journal_record j;
        std::string why;
        EXPECT_EQ(ecuio_operation::journal_load(folder, 0x7E8, &j, &why),
                  journal_found::failed)
            << odd;
    }
}

CASE_ROW(own_restore, an_own_restore_reads_back_and_an_odd_one_doesnt, f)
{
    const std::string folder = f.path.u8string();
    const std::string path = ecuio_operation::journal_path(folder, 0x7E8);
    journal_mark m;
    m.state = journal_state::writing;
    for (const std::string& own : {std::string(), std::string(64, 'a')}) {
        journal_head h = head_of();
        h.own_restore = true;
        h.own = own;
        std::ofstream(path, std::ios::binary)
            << ecuio_operation::journal_text(h, m);
        ecuio_operation::journal_record j;
        std::string why;
        ASSERT_EQ(ecuio_operation::journal_load(folder, 0x7E8, &j, &why),
                  journal_found::unfinished)
            << why;
        EXPECT_TRUE(j.head.own_restore);
        EXPECT_EQ(j.head.own, own);
    }
    const std::string plain = ecuio_operation::journal_text(head_of(), m);
    EXPECT_EQ(plain.find("\"own\""), std::string::npos);
    const std::string at = ",\n  \"utc\"";
    for (const std::string& odd :
         {std::string("[]"), std::string("\"\""),
          "{\"sha256\": \"" + std::string(63, 'a') + "\"}",
          "{\"sha256\": \"" + std::string(64, 'A') + "\"}",
          "{\"sha256\": \"" + std::string(64, 'a') + "\", \"x\": 1}",
          std::string("{\"file\": \"a\"}")}) {
        std::string text = plain;
        text.insert(text.find(at), ",\n  \"own\": " + odd);
        std::ofstream(path, std::ios::binary) << text;
        ecuio_operation::journal_record j;
        std::string why;
        EXPECT_EQ(ecuio_operation::journal_load(folder, 0x7E8, &j, &why),
                  journal_found::failed)
            << odd;
    }
}

CASE_ROW(own_restore, the_modules_identifiers_read_back_and_odd_ones_dont, f)
{
    const std::string folder = f.path.u8string();
    const std::string path = ecuio_operation::journal_path(folder, 0x7E8);
    journal_mark m;
    m.state = journal_state::writing;
    m.ident_count = 2;
    m.idents[0].did = 0xD220;
    m.idents[0].role = ECUIO_DUMP_ROLE_HARDWARE;
    m.idents[0].size = 2;
    m.idents[0].value[0] = 0x0A;
    m.idents[0].value[1] = 0xF1;
    m.idents[1].did = 0xD221;
    m.idents[1].role = ECUIO_DUMP_ROLE_BASE;
    m.idents[1].size = 1;
    m.idents[1].value[0] = 0x42;
    const std::string text = ecuio_operation::journal_text(head_of(), m);
    EXPECT_NE(text.find("\"ident\": [\n"
                        "    {\"did\": \"D220\", \"role\": \"hardware\", "
                        "\"hex\": \"0AF1\"},\n"
                        "    {\"did\": \"D221\", \"role\": \"base\", "
                        "\"hex\": \"42\"}\n  ]"),
              std::string::npos)
        << text;
    std::ofstream(path, std::ios::binary) << text;
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(folder, 0x7E8, &j, &why),
              journal_found::unfinished)
        << why;
    ASSERT_EQ(j.mark.ident_count, 2u);
    EXPECT_EQ(j.mark.idents[0].did, 0xD220u);
    EXPECT_EQ(j.mark.idents[0].role, ECUIO_DUMP_ROLE_HARDWARE);
    EXPECT_EQ(j.mark.idents[0].size, 2u);
    EXPECT_EQ(j.mark.idents[0].value[1], 0xF1u);
    EXPECT_EQ(j.mark.idents[1].role, ECUIO_DUMP_ROLE_BASE);
    EXPECT_EQ(j.mark.idents[1].value[0], 0x42u);
    EXPECT_EQ(
        ecuio_operation::journal_text(head_of(), journal_mark{}).find("ident"),
        std::string::npos)
        << "none read, none written";

    const std::string plain = ecuio_operation::journal_text(head_of(), [] {
        journal_mark w;
        w.state = journal_state::writing;
        return w;
    }());
    const std::string at = ",\n  \"images\"";
    for (const char* odd :
         {"{}", "[1]", "[{\"did\": \"D220\", \"role\": \"hardware\"}]",
          "[{\"did\": \"D220\", \"role\": \"os\", \"hex\": \"00\"}]",
          "[{\"did\": \"D220\", \"role\": \"hardware\", \"hex\": \"0\"}]",
          "[{\"did\": \"D220\", \"role\": \"hardware\", \"hex\": \"0G\"}]",
          "[{\"did\": \"D2200\", \"role\": \"hardware\", \"hex\": \"00\"}]"}) {
        std::string odd_text = plain;
        odd_text.insert(odd_text.find(at),
                        std::string(",\n  \"ident\": ") + odd);
        std::ofstream(path, std::ios::binary) << odd_text;
        ecuio_operation::journal_record k;
        EXPECT_EQ(ecuio_operation::journal_load(folder, 0x7E8, &k, &why),
                  journal_found::failed)
            << odd;
    }
}

CASE_ROW(own_restore, a_state_it_doesnt_know_refuses_the_next_flash, f)
{
    const std::string folder = f.path.u8string();
    std::ofstream(journal_path(folder, 0x7E8), std::ios::binary)
        << R"({"havne_journal": 1, "state": "erasing"})";
    const journal_view v = journal_judge(folder, 0x7E8);
    EXPECT_EQ(v.found, journal_found::failed);
    EXPECT_EQ(v.why, "the flash journal 000007E8.havnejournal isn't one this "
                   "Havne reads: the module may be mid-flash");
}

CASE_ROW(own_restore, a_closed_writers_later_remove_keeps_the_file, f)
{
    const std::string folder = f.path.u8string();
    std::string why;
    journal_writer j;
    ASSERT_TRUE(open(j, folder, head_of(), &why)) << why;
    j.close(false);
    j.close(true);
    EXPECT_EQ(journal_judge(folder, 0x7E8).found, journal_found::none);
    EXPECT_TRUE(std::ifstream(journal_path(folder, 0x7E8)).good());
}

CASE_ROW(own_restore, an_open_that_fails_never_removes_a_journal_left_writing,
         folder)
{
    journal_mark m;
    m.state = journal_state::writing;
    m.erased = 1;
    const std::string path = journal_path(folder.str(), 0x7E8);
    const std::string text = ecuio_operation::journal_text(head_of(), m);
    bool refused = false;
    bool opened = false;
    for (unsigned long n = 1; n < 400 && !opened; ++n) {
        std::ofstream(path, std::ios::binary) << text;
        journal_writer j;
        std::string why;
        const std::string dir = folder.str();
        journal_head h = head_of();
        fail_new_on_this_thread(n);
        opened = open(j, dir, std::move(h), &why, m);
        fail_new_on_this_thread(0);
        refused = refused || !opened;
        EXPECT_EQ(read_all(path), text) << "allocation " << n << ": " << why;
        j.close(false);
    }
    EXPECT_TRUE(refused);
    EXPECT_TRUE(opened);
}

CASE_ROW(own_restore, a_claim_out_of_memory_says_so, folder)
{
    journal_writer j;
    journal_view v;
    std::string why;
    const std::string dir = folder.str();
    fail_new_on_this_thread(1);
    const bool claimed = j.claim(dir, 0x7E8, {}, &v, &why);
    fail_new_on_this_thread(0);
    EXPECT_FALSE(claimed);
    EXPECT_EQ(j.refused(), ECUIO_ERR_OUT_OF_MEMORY);
    EXPECT_EQ(why, "out of memory");
}

CASE_ROW(own_restore, a_finished_flashs_journal_is_removed_and_none_is_carried,
         f)
{
    const std::string folder = f.path.u8string();
    const std::string path = journal_path(folder, 0x7E8);
    std::string why;
    journal_writer j;
    ASSERT_TRUE(open(j, folder, head_of(), &why)) << why;
    journal_mark done;
    done.state = journal_state::done;
    j.post(done);
    ASSERT_TRUE(flushed(j));
    j.close(true);
    EXPECT_FALSE(std::ifstream(path).good());
    EXPECT_EQ(journal_judge(folder, 0x7E8).found, journal_found::none);
}

CASE_ROW(own_restore, the_file_stamp_reads_back_and_an_odd_one_doesnt, f)
{
    const std::string folder = f.path.u8string();
    const std::string path = journal_path(folder, 0x7E8);
    journal_head h = head_of();
    h.file_bytes = 4096;
    h.file_modified = 1795000000;
    const std::string good = ecuio_operation::journal_text(h, writing());
    put(path, good);
    const journal_view v = ecuio_operation::journal_judge(folder, 0x7E8);
    ASSERT_EQ(v.found, journal_found::unfinished) << v.why;
    EXPECT_EQ(v.record.head.file_bytes, h.file_bytes);
    EXPECT_EQ(v.record.head.file_modified, h.file_modified);

    const size_t at = good.find("\"file\": ");
    ASSERT_NE(at, std::string::npos);
    const size_t end = good.find(",\n", at);
    for (const char* odd :
         {"\"file\": 3", "\"file\": {}",
          "\"file\": {\"bytes\": 0, \"modified_us\": 1}",
          "\"file\": {\"bytes\": 1}",
          "\"file\": {\"bytes\": \"a\", \"modified_us\": 1}"}) {
        std::string text = good;
        text.replace(at, end - at, odd);
        put(path, text);
        EXPECT_EQ(ecuio_operation::journal_judge(folder, 0x7E8).found,
                  journal_found::failed)
            << odd;
    }
}

CASE_ROW(own_restore, the_map_a_flash_names_reads_back_and_an_odd_one_fails, f)
{
    const std::string folder = f.path.u8string();
    const std::string path = journal_path(folder, 0x7E8);
    journal_head h = head_of();
    h.map = "map-a";
    const std::string good = ecuio_operation::journal_text(h, writing());
    put(path, good);
    journal_view v = ecuio_operation::journal_judge(folder, 0x7E8);
    ASSERT_EQ(v.found, journal_found::unfinished) << v.why;
    EXPECT_EQ(v.record.head.map, "map-a");
    const size_t at = good.find("\"map\": \"map-a\"");
    ASSERT_NE(at, std::string::npos);
    for (const char* odd :
         {"\"map\": 7", "\"map\": \"a b\"", "\"map\": \"\""}) {
        std::string text = good;
        text.replace(at, std::string("\"map\": \"map-a\"").size(), odd);
        put(path, text);
        EXPECT_EQ(ecuio_operation::journal_judge(folder, 0x7E8).found,
                  journal_found::failed)
            << odd;
    }
}

CASE_ROW(own_restore, the_raw_files_path_reads_back, f)
{
    const std::string folder = f.path.u8string();
    journal_head h = head_of();
    h.path = "C:\\bench\\a \"b\".bin";
    std::ofstream(journal_path(folder, 0x7E8), std::ios::binary)
        << ecuio_operation::journal_text(h, writing());
    journal_view v = ecuio_operation::journal_judge(folder, 0x7E8);
    ASSERT_EQ(v.found, journal_found::unfinished) << v.why;
    EXPECT_EQ(v.record.head.path, h.path);
    std::string text = ecuio_operation::journal_text(h, writing());
    const size_t at = text.find("\"path\": \"");
    ASSERT_NE(at, std::string::npos);
    text.replace(at, text.find(",\n", at) - at, "\"path\": 7");
    std::ofstream(journal_path(folder, 0x7E8),
                  std::ios::binary | std::ios::trunc)
        << text;
    EXPECT_EQ(ecuio_operation::journal_judge(folder, 0x7E8).found,
              journal_found::failed);
}

std::string g_claimed_path;

void another_writers_journal()
{
    put(g_claimed_path, ecuio_operation::journal_text(head_of(), writing()));
}

CASE_ROW(own_restore, the_journals_are_judged_under_the_claim, f)
{
    const std::string folder = f.path.u8string();
    g_claimed_path = journal_path(folder, 0x7E8);
    ecuio_operation::journal_test_claimed = another_writers_journal;
    journal_writer j;
    journal_view v;
    std::string why;
    const bool claimed = j.claim(folder, 0x7E8, {}, &v, &why);
    ecuio_operation::journal_test_claimed = nullptr;
    ASSERT_TRUE(claimed) << why;
    EXPECT_EQ(v.found, journal_found::unfinished)
        << "a journal written just before the claim is seen under it";
    const std::string before = read_all(g_claimed_path);
    EXPECT_FALSE(j.begin(head_of(), &why));
    EXPECT_EQ(read_all(g_claimed_path), before);
}

CASE_ROW(own_restore, a_writer_that_never_claimed_removes_nothing, f)
{
    const std::string folder = f.path.u8string();
    const std::string path = journal_path(folder, 0x7E8);
    std::string why;
    journal_writer holder;
    ASSERT_TRUE(open(holder, folder, head_of(), &why)) << why;
    journal_writer late;
    journal_view v;
    EXPECT_FALSE(late.claim(folder, 0x7E8, {}, &v, &why));
    EXPECT_EQ(late.refused(), ECUIO_ERR_IN_USE);
    EXPECT_FALSE(late.begin(head_of(), &why));
    late.close(true);
    EXPECT_TRUE(std::ifstream(path).good())
        << "the journal is its claim's holder's";
    holder.close(true);
    EXPECT_FALSE(std::ifstream(path).good());
}
} // namespace

TEST(OperationJournalTest, AnOwnRestoreReadsBackAndAnOddOneDoesnt)
{
    CASE_ROWS_RUN(own_restore);
}

TEST(OperationJournalTest, TheUnreadVinsJournalMovesUnderTheVinReadAfter)
{
    using ecuio_operation::journal_began;
    using ecuio_operation::journal_placed;
    constexpr char kVin[] = "ZZZFAKE11M0000001";
    journal_mark done;
    done.state = journal_state::done;
    done.ended = 1795000100;
    const journal_head two = head_of();
    journal_head one = head_of();
    one.sectors.resize(1);
    journal_head wide = head_of();
    wide.sectors = {{0x00080000, 8192}};
    journal_head named = head_of();
    named.vin = "ZZZFAKE11M0000002";
    journal_head newer = head_of();
    newer.utc += 60;
    journal_head again = head_of();
    again.recoveries = 1;
    journal_head twice = head_of();
    twice.recoveries = 2;
    const journal_began began{two.utc, 0};
    const struct {
        const char* what;
        journal_head moving;
        journal_mark mark;
        const journal_head* own;
        journal_mark own_mark;
        journal_began began;
        journal_placed got;
    } rows[] = {
        {"none of its own",
         two,
         writing(),
         nullptr,
         {},
         began,
         journal_placed::moved},
        {"another run's",
         two,
         writing(),
         nullptr,
         {},
         {two.utc + 1, 0},
         journal_placed::kept},
        {"this session's later run, stopped before its floor",
         again,
         writing(),
         nullptr,
         {},
         began,
         journal_placed::moved},
        {"another session's recovery of it",
         twice,
         writing(),
         nullptr,
         {},
         began,
         journal_placed::kept},
        {"a recovery before this session's",
         two,
         writing(),
         nullptr,
         {},
         {two.utc, 1},
         journal_placed::kept},
        {"a VIN in it",
         named,
         writing(),
         nullptr,
         {},
         began,
         journal_placed::kept},
        {"its own done", two, writing(), &two, done, began,
         journal_placed::moved},
        {"its own newer", two, done, &newer, done, began, journal_placed::kept},
        {"its own unfinished, written whole over", two, done, &two, writing(),
         began, journal_placed::moved},
        {"its own unfinished, this one unfinished", two, writing(), &two,
         writing(), began, journal_placed::kept},
        {"its own unfinished over more sectors", one, done, &two, writing(),
         began, journal_placed::kept},
        {"its own unfinished over a longer sector", two, done, &wide, writing(),
         began, journal_placed::kept},
    };
    const std::string key = ecuio_operation::journal_key(kVin);
    for (const auto& row : rows) {
        SCOPED_TRACE(row.what);
        const Folder f;
        const std::string folder = f.path.u8string();
        const std::string unread = journal_path(folder, 0x7E8);
        const std::string mine = journal_path(folder, 0x7E8, key);
        put(unread, ecuio_operation::journal_text(row.moving, row.mark));
        std::string before;
        if (row.own != nullptr) {
            journal_head h = *row.own;
            h.vin = kVin;
            before = ecuio_operation::journal_text(h, row.own_mark);
            put(mine, before);
        }
        EXPECT_EQ(
            ecuio_operation::journal_place(folder, 0x7E8, kVin, row.began, 1),
            row.got);
        if (row.got == journal_placed::kept) {
            EXPECT_EQ(read_all(unread),
                      ecuio_operation::journal_text(row.moving, row.mark));
            EXPECT_EQ(read_all(mine), before);
            continue;
        }
        EXPECT_FALSE(std::ifstream(unread).good());
        ecuio_operation::journal_record j;
        ASSERT_TRUE(
            ecuio_operation::journal_read_any(read_all(mine), 0x7E8, key, &j));
        EXPECT_EQ(j.head.vin, kVin);
        EXPECT_EQ(j.mark.state, row.mark.state);
        EXPECT_EQ(j.head.sectors.size(), row.moving.sectors.size());
    }
    const Folder f;
    const std::string folder = f.path.u8string();
    EXPECT_EQ(ecuio_operation::journal_place(folder, 0x7E8, kVin, began, 0),
              journal_placed::none);
    put(journal_path(folder, 0x7E8), ecuio_operation::journal_text(two, done));
    put(journal_path(folder, 0x7E8, key), "{\"havne_journal\": 1}");
    EXPECT_EQ(ecuio_operation::journal_place(folder, 0x7E8, kVin, began, 0),
              journal_placed::kept)
        << "its own unreadable";
    EXPECT_EQ(read_all(journal_path(folder, 0x7E8, key)),
              "{\"havne_journal\": 1}");
}

TEST(OperationJournalTest, AJournalEitherOfWhoseLocksIsHeldStaysWhereItIs)
{
    constexpr char kVin[] = "ZZZFAKE11M0000001";
    const journal_head h = head_of();
    const std::string key = ecuio_operation::journal_key(kVin);
    for (const bool unread : {true, false}) {
        SCOPED_TRACE(unread ? "the unread VIN's lock" : "the car's lock");
        const Folder f;
        const std::string folder = f.path.u8string();
        put(journal_path(folder, 0x7E8),
            ecuio_operation::journal_text(h, writing()));
        ecuio_files::file_lock other;
        std::string why;
        ASSERT_EQ(ecuio_files::lock_file(
                      journal_path(folder, 0x7E8, unread ? "" : key) + ".lock",
                      0, &other, &why),
                  ecuio_files::lock_got::locked)
            << why;
        EXPECT_EQ(
            ecuio_operation::journal_place(folder, 0x7E8, kVin, {h.utc, 0}, 0),
            ecuio_operation::journal_placed::kept);
        EXPECT_EQ(read_all(journal_path(folder, 0x7E8)),
                  ecuio_operation::journal_text(h, writing()));
        EXPECT_FALSE(std::ifstream(journal_path(folder, 0x7E8, key)).good());
    }
}
