
#include "check/layout_check.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "../test_paths.h"

namespace {
using cli::layout::File;
using cli::layout::Json;
using cli::layout::Verdict;

std::string read_file(const std::filesystem::path& p)
{
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
}

std::string text_of(const Json* v)
{
    return v != nullptr && v->is_string() ? cli::layout::utf8_of(v->str) : "";
}

std::vector<std::string> case_names()
{
    std::vector<std::string> names;
    const std::string suffix = ".expect.json";
    for (const auto& e :
         std::filesystem::directory_iterator(ECUIO_LAYOUT_CORPUS)) {
        const std::string f = e.path().filename().string();
        if (f.size() > suffix.size() &&
            f.compare(f.size() - suffix.size(), suffix.size(), suffix) == 0) {
            names.push_back(f.substr(0, f.size() - suffix.size()));
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string read_case(const std::string& name)
{
    std::string bytes =
        read_file(std::filesystem::path(ECUIO_LAYOUT_CORPUS) / (name + ".json"));
    cli::layout::strip_bom(&bytes);
    return bytes;
}

Verdict checked(const std::string& text, const char* as)
{
    return cli::layout::check(text, as);
}

} // namespace

TEST(CliLayoutTest, EveryCaseReadsToItsVerdicts)
{
    for (const std::string& name : case_names()) {
        const std::string text = read_case(name);
        ASSERT_TRUE(cli::layout::valid_utf8(text)) << name;
        Json runs;
        const std::string expected = read_file(
            std::filesystem::path(ECUIO_LAYOUT_CORPUS) / (name + ".expect.json"));
        ASSERT_TRUE(cli::layout::Parser(expected).parse(&runs)) << name;
        ASSERT_TRUE(runs.is_array() && !runs.arr.empty()) << name;
        for (const Json& run : runs.arr) {
            const std::string as = text_of(run.get("as"));
            const std::string where = name + " as " + as;
            const Verdict v = checked(text, as.c_str());
            EXPECT_EQ(v.problem, text_of(run.get("problem"))) << where;
            EXPECT_EQ(v.form, text_of(run.get("form"))) << where;
            if (!v.read) {
                continue;
            }
            EXPECT_EQ(v.pages, static_cast<int>(run.get("pages")->num)) << where;
            EXPECT_EQ(v.cells, static_cast<int>(run.get("cells")->num)) << where;
            const Json* dropped = run.get("dropped");
            EXPECT_EQ(v.dropped_pages,
                      dropped != nullptr
                          ? static_cast<int>(dropped->get("pages")->num)
                          : 0)
                << where;
            EXPECT_EQ(v.dropped_cells,
                      dropped != nullptr
                          ? static_cast<int>(dropped->get("cells")->num)
                          : 0)
                << where;
            const Json* files = run.get("files");
            ASSERT_EQ(v.files.size(), files->arr.size()) << where;
            for (size_t i = 0; i < v.files.size(); ++i) {
                EXPECT_EQ(v.files[i].name, text_of(files->arr[i].get("name")))
                    << where;
                EXPECT_EQ(v.files[i].sha256, text_of(files->arr[i].get("sha256")))
                    << where;
            }
            const Json* notes = run.get("notes");
            ASSERT_EQ(v.notes.size(), notes->arr.size()) << where;
            for (size_t i = 0; i < v.notes.size(); ++i) {
                EXPECT_EQ(v.notes[i], text_of(&notes->arr[i])) << where;
            }
            const Json* first = run.get("first_cell");
            if (first != nullptr) {
                EXPECT_TRUE(v.has_first) << where;
                EXPECT_EQ(v.first_w, static_cast<int>(first->get("w")->num)) << where;
                EXPECT_EQ(v.first_h, static_cast<int>(first->get("h")->num)) << where;
            }
            if (const Json* unnamed = run.get("unnamed")) {
                EXPECT_EQ(v.unnamed, static_cast<int>(unnamed->num)) << where;
            }
        }
    }
}

TEST(CliLayoutTest, NumbersAreWrittenAsJavaScriptWritesThem)
{
    using cli::layout::js_number;
    EXPECT_EQ(js_number(0), "0");
    EXPECT_EQ(js_number(-0.0), "0");
    EXPECT_EQ(js_number(2), "2");
    EXPECT_EQ(js_number(-12), "-12");
    EXPECT_EQ(js_number(0.5), "0.5");
    EXPECT_EQ(js_number(161.5565), "161.5565");
    EXPECT_EQ(js_number(100000), "100000");
    EXPECT_EQ(js_number(1e21), "1e+21");
    EXPECT_EQ(js_number(123456789012345680000.0), "123456789012345680000");
    EXPECT_EQ(js_number(1e-6), "0.000001");
    EXPECT_EQ(js_number(1e-7), "1e-7");
    EXPECT_EQ(js_number(1.5e-7), "1.5e-7");
    EXPECT_EQ(js_number(0.1 + 0.2), "0.30000000000000004");
}

TEST(CliLayoutTest, AFilesNameIsWrittenWithItsLength)
{
    Verdict v = checked(read_case("desktop-ok-with-files"), "desktop");
    ASSERT_FALSE(v.files.empty());
    v.files[0].name = std::string("a\0b.json", 8);
    std::vector<char> buf(cli::layout::layout_line_bytes(v));
    cli::Line l(buf.data(), buf.size());
    cli::layout::layout_line(l, v);
    ASSERT_TRUE(l.finish());
    const std::string line(l.data(), l.size());
    EXPECT_NE(line.find("{\"name\":\"a\\u0000b.json\""), std::string::npos)
        << line;

    v.files.resize(cli::layout::kMaxFiles, v.files[0]);
    for (File& f : v.files) {
        f.name = std::string(cli::layout::kMaxFileName, '\0');
    }
    std::vector<char> tight(cli::layout::layout_line_bytes(v));
    cli::Line t(tight.data(), tight.size());
    cli::layout::layout_line(t, v);
    EXPECT_TRUE(t.finish());
}
