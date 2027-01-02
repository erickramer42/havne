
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

std::vector<uint8_t> piece(std::initializer_list<uint8_t> head,
                           const std::string& text, size_t pad = 0)
{
    std::vector<uint8_t> d = text_bytes(head, text);
    d.resize(d.size() + pad, 0);
    return d;
}

std::vector<Mem> broadcast_in_pieces()
{
    return {
        {1000, 0x3C0, 0, piece({0}, "ZZZFAKE")},
        {1100, 0x123, 0, {0x01, 0x02}},
        {1200, 0x3C0, 0, piece({1}, "11M0000")},
        {1300, 0x3C0, 0, piece({2}, "001", 4)},
        {1400, 0x3E0, 0, piece({}, "ABCD1234")},
        {1500, 0x3E0, 0, piece({}, "5678")},
        {2000, 0x3C0, 0, piece({0}, "ZZZF")},
        {2100, 0x3C0, 0, piece({1}, "AKE1")},
        {2200, 0x3C0, 0, piece({2}, "2M00")},
        {2300, 0x3C0, 0, piece({3}, "0000")},
        {2400, 0x3C0, 0, piece({4}, "1")},
        {2500, 0x3C0, 0, piece({5}, "ABCD")},
        {3000, 0x3D0, 0, piece({0}, "CALz-19")},
        {3100, 0x3D0, 0, piece({1}, "34_5.6", 1)},
        {4000, 0x7E8, kWhole, text_bytes({0x49, 0x04, 0x01}, "CALz-1934_5.6")},
        {4100, 0x3B0, 0, piece({0, 1}, "ZZZFAK")},
        {4200, 0x3A0, 0, piece({0, 0, 0}, "ZZZFA")},
        {4300, 0x3B0, 0, piece({0, 2}, "E11M00")},
        {4400, 0x3A0, 0, piece({1}, "KE11M00")},
        {4500, 0x3B0, 0, piece({0, 3}, "00001", 1)},
        {4600, 0x3A0, 0, piece({2}, "00001", 2)},
        {4700, 0x390, 0, piece({0}, "ZZZFAKE")},
        {4710, 0x390, 0, {0xFF, 0xFF, 0xFF, 0xFF}},
        {4720, 0x390, 0, piece({1}, "11M0000")},
        {4730, 0x390, 0, piece({2}, "001", 4)},
        {5000, 0x3F0, 0, piece({}, "ZZZFAKE1")},
        {5100, 0x3F0, 0, piece({}, "1M000000")},
        {5200, 0x3F0, 0, piece({}, "1ZZZZZZZ")},
        {6000, 0x3C8, 0, piece({0x10, 0x14}, "aZZZFA")},
        {6100, 0x3C8, 0, piece({0x21}, "KE11M00")},
        {6200, 0x3C8, 0, piece({0x22}, "00001bb")},
        {6300, 0x3C8, 0, piece({0x23}, "QRS12XZ")},
        {6400, 0x7E8, kWhole, text_bytes({0x49, 0x04, 0x01}, "bbQRS12XZ")},
    };
}

TEST(ExportTest, AVinOrIdentityValueBroadcastInPlainFramesIsLeftOut)
{
    const std::vector<Mem> m = broadcast_in_pieces();
    const std::vector<uint8_t> keep = {0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0,
                                       0, 0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 0, 0, 0,
                                       0, 0, 0, 0, 0};
    std::vector<Mem> kept;
    for (size_t i = 0; i < m.size(); ++i) {
        if (keep[i] != 0) {
            kept.push_back(m[i]);
        }
    }
    Folder f;
    recording(f, rows_of(m));
    Exported e(f);
    ASSERT_EQ(e.rc, ECUIO_OK) << e.detail;
    EXPECT_EQ(e.report.left_out[kVinClass], 17u);
    EXPECT_EQ(e.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION], 5u);
    EXPECT_EQ(e.report.frames, kept.size());
    ASSERT_EQ(e.pcap.packets.size(), kept.size());
    for (size_t i = 0; i < kept.size(); ++i) {
        EXPECT_EQ(e.pcap.packets[i].can_id(), kept[i].id) << i;
    }

    FolderExported copy(f);
    ASSERT_EQ(copy.rc, ECUIO_OK) << copy.detail;
    EXPECT_EQ(copy.report.left_out[kVinClass], 17u);
    EXPECT_EQ(copy.files["frames.csv"],
              "host_us,timestamp_us,id,flags,data\n" + rows_of(kept));

    Source s;
    s.frames = m;
    Scrubbed r(s);
    ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
    EXPECT_EQ(r.keep, keep);
    EXPECT_EQ(r.report.left_out[kVinClass], 17u);
    EXPECT_EQ(r.report.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION], 5u);
}

TEST(ScrubFramesTest, AJoinOfPiecesEndsAtTheLengthAndOpenLimits)
{
    Source s;
    for (uint32_t i = 0; i < 1024; ++i) {
        s.frames.push_back({1000 + i, 0x3C0, 0, piece({}, "abcd")});
    }
    for (const char* p : {"ZZZF", "AKE1", "2M00", "0000", "1"}) {
        s.frames.push_back({3000, 0x3C0, 0, piece({}, p)});
    }
    const size_t capped = s.frames.size();
    s.frames.push_back({4000, 0x001, 0, piece({}, "ZZZFAKE1")});
    s.frames.push_back({4001, 0x001, 0, piece({}, "1M000000")});
    for (uint32_t i = 0; i < 1024; ++i) {
        s.frames.push_back({5000 + i, 0x100 + i, 0, piece({}, "ABCDEFGH")});
    }
    s.frames.push_back({7000, 0x001, 0, piece({}, "1")});
    Scrubbed r(s);
    ASSERT_EQ(r.rc, ECUIO_OK) << r.detail;
    std::vector<uint8_t> keep(s.frames.size(), 1);
    std::fill(keep.begin() + 1024, keep.begin() + capped, uint8_t{0});
    EXPECT_EQ(r.keep, keep);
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
