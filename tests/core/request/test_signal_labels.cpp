
#include "test_obd2_support.h"

#include "../../../core/src/signal/signal_labels.h"

namespace {
const ecuio_signal_def_t* def_named(const char* name)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    for (uint32_t i = 0; i < set->count; ++i) {
        if (std::strcmp(set->defs[i].name, name) == 0) {
            return &set->defs[i];
        }
    }
    return nullptr;
}

std::string label(const char* name, uint8_t layout, uint8_t mask)
{
    const ecuio_signal_def_t* d = def_named(name);
    char out[ECUIO_LABEL_MAX] = "";
    return d != nullptr && ecuio_label_of(*d, layout, mask, out)
               ? std::string(out)
               : std::string("none");
}

constexpr uint32_t kBoth = 0x00102008u;
constexpr uint32_t kOnly13 = 0x00102000u;
constexpr uint32_t kOnly1D = 0x00100008u;

struct Walked {
    ecuio_request_engine e;
    int64_t now = 0;

    explicit Walked(uint32_t bitmap)
    {
        EXPECT_NO_FATAL_FAILURE(one_channel_of(&e, {0x0C}));
        ecuio_engine_probe(&e);
        EXPECT_NO_FATAL_FAILURE(send_bitmap_request(&e, 0, 0x00, now));
        EXPECT_EQ(answer_bitmap(&e, 0, 0x00, bitmap, now + 4 * kMs),
                  ecuio_reply::positive);
    }
    uint8_t ask()
    {
        now += ECUIO_ENGINE_WAIT_US;
        return send_any(&e, 0, now);
    }
    uint8_t ask_after_a_second()
    {
        now += 1000 * kMs;
        return send_any(&e, 0, now);
    }
    void answer(uint8_t pid, uint8_t mask)
    {
        const uint8_t reply[3] = {0x41, pid, mask};
        EXPECT_EQ(ecuio_engine_on_frame(&e, 0, reply, sizeof(reply),
                                        now + 4 * kMs, nullptr),
                  ecuio_reply::positive);
    }
    void silence()
    {
        now += ECUIO_ENGINE_WAIT_US;
        EXPECT_TRUE(ecuio_engine_expire(&e, 0, now));
    }
    const ecuio_engine_channel& ch() const { return e.chans[0]; }
};
}

TEST(SignalLabelTest, ThePidAtBitIIsTheSensorAtBitIOfTheAnswer)
{
    const char* const names[8] = {"O2 S1 Voltage", "O2 S2 Voltage",
                                  "O2 S3 Voltage", "O2 S4 Voltage",
                                  "O2 S5 Voltage", "O2 S6 Voltage",
                                  "O2 S7 Voltage", "O2 S8 Voltage"};
    const char* const four_banks[8] = {"B1S1", "B1S2", "B2S1", "B2S2",
                                       "B3S1", "B3S2", "B4S1", "B4S2"};
    for (uint32_t i = 0; i < 8; ++i) {
        EXPECT_EQ(label(names[i], ECUIO_LABEL_PID1D, 0xFF),
                  std::string("O2 ") + four_banks[i] + " Voltage");
    }
    EXPECT_EQ(label("O2 S1 Voltage", ECUIO_LABEL_PID13, 0x0F),
              "O2 B1S1 Voltage");
    EXPECT_EQ(label("O2 S4 Voltage", ECUIO_LABEL_PID13, 0x0F),
              "O2 B1S4 Voltage");
    EXPECT_EQ(label("O2 S5 Voltage", ECUIO_LABEL_PID13, 0x0F), "none")
        << "no fifth sensor listed";
    EXPECT_EQ(label("O2 S1 Voltage", ECUIO_LABEL_PID13, 0xF0), "none")
        << "the PID's place is its bit, never the n-th set bit";
    EXPECT_EQ(label("O2 S5 Voltage", ECUIO_LABEL_PID13, 0xF0),
              "O2 B2S1 Voltage");
    EXPECT_EQ(label("O2 S1 Voltage", ECUIO_LABEL_PID13, 0x33),
              "O2 B1S1 Voltage");
    EXPECT_EQ(label("O2 S2 Voltage", ECUIO_LABEL_PID13, 0x33),
              "O2 B1S2 Voltage");
    EXPECT_EQ(label("O2 S3 Voltage", ECUIO_LABEL_PID13, 0x33), "none")
        << "PID 0x16 has no bit set in a sparse 0x33";
    EXPECT_EQ(label("O2 S5 Voltage", ECUIO_LABEL_PID13, 0x33),
              "O2 B2S1 Voltage")
        << "PID 0x18 is bit 4";
    EXPECT_EQ(label("O2 S6 Voltage", ECUIO_LABEL_PID13, 0x33),
              "O2 B2S2 Voltage");
    EXPECT_EQ(label("O2 S2 Voltage", ECUIO_LABEL_PID1D, 0x05), "none");
    EXPECT_EQ(label("O2 S3 Voltage", ECUIO_LABEL_PID1D, 0x05),
              "O2 B2S1 Voltage")
        << "PID 1D's four banks of two: bit 2 is bank 2 sensor 1";
    EXPECT_EQ(label("O2 S1 Voltage", ECUIO_LABEL_PID1D, 0x05),
              "O2 B1S1 Voltage");
    EXPECT_EQ(label("O2 S8 Voltage", ECUIO_LABEL_PID1D, 0x80),
              "O2 B4S2 Voltage");
    EXPECT_EQ(label("O2 S2 Short Term Trim", ECUIO_LABEL_PID1D, 0xFF),
              "O2 B1S2 Short Term Trim");
    EXPECT_EQ(label("O2 S1 Lambda (V)", ECUIO_LABEL_PID1D, 0xFF),
              "O2 B1S1 Lambda (V)");
    EXPECT_EQ(label("O2 S1 Voltage", ECUIO_LABEL_NONE, 0xFF), "none");
    const ecuio_signal_def_t* rpm = def_named("RPM");
    char out[ECUIO_LABEL_MAX];
    ASSERT_NE(rpm, nullptr);
    EXPECT_FALSE(ecuio_label_of(*rpm, ECUIO_LABEL_PID1D, 0xFF, out));
}

TEST(SignalLabelTest, TheProbeAsksPidsTheBitmapsListAndJudgesOneAnswer)
{
    {
        SCOPED_TRACE("PID 13 alone");
        Walked w(kOnly13);
        EXPECT_TRUE(w.ch().walking);
        const uint32_t before = w.ch().generation;
        ASSERT_EQ(w.ask(), 0x13u);
        w.answer(0x13, 0x0F);
        EXPECT_FALSE(w.ch().walking);
        EXPECT_EQ(w.ch().label_layout, ECUIO_LABEL_PID13);
        EXPECT_EQ(w.ch().label_mask, 0x0Fu);
        EXPECT_GT(w.ch().generation, before);
        EXPECT_EQ(w.ask_after_a_second(), 0x0Cu) << "the rotation follows";
    }
    {
        SCOPED_TRACE("PID 1D alone");
        Walked w(kOnly1D);
        ASSERT_EQ(w.ask(), 0x1Du);
        w.answer(0x1D, 0xFF);
        EXPECT_EQ(w.ch().label_layout, ECUIO_LABEL_PID1D);
        EXPECT_EQ(w.ch().label_mask, 0xFFu);
    }
    {
        SCOPED_TRACE("both answered leave the static names");
        Walked w(kBoth);
        ASSERT_EQ(w.ask(), 0x13u);
        w.answer(0x13, 0x0F);
        EXPECT_TRUE(w.ch().walking);
        ASSERT_EQ(w.ask(), 0x1Du);
        w.answer(0x1D, 0xFF);
        EXPECT_FALSE(w.ch().walking);
        EXPECT_EQ(w.ch().label_layout, ECUIO_LABEL_NONE);
    }
    {
        SCOPED_TRACE("one answered, the other refused");
        Walked w(kBoth);
        ASSERT_EQ(w.ask(), 0x13u);
        w.answer(0x13, 0x03);
        ASSERT_EQ(w.ask(), 0x1Du);
        (void)answer_negative(&w.e, 0, 0x01, 0x12, w.now + 4 * kMs);
        EXPECT_FALSE(w.ch().walking);
        EXPECT_EQ(w.ch().label_layout, ECUIO_LABEL_PID13);
        EXPECT_EQ(w.ch().label_mask, 0x03u);
    }
    {
        SCOPED_TRACE("silence and refusal leave the static names");
        Walked w(kOnly13);
        ASSERT_EQ(w.ask(), 0x13u);
        w.silence();
        EXPECT_FALSE(w.ch().walking);
        EXPECT_EQ(w.ch().label_layout, ECUIO_LABEL_NONE);
        Walked r(kOnly1D);
        ASSERT_EQ(r.ask(), 0x1Du);
        (void)answer_negative(&r.e, 0, 0x01, 0x12, r.now + 4 * kMs);
        EXPECT_FALSE(r.ch().walking);
        EXPECT_EQ(r.ch().label_layout, ECUIO_LABEL_NONE);
    }
    {
        SCOPED_TRACE("a bitmap listing neither asks nothing");
        Walked w(0x00000000u);
        EXPECT_FALSE(w.ch().walking);
        EXPECT_EQ(w.ch().label_layout, ECUIO_LABEL_NONE);
    }
}

TEST(SignalLabelTest, ARecoveryJudgesAgainAndAnUnchangedAnswerMovesNothing)
{
    Walked w(kOnly13);
    ASSERT_EQ(w.ask(), 0x13u);
    w.answer(0x13, 0x0F);
    ASSERT_EQ(w.ch().label_mask, 0x0Fu);

    ecuio_engine_probe(&w.e);
    ecuio_engine_rescan(&w.e);
    ASSERT_TRUE(w.ch().walking) << "the probe after a recovery asks again";
    const uint32_t before = w.ch().generation;
    ASSERT_EQ(w.ask(), 0x13u);
    w.answer(0x13, 0x0F);
    EXPECT_EQ(w.ch().generation, before) << "the same answer, the same label";

    ecuio_engine_probe(&w.e);
    ASSERT_EQ(w.ask(), 0x13u);
    w.answer(0x13, 0x03);
    EXPECT_EQ(w.ch().label_mask, 0x03u);
    EXPECT_GT(w.ch().generation, before);

    ecuio_engine_probe(&w.e);
    ASSERT_EQ(w.ask(), 0x13u);
    w.silence();
    EXPECT_EQ(w.ch().label_layout, ECUIO_LABEL_NONE)
        << "a recovery that finds no answer goes back to the static names";
}
