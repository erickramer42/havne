#include "operation/confirm_lines.h"
#include "journal_folder.h"
#include "operation/write_lines.h"

#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "test_paths.h"

namespace {

std::string end_text(cli::WriteKind kind, const ecuio_operation_state_t& s,
                     uint32_t recovery)
{
    char buf[cli::kWriteLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::write_end_line(l, kind, s, recovery);
    EXPECT_FALSE(l.full());
    return std::string(l.data(), l.size());
}

std::vector<std::string> keys_of(cli::Confirm c)
{
    std::vector<std::string> keys;
    for (const cli::ConfirmLine& l : cli::confirm_lines(c, 2, 1)) {
        keys.push_back(l.key);
    }
    return keys;
}

bool has(const std::vector<std::string>& v, const char* key)
{
    for (const std::string& s : v) {
        if (s == key) {
            return true;
        }
    }
    return false;
}
} // namespace

TEST(CliWriteLineTest, AWriteLineSaysHowItEndedAndWhatIsHeld)
{
    ecuio_operation_state_t s{};
    s.end = ECUIO_OPERATION_END_RECOVERY_NEEDED;
    s.step = 1;
    s.nrc = 0x72;
    s.sectors = 4;
    s.sectors_done = 3;
    std::snprintf(s.words, sizeof s.words, "the module stopped answering");
    s.checks = ECUIO_OPERATION_CHECK_VOLTS;
    s.volts_mv = 12600;
    s.volts_min_mv = 12400;
    EXPECT_EQ(end_text(cli::WriteKind::flash, s, ECUIO_RECOVERY_NEEDED),
              "{\"type\":\"write\",\"kind\":\"flash\",\"end\":\"recovery_"
              "needed\",\"words\":\"the module stopped answering\",\"step\":1,"
              "\"nrc\":\"72\",\"sectors\":4,\"sectors_done\":3,\"recovery\":"
              "\"needed\",\"volts_mv\":12600,\"volts_min_mv\":12400,\"rpm\":"
              "null,\"kmh\":null}");
    ecuio_operation_state_t w{};
    w.end = ECUIO_OPERATION_END_RECOVERED;
    EXPECT_NE(end_text(cli::WriteKind::recover, w, ECUIO_RECOVERY_RECOVERED)
                  .find("\"kind\":\"recover\",\"end\":\"recovered\",\"words\":"
                        "null"),
              std::string::npos);
    EXPECT_NE(end_text(cli::WriteKind::restore_raw, w, ECUIO_RECOVERY_NONE)
                  .find("\"recovery\":\"none\""),
              std::string::npos);
}

TEST(CliWriteLineTest, ARecoveryLineNamesItsModuleAndFlags)
{
    ecuio_module_recovery_t r{};
    r.state = ECUIO_RECOVERY_NEEDED;
    r.flags = ECUIO_RECOVERY_NOTHING_ERASED | ECUIO_RECOVERY_RESTORE_RAW;
    r.attempts = 2;
    r.sectors = 8;
    r.sectors_written = 5;
    std::snprintf(r.words, sizeof r.words, "left part-written");
    char buf[cli::kWriteLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::recovery_line(l, 0x7E8, r);
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"type\":\"recovery\",\"ecu\":\"0x7E8\",\"state\":\"needed\","
              "\"flags\":[\"nothing_erased\",\"restore_raw\"],\"attempts\":2,"
              "\"sectors\":8,\"sectors_written\":5,\"words\":\"left "
              "part-written\",\"image\":null}");
    r.flags = ECUIO_RECOVERY_OWN_RESTORE;
    std::snprintf(r.image, sizeof r.image, "%s", std::string(64, 'c').c_str());
    cli::Line own(buf, sizeof buf);
    cli::recovery_line(own, 0x7E8, r);
    EXPECT_NE(std::string(own.data(), own.size())
                  .find("[\"own_restore\"],\"attempts\":2"),
              std::string::npos);
    EXPECT_NE(std::string(own.data(), own.size())
                  .find("\"image\":\"" + std::string(64, 'c') + "\"}"),
              std::string::npos);
    EXPECT_STREQ(cli::recovery_state_word(ECUIO_RECOVERY_UNREADABLE),
                 "unreadable");
    EXPECT_STREQ(cli::recovery_state_word(ECUIO_RECOVERY_RECOVERED + 1),
                 "unknown");
}

TEST(CliWriteLineTest, ACandidateLineNamesItsJournalStateAndTime)
{
    ecuio_recovery_candidate_t k{};
    k.pins = 3;
    k.recovery.state = ECUIO_RECOVERY_NEEDED;
    k.recovery.flags = ECUIO_RECOVERY_OWN_RESTORE;
    k.recovery.sectors = 8;
    k.recovery.sectors_written = 5;
    std::memset(k.journal, 'j', sizeof k.journal);
    char buf[cli::kWriteLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::candidate_line(l, 0x7E0, k);
    const std::string unknown(l.data(), l.size());
    EXPECT_EQ(unknown,
              "{\"type\":\"candidate\",\"ecu\":\"0x7E0\",\"journal\":\"" +
                  std::string(sizeof k.journal, 'j') +
                  "\",\"utc\":null,\"state\":\"needed\",\"flags\":"
                  "[\"own_restore\"],\"pins\":3,\"sectors\":8,"
                  "\"sectors_written\":5,\"image\":null}");
    k.utc = 1765000000;
    std::snprintf(k.recovery.image, sizeof k.recovery.image, "%s",
                  std::string(64, 'c').c_str());
    cli::Line known(buf, sizeof buf);
    cli::candidate_line(known, 0x7E0, k);
    const std::string text(known.data(), known.size());
    EXPECT_NE(text.find("\"utc\":1765000000,"), std::string::npos);
    EXPECT_NE(text.find("\"image\":\"" + std::string(64, 'c') + "\"}"),
              std::string::npos);
}

TEST(CliWriteLineTest, OnlyNeededAndUnreadableHoldAModule)
{
    EXPECT_FALSE(cli::recovery_holds(ECUIO_RECOVERY_NONE));
    EXPECT_TRUE(cli::recovery_holds(ECUIO_RECOVERY_NEEDED));
    EXPECT_TRUE(cli::recovery_holds(ECUIO_RECOVERY_UNREADABLE));
    EXPECT_FALSE(cli::recovery_holds(ECUIO_RECOVERY_RECOVERED));
    EXPECT_TRUE(cli::write_ended_whole(cli::WriteKind::flash,
                                       ECUIO_OPERATION_END_WRITTEN));
    EXPECT_FALSE(cli::write_ended_whole(cli::WriteKind::recover,
                                        ECUIO_OPERATION_END_WRITTEN));
    EXPECT_TRUE(cli::write_ended_whole(cli::WriteKind::recover,
                                       ECUIO_OPERATION_END_RECOVERED));
    EXPECT_TRUE(cli::write_ended_whole(cli::WriteKind::restore,
                                       ECUIO_OPERATION_END_RECOVERED));
    EXPECT_TRUE(cli::write_ended_whole(cli::WriteKind::flash,
                                       ECUIO_OPERATION_END_RECOVERED))
        << "a flash over an unfinished journal ends as its recovery";
    EXPECT_FALSE(cli::write_ended_whole(cli::WriteKind::flash,
                                        ECUIO_OPERATION_END_RECOVERY_NEEDED));
}

TEST(CliWriteLineTest, ACtrlCIsHeldOnlyPastAWritesFloor)
{
    const struct {
        uint32_t phase;
        bool past;
    } rows[] = {{ECUIO_OPERATION_PHASE_CHECKING, false},
                {ECUIO_OPERATION_PHASE_UNLOCKING, false},
                {ECUIO_OPERATION_PHASE_ERASING, true},
                {ECUIO_OPERATION_PHASE_WRITING, true},
                {ECUIO_OPERATION_PHASE_VERIFYING, true},
                {ECUIO_OPERATION_PHASE_LEAVING, false},
                {ECUIO_OPERATION_PHASE_DONE, false}};
    for (const auto& r : rows) {
        EXPECT_EQ(cli::write_past_floor(r.phase), r.past) << r.phase;
    }
}

TEST(CliWriteLineTest, APlansImagesAreBoundByTheirDistinctHashes)
{
    using V = std::vector<std::string>;
    const struct {
        V want;
        V given;
        int stray;
        size_t distinct;
    } rows[] = {{{"a"}, {"a"}, -1, 1},
                {{"a", "b"}, {"a"}, -1, 2},
                {{"a", "a"}, {"a"}, -1, 1},
                {{"a", "b"}, {"b", "c"}, 1, 2},
                {{"a"}, {"b"}, 0, 1}};
    for (const auto& r : rows) {
        const cli::ImageCheck c = cli::check_plan_images(r.want, r.given);
        EXPECT_EQ(c.stray, r.stray) << r.given.size();
        EXPECT_EQ(c.distinct, r.distinct) << r.want.size();
    }
}

TEST(CliWriteLineTest, AnOwnRestoreFileWarnsOnACarsLinkAlone)
{
    EXPECT_TRUE(cli::car_link_uri("j2534://C:/x.dll", false));
    EXPECT_TRUE(cli::car_link_uri("socketcan://can0", false));
    EXPECT_FALSE(cli::car_link_uri("socketcan://vcan0", false));
    EXPECT_TRUE(cli::car_link_uri("socketcan://vcan0", true));
    EXPECT_FALSE(cli::car_link_uri("mock://", true));
    EXPECT_FALSE(cli::car_link_uri("replay://run", true));
    EXPECT_FALSE(cli::car_link_uri("Mock://", true));
    EXPECT_FALSE(cli::car_link_uri("SocketCAN://vcan0", false));
    EXPECT_TRUE(cli::car_link_uri("bogus://x", false));
    EXPECT_EQ(cli::own_file_words(std::string(64, 'e')),
              "your restore file eeeeeeeeeeee... can't be matched to the "
              "module: if this flash stops, this Havne writes it back only on "
              "a bus no car is on, so recover the module by sending its "
              "images again");
}

TEST(CliWriteLineTest, TheWayBackIsTheCommandItsJournalTakes)
{
    ecuio_module_recovery_t r{};
    r.flags = ECUIO_RECOVERY_OWN_RESTORE;
    EXPECT_EQ(cli::recover_command(r),
              "havne-cli recover <uri> --plugin <pkg>");
    r.flags = ECUIO_RECOVERY_RESTORE;
    std::snprintf(r.image, sizeof r.image, "copy.havnedump");
    EXPECT_EQ(cli::recover_command(r),
              "havne-cli restore <uri> --plugin <pkg> copy.havnedump --image "
              "<its SHA-256>");
    r.flags = ECUIO_RECOVERY_RESTORE | ECUIO_RECOVERY_RESTORE_RAW;
    std::snprintf(r.image, sizeof r.image, "%s", std::string(64, '9').c_str());
    EXPECT_EQ(cli::recover_command(r),
              "havne-cli restore <uri> --plugin <pkg> --raw <the file whose "
              "SHA-256 begins 999999999999> --image <its SHA-256>");
    r.state = ECUIO_RECOVERY_UNREADABLE;
    EXPECT_EQ(cli::recover_command(r),
              "repair the module's journal in the backups folder, or move it "
              "out of the folder");
}

TEST(CliWriteLineTest, TheIdentityWarningsSayWhatWasChecked)
{
    ecuio_operation_state_t s{};
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_IDENT_UNCHECKED, s),
              "Havne couldn't check that this image belongs to this module");
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_IDENT_MATCHED, s),
              "the module's identification matches the image's");
    EXPECT_EQ(
        cli::dump_warning_words(ECUIO_OPERATION_CHECK_COPY_OTHER_VERSION, s),
        "the copy was made by another version of the plugin: check that its "
        "plan still fits");
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_DFI_CLAIMED, s,
                                      0x11, true),
              "the image is sent packed as the plugin states (dfi 11); Havne "
              "can't check it");
    EXPECT_STREQ(cli::dump_end_word(ECUIO_OPERATION_END_IDENTITY_UNMATCHED),
                 "identity_unmatched");
    std::vector<std::string> warned;
    for (const cli::DumpWarning& d : cli::kDumpWarnings) {
        warned.push_back(d.word);
    }
    EXPECT_TRUE(has(warned, "ident_unchecked"));
    EXPECT_TRUE(has(warned, "ident_matched"));
    EXPECT_TRUE(has(warned, "copy_other_version"));
    EXPECT_TRUE(has(warned, "own_restore"));
    EXPECT_TRUE(has(warned, "codes_left"));
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_OWN_RESTORE, s),
              "you hold your own restore: every sector is written");
}

TEST(CliWriteLineTest, ACopysRestoreLeavesTheRoadUseLineOut)
{
    EXPECT_TRUE(has(keys_of(cli::Confirm::flash), "road-use"));
    EXPECT_TRUE(has(keys_of(cli::Confirm::restore_file), "road-use"));
    EXPECT_FALSE(has(keys_of(cli::Confirm::restore_copy), "road-use"));
    EXPECT_TRUE(has(keys_of(cli::Confirm::recovery), "recovery"));
    EXPECT_FALSE(has(keys_of(cli::Confirm::flash), "recovery"));
    for (const cli::ConfirmLine& l :
         cli::confirm_lines(cli::Confirm::flash, 2, 1)) {
        if (l.key == "road-use") {
            EXPECT_FALSE(l.action);
            EXPECT_EQ(l.words, "Road use, insurance and inspection.");
        }
    }
    for (const cli::Confirm c :
         {cli::Confirm::flash, cli::Confirm::restore_copy,
          cli::Confirm::restore_file, cli::Confirm::recovery}) {
        EXPECT_TRUE(has(keys_of(c), "lockout-count"));
        for (const cli::ConfirmLine& l : cli::confirm_lines(c, 2, 1)) {
            EXPECT_EQ(l.words.find('['), std::string::npos) << l.words;
            EXPECT_EQ(l.words.find('{'), std::string::npos) << l.words;
        }
    }
    const std::vector<cli::ConfirmLine> lines =
        cli::confirm_lines(cli::Confirm::flash, 2, 1);
    bool counted = false;
    for (const cli::ConfirmLine& l : lines) {
        counted =
            counted || (l.key == "lockout-count" &&
                        l.words.find("make 2 unlock") != std::string::npos &&
                        l.words.find("has 1 failed") != std::string::npos);
    }
    EXPECT_TRUE(counted);
}

TEST(CliWriteLineTest, AFlashsProgressCountsItsSectorsLast)
{
    ecuio_operation_state_t s{};
    s.bytes_done = 1024;
    s.bytes_total = 8192;
    s.sectors = 2;
    s.sectors_done = 1;
    char buf[cli::kDumpLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::progress_line(l, s);
    EXPECT_EQ(std::string(l.data(), l.size()),
              R"({"type":"progress","bytes_done":1024,"bytes_total":8192,)"
              R"("percent":12,"waiting_ms":0,"sectors":2,"sectors_done":1})");
}

TEST(CliWriteLineTest, AnImageIsNamedBySixtyFourHexDigits)
{
    const std::string sha(64, 'a');
    EXPECT_TRUE(cli::is_sha256(sha.c_str()));
    EXPECT_TRUE(cli::is_sha256(std::string(64, 'F').c_str()));
    EXPECT_FALSE(cli::is_sha256(std::string(63, 'a').c_str()));
    EXPECT_FALSE(cli::is_sha256(std::string(65, 'a').c_str()));
    EXPECT_FALSE(cli::is_sha256((std::string(63, 'a') + "g").c_str()));
    EXPECT_FALSE(cli::is_sha256(""));
    EXPECT_EQ(cli::lower_hex("ABCdef09"), "abcdef09");
}

namespace {

uint32_t fixture_closing(uint32_t plan)
{
    std::ifstream f(ECUIO_PLUGIN_FIXTURES + "/operation.json", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(f)),
                           std::istreambuf_iterator<char>());
    ecuio_plugin_t* p = nullptr;
    if (ecuio_plugin_load(text.data(), text.size(), nullptr, nullptr, &p) !=
        ECUIO_OK) {
        ADD_FAILURE() << ecuio_last_error_detail();
        return 0;
    }
    const uint32_t c = cli::plan_closing(p, plan);
    ecuio_plugin_free(p);
    return c;
}
} // namespace

TEST(CliWriteLineTest, AClosingAddsItsLinesToTheRunsConfirmation)
{
    const struct {
        cli::Confirm kind;
        uint32_t closing;
        std::vector<std::string> added;
    } rows[] = {
        {cli::Confirm::dump, 0, {}},
        {cli::Confirm::dump, ECUIO_CONFIRM_CLEAR, {"clear-module"}},
        {cli::Confirm::dump,
         ECUIO_CONFIRM_CLEAR | ECUIO_CONFIRM_CLEAR_EVERY,
         {"clear-every"}},
        {cli::Confirm::flash,
         ECUIO_CONFIRM_ROUTINE | ECUIO_CONFIRM_CLEAR,
         {"closing-routine", "clear-module"}},
        {cli::Confirm::dump, fixture_closing(0), {}},
        {cli::Confirm::dump,
         fixture_closing(1),
         {"closing-routine", "clear-every"}},
        {cli::Confirm::dump, ECUIO_CONFIRM_CLEAR_CAUSED, {}},
        {cli::Confirm::flash, ECUIO_CONFIRM_CLEAR_CAUSED, {"clear-caused"}},
    };
    for (const auto& row : rows) {
        const std::vector<std::string> plain = keys_of(row.kind);
        std::vector<std::string> added;
        for (const cli::ConfirmLine& l :
             cli::confirm_lines(row.kind, 2, 1, row.closing)) {
            if (!has(plain, l.key.c_str())) {
                added.push_back(l.key);
            }
        }
        EXPECT_EQ(added, row.added) << row.closing;
    }
    EXPECT_TRUE(has(keys_of(cli::Confirm::dump), "clear-caused"));
    EXPECT_FALSE(has(keys_of(cli::Confirm::flash), "clear-caused"));
}

TEST(CliJournalFolderTest, AReadNamesTheBackupsOnlyWhereTheyAreAndMakesNone)
{
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "havne-journal-folder";
    fs::remove_all(root);
    const std::string home = (root / "settings").string();

    cli::JournalPick pick = cli::pick_journal_folder(false, "", "");
    EXPECT_TRUE(pick.unchecked);
    EXPECT_TRUE(pick.folder.empty());

    pick = cli::pick_journal_folder(false, "", home);
    EXPECT_TRUE(pick.unchecked);
    EXPECT_FALSE(fs::exists(root));

    fs::create_directories(home);
    pick = cli::pick_journal_folder(false, "", home);
    EXPECT_TRUE(pick.unchecked);
    EXPECT_FALSE(fs::exists(fs::path(home) / "backups"));

    fs::create_directories(fs::path(home) / "backups");
    pick = cli::pick_journal_folder(false, "", home);
    EXPECT_FALSE(pick.unchecked);
    EXPECT_EQ(pick.folder, home + "/backups");
    fs::remove_all(root);
}

TEST(CliJournalFolderTest, AWriteMakesItsFolderOrRefusesWithoutOne)
{
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / "havne-journal-write";
    fs::remove_all(root);
    const std::string home = (root / "settings").string();

    cli::JournalPick pick = cli::pick_journal_folder(true, "", home);
    EXPECT_EQ(pick.folder, home + "/backups");
    EXPECT_TRUE(fs::is_directory(fs::path(home) / "backups"));

    const std::string own = (root / "own").string();
    pick = cli::pick_journal_folder(true, own, home);
    EXPECT_EQ(pick.folder, own);
    EXPECT_TRUE(fs::is_directory(own));

    pick = cli::pick_journal_folder(true, "", "");
    EXPECT_TRUE(pick.folder.empty());
    EXPECT_FALSE(pick.refusal.empty());
    fs::remove_all(root);
}
