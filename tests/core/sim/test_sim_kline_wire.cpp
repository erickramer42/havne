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

Bytes cat(Bytes a, const Bytes& b)
{
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

Bytes summed(Bytes f)
{
    uint8_t s = 0;
    for (const uint8_t b : f) {
        s = static_cast<uint8_t>(s + b);
    }
    f.push_back(s);
    return f;
}

uint8_t in_format(uint8_t form, const Bytes& pdu)
{
    return static_cast<uint8_t>(form | pdu.size());
}

Bytes physical(const Bytes& pdu, uint8_t target = kAddress)
{
    return summed(cat({in_format(0x80, pdu), target, kTester}, pdu));
}

Bytes reply_of(const Bytes& pdu)
{
    if (pdu.size() > ECUIO_SIM_KLINE_IN_FORMAT_MAX) {
        return summed(cat({0x80, kTester, kAddress,
                           static_cast<uint8_t>(pdu.size())},
                          pdu));
    }
    return summed(cat({in_format(0x80, pdu), kTester, kAddress}, pdu));
}

const Bytes kStart = {0x81};
const Bytes kStarted = {0xC1, ECUIO_SIM_KLINE_KB1, ECUIO_SIM_KLINE_KB2};
const Bytes kStatus = {0x1A, ECUIO_SIM_KLINE_ID_STATUS};
const Bytes kStatusUp = {0x5A, ECUIO_SIM_KLINE_ID_STATUS, 1};
const Bytes kAlive = {0x3E};
const Bytes kAliveOn = {0x7E};

struct Line {
    ecuio_sim_kline_wire w;
    int64_t now = 0;

    explicit Line(const ecuio_sim_kline_config& module = {},
                  const ecuio_sim_kline_wire_config& wire = {})
    {
        EXPECT_TRUE(ecuio_sim_kline_wire_arm(w, wire, module));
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

    void rate(uint32_t baud) { ecuio_sim_kline_wire_rate(w, now, baud); }

    Bytes exchange(const Bytes& f, int64_t wait = kWait)
    {
        send(f);
        now += wait;
        const Bytes all = read();
        if (all.size() < f.size() || !std::equal(f.begin(), f.end(), all.begin())) {
            ADD_FAILURE() << "the echo is not the frame sent";
            return all;
        }
        return Bytes(all.begin() + static_cast<long>(f.size()), all.end());
    }

    Bytes ask(const Bytes& pdu) { return exchange(physical(pdu)); }

    void wake()
    {
        now += ECUIO_SIM_KLINE_IDLE_US;
        ecuio_sim_kline_wire_low(w, now, ECUIO_SIM_KLINE_LOW_US);
        now += ECUIO_SIM_KLINE_WAKE_US;
        ASSERT_EQ(exchange(physical(kStart)),
                  reply_of({0xC1, w.config.kb1, w.config.kb2}));
    }

    Bytes key_request()
    {
        const Bytes seed = ask({0x27, 0x01});
        EXPECT_EQ(seed.size(), 3u + 6u + 1u);
        Bytes key = {0x27, 0x02, 0, 0, 0, 0};
        if (seed.size() == 10) {
            ecuio_sim_security_key(seed.data() + 5, 4, key.data() + 2);
        }
        return key;
    }

    void unlock_development()
    {
        ASSERT_EQ(ask({0x10, 0x86}), reply_of({0x50, 0x86}));
        ASSERT_EQ(ask(key_request()), reply_of({0x67, 0x02}));
    }
};

TEST(SimKlineWireTest, AFastInitWakesTheModuleOnlyOnItsTiming)
{
    {
        Line l;
        EXPECT_TRUE(l.ask(kStatus).empty()) << "asleep, a frame is not heard";
        l.wake();
        EXPECT_EQ(l.w.inits, 1u);
        EXPECT_EQ(l.ask(kStatus), reply_of(kStatusUp));
        EXPECT_EQ(l.ask(kStart), reply_of(kStarted))
            << "a start while awake is answered again";
    }
    const struct {
        const char* name;
        int64_t idle_us;
        int64_t low_us;
        int64_t start_us;
        Bytes first;
    } wrong[] = {
        {"a short low", 310000, 23000, 50000, kStart},
        {"a long low", 310000, 27000, 50000, kStart},
        {"an early start", 310000, 25000, 48000, kStart},
        {"a late start", 310000, 25000, 52000, kStart},
        {"no start first", 310000, 25000, 50000, kStatus},
        {"no idle before it", 200000, 25000, 50000, kStart},
    };
    for (const auto& row : wrong) {
        SCOPED_TRACE(row.name);
        Line l;
        l.send({0x00});
        l.now += row.idle_us;
        EXPECT_EQ(l.read(), Bytes{0x00});
        ecuio_sim_kline_wire_low(l.w, l.now, row.low_us);
        l.now += row.start_us;
        EXPECT_TRUE(l.ask(row.first).empty());
        EXPECT_TRUE(l.ask(kStatus).empty());
        EXPECT_EQ(l.w.inits, 0u);
        l.wake();
        EXPECT_EQ(l.ask(kStatus), reply_of(kStatusUp))
            << "a right init after it still wakes the module";
    }
}

TEST(SimKlineWireTest, AFiveBaudInitSendsSyncAndKeyBytesAtTheirTimes)
{
    Line l;
    ecuio_sim_kline_wire_slow(l.w, l.now, kAddress);
    const int64_t byte = (10000000 + kInit / 2) / kInit;
    const int64_t sync_end =
        ECUIO_SIM_KLINE_SLOW_BYTE_US + ECUIO_SIM_KLINE_W1_US + byte;
    l.now = sync_end - 1;
    EXPECT_TRUE(l.read().empty());
    l.now = sync_end;
    EXPECT_EQ(l.read(), Bytes{ECUIO_SIM_KLINE_SYNC});
    l.now = sync_end + ECUIO_SIM_KLINE_W2_US + byte;
    EXPECT_EQ(l.read(), Bytes{ECUIO_SIM_KLINE_KB1});
    const int64_t kb2_end = l.now + ECUIO_SIM_KLINE_W3_US + byte;
    l.now = kb2_end;
    EXPECT_EQ(l.read(), Bytes{ECUIO_SIM_KLINE_KB2});
    l.now += ECUIO_SIM_KLINE_W4_MIN_US;
    const Bytes inverted = {static_cast<uint8_t>(~ECUIO_SIM_KLINE_KB2)};
    l.send(inverted);
    l.now = l.w.p3_us - 1;
    l.send(physical(kStatus));
    l.now += kWait;
    EXPECT_EQ(l.read(), cat(cat(inverted, {static_cast<uint8_t>(~kAddress)}),
                            physical(kStatus)))
        << "a request over the inverted address is not heard";
    EXPECT_EQ(l.w.inits, 1u);
    EXPECT_EQ(l.ask(kStatus), reply_of(kStatusUp));

    const struct {
        const char* name;
        uint8_t address;
        int64_t answer_us;
        uint8_t answer;
    } wrong[] = {
        {"even parity", static_cast<uint8_t>(kAddress | 0x80),
         ECUIO_SIM_KLINE_W4_MIN_US, inverted[0]},
        {"another address", 0x02, ECUIO_SIM_KLINE_W4_MIN_US, inverted[0]},
        {"an early answer", kAddress, ECUIO_SIM_KLINE_W4_MIN_US - 2000,
         inverted[0]},
        {"a late answer", kAddress, ECUIO_SIM_KLINE_W4_MAX_US + 2000,
         inverted[0]},
        {"the key byte not inverted", kAddress, ECUIO_SIM_KLINE_W4_MIN_US,
         ECUIO_SIM_KLINE_KB2},
    };
    for (const auto& row : wrong) {
        SCOPED_TRACE(row.name);
        Line m;
        ecuio_sim_kline_wire_slow(m.w, m.now, row.address);
        m.now = ECUIO_SIM_KLINE_SLOW_BYTE_US + ECUIO_SIM_KLINE_W1_US +
                ECUIO_SIM_KLINE_W2_US + ECUIO_SIM_KLINE_W3_US + 3 * byte +
                row.answer_us;
        const Bytes heard = m.read();
        m.send({row.answer});
        m.now += 100000;
        const Bytes after = m.read();
        EXPECT_EQ(after, Bytes{row.answer}) << "the echo alone";
        EXPECT_EQ(m.w.inits, 0u);
        EXPECT_TRUE(m.ask(kStatus).empty());
        EXPECT_EQ(heard.empty(), row.address != kAddress);
    }

    const int64_t sync_start = sync_end - byte;
    const int64_t kb2_start = kb2_end - byte;
    const int64_t kb1_end = kb2_start - ECUIO_SIM_KLINE_W3_US;
    enum class cut { send, low, slow };
    const struct {
        const char* name;
        int64_t at_us;
        cut how;
        Bytes heard;
    } abandoned[] = {
        {"a byte before the sync", sync_start - ECUIO_SIM_KLINE_W1_US / 2,
         cut::send, {0x00}},
        {"a byte between KB1 and KB2", kb1_end + ECUIO_SIM_KLINE_W3_US / 2,
         cut::send, {ECUIO_SIM_KLINE_SYNC, ECUIO_SIM_KLINE_KB1, 0x00}},
        {"a low pulse a microsecond into the sync", sync_start + 1, cut::low,
         {ECUIO_SIM_KLINE_SYNC}},
        {"a second slow init as KB2 begins", kb2_start, cut::slow,
         {ECUIO_SIM_KLINE_SYNC, ECUIO_SIM_KLINE_KB1}},
    };
    for (const auto& row : abandoned) {
        SCOPED_TRACE(row.name);
        Line m;
        ecuio_sim_kline_wire_slow(m.w, m.now, kAddress);
        m.now = row.at_us;
        if (row.how == cut::send) {
            m.send({0x00});
        } else if (row.how == cut::low) {
            ecuio_sim_kline_wire_low(m.w, m.now, ECUIO_SIM_KLINE_LOW_US);
        } else {
            ecuio_sim_kline_wire_slow(m.w, m.now, kAddress);
        }
        m.now = kb2_end + ECUIO_SIM_KLINE_W4_MIN_US;
        m.send(inverted);
        m.now += 100000;
        EXPECT_EQ(m.read(), cat(row.heard, inverted))
            << "only what had begun, and an abandoned init is not finished";
        EXPECT_EQ(m.w.inits, 0u);
    }
}

TEST(SimKlineWireTest, EachHeaderFormIsAnsweredInItsOwnAndABadOneIsNot)
{
    Line l;
    l.wake();
    const Bytes status = reply_of(kStatusUp);
    EXPECT_EQ(l.exchange(summed(cat({0x02}, kStatus))),
              summed(cat({0x03}, kStatusUp)))
        << "no address";
    EXPECT_EQ(l.exchange(summed(cat({0x80, kAddress, kTester, 0x02}, kStatus))),
              status)
        << "a length byte";
    EXPECT_EQ(l.exchange(summed(cat({0xC2, ECUIO_SIM_KLINE_FUNCTIONAL, kTester},
                                    kStatus))),
              status)
        << "functional, answered physically";

    Bytes bad_sum = physical(kStatus);
    bad_sum.back() = static_cast<uint8_t>(bad_sum.back() + 1);
    const Bytes silent[] = {
        bad_sum,
        physical(kStatus, 0x02),
        summed(cat({0xC2, 0x6A, kTester}, kStatus)),
        summed(cat({0x42, kAddress, kTester}, kStatus)),
    };
    for (const Bytes& f : silent) {
        EXPECT_TRUE(l.exchange(f).empty());
    }
    EXPECT_EQ(l.w.dropped, 4u);
    EXPECT_EQ(l.ask(kStatus), status);
}

TEST(SimKlineWireTest, TheKeyBytesSetWhichFormsTheModuleTakesAndHowLongItAnswers)
{
    Line l;
    l.wake();
    l.unlock_development();
    const Bytes long_read = l.ask({0x23, 0x08, 0x00, 0x00, 0x80});
    ASSERT_EQ(long_read.size(), 4u + 0x81u + 1u);
    EXPECT_EQ(long_read[0], 0x80);
    EXPECT_EQ(long_read[3], 0x81) << "past 63 bytes, a length byte";
    EXPECT_EQ(Bytes(long_read.begin() + 5, long_read.end() - 1),
              Bytes(l.w.k.code.begin(), l.w.k.code.begin() + 0x80));
    EXPECT_EQ(l.ask({0x23, 0x08, 0x00, 0x00, 0xFF}),
              reply_of({0x7F, 0x23, ECUIO_SIM_NRC_LENGTH}))
        << "256 bytes fit no frame";

    ecuio_sim_kline_wire_config narrow;
    narrow.kb1 = 0x8D;
    Line n({}, narrow);
    n.now += ECUIO_SIM_KLINE_IDLE_US;
    ecuio_sim_kline_wire_low(n.w, n.now, ECUIO_SIM_KLINE_LOW_US);
    n.now += ECUIO_SIM_KLINE_WAKE_US;
    EXPECT_EQ(n.ask(kStart), reply_of({0xC1, 0x8D, ECUIO_SIM_KLINE_KB2}));
    EXPECT_TRUE(
        n.exchange(summed(cat({0x80, kAddress, kTester, 0x02}, kStatus))).empty())
        << "no length byte in its key bytes";
    n.unlock_development();
    EXPECT_EQ(n.ask({0x23, 0x08, 0x00, 0x00, 0x80}),
              reply_of({0x7F, 0x23, ECUIO_SIM_NRC_LENGTH}));

    ecuio_sim_kline_wire_config addressed;
    addressed.kb1 = 0x8B;
    Line a({}, addressed);
    a.now += ECUIO_SIM_KLINE_IDLE_US;
    ecuio_sim_kline_wire_low(a.w, a.now, ECUIO_SIM_KLINE_LOW_US);
    a.now += ECUIO_SIM_KLINE_WAKE_US;
    ASSERT_EQ(a.ask(kStart).size(), 7u);
    EXPECT_TRUE(a.exchange(summed(cat({0x02}, kStatus))).empty());
}

TEST(SimKlineWireTest, AFrameInPartsIsTakenWithinTheGapAndDroppedPastIt)
{
    Line l;
    l.wake();
    const Bytes f = physical(kStatus);
    const Bytes head(f.begin(), f.begin() + 2);
    const Bytes rest(f.begin() + 2, f.end());
    const int64_t byte = (10000000 + kInit / 2) / kInit;
    for (const int64_t late : {int64_t{0}, int64_t{1}}) {
        SCOPED_TRACE(late);
        const int64_t sent = l.now;
        l.send(head);
        l.now = sent + 2 * byte + ECUIO_SIM_KLINE_GAP_US + late;
        l.send(rest);
        l.now += kWait;
        const Bytes echo = cat(head, rest);
        EXPECT_EQ(l.read(), late == 0 ? cat(echo, reply_of(kStatusUp)) : echo);
    }
    EXPECT_EQ(l.ask(kStatus), reply_of(kStatusUp));
}

TEST(SimKlineWireTest, TheRateSwitchesOnlyAfterTheAnswerAtTheOldRate)
{
    const Bytes to_fast = {0x10, 0x85, 0x05};
    {
        Line l;
        l.wake();
        EXPECT_EQ(l.ask(to_fast), reply_of({0x50, 0x85}))
            << "the answer comes at the init rate";
        EXPECT_TRUE(l.ask(kStatus).empty()) << "the module has moved on";
        l.rate(115200);
        EXPECT_EQ(l.ask(kAlive), reply_of(kAliveOn));
        EXPECT_EQ(l.ask({0x10, 0x81}), reply_of({0x50, 0x81}));
        EXPECT_TRUE(l.ask(kStatus).empty()) << "back at the init rate";
        l.rate(kInit);
        EXPECT_EQ(l.ask(kStatus).size(), 7u);
    }
    {
        Line l;
        l.wake();
        l.send(physical(to_fast));
        l.rate(115200);
        l.now += kWait;
        EXPECT_TRUE(l.read().empty()) << "switched before the answer";
        EXPECT_GE(l.w.garbled, 6u);
        EXPECT_EQ(l.ask(kAlive), reply_of(kAliveOn))
            << "a 3E at the new rate finds the module";
    }
    {
        Line l;
        l.wake();
        l.rate(0);
        EXPECT_EQ(l.w.tester_baud, kInit) << "a rate of 0 is ignored";
        EXPECT_EQ(l.ask(kStatus), reply_of(kStatusUp));
    }
    for (const uint32_t off : {10600u, 10200u}) {
        Line l;
        l.wake();
        l.rate(off);
        EXPECT_EQ(l.ask(kStatus), reply_of(kStatusUp)) << off;
    }
    for (const uint32_t off : {10700u, 10100u}) {
        Line l;
        l.wake();
        l.rate(off);
        l.send(physical(kStatus));
        l.now += kWait;
        EXPECT_EQ(l.read(), physical(kStatus)) << "the echo alone at " << off;
    }
}

TEST(SimKlineWireTest, P3maxOfSilenceSendsTheModuleToSleepAtItsInitRate)
{
    ecuio_sim_kline_config module;
    module.boot = true;
    Line l(module);
    l.wake();
    ASSERT_EQ(l.ask({0x10, 0x85, 0x05}), reply_of({0x50, 0x85}));
    l.rate(115200);
    for (int i = 0; i < 3; ++i) {
        l.now += ECUIO_SIM_KLINE_P3MAX_US - kWait - 1000;
        ASSERT_EQ(l.ask(kAlive), reply_of(kAliveOn)) << i;
    }
    l.now += ECUIO_SIM_KLINE_P3MAX_US;
    EXPECT_TRUE(l.ask(kAlive).empty());
    EXPECT_TRUE(l.ask(kAlive).empty());
    l.rate(kInit);
    EXPECT_TRUE(l.ask(kAlive).empty()) << "asleep until an init";
    l.wake();
    EXPECT_EQ(l.ask({0x36}), reply_of({0x7F, 0x36, ECUIO_SIM_KLINE_NRC_MODE}))
        << "the session went with the link";
    EXPECT_FALSE(l.w.k.running);
}

TEST(SimKlineWireTest, OnlyFramesTheModuleTakesAndItsAnswersHoldP3max)
{
    Line l;
    l.wake();
    Bytes bad_sum = physical(kStatus);
    bad_sum.back() = static_cast<uint8_t>(bad_sum.back() + 1);
    const int64_t last = l.w.p3_us;
    const int64_t step = ECUIO_SIM_KLINE_P3MAX_US / 5;
    l.now = last + step;
    EXPECT_TRUE(l.exchange(bad_sum).empty());
    l.now = last + 2 * step;
    EXPECT_TRUE(l.exchange(physical(kStatus, 0x02)).empty());
    l.now = last + 3 * step;
    ecuio_sim_kline_wire_low(l.w, l.now, ECUIO_SIM_KLINE_LOW_US);
    ecuio_sim_kline_wire_slow(l.w, l.now, kAddress);
    l.now = last + 4 * step;
    l.rate(115200);
    ASSERT_EQ(l.w.link, ecuio_sim_kline_link::awake);
    EXPECT_TRUE(l.exchange(physical(kStatus)).empty());
    EXPECT_EQ(l.w.dropped, 3u) << "the wrong rate frame was heard awake";
    l.rate(kInit);
    l.now = last + ECUIO_SIM_KLINE_P3MAX_US;
    EXPECT_TRUE(l.ask(kStatus).empty()) << "P3max ran from the last answer";

    Line m;
    m.wake();
    const Bytes f = physical(kStatus);
    const int64_t byte = (10000000 + kInit / 2) / kInit;
    m.now = m.w.p3_us + ECUIO_SIM_KLINE_P3MAX_US - byte;
    m.send(Bytes(f.begin(), f.begin() + 2));
    m.now += 2 * byte;
    m.send(Bytes(f.begin() + 2, f.end()));
    m.now += kWait;
    EXPECT_EQ(m.read(), cat(f, reply_of(kStatusUp)))
        << "a frame begun inside P3max is heard to its end";

    for (const uint32_t early : {1u, 0u}) {
        SCOPED_TRACE(early);
        Line r;
        r.wake();
        r.send(f);
        const int64_t answered = r.w.p3_us;
        r.now = answered + ECUIO_SIM_KLINE_P3MIN_US - early;
        r.send(f);
        r.now += kWait;
        const Bytes status = reply_of(kStatusUp);
        EXPECT_EQ(r.read(),
                  cat(cat(f, status), early != 0 ? f : cat(f, status)));
        EXPECT_EQ(r.w.dropped, early)
            << "a request sooner than P3min after the module's reply";
        EXPECT_EQ(r.w.p3_us > answered, early == 0);
    }
}

TEST(SimKlineWireTest, OnTheWireP3maxAloneEndsTheSessionAtItsBound)
{
    const Bytes read = {0x23, 0x08, 0x00, 0x00, 0x04};
    const Bytes f = physical(read);
    const Bytes head(f.begin(), f.begin() + 2);
    const Bytes rest(f.begin() + 2, f.end());
    Bytes bad_sum = physical(kStatus);
    bad_sum.back() = static_cast<uint8_t>(bad_sum.back() + 1);
    const int64_t byte = (10000000 + kInit / 2) / kInit;
    const struct {
        const char* name;
        int64_t begun_us;
        bool parts;
        bool answered;
    } rows[] = {
        {"a request a microsecond inside P3max", -1, false, true},
        {"a request at P3max", 0, false, false},
        {"a head a microsecond inside P3max, ending past it", -1, true, true},
        {"a head at P3max", 0, true, false},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.name);
        Line l;
        l.wake();
        l.unlock_development();
        const Bytes data = reply_of(
            cat({0x63}, Bytes(l.w.k.code.begin(), l.w.k.code.begin() + 4)));
        const int64_t begun =
            l.w.p3_us + ECUIO_SIM_KLINE_P3MAX_US + row.begun_us;
        Bytes echo = f;
        if (row.parts) {
            echo = cat(bad_sum, f);
            l.now = begun - static_cast<int64_t>(bad_sum.size()) * byte;
            l.send(cat(bad_sum, head));
            l.now = begun + static_cast<int64_t>(head.size()) * byte;
            l.send(rest);
        } else {
            l.now = begun;
            l.send(f);
        }
        l.now += kWait;
        EXPECT_EQ(l.read(), row.answered ? cat(echo, data) : echo);
    }

    Line l;
    l.wake();
    l.unlock_development();
    for (int i = 0; i < 3; ++i) {
        l.now = l.w.p3_us + ECUIO_SIM_KLINE_P3MAX_US / 2;
        ASSERT_EQ(l.ask(kStart), reply_of(kStarted)) << i;
    }
    l.now = l.w.p3_us + ECUIO_SIM_KLINE_P3MAX_US / 2;
    EXPECT_EQ(l.ask(read),
              reply_of(cat({0x63}, Bytes(l.w.k.code.begin(),
                                         l.w.k.code.begin() + 4))))
        << "a link held past S3 by starts alone keeps its session";
}

TEST(SimKlineWireTest, AP3maxLapseEndsTheSessionWhileAnEraseIsPending)
{
    ecuio_sim_kline_config module;
    module.boot = true;
    module.erase_polls = 2;
    const uint32_t first = ECUIO_SIM_MEMORY_CODE_ADDRESS;
    const uint32_t last = first + ECUIO_SIM_FLASH_SECTOR_BYTES - 1;
    const Bytes erase = {0x31,
                         ECUIO_SIM_KLINE_ERASE,
                         static_cast<uint8_t>(first >> 16),
                         static_cast<uint8_t>(first >> 8),
                         static_cast<uint8_t>(first),
                         static_cast<uint8_t>(last >> 16),
                         static_cast<uint8_t>(last >> 8),
                         static_cast<uint8_t>(last)};
    const Bytes poll = {0x33, ECUIO_SIM_KLINE_ERASE};
    const Bytes running = reply_of({0x7F, 0x33, ECUIO_SIM_KLINE_NRC_RUNNING});
    const auto pending = [&](Line& l) {
        ASSERT_EQ(l.ask({0x10, 0x85}), reply_of({0x50, 0x85}));
        ASSERT_EQ(l.ask(l.key_request()), reply_of({0x67, 0x02}));
        ASSERT_EQ(l.ask(erase), reply_of({0x71, ECUIO_SIM_KLINE_ERASE}));
        ASSERT_EQ(l.ask(poll), running);
    };
    const auto again = [&](Line& l) {
        EXPECT_EQ(l.w.k.sectors[0], ecuio_sim_sector::erased)
            << "the pending erase finished";
        l.wake();
        EXPECT_EQ(l.ask(poll), reply_of({0x7F, 0x33, ECUIO_SIM_KLINE_NRC_MODE}))
            << "the session went with the link";
        EXPECT_EQ(l.w.k.security.unlocked, 0);
        pending(l);
        EXPECT_EQ(l.ask(poll), running);
        EXPECT_EQ(l.ask(poll), reply_of({0x73, ECUIO_SIM_KLINE_ERASE,
                                         ECUIO_SIM_KLINE_PASSED}))
            << "a new erase runs to its end";
    };
    {
        SCOPED_TRACE("a P3max lapse");
        Line l(module);
        l.wake();
        pending(l);
        l.now += ECUIO_SIM_KLINE_P3MAX_US;
        EXPECT_TRUE(l.ask(poll).empty());
        again(l);
    }
    {
        SCOPED_TRACE("a stop");
        Line l(module);
        l.wake();
        pending(l);
        ASSERT_EQ(l.ask({0x82}), reply_of({0xC2}));
        again(l);
    }
}

TEST(SimKlineWireTest, AStopEndsTheLinkAndTheSession)
{
    Line l;
    l.wake();
    l.unlock_development();
    const Bytes stop = physical({0x82});
    l.send(stop);
    ecuio_sim_kline_wire_low(l.w, l.now, ECUIO_SIM_KLINE_LOW_US);
    l.now += kWait;
    EXPECT_EQ(l.read(), cat(stop, reply_of({0xC2})))
        << "a low pulse leaves the C2 in flight";
    EXPECT_FALSE(l.w.k.developing);
    EXPECT_EQ(l.w.k.security.unlocked, 0);
    EXPECT_NE(l.w.k.sectors[0], ecuio_sim_sector::erased)
        << "no erase was pending";
    EXPECT_TRUE(l.ask(kStatus).empty());
    l.wake();
    EXPECT_EQ(l.ask({0x23, 0x08, 0x00, 0x00, 0x04}),
              reply_of({0x7F, 0x23, ECUIO_SIM_KLINE_NRC_MODE}));
}

TEST(SimKlineWireTest, AWireNotArmedOrMisaddressedStaysSilent)
{
    ecuio_sim_kline_wire w;
    EXPECT_EQ(w.link, ecuio_sim_kline_link::asleep);
    EXPECT_EQ(w.tester_baud, kInit);
    EXPECT_EQ(w.module_baud, kInit);
    EXPECT_EQ(w.inits + w.frames + w.dropped + w.garbled, 0u);
    EXPECT_FALSE(w.k.on);
    ecuio_sim_kline_wire_config bad;
    bad.address = 0x80;
    EXPECT_FALSE(ecuio_sim_kline_wire_arm(w, bad, {}));
    ecuio_sim_kline_wire_config no_length;
    no_length.kb1 = 0x8C;
    EXPECT_FALSE(ecuio_sim_kline_wire_arm(w, no_length, {}))
        << "key bytes with no length form";
    ecuio_sim_kline_wire_config no_header;
    no_header.kb1 = 0x83;
    EXPECT_FALSE(ecuio_sim_kline_wire_arm(w, no_header, {}))
        << "key bytes with no header form";
    EXPECT_FALSE(w.k.on);
}

Bytes pdu_of(const Bytes& frame)
{
    if (frame.empty()) {
        return {};
    }
    const size_t header = (frame[0] & ECUIO_SIM_KLINE_IN_FORMAT_MAX) != 0 ? 3 : 4;
    if (frame.size() <= header + 1) {
        return {};
    }
    return Bytes(frame.begin() + static_cast<long>(header), frame.end() - 1);
}

TEST(SimKlineWireTest, AWholeUploadFitsItsBlocksToTheLargestFrameTheKeyBytesAllow)
{
    const struct {
        const char* name;
        uint8_t kb1;
        uint8_t block;
        bool counts_sid;
        uint8_t stated;
    } rows[] = {
        {"only the length in the format byte", 0x8D, ECUIO_SIM_KLINE_BLOCK,
         false, 62},
        {"the same, counting the SID", 0x8D, ECUIO_SIM_KLINE_BLOCK, true, 63},
        {"a length byte, the largest block", ECUIO_SIM_KLINE_KB1, 0xFF, false,
         254},
        {"the same, counting the SID", ECUIO_SIM_KLINE_KB1, 0xFF, true, 255},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.name);
        ecuio_sim_kline_config module;
        module.block = row.block;
        module.block_counts_sid = row.counts_sid;
        ecuio_sim_kline_wire_config wire;
        wire.kb1 = row.kb1;
        Line l(module, wire);
        l.wake();
        l.unlock_development();
        const uint32_t all = ECUIO_SIM_MEMORY_CODE_BYTES;
        ASSERT_EQ(l.ask({0x35, 0x08, 0x00, 0x00, 0x00,
                         static_cast<uint8_t>(all >> 16),
                         static_cast<uint8_t>(all >> 8),
                         static_cast<uint8_t>(all)}),
                  reply_of({0x75, row.stated}));
        Bytes got;
        for (uint32_t i = 0; i < all && got.size() < all; ++i) {
            const Bytes pdu = pdu_of(l.ask({0x36}));
            if (pdu.size() < 2 || pdu[0] != 0x76) {
                ADD_FAILURE() << "block " << i << " came back without data";
                break;
            }
            got.insert(got.end(), pdu.begin() + 1, pdu.end());
        }
        EXPECT_EQ(got, l.w.k.code);
        EXPECT_EQ(l.ask({0x37}), reply_of({0x77}));
        EXPECT_EQ(l.ask(kStatus), reply_of(kStatusUp)) << "the status bit clear";
    }
}

TEST(SimKlineWireTest, AnAbandonedInitsUnsentBytesDoNotHoldOffAFastInit)
{
    const int64_t byte = (10000000 + kInit / 2) / kInit;
    const int64_t sync_start = ECUIO_SIM_KLINE_SLOW_BYTE_US + ECUIO_SIM_KLINE_W1_US;
    for (const int64_t early : {int64_t{1}, int64_t{0}}) {
        SCOPED_TRACE(early);
        Line l;
        ecuio_sim_kline_wire_slow(l.w, l.now, kAddress);
        l.now = sync_start - ECUIO_SIM_KLINE_W1_US / 2;
        l.send({0x00});
        l.now += byte;
        ASSERT_EQ(l.read(), Bytes{0x00}) << "the init gave up before its sync";
        l.now += ECUIO_SIM_KLINE_IDLE_US - early;
        ecuio_sim_kline_wire_low(l.w, l.now, ECUIO_SIM_KLINE_LOW_US);
        l.now += ECUIO_SIM_KLINE_WAKE_US;
        EXPECT_EQ(l.ask(kStart), early != 0 ? Bytes{} : reply_of(kStarted))
            << "the idle runs from the tester's byte, not the unsent key bytes";
        EXPECT_EQ(l.w.inits, early != 0 ? 0u : 1u);
    }
}

TEST(SimKlineWireTest, TimingFromItsAnswerOnSetsP2P3minAndP3max)
{
    Line l;
    l.wake();
    const int64_t byte = (10000000 + kInit / 2) / kInit;
    const Bytes set = physical({0x83, 0x03, 0x64, 0x04, 0x14, 0x04, 0x00});
    const Bytes set_on = reply_of({0xC3, 0x03});
    l.send(set);
    const int64_t end = l.now + static_cast<int64_t>(set.size()) * byte;
    l.now = end + ECUIO_SIM_KLINE_P2_US + byte;
    EXPECT_EQ(l.read(), cat(set, {set_on[0]})) << "its own answer at the old P2";
    l.now += kWait;
    ASSERT_EQ(l.read(), Bytes(set_on.begin() + 1, set_on.end()));
    EXPECT_EQ(l.w.p2_us, 50000);
    EXPECT_EQ(l.w.p3min_us, 10000);
    EXPECT_EQ(l.w.p3max_us, 1000000);

    const Bytes status = physical(kStatus);
    l.now = l.w.talk_us + 10000;
    l.send(status);
    const int64_t asked = l.now + static_cast<int64_t>(status.size()) * byte;
    l.now = asked + 50000 + byte - 1;
    EXPECT_EQ(l.read(), status) << "heard 10 ms after the answer, as P3min says";
    l.now += 1;
    EXPECT_EQ(l.read(), Bytes{reply_of(kStatusUp)[0]}) << "answered at P2min";
    l.now += kWait;
    l.read();
    l.now = l.w.p3_us + 1000000;
    EXPECT_TRUE(l.ask(kStatus).empty()) << "P3max of 1 s ended the link";
    l.wake();
    EXPECT_EQ(l.w.p3min_us, ECUIO_SIM_KLINE_P3MIN_US);
    EXPECT_EQ(l.w.p3max_us, ECUIO_SIM_KLINE_P3MAX_US);
    EXPECT_EQ(l.w.p2_us, ECUIO_SIM_KLINE_P2_US);
}

TEST(SimKlineWireTest, ARateByteOnTheWayDownSwitchesAfterItsAnswer)
{
    Line l;
    l.wake();
    ASSERT_EQ(l.ask({0x10, 0x85, 0x05}), reply_of({0x50, 0x85}));
    l.rate(115200);
    EXPECT_EQ(l.ask({0x10, 0x81, 0x02}), reply_of({0x50, 0x81}))
        << "the answer at the old rate";
    EXPECT_TRUE(l.ask(kAlive).empty());
    l.rate(19200);
    EXPECT_EQ(l.ask(kAlive), reply_of(kAliveOn));
}

TEST(SimKlineWireTest, WithNoInitTheModuleListensAtOnceInItsStatedHeaderForm)
{
    ecuio_sim_kline_wire_config wire;
    wire.no_init = true;
    wire.kb1 = 0x8D;
    Line l({}, wire);
    const Bytes no_start = reply_of({0x7F, 0x81, ECUIO_SIM_NRC_NOT_SUPPORTED});
    EXPECT_EQ(l.ask(kStatus), reply_of(kStatusUp)) << "no init first";
    EXPECT_EQ(l.ask(kStart), no_start);
    EXPECT_TRUE(
        l.exchange(summed(cat({0x80, kAddress, kTester, 0x02}, kStatus))).empty())
        << "no length byte in its stated form";
    l.unlock_development();
    l.now = l.w.p3_us + ECUIO_SIM_KLINE_P3MAX_US;
    EXPECT_EQ(l.ask({0x23, 0x08, 0x00, 0x00, 0x04}),
              reply_of({0x7F, 0x23, ECUIO_SIM_KLINE_NRC_MODE}))
        << "P3max ended the session and not the listening";
    l.now += ECUIO_SIM_KLINE_IDLE_US;
    ecuio_sim_kline_wire_low(l.w, l.now, ECUIO_SIM_KLINE_LOW_US);
    l.now += ECUIO_SIM_KLINE_WAKE_US;
    EXPECT_EQ(l.ask(kStart), no_start) << "a fast init is no init to it";
    ecuio_sim_kline_wire_slow(l.w, l.now, kAddress);
    l.now += 3000000;
    EXPECT_TRUE(l.read().empty()) << "nor a 5-baud one";
    EXPECT_EQ(l.w.inits, 0u);
    EXPECT_EQ(l.ask(kStatus), reply_of(kStatusUp));
}
}
