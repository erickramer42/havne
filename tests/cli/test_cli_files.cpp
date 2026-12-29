
#include "test_cli_support.h"

#include "link_tag.h"

TEST(CliLinkTagTest, OnlyAReparsePointThatNamesAnotherPlaceIsALink)
{
    constexpr uint32_t kJunction = 0xA0000003u;
    constexpr uint32_t kSymlink = 0xA000000Cu;
    constexpr uint32_t kCloudFile = 0x9000001Au;
    EXPECT_TRUE(cli::reparse_tag_is_link(kJunction));
    EXPECT_TRUE(cli::reparse_tag_is_link(kSymlink));
    EXPECT_FALSE(cli::reparse_tag_is_link(kCloudFile));
    EXPECT_FALSE(cli::reparse_tag_is_link(0u));
}

TEST(CliSignalFileTest, TheLinesSayWhatTheLoaderRead)
{
    const std::string json =
        "{\"havne_signals\":1,\"name\":\"Unit test\","
        "\"source\":{\"name\":\"test\"},"
        "\"ecus\":[{\"id\":\"tcm\",\"rx\":\"7E9\"}],\"signals\":["
        "{\"key\":\"temp\",\"name\":\"Temp\",\"ecu\":\"tcm\","
        "\"read\":{\"service\":\"22\",\"number\":\"1E1C\"},"
        "\"field\":{\"byte\":1,\"bits\":16,\"signed\":true},"
        "\"scale\":0.5,\"offset\":-40,\"unit\":\"kph\",\"decimals\":1,"
        "\"group\":\"engine\",\"plot\":2,"
        "\"description\":\"Transmission oil, \\\"sump\\\" side\"},"
        "{\"key\":\"gear\",\"name\":\"Gear\",\"ecu\":\"tcm\","
        "\"read\":{\"service\":\"01\",\"number\":\"A4\"},"
        "\"field\":{\"byte\":0,\"bits\":4,\"bit\":2,\"order\":\"le\"},"
        "\"kind\":\"enum\",\"values\":{\"1\":\"First\",\"2\":\"Second\"},"
        "\"group\":\"vehicle\"},"
        "{\"key\":\"part\",\"name\":\"Part\",\"ecu\":\"tcm\","
        "\"read\":{\"service\":\"22\",\"number\":\"F187\"},"
        "\"field\":{\"byte\":0,\"bytes\":5},\"kind\":\"hex\"},"
        "{\"key\":\"half\",\"name\":\"Half\",\"kind\":\"computed\","
        "\"expr\":\"temp / 2\",\"unit\":\"kph\"}]}";
    ecuio_signal_file_t* file = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(json.data(), json.size(), &file), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_signal_set_t& set = *ecuio_signal_file_set(file);
    ASSERT_EQ(set.count, 4u);
    char buf[4096];
    auto text = [&](auto write) {
        cli::Line l(buf, sizeof buf);
        write(l);
        return std::string(l.data(), l.size());
    };
    EXPECT_EQ(text([&](cli::Line& l) {
                  cli::signal_file_line(l, file, set);
              }),
              "{\"type\":\"signal_file\",\"name\":\"Unit test\","
              "\"profile\":\"user.unit-test\",\"format\":1,"
              "\"signals\":4,\"base\":0,"
              "\"ecus\":[{\"rx\":\"0x7E9\",\"tx\":\"0x7E1\"}]}");
    const std::string other = ecuio_signal_group_name(ECUIO_SIGNAL_GROUP_OTHER);
    const std::string expected[] = {
        "{\"type\":\"signal_def\",\"id\":30000,\"name\":\"Temp\","
        "\"kind\":\"number\",\"unit\":\"kph\",\"decimals\":1,"
        "\"group\":\"Engine\",\"rank\":2,"
        "\"description\":\"Transmission oil, \\\"sump\\\" side\",\"rx\":\"0x7E9\","
        "\"read\":{\"service\":\"22\",\"number\":\"1E1C\"},\"byte\":1,"
        "\"bits\":16,\"order\":\"be\",\"signed\":true,\"scale\":0.5,"
        "\"offset\":-40}",
        "{\"type\":\"signal_def\",\"id\":30001,\"name\":\"Gear\","
        "\"kind\":\"enum\",\"unit\":\"\",\"decimals\":0,"
        "\"group\":\"Vehicle\",\"rank\":0,\"rx\":\"0x7E9\","
        "\"read\":{\"service\":\"01\",\"number\":\"A4\"},\"byte\":0,"
        "\"bits\":4,\"bit\":2,\"order\":\"le\",\"signed\":false,"
        "\"labels\":{\"1\":\"First\",\"2\":\"Second\"}}",
        "{\"type\":\"signal_def\",\"id\":30002,\"name\":\"Part\","
        "\"kind\":\"hex\",\"unit\":\"\",\"decimals\":0,\"group\":\"" +
            other +
            "\",\"rank\":0,\"rx\":\"0x7E9\","
            "\"read\":{\"service\":\"22\",\"number\":\"F187\"},\"byte\":0,"
            "\"bytes\":5}",
        "{\"type\":\"signal_def\",\"id\":30003,\"name\":\"Half\","
        "\"kind\":\"computed\",\"unit\":\"kph\",\"decimals\":0,\"group\":\"" +
            other +
            "\",\"rank\":0,\"expr\":\"temp / 2\","
            "\"inputs\":[{\"id\":30000,\"max_age_us\":3000000}]}",
    };
    for (uint32_t i = 0; i < 4; ++i) {
        SCOPED_TRACE(i);
        EXPECT_TRUE(cli::own_signal(file, set.defs[i]));
        EXPECT_LE(expected[i].size(), cli::def_line_bytes(set, set.defs[i]));
        EXPECT_EQ(text([&](cli::Line& l) {
                      cli::def_line(l, set, set.defs[i], nullptr,
                                    ecuio_signal_file_expr(file, &set.defs[i]),
                                    ecuio_signal_file_description(
                                        file, &set.defs[i]));
                  }),
                  expected[i]);
    }
    EXPECT_EQ(text([&](cli::Line& l) { cli::unit_line(l, set.defs[0]); }),
              "{\"type\":\"unit\",\"id\":30000,\"name\":\"Temp\","
              "\"unit\":\"kph\",\"converts\":false}");
    uint32_t n = 0;
    EXPECT_EQ(cli::def_labels(set, set.defs[0], &n), nullptr);
    EXPECT_EQ(n, 0u) << "a number has no labels";
    ASSERT_NE(cli::def_labels(set, set.defs[1], &n), nullptr);
    EXPECT_EQ(n, 2u);
    EXPECT_EQ(cli::def_program(set, set.defs[0]), nullptr);
    EXPECT_NE(cli::def_program(set, set.defs[3]), nullptr);
    ecuio_signal_file_free(file);
}

namespace {
const char kPacked[] =
    R"({"havne_plugin": 1, "id": "p", "name": "P", "version": "1.2.3",)"
    R"( "requires": {"core": "0.1.0"}, "source": {"name": "t"},)"
    R"( "tiers": ["data"], "match": [{"wmi": ["ZZZ"]}],)"
    R"( "ecus": [{"id": "pcm", "rx": "7E8"}],)"
    R"( "variants": [{"id": "base", "files": ["a.json"]},)"
    R"( {"id": "late", "years": [2019, 2030], "files": ["a.json"]}],)"
    R"( "files": {"a.json": {"havne_signals": 1, "signals": [{"key": "oil",)"
    R"( "name": "Oil", "ecu": "pcm", "read": {"service": "22",)"
    R"( "number": "F40D"}, "field": {"byte": 0}, "scale": 0.25}]}}})";

struct Packed {
    ecuio_plugin_t* p = nullptr;
    Packed()
    {
        EXPECT_EQ(ecuio_plugin_load(kPacked, sizeof kPacked - 1, nullptr,
                                    nullptr, &p),
                  ECUIO_OK)
            << ecuio_last_error_detail();
    }
    ~Packed() { ecuio_plugin_free(p); }
    ecuio_plugin_info_t info() const
    {
        ecuio_plugin_info_t i{};
        i.struct_size = sizeof i;
        ecuio_plugin_info(p, &i);
        return i;
    }
};

} // namespace

TEST(CliPluginTest, ThePluginAndMatchLinesNameTheProfiles)
{
    Packed pk;
    ASSERT_NE(pk.p, nullptr);
    char buf[2048];
    cli::Line l(buf, sizeof buf);
    cli::plugin_line(l, 2, pk.p, pk.info());
    ecuio_plugin_fingerprint_t print{};
    print.struct_size = sizeof print;
    ASSERT_EQ(ecuio_plugin_fingerprint(pk.p, &print), ECUIO_OK);
    EXPECT_EQ(text_of(l),
              "{\"type\":\"plugin\",\"package\":2,\"id\":\"p\",\"version\":"
              "\"1.2.3\",\"name\":\"P\",\"tiers\":[\"data\"],\"variants\":["
              "{\"id\":\"base\",\"profile\":\"plugin.p.base\"},{\"id\":"
              "\"late\",\"profile\":\"plugin.p.late\"}],\"fixtures\":0,"
              "\"fingerprint\":\"" +
                  cli::hex_text(print.fingerprint, 32) +
                  "\",\"publisher\":null}\n");

    ecuio_vin_info_t vin{};
    std::strcpy(vin.wmi, "ZZZ");
    vin.model_year = 2018;
    uint32_t idx[4] = {};
    uint32_t n = 0;
    ASSERT_EQ(ecuio_plugin_match(pk.p, &vin, idx, 4, &n), ECUIO_OK);
    cli::Line m(buf, sizeof buf);
    cli::match_line(m, pk.p, pk.info(), vin, idx, n);
    EXPECT_EQ(text_of(m), "{\"type\":\"match\",\"wmi\":\"ZZZ\",\"model_year\":"
                          "2018,\"variants\":[{\"id\":\"base\",\"profile\":"
                          "\"plugin.p.base\"}]}\n");
    vin.model_year = 0;
    ASSERT_EQ(ecuio_plugin_match(pk.p, &vin, idx, 4, &n), ECUIO_OK);
    cli::Line z(buf, sizeof buf);
    cli::match_line(z, pk.p, pk.info(), vin, idx, n);
    EXPECT_NE(text_of(z).find("\"model_year\":null"), std::string::npos);
}

TEST(CliPluginTest, AGaugeWantsTheCoreThatReadsIt)
{
    struct Version {
        uint16_t part[3];
    };
    const auto older = [](Version v, bool uses_gauge) {
        return cli::gauge_needs_newer_core(v.part, uses_gauge);
    };
    EXPECT_FALSE(older({{0, 7, 2}}, true));
    EXPECT_FALSE(older({{0, 7, 3}}, true));
    EXPECT_FALSE(older({{0, 8, 0}}, true));
    EXPECT_FALSE(older({{1, 0, 0}}, true));
    EXPECT_TRUE(older({{0, 7, 1}}, true));
    EXPECT_TRUE(older({{0, 6, 9}}, true));
    EXPECT_TRUE(older({{0, 1, 0}}, true));
    EXPECT_FALSE(older({{0, 1, 0}}, false));

    char buf[1024];
    cli::Line l(buf, sizeof buf);
    const uint16_t declared[3] = {0, 7, 1};
    cli::requires_core_line(l, declared);
    EXPECT_EQ(text_of(l),
              "{\"type\":\"requires_core\",\"declared\":\"0.7.1\",\"needs\":"
              "\"0.7.2\",\"warning\":\"the data files use \\\"gauge\\\", which "
              "core reads from 0.7.2 on: raise the manifest's \\\"requires\\\" "
              "core to 0.7.2, so an older Havne names that version instead of "
              "refusing a signal file\"}\n");
}
