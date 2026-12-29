#include "sim_gateway_support.h"

#include "ecuio/internal.h"

#include <string>

namespace {
using sim_gateway_test::Bytes;
using sim_gateway_test::Reply;

struct Sim : sim_gateway_test::Sim {
    using sim_gateway_test::Sim::Sim;

    Bytes ask(uint32_t id, const Bytes& req)
    {
        now += 100000;
        for (const Reply& r : sim_gateway_test::Sim::ask(id, req)) {
            if ((r.flags & ECUIO_SIM_REPLY_PENDING) == 0) {
                return r.data;
            }
        }
        return {};
    }
};

const Bytes kListAf = {0x19, 0x02, 0xAF};
constexpr size_t kFourCodes = 3 + 4 * 4;
} // namespace

TEST(SimAskTest, TheCodesKeyAimsAtOneModuleAndExtendedNeedsTheSession)
{
    Sim refused("mock://a?modules=2&codes=refused@7E9");
    EXPECT_EQ(refused.ask(0x7E1, kListAf), (Bytes{0x7F, 0x19, 0x11}));
    EXPECT_EQ(refused.ask(0x7E0, kListAf).size(), kFourCodes);
    Sim silent("mock://a?modules=2&codes=silent@7E9");
    EXPECT_TRUE(silent.ask(0x7E1, kListAf).empty());
    EXPECT_EQ(silent.ask(0x7E0, kListAf).size(), kFourCodes);
    Sim none("mock://a?modules=2&codes=none");
    EXPECT_EQ(none.ask(0x7E0, kListAf), (Bytes{0x59, 0x02, 0xFF}));
    EXPECT_EQ(none.ask(0x7E1, kListAf), (Bytes{0x59, 0x02, 0xFF}));
    Sim s("mock://a?codes=extended");
    EXPECT_EQ(s.ask(0x7E0, kListAf), (Bytes{0x7F, 0x19, 0x7F}));
    ASSERT_EQ(s.ask(0x7E0, {0x10, 0x03}).at(0), 0x50);
    EXPECT_EQ(s.ask(0x7E0, kListAf).size(), kFourCodes);

    for (const char* uri : {"mock://a?codes=loud", "mock://a?codes=refused@",
                            "mock://a?codes=refused@zz"}) {
        EXPECT_NE(sim_gateway_test::refused(uri).find(
                      "isn't refused, none, extended, silent or keeps"),
                  std::string::npos)
            << uri;
    }
    EXPECT_NE(
        sim_gateway_test::refused("mock://a?code=none").find("faults, codes,"),
        std::string::npos);
}

TEST(SimAskTest, S3RunsFromALongKeysAnswerNotThroughIts78s)
{
    Sim s("mock://a?codes=extended&faults=pending:1&pending_ms=6000:27");
    const int64_t key_us = 6000 * int64_t{1000};
    ASSERT_EQ(s.ask(0x7E0, {0x10, 0x03}).at(0), 0x50);
    ASSERT_EQ(s.ask(0x7E0, {0x27, 0x01}).at(0), 0x67);
    s.now += key_us;
    EXPECT_EQ(s.ask(0x7E0, key_for(0x01)), (Bytes{0x67, 0x02}));
    s.now += key_us + ECUIO_SIM_S3_US - 200000;
    EXPECT_EQ(s.ask(0x7E0, kListAf).size(), kFourCodes)
        << "100 ms inside S3 of the key's answer";
    s.now += ECUIO_SIM_PENDING_US + ECUIO_SIM_S3_US - 100000;
    EXPECT_EQ(s.ask(0x7E0, kListAf), (Bytes{0x7F, 0x19, 0x7F}))
        << "S3 after the list's answer";

    Sim f("mock://a?codes=extended&faults=pending:1&pending_ms=20000:01");
    ASSERT_EQ(f.ask(0x7E0, {0x10, 0x03}).at(0), 0x50);
    f.ask(0x7DF, {0x01, 0x0C});
    f.now += ECUIO_SIM_PENDING_US + ECUIO_SIM_S3_US;
    EXPECT_EQ(f.ask(0x7E0, kListAf), (Bytes{0x7F, 0x19, 0x7F}))
        << "S3 of the 10 03, not of the functional read's answer";
}

TEST(SimAskTest, AFourteenTakesTheNodesCodes)
{
    struct Row {
        const char* keys;
        uint32_t id;
        Bytes clear;
        Bytes reply;
        Bytes list_after;
    };
    const Bytes all = {0x14, 0xFF, 0xFF, 0xFF};
    const Bytes one = {0x14, 0x45, 0x61, 0x71};
    const Bytes unknown = {0x14, 0x99, 0x99, 0x99};
    const Bytes empty = {0x59, 0x02, 0xFF};
    const Bytes one_left = {0x59, 0x02, 0xFF, 0xC4, 0x01, 0x00, 0x24};
    const Bytes both = {0x59, 0x02, 0xFF, 0x45, 0x61, 0x71,
                        0x28, 0xC4, 0x01, 0x00, 0x24};
    const auto nrc = [](uint8_t code) { return Bytes{0x7F, 0x14, code}; };
    const Row rows[] = {
        {"", 0x7E1, all, {0x54}, empty},
        {"", 0x7E1, one, {0x54}, one_left},
        {"", 0x7E1, unknown, nrc(0x31), both},
        {"", 0x7E1, {0x14, 0xFF}, nrc(0x13), both},
        {"&codes=keeps@7E9", 0x7E1, all, nrc(0x22), both},
        {"&codes=refused@7E9", 0x7E1, all, nrc(0x11), {0x7F, 0x19, 0x11}},
        {"", 0x7DF, all, {}, empty},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.keys);
        Sim s(std::string("mock://a?modules=2") + row.keys);
        EXPECT_EQ(s.ask(row.id, row.clear), row.reply);
        EXPECT_EQ(s.ask(0x7E1, {0x19, 0x02, 0xFF}), row.list_after);
    }
    Sim s("mock://a");
    ASSERT_EQ(s.ask(0x7E0, all), Bytes{0x54});
    EXPECT_EQ(s.ask(0x7E0, kListAf), empty);
    const Bytes stored = s.ask(0x7E0, {0x03});
    ASSERT_GE(stored.size(), 2u);
    EXPECT_EQ(stored[1], 0x00) << "the J1979 codes went too";

    Sim strict("mock://a");
    ecuio_sim_test_set_strict(strict.sim, 1);
    ASSERT_EQ(strict.ask(0x7E0, {0x10, 0x03}).at(0), 0x50);
    ASSERT_EQ(strict.ask(0x7E0, {0x27, 0x01}).at(0), 0x67);
    EXPECT_EQ(strict.ask(0x7E0, all), Bytes{0x54});
    EXPECT_EQ(strict.ask(0x7E0, {0x27, 0x02, 0x00, 0x00, 0x00, 0x00}),
              (Bytes{0x7F, 0x27, 0x24}))
        << "the 14 came between a strict ECU's seed and its key";
}
