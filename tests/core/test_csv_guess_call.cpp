
#include "temp_folder.h"
#include "test_csv_guess_support.h"
#include "../test_paths.h"

namespace {
struct Folder : TempFolder {
    Folder() : TempFolder("ecuio-csv-guess") {}
};

struct Called {
    ecuio_status_t rc = ECUIO_ERR_NOT_IMPLEMENTED;
    std::string text;
    size_t needed = 0;
    ecuio_csv_guess_t report{};
    std::string detail;
    explicit Called(const std::string& path, const char* unit = nullptr)
    {
        std::vector<char> buf(4u << 20);
        rc = ecuio_import_csv_guess(path.c_str(), unit, buf.data(), buf.size(),
                                    &needed, &report);
        detail = ecuio_last_error_detail();
        if (rc == ECUIO_OK) {
            text.assign(buf.data());
        }
    }
    std::string map() const
    {
        return text.substr(report.map_offset, report.map_length);
    }
};

struct Imported {
    ecuio_status_t rc = ECUIO_ERR_NOT_IMPLEMENTED;
    ecuio_import_report_t report{};
    std::string detail;
    Imported(const std::string& in, const std::string& out,
             const std::string& map)
    {
        ecuio_import_options_t o{};
        o.format = ECUIO_IMPORT_CSV;
        o.in_path_utf8 = in.c_str();
        o.out_folder_utf8 = out.c_str();
        o.column_map_utf8 = map.c_str();
        rc = ecuio_import(&o, &report);
        detail = ecuio_last_error_detail();
    }
};

TEST(CsvGuessTest, AFileThatCantBeGuessedSaysWhyWithoutItsPath)
{
    Folder f;
    const std::string gone = f.utf8("no-such-file.csv");
    const Called missing(gone);
    EXPECT_EQ(missing.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(missing.detail.rfind("the file can't be opened: ", 0), 0u)
        << missing.detail;
    EXPECT_EQ(missing.detail.find("no-such-file"), std::string::npos);
    EXPECT_EQ(missing.needed, 0u);
    const Called numbers(f.write("n.csv", "1,2\n3,4\n"));
    EXPECT_EQ(numbers.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(numbers.detail.rfind("no row within the file's first 1000", 0),
              0u)
        << numbers.detail;
}

std::string near_the_reads_end(bool quoted, uint32_t* whole)
{
    std::string text;
    const std::string pre(1100, 'p');
    while (text.size() + pre.size() + 1 < guess::kSearchBytes - 2048) {
        text += pre + "\n";
    }
    text += "time," + std::string(30000, 'N') + ",rpm\n";
    const size_t start = text.size();
    const std::string note(380, 'n');
    uint32_t i = 0;
    while (text.size() - start + note.size() + 16 < guess::kSampleBytes) {
        text += std::to_string(i++) + "," + note + ",800\n";
    }
    *whole = i;
    std::string last_note;
    if (quoted) {
        last_note = "\"";
        while (last_note.size() < 60000) {
            last_note += std::string(99, 'q') + "\n";
        }
        last_note += "\"";
    } else {
        last_note = std::string(60000, 'q');
    }
    const size_t last_at = text.size();
    text += std::to_string(i++) + "," + last_note + ",800\n";
    EXPECT_LT(last_at, guess::kReadMax);
    EXPECT_GT(text.size(), guess::kReadMax);
    while (text.size() < guess::kReadMax + 4096) {
        text += std::to_string(i++) + "," + note + ",800\n";
    }
    return text;
}

TEST(CsvGuessTest, ALongFileIsCutAtALineFeed)
{
    Folder f;
    uint32_t whole = 0;
    const Called plain(f.write("long.csv", near_the_reads_end(false, &whole)));
    ASSERT_EQ(plain.rc, ECUIO_OK) << plain.detail;
    EXPECT_EQ(plain.report.rows_read, whole);
    EXPECT_EQ(plain.text.find("another number of fields"), std::string::npos)
        << plain.text;
    const Called quoted(
        f.write("quoted.csv", near_the_reads_end(true, &whole)));
    ASSERT_EQ(quoted.rc, ECUIO_OK) << quoted.detail;
    EXPECT_EQ(quoted.report.rows_read, whole);
    const Called one_line(
        f.write("one-line.csv", std::string(guess::kReadMax + 1, 'a')));
    EXPECT_EQ(one_line.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(one_line.detail, "the file's first 1152 KiB hold no line end");
}

TEST(CsvGuessTest, OutOfMemoryAnywhereReturns)
{
    Folder f;
    const std::string in = f.write("log.csv", kSimple);
    size_t needed = 0;
    const unsigned long before = news_on_this_thread();
    ASSERT_EQ(ecuio_import_csv_guess(in.c_str(), nullptr, nullptr, 0, &needed,
                                     nullptr),
              ECUIO_OK);
    const unsigned long news = news_on_this_thread() - before;
    ASSERT_GT(news, 10u);
    unsigned long refused_count = 0;
    for (unsigned long n = 1; n <= news; ++n) {
        fail_new_on_this_thread(n);
        const ecuio_status_t rc = ecuio_import_csv_guess(
            in.c_str(), nullptr, nullptr, 0, &needed, nullptr);
        fail_new_on_this_thread(0);
        ASSERT_TRUE(rc == ECUIO_OK || rc == ECUIO_ERR_OUT_OF_MEMORY)
            << "at " << n << ": " << rc;
        refused_count += rc == ECUIO_ERR_OUT_OF_MEMORY ? 1 : 0;
    }
    EXPECT_GT(refused_count, 0u);
}
} // namespace
