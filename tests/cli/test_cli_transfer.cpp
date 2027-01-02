
#include "test_cli_support.h"
#include "transfer/frames_lines.h"
#include "transfer/transfer_lines.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

TEST(CliTransferTest, ExportTakesARecordingAFileAFormatAndARange)
{
    Args a({"havne-cli", "export", "rec", "out.pcapng", "--format", "pcapng",
            "--from", "1.5", "--to", "3", "--raw"});
    cli::ExportArgs ex;
    std::string why;
    ASSERT_TRUE(cli::parse_export(a.argc(), a.argv.data(), ex, &why)) << why;
    EXPECT_STREQ(ex.options.folder_utf8, "rec");
    EXPECT_STREQ(ex.options.out_path_utf8, "out.pcapng");
    EXPECT_EQ(ex.options.format, ECUIO_EXPORT_PCAPNG);
    EXPECT_EQ(ex.options.flags, ECUIO_EXPORT_RAW);
    EXPECT_EQ(ex.options.from_us, 1500000u);
    EXPECT_EQ(ex.options.to_us, 3000000u);

    Args b({"havne-cli", "export", "--format", "folder", "rec", "copy"});
    cli::ExportArgs plain;
    ASSERT_TRUE(cli::parse_export(b.argc(), b.argv.data(), plain, &why)) << why;
    EXPECT_EQ(plain.options.format, ECUIO_EXPORT_FOLDER);
    EXPECT_EQ(plain.options.flags, 0u);
    EXPECT_EQ(plain.options.from_us, 0u);
    EXPECT_EQ(plain.options.to_us, 0u);
    EXPECT_EQ(plain.options.layout, 0u);
    EXPECT_EQ(plain.options.columns_utf8, nullptr);

    Args c({"havne-cli", "export", "rec", "out.csv", "--format", "csv",
            "--rows", "250", "--units", "imperial", "--signal", "RPM",
            "--signal", "Speed"});
    cli::ExportArgs wide;
    ASSERT_TRUE(cli::parse_export(c.argc(), c.argv.data(), wide, &why)) << why;
    EXPECT_EQ(wide.options.layout, ECUIO_CSV_WIDE);
    EXPECT_EQ(wide.options.row_ms, 250u);
    EXPECT_EQ(wide.options.units, ECUIO_UNITS_IMPERIAL);
    ASSERT_EQ(wide.options.column_count, 2u);
    EXPECT_STREQ(wide.options.columns_utf8[0], "RPM");
    EXPECT_STREQ(wide.options.columns_utf8[1], "Speed");
    Args d({"havne-cli", "export", "rec", "out.csv", "--format", "csv",
            "--layout", "wide", "--rows", "sweep", "--units", "metric"});
    cli::ExportArgs sweep;
    ASSERT_TRUE(cli::parse_export(d.argc(), d.argv.data(), sweep, &why)) << why;
    EXPECT_EQ(sweep.options.layout, ECUIO_CSV_WIDE);
    EXPECT_EQ(sweep.options.row_ms, 0u);
    EXPECT_EQ(sweep.options.units, ECUIO_UNITS_METRIC);
    EXPECT_EQ(sweep.options.column_count, 0u);
    Args e({"havne-cli", "export", "rec", "out.csv", "--layout", "long",
            "--format", "csv"});
    cli::ExportArgs tall;
    ASSERT_TRUE(cli::parse_export(e.argc(), e.argv.data(), tall, &why)) << why;
    EXPECT_EQ(tall.options.layout, ECUIO_CSV_LONG);
    EXPECT_EQ(tall.options.row_ms, 0u);
}

TEST(CliTransferTest, FramesDropsAndCountsAKLineRowAndExportNamesItsClass)
{
    ecuio_frame_t f{};
    f.arbitration_id = 0x7E8;
    EXPECT_TRUE(cli::frame_row_shown(f));
    f.arbitration_id = ECUIO_KLINE_KEY(0x10);
    f.flags = ECUIO_FRAME_FLAG_KLINE;
    EXPECT_FALSE(cli::frame_row_shown(f));
    f.flags = 0;
    EXPECT_FALSE(cli::frame_row_shown(f)) << "the tag alone says K-line";
    f.arbitration_id = 0x10;
    f.flags = ECUIO_FRAME_FLAG_KLINE;
    EXPECT_FALSE(cli::frame_row_shown(f)) << "the flag alone says K-line";

    ecuio_frames_read_t s{};
    s.rows = 5;
    char buf[256];
    cli::Line l(buf, sizeof buf);
    cli::frames_end_line(l, "read", s, 2);
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"type\":\"end\",\"reason\":\"read\",\"rows\":5,"
              "\"torn_rows\":0,\"kline_rows\":2}");
    EXPECT_STREQ(cli::left_out_word(ECUIO_EXPORT_LEFT_OUT_KLINE), "kline");
    EXPECT_EQ(ECUIO_EXPORT_LEFT_OUT_COUNT, 8u);
}

} // namespace
