// File/layer: tests/test_signal_file_format3.cpp | C++17, Qt-free, every platform
// Testing: UNIT: SignalFileFormat3Test (test_signals)
//
// Signal-file format 3 (ADR-0065 section 9): a name that repeats, a
// signal named as a base def read beside it, one address for one signal;
// an ECU's name, which any format takes, and the module getter.

#include "test_signal_file_support.h"

namespace {

/* A file of the given format around its signals' JSON; head is any
 * member more, ending in a comma */
std::string
file_of(unsigned format, const std::string& signals,
        const std::string& head = R"("ecus":[{"id":"pcm","rx":"7E8"}],)")
{
    return "{\"havne_signals\":" + std::to_string(format) +
           R"(,"name":"T","source":{"name":"t"},)" + head + "\"signals\":[" +
           signals + "]}";
}

/* A number signal read by DID, one byte at the given place */
std::string did(const std::string& key, const std::string& name,
                const std::string& number, unsigned byte = 0,
                const std::string& more = "")
{
    return "{\"key\":\"" + key + "\",\"name\":\"" + name +
           "\",\"read\":{\"service\":\"22\",\"number\":\"" + number +
           "\"},\"field\":{\"byte\":" + std::to_string(byte) + more + "}}";
}

const char kExtends[] = R"("extends":"obd2",)";

ecuio_signal_module_t module_at(const ecuio_signal_file_t* f, uint32_t index,
                                ecuio_status_t* status = nullptr)
{
    ecuio_signal_module_t m{};
    m.struct_size = sizeof m;
    const ecuio_status_t s = ecuio_signal_file_module(f, index, &m);
    if (status != nullptr) {
        *status = s;
    } else {
        EXPECT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();
    }
    return m;
}

} // namespace

TEST(SignalFileFormat3Test, OneAddressHasOneSignal)
{
    /* A number and an enum over one byte: formats 1 and 2 take both */
    const std::string pair =
        did("a", "A", "D100") +
        R"(,{"key":"b","name":"B","kind":"enum","read":{"service":"22",)"
        R"("number":"D100"},"field":{"byte":0},"values":{"1":"On"}})";
    EXPECT_NE(load(file_of(2, pair)), nullptr) << ecuio_last_error_detail();
    EXPECT_NE(refusal(file_of(3, pair))
                  .find("signal 'b' reads the address signal 'a' reads "
                        "(7E8:62D100:3.0:8): a format 3 file gives one address "
                        "to one signal"),
              std::string::npos)
        << ecuio_last_error_detail();

    /* Two text fields over the same bytes are one address too */
    const auto text = [](const char* key) {
        return std::string("{\"key\":\"") + key + "\",\"name\":\"N" + key +
               R"(","kind":"text","read":{"service":"22","number":"F190"},)"
               R"("field":{"byte":0,"bytes":17}})";
    };
    EXPECT_NE(refusal(file_of(3, text("v") + "," + text("w")))
                  .find("(7E8:62F190:3:t17)"),
              std::string::npos)
        << ecuio_last_error_detail();

    /* Another width, another byte or another module is another address */
    EXPECT_NE(load(file_of(3, did("a", "A", "D100") + "," +
                                  did("b", "B", "D100", 0, ",\"bits\":16"))),
              nullptr)
        << ecuio_last_error_detail();
    EXPECT_NE(load(file_of(3, did("a", "A", "D100") + "," +
                                  did("b", "B", "D100", 1))),
              nullptr)
        << ecuio_last_error_detail();

    /* A signal at a base def's address is kept beside it, as before */
    const std::string rpm =
        R"({"key":"rpm_raw","name":"Raw speed","read":{"service":"01",)"
        R"("number":"0C"},"field":{"byte":0,"bits":16}})";
    File f = load(file_of(3, rpm, kExtends));
    ASSERT_NE(f, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_signal_file_set(f.get())->count,
              ecuio_obd2_signal_set()->count + 1);
}

TEST(SignalFileFormat3Test, AnEcusSessionIsReadInAnyFormat)
{
    const auto declared = [](unsigned format, const std::string& session) {
        return file_of(format, did("a", "A", "D100"),
                       R"("ecus":[{"id":"pcm","rx":"7E8"},{"id":"tcm",)"
                       R"("rx":"7E9","session":)" +
                           session + "}],");
    };
    for (unsigned format : {1u, 2u, 3u}) {
        File f = load(declared(format, "\"extended\""));
        ASSERT_NE(f, nullptr) << format << ": " << ecuio_last_error_detail();
        const ecuio_signal_set_t* set = ecuio_signal_file_set(f.get());
        EXPECT_EQ(set->channels[0].session, ECUIO_CHANNEL_SESSION_NONE);
        EXPECT_EQ(set->channels[1].session, ECUIO_CHANNEL_SESSION_EXTENDED);
        EXPECT_EQ(module_at(f.get(), 0).session, ECUIO_CHANNEL_SESSION_NONE);
        EXPECT_EQ(module_at(f.get(), 1).session, ECUIO_CHANNEL_SESSION_EXTENDED)
            << format;
    }
    File d = load(declared(3, "\"default\""));
    ASSERT_NE(d, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(module_at(d.get(), 1).session, ECUIO_CHANNEL_SESSION_DEFAULT);

    /* An entry at the base's engine ECU declares the base channel's */
    File base = load(file_of(3, did("a", "A", "D100"),
                             R"("extends":"obd2","ecus":[{"id":"pcm",)"
                             R"("rx":"7E8","session":"extended"}],)"));
    ASSERT_NE(base, nullptr) << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_signal_file_set(base.get())->channels[0].session,
              ECUIO_CHANNEL_SESSION_EXTENDED);

    const std::string programming =
        "ecu 'tcm''s session can't be the programming session: it is core's "
        "alone, entered only by a write operation, never by a signal file";
    const struct {
        const char* value;
        std::string words;
    } refused[] = {
        {"\"programming\"", programming},
        {"\"02\"", programming},
        {"\"Extended\"",
         "ecu 'tcm''s session is 'Extended': it takes \"default\" or "
         "\"extended\""},
        {"\"03\"", "ecu 'tcm''s session is '03': it takes \"default\" or "
                   "\"extended\""},
        {"\"\"", "ecu 'tcm''s session is 0 bytes; it takes 1 to 63"},
        {"3", "ecu 'tcm''s session is a number, not a string"},
    };
    for (const auto& r : refused) {
        EXPECT_NE(refusal(declared(3, r.value)).find(r.words),
                  std::string::npos)
            << r.value << ": " << ecuio_last_error_detail();
    }
}

TEST(SignalFileFormat3Test, AnEcusReadsFalseMarksItsChannelAndModule)
{
    const auto declared = [](const std::string& reads, const std::string& sig) {
        return file_of(1, sig,
                       R"("ecus":[{"id":"pcm","rx":"7E8"},{"id":"tcm",)"
                       R"("rx":"7E9","reads":)" +
                           reads + "}],");
    };
    const std::string on_pcm = did("a", "A", "D100");
    for (const char* reads : {"true", "false"}) {
        File f = load(declared(reads, on_pcm));
        ASSERT_NE(f, nullptr) << reads << ": " << ecuio_last_error_detail();
        const bool off = std::string(reads) == "false";
        EXPECT_EQ(ecuio_signal_file_set(f.get())->channels[1].flags,
                  off ? ECUIO_CHANNEL_NO_READS : 0u);
        EXPECT_EQ(module_at(f.get(), 0).flags, 0u);
        EXPECT_EQ(module_at(f.get(), 1).flags,
                  off ? ECUIO_MODULE_NO_READS : 0u);
    }
    const std::string on_tcm = R"({"key":"b","name":"B","ecu":"tcm",)"
                               R"("read":{"service":"22","number":"D101"},)"
                               R"("field":{"byte":0}})";
    EXPECT_NE(refusal(declared("false", on_tcm))
                  .find("reads ecu 'tcm', which says \"reads\": false"),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_NE(refusal(declared("1", on_pcm))
                  .find("ecu 'tcm''s reads is a number, not true or false"),
              std::string::npos)
        << ecuio_last_error_detail();
    const std::string first_off = file_of(
        1, on_pcm, R"("ecus":[{"id":"pcm","rx":"7E8","reads":false}],)");
    EXPECT_NE(refusal(first_off).find("reads ecu 'pcm', which says \"reads\": "
                                      "false"),
              std::string::npos)
        << ecuio_last_error_detail();
}

TEST(SignalFileFormat3Test, TheModuleGetterFollowsItsContract)
{
    File f = load(file_of(3, did("a", "A", "D100")));
    ASSERT_NE(f, nullptr) << ecuio_last_error_detail();

    ecuio_signal_module_t m;
    std::memset(&m, 0x5A, sizeof m);
    const ecuio_signal_module_t untouched = m;
    EXPECT_EQ(ecuio_signal_file_module(nullptr, 0, &m),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_signal_file_module(f.get(), 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the module needs a file and a struct to fill");

    /* A struct smaller than this core's is refused, untouched */
    m.struct_size = sizeof m - 1;
    ecuio_signal_module_t small = m;
    EXPECT_EQ(ecuio_signal_file_module(f.get(), 0, &m),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::memcmp(&m, &small, sizeof m), 0);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the module's struct_size is 135, under its 136 bytes");

    /* At the count and past it: refused, out untouched */
    m = untouched;
    m.struct_size = sizeof m;
    const ecuio_signal_module_t sized = m;
    EXPECT_EQ(ecuio_signal_file_module(f.get(), 1, &m),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the file's set has 1 modules, and index 1 is none");
    EXPECT_EQ(ecuio_signal_file_module(f.get(), UINT32_MAX, &m),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::memcmp(&m, &sized, sizeof m), 0);

    /* A larger struct is filled to this core's size, the rest kept */
    struct Wide {
        ecuio_signal_module_t m;
        uint32_t after;
    } wide;
    std::memset(&wide, 0x5A, sizeof wide);
    wide.m.struct_size = sizeof wide;
    EXPECT_EQ(ecuio_signal_file_module(f.get(), 0, &wide.m), ECUIO_OK);
    EXPECT_EQ(wide.m.struct_size, sizeof(ecuio_signal_module_t));
    EXPECT_EQ(wide.after, 0x5A5A5A5Au);
    EXPECT_STREQ(wide.m.id, "pcm");
    /* Every byte past each text is zero */
    for (size_t i = std::strlen(wide.m.id); i < sizeof wide.m.id; ++i) {
        EXPECT_EQ(wide.m.id[i], '\0');
    }
    for (char c : wide.m.name) {
        EXPECT_EQ(c, '\0');
    }
}
