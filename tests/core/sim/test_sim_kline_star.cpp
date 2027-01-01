#include "../../../core/src/sim/sim_kline_wire.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;

constexpr uint8_t kAddress = ECUIO_SIM_KLINE_ADDRESS;
constexpr uint8_t kTester = ECUIO_SIM_KLINE_TESTER;
constexpr uint32_t kInit = ECUIO_SIM_KLINE_INIT_BAUD;
constexpr int64_t kWait = 400000;
constexpr int64_t kByte = (11000000 + kInit / 2) / kInit;

Bytes cat(Bytes a, const Bytes& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

Bytes star(const Bytes& pdu, uint8_t target = kAddress,
           uint8_t source = kTester)
{
    Bytes f = cat({ECUIO_SIM_KLINE_STAR, target, source,
                   static_cast<uint8_t>(pdu.size())},
                  pdu);
    uint8_t x = 0;
    for (const uint8_t b : f) {
        x = static_cast<uint8_t>(x ^ b);
    }
    f.push_back(x);
    return f;
}

Bytes answer(const Bytes& pdu)
{
    return star(pdu, kTester, kAddress);
}

const Bytes kStatus = {0x1A, ECUIO_SIM_KLINE_ID_STATUS};
const Bytes kStatusUp = {0x5A, ECUIO_SIM_KLINE_ID_STATUS, 1};

ecuio_sim_kline_wire_config starred(bool no_init = true)
{
    ecuio_sim_kline_wire_config c;
    c.framing = ecuio_sim_kline_framing::star;
    c.no_init = no_init;
    return c;
}

struct Line {
    ecuio_sim_kline_wire w;
    int64_t now = 0;

    explicit Line(const ecuio_sim_kline_config& module = {},
                  const ecuio_sim_kline_wire_config& wire = starred())
    {
        EXPECT_TRUE(ecuio_sim_kline_wire_arm(w, wire, module));
        ecuio_sim_kline_wire_parity(w, now, true);
    }

    void send(const Bytes& b)
    {
        ecuio_sim_kline_wire_send(w, now, b.data(),
                                  static_cast<uint32_t>(b.size()));
    }

    Bytes read()
    {
        uint8_t out[1024];
        const uint32_t n = ecuio_sim_kline_wire_read(w, now, out, sizeof out);
        return Bytes(out, out + n);
    }

    Bytes exchange(const Bytes& f)
    {
        send(f);
        now += kWait;
        const Bytes all = read();
        if (all.size() < f.size() ||
            !std::equal(f.begin(), f.end(), all.begin())) {
            ADD_FAILURE() << "the echo is not the frame sent";
            return all;
        }
        return Bytes(all.begin() + static_cast<long>(f.size()), all.end());
    }

    Bytes ask(const Bytes& pdu) { return exchange(star(pdu)); }
};

TEST(SimKlineStarTest, AStarFrameIsHeardAt8E1AndAnsweredInItsEnvelopeOnTheClock)
{
    Line l;
    const Bytes f = star(kStatus);
    ASSERT_EQ(f, (Bytes{0xB8, kAddress, kTester, 0x02, 0x1A, 0x9B,
                        static_cast<uint8_t>(0xB8 ^ kAddress ^ kTester ^ 0x02 ^
                                             0x1A ^ 0x9B)}));
    l.send(f);
    const int64_t end = l.now + static_cast<int64_t>(f.size()) * kByte;
    const Bytes up = answer(kStatusUp);
    l.now = end - 1;
    EXPECT_EQ(l.read(), Bytes(f.begin(), f.end() - 1)) << "eleven bits a byte";
    l.now = end + ECUIO_SIM_KLINE_P2_US + kByte - 1;
    EXPECT_EQ(l.read(), Bytes{f.back()});
    l.now += 1;
    EXPECT_EQ(l.read(), Bytes{up[0]}) << "the answer's first byte at P2";
    l.now = end + ECUIO_SIM_KLINE_P2_US +
            static_cast<int64_t>(up.size()) * kByte;
    EXPECT_EQ(l.read(), Bytes(up.begin() + 1, up.end()));
    EXPECT_EQ(l.w.inits, 0u) << "a module with no init";
    EXPECT_EQ(l.w.frames, 1u);

    const Bytes head(f.begin(), f.begin() + 3);
    const Bytes rest(f.begin() + 3, f.end());
    l.now += kWait;
    l.send(head);
    l.now += 3 * kByte + ECUIO_SIM_KLINE_GAP_US;
    l.send(rest);
    l.now += kWait;
    EXPECT_EQ(l.read(), cat(f, up)) << "a frame in parts within the gap";
}

TEST(SimKlineStarTest, AStarModuleTakesOnlyItsOwnEnvelopeAndParity)
{
    Line l;
    Bytes bad = star(kStatus);
    bad.back() = static_cast<uint8_t>(bad.back() ^ 0x01);
    Bytes summed = star(kStatus);
    summed.back() = 0;
    for (size_t i = 0; i + 1 < summed.size(); ++i) {
        summed.back() = static_cast<uint8_t>(summed.back() + summed[i]);
    }
    const Bytes dropped[] = {
        bad,
        summed,
        star(kStatus, 0x02),
        {ECUIO_SIM_KLINE_STAR, kAddress, kTester, 0x00,
         static_cast<uint8_t>(ECUIO_SIM_KLINE_STAR ^ kAddress ^ kTester)},
    };
    for (const Bytes& f : dropped) {
        EXPECT_TRUE(l.exchange(f).empty());
    }
    EXPECT_EQ(l.w.dropped, 4u);
    Bytes iso = {0x82, kAddress, kTester, 0x1A, ECUIO_SIM_KLINE_ID_STATUS};
    iso.push_back(static_cast<uint8_t>(0x82 + kAddress + kTester + 0x1A +
                                       ECUIO_SIM_KLINE_ID_STATUS));
    EXPECT_TRUE(l.exchange(iso).empty()) << "an ISO 14230 frame";
    EXPECT_EQ(l.ask(kStatus), answer(kStatusUp));

    const Bytes f = star(kStatus);
    ecuio_sim_kline_wire_parity(l.w, l.now, false);
    l.send(f);
    l.now += kWait;
    EXPECT_EQ(l.read(), f) << "an 8N1 frame is the echo alone";
    EXPECT_EQ(l.w.dropped, 5u);
    ecuio_sim_kline_wire_parity(l.w, l.now, true);
    l.send(f);
    l.now += static_cast<int64_t>(f.size()) * kByte;
    ASSERT_EQ(l.read(), f);
    ecuio_sim_kline_wire_parity(l.w, l.now, false);
    l.now += kWait;
    const uint32_t garbled = l.w.garbled;
    EXPECT_TRUE(l.read().empty()) << "the answer at 8E1 is garbled at 8N1";
    EXPECT_EQ(l.w.garbled - garbled, answer(kStatusUp).size());
}

TEST(SimKlineStarTest, AStarAnswerCarriesAFullLengthByteOfData)
{
    ecuio_sim_kline_config module;
    module.default_reads = true;
    Line l(module);
    const Bytes longest = l.ask({0x23, 0x08, 0x00, 0x00, 0xFE});
    ASSERT_EQ(longest.size(), 5u + 0xFF);
    EXPECT_EQ(longest[3], 0xFF) << "the length counts the data alone";
    EXPECT_EQ(Bytes(longest.begin() + 5, longest.end() - 1),
              Bytes(l.w.k.code.begin(), l.w.k.code.begin() + 0xFE));
    EXPECT_EQ(l.ask({0x23, 0x08, 0x00, 0x00, 0xFF}),
              answer({0x7F, 0x23, ECUIO_SIM_NRC_LENGTH}))
        << "256 bytes fit no star frame";
}

TEST(SimKlineStarTest, AStarModuleWithAFastInitWakesOnItsStartAndSleepsAtP3max)
{
    Line l({}, starred(false));
    EXPECT_TRUE(l.ask(kStatus).empty()) << "asleep until its init";
    l.now += ECUIO_SIM_KLINE_IDLE_US;
    ecuio_sim_kline_wire_low(l.w, l.now, ECUIO_SIM_KLINE_LOW_US);
    l.now += ECUIO_SIM_KLINE_WAKE_US;
    EXPECT_EQ(l.ask({0x81}),
              answer({0xC1, ECUIO_SIM_KLINE_KB1, ECUIO_SIM_KLINE_KB2}));
    EXPECT_EQ(l.w.inits, 1u);
    EXPECT_EQ(l.ask(kStatus), answer(kStatusUp));
    l.now = l.w.p3_us + ECUIO_SIM_KLINE_P3MAX_US;
    EXPECT_TRUE(l.ask(kStatus).empty());
}
}
