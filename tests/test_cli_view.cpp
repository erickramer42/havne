
#include "test_cli_support.h"

TEST(CliViewTest, AlignOnTakesItsFormsAndNothingElse)
{
    cli::AlignOn a;
    ASSERT_TRUE(cli::parse_align_on("rise:RPM:4000", a));
    EXPECT_EQ(a.kind, cli::AlignOn::rise);
    EXPECT_EQ(a.signal, "RPM");
    EXPECT_EQ(a.level, 4000);
    ASSERT_TRUE(cli::parse_align_on("fall:Trim:B1:-2.5", a));
    EXPECT_EQ(a.kind, cli::AlignOn::fall);
    EXPECT_EQ(a.signal, "Trim:B1");
    EXPECT_EQ(a.level, -2.5);
    ASSERT_TRUE(cli::parse_align_on("marker:lap: 2", a));
    EXPECT_EQ(a.kind, cli::AlignOn::marker);
    EXPECT_EQ(a.label, "lap: 2");
    ASSERT_TRUE(cli::parse_align_on("engine-start", a));
    EXPECT_EQ(a.kind, cli::AlignOn::engine_start);
    ASSERT_TRUE(cli::parse_align_on("pull:2", a));
    EXPECT_EQ(a.kind, cli::AlignOn::pull);
    EXPECT_EQ(a.pulls, (std::vector<uint32_t>{2}));
    ASSERT_TRUE(cli::parse_align_on("pull:3,1,100000", a));
    EXPECT_EQ(a.pulls, (std::vector<uint32_t>{3, 1, 100000}));
    ASSERT_TRUE(cli::parse_align_on("utc", a));
    EXPECT_EQ(a.kind, cli::AlignOn::utc);
    for (const char* bad : {"",
                            "UTC",
                            "rise",
                            "rise:RPM",
                            "rise::4000",
                            "rise:RPM:",
                            "rise:RPM:fast",
                            "rise:RPM:inf",
                            "rise:RPM:4000x",
                            "marker:",
                            "sideways:RPM:1",
                            "Engine-Start",
                            "engine-start:RPM",
                            "engine",
                            "engine-start ",
                            "pull",
                            "pull:",
                            "pull:0",
                            "pull:x",
                            "pull:1,",
                            "pull:,1",
                            "pull:1,,2",
                            "pull:-1",
                            "pull:1.5",
                            "pull:100001",
                            "pull:1 ",
                            "pull: 1",
                            "pull:1,0",
                            "Pull:1",
                            "pull:0000001"}) {
        EXPECT_FALSE(cli::parse_align_on(bad, a)) << bad;
    }
    EXPECT_EQ(a.kind, cli::AlignOn::utc) << "a refusal leaves it as it was";
    EXPECT_TRUE(a.pulls.empty());
}

TEST(CliViewTest, TheRolesAndStretchLinesSayWhatWasFoundAndWith)
{
    char buf[1024];
    ecuio_recording_signal_t speed{};
    std::strcpy(speed.name, "Vehicle Speed");
    ecuio_recording_signal_t rpm{};
    std::strcpy(rpm.name, "RPM");
    const ecuio_recording_signal_t* by_role[4] = {nullptr, nullptr, &speed,
                                                  &rpm};
    cli::Line l(buf, sizeof buf);
    cli::roles_line(l, 1, by_role, cli::stretch_rules(ECUIO_STRETCH_PULLS));
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"type\":\"roles\",\"recording\":1,\"throttle\":null,"
              "\"engine_load\":null,\"vehicle_speed\":\"Vehicle Speed\","
              "\"engine_speed\":\"RPM\",\"cruise_floor\":56.32704,"
              "\"cruise_speed_band\":2,\"pull_gain\":10,"
              "\"pull_end\":\"lift\"}")
        << "the defaults core takes, in km/h";
    ecuio_stretch_rules_t set = cli::stretch_rules(ECUIO_STRETCH_PULLS);
    set.pull_min_gain = 8.04672;
    cli::Line gl(buf, sizeof buf);
    cli::roles_line(gl, 0, by_role, set);
    EXPECT_NE(std::string(gl.data(), gl.size()).find("\"pull_gain\":8.04672,"),
              std::string::npos);
    set.flags = ECUIO_STRETCH_PULL_ENDS_AT_TOP_SPEED;
    cli::Line tl(buf, sizeof buf);
    cli::roles_line(tl, 0, by_role, set);
    EXPECT_NE(
        std::string(tl.data(), tl.size()).find("\"pull_end\":\"top-speed\"}"),
        std::string::npos);

    ecuio_recording_stretch_t s{};
    s.kind = ECUIO_RECORDING_STRETCH_PULL;
    s.from_us = 14000000;
    s.to_us = 19500000;
    s.start = 40;
    s.end = 113.5;
    s.flags = ECUIO_RECORDING_STRETCH_BY_ENGINE_SPEED |
              ECUIO_RECORDING_STRETCH_CUT_END;
    std::strcpy(rpm.key, "7E8:410C:2.0:16");
    cli::Line sl(buf, sizeof buf);
    cli::stretch_line(sl, 0, s, rpm, -14600000);
    EXPECT_EQ(std::string(sl.data(), sl.size()),
              "{\"type\":\"stretch\",\"recording\":0,\"kind\":\"pull\","
              "\"from_us\":-600000,\"to_us\":4900000,\"length_us\":5500000,"
              "\"signal\":\"RPM\",\"key\":\"7E8:410C:2.0:16\","
              "\"start\":40,\"end\":113.5,"
              "\"by_load\":false,\"by_engine_speed\":true,"
              "\"no_throttle\":false,\"cut_start\":false,\"cut_end\":true}");
    s.kind = ECUIO_RECORDING_STRETCH_CRUISE;
    cli::Line cl(buf, sizeof buf);
    cli::stretch_line(cl, 0, s, speed, 0);
    EXPECT_NE(std::string(cl.data(), cl.size())
                  .find("\"signal\":\"Vehicle Speed\",\"key\":null,"),
              std::string::npos)
        << "no key in a recording older than format 4";
    EXPECT_NE(std::string(cl.data(), cl.size()).find("\"kind\":\"cruise\""),
              std::string::npos);
}

TEST(CliViewTest, TheLinesCarryWhatTheReaderHolds)
{
    char buf[1024];
    ecuio_recording_info_t info{};
    info.format = ECUIO_RECORDING_FORMAT_OLDER;
    info.flags = ECUIO_RECORDING_INFO_NO_SUMMARY;
    info.duration_us = 30000000;
    info.signal_count = 2;
    info.rows_torn = 1;
    info.records_dropped = 4;
    const ecuio_recording_signals_t no_file{};
    const ecuio_recording_conditions_t no_set{};
    cli::Line o(buf, sizeof buf);
    cli::opened_line(o, 1, info, no_file, no_set);
    EXPECT_EQ(std::string(o.data(), o.size()),
              "{\"type\":\"opened\",\"recording\":1,\"format\":\"older\","
              "\"duration_us\":30000000,\"utc_start_us\":null,\"signals\":2,"
              "\"markers\":0,\"summary\":false,\"rows_torn\":1,"
              "\"records_dropped\":4,\"notes_dropped\":0,"
              "\"signal_file\":null,\"conditions\":null}");
    ecuio_recording_signals_t named{};
    named.flags = ECUIO_RECORDING_SIGNALS_NAMED |
                  ECUIO_RECORDING_SIGNALS_PRESENT |
                  ECUIO_RECORDING_SIGNALS_MATCH;
    std::memset(named.sha256, 'a', 64);
    cli::Line f(buf, sizeof buf);
    cli::opened_line(f, 1, info, named, no_set);
    const std::string line(f.data(), f.size());
    EXPECT_NE(line.find(",\"signal_file\":{\"sha256\":\"" +
                        std::string(64, 'a') +
                        "\",\"present\":true,\"matches\":true},"
                        "\"conditions\":null}"),
              std::string::npos)
        << line;
    ecuio_recording_signals_t unnamed{};
    unnamed.flags = ECUIO_RECORDING_SIGNALS_PRESENT;
    cli::Line u(buf, sizeof buf);
    cli::opened_line(u, 1, info, unnamed, no_set);
    const std::string unnamed_line(u.data(), u.size());
    EXPECT_NE(unnamed_line.find(",\"signal_file\":{\"sha256\":null,\"present\":"
                                "true,\"matches\":false},"),
              std::string::npos)
        << unnamed_line;
    EXPECT_STREQ(cli::format_word(ECUIO_RECORDING_FORMAT_ENUMS), "core")
        << "format 3 is core's, its enums on their signal lines";
    EXPECT_STREQ(cli::format_word(ECUIO_RECORDING_FORMAT_CORE), "core");
    EXPECT_STREQ(cli::format_word(ECUIO_RECORDING_FORMAT_KEYS), "core")
        << "format 4 is core's too, each signal under its key";
    EXPECT_STREQ(cli::format_word(99), "unknown");

    ecuio_recording_signal_t s{};
    std::strcpy(s.name, "RPM");
    std::strcpy(s.key, "7E8:410C:2.0:16");
    std::strcpy(s.unit, "rpm");
    s.plot_rank = 1;
    s.group = ECUIO_SIGNAL_GROUP_ENGINE;
    s.samples = 2;
    s.lowest = 800;
    s.highest = 2512.5;
    s.first_us = 100;
    s.last_us = 200;
    cli::Line n(buf, sizeof buf);
    cli::signal_line(n, 0, 3, s);
    EXPECT_EQ(
        std::string(n.data(), n.size()),
        "{\"type\":\"signal\",\"recording\":0,\"index\":3,\"name\":\"RPM\","
        "\"key\":\"7E8:410C:2.0:16\","
        "\"unit\":\"rpm\",\"text\":false,\"decimals\":0,\"rank\":1,"
        "\"group\":\"Engine\",\"samples\":2,\"lowest\":800,"
        "\"highest\":2512.5,\"first_us\":100,\"last_us\":200,"
        "\"rate_hz\":10000}");
    ecuio_recording_signal_t none = s;
    none.samples = 0;
    none.first_us = ECUIO_RECORDING_NONE;
    none.last_us = ECUIO_RECORDING_NONE;
    cli::Line e(buf, sizeof buf);
    cli::signal_line(e, 0, 3, none);
    EXPECT_NE(std::string(e.data(), e.size())
                  .find("\"lowest\":null,\"highest\":null,\"first_us\":null,"
                        "\"last_us\":null,\"rate_hz\":null}"),
              std::string::npos);
    ecuio_recording_signal_t vin{};
    std::strcpy(vin.name, "VIN");
    vin.flags = ECUIO_RECORDING_SIGNAL_TEXT;
    vin.samples = 1;
    vin.group = 200; /* a group this core doesn't know: "" */
    cli::Line t(buf, sizeof buf);
    cli::signal_line(t, 0, 4, vin);
    EXPECT_NE(std::string(t.data(), t.size()).find("\"group\":\"\","),
              std::string::npos);
    EXPECT_EQ(std::string(t.data(), t.size()).find("lowest"), std::string::npos)
        << "a text signal has no range";
    EXPECT_NE(std::string(t.data(), t.size()).find("\"rate_hz\":null"),
              std::string::npos)
        << "one sample has no rate";

    ecuio_recording_signal_t fuel{};
    std::strcpy(fuel.name, "Fuel");
    fuel.flags = ECUIO_RECORDING_SIGNAL_ENUM;
    fuel.samples = 2;
    fuel.lowest = 1;
    fuel.highest = 4;
    fuel.first_us = 100;
    fuel.last_us = 200;
    ecuio_enum_entry_t labels[2] = {};
    labels[0].raw = 1;
    std::strcpy(labels[0].label, "Open loop, cold");
    labels[1].raw = 4294967295u;
    std::strcpy(labels[1].label, "Say \"fault\"");
    cli::Line en(buf, sizeof buf);
    cli::signal_line(en, 0, 5, fuel, labels, 2);
    EXPECT_EQ(
        std::string(en.data(), en.size()),
        "{\"type\":\"signal\",\"recording\":0,\"index\":5,\"name\":\"Fuel\","
        "\"key\":null,"
        "\"unit\":\"\",\"text\":false,\"enum\":true,\"labels\":{\"1\":"
        "\"Open loop, cold\",\"4294967295\":\"Say \\\"fault\\\"\"},"
        "\"decimals\":0,\"rank\":0,\"group\":\"Other\",\"samples\":2,"
        "\"lowest\":1,\"highest\":4,\"first_us\":100,\"last_us\":200,"
        "\"rate_hz\":10000}");
    cli::Line bare(buf, sizeof buf);
    cli::signal_line(bare, 0, 5, fuel);
    EXPECT_NE(std::string(bare.data(), bare.size())
                  .find("\"enum\":true,\"labels\":{},\"decimals\""),
              std::string::npos)
        << "an enum with no labels has an empty object";
    cli::Line number(buf, sizeof buf);
    cli::signal_line(number, 0, 3, s);
    EXPECT_EQ(std::string(number.data(), number.size()).find("enum"),
              std::string::npos)
        << "a number's line is as it was";
    EXPECT_GE(cli::labels_bytes(256), 256u * (12 + 6 * 27))
        << "room for 256 labels, every byte escaped";

    cli::Line al(buf, sizeof buf);
    cli::align_line(al, 1, "rise:RPM:4000", true, 24600000, -24600000);
    EXPECT_EQ(std::string(al.data(), al.size()),
              "{\"type\":\"align\",\"recording\":1,\"on\":\"rise:RPM:4000\","
              "\"found\":true,\"host_us\":24600000,\"offset_us\":-24600000}");
    cli::Line nf(buf, sizeof buf);
    cli::align_line(nf, 0, "marker:pull", false, 0, 0);
    EXPECT_EQ(std::string(nf.data(), nf.size()),
              "{\"type\":\"align\",\"recording\":0,\"on\":\"marker:pull\","
              "\"found\":false,\"host_us\":null,\"offset_us\":null}");

    cli::Window w;
    w.first = 2;
    w.count = 2;
    ecuio_recording_column_t cols[2] = {};
    cols[0].samples = 3;
    cols[0].lowest = 1;
    cols[0].highest = 2.5;
    const double means[4] = {NAN, NAN, 1.75, NAN};
    cli::Line c(buf, sizeof buf);
    cli::columns_line(c, 0, s, w, 4, cols, means);
    EXPECT_EQ(std::string(c.data(), c.size()),
              "{\"type\":\"columns\",\"recording\":0,\"signal\":\"RPM\","
              "\"key\":\"7E8:410C:2.0:16\","
              "\"samples\":[0,0,3,0],\"lowest\":[null,null,1,null],"
              "\"highest\":[null,null,2.5,null],"
              "\"mean\":[null,null,1.75,null]}");
    const double delta[4] = {NAN, NAN, -0.25, NAN};
    cli::Line cd(buf, sizeof buf);
    cli::columns_line(cd, 2, s, w, 4, cols, means, delta, 1);
    EXPECT_EQ(std::string(cd.data(), cd.size()),
              "{\"type\":\"columns\",\"recording\":2,\"signal\":\"RPM\","
              "\"key\":\"7E8:410C:2.0:16\","
              "\"samples\":[0,0,3,0],\"lowest\":[null,null,1,null],"
              "\"highest\":[null,null,2.5,null],"
              "\"mean\":[null,null,1.75,null],\"delta_from\":1,"
              "\"delta\":[null,null,-0.25,null]}");
    EXPECT_GE(cli::columns_line_bytes(10000), 10000u * 5 * 26)
        << "room for five entries a column";
    cli::Line ct(buf, sizeof buf);
    cli::columns_line(ct, 0, vin, w, 2, nullptr);
    EXPECT_EQ(
        std::string(ct.data(), ct.size()),
        "{\"type\":\"columns\",\"recording\":0,\"signal\":\"VIN\",\"key\":null,"
        "\"samples\":[0,0]}");

    cli::Line at(buf, sizeof buf);
    cli::at_begin(at, 1, -2000000);
    cli::at_value(at, true, s, 300, "2512.5");
    cli::at_value(at, false, vin, ECUIO_RECORDING_NONE, "");
    cli::at_end(at);
    EXPECT_EQ(
        std::string(at.data(), at.size()),
        "{\"type\":\"at\",\"recording\":1,\"t_us\":-2000000,\"values\":"
        "[{\"signal\":\"RPM\",\"key\":\"7E8:410C:2.0:16\",\"host_us\":300,"
        "\"text\":\"2512.5\"},"
        "{\"signal\":\"VIN\",\"key\":null,\"host_us\":null,\"text\":\"\"}]}");
}
