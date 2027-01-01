#include "plugin_kernel_support.h"

#include "plugin/plugin_kline.h"
#include "plugin/plugin_loader.h"

#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/plugin.h>
#include <ecuio/profile.h>
#include <ecuio/signals.h>

#include <string>
#include <vector>

namespace {
using conversation_test::base64;
using conversation_test::bytes;
using conversation_test::Folder;
using conversation_test::Plugin;
using conversation_test::sha_of;

bytes key_module()
{
    using namespace wasm_builder;
    module m;
    m.memory_max = 1;
    m.funcs.push_back(plain_func("ecuio_abi", {I32_CONST, 2}));
    m.funcs.push_back(plain_func("ecuio_buffer", {I32_CONST, 0x80, 0x08}));
    func key;
    key.params = {I32, I32};
    key.results = {I32};
    key.body = {I32_CONST, 4};
    key.exported = "key";
    m.funcs.push_back(key);
    return m.build();
}

const char kKlineData[] =
    R"({"havne_signals": 1, "signals": [{"key": "rpm", "name": "RPM", )"
    R"("ecu": "ecm", "read": {"service": "22", "number": "1001"}, )"
    R"("field": {"byte": 0}}]})";

const char kEcu[] =
    R"({"id": "ecm", "address": "10", "framing": "kwp2000_star", )"
    R"("session": "86", "engine_speed": {"service": "21", "id": "01", )"
    R"("offset": 2, "bytes": 2}, "codes": {"status": "00", "group": "FF00", )"
    R"("width": 3}, "dynamic_id": "F0"})";

const char kMap[] =
    R"({"id": "ecm-map", "did": "9B", "values": ["4B4C494E45"], )"
    R"("read": {"address_bytes": 3, "size_bytes": 1}, )"
    R"("upload": {"address_bytes": 3, "size_bytes": 2}, "ranges": [)"
    R"({"name": "boot", "kind": "boot", "address": "000000", "bytes": 16384}, )"
    R"({"name": "cal", "kind": "flash", "address": "004000", "bytes": 16384, )"
    R"("erase_unit": 16384, "segment": {"byte": "01", "at": "before"}}, )"
    R"({"name": "app", "kind": "flash", "address": "008000", "bytes": 32768, )"
    R"("erase_unit": 32768}]})";

const char kRead[] =
    R"({"id": "dump-cal", "kind": "dump", "title": "Calibration", )"
    R"("level": "01", "regions": ["cal"], "method": "read", "init": "fast", )"
    R"("block": 128})";

const char kUpload[] =
    R"({"id": "dump-all", "kind": "dump", "title": "Everything", )"
    R"("level": "01", "regions": ["cal", "app"], "method": "upload", )"
    R"("init": "5baud:10", "session": "85", "rate_byte": "14", )"
    R"("rate": 38400, "timing": {"p2min": "00", "p2max": "01", "p3min": "00", )"
    R"("p3max": "14", "p4min": "00"}, "leave": "default", )"
    R"("leave_rate_byte": "0A", "leave_rate": 10400, "close": "ignition_off"})";

struct Pack {
    bytes key = key_module();
    std::string protocol = "kwp2000";
    std::string ecu = kEcu;
    std::string map = kMap;
    std::string operations = std::string("[") + kRead + ", " + kUpload + "]";

    std::string head() const
    {
        return R"({"havne_plugin": 4, "id": "kfam", "name": "K Family", )"
               R"("version": "1.0.0", "requires": {"core": "0.1.0"}, )"
               R"("source": {"name": "t"}, "protocol": ")" +
               protocol + R"(", "target": "ecm", "publisher": )" +
               std::string(kernel_test::kPublisher) + R"(, "ecus": [)" + ecu +
               R"(], "variants": [{"id": "base", "files": ["a.json"]}])";
    }

    std::string tail() const
    {
        return R"(, "conversation": {"code": {"file": "key.wasm", "sha256": ")" +
               sha_of(key) +
               R"("}, "security": [{"level": "01", "seed_bytes": 2, )"
               R"("key_bytes": 2}]}, "memory": [)" +
               map + "], \"operations\": " + operations + "}";
    }

    std::string json() const
    {
        return head() + R"(, "files": {"a.json": )" + kKlineData +
               R"(, "key.wasm": {"kind": "wasm", "base64": ")" + base64(key) +
               "\"}}" + tail();
    }

    Folder folder() const
    {
        Folder f;
        f.files["manifest.json"] = head() + tail();
        f.files["a.json"] = kKlineData;
        f.files["key.wasm"] = std::string(key.begin(), key.end());
        return f;
    }
};

std::string swap(std::string text, const std::string& from,
                 const std::string& to)
{
    const size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        text.replace(at, from.size(), to);
    }
    return text;
}

std::string refusal_of(const std::string& package)
{
    ecuio_plugin_t* p = nullptr;
    EXPECT_EQ(
        ecuio_plugin_load(package.data(), package.size(), nullptr, nullptr, &p),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(p, nullptr);
    if (p != nullptr) {
        ecuio_plugin_free(p);
    }
    return ecuio_last_error_detail();
}

std::string fingerprint_of(const ecuio_plugin_t* p)
{
    ecuio_plugin_fingerprint_t f{};
    f.struct_size = sizeof f;
    EXPECT_EQ(ecuio_plugin_fingerprint(p, &f), ECUIO_OK);
    return ecuio_sha256::hex(f.fingerprint);
}

using Subs = std::vector<std::vector<uint8_t>>;

Subs sessions_of(const ecuio_plugin_t* p)
{
    Subs out;
    for (const ecuio_plugin_service_t& s : p->conversation->services) {
        if (s.sid == 0x10) {
            out.emplace_back(s.subs, s.subs + s.sub_count);
        }
    }
    return out;
}

struct Case {
    std::string from;
    std::string to;
    const char* words;
};

void expect_refusals(const std::string& good, const std::vector<Case>& cases)
{
    for (const Case& c : cases) {
        SCOPED_TRACE(c.from + " -> " + c.to);
        const std::string words = refusal_of(swap(good, c.from, c.to));
        EXPECT_NE(words.find(c.words), std::string::npos) << words;
    }
}

struct SignalFile {
    ecuio_signal_file_t* f = nullptr;
    ecuio_status_t status = ECUIO_OK;
    explicit SignalFile(const std::string& ecus)
    {
        const std::string text =
            R"({"havne_signals": 1, "name": "K", "source": {"name": "t"}, )"
            R"("ecus": [)" + ecus +
            R"(], "signals": [{"key": "rpm", "name": "RPM", "ecu": "ecm", )"
            R"("read": {"service": "22", "number": "1001"}, )"
            R"("field": {"byte": 0}}]})";
        status = ecuio_signal_file_load_with(text.data(), text.size(),
                                             ECUIO_SIGNAL_FILE_LOAD_SET, &f);
    }
    ~SignalFile() { ecuio_signal_file_free(f); }
};

}

TEST(PluginKwp2000Test, ADumpPlanAndSignalsLoadWithTheirKeys)
{
    const Plugin p = conversation_test::load_packed(Pack().json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    uint32_t format = 0;
    uint32_t protocol = 0;
    ASSERT_EQ(ecuio_plugin_protocol(p.get(), &format, &protocol), ECUIO_OK);
    EXPECT_EQ(format, 4u);
    EXPECT_EQ(protocol, ECUIO_PLUGIN_PROTOCOL_KWP2000);

    ASSERT_EQ(p->kline_ecus.size(), 1u);
    const auto& ecu = p->kline_ecus[0];
    EXPECT_EQ(ecu.id, "ecm");
    EXPECT_EQ(ecu.address, 0x10);
    EXPECT_EQ(ecu.framing, ecuio_kline::kFramingStar);
    EXPECT_EQ(ecu.session, 0x86);
    EXPECT_EQ(ecu.rate_byte, 0);
    EXPECT_TRUE(ecu.has_engine);
    EXPECT_EQ(ecu.engine_service, 0x21);
    EXPECT_EQ(ecu.engine_id, 0x01);
    EXPECT_EQ(ecu.engine_offset, 2);
    EXPECT_EQ(ecu.engine_bytes, 2);
    EXPECT_TRUE(ecu.has_codes);
    EXPECT_EQ(ecu.codes_status, 0x00);
    EXPECT_EQ(ecu.codes_group, 0xFF00);
    EXPECT_EQ(ecu.codes_width, 3);
    EXPECT_TRUE(ecu.has_dynamic_id);
    EXPECT_EQ(ecu.dynamic_id, 0xF0);

    ASSERT_NE(p->conversation, nullptr);
    EXPECT_EQ(p->conversation->ecus[0].rx, ECUIO_KLINE_KEY(0x10));
    EXPECT_EQ(p->conversation->ecus[0].tx, ECUIO_KLINE_TX_KEY(0x10));
    EXPECT_EQ(p->conversation->levels[0].rx_id, ECUIO_KLINE_KEY(0x10));
    EXPECT_EQ(sessions_of(p.get()), (Subs{{0x86}}))
        << "the ECU's byte alone: never the plan's 85 or UDS's 03";

    const ecuio_signal_set_t* set = ecuio_plugin_variant_set(p.get(), 0);
    ASSERT_NE(set, nullptr);
    ASSERT_EQ(set->channel_count, 1u);
    EXPECT_EQ(set->channels[0].rx_id, ECUIO_KLINE_KEY(0x10));
    EXPECT_EQ(set->channels[0].tx_id, ECUIO_KLINE_TX_KEY(0x10));

    ASSERT_EQ(p->lowered.size(), 1u);
    ASSERT_EQ(p->lowered[0].size(), 2u);
    EXPECT_TRUE(p->operations.empty()) << "a dump is listed by PR 3, not here";
    const auto& read = p->lowered[0][0];
    EXPECT_EQ(read.rx_id, ECUIO_KLINE_KEY(0x10));
    EXPECT_EQ(read.kline.init, ecuio_kline::kInitFast);
    EXPECT_EQ(read.kline.header, ecuio_kline::kHeaderKeyBytes);
    EXPECT_EQ(read.kline.session, 0);
    EXPECT_EQ(read.kline.leave, ecuio_kline::kLeaveNone);
    EXPECT_EQ(read.kline.block, 128u);
    ASSERT_EQ(read.steps.size(), 1u);
    EXPECT_EQ(read.steps[0].kind, ECUIO_STEP_READ);
    EXPECT_EQ(read.steps[0].address, 0x4000u);
    EXPECT_EQ(read.steps[0].chunk, 128u);
    EXPECT_EQ(read.steps[0].address_bytes, 3);
    EXPECT_EQ(read.steps[0].size_bytes, 1);
    EXPECT_EQ(read.memory.did, 0x9Bu);
    EXPECT_EQ(read.memory.ranges[1].segment, 0x01);
    EXPECT_EQ(read.memory.ranges[1].segment_at, ecuio_kline::kSegmentBefore);
    EXPECT_EQ(read.memory.ranges[2].segment_at, ecuio_kline::kSegmentNone);

    const auto& upload = p->lowered[0][1];
    EXPECT_EQ(upload.kline.init, ecuio_kline::kInit5Baud);
    EXPECT_EQ(upload.kline.init_address, 0x10);
    EXPECT_EQ(upload.kline.session, 0x85);
    EXPECT_EQ(upload.kline.rate_byte, 0x14);
    EXPECT_EQ(upload.kline.rate, 38400u);
    EXPECT_TRUE(upload.kline.has_timing);
    EXPECT_EQ(upload.kline.timing[1], 0x01);
    EXPECT_EQ(upload.kline.timing[3], 0x14);
    EXPECT_FALSE(upload.kline.timing_restore);
    EXPECT_EQ(upload.kline.leave, ecuio_kline::kLeaveDefault);
    EXPECT_EQ(upload.kline.leave_rate_byte, 0x0A);
    EXPECT_EQ(upload.kline.leave_rate, 10400u);
    EXPECT_EQ(upload.kline.block, 254u) << "the room, where none is stated";
    EXPECT_TRUE(upload.close_ignition_off);
    ASSERT_EQ(upload.steps.size(), 2u);
    EXPECT_EQ(upload.steps[0].kind, ECUIO_STEP_UPLOAD);
    EXPECT_EQ(upload.steps[0].chunk, 0u);
    EXPECT_EQ(upload.steps[0].address_bytes, 3);
    EXPECT_EQ(upload.steps[0].size_bytes, 2);
}

TEST(PluginKwp2000Test, AFolderAndItsPackedFileShareOneFingerprint)
{
    const Pack pack;
    Folder f = pack.folder();
    const Plugin folder = conversation_test::load_folder(f);
    ASSERT_NE(folder, nullptr) << ecuio_last_error_detail();
    const Plugin packed = conversation_test::load_packed(pack.json());
    ASSERT_NE(packed, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(fingerprint_of(folder.get()), fingerprint_of(packed.get()));
}

TEST(PluginKwp2000Test, EveryFlashOnAKLineIsRefusedInWords)
{
    const std::string good = Pack().json();
    const char* const flash = "this Havne runs no kwp2000 flash";
    expect_refusals(
        good,
        {
            {R"("kind": "dump", "title": "Calibration")",
             R"("kind": "flash", "title": "Calibration")", flash},
            {R"("kind": "dump", "title": "Calibration")",
             R"("kind": "kernel_read", "title": "Calibration")", flash},
            {R"("init": "fast", )", R"("init": "fast", "flash": {}, )", flash},
            {R"("init": "fast", )", R"("init": "fast", "kernel": {}, )", flash},
            {R"("init": "fast")", R"("init": "held")", flash},
            {R"("init": "fast", )", R"("init": "fast", "held_init": true, )",
             flash},
            {R"("did": "9B", )", R"("did": "9B", "erase": ["FF00"], )", flash},
            {R"("did": "9B", )", R"("did": "9B", "erase_record": "alfid", )",
             flash},
            {R"("did": "9B", )", R"("did": "9B", "tail": "00", )", flash},
            {R"("did": "9B", )", R"("did": "9B", "poll": 1, )", flash},
        });
}

TEST(PluginKwp2000Test, AnUnknownKeyIsRefusedNeverIgnored)
{
    const std::string good = Pack().json();
    const char* const unknown = "unknown key";
    expect_refusals(
        good,
        {
            {R"("dynamic_id": "F0")", R"("dynamic_id": "F0", "x": 1)", unknown},
            {R"("dynamic_id": "F0")", R"("dynamic_id": "F0", "dynamic": 1)",
             unknown},
            {R"("dynamic_id": "F0")", R"("dynamic_id": "F0", "define": [])",
             unknown},
            {R"("init": "fast", )", R"("init": "fast", "x": 1, )", unknown},
            {R"("did": "9B", )", R"("did": "9B", "x": 1, )", unknown},
            {R"("p4min": "00")", R"("p4min": "00", "x": "00")", unknown},
            {R"("width": 3)", R"("width": 3, "x": 1)", unknown},
            {R"("bytes": 2})", R"("bytes": 2, "x": 1})", unknown},
            {R"("size_bytes": 1})", R"("size_bytes": 1, "x": 1})", unknown},
            {R"("at": "before")", R"("at": "before", "x": 1)", unknown},
            {R"("init": "fast", )", R"("init": "fast", "ident": [], )",
             "reads its 1A identifier from the map"},
        });
}

TEST(PluginKwp2000Test, TheEcuIsItsAddressAndItsFramingWord)
{
    const std::string good = Pack().json();
    expect_refusals(
        good,
        {
            {R"("address": "10", )", R"("address": "10", "rx": "7E8", )",
             "states \"address\", never \"rx\" or \"tx\""},
            {R"("address": "10", )", R"("address": "10", "tx": "7E0", )",
             "states \"address\", never \"rx\" or \"tx\""},
            {R"("address": "10", )", R"("rx": "7E8", )",
             "states \"address\", never \"rx\" or \"tx\""},
            {R"("address": "10", )", "", "needs 'address'"},
            {R"("address": "10")", R"("address": "00")",
             "isn't a module's address"},
            {R"("address": "10")", R"("address": "F1")",
             "isn't a module's address"},
            {R"("address": "10")", R"("address": "0010")",
             "ecu 'ecm''s address '0010' takes 2 hex digits"},
            {R"("framing": "kwp2000_star")", R"("framing": "kwp1281")",
             "isn't one of \"iso14230\" and \"kwp2000_star\""},
            {R"("framing": "kwp2000_star", )",
             R"("framing": "kwp2000_star", "header": "B8", )",
             "core fixes the envelope"},
            {R"("framing": "kwp2000_star", )",
             R"("framing": "kwp2000_star", "parity": "even", )",
             "core fixes the envelope"},
            {R"("framing": "kwp2000_star", )",
             R"("framing": "kwp2000_star", "check": "xor", )",
             "core fixes the envelope"},
            {R"("dynamic_id": "F0")", R"("dynamic_id": "F0", "signin": {})",
             "reads no sign-in yet"},
            {R"("target": "ecm", )", R"("target": "ecm", "expected": ["ecm"], )",
             "asks no K-line module"},
        });
}

TEST(PluginKwp2000Test, TheInitIsStatedAndJudgedAgainstTheAddress)
{
    const std::string good = Pack().json();
    expect_refusals(
        good,
        {
            {R"("init": "fast", )", "", "needs 'init'"},
            {R"("init": "5baud:10")", R"("init": "5baud:11")",
             "5baud address isn't the ECU's"},
            {R"("init": "fast")", R"("init": "slow")",
             "isn't one of \"fast\", \"5baud:<address>\" and \"none\""},
            {R"("init": "fast")", R"("init": "none")",
             "init \"none\" needs its \"header\""},
            {R"("init": "fast")", R"("init": "fast", "header": "length_byte")",
             "the init's key bytes set the header"},
            {R"("init": "fast")", R"("init": "none", "header": "short")",
             "isn't one of \"length_byte\" and \"no_length_byte\""},
        });
}

TEST(PluginKwp2000Test, ASessionAndItsRateByteAreOneEachAndStated)
{
    const std::string good = Pack().json();
    expect_refusals(
        good,
        {
            {R"("session": "86")", R"("session": "86", "rate_byte": "14")",
             "a rate byte needs its \"rate\""},
            {R"("session": "86")", R"("session": "86", "rate": 38400)",
             "a rate needs its \"rate_byte\""},
            {R"("session": "86")",
             R"("session": "86", "rate_byte": "14", "rate": 1000)",
             "rate is 1200 to 250000"},
            {R"("session": "86")",
             R"("session": "86", "rate_byte": "14", "rate": 250001)",
             "rate is 1200 to 250000"},
            {R"("session": "86", )", R"("rate_byte": "14", "rate": 38400, )",
             "rides a session"},
            {R"("session": "86")", R"("session": "81")",
             "isn't a session byte an ECU states"},
            {R"("session": "86")", R"("session": "85")",
             "isn't a session byte an ECU states"},
            {R"("session": "85")", R"("session": "87")",
             "a second session byte"},
            {R"("rate": 38400, )", "", "a rate byte needs its \"rate\""},
            {R"("init": "fast", )",
             R"("init": "fast", "rate_byte": "14", "rate": 38400, )",
             "rides a session"},
            {R"("rate": 38400)", R"("rate": 999999)", "rate is 1200 to 250000"},
        });
    const Plugin own = conversation_test::load_packed(
        swap(good, R"("session": "85")", R"("session": "86")"));
    ASSERT_NE(own, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(own->lowered[0][1].kline.session, 0x86) << "the ECU's own byte";
    EXPECT_EQ(sessions_of(own.get()), (Subs{{0x86}})) << "listed once";

    const Plugin no_byte =
        conversation_test::load_packed(swap(good, R"("session": "86", )", ""));
    ASSERT_NE(no_byte, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(no_byte->lowered[0][1].kline.session, 0x85);
    EXPECT_EQ(sessions_of(no_byte.get()), Subs{})
        << "no 10 entry at all, the plan's 85 included";

    const Pack pack;
    const Plugin no_plans = conversation_test::load_packed(
        swap(good,
             ", \"memory\": [" + pack.map + "], \"operations\": " +
                 pack.operations,
             ""));
    ASSERT_NE(no_plans, nullptr) << ecuio_last_error_detail();
    EXPECT_TRUE(no_plans->lowered.empty());
    EXPECT_EQ(sessions_of(no_plans.get()), (Subs{{0x86}}))
        << "no plan: the ECU's byte alone, never 03";
}

TEST(PluginKwp2000Test, AConversationStatesNoServiceCoreListsEachOnce)
{
    const std::string good = Pack().json();
    const char* const from = R"("conversation": {)";
    const char* const none =
        "unknown key 'services' in a format 4 conversation";
    std::vector<Case> cases;
    for (const char* stated :
         {R"({"sid": "10", "sub": ["03"]})", R"({"sid": "10", "sub": ["85"]})",
          R"({"sid": "10", "sub": ["86"]})", R"({"sid": "19", "sub": ["02"]})",
          R"({"sid": "31", "sub": ["01"]})", R"({"sid": "14"})",
          R"({"sid": "21"}, {"sid": "1A"}, {"sid": "27", "sub": ["01"]})"}) {
        cases.push_back(
            {from, std::string(from) + R"("services": [)" + stated + "], ",
             none});
    }
    expect_refusals(good, cases);

    const Plugin p = conversation_test::load_packed(good);
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    const auto& services = p->conversation->services;
    ASSERT_EQ(services.size(), 2u) << "one entry a sid";
    EXPECT_EQ(services[0].sid, 0x27);
    EXPECT_EQ(std::vector<uint8_t>(services[0].subs,
                                   services[0].subs + services[0].sub_count),
              (std::vector<uint8_t>{0x01, 0x02}))
        << "the level's pair, core's own";
    EXPECT_EQ(services[1].sid, 0x10);
}

TEST(PluginKwp2000Test, TimingIsFiveBytesAndALongP3maxRestoresFirst)
{
    const std::string good = Pack().json();
    expect_refusals(
        good,
        {
            {R"(, "p4min": "00")", "", "needs 'p4min'"},
            {R"("p2min": "00", )", "", "needs 'p2min'"},
            {R"("p3max": "14")", R"("p3max": "FF")", "over core's cap"},
            {R"("p3max": "14")", R"("p3max": "51")", "over core's cap"},
            {R"("p3max": "14")", R"("p3max": "1400")",
             "the timing's p3max is 4 bytes; it takes 2 to 2"},
        });
    for (const char* p3max : {"FF", "51"}) {
        const Plugin p = conversation_test::load_packed(swap(
            good, R"("p3max": "14", "p4min": "00")",
            std::string(R"("p3max": ")") + p3max +
                R"(", "p4min": "00", "restore": true)"));
        ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
        EXPECT_TRUE(p->lowered[0][1].kline.timing_restore);
    }
    const Plugin cap = conversation_test::load_packed(
        swap(good, R"("p3max": "14")", R"("p3max": "50")"));
    ASSERT_NE(cap, nullptr) << ecuio_last_error_detail();
}

TEST(PluginKwp2000Test, TheLeaveIsResetDefaultOrNone)
{
    const std::string good = Pack().json();
    expect_refusals(
        good,
        {
            {R"("leave": "default")", R"("leave": "routine")",
             "isn't one of \"reset\", \"default\" and \"none\""},
            {R"("leave": "default")", R"("leave": "reset")",
             "a leave's rate byte rides \"default\""},
            {R"("leave": "default")", R"("leave": "none")",
             "a leave's rate byte rides \"default\""},
            {R"(, "leave_rate": 10400)", "",
             "a rate byte needs its \"rate\""},
        });
    const Plugin reset = conversation_test::load_packed(
        swap(good, R"("leave": "default", "leave_rate_byte": "0A", )"
                   R"("leave_rate": 10400)",
             R"("leave": "reset")"));
    ASSERT_NE(reset, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(reset->lowered[0][1].kline.leave, ecuio_kline::kLeaveReset);
}

TEST(PluginKwp2000Test, ShapesAreClosedDataAndCoreBuildsEveryRequest)
{
    const std::string good = Pack().json();
    expect_refusals(
        good,
        {
            {R"("read": {"address_bytes": 3)", R"("read": {"address_bytes": 1)",
             "address_bytes is 2 to 4"},
            {R"("read": {"address_bytes": 3)", R"("read": {"address_bytes": 5)",
             "address_bytes is 2 to 4"},
            {R"("size_bytes": 2})", R"("size_bytes": 3})",
             "size_bytes is 1 or 2"},
            {R"("size_bytes": 1})", R"("size_bytes": 1, "request": "23"})",
             "core builds every request"},
            {R"("upload": {"address_bytes": 3, "size_bytes": 2}, )", "",
             "states no \"upload\" shape"},
            {R"("did": "9B", )", R"("did": "9B", "address_bytes": 3, )",
             "states its \"read\" and \"upload\" shapes"},
            {R"("did": "9B")", R"("did": "D221")",
             "a memory map's did is 4 bytes; it takes 2 to 2"},
            {R"("at": "before")", R"("at": "inside")",
             "isn't one of \"before\" and \"after\""},
            {R"("block": 128)", R"("block": 255)", "block is 1 to 254"},
            {R"("block": 128)", R"("block": 0)", "block is 1 to 254"},
            {R"("block": 128)", R"("chunk": 128)", "states its \"block\""},
            {R"("init": "fast", "block": 128)",
             R"("init": "none", "header": "no_length_byte", "block": 63)",
             "block is 1 to 62"},
        });
    const Plugin short_form = conversation_test::load_packed(swap(
        good, R"("init": "fast", "block": 128)",
        R"("init": "none", "header": "no_length_byte", "block": 62)"));
    ASSERT_NE(short_form, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(short_form->lowered[0][0].kline.header,
              ecuio_kline::kHeaderNoLength);
}

TEST(PluginKwp2000Test, EngineCodesAndDefinitionsAreDataNeverARequest)
{
    const std::string good = Pack().json();
    expect_refusals(
        good,
        {
            {R"("service": "21", "id": "01")", R"("service": "01", "id": "0C")",
             "engine_speed's service isn't one of \"21\" and \"22\""},
            {R"("service": "21", "id": "01")",
             R"("service": "22", "id": "01")", "engine_speed's id"},
            {R"("offset": 2, "bytes": 2)", R"("offset": 2, "bytes": 5)",
             "engine_speed's bytes"},
            {R"("status": "00", )", R"("service": "18", "status": "00", )",
             "core builds both requests"},
            {R"("status": "00", )", R"("request": "18 00 FF 00", "status": "00", )",
             "core builds both requests"},
            {R"("status": "00", )", R"("groups": ["FF00"], "status": "00", )",
             "core builds both requests"},
            {R"("width": 3)", R"("width": 9)", "codes' width"},
            {R"("dynamic_id": "F0")", R"("dynamic_id": "F0F1")",
             "ecu 'ecm''s dynamic_id is 4 bytes; it takes 2 to 2"},
        });
}

TEST(PluginKwp2000Test, CoreAloneClosesAKLineRun)
{
    const std::string good = Pack().json();
    expect_refusals(
        good,
        {
            {R"("init": "fast", )",
             R"("init": "fast", "closing": [{"request": "14 FF 00"}], )",
             "core alone closes a kwp2000 run"},
            {R"(, "codes": {"status": "00", "group": "FF00", "width": 3})", "",
             "needs the ECU's \"codes\""},
        });
}

TEST(PluginKwp2000Test, AnAddressIsAKwp2000PluginsAlone)
{
    Pack uds;
    uds.protocol = "uds";
    EXPECT_NE(refusal_of(uds.json()).find(
                  "only a kwp2000 plugin's ECU states it"),
              std::string::npos);

    conversation_test::Made made;
    made.ecus = R"([{"id": "pcm", "address": "10"}])";
    EXPECT_NE(refusal_of(made.json()).find(
                  "only a kwp2000 plugin's ECU states it"),
              std::string::npos);
}

TEST(PluginKwp2000Test, AKwp2000PluginRegistersNothingSoNothingIsSent)
{
    const Plugin p = conversation_test::load_packed(Pack().json());
    ASSERT_NE(p, nullptr) << ecuio_last_error_detail();
    char name[64] = {};
    EXPECT_EQ(ecuio_plugin_register(p.get(), 0, name, sizeof name),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail())
                  .find("sends nothing to a kwp2000 module"),
              std::string::npos);
    EXPECT_FALSE(p->variants[0].registered);

    const ecuio_signal_file_t* variant = ecuio_plugin_variant_file(p.get(), 0);
    ASSERT_NE(variant, nullptr);
    ecuio_merge_options_t options{};
    options.struct_size = sizeof options;
    ecuio_signal_file_t* merged = nullptr;
    EXPECT_EQ(ecuio_signal_file_merge(&variant, 1, &options, &merged),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(merged, nullptr);
    const std::string unmerged = ecuio_last_error_detail();
    for (const char* words : {"the merged set doesn't read back: ",
                              "ecu 'ecm''s rx is outside 1 to 1FFFFFFF"}) {
        EXPECT_NE(unmerged.find(words), std::string::npos)
            << "core merges no K-line set, so none reaches "
               "ecuio_plugin_register_merged: "
            << unmerged;
    }
    ecuio_signal_file_free(merged);

    ecuio_validation_t why{};
    EXPECT_EQ(ecuio_profile_register(
                  "k-direct", ecuio_plugin_variant_set(p.get(), 0), &why),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(why.code, ECUIO_VALIDATE_ERR_CHANNEL_ID);
    const ecuio_signal_set_t* none = nullptr;
    EXPECT_NE(ecuio_profile_lookup("k-direct", &none), ECUIO_OK);
}

TEST(PluginKwp2000Test, ASignalFileStatesAKLineModuleByItsAddress)
{
    const SignalFile ok(R"({"id": "ecm", "address": "10"})");
    ASSERT_EQ(ok.status, ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_signal_set_t* set = ecuio_signal_file_set(ok.f);
    ASSERT_EQ(set->channel_count, 1u);
    EXPECT_EQ(set->channels[0].rx_id, ECUIO_KLINE_KEY(0x10));
    EXPECT_EQ(set->channels[0].tx_id, ECUIO_KLINE_TX_KEY(0x10));
    EXPECT_EQ(set->defs[0].message_id, ECUIO_KLINE_KEY(0x10));

    ecuio_validation_t why{};
    EXPECT_EQ(ecuio_profile_register("k-file", set, &why),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(why.code, ECUIO_VALIDATE_ERR_CHANNEL_ID);

    const struct {
        const char* ecus;
        const char* words;
    } refused[] = {
        {R"({"id": "ecm", "address": "10", "rx": "7E8"})",
         "states \"address\", never \"rx\" or \"tx\""},
        {R"({"id": "ecm", "address": "10", "tx": "7E0"})",
         "states \"address\", never \"rx\" or \"tx\""},
        {R"({"id": "ecm", "address": "00"})", "isn't a module's address"},
        {R"({"id": "ecm", "address": "F1"})", "isn't a module's address"},
        {R"({"id": "ecm", "address": "10", "session": "extended"})",
         "a K-line module's session is its plugin's"},
        {R"({"id": "ecm", "address": "10"}, {"id": "pcm", "rx": "7E8"})",
         "a K-line module and a CAN one"},
        {R"({"id": "pcm", "rx": "7E8"}, {"id": "ecm", "address": "10"})",
         "a K-line module and a CAN one"},
    };
    for (const auto& r : refused) {
        SCOPED_TRACE(r.ecus);
        const SignalFile f(r.ecus);
        EXPECT_EQ(f.status, ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_NE(std::string(ecuio_last_error_detail()).find(r.words),
                  std::string::npos)
            << ecuio_last_error_detail();
    }
}

TEST(PluginKwp2000Test, TheValidatorTakesNoKLineChannel)
{
    ecuio_channel_decl_t c{};
    c.rx_id = ECUIO_KLINE_KEY(0x10);
    c.tx_id = ECUIO_KLINE_TX_KEY(0x10);
    ecuio_signal_set_t set{};
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.channel_count = 1;
    set.channels = &c;
    EXPECT_EQ(ecuio_validate_signal_set(&set, nullptr),
              ECUIO_VALIDATE_ERR_CHANNEL_ID);
}
