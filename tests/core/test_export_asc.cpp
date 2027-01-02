#include "test_export_support.h"

namespace {

struct AscExported {
    ecuio_status_t rc = ECUIO_ERR_NOT_IMPLEMENTED;
    ecuio_export_report_t report{};
    std::string detail;
    std::string bytes;
    AscExported(const Folder& f, uint32_t flags = 0,
                const std::string& name = "out.asc")
    {
        const std::string folder = f.utf8("rec");
        const std::string out = f.utf8(name);
        ecuio_export_options_t o{};
        o.format = ECUIO_EXPORT_ASC;
        o.flags = flags;
        o.folder_utf8 = folder.c_str();
        o.out_path_utf8 = out.c_str();
        rc = ecuio_export(&o, &report);
        detail = ecuio_last_error_detail();
        if (fs::exists(f.path / name)) {
            bytes = read_file(f.path / name);
        }
    }
    std::vector<std::string> lines() const
    {
        std::vector<std::string> v;
        std::stringstream s(bytes);
        std::string l;
        while (std::getline(s, l)) {
            v.push_back(l);
        }
        return v;
    }
};

}

TEST(AscExportTest, FramesAreOneLineEachUnderTheHeader)
{
    Folder f;
    recording(
        f,
        row(1000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF8}) +
            row(2000, 0x18DAF110, ECUIO_FRAME_FLAG_EXTENDED, {0x03, 0x41, 0x0C, 0x1A}) +
            row(3000, 0x123, ECUIO_FRAME_FLAG_REMOTE, {}) +
            row(4000, 0x7E0, ECUIO_FRAME_FLAG_TX_ECHO, {0x02, 0x01, 0x0C}));
    AscExported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.report.frames, 4u);
    const std::vector<std::string> l = e.lines();
    ASSERT_EQ(l.size(), 10u) << e.bytes;
    EXPECT_EQ(l[0], "date Tue Nov 14 10:13:20.250 pm 2023");
    EXPECT_EQ(l[1], "base hex  timestamps absolute");
    EXPECT_EQ(l[2], "no internal events logged");
    EXPECT_EQ(l[3], "Begin Triggerblock Tue Nov 14 10:13:20.250 pm 2023");
    EXPECT_EQ(l[4].rfind("// Havne ", 0), 0u);
    EXPECT_NE(l[4].find("a scrubbed export"), std::string::npos);
    EXPECT_EQ(l[5], "   0.001000 1  7E8             Rx   d 5 04 41 0C 1A F8");
    EXPECT_EQ(l[6], "   0.002000 1  18DAF110x       Rx   d 4 03 41 0C 1A");
    EXPECT_EQ(l[7], "   0.003000 1  123             Rx   r 0");
    EXPECT_EQ(l[8], "   0.004000 1  7E0             Tx   d 3 02 01 0C");
    EXPECT_EQ(l[9], "End TriggerBlock");
}

TEST(AscExportTest, FdAndErrorFramesAreLeftOutAsUnattributable)
{
    Folder f;
    recording(
        f,
        row(1000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF8}) +
            row(2000, 0x456, ECUIO_FRAME_FLAG_FD, {0xAA, 0xBB, 0xCC}) +
            row(2500, 0x7E8, ECUIO_FRAME_FLAG_FD, {0x04, 0x41, 0x0D, 0x40}) +
            row(3000, 0x004, ECUIO_FRAME_FLAG_ERROR, {0, 0, 8, 0}) +
            row(3500, ECUIO_KLINE_KEY(0x10), ECUIO_FRAME_FLAG_KLINE,
                {0x61, 0x01, 0xAA}) +
            row(3600, ECUIO_KLINE_TX_KEY(0x10), ECUIO_FRAME_FLAG_KLINE,
                {0x21, 0x01}) +
            row(4000, 0x7E0, 0, {0x02, 0x01, 0x0C}));
    for (uint32_t flags : {0u, ECUIO_EXPORT_RAW}) {
        SCOPED_TRACE(flags);
        AscExported e(f, flags, flags == 0 ? "out.asc" : "raw.asc");
        ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
        EXPECT_EQ(e.report.frames, 2u);
        EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE],
                  3u);
        EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_KLINE], 2u);
        const std::vector<std::string> l = e.lines();
        ASSERT_EQ(l.size(), 8u) << e.bytes;
        EXPECT_NE(l[4].find("2 K-line frames"), std::string::npos) << l[4];
        EXPECT_EQ(l[5],
                  "   0.001000 1  7E8             Rx   d 5 04 41 0C 1A F8");
        EXPECT_EQ(l[6], "   0.004000 1  7E0             Rx   d 3 02 01 0C");
        EXPECT_EQ(l[7], "End TriggerBlock");
    }
}

TEST(AscExportTest, AScrubbedTraceHoldsNoIdentificationAndMarksMadeUpFrames)
{
    Folder f;
    recording(
        f,
        row(1000, 0x7E8, kWhole,
            text_bytes({0x49, 0x02, 0x01}, std::string(kVin))) +
            row(2000, 0x7E8, kWhole, {0x62, 0xD8, 0x03, 0x12, 0x34}));
    AscExported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION], 1u);
    EXPECT_EQ(e.report.frames, 1u);
    EXPECT_EQ(e.report.made_up, 1u);
    EXPECT_EQ(e.bytes.find(kVin), std::string::npos);
    const std::vector<std::string> l = e.lines();
    ASSERT_EQ(l.size(), 8u) << e.bytes;
    EXPECT_EQ(l[5],
              "// made up by Havne: the adapter delivered this frame's message "
              "whole");
    EXPECT_EQ(l[6].rfind("   0.002000 1  7E8             Rx   d ", 0), 0u);
    EXPECT_NE(l[6].find(" 05 62 D8 03 12 34"), std::string::npos) << l[6];
}

TEST(AscExportTest, ARecordingWithNoStartTimeSaysTheDateIsTheEpochs)
{
    Folder f;
    recording(f, row(1000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF8}));
    f.write("rec/events.log",
            "ecuio session recording, format 2 (ADR-0049)\n"
            "profile  raw\n"
            "frame flags  complete\n\n");
    AscExported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    const std::vector<std::string> l = e.lines();
    ASSERT_GE(l.size(), 6u) << e.bytes;
    EXPECT_EQ(l[0], "date Thu Jan  1 12:00:00.000 am 1970");
    EXPECT_EQ(l[3], "Begin Triggerblock Thu Jan  1 12:00:00.000 am 1970");
    EXPECT_EQ(l[4].rfind("// the recording holds no start time", 0), 0u);
}
