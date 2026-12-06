#include "dump_lines.h"

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

namespace {

ecuio_operation_state_t state()
{
    ecuio_operation_state_t s{};
    s.struct_size = sizeof s;
    return s;
}

std::string dump_text(const ecuio_operation_state_t& s, const std::string& path,
                      int verified)
{
    std::vector<char> buf(cli::kDumpLineBytes +
                          cli::Line::string_bytes(path.c_str()));
    cli::Line l(buf.data(), buf.size());
    cli::dump_line(l, s, path, verified);
    EXPECT_FALSE(l.full());
    return std::string(l.data(), l.size());
}

} // namespace

TEST(CliDumpLineTest, EveryPhaseAndEndHasItsWord)
{
    const std::vector<std::string> phases = {
        "none",      "checking",  "preconditions", "unlocking", "reading",
        "comparing", "saving",    "leaving",       "done",      "erasing",
        "writing",   "verifying", "unknown"};
    for (uint32_t i = 0; i < phases.size(); ++i) {
        EXPECT_EQ(cli::dump_phase_word(i), phases[i]);
    }
    const std::vector<std::string> ends = {"none",
                                           "saved",
                                           "canceled",
                                           "refused",
                                           "no_answer",
                                           "differ",
                                           "identity_changed",
                                           "unlock_refused",
                                           "session_lost",
                                           "link_lost",
                                           "file",
                                           "bad_reply",
                                           "engine_running",
                                           "moving",
                                           "voltage_low",
                                           "voltage_high",
                                           "written",
                                           "check_failed",
                                           "recovery_needed",
                                           "recovered",
                                           "identity_unmatched",
                                           "unknown"};
    for (uint32_t i = 0; i < ends.size(); ++i) {
        EXPECT_EQ(cli::dump_end_word(i), ends[i]);
    }
    const struct {
        uint32_t outcome, flags;
        const char* tail;
    } caused[] = {
        {ECUIO_OPERATION_CODE_CLEARED, ECUIO_OPERATION_CODE_MODULE_CLEARED,
         R"(cleared","code":"U0121-87","status":"09","module_cleared":true})"},
        {ECUIO_OPERATION_CODE_STORED, 0,
         R"(stored","code":"U0121-87","status":"09","module_cleared":false})"},
        {ECUIO_OPERATION_CODE_NO_CONSENT, 0,
         R"(no_consent","code":"U0121-87","status":"09","module_cleared":false})"},
        {ECUIO_OPERATION_CODE_SILENT_AFTER, 0,
         R"(not_read_after","module_cleared":false})"},
        {99, 0,
         R"(unknown","code":"U0121-87","status":"09","module_cleared":false})"},
    };
    for (const auto& row : caused) {
        ecuio_operation_code_t c{};
        c.struct_size = sizeof c;
        c.rx = 0x608;
        c.dtc = 0xC12187;
        c.status = 9;
        c.outcome = row.outcome;
        c.flags = row.flags;
        char buf[cli::kDumpLineBytes];
        cli::Line l(buf, sizeof buf);
        cli::caused_line(l, c);
        EXPECT_EQ(std::string(l.data(), l.size()),
                  R"({"type":"caused","rx":"0x608","outcome":")" +
                      std::string(row.tail));
    }
}

TEST(CliDumpLineTest, EachWarningSaysItsReading)
{
    ecuio_operation_state_t s = state();
    s.checks = ECUIO_OPERATION_CHECK_VOLTS;
    s.volts_mv = 16420;
    s.volts_min_mv = 10950;
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_VOLTS_HIGH, s),
              "the supply is at 16.4 V: check the charger");
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_VOLTS_SAG, s),
              "the battery is at 10.9 V: the car may not start");
    s.volts_mv = 11600;
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_VOLTS_LOW, s),
              "the battery is at 11.6 V: keep a charger on");
    s.checks = 0;
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_VOLTS_LOW, s),
              "the battery is low: keep a charger on");
    EXPECT_EQ(
        cli::dump_warning_words(ECUIO_OPERATION_CHECK_DFI_CLAIMED, s, 0x10),
        "the helper is sent in the data format the plugin states (dfi 10); "
        "Havne cannot check its contents")
        << "a high nibble is compression: the words name no method";
    s.kmh = 12;
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_MOVING, s),
              "the vehicle is moving (12 km/h): a dump belongs on a parked "
              "vehicle");
    s.end = ECUIO_OPERATION_END_MOVING;
    EXPECT_EQ(cli::dump_warning_words(ECUIO_OPERATION_CHECK_MOVING, s),
              "the vehicle is moving (12 km/h)");
    for (const cli::DumpWarning& w : cli::kDumpWarnings) {
        EXPECT_FALSE(cli::dump_warning_words(w.bit, s).empty()) << w.word;
    }
}

TEST(CliDumpLineTest, OnlyAWholeYesConfirms)
{
    for (const char* t : {"yes", "yes\n", "yes\r\n"})
        EXPECT_TRUE(cli::dump_said_yes(t)) << t;
    for (const char* t : {"yesterday\n", "Yes\n", "y\n", "\n"})
        EXPECT_FALSE(cli::dump_said_yes(t)) << t;
}

TEST(CliDumpLineTest, ASavedCopyNamesItsFileAndChecksum)
{
    ecuio_operation_state_t s = state();
    s.end = ECUIO_OPERATION_END_SAVED;
    s.bytes_total = 4096;
    const std::string hash(64, 'a');
    const std::string name = "20261127-7E0-" + hash + ".havnedump";
    std::strcpy(s.name, name.c_str());
    const std::string line = dump_text(s, "out/" + name, 1);
    EXPECT_NE(line.find(R"("end":"saved","words":null)"), std::string::npos);
    EXPECT_NE(line.find(R"("sha256":")" + hash + "\""), std::string::npos);
    EXPECT_NE(line.find(R"("bytes":4096,"verified":true,"nrc":null,)"
                        R"("differ_offset":null,"routine_status":null,)"
                        R"("volts_mv":null)"),
              std::string::npos);
    EXPECT_EQ(cli::dump_name_hash("short.havnedump"), "");
    EXPECT_EQ(cli::dump_name_hash((name + "x").c_str()), "");
}
