
#include "test_export_support.h"

namespace {
const uint32_t kVinClass = ECUIO_EXPORT_LEFT_OUT_VIN_SHAPED;

std::vector<uint8_t> did_text()
{
    return text_bytes({0x62, 0xD8, 0x01}, std::string("a") + kVin);
}

std::vector<Mem> segmented(uint32_t rx, uint32_t tx)
{
    const std::vector<uint8_t> p = did_text();
    return {
        {1000, rx, 0, {0x10, 0x15, p[0], p[1], p[2], p[3], p[4], p[5]}},
        {1100, tx, 0, {0x30, 0, 0, 0, 0, 0, 0, 0}},
        {1200, rx, 0, {0x21, p[6], p[7], p[8], p[9], p[10], p[11], p[12]}},
        {1300, rx, 0, {0x22, p[13], p[14], p[15], p[16], p[17], p[18], p[19]}},
        {1400, rx, 0, {0x23, p[20], 0, 0, 0, 0, 0, 0}},
        {2000, 0x123, 0, {0x01, 0x02}},
    };
}

void expect_no_vin(const std::string& bytes)
{
    EXPECT_EQ(bytes.find("FAKE11M"), std::string::npos);
    EXPECT_EQ(bytes.find("0000001"), std::string::npos);
}

TEST(ExportTest, ASegmentedMessageTheWindowRuleTakesIsLeftOutWhole)
{
    for (const uint32_t rx : {0x7E8u, 0x7A8u}) {
        SCOPED_TRACE(rx);
        Folder f;
        recording(f, rows_of(segmented(rx, rx - 8)));
        Exported e(f);
        ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
        EXPECT_EQ(e.report.left_out[kVinClass], 4u);
        EXPECT_EQ(e.report.frames, 2u);
        ASSERT_EQ(e.pcap.packets.size(), 2u);
        EXPECT_EQ(e.pcap.packets[0].can_id(), rx - 8);
        EXPECT_EQ(e.pcap.packets[1].can_id(), 0x123u);
        expect_no_vin(e.bytes);

        FolderExported copy(f);
        ASSERT_EQ(copy.rc, ECUIO_OK) << copy.detail;
        EXPECT_EQ(copy.report.left_out[kVinClass], 4u);
        EXPECT_EQ(copy.report.frames, 2u);
        const std::vector<Mem> m = segmented(rx, rx - 8);
        EXPECT_EQ(copy.files["frames.csv"],
                  "host_us,timestamp_us,id,flags,data\n" +
                      rows_of({m[1], m[5]}));
    }
}

TEST(ScrubFramesTest, AMessageTheWindowRuleTakesIsLeftOut)
{
    for (const uint32_t rx : {0x7E8u, 0x7A8u}) {
        SCOPED_TRACE(rx);
        Source s;
        s.frames = segmented(rx, rx - 8);
        s.frames.push_back({3000, 0x7E8, kWhole, did_text()});
        Scrubbed r(s);
        ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
        EXPECT_EQ(r.keep, (std::vector<uint8_t>{0, 1, 0, 0, 0, 1, 0}));
        EXPECT_EQ(r.report.left_out[kVinClass], 5u);
        EXPECT_EQ(r.report.frames, 2u);
    }
}

TEST(ExportTest, ACanFdFrameTheWindowRuleTakesIsLeftOut)
{
    const std::string text = std::string("a") + kVin + "bb";
    const std::vector<uint8_t> payload(text.begin(), text.end());
    Folder f;
    recording(f, row(1000, 0x456, ECUIO_FRAME_FLAG_FD, payload) +
                     row(2000, 0x123, 0, {0x01}));
    Exported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.report.left_out[kVinClass], 1u);
    ASSERT_EQ(e.pcap.packets.size(), 1u);
    expect_no_vin(e.bytes);

    Source s;
    s.frames = {{1000, 0x456, ECUIO_FRAME_FLAG_FD, payload},
                {2000, 0x123, 0, {0x01}}};
    Scrubbed r(s);
    ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
    EXPECT_EQ(r.keep, (std::vector<uint8_t>{0, 1}));
}

TEST(ExportTest, AMessageTheWindowRuleTakesHoldingTheVinFails)
{
    const std::vector<Mem> frames = {
        {500, 0x7E8, kWhole, text_bytes({0x49, 0x02, 0x01}, kVin)},
        {1000, 0x7E8, kWhole, did_text()}};
    Folder f;
    recording(f, rows_of(frames));
    Exported e(f);
    EXPECT_EQ(e.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(e.report.failed_class, ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION + 1);
    EXPECT_EQ(e.detail, "the check found an identification reply's value in "
                        "a message the export would write: nothing was "
                        "written");
    expect_no_file(f);

    Source s;
    s.frames = frames;
    Scrubbed r(s);
    EXPECT_EQ(r.rc, ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(r.report.failed_class, ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION + 1);
    EXPECT_EQ(r.keep, none_kept(2));
}

std::vector<Mem> broadcast_in_pieces()
{
    const std::string v(kVin);
    const auto piece = [&v](uint8_t index, size_t at, size_t n, size_t pad) {
        std::vector<uint8_t> d{index};
        d.insert(d.end(), v.begin() + static_cast<std::ptrdiff_t>(at),
                 v.begin() + static_cast<std::ptrdiff_t>(at + n));
        d.resize(d.size() + pad, 0);
        return d;
    };
    return {
        {1000, 0x3C0, 0, piece(0, 0, 7, 0)},
        {1100, 0x123, 0, {0x01, 0x02}},
        {1200, 0x3C0, 0, piece(1, 7, 7, 0)},
        {1300, 0x3C0, 0, piece(2, 14, 3, 4)},
        {1400, 0x3E0, 0, {'A', 'B', 'C', 'D', '1', '2', '3', '4'}},
        {1500, 0x3E0, 0, {'5', '6', '7', '8'}},
        {2000, 0x3C0, 0, piece(0, 0, 7, 0)},
        {2100, 0x3C0, 0, piece(1, 7, 7, 0)},
        {2200, 0x3C0, 0, piece(2, 14, 3, 0)},
        {3000, 0x3D0, 0, {0x00, 'C', 'A', 'L', 'X', '1', '2', '3'}},
        {3100, 0x3D0, 0, {0x01, '4', '5', '6', '7', '8', 0x00, 0x00}},
        {4000, 0x7E8, kWhole, text_bytes({0x49, 0x04, 0x01}, "CALX12345678")},
    };
}

TEST(ExportTest, AVinOrIdentityValueBroadcastInPlainFramesIsLeftOut)
{
    const std::vector<Mem> m = broadcast_in_pieces();
    Folder f;
    recording(f, rows_of(m));
    Exported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.report.left_out[kVinClass], 6u);
    EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION], 3u);
    EXPECT_EQ(e.report.frames, 3u);
    ASSERT_EQ(e.pcap.packets.size(), 3u);
    EXPECT_EQ(e.pcap.packets[0].can_id(), 0x123u);
    EXPECT_EQ(e.pcap.packets[1].can_id(), 0x3E0u);
    EXPECT_EQ(e.pcap.packets[2].can_id(), 0x3E0u);

    FolderExported copy(f);
    ASSERT_EQ(copy.rc, ECUIO_OK) << copy.detail;
    EXPECT_EQ(copy.report.left_out[kVinClass], 6u);
    EXPECT_EQ(copy.files["frames.csv"],
              "host_us,timestamp_us,id,flags,data\n" +
                  rows_of({m[1], m[4], m[5]}));

    Source s;
    s.frames = m;
    Scrubbed r(s);
    ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
    EXPECT_EQ(r.keep,
              (std::vector<uint8_t>{0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0}));
    EXPECT_EQ(r.report.left_out[kVinClass], 6u);
    EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION], 3u);
    EXPECT_EQ(r.report.frames, 3u);
}

TEST(ExportTest, AJoinsFramesAlreadyLeftOutAreCountedOnce)
{
    {
        const std::vector<uint8_t> p =
            text_bytes({0x62, 0xF1, 0x8C}, std::string("a") + kVin);
        const std::vector<Mem> frames = {
            {1000, 0x7A8, 0, {0x10, 0x15, p[0], p[1], p[2], p[3], p[4], p[5]}},
            {1200,
             0x7A8,
             0,
             {0x21, p[6], p[7], p[8], p[9], p[10], p[11], p[12]}},
            {1300,
             0x7A8,
             0,
             {0x22, p[13], p[14], p[15], p[16], p[17], p[18], p[19]}},
            {1400, 0x7A8, 0, {0x23, p[20], 0, 0, 0, 0, 0, 0}},
            {2000, 0x123, 0, {0x01}}};
        Folder f;
        recording(f, rows_of(frames));
        Exported e(f);
        ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
        EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION], 4u);
        EXPECT_EQ(e.report.left_out[kVinClass], 0u);
        EXPECT_EQ(e.report.frames, 1u);
        FolderExported copy(f);
        ASSERT_EQ(copy.rc, ECUIO_OK) << copy.detail;
        EXPECT_EQ(copy.report.frames, 1u);
    }
    {
        const std::vector<uint8_t> p = did_text();
        const std::vector<Mem> frames = {
            {1000, 0x7A8, 0, {0x10, 0x15, p[0], p[1], p[2], p[3], p[4], p[5]}},
            {1200,
             0x7A8,
             0,
             {0x21, p[6], p[7], p[8], p[9], p[10], p[11], p[12]}},
            {1300,
             0x7A8,
             0,
             {0x22, p[13], p[14], p[15], p[16], p[17], p[18], p[19], p[20]}},
            {2000, 0x123, 0, {0x01}}};
        Folder f;
        recording(f, rows_of(frames));
        Exported e(f);
        ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
        EXPECT_EQ(e.report.left_out[kVinClass], 2u);
        EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_UNATTRIBUTABLE], 1u);
        EXPECT_EQ(e.report.frames, 1u);
        ASSERT_EQ(e.pcap.packets.size(), 1u);
        EXPECT_EQ(e.pcap.packets[0].can_id(), 0x123u);
        expect_no_vin(e.bytes);
    }
}
} // namespace
