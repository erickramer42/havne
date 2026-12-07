
#include "test_cli_support.h"
#include "health_lines.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {
std::string health_why(std::vector<std::string> w)
{
    Args a(std::move(w));
    cli::HealthArgs h;
    std::string why;
    EXPECT_FALSE(cli::parse_health(a.argc(), a.argv.data(), h, &why));
    return why;
}

TEST(CliHealthTest, ItsBadFormsAreUsage)
{
    EXPECT_EQ(health_why({"havne-cli", "health", "mock://x"}),
              "health needs a URI or a recording's folder, and the file to "
              "write");
    EXPECT_EQ(health_why({"havne-cli", "health", "mock://x", "out"}),
              "health needs --format");
    EXPECT_EQ(health_why({"havne-cli", "health", "mock://x", "out", "--format",
                          "pdf"}),
              "--format takes json or text");
    EXPECT_EQ(health_why({"havne-cli", "health", "mock://x", "out", "--format",
                          "json", "--units", "si"}),
              "--units takes metric or imperial");
    EXPECT_EQ(health_why({"havne-cli", "health", "mock://x", "out", "--format",
                          "json", "--from", "1"}),
              "--from and --to take a recording's seconds, not a session's");
    EXPECT_EQ(health_why({"havne-cli", "health", "mock://x", "out", "--format",
                          "json", "--to", "5"}),
              "--from and --to take a recording's seconds, not a session's");
    for (const char* flag : {"--seconds", "--signals", "--plugin"}) {
        EXPECT_EQ(health_why({"havne-cli", "health", "rec", "out", "--format",
                              "json", flag, "5"}),
                  "--seconds, --signals and --plugin are a live session's: a "
                  "recording reads with its own set")
            << flag;
    }
    EXPECT_EQ(health_why({"havne-cli", "health", "mock://x", "out", "--format",
                          "json", "--signals", "a.json", "--plugin", "p"}),
              "--signals and --plugin each give the profile: one at a time");
    for (const char* n : {"0", "x", "1.5", "-3", "86401", ""}) {
        EXPECT_EQ(health_why({"havne-cli", "health", "mock://x", "out",
                              "--format", "json", "--seconds", n}),
                  "--seconds takes a whole number from 1 to 86400")
            << n;
    }
    EXPECT_EQ(health_why({"havne-cli", "health", "rec", "out", "--format",
                          "json", "--from", "5", "--to", "5"}),
              "--to comes after --from");
    EXPECT_EQ(health_why({"havne-cli", "health", "rec", "out", "--format",
                          "json", "--to", "0"}),
              "--to takes seconds after 0");
    EXPECT_EQ(health_why({"havne-cli", "health", "rec", "out", "--format",
                          "json", "--from", "-1"}),
              "--from takes seconds, 0 or more");
    EXPECT_EQ(health_why({"havne-cli", "health", "rec", "out", "more",
                          "--format", "json"}),
              "health takes one session or recording and one file");
    EXPECT_EQ(health_why({"havne-cli", "health", "rec", "out", "--format",
                          "json", "--raw"}),
              "unexpected '--raw'");
}

TEST(CliHealthTest, ABaselineIsNamedForEitherSourceAndTheLineSaysIfRead)
{
    for (const char* source : {"mock://x", "C:/rec/20261106-142233"}) {
        SCOPED_TRACE(source);
        Args a({"havne-cli", "health", source, "car.json", "--format", "json",
                "--baseline", "C:/rec/20261101-090000 Daily driver"});
        cli::HealthArgs h;
        std::string why;
        ASSERT_TRUE(cli::parse_health(a.argc(), a.argv.data(), h, &why)) << why;
        EXPECT_STREQ(h.options.baseline_folder_utf8,
                     "C:/rec/20261101-090000 Daily driver");
        ecuio_health_report_t r{};
        char buf[1024];
        for (const bool read : {true, false}) {
            r.flags = read ? ECUIO_HEALTH_BASELINE_READ : 0u;
            cli::Line l(buf, sizeof buf);
            cli::health_line(l, h, r, true);
            const std::string line = text_of(l);
            EXPECT_NE(line.find(read ? "\"baseline\":\"read\""
                                     : "\"baseline\":\"unread\""),
                      std::string::npos)
                << line;
            EXPECT_EQ(line.find("Daily"), std::string::npos) << line;
        }
    }
    Args none(
        {"havne-cli", "health", "mock://x", "car.json", "--format", "json"});
    cli::HealthArgs n;
    std::string why;
    ASSERT_TRUE(cli::parse_health(none.argc(), none.argv.data(), n, &why))
        << why;
    EXPECT_EQ(n.options.baseline_folder_utf8, nullptr);
    EXPECT_EQ(health_why({"havne-cli", "health", "mock://x", "out", "--format",
                          "json", "--baseline", ""}),
              "--baseline takes a recording's folder");
}

ecuio_channel_support_t support_of(uint32_t rx, std::vector<uint32_t> pids)
{
    ecuio_channel_support_t s{};
    s.rx_id = rx;
    s.generation = 3;
    s.pids_through = 0x60;
    for (uint32_t p : pids) {
        s.pid_bitmap[(p - 1) / 8] |=
            static_cast<uint8_t>(0x80u >> ((p - 1) % 8));
    }
    return s;
}

ecuio_signal_def_t pid_def(uint32_t rx, uint32_t pid)
{
    ecuio_signal_def_t d{};
    d.kind = ECUIO_VALUE_UINT;
    d.message_id = rx;
    d.mux_length = 2;
    d.mux_key = 0x4100u | pid;
    return d;
}

TEST(CliHealthTest, ASupportedPidKeepsTheWaitUntilItsFirstValue)
{
    const ecuio_channel_support_t s[2] = {support_of(0x7E8, {0x0C, 0x31, 0x4D}),
                                          support_of(0x7E9, {0x21})};
    EXPECT_TRUE(cli::awaited(pid_def(0x7E8, 0x31), false, s, 2));
    EXPECT_TRUE(cli::awaited(pid_def(0x7E8, 0x4D), false, s, 2));
    EXPECT_TRUE(cli::awaited(pid_def(0x7E9, 0x21), false, s, 2));
    EXPECT_FALSE(cli::awaited(pid_def(0x7E8, 0x31), true, s, 2)); /* has one */
    EXPECT_FALSE(
        cli::awaited(pid_def(0x7E8, 0x21), false, s, 2)); /* bit clear */
    EXPECT_FALSE(
        cli::awaited(pid_def(0x7EA, 0x31), false, s, 2)); /* no channel */
    EXPECT_FALSE(
        cli::awaited(pid_def(0x7E8, 0x0C), false, s, 2)); /* not shown */

    ecuio_signal_def_t ranked = pid_def(0x7E8, 0x0C);
    ranked.plot_rank = 1; /* shown: RPM, listed */
    EXPECT_TRUE(cli::awaited(ranked, false, s, 2));

    ecuio_channel_support_t short_chain = s[0];
    short_chain.pids_through = 0x40; /* 4D past what was answered */
    EXPECT_FALSE(cli::awaited(pid_def(0x7E8, 0x4D), false, &short_chain, 1));
    EXPECT_TRUE(cli::awaited(pid_def(0x7E8, 0x31), false, &short_chain, 1));

    ecuio_channel_support_t unlearned = s[0];
    unlearned.generation = 0;
    EXPECT_FALSE(cli::awaited(pid_def(0x7E8, 0x31), false, &unlearned, 1));

    ecuio_channel_support_t refused = s[0];
    refused.dropped = 1;
    refused.dropped_list[0].request[0] = 0x01;
    refused.dropped_list[0].request[1] = 0x31;
    refused.dropped_list[0].length = 2;
    refused.dropped_list[0].reason = ECUIO_DROP_NOT_SUPPORTED;
    EXPECT_FALSE(cli::awaited(pid_def(0x7E8, 0x31), false, &refused, 1));
    EXPECT_TRUE(cli::awaited(pid_def(0x7E8, 0x4D), false, &refused, 1));

    ecuio_signal_def_t did = pid_def(0x7E8, 0x31);
    did.mux_length = 3;
    did.mux_key = 0x62F190u; /* a DID's reply, ranked */
    did.plot_rank = 2;
    EXPECT_FALSE(cli::awaited(did, false, s, 2));
}

TEST(CliHealthTest, TheLinesCarryCountsAndNoIdentity)
{
    Args a({"havne-cli", "health", "mock://x", "car.json", "--format", "json"});
    cli::HealthArgs h;
    std::string why;
    ASSERT_TRUE(cli::parse_health(a.argc(), a.argv.data(), h, &why)) << why;
    ecuio_health_report_t r{};
    r.ecus = 2;
    r.codes = 3;
    r.values = 14;
    r.since_cleared = 5;
    r.left_out[ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION] = 2;
    r.flags = ECUIO_HEALTH_VIN_DECODED;
    char buf[1024];
    cli::Line l(buf, sizeof buf);
    cli::health_line(l, h, r, false);
    EXPECT_EQ(text_of(l),
              "{\"type\":\"health\",\"format\":\"json\",\"file\":\"car.json\","
              "\"source\":\"session\",\"ecus\":2,\"codes\":3,\"values\":14,"
              "\"since_cleared\":5,\"left_out\":{\"identification\":2},"
              "\"vin_decoded\":true,\"baseline\":\"none\","
              "\"settled\":false}\n");

    Args b({"havne-cli", "health", "rec", "car.txt", "--format", "text"});
    cli::HealthArgs rec;
    ASSERT_TRUE(cli::parse_health(b.argc(), b.argv.data(), rec, &why)) << why;
    ecuio_health_report_t none{};
    cli::Line m(buf, sizeof buf);
    cli::health_line(m, rec, none, true);
    EXPECT_EQ(text_of(m),
              "{\"type\":\"health\",\"format\":\"text\",\"file\":\"car.txt\","
              "\"source\":\"recording\",\"ecus\":0,\"codes\":0,\"values\":0,"
              "\"since_cleared\":0,\"left_out\":{\"identification\":0},"
              "\"vin_decoded\":false,\"baseline\":\"none\"}\n");

    ecuio_health_report_t failed{};
    failed.failed_class = ECUIO_EXPORT_LEFT_OUT_IDENTIFICATION + 1;
    cli::Line f(buf, sizeof buf);
    cli::health_failed_line(f, failed);
    EXPECT_EQ(text_of(f),
              "{\"type\":\"health_failed\",\"class\":\"identification\"}\n");
}

} // namespace
