#include "confirm_lines.h"
#include "sha256_hex.h"
#include "write_lines.h"

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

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
    r.flags = ECUIO_RECOVERY_COPY_PINNED | ECUIO_RECOVERY_RESTORE_RAW;
    r.attempts = 2;
    r.sectors = 8;
    r.sectors_written = 5;
    std::snprintf(r.words, sizeof r.words, "left part-written");
    char buf[cli::kWriteLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::recovery_line(l, 0x7E8, r);
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"type\":\"recovery\",\"ecu\":\"0x7E8\",\"state\":\"needed\","
              "\"flags\":[\"copy_pinned\",\"restore_raw\"],\"attempts\":2,"
              "\"sectors\":8,\"sectors_written\":5,\"words\":\"left "
              "part-written\"}");
    EXPECT_STREQ(cli::recovery_state_word(ECUIO_RECOVERY_UNREADABLE),
                 "unreadable");
    EXPECT_STREQ(cli::recovery_state_word(ECUIO_RECOVERY_RECOVERED + 1),
                 "unknown");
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
    EXPECT_FALSE(cli::write_ended_whole(cli::WriteKind::restore,
                                        ECUIO_OPERATION_END_RECOVERED));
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
}

TEST(CliWriteLineTest, ACopysRestoreLeavesTheRoadUseLineOut)
{
    EXPECT_TRUE(has(keys_of(cli::Confirm::flash), "road-use"));
    EXPECT_TRUE(has(keys_of(cli::Confirm::restore_file), "road-use"));
    EXPECT_FALSE(has(keys_of(cli::Confirm::restore_copy), "road-use"));
    for (const cli::Confirm c :
         {cli::Confirm::flash, cli::Confirm::restore_copy,
          cli::Confirm::restore_file}) {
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

TEST(CliWriteLineTest, TheHashIsSha256)
{
    EXPECT_EQ(
        cli::sha256_hex(nullptr, 0),
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    const char abc[] = "abc";
    EXPECT_EQ(
        cli::sha256_hex(reinterpret_cast<const uint8_t*>(abc), 3),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const std::string two =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    EXPECT_EQ(
        cli::sha256_hex(reinterpret_cast<const uint8_t*>(two.data()),
                        two.size()),
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    std::string million(1000000, 'a');
    EXPECT_EQ(
        cli::sha256_hex(reinterpret_cast<const uint8_t*>(million.data()),
                        million.size()),
        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}
