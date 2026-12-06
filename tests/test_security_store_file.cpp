// File/layer: tests/test_security_store_file.cpp | test_core, Qt-free
// Testing: UNIT: SecurityStoreTest (security_store.{h,cpp}: the file read,
//          written whole and replaced, a file that can't be opened, a
//          second writer's entries merged three ways, an ended mark kept
//          ended, an earlier call's Windows code, in a folder of the
//          case's own)

#include "case_rows.h"
#include "security_store.h"

#include "folder_files.h"
#include "open_handles.h"
#include "partial_left.h"
#include "security_store_support.h"

#include <gtest/gtest.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <share.h>
#include <windows.h>
#endif

unsigned long news_on_this_thread();
void fail_new_on_this_thread(unsigned long n);

using namespace security_store_test;

namespace {

#ifdef _WIN32
namespace {

HANDLE g_held = INVALID_HANDLE_VALUE;
int g_retries = 0;

void count_and_let_go()
{
    ++g_retries;
    if (g_held != INVALID_HANDLE_VALUE) {
        CloseHandle(g_held);
        g_held = INVALID_HANDLE_VALUE;
    }
}

HANDLE hold(const Folder& f, const char* name = kName)
{
    return CreateFileW((f.path / name).wstring().c_str(), GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}
} // namespace
#endif

CASE_ROWS(store_written, Folder);

CASE_ROW(store_written, a_store_is_written_and_read_back, f)
{
    store s;
    s.entries.push_back(entry(kRx, 0x01, 2, kUtc));
    s.entries.push_back(entry(kRxLong, 0x7D, kStoreMaxFailed, kStoreMaxUtc));
    s.entries.push_back(entry(1, 0x03, 0, kUtc)); /* a 37 on a seed */
    std::string why;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    EXPECT_EQ(f.entries(), 1u) << "the store alone, no partial";
    const std::string text = f.read();
    EXPECT_EQ(text, store_text(s));
    EXPECT_EQ(s.on_disk, text) << "what the store last wrote";
    EXPECT_NE(text.find("\"havne_security_store\": 1"), std::string::npos);
    EXPECT_NE(text.find("\"vehicle\": \"0123456789ABCDEF\""), std::string::npos)
        << text;
    EXPECT_NE(text.find("\"rx\": \"7E8\""), std::string::npos) << text;
    EXPECT_NE(text.find("\"rx\": \"18DAF110\""), std::string::npos) << text;
    store back;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    expect_same(back, s);
    EXPECT_EQ(back.on_disk, text) << "what the store last read";
}

CASE_ROW(store_written, an_entry_with_nothing_to_keep_is_left_out, f)
{
    store s;
    s.entries.push_back(entry(kRx, 0x01, 3, kUtc));
    s.entries.push_back(entry(kRx, 0x03, 1, kUtc));
    store_unlocked(s.entries[0]);
    std::string why;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    EXPECT_EQ(f.read().find("\"failed\": 0"), std::string::npos)
        << "not in the file";
    store back;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    ASSERT_EQ(back.entries.size(), 1u);
    EXPECT_EQ(back.entries[0].level, 0x03);
    store_entry* e = store_entry_for(s, kCar, kRxLong, 0x05);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e, &s.entries[0]) << "the emptied place";
    EXPECT_EQ(e->rx, kRxLong);
    EXPECT_EQ(e->level, 0x05);
    EXPECT_EQ(s.entries.size(), 2u);
    const std::string none = with_entries(
        "{\"rx\": \"7E8\", \"level\": 3, \"failed\": 0, \"last_utc\": 0, "
        "\"pending_utc\": 0, \"vehicle\": \"0123456789ABCDEF\"}, " +
        std::string(kEntry));
    store read;
    ASSERT_EQ(store_read(none.data(), none.size(), &read, &why), store_io::ok)
        << "one in a file reads: " << why;
    ASSERT_EQ(read.entries.size(), 1u) << "and is left out";
    EXPECT_EQ(read.entries[0].failed, 2u);
}

CASE_ROW(store_written, a_right_keys_zero_reaches_the_file, f)
{
    store s;
    s.entries.push_back(entry(kRx, 0x01, 3, kUtc));
    s.entries.push_back(entry(kRx, 0x03, 1, kUtc));
    std::string why;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    store_unlocked(s.entries[0]);
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    store back;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    ASSERT_EQ(back.entries.size(), 1u) << "the file's older count is gone";
    EXPECT_EQ(back.entries[0].level, 0x03);
    store_unlocked(back.entries[0]);
    ASSERT_EQ(store_save(f.file(), &back, &why), store_io::ok) << why;
    store none;
    ASSERT_EQ(store_load(f.file(), &none, &why), store_io::ok) << why;
    EXPECT_TRUE(none.entries.empty()) << "after a load as after a save";
}

CASE_ROW(store_written, a_full_store_makes_no_entry, f)
{
    store s;
    for (uint32_t k = 0; k < kStoreMaxEntries; ++k) {
        store_entry* e = store_entry_for(s, kCar, kRxLong - k, 0x7D);
        ASSERT_NE(e, nullptr) << k;
        e->failed = kStoreMaxFailed;
        e->last_utc = kStoreMaxUtc;
        e->pending_utc = kStoreMaxUtc;
    }
    EXPECT_EQ(store_entry_for(s, kCar, kRx, 0x01), nullptr);
    EXPECT_EQ(s.entries.size(), kStoreMaxEntries);
    EXPECT_NE(store_entry_for(s, kCar, kRxLong, 0x7D), nullptr)
        << "one it holds";
    const std::string text = store_text(s);
    EXPECT_LE(text.size(), kStoreMaxBytes);
    EXPECT_GT(text.size(), kStoreMaxBytes / 2) << "and the bound isn't idle";
    std::string why;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    store back;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    EXPECT_EQ(back.entries.size(), kStoreMaxEntries);
    const std::string before = f.read();
    s.entries.push_back(entry(kRx, 0x03, 0, 0));
    EXPECT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    s.entries.back().failed = 1;
    EXPECT_EQ(store_save(f.file(), &s, &why), store_io::refused);
    EXPECT_EQ(why, "the security store is full");
    EXPECT_EQ(f.read(), before);
    EXPECT_EQ(f.entries(), 1u);
}

CASE_ROW(store_written, a_pending_attempt_is_counted_once_at_load, f)
{
    store s;
    s.entries.push_back(entry(kRx, 0x01, 2, kUtc));
    s.entries.push_back(entry(kRx, 0x03, 0, 0));
    store_attempt_began(s.entries[0], kUtc + 500);
    store_attempt_began(s.entries[1], kUtc + 600);
    std::string why;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    EXPECT_NE(f.read().find("\"pending_utc\": 1795133300"), std::string::npos)
        << "the mark is in the file";
    for (int pass = 0; pass < 2; ++pass) {
        store back;
        ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
        ASSERT_EQ(back.entries.size(), 2u) << pass;
        EXPECT_EQ(back.entries[0].failed, 3u) << pass << ": once";
        EXPECT_EQ(back.entries[0].last_utc, kUtc + 500) << "dated by the mark";
        EXPECT_EQ(back.entries[0].pending_utc, 0) << pass;
        EXPECT_EQ(back.entries[1].failed, 1u) << pass;
        EXPECT_EQ(back.entries[1].last_utc, kUtc + 600) << pass;
    }
    store back;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    ASSERT_EQ(store_save(f.file(), &back, &why), store_io::ok) << why;
    EXPECT_EQ(f.read().find("\"pending_utc\": 1795133300"), std::string::npos);
    store again;
    ASSERT_EQ(store_load(f.file(), &again, &why), store_io::ok) << why;
    expect_same(again, back);
    EXPECT_EQ(again.entries[0].failed, 3u) << "still once";
    EXPECT_EQ(refusal(with_entries(
                  "{\"rx\": \"7E8\", \"level\": 1, \"failed\": 2147483647, "
                  "\"last_utc\": 5, \"pending_utc\": 9, \"vehicle\": "
                  "\"0123456789ABCDEF\"}")),
              "");
    store top;
    const std::string text =
        with_entries("{\"rx\": \"7E8\", \"level\": 1, \"failed\": 2147483647, "
                     "\"last_utc\": 5, \"pending_utc\": 9, \"vehicle\": "
                     "\"0123456789ABCDEF\"}");
    ASSERT_EQ(store_read(text.data(), text.size(), &top, &why), store_io::ok);
    ASSERT_EQ(top.entries.size(), 1u);
    EXPECT_EQ(top.entries[0].failed, kStoreMaxFailed);
    EXPECT_EQ(top.entries[0].last_utc, 9);
}

CASE_ROW(store_written, an_unreadable_file_is_refused_never_taken_as_empty, f)
{
    const std::string texts[] = {
        "",
        "not json",
        "{\"havne_security_store\": 1}",
        std::string(kStoreMaxBytes + 1, ' '),
    };
    for (const std::string& text : texts) {
        f.write(text);
        store s;
        s.entries.push_back(entry(kRx, 0x01, 2, kUtc));
        std::string why;
        EXPECT_EQ(store_load(f.file(), &s, &why), store_io::refused)
            << text.substr(0, 40);
        EXPECT_TRUE(s.entries.empty());
        EXPECT_EQ(why.rfind("the security store doesn't read (", 0), 0u) << why;
        EXPECT_NE(why.find("removing the file forgets them"), std::string::npos)
            << why;
        EXPECT_EQ(why.find(f.path.filename().generic_u8string()),
                  std::string::npos)
            << "no path: " << why;
        EXPECT_EQ(why.find(kName), std::string::npos) << why;
        EXPECT_EQ(f.read(), text) << "a refused file is left as it is";
    }
    f.write(std::string(kStoreMaxBytes + 1, ' '));
    store s;
    std::string why;
    ASSERT_EQ(store_load(f.file(), &s, &why), store_io::refused);
    EXPECT_NE(why.find("it is longer than 65536 bytes"), std::string::npos)
        << why;
    f.write("{\"havne_security_store\": 1}");
    ASSERT_EQ(store_load(f.file(), &s, &why), store_io::refused);
    EXPECT_NE(why.find("(line 1, column 1: a security store needs "
                       "\"entries\")"),
              std::string::npos)
        << why;
}

CASE_ROW(store_written, a_failed_write_leaves_the_old_store_whole, f)
{
    store old;
    old.entries.push_back(entry(kRx, 0x01, 1, kUtc));
    std::string why;
    ASSERT_EQ(store_save(f.file(), &old, &why), store_io::ok) << why;
    const std::string before = f.read();
    store next = old;
    next.entries[0].failed = 2;
    for (const int step : {1, 2, 3}) {
        store_test_fail_at.store(step);
        why.clear();
        EXPECT_EQ(store_save(f.file(), &next, &why), store_io::refused) << step;
        EXPECT_EQ(store_test_fail_at.load(), 0) << "the seam is used once";
        EXPECT_EQ(why.rfind("the security store can't be written: ", 0), 0u)
            << step << ": " << why;
        EXPECT_EQ(why.find(kName), std::string::npos) << "no path: " << why;
        EXPECT_EQ(f.read(), before) << step;
        EXPECT_FALSE(partial_left(f.path, kName)) << step;
        EXPECT_EQ(f.entries(), 1u) << step;
    }
    std::error_code ec;
    fs::remove(f.path / kName, ec);
    for (const int step : {1, 2, 3}) {
        store_test_fail_at.store(step);
        EXPECT_EQ(store_save(f.file(), &next, &why), store_io::refused) << step;
        EXPECT_EQ(f.entries(), 0u) << step;
    }
    ASSERT_EQ(store_save(f.file(), &next, &why), store_io::ok)
        << "and the next write goes through: " << why;
    EXPECT_EQ(f.read(), store_text(next));
}

CASE_ROW(store_written, a_store_in_a_folder_that_is_not_there_is_not_written, f)
{
    const std::string path = (f.path / "none" / kName).generic_u8string();
    store s;
    s.entries.push_back(entry(kRx, 0x01, 1, kUtc));
    std::string why;
    EXPECT_EQ(store_save(path, &s, &why), store_io::refused);
    EXPECT_EQ(why, "the security store can't be written: the folder it goes "
                   "in doesn't exist");
    EXPECT_EQ(store_load(path, &s, &why), store_io::ok)
        << "and reads as no store";
    EXPECT_TRUE(s.entries.empty());
}

TEST(SecurityStoreTest, AFailedReplaceLeavesTheOldFileWhole)
{
    Folder f;
    store old;
    old.entries.push_back(entry(kRx, 0x01, 1, kUtc));
    std::string why;
    ASSERT_EQ(store_save(f.file(), &old, &why), store_io::ok) << why;
    const std::string before = f.read();
    store next = old;
    next.entries[0].failed = 2;
#ifdef _WIN32
    HANDLE held = hold(f);
    ASSERT_NE(held, INVALID_HANDLE_VALUE);
    g_retries = 0;
    ecuio_files::replace_test_before_retry.store(count_and_let_go);
    const store_io io = store_save(f.file(), &next, &why);
    ecuio_files::replace_test_before_retry.store(nullptr);
    CloseHandle(held);
    EXPECT_EQ(io, store_io::refused);
    EXPECT_EQ(g_retries, ecuio_files::kReplaceTries - 1) << "each try made";
    EXPECT_EQ(why.rfind("the security store can't be written: ", 0), 0u) << why;
    EXPECT_EQ(f.read(), before);
    EXPECT_FALSE(partial_left(f.path, kName));
    EXPECT_EQ(next.on_disk, before) << "the store as it was";
#else
    std::error_code ec;
    fs::create_directories(f.path / "taken" / "inside", ec);
    const std::string taken = (f.path / "taken").generic_u8string();
    EXPECT_EQ(store_save(taken, &next, &why), store_io::refused);
    EXPECT_EQ(why, "the security store can't be written: the file there can't "
                   "be read");
    store s;
    EXPECT_EQ(store_load(taken, &s, &why), store_io::refused);
    EXPECT_EQ(why, "the security store can't be read");
    EXPECT_TRUE(fs::exists(f.path / "taken" / "inside")) << "left as it was";
    EXPECT_FALSE(partial_left(f.path, "taken"));
    EXPECT_EQ(f.read(), before) << "and the store beside it";
    EXPECT_EQ(f.entries(), 2u) << "the store and the folder, no partial";
#endif
    ASSERT_EQ(store_save(f.file(), &next, &why), store_io::ok) << why;
    EXPECT_EQ(f.read(), store_text(next));
}

#ifndef _WIN32
TEST(SecurityStoreTest, ASaveKeepsTheStoresModeAndMakesANewOneOwnerOnly)
{
    Folder f;
    store s;
    s.entries.push_back(entry(kRx, 0x01, 1, kUtc));
    std::string why;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    EXPECT_EQ(fs::status(f.file()).permissions(),
              fs::perms::owner_read | fs::perms::owner_write)
        << "a new store";
    fs::permissions(f.file(), fs::perms::owner_read | fs::perms::owner_write |
                                  fs::perms::group_read);
    s.entries[0].failed = 2;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    EXPECT_EQ(fs::status(f.file()).permissions(), fs::perms::owner_read |
                                                      fs::perms::owner_write |
                                                      fs::perms::group_read)
        << "the mode before the replace";
    fs::permissions(f.file(), fs::perms::owner_read);
    s.entries[0].failed = 3;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    EXPECT_EQ(fs::status(f.file()).permissions(), fs::perms::owner_read);
}
#endif

#ifdef _WIN32
TEST(SecurityStoreTest, AStoreInUseForAMomentIsStillReplaced)
{
    Folder f;
    store s;
    s.entries.push_back(entry(kRx, 0x01, 1, kUtc));
    std::string why;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    s.entries[0].failed = 2;
    g_held = hold(f);
    ASSERT_NE(g_held, INVALID_HANDLE_VALUE);
    g_retries = 0;
    ecuio_files::replace_test_before_retry.store(count_and_let_go);
    const store_io io = store_save(f.file(), &s, &why);
    ecuio_files::replace_test_before_retry.store(nullptr);
    if (g_held != INVALID_HANDLE_VALUE) {
        CloseHandle(g_held);
        g_held = INVALID_HANDLE_VALUE;
    }
    EXPECT_EQ(io, store_io::ok) << why;
    EXPECT_EQ(g_retries, 1) << "the second try went through";
    EXPECT_EQ(f.read(), store_text(s));
    EXPECT_FALSE(partial_left(f.path, kName));
}

TEST(SecurityStoreTest, AMoveIsTriedAgainOnlyForAFileInUse)
{
    Folder f;
    f.write("old");
    {
        std::ofstream o(f.path / "from", std::ios::binary);
        o << "new";
    }
    const std::string from = (f.path / "from").generic_u8string();
    g_held = hold(f, "from");
    ASSERT_NE(g_held, INVALID_HANDLE_VALUE);
    g_retries = 0;
    ecuio_files::replace_test_before_retry.store(count_and_let_go);
    std::string why;
    const bool moved = ecuio_files::replace_with(from, f.file(), &why);
    const int for_a_file_in_use = g_retries;
    g_retries = 0;
    std::string none;
    const bool again = ecuio_files::replace_with(from, f.file(), &none);
    ecuio_files::replace_test_before_retry.store(nullptr);
    if (g_held != INVALID_HANDLE_VALUE) {
        CloseHandle(g_held);
        g_held = INVALID_HANDLE_VALUE;
    }
    EXPECT_TRUE(moved) << why;
    EXPECT_EQ(for_a_file_in_use, 1) << "the second try went through";
    EXPECT_EQ(f.read(), "new");
    EXPECT_FALSE(again) << "nothing is left to move";
    EXPECT_FALSE(none.empty());
    EXPECT_EQ(g_retries, 0) << "and that is tried once";
}
#endif

CASE_ROW(store_written, replace_with_puts_one_file_over_another, f)
{
    const auto put = [&](const char* name, const char* text) {
        std::ofstream o(f.path / name, std::ios::binary | std::ios::trunc);
        o << text;
    };
    const auto get = [&](const char* name) {
        std::ifstream i(f.path / name, std::ios::binary);
        std::ostringstream s;
        s << i.rdbuf();
        return s.str();
    };
    const std::string a = (f.path / "a").generic_u8string();
    const std::string b = (f.path / "b").generic_u8string();
    put("a", "new");
    put("b", "old");
    std::string why;
    bool renamed = false;
    ASSERT_TRUE(ecuio_files::replace_with(a, b, &why, &renamed)) << why;
    EXPECT_TRUE(renamed);
    EXPECT_EQ(get("b"), "new");
    EXPECT_FALSE(fs::exists(f.path / "a"));
    put("a", "newer");
    std::error_code ec;
    fs::remove(f.path / "b", ec);
    ASSERT_TRUE(ecuio_files::replace_with(a, b, &why)) << why << ": over none";
    EXPECT_EQ(get("b"), "newer");
    EXPECT_FALSE(ecuio_files::replace_with(a, b, &why, &renamed))
        << "nothing to move";
    EXPECT_FALSE(renamed);
    EXPECT_FALSE(why.empty());
    EXPECT_EQ(get("b"), "newer") << "what was there stands";
    put("a", "kept");
    fs::create_directories(f.path / "dir" / "inside", ec);
    const std::string dir = (f.path / "dir").generic_u8string();
    renamed = true;
    EXPECT_FALSE(ecuio_files::replace_with(a, dir, &why, &renamed))
        << "a folder";
    EXPECT_FALSE(renamed);
    EXPECT_EQ(get("a"), "kept") << "the file stays where it was";
    EXPECT_TRUE(fs::exists(f.path / "dir" / "inside"));
}

TEST(SecurityStoreTest, OutOfMemoryAnywhereLeavesTheStoreWhole)
{
    Folder f;
    store old;
    for (uint32_t k = 0; k < 8; ++k) {
        old.entries.push_back(entry(kRx + k, 0x01, k + 1, kUtc + k));
    }
    std::string why;
    const std::string path = f.file();
    ASSERT_EQ(store_save(path, &old, &why), store_io::ok) << why;
    const std::string before = f.read();
    store next = old;
    next.entries[0].failed = 99;
    const std::string after = store_text(next);

    unsigned long from = news_on_this_thread();
    store got;
    ASSERT_EQ(store_load(path, &got, &why), store_io::ok) << why;
    const unsigned long load_news = news_on_this_thread() - from;
    ASSERT_GT(load_news, 5u);
    const unsigned long handles = open_handles();
    unsigned long refused = 0;
    for (unsigned long n = 1; n <= load_news; ++n) {
        store s;
        fail_new_on_this_thread(n);
        const store_io io = store_load(path, &s, &why);
        fail_new_on_this_thread(0);
        if (io == store_io::ok) {
            expect_same(s, old);
            ASSERT_EQ(s.on_disk, before) << n;
        } else {
            ++refused;
            ASSERT_EQ(io, store_io::out_of_memory) << "at " << n << ": " << why;
            ASSERT_TRUE(s.entries.empty()) << n;
            ASSERT_TRUE(s.on_disk.empty()) << n;
        }
    }
    EXPECT_GT(refused, 0u);

    for (const bool merges : {false, true}) {
        store first = next;
        if (merges) {
            first.on_disk.clear();
        }
        from = news_on_this_thread();
        ASSERT_EQ(store_save(path, &first, &why), store_io::ok) << why;
        const unsigned long save_news = news_on_this_thread() - from;
        ASSERT_GT(save_news, 5u);
        ASSERT_EQ(f.read(), after) << merges;
        refused = 0;
        for (unsigned long n = 1; n <= save_news; ++n) {
            f.write(before);
            store s = next;
            if (merges) {
                s.on_disk.clear();
            }
            fail_new_on_this_thread(n);
            const store_io io = store_save(path, &s, &why);
            fail_new_on_this_thread(0);
            if (io == store_io::ok) {
                ASSERT_EQ(f.read(), after) << merges << " at " << n;
                ASSERT_EQ(s.on_disk, after) << n;
            } else {
                ++refused;
                ASSERT_EQ(io, store_io::out_of_memory)
                    << merges << " at " << n << ": " << why;
                ASSERT_EQ(f.read(), before) << merges << " at " << n;
                expect_same(s, next);
            }
            ASSERT_FALSE(partial_left(f.path, kName)) << n;
        }
        EXPECT_GT(refused, 0u) << merges;
        f.write(before);
    }
    EXPECT_EQ(open_handles(), handles) << "a file left open";
}

TEST(SecurityStoreTest, AFileThatCantBeOpenedIsRefusedNeverTakenAsEmpty)
{
    Folder f;
    store kept;
    kept.entries.push_back(entry(kRx, 0x01, 3, kUtc));
    std::string why;
    ASSERT_EQ(store_save(f.file(), &kept, &why), store_io::ok) << why;
    const std::string before = f.read();
    for (const int err : {EACCES, EIO, ENOTDIR}) {
        store s;
        s.entries.push_back(entry(kRx, 0x03, 1, kUtc));
        store_test_open_errno.store(err);
        why.clear();
        EXPECT_EQ(store_load(f.file(), &s, &why), store_io::refused) << err;
        EXPECT_EQ(store_test_open_errno.load(), 0) << "the seam is used once";
        EXPECT_TRUE(s.entries.empty()) << err;
        EXPECT_EQ(why.rfind("the security store can't be opened: ", 0), 0u)
            << why;
        EXPECT_EQ(why.find(kName), std::string::npos) << "no path: " << why;
        store next = kept;
        next.entries[0].failed = 1;
        store_test_open_errno.store(err);
        EXPECT_EQ(store_save(f.file(), &next, &why), store_io::refused) << err;
        EXPECT_EQ(why.rfind("the security store can't be written: the file "
                            "there can't be opened: ",
                            0),
                  0u)
            << why;
        EXPECT_EQ(f.read(), before) << err;
        EXPECT_FALSE(partial_left(f.path, kName)) << err;
    }
    store none;
    store_test_open_errno.store(ENOENT);
    EXPECT_EQ(store_load(f.file(), &none, &why), store_io::ok) << why;
    EXPECT_TRUE(none.entries.empty());
    store s;
    why.clear();
#ifdef _WIN32
    HANDLE held =
        CreateFileW((f.path / kName).wstring().c_str(), GENERIC_READ, 0,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(held, INVALID_HANDLE_VALUE);
    EXPECT_EQ(store_load(f.file(), &s, &why), store_io::refused)
        << "a file in use isn't no file";
    CloseHandle(held);
#else
    const std::string longer =
        (f.path / std::string(300, 'a') / kName).generic_u8string();
    EXPECT_EQ(store_load(longer, &s, &why), store_io::refused);
#endif
    EXPECT_EQ(why.rfind("the security store can't be opened: ", 0), 0u) << why;
    store back;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    expect_same(back, kept);
}

#ifdef _WIN32
TEST(SecurityStoreTest, AnEarlierCallsWindowsCodeIsNoEmptyStore)
{
    Folder f;
    store kept;
    kept.entries.push_back(entry(kRx, 0x01, 3, kUtc));
    std::string why;
    const std::string path = f.file();
    ASSERT_EQ(store_save(path, &kept, &why), store_io::ok) << why;
    const std::wstring wide = (f.path / kName).wstring();
    std::vector<FILE*> streams;
    streams.reserve(16384);
    while (streams.size() < 16384) {
        FILE* taken = _wfsopen(wide.c_str(), L"rb", _SH_DENYNO);
        if (taken == nullptr) {
            break;
        }
        streams.push_back(taken);
    }
    const int none_free = errno;
    store s;
    s.entries.push_back(entry(kRx, 0x03, 1, kUtc));
    why.clear();
    _set_doserrno(ERROR_FILE_NOT_FOUND);
    const store_io io = store_load(path, &s, &why);
    for (FILE* taken : streams) {
        std::fclose(taken);
    }
    ASSERT_EQ(none_free, EMFILE) << "every stream taken";
    EXPECT_EQ(io, store_io::refused);
    EXPECT_TRUE(s.entries.empty());
    EXPECT_EQ(why.rfind("the security store can't be opened: ", 0), 0u) << why;

    const std::string refused = (f.path / "a<b.json").generic_u8string();
    store odd;
    EXPECT_EQ(store_load(refused, &odd, &why), store_io::refused);
    EXPECT_EQ(why.rfind("the security store can't be opened: ", 0), 0u) << why;
    EXPECT_EQ(store_save(refused, &kept, &why), store_io::refused);
    EXPECT_EQ(why.rfind("the security store can't be written: ", 0), 0u) << why;
    store back;
    ASSERT_EQ(store_load(path, &back, &why), store_io::ok) << why;
    expect_same(back, kept);
}
#endif

CASE_ROW(store_written, a_save_keeps_what_another_writer_wrote, f)
{
    store first;
    first.entries.push_back(entry(kRx, 0x01, 1, kUtc));
    first.entries.push_back(entry(kRx, 0x07, 1, kUtc + 5));
    std::string why;
    ASSERT_EQ(store_save(f.file(), &first, &why), store_io::ok) << why;
    store a;
    store b;
    ASSERT_EQ(store_load(f.file(), &a, &why), store_io::ok) << why;
    ASSERT_EQ(store_load(f.file(), &b, &why), store_io::ok) << why;
    store_attempt_ended(*store_find(a, kCar, kRx, 0x01), true, false,
                        kUtc + 50);
    store_find(a, kCar, kRx, 0x07)->last_utc = kUtc + 10;
    store_attempt_began(*store_find(a, kCar, kRx, 0x07), kUtc + 80);
    a.entries.push_back(entry(kRxLong, 0x05, 4, kUtc + 60));
    ASSERT_EQ(store_save(f.file(), &a, &why), store_io::ok) << why;
    store_find(b, kCar, kRx, 0x01)->last_utc = kUtc + 90;
    store_attempt_began(*store_find(b, kCar, kRx, 0x01), kUtc + 95);
    store_find(b, kCar, kRx, 0x07)->failed = 5;
    store_attempt_began(*store_find(b, kCar, kRx, 0x07), kUtc + 20);
    b.entries.push_back(entry(kRx, 0x03, 7, kUtc + 70));
    ASSERT_EQ(store_save(f.file(), &b, &why), store_io::ok) << why;
    ASSERT_EQ(b.entries.size(), 4u) << "the store holds what it wrote";
    const store_entry* one = store_find(b, kCar, kRx, 0x01);
    EXPECT_EQ(one->failed, 2u) << "the file's larger count";
    EXPECT_EQ(one->last_utc, kUtc + 90) << "its own later second";
    EXPECT_EQ(one->pending_utc, kUtc + 95) << "its own mark";
    const store_entry* seven = store_find(b, kCar, kRx, 0x07);
    EXPECT_EQ(seven->failed, 5u) << "its own larger count";
    EXPECT_EQ(seven->last_utc, kUtc + 10) << "the file's later second";
    EXPECT_EQ(seven->pending_utc, kUtc + 80) << "the file's later mark";
    ASSERT_NE(store_find(b, kCar, kRxLong, 0x05), nullptr)
        << "the other writer's entry is kept";
    EXPECT_EQ(store_find(b, kCar, kRxLong, 0x05)->failed, 4u);
    EXPECT_EQ(store_find(b, kCar, kRx, 0x03)->failed, 7u);
    EXPECT_EQ(f.read(), store_text(b));
    EXPECT_EQ(b.on_disk, f.read());
    store_unlocked(*store_find(b, kCar, kRx, 0x01));
    ASSERT_EQ(store_save(f.file(), &b, &why), store_io::ok) << why;
    store back;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    EXPECT_EQ(store_find(back, kCar, kRx, 0x01), nullptr);
    EXPECT_EQ(back.entries.size(), 3u);
    ASSERT_EQ(store_save(f.file(), &a, &why), store_io::ok) << why;
    EXPECT_EQ(store_find(a, kCar, kRx, 0x01)->failed, 0u);
    EXPECT_EQ(store_find(a, kCar, kRx, 0x01)->last_utc, 0);
    EXPECT_EQ(f.read(), store_text(a));
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    EXPECT_EQ(store_find(back, kCar, kRx, 0x01), nullptr);
}

CASE_ROW(store_written, a_merge_keeps_what_each_side_changed_since_its_base, f)
{
    std::string why;
    store a;
    store b;
    store back;
    store_attempt_began(*store_entry_for(a, kCar, kRx, 0x01), kUtc);
    ASSERT_EQ(store_save(f.file(), &a, &why), store_io::ok) << why;
    store_attempt_began(*store_entry_for(b, kCar, kRx, 0x03), kUtc + 1);
    ASSERT_EQ(store_save(f.file(), &b, &why), store_io::ok) << why;
    ASSERT_EQ(store_find(b, kCar, kRx, 0x01)->pending_utc, kUtc);
    store_attempt_ended(*store_find(a, kCar, kRx, 0x01), false, false,
                        kUtc + 2);
    ASSERT_EQ(store_save(f.file(), &a, &why), store_io::ok) << why;
    EXPECT_EQ(store_find(a, kCar, kRx, 0x01)->pending_utc, 0);
    EXPECT_EQ(store_find(a, kCar, kRx, 0x03)->pending_utc, kUtc + 1);
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    EXPECT_EQ(store_find(back, kCar, kRx, 0x01), nullptr)
        << "no failure that never happened";

    store_attempt_ended(*store_find(b, kCar, kRx, 0x03), true, false, kUtc + 2);
    ASSERT_EQ(store_save(f.file(), &b, &why), store_io::ok) << why;
    store_attempt_began(*store_entry_for(a, kCar, kRx, 0x05), kUtc + 3);
    ASSERT_EQ(store_save(f.file(), &a, &why), store_io::ok) << why;
    ASSERT_EQ(store_load(f.file(), &b, &why), store_io::ok) << why;
    ASSERT_EQ(store_find(b, kCar, kRx, 0x05)->failed, 1u);
    store_attempt_ended(*store_find(a, kCar, kRx, 0x05), false, false,
                        kUtc + 4);
    ASSERT_EQ(store_save(f.file(), &a, &why), store_io::ok) << why;
    store_entry* other = store_entry_for(b, kCar, kRx, 0x07);
    store_attempt_began(*other, kUtc + 5);
    store_attempt_ended(*other, true, false, kUtc + 6);
    ASSERT_EQ(store_save(f.file(), &b, &why), store_io::ok) << why;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    EXPECT_EQ(store_find(back, kCar, kRx, 0x05), nullptr) << "taken back";
    ASSERT_NE(store_find(back, kCar, kRx, 0x03), nullptr);
    EXPECT_EQ(store_find(back, kCar, kRx, 0x03)->failed, 1u);

    ASSERT_EQ(store_load(f.file(), &a, &why), store_io::ok) << why;
    ASSERT_EQ(store_load(f.file(), &b, &why), store_io::ok) << why;
    for (store* s : {&a, &b}) {
        store_entry* e = store_entry_for(*s, kCar, kRx, 0x03);
        store_attempt_began(*e, kUtc + 10);
        store_attempt_ended(*e, true, false, kUtc + 11);
        ASSERT_EQ(store_save(f.file(), s, &why), store_io::ok) << why;
    }
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    EXPECT_EQ(store_find(back, kCar, kRx, 0x03)->failed, 3u)
        << "b's one before, and one each since";

    store_attempt_began(*store_entry_for(a, kCar, kRx, 0x09), kUtc + 20);
    ASSERT_EQ(store_save(f.file(), &a, &why), store_io::ok) << why;
    ASSERT_EQ(store_load(f.file(), &b, &why), store_io::ok) << why;
    store_unlocked(*store_find(a, kCar, kRx, 0x07));
    ASSERT_EQ(store_save(f.file(), &a, &why), store_io::ok) << why;
    store_entry* marked = store_find(b, kCar, kRx, 0x09);
    store_attempt_began(*marked, kUtc + 30);
    store_attempt_ended(*marked, true, false, kUtc + 31);
    ASSERT_EQ(store_save(f.file(), &b, &why), store_io::ok) << why;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    EXPECT_EQ(store_find(back, kCar, kRx, 0x09)->failed, 2u);
    EXPECT_EQ(store_find(back, kCar, kRx, 0x07), nullptr) << "a's right key";
}

CASE_ROW(store_written, a_changed_file_is_never_written_over_unread, f)
{
    store s;
    s.entries.push_back(entry(kRx, 0x03, 1, kUtc));
    std::string why;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    const std::string texts[] = {
        "",
        "not json",
        with_entries("7"),
        std::string(kStoreMaxBytes + 1, ' '),
    };
    for (const std::string& text : texts) {
        f.write(text);
        s.entries[0].failed = 2;
        why.clear();
        EXPECT_EQ(store_save(f.file(), &s, &why), store_io::refused)
            << text.substr(0, 40);
        EXPECT_EQ(why.rfind("the security store can't be written: the file "
                            "there ",
                            0),
                  0u)
            << why;
        EXPECT_EQ(f.read(), text) << "left as it is";
        EXPECT_FALSE(partial_left(f.path, kName));
        EXPECT_EQ(f.entries(), 1u);
    }
    f.write("");
    store blank;
    blank.entries.push_back(entry(kRx, 0x03, 1, kUtc));
    EXPECT_EQ(store_save(f.file(), &blank, &why), store_io::refused);
    EXPECT_EQ(f.read(), "");
    f.write(with_entries(kEntry));
    store fresh;
    fresh.entries.push_back(entry(kRx, 0x03, 1, kUtc));
    ASSERT_EQ(store_save(f.file(), &fresh, &why), store_io::ok) << why;
    ASSERT_EQ(fresh.entries.size(), 2u) << "the file's entry is kept";
    EXPECT_EQ(store_find(fresh, kCar, kRx, 0x01)->failed, 2u);
    const std::string two = f.read();
    store full;
    for (uint32_t k = 0; k < kStoreMaxEntries; ++k) {
        store_entry* e = store_entry_for(full, kOtherCar, kRxLong - k, 0x7D);
        ASSERT_NE(e, nullptr) << k;
        e->failed = 1;
    }
    EXPECT_EQ(store_save(f.file(), &full, &why), store_io::refused);
    EXPECT_EQ(why, "the security store is full");
    EXPECT_EQ(f.read(), two);
    EXPECT_EQ(full.entries.size(), kStoreMaxEntries) << "the store as it was";
    std::error_code ec;
    fs::remove(f.path / kName, ec);
    ASSERT_EQ(store_save(f.file(), &fresh, &why), store_io::ok) << why;
    EXPECT_EQ(f.read(), two);
}

CASE_ROW(store_written, an_ended_mark_never_comes_back_through_a_merge, f)
{
    store s;
    s.entries.push_back(entry(kRx, 0x01, 2, kUtc));
    s.entries.push_back(entry(kRx, 0x03, 0, 0));
    std::string why;
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;

    store_attempt_began(*store_find(s, kCar, kRx, 0x01), kUtc + 5);
    store_find(s, kCar, kRx, 0x03)->failed = 4;
    store_test_fail_at.store(4);
    EXPECT_EQ(store_save(f.file(), &s, &why), store_io::refused);
    EXPECT_EQ(why, "the security store can't be written: its folder can't be "
                   "flushed");
    EXPECT_NE(f.read().find("\"pending_utc\": 1795132805"), std::string::npos)
        << "the new file stands";
    EXPECT_EQ(s.on_disk, f.read()) << "and the store holds it";
    EXPECT_FALSE(partial_left(f.path, kName));

    store_attempt_ended(*store_find(s, kCar, kRx, 0x01), false, false,
                        kUtc + 6);
    store_unlocked(*store_find(s, kCar, kRx, 0x03));
    ASSERT_EQ(store_save(f.file(), &s, &why), store_io::ok) << why;
    store back;
    ASSERT_EQ(store_load(f.file(), &back, &why), store_io::ok) << why;
    ASSERT_EQ(back.entries.size(), 1u) << "level 3's count is gone";
    EXPECT_EQ(back.entries[0].level, 0x01);
    EXPECT_EQ(back.entries[0].failed, 2u) << "no mark came back to count";
    EXPECT_EQ(back.entries[0].last_utc, kUtc);
}

TEST(SecurityStoreTest, AStoreIsWrittenAndReadBack)
{
    CASE_ROWS_RUN(store_written);
}
} // namespace
