
#include "test_cli_support.h"
#include "transfer_lines.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {
std::string export_why(std::vector<std::string> w)
{
    Args a(std::move(w));
    cli::ExportArgs ex;
    std::string why;
    EXPECT_FALSE(cli::parse_export(a.argc(), a.argv.data(), ex, &why));
    return why;
}

std::string import_why(std::vector<std::string> w)
{
    Args a(std::move(w));
    cli::ImportArgs im;
    std::string why;
    EXPECT_FALSE(cli::parse_import(a.argc(), a.argv.data(), im, &why));
    return why;
}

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

TEST(CliTransferTest, ImportTakesACandumpLogOrACsvAFolderAndTheirOptions)
{
    {
        Args a({"havne-cli", "import", "candump", "bus.log", "rec",
                "--interface", "can1"});
        cli::ImportArgs im;
        std::string why;
        ASSERT_TRUE(cli::parse_import(a.argc(), a.argv.data(), im, &why))
            << why;
        EXPECT_EQ(im.options.format, ECUIO_IMPORT_CANDUMP);
        EXPECT_STREQ(im.options.in_path_utf8, "bus.log");
        EXPECT_STREQ(im.options.out_folder_utf8, "rec");
        EXPECT_STREQ(im.options.interface_utf8, "can1");
        EXPECT_EQ(im.map_path, nullptr);
        EXPECT_EQ(import_why({"havne-cli", "import", "bus.log", "rec"}),
                  "import takes candump or csv");
        EXPECT_EQ(import_why({"havne-cli", "import"}),
                  "import takes candump or csv");
        EXPECT_EQ(import_why({"havne-cli", "import", "candump", "bus.log"}),
                  "import needs the log and the folder to make");
        EXPECT_EQ(import_why({"havne-cli", "import", "candump", "a", "b", "c"}),
                  "import takes one log and one folder");
        EXPECT_EQ(import_why({"havne-cli", "import", "candump", "a", "b",
                              "--map", "m.json"}),
                  "unexpected '--map'");
    }
    {
        Args a({"havne-cli", "import", "csv", "log.csv", "rec", "--map",
                "map.json"});
        cli::ImportArgs im;
        std::string why;
        ASSERT_TRUE(cli::parse_import(a.argc(), a.argv.data(), im, &why))
            << why;
        EXPECT_EQ(im.options.format, ECUIO_IMPORT_CSV);
        EXPECT_STREQ(im.options.in_path_utf8, "log.csv");
        EXPECT_STREQ(im.options.out_folder_utf8, "rec");
        EXPECT_STREQ(im.map_path, "map.json");
        EXPECT_EQ(im.options.interface_utf8, nullptr);
        EXPECT_EQ(im.options.column_map_utf8, nullptr); // main reads the file
        EXPECT_EQ(import_why({"havne-cli", "import", "csv", "log.csv", "--map",
                              "m.json"}),
                  "import needs the file and the folder to make");
        EXPECT_EQ(import_why({"havne-cli", "import", "csv", "a", "b", "c",
                              "--map", "m.json"}),
                  "import takes one file and one folder");
        EXPECT_EQ(import_why({"havne-cli", "import", "csv", "a", "b", "--map"}),
                  "unexpected '--map'");
        EXPECT_EQ(import_why({"havne-cli", "import", "csv", "a", "b", "--map",
                              "m.json", "--interface", "can0"}),
                  "unexpected '--interface'");
    }
}

TEST(CliTransferTest, ExportsBadFormsAreUsage)
{
    const std::string rows =
        "--rows takes sweep or a number of milliseconds, 1 to 86400000";
    const std::string csvOnly =
        "--layout, --rows, --units and --signal go with --format csv";
    const std::string wideOnly =
        "--rows, --units and --signal go with the wide layout";
    const std::string estimate =
        "--estimate sizes the wide CSV: --format csv, no --layout long";
    const struct {
        std::vector<std::string> args;
        std::string why;
    } bad[] = {
        {{"rec"}, "export needs a recording's folder and the file to write"},
        {{"rec", "out"}, "export needs --format"},
        {{"rec", "out", "--format", "blf"},
         "--format takes folder, csv or pcapng"},
        {{"rec", "out", "x", "--format", "csv"},
         "export takes one recording and one file"},
        {{"rec", "out", "--format", "csv", "--from", "-1"},
         "--from takes seconds, 0 or more"},
        {{"rec", "out", "--format", "csv", "--to", "0"},
         "--to takes seconds after 0"},
        {{"rec", "out", "--format", "csv", "--from", "5", "--to", "5"},
         "--to comes after --from"},
        {{"rec", "out", "--format", "csv", "--scrub"}, "unexpected '--scrub'"},
        {{"rec", "out", "--format", "csv", "--layout", "tall"},
         "--layout takes wide or long"},
        {{"rec", "out", "--format", "csv", "--rows", "0"}, rows},
        {{"rec", "out", "--format", "csv", "--rows", "86400001"}, rows},
        {{"rec", "out", "--format", "csv", "--rows", "ms"}, rows},
        {{"rec", "out", "--format", "csv", "--units", "si"},
         "--units takes metric or imperial"},
        {{"rec", "out", "--format", "csv", "--signal", ""},
         "--signal takes a signal's name"},
        {{"rec", "out", "--format", "pcapng", "--rows", "100"}, csvOnly},
        {{"rec", "out", "--layout", "wide", "--format", "folder"}, csvOnly},
        {{"rec", "out", "--format", "csv", "--layout", "long", "--signal",
          "RPM"},
         wideOnly},
        {{"rec", "out", "--format", "csv", "--layout", "long", "--units",
          "metric"},
         wideOnly},
        {{"rec", "out", "--format", "csv", "--estimate"},
         "--estimate writes no file: give no file to write"},
        {{"rec", "--format", "pcapng", "--estimate"}, estimate},
        {{"rec", "--format", "csv", "--layout", "long", "--estimate"},
         estimate},
        {{"rec", "--format", "csv"},
         "export needs a recording's folder and the file to write"},
    };
    for (const auto& row : bad) {
        std::vector<std::string> w{"havne-cli", "export"};
        w.insert(w.end(), row.args.begin(), row.args.end());
        EXPECT_EQ(export_why(w), row.why) << row.args.back();
    }
}

TEST(CliTransferTest, LongPathsFitTheirLines)
{
    const std::string path(4000, '\x01');
    std::string escaped;
    for (size_t i = 0; i < path.size(); ++i) {
        escaped += "\\u0001";
    }
    const auto text = [](const cli::Line& l) {
        return std::string(l.data(), l.size());
    };
    cli::ExportArgs ex;
    ex.folder = "rec";
    ex.out = path.c_str();
    ex.format_word = "folder";
    ex.options.format = ECUIO_EXPORT_FOLDER;
    ecuio_export_report_t r{};
    std::vector<char> eb(cli::exported_line_bytes(ex));
    cli::Line e(eb.data(), eb.size());
    cli::exported_line(e, ex, r);
    ASSERT_TRUE(e.finish());
    EXPECT_NE(text(e).find("\"file\":\"" + escaped + "\""), std::string::npos);

    cli::ImportArgs im;
    im.folder = path.c_str();
    im.interface_name = path.c_str();
    im.options.format = ECUIO_IMPORT_CANDUMP;
    ecuio_import_report_t ir{};
    std::vector<char> ib(cli::imported_line_bytes(im));
    cli::Line i(ib.data(), ib.size());
    cli::imported_line(i, im, ir);
    ASSERT_TRUE(i.finish());
    EXPECT_NE(text(i).find("\"folder\":\"" + escaped + "\",\"interface\":\"" +
                           escaped + "\""),
              std::string::npos);
}

} // namespace
