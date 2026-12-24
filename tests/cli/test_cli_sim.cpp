
#include "sim/elm327_lines.h"
#include "sim/sim_line.h"
#include "sim/sim_log.h"

#include <gtest/gtest.h>

#include <initializer_list>
#include <string>
#include <vector>

TEST(CliSimTest, TheSimLineHidesTheGatewaysSeedsKeysAndMasks)
{
    const auto shown = [](const char* uri) { return cli::sim_shown_uri(uri); };
    const std::string g = "mock://sim?modules=2&gateway=1&behind=7E9&sa=";
    EXPECT_EQ(shown((g + "key:01020304:0A0B0C0D,11121314:1A1B1C1D").c_str()),
              g + "key:*");
    EXPECT_EQ(shown((g + "xor:5AA5&sa_delay=200").c_str()),
              g + "xor:*&sa_delay=200");
    EXPECT_EQ(shown((g + "add:01&route=reads:gated").c_str()),
              g + "add:*&route=reads:gated");
    EXPECT_EQ(shown((g + "key").c_str()), g + "key");
    EXPECT_EQ(shown((g + "never").c_str()), g + "never");
    EXPECT_EQ(shown((g + "never:250").c_str()), g + "never:250");
    EXPECT_EQ(shown((g + "never:2A").c_str()), g + "never:*");
    EXPECT_EQ(shown((g + "5AA5").c_str()), g + "*");
    EXPECT_EQ(
        shown("mock://sim?sa=xor:01&values=canned&sa=key:01020304:0A0B0C0D"),
        "mock://sim?sa=xor:*&values=canned&sa=key:*");
    for (const char* kept :
         {"mock://sim", "mock://sim?values=canned&vin=ZZZFAKE11M0000001",
          "mock://sim?gateway=1&sa_delay=200&visa=01",
          "replay://C:/runs/sa=key:01"}) {
        EXPECT_EQ(shown(kept), kept);
    }
    char buf[1024];
    cli::Line l(buf, sizeof buf);
    cli::sim_line(l, "mock://sim?gateway=1&sa=xor:5AA5", "vcan0", false);
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"type\":\"sim\",\"uri\":\"mock://sim?gateway=1&sa=xor:*\","
              "\"on\":\"vcan0\",\"desk_bus\":false}");
    cli::Line e(buf, sizeof buf);
    cli::elm327_line(e, "mock://emu?gateway=1&sa=key:01020304:0A0B0C0D",
                     "127.0.0.1:1");
    EXPECT_EQ(std::string(e.data(), e.size()),
              "{\"type\":\"elm327\",\"uri\":\"mock://emu?gateway=1&sa=key:*\","
              "\"listen\":\"127.0.0.1:1\"}");
}

namespace {
std::string log_line(cli::SimLogState& st, uint32_t kind, int64_t t_us,
                     uint32_t id, std::initializer_list<uint8_t> bytes,
                     uint32_t flags = 0)
{
    const std::vector<uint8_t> d(bytes);
    ecuio_sim_log_event_t e{};
    e.t_us = t_us;
    e.kind = kind;
    e.id = id;
    e.flags = flags;
    e.length = static_cast<uint32_t>(d.size());
    char buf[512];
    cli::Line l(buf, sizeof buf);
    cli::sim_log_line(l, st, e, d.data());
    return std::string(l.data(), l.size());
}
}

TEST(CliSimTest, TheLogLinesAndTheirChecksOnTheTester)
{
    const uint32_t req = ECUIO_SIM_LOG_REQUEST;
    const uint32_t rep = ECUIO_SIM_LOG_REPLY;
    const uint32_t flow = ECUIO_SIM_LOG_FLOW;
    cli::SimLogState st;
    EXPECT_EQ(log_line(st, req, 1500, 0x7DF, {0x09, 0x02}),
              "{\"type\":\"request\",\"t_us\":1500,\"id\":\"0x7DF\","
              "\"data\":\"09 02\"}");
    EXPECT_EQ(log_line(st, rep, 1600, 0x7E8, {0x7F, 0x09, 0x78},
                       ECUIO_SIM_REPLY_PENDING | ECUIO_SIM_REPLY_GATEWAY),
              "{\"type\":\"reply\",\"t_us\":1600,\"id\":\"0x7E8\","
              "\"data\":\"7F 09 78\",\"pending\":true,\"gateway\":true}");
    EXPECT_EQ(log_line(st, rep, 1700, 0x7E8, {0x49, 0x02},
                       ECUIO_SIM_REPLY_LATE | ECUIO_SIM_REPLY_BAD_SEQUENCE |
                           ECUIO_SIM_REPLY_STALLED),
              "{\"type\":\"reply\",\"t_us\":1700,\"id\":\"0x7E8\","
              "\"data\":\"49 02\",\"late\":true,\"bad_sequence\":true,"
              "\"stalled\":true}");

    EXPECT_EQ(log_line(st, flow, 1800, 0x7E0, {0x30, 0x08, 0x14}),
              "{\"type\":\"flow\",\"t_us\":1800,\"id\":\"0x7E0\","
              "\"data\":\"30 08 14\",\"status\":0,\"block_size\":8,"
              "\"stmin_us\":20000}");
    EXPECT_EQ(log_line(st, flow, 1800, 0x7E0, {0x31, 0x00, 0xF3}),
              "{\"type\":\"flow\",\"t_us\":1800,\"id\":\"0x7E0\","
              "\"data\":\"31 00 F3\",\"status\":1,\"block_size\":0,"
              "\"stmin_us\":300}");
    for (const uint8_t reserved :
         std::initializer_list<uint8_t>{0x80, 0xF0, 0xFA, 0xFF}) {
        EXPECT_NE(log_line(st, flow, 0, 0x7E0, {0x30, 0x00, reserved})
                      .find("\"block_size\":0,\"check\":\"stmin-reserved\"}"),
                  std::string::npos)
            << int(reserved);
    }
    for (const uint8_t valid :
         std::initializer_list<uint8_t>{0x00, 0x7F, 0xF1, 0xF9}) {
        EXPECT_EQ(
            log_line(st, flow, 0, 0x7E0, {0x30, 0x00, valid}).find("check"),
            std::string::npos)
            << int(valid);
    }
    EXPECT_EQ(log_line(st, flow, 0, 0x7E0, {0x33, 0x00, 0x00}),
              "{\"type\":\"flow\",\"t_us\":0,\"id\":\"0x7E0\","
              "\"data\":\"33 00 00\",\"status\":3,\"block_size\":0,"
              "\"stmin_us\":0,\"check\":\"flow-status\"}");
    EXPECT_EQ(log_line(st, flow, 0, 0x7E0, {0x30, 0x00}),
              "{\"type\":\"flow\",\"t_us\":0,\"id\":\"0x7E0\","
              "\"data\":\"30 00\",\"check\":\"flow-short\"}");

    const auto check = [&st](int64_t t, std::initializer_list<uint8_t> b) {
        const std::string l = log_line(st, ECUIO_SIM_LOG_REQUEST, t, 0x7E0, b);
        const size_t at = l.find("\"check\":\"");
        return at == std::string::npos
                   ? std::string()
                   : l.substr(at + 9, l.size() - at - 11);
    };
    const int64_t s3 = cli::kSimLogS3Us;
    EXPECT_EQ(check(0, {0x3E, 0x00}), "");
    EXPECT_EQ(check(0, {0x3E, 0x80}), "");
    EXPECT_EQ(check(0, {0x3E}), "tester-present-form");
    EXPECT_EQ(check(0, {0x3E, 0x01}), "tester-present-form");
    EXPECT_EQ(check(0, {0x3E, 0x00, 0x00}), "tester-present-form");
    EXPECT_EQ(check(10 * s3, {0x10, 0x03}), "") << "no session seen yet";
    (void)log_line(st, rep, 10 * s3 + 1, 0x7E8, {0x50, 0x03, 0, 0x32, 1, 0xF4});
    EXPECT_EQ(check(11 * s3, {0x3E, 0x80}), "") << "S3 to the microsecond";
    EXPECT_EQ(check(12 * s3 + 1, {0x22, 0xF1, 0x90}), "s3-lapsed");
    EXPECT_EQ(check(14 * s3, {0x22, 0xF1, 0x90}), "") << "said once";
    (void)log_line(st, rep, 14 * s3, 0x7E8, {0x50, 0x03});
    (void)log_line(st, rep, 14 * s3, 0x7E8, {0x50, 0x01});
    EXPECT_EQ(check(16 * s3, {0x01, 0x00}), "") << "the default session";
    (void)log_line(st, rep, 16 * s3, 0x7E8, {0x50, 0x03});
    (void)log_line(st, rep, 16 * s3, 0x7E8, {0x51, 0x01});
    EXPECT_EQ(check(18 * s3, {0x01, 0x00}), "") << "a reset ends the session";
}
