
#include "test_export_support.h"

namespace {
TEST(CsvExportTest, TextAndIdentificationSignalsAreLeftOut)
{
    const std::string header =
        "uri  elm327://COM3?profile=uds-generic&did=D802:text,D803:u16,"
        "F18C:u16\n"
        "profile  uds-generic\n"
        "signal  Code,text,,0,0\n";
    const std::string rows =
        "1000,DID D802,ECM-HavneSim,\n2000,DID D803,4660,\n"
        "3000,DID F18C,424242,\n4000,DID D803,4661,\n"
        "5000,Note,hello there,\n6000,Code,123456,\n";
    Folder f;
    recording(f, "", rows, header);
    CsvExported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(unbommed(e.bytes),
              csv_head("a scrubbed export",
                       "2 values of 1 signals, 0.002000 s to 0.004000 s", 1,
                       3) +
                  "0.002000,DID D803,,4660\n"
                  "0.004000,DID D803,,4661\n");
    EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION], 1u);
    EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_TEXT_VALUES], 3u);

    CsvExported raw(f, ECUIO_EXPORT_RAW, 0, 0, "raw.csv");
    ASSERT_EQ(raw.rc, ECUIO_OK) << raw.detail;
    EXPECT_EQ(raw.report.values, 6u);
    EXPECT_EQ(raw.report.left_out[ECUIO_EXPORT_LEFT_OUT_TEXT_VALUES], 0u);
    EXPECT_NE(raw.bytes.find("a raw export, not scrubbed"), std::string::npos);
    EXPECT_NE(raw.bytes.find("0.005000,Note,,hello there\n"),
              std::string::npos);

    {
        SCOPED_TRACE("wide: the number signals in the header's order");
        Folder w;
        recording(w, "", rows + "7000,Extra,7,\n",
                  header + "signal  Quiet,number,,0,0\n"
                           "signal  DID D803,number,,0,0\n");
        WideExported wide(w);
        ASSERT_EQ(wide.rc, ECUIO_OK) << wide.detail;
        EXPECT_EQ(unbommed(wide.bytes),
                  "Time (ms),DID D803,Extra\r\n7,4661,7\r\n");
        EXPECT_EQ(wide.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION],
                  1u);
        EXPECT_EQ(wide.report.left_out[ECUIO_EXPORT_LEFT_OUT_TEXT_VALUES], 3u);
    }
    {
        SCOPED_TRACE("a calibration ID from the frames, as a unit");
        Folder c;
        recording(c,
                  row(1000, 0x7E8, kWhole,
                      text_bytes({0x49, 0x04, 0x01}, "FAKECAL-01")),
                  "2000,RPM,1726,FAKECAL-01\n");
        CsvExported cal(c);
        EXPECT_EQ(cal.rc, ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(cal.report.failed_class,
                  ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION + 1);
        EXPECT_EQ(cal.detail,
                  "the check found an identification reply's value in the "
                  "export's file: nothing was written");
        expect_no_file(c, "out.csv");
    }
}

TEST(CsvExportTest, AFormulasStartFailsTheExport)
{
    const auto refused = [](const std::string& signals, uint32_t flags,
                            const char* expected) {
        Folder f;
        recording(f, "", signals);
        CsvExported e(f, flags);
        EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED) << signals;
        EXPECT_EQ(e.detail, expected);
        expect_no_file(f, "out.csv");
    };
    refused("1000,Boost,3,-x\n", 0,
            "the signal 'Boost''s unit starts as a spreadsheet formula does "
            "(=, +, -, @, a tab or a carriage return): nothing was written");
    refused("1000,=SUM(A1),3,kPa\n", 0,
            "the signal '=SUM(A1)''s name starts as a spreadsheet formula "
            "does (=, +, -, @, a tab or a carriage return): nothing was "
            "written");
    refused("1000,Note,@cmd,\n", ECUIO_EXPORT_RAW,
            "the signal 'Note''s text value starts as a spreadsheet formula "
            "does (=, +, -, @, a tab or a carriage return): nothing was "
            "written");

    Folder f;
    recording(f, "", "1000,Note,@cmd,\n2000,Boost,-3,kPa\n");
    CsvExported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.report.values, 1u);
    EXPECT_NE(e.bytes.find("0.002000,Boost,kPa,-3\n"), std::string::npos);
}

TEST(CsvExportTest, ARecordingWithoutValuesOrWithABadRowWritesNothing)
{
    Folder f;
    recording(f, row(1000, 0x7E8, 0, {0x02, 0x41, 0x0C}));
    CsvExported e(f);
    EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(e.detail, "the folder has no signals.csv");
    expect_no_file(f, "out.csv");

    Folder g;
    recording(g, "", "1000,RPM,1726,rpm\nnot a row\n");
    CsvExported bad(g);
    EXPECT_EQ(bad.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(bad.detail.rfind("signals.csv line 3: ", 0), 0u) << bad.detail;
    expect_no_file(g, "out.csv");
}

TEST(CsvExportTest, WideAValuePastTheFixedDigitsIsWrittenAsRecorded)
{
    Folder f;
    recording(f, "", "100000,RPM,1e17,rpm\n200000,RPM,-2.5e16,rpm\n");
    WideExported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(unbommed(e.bytes), "Time (ms),RPM (rpm)\r\n"
                       "100,1e+17\r\n"
                       "200,-25000000000000000\r\n");
    EXPECT_EQ(e.report.values, 2u);
}

TEST(CsvExportTest, AWideCellAt2To48IsWrittenWholeNotRoundedToTwelveDigits)
{
    Folder f;
    recording(f, "",
              "100000,Energy,281474976710656,kWh\n"
              "200000,Energy,281474976710655,kWh\n");
    WideExported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(unbommed(e.bytes), "Time (ms),Energy (kWh)\r\n"
                                 "100,281474976710656\r\n"
                                 "200,281474976710655\r\n");
}
} // namespace
