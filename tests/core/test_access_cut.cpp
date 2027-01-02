#include "../../core/src/access_cut.h"
#include "../../core/src/kline_frame.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <initializer_list>
#include <string>

TEST(AccessCutTest, ItCutsAServiceOf27Or67PastItsSubFunction)
{
    const uint8_t key[] = {0x27, 0x02, 0x11, 0x22, 0x33, 0x44};
    const uint8_t seed[] = {0x67, 0x01, 0xAA};
    const uint8_t ask[] = {0x27, 0x01};
    const uint8_t refused[] = {0x7F, 0x27, 0x35};
    const uint8_t did[] = {0x62, 0xF1, 0x90, 0x41};
    EXPECT_TRUE(ecuio_access_cut(key, sizeof key));
    EXPECT_TRUE(ecuio_access_cut(seed, sizeof seed));
    EXPECT_FALSE(ecuio_access_cut(ask, sizeof ask));
    EXPECT_FALSE(ecuio_access_cut(refused, sizeof refused));
    EXPECT_FALSE(ecuio_access_cut(did, sizeof did));
}

TEST(AccessCutTest, ACaptureKeepsEachCutAnswersFirstBytes)
{
    const auto kept = [](std::initializer_list<uint8_t> pdu) {
        return ecuio_capture_kept(pdu.begin(), pdu.size());
    };
    EXPECT_EQ(kept({0x63, 0xAA, 0xBB}), 1u);
    EXPECT_EQ(kept({0x63, 0xAA}), 1u);
    EXPECT_EQ(kept({0x63}), 0u);
    EXPECT_EQ(kept({0x76, 0x01, 0xAA}), 2u);
    EXPECT_EQ(kept({0x76, 0x01}), 0u) << "a counter alone";
    EXPECT_EQ(kept({0x36, 0x01, 0xAA}), 2u)
        << "a download's block: a kernel's or an image's bytes";
    EXPECT_EQ(kept({0x36, 0x01}), 0u) << "an upload's ask is whole";
    EXPECT_EQ(kept({0x67, 0x01, 0xAA}), 2u);
    EXPECT_EQ(kept({0x27, 0x02, 0xAA}), 2u);
    EXPECT_EQ(kept({0x27, 0x01}), 0u);
    EXPECT_EQ(ecuio_capture_kept(nullptr, 0), 0u);
    EXPECT_EQ(kept({0x23, 0x24, 0x00, 0x01, 0x00, 0x00, 0x01, 0x00}), 0u);
    EXPECT_EQ(kept({0x75, 0x20, 0x01, 0x02}), 0u);
    EXPECT_EQ(kept({0x77, 0xAA}), 0u);
    EXPECT_EQ(kept({0x7F, 0x23, 0x31}), 0u);
    EXPECT_EQ(kept({0x62, 0xF1, 0x90, 0x41}), 0u);
    unsigned cut = 0;
    for (unsigned sid = 0; sid < 256; ++sid) {
        cut +=
            kept({static_cast<uint8_t>(sid), 0x01, 0x02, 0x03}) != 0 ? 1u : 0u;
        EXPECT_EQ(ecuio_memory_request(static_cast<uint8_t>(sid)),
                  sid == 0x23 || sid == 0x36)
            << sid;
    }
    EXPECT_EQ(cut, 5u);
    const uint8_t read[] = {0x63, 0x11, 0x22, 0x33, 0x44};
    char text[ECUIO_ACCESS_CUT_TEXT];
    ecuio_capture_cut_text(read, sizeof read, 1, text, sizeof text);
    EXPECT_STREQ(text, "4 bytes cut");
    const uint8_t block[] = {0x76, 0x01, 0x11};
    ecuio_capture_cut_text(block, sizeof block, 2, text, sizeof text);
    EXPECT_STREQ(text, "1 bytes cut");
    uint8_t download[2 + 1024] = {0x36, 0x01};
    for (size_t k = 2; k < sizeof download; ++k) {
        download[k] = static_cast<uint8_t>(k);
    }
    ASSERT_EQ(ecuio_capture_kept(download, sizeof download), 2u);
    ecuio_capture_cut_text(download, sizeof download, 2, text, sizeof text);
    EXPECT_STREQ(text, "1024 bytes cut") << "its length, no hash";
    for (unsigned sid = 0; sid < 256; ++sid) {
        EXPECT_EQ(ecuio_capture_hashed(static_cast<uint8_t>(sid)),
                  sid == 0x27 || sid == 0x67)
            << sid;
    }

    const uint32_t kline = ECUIO_FRAME_FLAG_KLINE;
    const uint32_t marked = kline | ECUIO_FRAME_FLAG_ACCESS_CUT;
    const auto kept_as = [](uint32_t flags, std::initializer_list<uint8_t> pdu) {
        return ecuio_capture_kept(pdu.begin(), pdu.size(), flags);
    };
    EXPECT_EQ(kept_as(kline, {0x76, 0x01, 0xAA}), 1u)
        << "no block counter: the second byte is firmware";
    EXPECT_EQ(kept_as(kline, {0x76, 0xAA}), 1u);
    EXPECT_EQ(kept_as(kline, {0x36, 0xAA}), 1u);
    EXPECT_EQ(kept_as(kline, {0x63, 0xAA, 0xBB}), 1u);
    EXPECT_EQ(kept_as(kline, {0x36}), 0u) << "an upload's ask is whole";
    EXPECT_EQ(kept_as(kline, {0x27, 0x02, 0xAA}), 2u);
    EXPECT_EQ(kept_as(kline, {0x67, 0x01, 0xAA}), 2u);
    EXPECT_EQ(kept_as(kline, {0x31, 0x02, 0xAA, 0xBB}), 0u)
        << "core's nonce: not marked by the sender";
    EXPECT_EQ(kept_as(kline, {0x71, 0x02, 0xAA, 0xBB}), 0u)
        << "the module's random is kept";
    EXPECT_EQ(kept_as(marked, {0x31, 0x03, 0xAA, 0xBB}), 2u)
        << "the sign-in's answer, marked by its sender";
    EXPECT_EQ(kept_as(marked, {0x31, 0x03}), 0u);
    EXPECT_EQ(kept_as(marked, {0x21, 0x01, 0xAA}), 1u)
        << "a marked frame of no rule keeps its service alone";
    EXPECT_EQ(kept_as(marked, {0x27, 0x02, 0xAA}), 2u);
    EXPECT_EQ(kept_as(kline, {0x61, 0x01, 0xAA}), 0u);
    EXPECT_EQ(kept_as(0, {0x76, 0x01, 0xAA}), 2u) << "UDS is unchanged";
    EXPECT_EQ(kept_as(ECUIO_FRAME_FLAG_ACCESS_CUT, {0x31, 0x03, 0xAA}), 0u)
        << "the sender's mark is a K-line frame's";
    EXPECT_EQ(ecuio_capture_kept(nullptr, 0, marked), 0u);
    unsigned kline_cut = 0;
    for (unsigned sid = 0; sid < 256; ++sid) {
        kline_cut += kept_as(kline, {static_cast<uint8_t>(sid), 0x01, 0x02,
                                     0x03}) != 0
                         ? 1u
                         : 0u;
        EXPECT_NE(kept_as(marked, {static_cast<uint8_t>(sid), 0x01, 0x02}), 0u)
            << sid;
    }
    EXPECT_EQ(kline_cut, 5u);
}

TEST(AccessCutTest, AKLineFramesFlagAndKeyAgree)
{
    const uint32_t kline = ECUIO_FRAME_FLAG_KLINE;
    EXPECT_TRUE(ecuio_kline_agrees(ECUIO_KLINE_KEY(0x10), kline));
    EXPECT_TRUE(ecuio_kline_agrees(ECUIO_KLINE_TX_KEY(0x10), kline));
    EXPECT_TRUE(ecuio_kline_agrees(0x7E8, 0));
    EXPECT_TRUE(ecuio_kline_agrees(0x18DAF110, ECUIO_FRAME_FLAG_EXTENDED));
    EXPECT_FALSE(ecuio_kline_agrees(0x10, kline)) << "a CAN ID flagged K-line";
    EXPECT_FALSE(ecuio_kline_agrees(ECUIO_KLINE_KEY(0x10), 0))
        << "a K-line key with no flag";
    EXPECT_FALSE(ecuio_kline_agrees(ECUIO_KLINE_KEY(0x10) | 0x200u, kline))
        << "bits 9 to 29 are zero";
    EXPECT_FALSE(ecuio_kline_agrees(ECUIO_KLINE_KEY(0x10) | 0x20000000u, kline));
    EXPECT_FALSE(ecuio_kline_agrees(0x80000010u | ECUIO_KLINE_KEY_TAG, kline));
    EXPECT_TRUE(ecuio_kline_frame(ECUIO_KLINE_KEY(0x10), 0))
        << "either half says K-line";
    EXPECT_TRUE(ecuio_kline_frame(0x10, kline));
    EXPECT_FALSE(ecuio_kline_frame(0x7E8, ECUIO_FRAME_FLAG_EXTENDED));
}

TEST(AccessCutTest, TheLineIsTheLengthAndSha256OnlyOfALongCut)
{
    char text[ECUIO_ACCESS_CUT_TEXT];
    const uint8_t key[] = {0x27, 0x02, 0x11, 0x22, 0x33, 0x44};
    ecuio_access_cut_text(key, sizeof key, text, sizeof text);
    EXPECT_STREQ(text, "4 bytes cut");
    const uint8_t bare[] = {0x67, 0x01};
    ecuio_access_cut_text(bare, sizeof bare, text, sizeof text);
    EXPECT_STREQ(text, "0 bytes cut");
    uint8_t shortest[2 + ECUIO_CUT_HASH_MIN - 1] = {0x27, 0x02};
    uint8_t longest[2 + ECUIO_CUT_HASH_MIN] = {0x67, 0x01};
    for (size_t k = 2; k < sizeof longest; ++k) {
        longest[k] = static_cast<uint8_t>(k);
        if (k < sizeof shortest) {
            shortest[k] = static_cast<uint8_t>(k);
        }
    }
    ecuio_access_cut_text(shortest, sizeof shortest, text, sizeof text);
    EXPECT_STREQ(text, "15 bytes cut");
    ecuio_access_cut_text(longest, sizeof longest, text, sizeof text);
    EXPECT_EQ(std::string(text),
              "16 bytes cut, SHA-256 " +
                  ecuio_sha256::hex_of(longest + 2, ECUIO_CUT_HASH_MIN));
}

TEST(AccessCutTest, ALineIsHashedFromItsByteCountSpacedOrBare)
{
    const auto line = [](size_t bytes, const char* gap) {
        std::string out = "6703";
        for (size_t i = 2; i < bytes; ++i) {
            out += gap;
            out += "A5";
        }
        return out;
    };
    for (const char* gap : {" ", ""}) {
        const size_t need = ECUIO_ACCESS_KEPT + ECUIO_CUT_HASH_MIN;
        const std::string shorter = line(need - 1, gap);
        const std::string longer = line(need, gap);
        EXPECT_FALSE(ecuio_line_long_cut(shorter.data(), shorter.size()));
        EXPECT_TRUE(ecuio_line_long_cut(longer.data(), longer.size()));
    }
}

TEST(AccessCutTest, AZeroedCopyLeavesNoByteOfWhatTheBufferHeld)
{
    char buf[6];
    for (const std::string& s : {std::string("ab"), std::string("abcde"),
                                 std::string("abcdefgh"), std::string()}) {
        for (char& c : buf) {
            c = 'x';
        }
        ecuio_copy_text_zeroed(buf, 5, s.data(), s.size());
        const std::string kept = s.substr(0, 4);
        EXPECT_EQ(std::string(buf, 5), kept + std::string(5 - kept.size(), '\0'));
        EXPECT_EQ(buf[5], 'x');
    }
    ecuio_copy_text_zeroed(buf, 0, "ab", 2);
    EXPECT_EQ(buf[0], '\0');
    EXPECT_EQ(buf[5], 'x');
}
