#include "../request/test_obd2_support.h"

#include "sim_key.h"

#include "ecuio/internal.h"

#include <string>

namespace {
struct Sim {
    ecuio_sim_t* sim = nullptr;
    explicit Sim(const char* uri)
    {
        EXPECT_EQ(ecuio_sim_create_unbound(uri, 0, &sim), ECUIO_OK)
            << uri << ": " << ecuio_last_error_detail();
    }
    ~Sim() { ecuio_sim_destroy(sim); }
    Sim(const Sim&) = delete;
    Sim& operator=(const Sim&) = delete;

    Bytes ask(uint32_t id, const Bytes& req)
    {
        std::vector<ecuio_sim_reply_t> out(ECUIO_SIM_MAX_REPLIES);
        uint32_t n = 0;
        EXPECT_EQ(ecuio_sim_ask(sim, id, req.data(),
                                static_cast<uint32_t>(req.size()), t += 100000,
                                out.data(), static_cast<uint32_t>(out.size()),
                                &n),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        for (uint32_t i = 0; i < n; ++i) {
            if ((out[i].flags & ECUIO_SIM_REPLY_PENDING) == 0) {
                return Bytes(out[i].data, out[i].data + out[i].length);
            }
        }
        return {};
    }

    int64_t t = 0;
};

const Bytes kListAf = {0x19, 0x02, 0xAF};
} // namespace

TEST(SimAskTest, TheCodesKeyAimsAtOneModuleAndExtendedNeedsTheSession)
{
    {
        Sim s("mock://a?modules=2&codes=refused@7E9");
        EXPECT_EQ(s.ask(0x7E1, kListAf), (Bytes{0x7F, 0x19, 0x11}));
        EXPECT_EQ(s.ask(0x7E0, kListAf).size(), 3u + 4 * 4);
    }
    {
        Sim s("mock://a?modules=2&codes=silent@7E9");
        EXPECT_TRUE(s.ask(0x7E1, kListAf).empty());
        EXPECT_EQ(s.ask(0x7E0, kListAf).size(), 3u + 4 * 4);
    }
    {
        Sim s("mock://a?modules=2&codes=none");
        EXPECT_EQ(s.ask(0x7E0, kListAf), (Bytes{0x59, 0x02, 0xFF}));
        EXPECT_EQ(s.ask(0x7E1, kListAf), (Bytes{0x59, 0x02, 0xFF}));
    }
    Sim s("mock://a?codes=extended");
    EXPECT_EQ(s.ask(0x7E0, kListAf), (Bytes{0x7F, 0x19, 0x7F}));
    const Bytes entered = s.ask(0x7E0, {0x10, 0x03});
    ASSERT_FALSE(entered.empty());
    ASSERT_EQ(entered[0], 0x50);
    EXPECT_EQ(s.ask(0x7E0, kListAf).size(), 3u + 4 * 4);
}

TEST(SimAskTest, S3RunsFromALongKeysAnswerNotThroughIts78s)
{
    Sim s("mock://a?codes=extended&faults=pending:1&pending_ms=6000:27");
    const int64_t key_us = 6000 * int64_t{1000};
    ASSERT_EQ(s.ask(0x7E0, {0x10, 0x03}).at(0), 0x50);
    ASSERT_EQ(s.ask(0x7E0, {0x27, 0x01}).at(0), 0x67);
    s.t += key_us;
    EXPECT_EQ(s.ask(0x7E0, key_for(0x01)), (Bytes{0x67, 0x02}));
    s.t += key_us + ECUIO_SIM_S3_US - 200000;
    EXPECT_EQ(s.ask(0x7E0, kListAf).size(), 3u + 4 * 4)
        << "100 ms inside S3 of the key's answer";
    s.t += ECUIO_SIM_PENDING_US + ECUIO_SIM_S3_US - 100000;
    EXPECT_EQ(s.ask(0x7E0, kListAf), (Bytes{0x7F, 0x19, 0x7F}))
        << "S3 after the list's answer";
}

TEST(SimAskTest, AFunctionalReadBehind78sDoesNotHoldTheSessionOpen)
{
    Sim s("mock://a?codes=extended&faults=pending:1&pending_ms=20000:01");
    ASSERT_EQ(s.ask(0x7E0, {0x10, 0x03}).at(0), 0x50);
    s.ask(0x7DF, {0x01, 0x0C});
    s.t += ECUIO_SIM_PENDING_US + ECUIO_SIM_S3_US;
    EXPECT_EQ(s.ask(0x7E0, kListAf), (Bytes{0x7F, 0x19, 0x7F}))
        << "S3 of the 10 03, not of the functional read's answer";
}

TEST(SimEcuTest, ACodesKeyRefusalNamesTheKeys)
{
    for (const char* uri : {"mock://a?codes=loud", "mock://a?codes=refused@",
                            "mock://a?codes=refused@zz"}) {
        ecuio_sim_t* sim = nullptr;
        EXPECT_EQ(ecuio_sim_create_unbound(uri, 0, &sim), ECUIO_ERR_BAD_URI)
            << uri;
        EXPECT_NE(std::string(ecuio_last_error_detail())
                      .find("isn't refused, none, extended, silent or keeps"),
                  std::string::npos)
            << uri << ": " << ecuio_last_error_detail();
        ecuio_sim_destroy(sim);
    }
    ecuio_sim_t* sim = nullptr;
    EXPECT_EQ(ecuio_sim_create_unbound("mock://a?code=none", 0, &sim),
              ECUIO_ERR_BAD_URI);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("faults, codes,"),
              std::string::npos)
        << ecuio_last_error_detail();
}

TEST(SimAskTest, AFourteenTakesTheNodesCodes)
{
    struct Row {
        const char* uri;
        uint32_t id;
        Bytes clear;
        Bytes reply;
        Bytes list_after;
    };
    const Bytes all = {0x14, 0xFF, 0xFF, 0xFF};
    const Bytes empty = {0x59, 0x02, 0xFF};
    const Bytes one_left = {0x59, 0x02, 0xFF, 0xC4, 0x01, 0x00, 0x24};
    const Bytes both = {0x59, 0x02, 0xFF, 0x45, 0x61, 0x71,
                        0x28, 0xC4, 0x01, 0x00, 0x24};
    const Row rows[] = {
        {"mock://a?modules=2", 0x7E1, all, {0x54}, empty},
        {"mock://a?modules=2",
         0x7E1,
         {0x14, 0x45, 0x61, 0x71},
         {0x54},
         one_left},
        {"mock://a?modules=2",
         0x7E1,
         {0x14, 0x99, 0x99, 0x99},
         {0x7F, 0x14, 0x31},
         both},
        {"mock://a?modules=2", 0x7E1, {0x14, 0xFF}, {0x7F, 0x14, 0x13}, both},
        {"mock://a?modules=2&codes=keeps@7E9",
         0x7E1,
         all,
         {0x7F, 0x14, 0x22},
         both},
        {"mock://a?modules=2&codes=refused@7E9",
         0x7E1,
         all,
         {0x7F, 0x14, 0x11},
         {0x7F, 0x19, 0x11}},
        {"mock://a?modules=2", 0x7DF, all, {}, empty},
    };
    for (const Row& row : rows) {
        Sim s(row.uri);
        EXPECT_EQ(s.ask(row.id, row.clear), row.reply) << row.uri;
        EXPECT_EQ(s.ask(0x7E1, {0x19, 0x02, 0xFF}), row.list_after) << row.uri;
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
