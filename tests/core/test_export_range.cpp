
#include "test_export_support.h"

namespace {
TEST(FolderExportTest, TheSessionKeysAreKeptInTheUri)
{
    Folder f;
    recording(f, row(1000, 0x7E8, 0, {0x02, 0x41, 0x00}), "",
              "uri  elm327://COM3?profile=uds-generic&did=F40C&session=03&"
              "keepalive_ms=2000&packframes=1\nprofile  uds-generic\n");
    FolderExported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_NE(e.files["events.log"].find(
                  "\nuri  elm327://<address>?profile=uds-generic&did=F40C&"
                  "session=03&keepalive_ms=2000&packframes=1\n"),
              std::string::npos)
        << e.files["events.log"];

    Folder g;
    recording(g, row(1000, 0x7E8, 0, {0x02, 0x41, 0x00}), "",
              "uri  elm327://COM3?profile=uds-generic&session=0 3\n"
              "profile  uds-generic\n");
    FolderExported d(g);
    ASSERT_EQ(d.rc, ECUIO_OK) << d.detail;
    EXPECT_NE(d.files["events.log"].find(
                  "\nuri  elm327://<address>?profile=uds-generic\n"),
              std::string::npos)
        << d.files["events.log"];

    Folder h;
    recording(h, row(1000, 0x7E8, 0, {0x02, 0x41, 0x00}), "",
              "uri  j2534://C:/Vendor/vx.dll?profile=obd2&hold=0\n"
              "profile  obd2\n");
    FolderExported j(h);
    ASSERT_EQ(j.rc, ECUIO_OK) << j.detail;
    EXPECT_NE(j.files["events.log"].find(
                  "\nuri  j2534://<path>?profile=obd2&hold=0\n"),
              std::string::npos)
        << j.files["events.log"];
}

TEST(FolderExportTest, AnEventsLogOfAnotherFormatIsLeftOut)
{
    Folder f;
    recording(f, row(1000, 0x123, 0, {0x01}));
    f.write("rec/events.log", "Havne session recording (ADR-0017)\n"
                              "uri  elm327://COM3\n");
    FolderExported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.files.size(), 1u);
    EXPECT_EQ(e.files.count("frames.csv"), 1u);
    EXPECT_EQ(e.report.files, 1u);
    EXPECT_EQ(e.report.files_left_out, 1u);
    EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_ACTIVITY], 0u);
}

TEST(FolderExportTest, AnIdentityValueInAnyFileFailsTheCopy)
{
    {
        SCOPED_TRACE("the recording's VIN as a marker's label");
        Folder f;
        whole_recording(f);
        f.write("rec/markers.csv",
                std::string("host_us,label\n1500000,") + kVin + "\n");
        FolderExported e(f);
        EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(e.report.failed_class,
                  ECUIO_EXPORT_LEFT_OUT_TEXT_VALUES + 1);
        EXPECT_EQ(e.detail, "the check found a text signal's value in the "
                            "copy's markers.csv: nothing was written");
        EXPECT_EQ(e.report.files, 0u);
        EXPECT_FALSE(fs::exists(f.path / "copy"));
        EXPECT_FALSE(partial_left(f.path, "copy"));
    }
    {
        SCOPED_TRACE("a DID echoing the VIN as it crossed the bus");
        Folder f;
        recording(
            f,
            row(1000, 0x7E8, kWhole, text_bytes({0x49, 0x02, 0x01}, kVin)) +
                row(2000, 0x7E8, 0,
                    {0x10, 0x14, 0x62, 0xD8, 0x01, 'Z', 'Z', 'Z'}) +
                row(2100, 0x7E0, 0, {0x30, 0, 0, 0, 0, 0, 0, 0}) +
                row(2200, 0x7E8, 0, {0x21, 'F', 'A', 'K', 'E', '1', '1', 'M'}) +
                row(2300, 0x7E8, 0, {0x22, '0', '0', '0', '0', '0', '0', '1'}),
            "2000,RPM,1726,rpm\n");
        FolderExported e(f);
        EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(e.report.failed_class,
                  ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION + 1);
        EXPECT_EQ(e.detail,
                  "the check found an identification reply's value in a "
                  "message the export would write: nothing was written");
        EXPECT_FALSE(fs::exists(f.path / "copy"));
        EXPECT_FALSE(partial_left(f.path, "copy"));
    }
    {
        SCOPED_TRACE("a VIN's shape in a message delivered whole, which "
                     "frames.csv holds only as hex");
        Folder f;
        recording(
            f, row(2000, 0x7E8, kWhole, text_bytes({0x62, 0xD8, 0x01}, kVin)),
            "2000,RPM,1726,rpm\n");
        FolderExported e(f);
        EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(e.report.failed_class, ECUIO_EXPORT_LEFT_OUT_VIN_SHAPED + 1);
        EXPECT_EQ(e.detail,
                  "the check found a VIN-shaped token in a message the export "
                  "would write: nothing was written");
        EXPECT_FALSE(fs::exists(f.path / "copy"));
        EXPECT_FALSE(partial_left(f.path, "copy"));
    }
    {
        SCOPED_TRACE("a calibration ID in signals.json");
        Folder f;
        recording(f,
                  row(1000, 0x7E8, kWhole,
                      text_bytes({0x49, 0x04, 0x01}, "FAKECAL-01")),
                  "2000,RPM,1726,rpm\n");
        f.write("rec/signals.json",
                R"({"havne_signals":1,"name":"T","notes":"FAKECAL-01",)"
                R"("source":{"name":"t"},"ecus":[{"id":"pcm","rx":"7E8"}],)"
                R"("signals":[{"key":"a","name":"A","read":{"service":"22",)"
                R"("number":"D100"},"field":{"byte":0}}]})"
                "\n");
        FolderExported e(f);
        EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(e.report.failed_class,
                  ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION + 1);
        EXPECT_EQ(e.detail, "the check found an identification reply's "
                            "value in the copy's signals.json: nothing was "
                            "written");
        EXPECT_FALSE(fs::exists(f.path / "copy"));
        EXPECT_FALSE(partial_left(f.path, "copy"));
    }
}

TEST(FolderExportTest, ARefusedCopyWritesNothing)
{
    Folder f;
    whole_recording(f);
    fs::create_directories(f.path / "copy");
    FolderExported there(f);
    EXPECT_EQ(there.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(there.detail, "the folder exists already");

    Folder empty;
    FolderExported none(empty);
    EXPECT_EQ(none.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(none.detail, "the folder has no frames.csv or signals.csv");
    EXPECT_FALSE(fs::exists(empty.path / "copy"));

    Folder bad;
    whole_recording(bad);
    bad.write("rec/latency.csv", "t_s,ecu\nsoon,7E8\n");
    FolderExported b(bad);
    EXPECT_EQ(b.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(b.detail, "latency.csv line 2: t_s isn't a time in seconds");
    EXPECT_FALSE(partial_left(bad.path, "copy"));

    Folder formula;
    recording(formula, "", "1000,=RPM,1726,rpm\n");
    FolderExported s(formula);
    EXPECT_EQ(s.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_NE(s.detail.find("starts as a spreadsheet formula"),
              std::string::npos)
        << s.detail;
    FolderExported raw(formula, ECUIO_EXPORT_RAW);
    EXPECT_EQ(raw.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_FALSE(fs::exists(formula.path / "copy"));
}

TEST(ScrubFramesTest, ATextDefsMessagesAreLeftOutByTheSetsDef)
{
    const std::string json =
        R"({"havne_signals": 1, "name": "Scrub test", )"
        R"("source": {"name": "test_export"}, )"
        R"("ecus": [{"id": "pcm", "rx": "7E8"}], )"
        R"("signals": [{"key": "ecu_name", "name": "ECU name", "ecu": "pcm", )"
        R"("read": {"service": "22", "number": "D802"}, )"
        R"("field": {"byte": 0}, "kind": "text"}]})";
    ecuio_signal_file_t* file = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(json.data(), json.size(), &file), ECUIO_OK)
        << ecuio_last_error_detail();
    Source s;
    s.frames = {
        {1000, 0x7E8, kWhole, text_bytes({0x62, 0xD8, 0x02}, "ECM-HavneSim")},
        {2000, 0x7E8, 0, {0x10, 0x0F, 0x62, 0xD8, 0x02, 'E', 'C', 'M'}},
        {2100, 0x7E0, 0, {0x30, 0, 0, 0, 0, 0, 0, 0}},
        {2200, 0x7E8, 0, {0x21, '-', 'H', 'a', 'v', 'n', 'e', 'S'}},
        {2300, 0x7E8, 0, {0x22, 'i', 'm', 0, 0, 0, 0, 0}},
        {3000, 0x7E8, kWhole, {0x62, 0xD8, 0x03, 0x01, 0x02}},
    };
    Scrubbed r(s, ecuio_signal_file_set(file));
    EXPECT_EQ(r.rc, ECUIO_OK) << r.detail;
    EXPECT_EQ(r.keep, (std::vector<uint8_t>{0, 0, 1, 0, 0, 1}));
    EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_TEXT_VALUES], 4u);
    EXPECT_EQ(r.report.frames, 2u);

    Scrubbed all(s);
    EXPECT_EQ(all.rc, ECUIO_OK) << all.detail;
    EXPECT_EQ(all.keep, std::vector<uint8_t>(6, 1));
    ecuio_signal_file_free(file);
}

TEST(ScrubFramesTest, AnIdentityValueOrAVinShapeInAKeptFrameFailsIt)
{
    const Mem vin_reply{1000, 0x7E8, kWhole,
                        text_bytes({0x49, 0x02, 0x01}, kVin)};
    const Mem echo{2000, 0x7E8, kWhole, text_bytes({0x62, 0xD8, 0x01}, kVin)};
    {
        SCOPED_TRACE("delivered whole");
        Source s;
        s.frames = {vin_reply, echo};
        Scrubbed r(s);
        EXPECT_EQ(r.rc, ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(r.report.failed_class,
                  ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION + 1);
        EXPECT_EQ(r.report.frames, 0u);
        EXPECT_EQ(r.keep, none_kept(2));
        EXPECT_EQ(r.detail,
                  "the check found an identification reply's value in a "
                  "frame the export would write: nothing was written");
    }
    {
        SCOPED_TRACE("as it crossed the bus, after the reply");
        Source s;
        s.frames = {
            {500, 0x7E8, 0, {0x10, 0x14, 0x62, 0xD8, 0x01, 'Z', 'Z', 'Z'}},
            {600, 0x7E0, 0, {0x30, 0, 0, 0, 0, 0, 0, 0}},
            {700, 0x7E8, 0, {0x21, 'F', 'A', 'K', 'E', '1', '1', 'M'}},
            {800, 0x7E8, 0, {0x22, '0', '0', '0', '0', '0', '0', '1'}},
            vin_reply,
        };
        Scrubbed r(s);
        EXPECT_EQ(r.rc, ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(r.report.failed_class,
                  ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION + 1);
        EXPECT_EQ(r.keep, none_kept(5));
    }
    {
        SCOPED_TRACE("with no identification reply: the VIN's shape");
        Source s;
        s.frames = {echo};
        Scrubbed r(s);
        EXPECT_EQ(r.rc, ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(r.report.failed_class, ECUIO_EXPORT_LEFT_OUT_VIN_SHAPED + 1);
        EXPECT_EQ(r.detail,
                  "the check found a VIN-shaped token in a frame the export "
                  "would write: nothing was written");
        EXPECT_EQ(r.detail.find(kVin), std::string::npos);
        EXPECT_EQ(r.keep, none_kept(1));
    }
}

TEST(ScrubFramesTest, ArgumentsACancelAndAFrameTooLongAreRefused)
{
    Source s;
    s.frames = {{1000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF8}},
                {2000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF9}}};
    uint8_t keep[2] = {7, 7};
    ecuio_export_report_t r{};
    r.frames = 9;
    EXPECT_EQ(ecuio_scrub_frames(2, nullptr, &s, nullptr, 0, keep, &r),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(r.frames, 0u);
    EXPECT_EQ(keep[0] + keep[1], 0) << "any failure leaves keep all zero";
    EXPECT_EQ(ecuio_scrub_frames(2, give, &s, nullptr, 0, nullptr, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    keep[0] = keep[1] = 7;
    EXPECT_EQ(ecuio_scrub_frames(2, give, &s, nullptr, 1, keep, nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(keep[0] + keep[1], 0);
    EXPECT_EQ(s.calls, 0u) << "refused before any frame is asked for";
    EXPECT_EQ(ecuio_scrub_frames(0, give, &s, nullptr, 0, nullptr, &r),
              ECUIO_OK);
    EXPECT_EQ(r.frames, 0u);

    s.cancel_at = 3;
    EXPECT_EQ(ecuio_scrub_frames(2, give, &s, nullptr, 0, keep, &r),
              ECUIO_ERR_CANCELED);
    EXPECT_EQ(keep[0] + keep[1], 0);
    EXPECT_EQ(s.calls, 4u);

    s.cancel_at = SIZE_MAX;
    s.calls = 0;
    s.length_past = ECUIO_FRAME_DATA_MAX + 1;
    EXPECT_EQ(ecuio_scrub_frames(2, give, &s, nullptr, 0, keep, &r),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "frame 0 holds more bytes than a frame can");

    s.length_past = 0;
    EXPECT_EQ(ecuio_scrub_frames(2, give, &s, nullptr, 0, keep, &r), ECUIO_OK);
    EXPECT_EQ(keep[0] + keep[1], 2);
    EXPECT_EQ(r.frames, 2u);
}

std::vector<Mem> serial_with_a_malformed_frame()
{
    const std::vector<uint8_t> msg =
        text_bytes({0x62, 0xF1, 0x8C}, "SERIALFAKE-0123456789ABCDEFGHI");
    auto cf = [&msg](uint8_t sn, size_t at) {
        std::vector<uint8_t> d{static_cast<uint8_t>(0x20 | sn)};
        for (size_t k = 0; k < 7; ++k) {
            d.push_back(at + k < msg.size() ? msg[at + k] : 0);
        }
        return d;
    };
    return {
        {1000,
         0x7E8,
         0,
         {0x10, 0x21, msg[0], msg[1], msg[2], msg[3], msg[4], msg[5]}},
        {2000, 0x7E8, 0, cf(1, 6)},
        {3000, 0x7E8, 0, {0, 0, 0, 0, 0, 0, 0, 0}},
        {4000, 0x7E8, 0, cf(2, 13)},
        {5000, 0x7E8, 0, cf(3, 20)},
        {6000, 0x7E8, 0, cf(4, 27)},
        {7000, 0x7E0, 0, {0x02, 0x01, 0x0C, 0, 0, 0, 0, 0}},
    };
}

TEST(ScrubFramesTest, AMalformedFrameInAMessageTearsAllOfIt)
{
    {
        Source s;
        s.frames = serial_with_a_malformed_frame();
        Scrubbed r(s);
        ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
        EXPECT_EQ(r.keep, (std::vector<uint8_t>{0, 0, 0, 0, 0, 0, 1}));
        EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE], 6u);
        EXPECT_EQ(r.report.frames, 1u);
    }
    {
        const uint32_t x = ECUIO_FRAME_FLAG_EXTENDED;
        Source s;
        s.frames = {
            {1000, 0x18DAF910, x, text_bytes({0x21}, "FAKE11M")},
            {2000, 0x18DAF910, x, text_bytes({0x22}, "0000001")},
            {3000, 0x18DAF110, x, text_bytes({0x21}, "FAKE11M")},
            {4000, 0x7E0, 0, {0x21, 0, 0, 0, 0, 0, 0, 0}},
        };
        Scrubbed r(s);
        ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
        EXPECT_EQ(r.keep, (std::vector<uint8_t>{0, 0, 0, 0}))
            << "a torn segment on a request ID is left out too";
        EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE], 4u);
    }
}

TEST(ScrubFramesTest, ATornMessageOnARequestIdIsLeftOut)
{
    const std::vector<Mem> frames = {
        {1000, 0x7E0, 0, {0x10, 0x0A, 0x27, 0x02, 0x11, 0x22, 0x33, 0x44}},
        {2000, 0x7DF, 0, {0x10, 0x09, 0x2E, 0xF1, 0x90, 0x41, 0x42, 0x43}},
        {3000, 0x7E0, 0, {0x02, 0x01, 0x0C, 0, 0, 0, 0, 0}},
    };
    Source s;
    s.frames = frames;
    Scrubbed r(s);
    ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
    EXPECT_EQ(r.keep, (std::vector<uint8_t>{0, 0, 1}));
    EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE], 2u);

    Folder f;
    recording(f, rows_of(frames));
    Exported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE], 2u);
    ASSERT_EQ(e.pcap.packets.size(), 1u);
    EXPECT_EQ(e.report.flags, 0u) << "a capture's recording";
    FolderExported copy(f);
    ASSERT_EQ(copy.rc, ECUIO_OK) << copy.detail;
    EXPECT_EQ(copy.report.flags, 0u);
}

TEST(ExportTest, AnImportedLogsAccessFramesAreWrittenAndSaidSo)
{
    const std::string rows =
        row(1000, 0x7E8, 0, {0x06, 0x67, 0x01, 0x11, 0x22, 0x33, 0x44}) +
        row(2000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF8});
    Folder f;
    recording(f, rows, "",
              "import  candump log, interface can0\nimport  cut short\n"
              "profile  raw\n");
    Exported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.pcap.packets.size(), 2u) << "scrubbing is a capture's";
    EXPECT_EQ(e.report.flags, ECUIO_EXPORT_REPORT_ACCESS_UNCUT);
    Exported raw(f, ECUIO_EXPORT_RAW, 0, 0, "raw.pcapng");
    ASSERT_EQ(raw.rc, ECUIO_OK) << raw.detail;
    EXPECT_EQ(raw.report.flags, 0u) << "raw says it isn't scrubbed already";
    FolderExported copy(f);
    ASSERT_EQ(copy.rc, ECUIO_OK) << copy.detail;
    EXPECT_EQ(copy.report.flags, ECUIO_EXPORT_REPORT_ACCESS_UNCUT);
    const std::string& events = copy.files["events.log"];
    const std::string marker =
        "\nimport  a log: its seed, key and memory frames as it holds them\n";
    const size_t at = events.find(marker);
    ASSERT_NE(at, std::string::npos) << events;
    EXPECT_EQ(events.find("\nimport  ", at + 1), std::string::npos)
        << "one fixed line for the log's two";
    EXPECT_EQ(copy.report.left_out[ECUIO_EXPORT_LEFT_OUT_ACTIVITY], 2u);

    const std::string from = f.utf8("copy");
    const std::string out = f.utf8("again.pcapng");
    ecuio_export_options_t o{};
    o.format = ECUIO_EXPORT_PCAPNG;
    o.folder_utf8 = from.c_str();
    o.out_path_utf8 = out.c_str();
    ecuio_export_report_t again{};
    ASSERT_EQ(ecuio_export(&o, &again), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(again.flags, ECUIO_EXPORT_REPORT_ACCESS_UNCUT)
        << "the copy still holds the log's uncut frames";
}

TEST(ScrubFramesTest, AnFdFrameOnAReplyIdIsLeftOut)
{
    const uint32_t fd = ECUIO_FRAME_FLAG_FD;
    Source s;
    s.frames = {
        {1000, 0x7E8, fd,
         text_bytes({0x00, 0x13, 0x49, 0x04, 0x01}, "CALIDFAKE0000001")},
        {2000, 0x18DAF110, fd | ECUIO_FRAME_FLAG_EXTENDED,
         text_bytes({0x00, 0x13, 0x49, 0x04, 0x01}, "CALIDFAKE0000002")},
        {3000, 0x123, fd, std::vector<uint8_t>(12, 0x55)},
        {4000, 0x7E8, fd, {0x04, 0x41, 0x0C, 0x1A, 0xF8}},
    };
    Scrubbed r(s);
    ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
    EXPECT_EQ(r.keep, (std::vector<uint8_t>{0, 0, 1, 1}));
    EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE], 2u);

    Folder f;
    recording(
        f, row(1000, 0x7E8, ECUIO_FRAME_FLAG_FD,
               text_bytes({0x00, 0x13, 0x49, 0x04, 0x01}, "CALIDFAKE0000001")) +
               row(2000, 0x123, ECUIO_FRAME_FLAG_FD,
                   std::vector<uint8_t>(12, 0x55)));
    Exported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE], 1u);
    ASSERT_EQ(e.pcap.packets.size(), 1u);
    EXPECT_EQ(e.pcap.packets[0].can_id(), 0x123u);
    EXPECT_EQ(e.bytes.find("CALIDFAKE"), std::string::npos);
    Exported raw(f, ECUIO_EXPORT_RAW, 0, 0, "raw.pcapng");
    ASSERT_EQ(raw.rc, ECUIO_OK) << raw.detail;
    EXPECT_EQ(raw.pcap.packets.size(), 2u);
}

TEST(ScrubFramesTest, ASeedAKeyOrMemoryNoCaptureCutIsLeftOut)
{
    const uint32_t whole = ECUIO_FRAME_FLAG_REASSEMBLED;
    Source s;
    s.frames = {
        {1000, 0x7E8, whole, {0x67, 0x01, 0x11, 0x22, 0x33, 0x44}},
        {2000, 0x7E8, whole, {0x63, 0x11, 0x22, 0x33}},
        {3000, 0x7E8, whole | ECUIO_FRAME_FLAG_ACCESS_CUT,
         {0x67, 0x01, 0x00, 0x00, 0x00, 0x00}},
        {4000, 0x7E8, 0, {0x06, 0x67, 0x01, 0x11, 0x22, 0x33, 0x44}},
        {4500, 0x7E8, ECUIO_FRAME_FLAG_ACCESS_CUT,
         {0x06, 0x67, 0x01, 0x00, 0x00, 0x00, 0x00}},
        {5000, 0x123, 0, {0x63, 0x11, 0x22}},
        {6000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF8}},
        {7000, 0x7E8, whole, {0x67, 0x01}},
    };
    Scrubbed r(s);
    ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
    EXPECT_EQ(r.keep, (std::vector<uint8_t>{0, 0, 1, 0, 1, 1, 1, 1}));
    EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_ACCESS], 3u);
    EXPECT_EQ(r.report.frames, 5u);
}

TEST(ExportTest, AKLineFrameIsLeftOutAndCountedByEveryExportNeverMasked)
{
    const uint32_t kline = ECUIO_FRAME_FLAG_KLINE;
    const std::string rows =
        row(1000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF8}) +
        row(2000, ECUIO_KLINE_KEY(0x10), kline, {0x61, 0x01, 0xAA, 0xBB}) +
        row(3000, ECUIO_KLINE_TX_KEY(0x10), kline,
            {0x10, 0x0A, 0x62, 0xF1, 0x90, 0x41, 0x42, 0x43}) +
        row(4000, ECUIO_KLINE_KEY(0x10), kline | kWhole,
            {0x5A, 0x90, 0x57, 0x30, 0x4C}) +
        row(5000, 0x010, 0, {0x03, 0x41, 0x0D, 0x00});
    Folder f;
    recording(f, rows, "1000,rpm,1726,rpm\n");
    const std::string kline_bytes[] = {"AA BB", "62 F1 90", "5A 90 57"};
    for (uint32_t flags : {0u, ECUIO_EXPORT_RAW}) {
        SCOPED_TRACE(flags);
        const std::string name = flags == 0 ? "out.pcapng" : "raw.pcapng";
        Exported e(f, flags, 0, 0, name);
        ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
        EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_KLINE], 3u);
        EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION], 0u)
            << "judged K-line before any ISO-TP rule";
        EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE], 0u);
        EXPECT_EQ(e.report.frames, 2u);
        ASSERT_EQ(e.pcap.packets.size(), 2u);
        EXPECT_EQ(e.pcap.packets[0].can_id(), 0x7E8u);
        EXPECT_EQ(e.pcap.packets[1].can_id(), 0x010u)
            << "the CAN frame of the address alone";
        EXPECT_NE(e.bytes.find("3 K-line frames"), std::string::npos);
        EXPECT_EQ(e.pcap.packets[1].payload(),
                  (std::vector<uint8_t>{0x03, 0x41, 0x0D, 0x00}));

        const std::string copy = flags == 0 ? "copy" : "raw-copy";
        FolderExported c(f, flags, 0, 0, copy);
        ASSERT_EQ(c.rc, ECUIO_OK) << c.detail;
        EXPECT_EQ(c.report.left_out[ECUIO_EXPORT_LEFT_OUT_KLINE], 3u);
        const std::string& frames = c.files["frames.csv"];
        EXPECT_EQ(frames.find("0x4000"), std::string::npos) << frames;
        EXPECT_EQ(frames.find("0x80"), std::string::npos) << frames;
        EXPECT_NE(frames.find(",0x10,0x0,03 41 0D 00"), std::string::npos)
            << frames;
        for (const std::string& b : kline_bytes) {
            EXPECT_EQ(frames.find(b), std::string::npos) << b;
        }

        CsvExported v(f, flags, 0, 0, flags == 0 ? "out.csv" : "raw.csv");
        ASSERT_EQ(v.rc, ECUIO_OK) << v.detail;
        EXPECT_NE(v.bytes.find("rpm"), std::string::npos);
        for (const std::string& b : kline_bytes) {
            EXPECT_EQ(v.bytes.find(b), std::string::npos) << b;
        }
    }

    Source s;
    s.frames = {
        {1000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF8}},
        {2000, ECUIO_KLINE_KEY(0x10), kline, {0x61, 0x01, 0xAA, 0xBB}},
        {3000, ECUIO_KLINE_TX_KEY(0x10), kline,
         {0x10, 0x0A, 0x62, 0xF1, 0x90, 0x41, 0x42, 0x43}},
        {4000, ECUIO_KLINE_KEY(0x10), kline | kWhole,
         {0x5A, 0x90, 0x57, 0x30, 0x4C}},
        {5000, 0x010, 0, {0x03, 0x41, 0x0D, 0x00}},
    };
    Scrubbed r(s);
    ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
    EXPECT_EQ(r.keep, (std::vector<uint8_t>{1, 0, 0, 0, 1}));
    EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_KLINE], 3u);
    EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION], 0u);
    EXPECT_EQ(r.report.frames, 2u);
}

TEST(ExportTest, ARowWhoseKLineFlagAndTagDisagreeFailsTheExport)
{
    for (const std::string& bad :
         {row(2000, 0x10, ECUIO_FRAME_FLAG_KLINE, {0x61, 0x01}),
          row(2000, ECUIO_KLINE_KEY(0x10), 0, {0x61, 0x01})}) {
        Folder f;
        recording(f, row(1000, 0x7E8, 0, {0x04, 0x41, 0x0C, 0x1A, 0xF8}) + bad);
        Exported e(f);
        EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED) << bad;
        EXPECT_NE(e.detail.find("the K-line flag and the id's tag disagree"),
                  std::string::npos)
            << e.detail;
        expect_no_file(f);
    }
}

TEST(FolderExportTest, AHexValueIsSearchedAsItsBytes)
{
    const std::string header = "profile  raw\nsignal  DID D100,text,,0,0\n";
    {
        Folder f;
        recording(f, row(2000, 0x7E0, 0, {0x30, 0, 0, 0, 0, 0, 0, 0}),
                  "1000,DID D100,00 00 00,\n", header);
        FolderExported e(f);
        EXPECT_EQ(e.rc, ECUIO_OK) << e.detail;
    }
    {
        Folder f;
        recording(f,
                  row(2000, 0x7E0, 0,
                      {0x07, 0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x00}),
                  "1000,DID D100,de ad be ef 01 02,\n", header);
        FolderExported e(f);
        EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED);
        EXPECT_EQ(e.report.failed_class, ECUIO_EXPORT_LEFT_OUT_TEXT_VALUES + 1);
    }
}
} // namespace
