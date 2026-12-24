#include "../test_condition_recording_support.h"

#include "../../../core/src/request/request_setup.h"
#include "../../../core/src/signal_labels.h"

namespace {
const char kCanned[] = "mock://sim?values=canned&profile=obd2";

uint16_t id_of(const ecuio_session_t* s, const char* name)
{
    const ecuio_signal_set_t* set = ecuio_session_signal_set(
        const_cast<ecuio_session_t*>(s));
    for (uint32_t i = 0; i < set->count; ++i) {
        if (std::strcmp(set->defs[i].name, name) == 0) {
            return set->defs[i].id;
        }
    }
    ADD_FAILURE() << name;
    return 0;
}

std::string label_of(const ecuio_session_t* s, const char* name)
{
    char buf[32] = "";
    uint32_t length = 99;
    EXPECT_EQ(ecuio_session_get_signal_label(s, id_of(s, name), buf,
                                             sizeof buf, &length),
              ECUIO_OK);
    EXPECT_EQ(length, std::strlen(buf));
    return buf;
}

bool has_line(const std::vector<std::string>& lines, const std::string& want)
{
    return std::find(lines.begin(), lines.end(), want) != lines.end();
}
}

TEST(SignalLabelSessionTest, TheCarsOwnAnswerNamesItsSensorsAndNothingElse)
{
    Session s(kCanned);
    const char* const banks[8] = {"B1S1", "B1S2", "B2S1", "B2S2",
                                  "B3S1", "B3S2", "B4S1", "B4S2"};
    for (uint32_t i = 0; i < 8; ++i) {
        const std::string n = std::to_string(i + 1);
        EXPECT_EQ(label_of(s.s, ("O2 S" + n + " Voltage").c_str()),
                  std::string("O2 ") + banks[i] + " Voltage");
        EXPECT_EQ(label_of(s.s, ("O2 S" + n + " Lambda (V)").c_str()),
                  std::string("O2 ") + banks[i] + " Lambda (V)");
    }
    EXPECT_EQ(label_of(s.s, "RPM"), "RPM") << "any other signal, its name";

    Session drive("mock://sim?profile=obd2");
    EXPECT_EQ(label_of(drive.s, "O2 S1 Lambda (V)"), "O2 S1 Lambda (V)")
        << "a car that answers neither PID keeps the static names";
}

TEST(SignalLabelSessionTest, BadArgumentsAnswerByStatus)
{
    Session s(kCanned);
    char buf[32];
    uint32_t length = 0;
    const uint16_t id = id_of(s.s, "O2 S1 Voltage");
    EXPECT_EQ(ecuio_session_get_signal_label(nullptr, id, buf, sizeof buf,
                                             &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_signal_label(s.s, id, buf, sizeof buf,
                                             nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_signal_label(s.s, id, nullptr, 8, &length),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_signal_label(s.s, 0xFFFF, buf, sizeof buf,
                                             &length),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_signal_label(s.s, id, buf, 8, &length),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a buffer too small for the text";
    ASSERT_EQ(ecuio_session_get_signal_label(s.s, id, nullptr, 0, &length),
              ECUIO_OK);
    EXPECT_EQ(length, std::strlen("O2 B1S1 Voltage"));
}

TEST(SignalLabelSessionTest, ARecorderAttachedLaterSaysWhatTheSessionHadJudged)
{
    Root root;
    Session s(kCanned);
    ecuio_recorder_t* r = open_recorder(root);
    ASSERT_NE(r, nullptr);
    const fs::path folder = folder_of(r);
    ASSERT_EQ(ecuio_session_record(s.s, r), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_recorder_close(r, "done"), ECUIO_OK);
    const std::vector<std::string> named = kind_lines(folder, "named");
    EXPECT_TRUE(has_line(named, "O2 S1 Voltage  O2 B1S1 Voltage"));
    EXPECT_TRUE(has_line(named, "O2 S8 Short Term Trim  O2 B4S2 Short Term Trim"));
    EXPECT_FALSE(named.empty());

    ecuio_recording_t* rec = nullptr;
    ASSERT_EQ(ecuio_recording_open(folder.string().c_str(), nullptr, nullptr,
                                   &rec),
              ECUIO_OK)
        << "a reader skips the kind it doesn't know: "
        << ecuio_last_error_detail();
    ecuio_recording_info_t info{};
    ASSERT_EQ(ecuio_recording_get_info(rec, &info), ECUIO_OK);
    EXPECT_GE(info.signal_count, 1u);
    ecuio_recording_close(rec);
}

TEST(SignalLabelSessionTest, ALabelThatMovesIsRecordedWhenItMoves)
{
    Recorded m("");
    ASSERT_NE(m.recorder, nullptr);
    m.record();
    ecuio_request_engine e;
    ASSERT_TRUE(ecuio_engine_init(&e, 1));
    uint32_t published = 0;
    const uint32_t rx = m.session.s->module_rx[0];
    const auto set = [&](uint8_t layout, uint8_t mask) {
        e.chans[0].label_layout = layout;
        e.chans[0].label_mask = mask;
        ++e.chans[0].generation;
        ecuio_publish_support(m.session.s, e, 0, rx, published);
    };
    set(ECUIO_LABEL_PID13, 0x0F);
    set(ECUIO_LABEL_PID13, 0x0F);
    set(ECUIO_LABEL_NONE, 0);
    m.close();
    const std::vector<std::string> named = kind_lines(m.folder, "named");
    int first = 0;
    int reverted = 0;
    for (const std::string& l : named) {
        first += l == "O2 S1 Voltage  O2 B1S1 Voltage" ? 1 : 0;
        reverted += l == "O2 S1 Voltage  O2 S1 Voltage" ? 1 : 0;
    }
    EXPECT_EQ(first, 1) << "judged once, the same answer again says nothing";
    EXPECT_EQ(reverted, 1) << "back to the static name";
    EXPECT_EQ(label_of(m.session.s, "O2 S1 Voltage"), "O2 S1 Voltage");
}
