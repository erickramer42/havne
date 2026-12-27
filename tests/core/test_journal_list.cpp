#include "../dump_file_support.h"
#include "operation/operation_journal.h"
#include "sha256.h"

#include "ecuio/core.h"
#include "ecuio/dump.h"
#include "ecuio/operation.h"

#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

namespace {

using dump_file_test::Folder;
using dump_file_test::fs::path;
using ecuio_operation::journal_head;
using ecuio_operation::journal_key;
using ecuio_operation::journal_mark;
using ecuio_operation::journal_name;
using ecuio_operation::journal_state;
using ecuio_operation::journal_text;

constexpr char kCarA[] = "ZZZFAKE11M0000001";
constexpr char kCarB[] = "ZZZFAKE11M0000002";

void put(const path& p, const std::string& text)
{
    std::ofstream(p, std::ios::binary | std::ios::trunc) << text;
}

std::string read_all(const path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

std::set<std::string> names_in(const path& folder)
{
    std::set<std::string> names;
    std::error_code ec;
    for (const auto& e : dump_file_test::fs::directory_iterator(folder, ec)) {
        names.insert(e.path().filename().u8string());
    }
    return names;
}

journal_head head(const std::string& vin = {})
{
    journal_head h;
    h.operation = "flash-code";
    h.fingerprint = "0f" + std::string(60, 'a') + "e1";
    h.rx = 0x7E8;
    h.vin = vin;
    h.images = {std::string(64, 'b')};
    h.sectors = {{0x00080000, 4096}, {0x00081000, 4096}};
    h.utc = 1795000000;
    return h;
}

journal_mark mark(journal_state s, uint32_t written = 0, uint32_t erased = 2)
{
    journal_mark m;
    m.state = s;
    m.written = written;
    m.erased = erased;
    return m;
}

std::string put_journal(const Folder& f, const journal_head& h,
                        const journal_mark& m)
{
    const std::string name = journal_name(h.rx, journal_key(h.vin));
    put(f.path / name, journal_text(h, m));
    return name;
}

ecuio_status_t get(const Folder& f, uint32_t index, ecuio_journal_entry_t* e)
{
    *e = ecuio_journal_entry_t{};
    e->struct_size = sizeof *e;
    return ecuio_journal_get(f.str().c_str(), index, e);
}

ecuio_status_t export_to(const Folder& f, const std::string& name,
                         const path& dest)
{
    return ecuio_journal_export(f.str().c_str(), name.c_str(),
                                dest.u8string().c_str());
}

std::string detail_no_path(const Folder& f)
{
    const std::string words = ecuio_last_error_detail();
    EXPECT_EQ(words.find(f.str()), std::string::npos) << words;
    return words;
}

TEST(JournalListTest, EveryStateListsByNameAndWhatDoesntReadIsCounted)
{
    Folder f;
    journal_head unfinished = head(kCarA);
    unfinished.part = "PART-1";
    unfinished.ecu_name = "ECM";
    const std::string a =
        put_journal(f, unfinished, mark(journal_state::writing, 1));
    journal_head done = head();
    done.rx = 0x7E9;
    done.recoveries = 2;
    journal_mark ended = mark(journal_state::done, 2);
    ended.ended = 1795000100;
    const std::string d = put_journal(f, done, ended);
    journal_head ready = head();
    ready.rx = 0x7EA;
    put_journal(f, ready, mark(journal_state::ready, 0, 0));
    put(f.path / journal_name(0x7E0, {}), "{\"havne_journal\": 2}");
    put(f.path / journal_name(0x7E8, journal_key(kCarB)),
        journal_text(head(kCarA), mark(journal_state::writing)));
    put(f.path / "7E8.havnejournal", "{}");
    put(f.path / (a + ".lock"), "");
    put(f.path / "20261211-7E0-aa.havnedump", "not a journal");
    const std::set<std::string> before = names_in(f.path);

    uint32_t count = 0;
    uint32_t skipped = 0;
    ASSERT_EQ(ecuio_journal_count(f.str().c_str(), &count, &skipped), ECUIO_OK);
    EXPECT_EQ(count, 3u);
    EXPECT_EQ(skipped, 3u) << "another format, another car's name, a name "
                              "journal_path never makes";

    ecuio_journal_entry_t e;
    ASSERT_EQ(get(f, 0, &e), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_STREQ(e.name, a.c_str());
    EXPECT_EQ(e.state, ECUIO_JOURNAL_UNFINISHED);
    EXPECT_STREQ(e.vin, kCarA);
    EXPECT_EQ(e.rx, 0x7E8u);
    EXPECT_EQ(e.utc, 1795000000);
    EXPECT_EQ(e.sectors, 2u);
    EXPECT_EQ(e.sectors_written, 1u);
    EXPECT_EQ(e.fingerprint[0], 0x0Fu);
    EXPECT_EQ(e.fingerprint[31], 0xE1u);
    EXPECT_STREQ(e.operation, "flash-code");
    EXPECT_STREQ(e.part, "PART-1");
    EXPECT_STREQ(e.ecu_name, "ECM");
    EXPECT_EQ(e.flags, 0u);

    ASSERT_EQ(get(f, 1, &e), ECUIO_OK);
    EXPECT_STREQ(e.name, d.c_str());
    EXPECT_EQ(e.state, ECUIO_JOURNAL_DONE);
    EXPECT_STREQ(e.vin, "");
    EXPECT_EQ(e.ended, 1795000100);
    EXPECT_EQ(e.attempts, 2u);
    ASSERT_EQ(get(f, 2, &e), ECUIO_OK);
    EXPECT_EQ(e.state, ECUIO_JOURNAL_READY);
    EXPECT_EQ(e.flags, ECUIO_RECOVERY_NOTHING_ERASED);

    EXPECT_EQ(get(f, 3, &e), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), "the folder has no journal 3");
    EXPECT_EQ(names_in(f.path), before) << "the list writes nothing";
}

struct Exported {
    Folder f;
    Folder out{"-out"};
    path dest = out.path / "bench";
};

TEST(JournalListTest, ARestoresCopyGoesWithItsJournalAndNothingIsReplaced)
{
    Exported x;
    journal_head h = head(kCarA);
    h.restore = "20261211-7E0-" + std::string(64, 'c') + ".havnedump";
    const std::string name = put_journal(x.f, h, mark(journal_state::writing));
    put(x.f.path / h.restore, "the copy's bytes");
    const std::set<std::string> source = names_in(x.f.path);

    ASSERT_EQ(export_to(x.f, name, x.dest), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(names_in(x.dest), (std::set<std::string>{name, h.restore}));
    EXPECT_EQ(read_all(x.dest / name), read_all(x.f.path / name));
    EXPECT_EQ(read_all(x.dest / h.restore), "the copy's bytes");
    EXPECT_EQ(names_in(x.f.path), source);

    EXPECT_EQ(export_to(x.f, name, x.dest), ECUIO_ERR_LOAD_FAILED);
    detail_no_path(x.f);
    EXPECT_EQ(names_in(x.dest), (std::set<std::string>{name, h.restore}))
        << "no partial left, nothing replaced";
}

TEST(JournalListTest, AnOwnFileGoesByItsHashAndAChangedOneLeavesNothing)
{
    Exported x;
    const path own = x.out.path / "my-restore.bin";
    put(own, "own bytes");
    journal_head h = head();
    h.own_restore = true;
    h.own = ecuio_sha256::hex_of("own bytes", 9);
    h.path = own.u8string();
    const std::string name = put_journal(x.f, h, mark(journal_state::writing));

    ASSERT_EQ(export_to(x.f, name, x.dest), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(read_all(x.dest / (h.own + ".bin")), "own bytes");

    put(own, "own bytes, changed");
    const path again = x.out.path / "again";
    EXPECT_EQ(export_to(x.f, name, again), ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(detail_no_path(x.f),
              "the journal's image has changed since the flash");
    EXPECT_FALSE(dump_file_test::fs::exists(again)) << "the made dest goes";
}

TEST(JournalListTest, AnExportIsRefusedBeforeItWritesAnything)
{
    Exported x;
    const std::string plain =
        put_journal(x.f, head(), mark(journal_state::writing));
    journal_head copy = head(kCarA);
    copy.restore = "gone.havnedump";
    const std::string gone_image =
        put_journal(x.f, copy, mark(journal_state::writing));
    put(x.out.path / "a-file", "");
    const struct {
        std::string name;
        path dest;
        ecuio_status_t st;
    } rows[] = {
        {"../" + plain, x.dest, ECUIO_ERR_INVALID_ARGUMENT},
        {"x.havnejournal", x.dest, ECUIO_ERR_INVALID_ARGUMENT},
        {plain, x.dest, ECUIO_ERR_INVALID_ARGUMENT},
        {gone_image, x.out.path / "a-file", ECUIO_ERR_INVALID_ARGUMENT},
        {journal_name(0x7E0, {}), x.dest, ECUIO_ERR_LOAD_FAILED},
        {gone_image, x.dest, ECUIO_ERR_LOAD_FAILED},
    };
    for (const auto& r : rows) {
        EXPECT_EQ(export_to(x.f, r.name, r.dest), r.st) << r.name;
        EXPECT_NE(detail_no_path(x.f), "") << r.name;
        EXPECT_FALSE(dump_file_test::fs::exists(x.dest)) << r.name;
    }
}

const std::string kKeptCopyDetail =
    "a write that didn't finish, or a journal that can't be read, may still "
    "need this copy to recover its module";

TEST(JournalListTest, ACopyAnUnfinishedJournalNamesIsNotRemoved)
{
    Folder f;
    const std::string copy = "20261211-7E8-aa.havnedump";
    const std::string other = "20261211-7E8-bb.havnedump";
    put(f.path / copy, "a copy");
    put(f.path / other, "another copy");
    journal_head h = head(kCarA);
    h.restore = copy;
    put_journal(f, h, mark(journal_state::writing, 1));

    EXPECT_EQ(ecuio_dump_remove(f.str().c_str(), copy.c_str()),
              ECUIO_ERR_IN_USE);
    EXPECT_EQ(std::string(ecuio_last_error_detail()), kKeptCopyDetail);
    EXPECT_TRUE(dump_file_test::fs::exists(f.path / copy));
    EXPECT_EQ(ecuio_dump_remove(f.str().c_str(), other.c_str()), ECUIO_OK);
    EXPECT_FALSE(dump_file_test::fs::exists(f.path / other));

    put_journal(f, h, mark(journal_state::done, 2));
    EXPECT_EQ(ecuio_dump_remove(f.str().c_str(), copy.c_str()), ECUIO_OK);
    EXPECT_FALSE(dump_file_test::fs::exists(f.path / copy));
}

TEST(JournalListTest, AJournalThatCantBeReadKeepsEveryCopy)
{
    Folder f;
    const std::string copy = "20261211-7E8-aa.havnedump";
    put(f.path / copy, "a copy");
    put(f.path / "7E8.havnejournal", "{}");

    EXPECT_EQ(ecuio_dump_remove(f.str().c_str(), copy.c_str()),
              ECUIO_ERR_IN_USE);
    EXPECT_EQ(std::string(ecuio_last_error_detail()), kKeptCopyDetail);
    EXPECT_TRUE(dump_file_test::fs::exists(f.path / copy));
}

}
