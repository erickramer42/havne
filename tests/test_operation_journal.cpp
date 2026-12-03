#include "case_rows.h"
#include "dump_file_support.h"
#include "operation_journal.h"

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
using ecuio_operation::journal_find;
using ecuio_operation::journal_found;
using ecuio_operation::journal_head;
using ecuio_operation::journal_mark;
using ecuio_operation::journal_path;
using ecuio_operation::journal_state;
using ecuio_operation::journal_vehicle_of;
using ecuio_operation::journal_view;
using ecuio_operation::journal_writer;

const uint64_t kCar = journal_vehicle_of("ZZZFAKE11M0000001");
const uint64_t kOther = journal_vehicle_of("ZZZFAKE11M0000002");

bool open(journal_writer& j, const std::string& folder, journal_head h,
          std::string* why, const journal_mark& first = journal_mark{})
{
    journal_view v;
    return j.claim(folder, h.rx, h.vehicle, &v, why) &&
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
    h.copy = "copy.havnedump";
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

TEST(OperationJournalTest, TheTextNamesWhatTheFlashWrites)
{
    journal_mark m;
    m.state = journal_state::writing;
    m.written = 1;
    m.erased = 2;
    EXPECT_EQ(ecuio_operation::journal_text(head_of(), m),
              "{\n"
              "  \"havne_journal\": 2,\n"
              "  \"state\": \"writing\",\n"
              "  \"operation\": \"flash-code\",\n"
              "  \"plugin\": \"" +
                  std::string(64, 'a') +
                  "\",\n"
                  "  \"rx\": \"7E8\",\n"
                  "  \"vehicle\": null,\n"
                  "  \"copy\": \"copy.havnedump\",\n"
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
    none.copy.clear();
    none.sectors.clear();
    const std::string t = ecuio_operation::journal_text(none, journal_mark{});
    EXPECT_NE(t.find("\"copy\": null"), std::string::npos);
    EXPECT_NE(t.find("\"state\": \"ready\""), std::string::npos);
    EXPECT_NE(t.find("\"sectors\": []\n}"), std::string::npos);
}

CASE_ROWS(own_restore, Folder);

CASE_ROW(own_restore, it_is_written_ahead_and_reads_back_unfinished, f)
{
    const std::string folder = f.path.u8string();
    std::string why;
    EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::none);
    journal_writer j;
    ASSERT_TRUE(open(j, folder, head_of(), &why)) << why;
    const std::string path = ecuio_operation::journal_path(folder, 0x7E8);
    EXPECT_NE(read_all(path).find("\"state\": \"ready\""), std::string::npos)
        << "on the disk before the start returns";
    EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::none)
        << "a journal still ready began no write";

    journal_mark m;
    m.state = journal_state::writing;
    j.post(m);
    ASSERT_TRUE(flushed(j));
    EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::unfinished);
    EXPECT_EQ(why, "the flash journal 000007E8-0000000000000000.havnejournal "
                   "says a flash of this module didn't "
                   "finish: the module may be mid-flash");
    EXPECT_EQ(journal_find(folder, 0x7E9, &why), journal_found::none)
        << "a journal is its module's";

    m.written = 2;
    m.erased = 2;
    j.post(m);
    ASSERT_TRUE(flushed(j));
    const std::string text = read_all(path);
    EXPECT_EQ(text.find("\"written\": false"), std::string::npos);
    j.close(false);
    EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::unfinished)
        << "a close past the floor keeps it";

    journal_writer again;
    EXPECT_FALSE(open(again, folder, head_of(), &why))
        << "a new flash never writes over it";
    again.close(true);
    EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::unfinished);
    ASSERT_TRUE(open(again, folder, head_of(), &why, writing())) << why;
    again.close(true);
    EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::none)
        << "a recovery's journal with nothing flashed before goes with it";
}

CASE_ROW(own_restore, a_failed_write_is_told, f)
{
    const std::string folder = f.path.u8string();
    std::string why;
    ecuio_operation::journal_test_fail_at = 1;
    journal_writer refused;
    EXPECT_FALSE(open(refused, folder, head_of(), &why));
    EXPECT_EQ(why.rfind("the flash journal can't be written: ", 0), 0u) << why;
    EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::none);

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
         {"not json", "{\"havne_journal\": 3, \"state\": \"ready\"}",
          "{\"havne_journal\": 1, \"state\": \"done\"}",
          "{\"havne_journal\": 2, \"state\": \"ready\"}",
          "{\"havne_journal\": 2, \"state\": \"done\", \"vehicle\": \"\"}",
          "{\"havne_journal\": 2, \"state\": \"ready\", \"vehicle\": null, "
          "\"flashed\": \"1\"}",
          "{\"state\": \"ready\"}", "[1]",
          "{\"havne_journal\": 2, \"state\": 3}"}) {
        put(path, text);
        std::string why;
        EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::failed)
            << text;
        EXPECT_EQ(why,
                  "the flash journal 000007E8-0000000000000000.havnejournal "
                  "isn't one this Havne reads: the "
                  "module may be mid-flash");
    }
    std::ofstream(path, std::ios::binary | std::ios::trunc)
        << "{\"havne_journal\": 2, \"state\": \"done\", \"vehicle\": null}";
    std::string why;
    EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::none);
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
        << R"({"havne_journal": 2, "state": "erasing", "vehicle": null})";
    std::string why;
    EXPECT_EQ(journal_find(folder, 0x7E8, &why), journal_found::failed);
    EXPECT_EQ(why, "the flash journal 000007E8-0000000000000000.havnejournal "
                   "isn't one this Havne reads: the "
                   "module may be mid-flash");
}

CASE_ROW(own_restore, a_closed_writers_later_remove_keeps_the_file, f)
{
    const std::string folder = f.path.u8string();
    std::string why;
    journal_writer j;
    ASSERT_TRUE(open(j, folder, head_of(), &why)) << why;
    j.close(false);
    j.close(true);
    std::string found;
    EXPECT_EQ(journal_find(folder, 0x7E8, &found), journal_found::none);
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

journal_head head_for(uint64_t vehicle)
{
    journal_head h = head_of();
    h.vehicle = vehicle;
    return h;
}

CASE_ROW(own_restore, a_journal_is_one_cars, f)
{
    const std::string folder = f.path.u8string();
    put(journal_path(folder, 0x7E8, kCar),
        ecuio_operation::journal_text(head_for(kCar), writing()));
    journal_view own = ecuio_operation::journal_judge(folder, 0x7E8, kCar);
    EXPECT_EQ(own.found, journal_found::unfinished);
    EXPECT_EQ(own.record.head.vehicle, kCar);
    EXPECT_FALSE(own.another);
    const journal_view other =
        ecuio_operation::journal_judge(folder, 0x7E8, kOther);
    EXPECT_EQ(other.found, journal_found::none) << other.why;
    EXPECT_TRUE(other.another);
    EXPECT_EQ(other.another_vehicle, kCar);
    EXPECT_EQ(ecuio_operation::journal_car(kCar).size(), 12u);
    const journal_view unread =
        ecuio_operation::journal_judge(folder, 0x7E8, 0);
    EXPECT_EQ(unread.found, journal_found::unfinished)
        << "no VIN rules no journal out";
    ASSERT_EQ(unread.holder_count, 1u);
    EXPECT_EQ(unread.holders[0], kCar);
    EXPECT_FALSE(unread.sticky);

    put(journal_path(folder, 0x7E8, kOther),
        ecuio_operation::journal_text(head_for(kOther), writing()));
    EXPECT_EQ(
        ecuio_operation::journal_judge(folder, 0x7E8, kCar).record.head.vehicle,
        kCar);
    const journal_view both = ecuio_operation::journal_judge(folder, 0x7E8, 0);
    EXPECT_EQ(both.found, journal_found::failed);
    EXPECT_EQ(both.why, "the folder holds unfinished flashes of the module at "
                        "this address from more than one car: this car's VIN "
                        "tells which is its own");
    EXPECT_EQ(both.holder_count, 2u);

    put(journal_path(folder, 0x7E8, kOther),
        ecuio_operation::journal_text(head_for(kCar), writing()));
    EXPECT_EQ(ecuio_operation::journal_judge(folder, 0x7E8, kOther).found,
              journal_found::failed)
        << "a journal under another car's name is no car's";
}

CASE_ROW(own_restore, a_journal_of_no_named_car_bears_on_every_car, f)
{
    const std::string folder = f.path.u8string();
    put(journal_path(folder, 0x7E8),
        ecuio_operation::journal_text(head_of(), writing()));
    const journal_view v = ecuio_operation::journal_judge(folder, 0x7E8, kCar);
    EXPECT_EQ(v.found, journal_found::unfinished);
    EXPECT_TRUE(v.sticky);
    EXPECT_FALSE(v.another);
}

CASE_ROW(own_restore, an_older_havnes_journal_is_refused_in_words, f)
{
    const std::string folder = f.path.u8string();
    const std::string old = folder + "/000007E8.havnejournal";
    const std::string head =
        "the flash journal 000007E8.havnejournal is an older Havne's and "
        "names no car: ";
    put(old, R"({"havne_journal": 1, "state": "writing"})");
    journal_view v = ecuio_operation::journal_judge(folder, 0x7E8, kCar);
    EXPECT_EQ(v.found, journal_found::failed);
    EXPECT_EQ(v.why, head + "recover the module with the Havne that wrote it");
    EXPECT_TRUE(v.sticky);
    EXPECT_LT(v.why.size(), sizeof ecuio_module_recovery_t().words);
    for (const char* rest : {"ready", "done"}) {
        put(old, std::string(R"({"havne_journal": 1, "utc": 5, "state": ")") +
                     rest + "\"}");
        v = ecuio_operation::journal_judge(folder, 0x7E8, kCar);
        EXPECT_EQ(v.found, journal_found::none) << rest;
        EXPECT_TRUE(v.outdated) << rest;
        EXPECT_EQ(v.flashed, 0) << "its last flash is no car's";
        EXPECT_EQ(v.why,
                  head + "remove it, then copy the module's memory again");
    }
    put(old, ecuio_operation::journal_text(head_of(), writing()));
    v = ecuio_operation::journal_judge(folder, 0x7E8, 0);
    EXPECT_EQ(v.found, journal_found::failed);
    EXPECT_EQ(v.why, "the flash journal 000007E8.havnejournal isn't one this "
                     "Havne reads: the module may be mid-flash");
}

CASE_ROW(own_restore, the_last_whole_flash_outlives_the_journals_after_it, f)
{
    const std::string folder = f.path.u8string();
    const std::string path = journal_path(folder, 0x7E8, kCar);
    std::string why;
    journal_writer j;
    ASSERT_TRUE(open(j, folder, head_for(kCar), &why)) << why;
    journal_mark done;
    done.state = journal_state::done;
    j.post(done);
    ASSERT_TRUE(flushed(j));
    j.close(false);
    const int64_t last =
        ecuio_operation::journal_judge(folder, 0x7E8, kCar).flashed;
    ASSERT_GT(last, 0);
    EXPECT_EQ(ecuio_operation::journal_judge(folder, 0x7E8, kOther).flashed, 0)
        << "a car's last flash is its own";
    EXPECT_EQ(ecuio_operation::journal_judge(folder, 0x7E8, 0).flashed, last);
    const std::string kept = "\"flashed\": " + std::to_string(last);

    ASSERT_TRUE(open(j, folder, head_for(kCar), &why)) << why;
    EXPECT_NE(read_all(path).find(kept), std::string::npos)
        << "a start keeps it in the journal it writes";
    j.close(true);
    EXPECT_NE(read_all(path).find(kept), std::string::npos)
        << "a start that fails removes no last flash";

    ASSERT_TRUE(open(j, folder, head_for(kCar), &why)) << why;
    j.post(writing());
    ASSERT_TRUE(flushed(j));
    j.close(true);
    const std::string rest = read_all(path);
    EXPECT_NE(rest.find(kept), std::string::npos);
    EXPECT_NE(rest.find("\"state\": \"ready\""), std::string::npos)
        << "a close before the floor leaves no flash begun";
    EXPECT_EQ(ecuio_operation::journal_judge(folder, 0x7E8, kCar).flashed,
              last);

    ASSERT_TRUE(open(j, folder, head_of(), &why)) << why;
    EXPECT_EQ(read_all(journal_path(folder, 0x7E8)).find("\"flashed\""),
              std::string::npos)
        << "a session with no VIN carries no car's last flash into its own";
    j.close(false);
    EXPECT_EQ(ecuio_operation::journal_judge(folder, 0x7E8, kOther).flashed, 0);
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
    const bool claimed = j.claim(folder, 0x7E8, 0, &v, &why);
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
    EXPECT_FALSE(late.claim(folder, 0x7E8, 0, &v, &why));
    EXPECT_TRUE(late.busy());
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
