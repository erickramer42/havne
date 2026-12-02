// File/layer: tests/test_cli_transfer.cpp | test_cli, Qt-free, C++17
// Testing: UNIT: CliTransferTest (test_cli)
//
// cli/transfer_lines.h: export's and import's arguments and their lines.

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

    /* The CSV's shape (ADR-0056 section 5): wide by default, its rows,
     * units and columns; long with none of them */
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

TEST(CliTransferTest, ExportsBadFormsAreUsage)
{
    EXPECT_EQ(export_why({"havne-cli", "export", "rec"}),
              "export needs a recording's folder and the file to write");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out"}),
              "export needs --format");
    EXPECT_EQ(
        export_why({"havne-cli", "export", "rec", "out", "--format", "blf"}),
        "--format takes folder, csv or pcapng");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "x", "--format",
                          "csv"}),
              "export takes one recording and one file");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--from", "-1"}),
              "--from takes seconds, 0 or more");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--to", "0"}),
              "--to takes seconds after 0");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--from", "5", "--to", "5"}),
              "--to comes after --from");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--scrub"}),
              "unexpected '--scrub'");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--layout", "tall"}),
              "--layout takes wide or long");
    for (const char* bad : {"0", "1.5", "86400001", "ms", ""}) {
        EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                              "csv", "--rows", bad}),
                  "--rows takes sweep or a number of milliseconds, 1 to "
                  "86400000")
            << bad;
    }
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--units", "si"}),
              "--units takes metric or imperial");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--signal", ""}),
              "--signal takes a signal's name");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "pcapng", "--rows", "100"}),
              "--layout, --rows, --units and --signal go with --format csv");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--layout",
                          "wide", "--format", "folder"}),
              "--layout, --rows, --units and --signal go with --format csv");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--layout", "long", "--signal", "RPM"}),
              "--rows, --units and --signal go with the wide layout");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--layout", "long", "--units", "metric"}),
              "--rows, --units and --signal go with the wide layout");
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

std::string text(const cli::Line& l)
{
    return std::string(l.data(), l.size());
}

// An interval with no fewer rows than every sweep thins nothing, and its
// lines say so; the sweep is sized beside --rows' interval for the rule
TEST(CliTransferTest, AnIntervalThatThinsNothingSaysSo)
{
    EXPECT_EQ(cli::with_sweep({100u}), (std::vector<uint32_t>{100u, 0u}));
    EXPECT_EQ(cli::with_sweep({0u, 100u, 250u}),
              (std::vector<uint32_t>{0u, 100u, 250u}));
    EXPECT_TRUE(cli::no_fewer_than_sweep(100, 40, 40));
    EXPECT_TRUE(cli::no_fewer_than_sweep(100, 41, 40));
    EXPECT_FALSE(cli::no_fewer_than_sweep(100, 39, 40));
    EXPECT_FALSE(cli::no_fewer_than_sweep(0, 40, 40));
    EXPECT_FALSE(cli::no_fewer_than_sweep(100, 40, UINT64_MAX));
    /* no row at all (a range holding no sample): no rate to be slower than */
    EXPECT_FALSE(cli::no_fewer_than_sweep(100, 0, 0));

    const uint32_t rows[] = {100u, 250u, 0u};
    ecuio_export_estimate_t sized[3] = {};
    sized[0].rows = 40;
    sized[1].rows = 16;
    sized[2].rows = 40;
    for (ecuio_export_estimate_t& s : sized) {
        s.columns = 2;
    }
    EXPECT_EQ(cli::sweep_rows_of(rows, sized, 3), 40u);
    EXPECT_EQ(cli::sweep_rows_of(rows, sized, 2), UINT64_MAX);
    char buf[512];
    cli::Line l(buf, sizeof buf);
    /* the first two shown, the sweep sized for the rule alone */
    cli::estimate_line(l, rows, sized, 2, 0, 40);
    EXPECT_EQ(text(l),
              "{\"type\":\"estimate\",\"format\":\"csv\",\"layout\":\"wide\","
              "\"columns\":2,\"missing\":0,\"sizes\":[{\"row_ms\":100,"
              "\"rows\":40,\"bytes\":0,\"no_fewer_than_sweep\":true},"
              "{\"row_ms\":250,\"rows\":16,\"bytes\":0}]}");

    Args g({"havne-cli", "export", "rec", "grid.csv", "--format", "csv",
            "--rows", "100"});
    cli::ExportArgs grid;
    std::string why;
    ASSERT_TRUE(cli::parse_export(g.argc(), g.argv.data(), grid, &why));
    ecuio_export_report_t r{};
    r.rows = 40;
    char out[1024];
    cli::Line yes(out, sizeof out);
    cli::exported_line(yes, grid, r, 0, true);
    EXPECT_NE(text(yes).find("\"row_ms\":100,\"missing\":0,"
                             "\"no_fewer_than_sweep\":true,\"left_out\""),
              std::string::npos)
        << text(yes);
    cli::Line no(out, sizeof out);
    cli::exported_line(no, grid, r, 0, false);
    EXPECT_EQ(text(no).find("no_fewer_than_sweep"), std::string::npos)
        << text(no);
}

// With no --map the map is guessed: --time-unit gives a plain time its
// unit, --print-map prints the guess and takes no folder
TEST(CliTransferTest, ImportGuessesACsvsMapWithoutOne)
{
    Args a(
        {"havne-cli", "import", "csv", "log.csv", "rec", "--time-unit", "ms"});
    cli::ImportArgs im;
    std::string why;
    ASSERT_TRUE(cli::parse_import(a.argc(), a.argv.data(), im, &why)) << why;
    EXPECT_EQ(im.map_path, nullptr);
    EXPECT_STREQ(im.time_unit, "ms");
    EXPECT_FALSE(im.print_map);
    EXPECT_STREQ(im.options.out_folder_utf8, "rec");
    Args b({"havne-cli", "import", "csv", "--print-map", "log.csv"});
    cli::ImportArgs printed;
    ASSERT_TRUE(cli::parse_import(b.argc(), b.argv.data(), printed, &why))
        << why;
    EXPECT_TRUE(printed.print_map);
    EXPECT_EQ(printed.time_unit, nullptr);
    EXPECT_STREQ(printed.options.in_path_utf8, "log.csv");
    EXPECT_EQ(printed.folder, nullptr);
    for (const char* unit : {"s", "ms", "us"}) {
        Args c({"havne-cli", "import", "csv", "log.csv", "rec", "--time-unit",
                unit});
        cli::ImportArgs each;
        ASSERT_TRUE(cli::parse_import(c.argc(), c.argv.data(), each, &why))
            << unit;
        EXPECT_STREQ(each.time_unit, unit);
    }
    for (const char* bad : {"S", "sec", "h", ""}) {
        EXPECT_EQ(import_why({"havne-cli", "import", "csv", "log.csv", "rec",
                              "--time-unit", bad}),
                  "--time-unit takes s, ms or us")
            << bad;
    }
    EXPECT_EQ(import_why({"havne-cli", "import", "csv", "log.csv", "rec",
                          "--print-map"}),
              "import csv --print-map takes one file and no folder");
    EXPECT_EQ(import_why({"havne-cli", "import", "csv", "log.csv",
                          "--print-map", "rec"}),
              "import csv --print-map takes one file and no folder");
    EXPECT_EQ(import_why({"havne-cli", "import", "csv", "log.csv", "rec",
                          "--map", "m.json", "--time-unit", "s"}),
              "--time-unit is a guessed map's: a map given with --map names "
              "its own");
    EXPECT_EQ(import_why({"havne-cli", "import", "csv", "log.csv",
                          "--print-map", "--map", "m.json"}),
              "--print-map prints a guessed map: give no --map");
    EXPECT_EQ(import_why({"havne-cli", "import", "csv", "--print-map"}),
              "import needs the file and the folder to make");
    EXPECT_EQ(import_why({"havne-cli", "import", "candump", "bus.log", "rec",
                          "--time-unit", "s"}),
              "unexpected '--time-unit'");
    EXPECT_EQ(import_why(
                  {"havne-cli", "import", "candump", "bus.log", "--print-map"}),
              "unexpected '--print-map'");
}

// The guess's text on one line, its keys the line's own: every line
// break and the indent after it go, a string's spaces stay
TEST(CliTransferTest, AGuessIsOneLine)
{
    /* Spaces inside a string stay, an escaped quote doesn't end one */
    const std::string guess_text =
        "{\n\"map\": {\n  \"havne_column_map\": 1,\n"
        "  \"signals\": [\n    {\"column\": \"Load  [%]\""
        ", \"name\": \"a\\nb, \\\"c d\\\": e\"}\n  ]\n},\n"
        "\"columns\": [\n  {\"column\": \"x\", "
        "\"used\": true}\n],\n\"notes\": [\"a, b: c\"]\n}\n";
    EXPECT_EQ(cli::one_line(guess_text),
              "{\"map\":{\"havne_column_map\":1,\"signals\":[{\"column\":"
              "\"Load  [%]\",\"name\":\"a\\nb, \\\"c d\\\": e\"}]},"
              "\"columns\":[{\"column\":\"x\",\"used\":true}],"
              "\"notes\":[\"a, b: c\"]}");
    std::vector<char> buf(cli::guessed_line_bytes(guess_text));
    cli::Line l(buf.data(), buf.size());
    cli::guessed_line(l, guess_text);
    ASSERT_TRUE(l.finish());
    EXPECT_EQ(text(l).rfind("{\"type\":\"guessed\",\"map\":{", 0), 0u)
        << text(l);
    EXPECT_EQ(text(l).find('\n'), text(l).size() - 1);
}

// Paths at their longest escape (every byte a control character's six)
// still fit the lines they size, so a line is never cut or dropped
TEST(CliTransferTest, LongPathsFitTheirLines)
{
    const std::string path(4000, '\x01');
    std::string escaped;
    for (size_t i = 0; i < path.size(); ++i) {
        escaped += "\\u0001";
    }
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
    EXPECT_NE(text(e).find("\"vin_masked\":0}}"), std::string::npos);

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
    EXPECT_NE(text(i).find("\"duration_us\":0}"), std::string::npos);
}

} // namespace

TEST(CliTransferTest, ExportEstimatesTheWideCsvAndNamesNoFile)
{
    Args a({"havne-cli", "export", "rec", "--format", "csv", "--estimate"});
    cli::ExportArgs ex;
    std::string why;
    ASSERT_TRUE(cli::parse_export(a.argc(), a.argv.data(), ex, &why)) << why;
    EXPECT_TRUE(ex.estimate);
    EXPECT_STREQ(ex.options.folder_utf8, "rec");
    EXPECT_EQ(ex.options.out_path_utf8, nullptr);
    EXPECT_EQ(cli::estimate_intervals(ex),
              (std::vector<uint32_t>{0u, 100u, 250u}));

    Args b({"havne-cli", "export", "rec", "--format", "csv", "--rows", "40",
            "--estimate"});
    cli::ExportArgs one;
    ASSERT_TRUE(cli::parse_export(b.argc(), b.argv.data(), one, &why)) << why;
    EXPECT_EQ(cli::estimate_intervals(one), (std::vector<uint32_t>{40u}));

    Args c({"havne-cli", "export", "rec", "--format", "csv", "--rows", "sweep",
            "--estimate"});
    cli::ExportArgs sweep;
    ASSERT_TRUE(cli::parse_export(c.argc(), c.argv.data(), sweep, &why)) << why;
    EXPECT_EQ(cli::estimate_intervals(sweep), (std::vector<uint32_t>{0u}));

    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "out", "--format",
                          "csv", "--estimate"}),
              "--estimate writes no file: give no file to write");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "--format", "pcapng",
                          "--estimate"}),
              "--estimate sizes the wide CSV: --format csv, no --layout long");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "--format", "csv",
                          "--layout", "long", "--estimate"}),
              "--estimate sizes the wide CSV: --format csv, no --layout long");
    EXPECT_EQ(export_why({"havne-cli", "export", "rec", "--format", "csv"}),
              "export needs a recording's folder and the file to write");
}

TEST(CliTransferTest, TheEstimateLineSaysWhatCoreSized)
{
    const uint32_t rows[] = {0u, 250u};
    ecuio_export_estimate_t sized[2] = {};
    sized[0].rows = 40;
    sized[0].bytes = 1200;
    sized[0].columns = 3;
    sized[1].rows = 8;
    sized[1].bytes = 260;
    sized[1].columns = 3;
    char buf[512];
    cli::Line l(buf, sizeof buf);
    cli::estimate_line(l, rows, sized, 2, 1);
    EXPECT_EQ(text(l),
              "{\"type\":\"estimate\",\"format\":\"csv\",\"layout\":\"wide\","
              "\"columns\":3,\"missing\":1,\"sizes\":[{\"row_ms\":0,"
              "\"rows\":40,\"bytes\":1200},{\"row_ms\":250,\"rows\":8,"
              "\"bytes\":260}]}");
}
