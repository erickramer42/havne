
#include "test_obd2_support.h"

namespace {
ecuio_channel_support_t first_vehicle()
{
    ecuio_channel_support_t car{};
    car.flags = ECUIO_SUPPORT_PROBED;
    car.rx_id = 0x7E8;
    car.generation = 1;
    car.ranges = 0x7;
    const uint8_t bitmaps[12] = {0xFE, 0x7F, 0xA8, 0x13, 0xA0, 0x17,
                                 0xF0, 0x11, 0xFE, 0xD0, 0x8C, 0x81};
    memcpy(car.pid_bitmap, bitmaps, sizeof(bitmaps));
    return car;
}

std::vector<uint16_t> unsupported(const ecuio_channel_support_t* reports,
                                  uint32_t n)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    std::vector<uint16_t> ids(set->count);
    const uint32_t count = ecuio_unsupported_signals(
        *set, reports, n, ids.data(), static_cast<uint32_t>(ids.size()));
    EXPECT_LE(count, ids.size());
    ids.resize(count);
    return ids;
}
} // namespace

TEST(PidSupportTest, TheBitmapsMarkTheirClearPidsUnsupported)
{
    {
        SCOPED_TRACE("the bitmaps mark their clear pids unsupported");
        const ecuio_channel_support_t car = first_vehicle();
        const uint8_t* bitmaps = car.pid_bitmap;
        const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
        std::vector<uint16_t> expected;
        int pastTheRanges = 0;
        for (uint32_t i = 0; i < set->count; ++i) {
            const unsigned pid =
                (set->defs[i].flags & ECUIO_DEF_FLAG_COMPUTED) != 0
                    ? 0x100u
                    : set->defs[i].mux_key & 0xFFu;
            if (pid <= 0x60 &&
                (bitmaps[(pid - 1) / 8] & (0x80u >> ((pid - 1) % 8))) == 0) {
                expected.push_back(set->defs[i].id);
            }
            pastTheRanges += pid > 0x60 ? 1 : 0;
        }
        ASSERT_GT(expected.size(), 1u);
        ASSERT_GT(pastTheRanges, 0);
        EXPECT_EQ(unsupported(&car, 1), expected);

        EXPECT_TRUE(ecuio_pid_marked_unsupported(car, 0x5C));
        EXPECT_FALSE(ecuio_pid_marked_unsupported(car, 0x0C));
        EXPECT_FALSE(ecuio_pid_marked_unsupported(car, 0x61))
            << "a range never answered";
        EXPECT_FALSE(ecuio_pid_marked_unsupported(car, 0x00));

        ecuio_channel_support_t rescan = car;
        rescan.generation = 2;
        rescan.pid_bitmap[(0x5C - 1) / 8] |= 0x80u >> ((0x5C - 1) % 8);
        const std::vector<uint16_t> after = unsupported(&rescan, 1);
        EXPECT_EQ(after.size(), expected.size() - 1);
        for (uint16_t id : after) {
            EXPECT_NE(id, ECUIO_OBD2_PID_SIG_ID(0x5C, 0));
        }
    }
    {
        SCOPED_TRACE("a chain ended early marks every later pid unsupported");
        ecuio_channel_support_t car = first_vehicle();
        car.flags = ECUIO_SUPPORT_PROBED | ECUIO_SUPPORT_COMPLETE;
        car.pid_bitmap[(0x60 - 1) / 8] &= ~(0x80u >> ((0x60 - 1) % 8));
        const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
        std::vector<uint16_t> expected;
        int pastTheChain = 0;
        for (uint32_t i = 0; i < set->count; ++i) {
            if ((set->defs[i].flags & ECUIO_DEF_FLAG_COMPUTED) != 0) {
                continue;
            }
            const unsigned pid = set->defs[i].mux_key & 0xFFu;
            if (pid > 0x60 || (car.pid_bitmap[(pid - 1) / 8] &
                               (0x80u >> ((pid - 1) % 8))) == 0) {
                expected.push_back(set->defs[i].id);
            }
            pastTheChain += pid > 0x60 ? 1 : 0;
        }
        ASSERT_GT(pastTheChain, 5);
        EXPECT_EQ(unsupported(&car, 1), expected);
        EXPECT_TRUE(ecuio_pid_marked_unsupported(car, 0x61));
        EXPECT_TRUE(ecuio_pid_marked_unsupported(car, 0xFF));
        EXPECT_TRUE(ecuio_pid_marked_unsupported(car, 0x5C))
            << "clear in 40's answered bitmap";
        EXPECT_FALSE(ecuio_pid_marked_unsupported(car, 0x0C))
            << "set in 00's answered bitmap";
        EXPECT_FALSE(ecuio_pid_marked_unsupported(car, 0x00));

        ecuio_channel_support_t linked = car;
        linked.pid_bitmap[(0x60 - 1) / 8] |= 0x80u >> ((0x60 - 1) % 8);
        EXPECT_FALSE(ecuio_pid_marked_unsupported(linked, 0x61));
        ecuio_channel_support_t gap = car;
        gap.ranges = 0x5;
        EXPECT_FALSE(ecuio_pid_marked_unsupported(gap, 0x21))
            << "00's link to 20 is set";
    }
    {
        SCOPED_TRACE("an unfinished walk judges no range it didnt answer");
        ecuio_channel_support_t car = first_vehicle();
        ASSERT_EQ(car.flags & ECUIO_SUPPORT_COMPLETE, 0u);
        car.pid_bitmap[(0x60 - 1) / 8] &= ~(0x80u >> ((0x60 - 1) % 8));
        EXPECT_FALSE(ecuio_pid_marked_unsupported(car, 0x61));
        for (uint16_t id : unsupported(&car, 1)) {
            const ecuio_signal_def_t* d = find_def(ecuio_obd2_signal_set(), id);
            ASSERT_NE(d, nullptr);
            EXPECT_LE(d->mux_key & 0xFFu, 0x60u) << id;
        }
    }
}

namespace {
ecuio_signal_def_t pid_def(uint16_t id, uint8_t pid, uint32_t rx = 0x7E8)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.message_id = rx;
    d.mux_length = 2;
    d.mux_key = 0x4100u | pid;
    return d;
}

ecuio_signal_def_t computed_over(uint16_t id, uint16_t program)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.flags = ECUIO_DEF_FLAG_COMPUTED;
    d.table_first = program;
    return d;
}

ecuio_computed_t program_of(std::initializer_list<uint16_t> inputs)
{
    ecuio_computed_t p{};
    for (uint16_t id : inputs) {
        p.input_ids[p.input_count++] = id;
    }
    return p;
}

std::vector<uint16_t>
unsupported_of(const std::vector<ecuio_signal_def_t>& defs,
               const std::vector<ecuio_computed_t>& programs,
               const std::vector<ecuio_channel_support_t>& reports)
{
    ecuio_signal_set_t set{};
    set.defs = defs.data();
    set.count = static_cast<uint32_t>(defs.size());
    set.computed = programs.data();
    set.computed_count = static_cast<uint32_t>(programs.size());
    std::vector<uint16_t> ids(defs.size());
    const uint32_t count = ecuio_unsupported_signals(
        set, reports.data(), static_cast<uint32_t>(reports.size()), ids.data(),
        static_cast<uint32_t>(ids.size()));
    EXPECT_LE(count, ids.size());
    ids.resize(count);
    return ids;
}

std::vector<uint16_t>
unsupported_of(const std::vector<ecuio_signal_def_t>& defs,
               const std::vector<ecuio_computed_t>& programs,
               const ecuio_channel_support_t& report)
{
    return unsupported_of(defs, programs,
                          std::vector<ecuio_channel_support_t>{report});
}
} // namespace

TEST(PidSupportTest, AComputedSignalFollowsItsInputs)
{
    const ecuio_channel_support_t car = first_vehicle();
    ASSERT_TRUE(ecuio_pid_marked_unsupported(car, 0x5C));
    ASSERT_FALSE(ecuio_pid_marked_unsupported(car, 0x0C));

    const std::vector<uint16_t> with = unsupported(&car, 1);
    EXPECT_EQ(std::count(with.begin(), with.end(), ECUIO_OBD2_SIG_BOOST_ID), 0);
    ecuio_channel_support_t no_baro = car;
    no_baro.pid_bitmap[(0x33 - 1) / 8] &=
        static_cast<uint8_t>(~(0x80u >> ((0x33 - 1) % 8)));
    const std::vector<uint16_t> without = unsupported(&no_baro, 1);
    EXPECT_EQ(without.size(), with.size() + 2) << "baro and Boost";
    ASSERT_FALSE(without.empty());
    EXPECT_EQ(without.back(), ECUIO_OBD2_SIG_BOOST_ID) << "the set's last def";

    const std::vector<ecuio_signal_def_t> defs = {
        computed_over(22, 2), pid_def(10, 0x0C),    pid_def(11, 0x5C),
        computed_over(20, 0), computed_over(21, 1), computed_over(23, 3)};
    const std::vector<ecuio_computed_t> programs = {
        program_of({10}), program_of({10, 11}), program_of({21}),
        program_of({22})};
    EXPECT_EQ(unsupported_of(defs, programs, car),
              (std::vector<uint16_t>{22, 11, 21, 23}));

    ecuio_channel_support_t nothing = car;
    nothing.generation = 0;
    EXPECT_TRUE(unsupported_of(defs, programs, nothing).empty());
    ecuio_channel_support_t other = car;
    other.rx_id = 0x7E9;
    EXPECT_TRUE(unsupported_of(defs, programs, other).empty());
    const std::vector<ecuio_signal_def_t> past = {pid_def(11, 0x61),
                                                  computed_over(20, 0)};
    EXPECT_TRUE(unsupported_of(past, {program_of({11})}, car).empty())
        << "a range never answered";

    const std::vector<ecuio_signal_def_t> two = {
        pid_def(30, 0x5C), pid_def(31, 0x0C), pid_def(32, 0x5C, 0x7E9),
        computed_over(40, 0), computed_over(41, 1)};
    const std::vector<ecuio_computed_t> across = {program_of({30, 32}),
                                                  program_of({31, 32})};
    ecuio_channel_support_t second = car;
    second.rx_id = 0x7E9;
    second.generation = 0;
    EXPECT_EQ(unsupported_of(two, across, {car, second}),
              (std::vector<uint16_t>{30, 40}));
    EXPECT_EQ(unsupported_of(two, across, {second, car}),
              (std::vector<uint16_t>{30, 40}))
        << "whichever report comes first";
    EXPECT_EQ(unsupported_of(two, across, car), (std::vector<uint16_t>{30, 40}))
        << "no report for the second ECU";
    second.generation = 1;
    EXPECT_EQ(unsupported_of(two, across, {car, second}),
              (std::vector<uint16_t>{30, 32, 40, 41}));

    const std::vector<ecuio_signal_def_t> loose = {
        pid_def(11, 0x5C), computed_over(20, 5), computed_over(21, 0),
        computed_over(22, 1), computed_over(23, 2)};
    EXPECT_EQ(
        unsupported_of(
            loose, {program_of({99}), program_of({23}), program_of({22})}, car),
        (std::vector<uint16_t>{11}));
    EXPECT_EQ(unsupported_of(
                  loose,
                  {program_of({99}), program_of({23, 11}), program_of({22})},
                  car),
              (std::vector<uint16_t>{11, 22, 23}));
    ecuio_signal_set_t bare{};
    bare.defs = loose.data();
    bare.count = static_cast<uint32_t>(loose.size());
    uint16_t ids[8] = {};
    EXPECT_EQ(ecuio_unsupported_signals(bare, &car, 1, ids, 8), 1u);
    EXPECT_EQ(ids[0], 11);
}


TEST(RefusedSignalsTest, ARefusalNamesTheSignalsOfItsReplyAndCountsThosePastTheList)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    uint16_t rpm = 0;
    for (uint32_t i = 0; i < set->count; ++i) {
        if (set->defs[i].mux_key == 0x410Cu && set->defs[i].mux_length == 2) {
            rpm = set->defs[i].id;
        }
    }
    ASSERT_NE(rpm, 0u);
    ecuio_channel_support_t car = first_vehicle();
    car.dropped = 1;
    car.dropped_list[0] = {{0x01, 0x0C, 0}, 2, ECUIO_DROP_ACCESS, 0x33, {}};
    uint32_t count = 7;
    ASSERT_EQ(ecuio_refused_signals(set, &car, 1, nullptr, 0, &count), ECUIO_OK);
    EXPECT_EQ(count, 1u);
    ecuio_refused_signal_t r{};
    ASSERT_EQ(ecuio_refused_signals(set, &car, 1, &r, 1, &count), ECUIO_OK);
    EXPECT_EQ(r.id, rpm);
    EXPECT_EQ(r.request[1], 0x0Cu);
    EXPECT_EQ(r.nrc, 0x33u);
    EXPECT_STREQ(ecuio_nrc_name(r.nrc), "securityAccessDenied");
    EXPECT_STREQ(ecuio_nrc_name(0x01), "");
    EXPECT_EQ(ecuio_refused_signals(set, &car, 1, nullptr, 1, &count),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_refused_signals(set, nullptr, 1, nullptr, 0, &count),
              ECUIO_ERR_NULL_ARGUMENT);

    car.dropped_list[0].reason = ECUIO_DROP_BITMAP;
    ASSERT_EQ(ecuio_refused_signals(set, &car, 1, nullptr, 0, &count), ECUIO_OK);
    EXPECT_EQ(count, 0u) << "a bitmap drop is unsupported, not refused";
    car.generation = 0;
    car.dropped_list[0].reason = ECUIO_DROP_ACCESS;
    ASSERT_EQ(ecuio_refused_signals(set, &car, 1, nullptr, 0, &count), ECUIO_OK);
    EXPECT_EQ(count, 0u) << "a report that learned nothing";

    car = first_vehicle();
    for (auto& d : car.dropped_list) {
        d = {{0x22, 0xF1, 0x90}, 3, ECUIO_DROP_NOT_SUPPORTED, 0x31, {}};
    }
    const auto left_out = [&] {
        bool seen[256] = {};
        uint32_t n = 0;
        for (uint32_t i = 0; i < set->count; ++i) {
            const ecuio_signal_def_t& d = set->defs[i];
            const uint8_t pid = static_cast<uint8_t>(d.mux_key & 0xFFu);
            if (ecuio_service01_keyed(d) && !seen[pid] &&
                ecuio_pid_marked_unsupported(car, pid)) {
                seen[pid] = true;
                ++n;
            }
        }
        return n;
    };
    const uint32_t answered = left_out();
    ASSERT_GT(answered, 0u);
    ecuio_refused_more_t more{};
    for (const bool chain_ended : {false, true}) {
        SCOPED_TRACE(chain_ended ? "the chain ended" : "every range answered");
        if (chain_ended) {
            car.flags |= ECUIO_SUPPORT_COMPLETE;
            car.pid_bitmap[11] = static_cast<uint8_t>(car.pid_bitmap[11] & ~0x01u);
            ASSERT_GT(left_out(), answered) << "core drops the PIDs past the chain";
        }
        car.dropped = ECUIO_SUPPORT_MAX_DROPPED + left_out() + 4;
        ASSERT_EQ(ecuio_refused_unlisted(set, &car, 1, &more, 1, &count), ECUIO_OK);
        ASSERT_EQ(count, 1u);
        EXPECT_EQ(more.rx_id, 0x7E8u);
        EXPECT_EQ(more.count, 4u);
    }
    car.dropped -= 4;
    ASSERT_EQ(ecuio_refused_unlisted(set, &car, 1, nullptr, 0, &count), ECUIO_OK);
    EXPECT_EQ(count, 0u) << "every drop past the list is a bitmap's";
    EXPECT_EQ(ecuio_refused_unlisted(set, nullptr, 1, nullptr, 0, &count),
              ECUIO_ERR_NULL_ARGUMENT);
    car.dropped_list[ECUIO_SUPPORT_MAX_DROPPED - 1].reason = ECUIO_DROP_BITMAP;
    ASSERT_EQ(ecuio_refused_unlisted(set, &car, 1, nullptr, 0, &count), ECUIO_OK);
    EXPECT_EQ(count, 0u) << "a list ending in a bitmap drop names every refusal";
}

TEST(PidSupportTest, OnlyAPidsOwnFieldFollowsItsSupportBit)
{
    const auto def = [](uint32_t pid, uint8_t bit_offset, uint8_t bit_length,
                        uint16_t start = 3) {
        ecuio_signal_def_t d{};
        d.mux_length = 2;
        d.mux_key = 0x4100u | pid;
        d.start_byte = start;
        d.bit_offset = bit_offset;
        d.bit_length = bit_length;
        return d;
    };
    const uint8_t none[] = {0x41, 0x65, 0x00, 0xFF};
    const auto gated = [&](const ecuio_signal_def_t& d) {
        return ecuio_service01_bit_unsupported(d, none, sizeof none);
    };
    for (const uint8_t bit : {0, 1, 2, 3}) {
        SCOPED_TRACE(int{bit});
        EXPECT_TRUE(gated(def(0x65, bit, 1)));
        EXPECT_FALSE(gated(def(0x65, bit, 2)));
        EXPECT_FALSE(gated(def(0x65, bit, 4)));
        uint8_t set[] = {0x41, 0x65, 0x00, 0xFF};
        set[2] = static_cast<uint8_t>(1u << bit);
        EXPECT_FALSE(
            ecuio_service01_bit_unsupported(def(0x65, bit, 1), set, sizeof set));
        EXPECT_TRUE(
            ecuio_service01_bit_unsupported(def(0x65, 4, 4), set, sizeof set));
    }
    EXPECT_TRUE(gated(def(0x65, 4, 4)));
    const uint8_t gear[] = {0x41, 0x65, 0x10, 0x5F};
    EXPECT_FALSE(
        ecuio_service01_bit_unsupported(def(0x65, 4, 4), gear, sizeof gear));
    EXPECT_FALSE(gated(def(0x65, 0, 8))) << "the whole byte";
    EXPECT_FALSE(gated(def(0x65, 4, 1)));
    EXPECT_FALSE(gated(def(0x65, 4, 3)));
    for (const uint8_t bit : {5, 6, 7}) {
        EXPECT_FALSE(gated(def(0x65, bit, 1))) << int{bit};
    }
    EXPECT_FALSE(gated(def(0x65, 0, 1, 2))) << "Data A";

    EXPECT_TRUE(gated(def(0xA9, 0, 1)));
    const uint8_t sw[] = {0x41, 0xA9, 0x01, 0x01, 0x00, 0x00};
    EXPECT_FALSE(
        ecuio_service01_bit_unsupported(def(0xA9, 0, 1), sw, sizeof sw));
    EXPECT_FALSE(gated(def(0xA9, 0, 8))) << "the whole byte";
    EXPECT_FALSE(gated(def(0xA9, 0, 2)));
    EXPECT_FALSE(gated(def(0xA9, 1, 1)));
    EXPECT_FALSE(gated(def(0xA9, 4, 4))) << "65's shape, not A9's";
    EXPECT_FALSE(gated(def(0x64, 0, 1)));
    EXPECT_FALSE(ecuio_service01_bit_unsupported(def(0x65, 0, 1), none, 2));
}
