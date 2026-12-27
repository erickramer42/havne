
#include "test_socketcan_support.h"

TEST(SocketCanTest, FiltersTakeIdsAndMasksOfTheirWidth)
{
    socketcan_filter f[SOCKETCAN_MAX_FILTERS];
    const char* one = "0x7E8";
    ASSERT_EQ(socketcan_parse_filters(one, std::strlen(one), f), 1u);
    EXPECT_EQ(f[0].id, 0x7E8u);
    EXPECT_EQ(f[0].mask, 0x7FFu | SOCKETCAN_EFF_FLAG);

    const char* list = "2024,0x18DA00F1/0x1FFF00FF,0x700/0x700";
    ASSERT_EQ(socketcan_parse_filters(list, std::strlen(list), f), 3u);
    EXPECT_EQ(f[0].id, 2024u);
    EXPECT_EQ(f[1].id, 0x18DA00F1u | SOCKETCAN_EFF_FLAG);
    EXPECT_EQ(f[1].mask, 0x1FFF00FFu | SOCKETCAN_EFF_FLAG);
    EXPECT_EQ(f[2].mask, 0x700u | SOCKETCAN_EFF_FLAG);

    for (const char* bad : {"", ",", "0x7E8,", ",0x7E8", "0x7E8,,0x7E0", "0x",
                            "7E8", "0x20000000", "0x7E8/0x800", "0x7E8/",
                            "1,2,3,4,5,6,7,8,9", "0x7E8;0x7E0"}) {
        EXPECT_EQ(socketcan_parse_filters(bad, std::strlen(bad), f), 0u) << bad;
    }
    const char* eight = "1,2,3,4,5,6,7,8";
    EXPECT_EQ(socketcan_parse_filters(eight, std::strlen(eight), f), 8u);
    for (const char* ok :
         {"can0", "vcan0", "can-usb.1", "slcan_7", "abcdefghijklmno"}) {
        EXPECT_TRUE(socketcan_name_ok(ok, std::strlen(ok))) << ok;
    }
    for (const char* bad :
         {"", "abcdefghijklmnop", "can 0", "can0/", "can0?", "/dev/can0"}) {
        EXPECT_FALSE(socketcan_name_ok(bad, std::strlen(bad))) << bad;
    }
}

namespace {
LinkSpec with(LinkSpec s, void (*change)(LinkSpec&))
{
    change(s);
    return s;
}

LinkSpec vcan()
{
    LinkSpec v;
    v.name = "vcan0";
    v.kind = "vcan";
    v.bitrate = v.ctrlmode = v.state = v.restart = false;
    return v;
}

const auto kDown = [](LinkSpec& s) { s.up = false; };
const auto kEthernet = [](LinkSpec& s) { s.kind = nullptr; };
const auto kNoModes = [](LinkSpec& s) { s.ctrlmode = false; };
const auto kNormal = [](LinkSpec& s) { s.modes = 0; };
const auto kListening = [](LinkSpec& s) {
    s.modes = SOCKETCAN_CTRLMODE_LISTENONLY;
};
}

TEST(SocketCanTest, OnlyAListenOnlyControllerOrVcanMayBeListenedTo)
{
    using V = socketcan_verdict;
    const LinkSpec can;
    const LinkSpec deaf = with(sender(), [](LinkSpec& s) {
        s.ext = true;
        s.supported = SOCKETCAN_CTRLMODE_ONE_SHOT;
    });
    const struct {
        const char* what;
        LinkSpec link;
        uint32_t baud;
        V want;
    } rows[] = {
        {"listen-only", can, 0, V::ok},
        {"its rate", can, 500000, V::ok},
        {"another rate", can, 250000, V::wrong_rate},
        {"normal mode", with(can, kNormal), 0, V::not_listen_only},
        {"no mode reported", with(can, kNoModes), 0, V::not_listen_only},
        {"down", with(can, kDown), 0, V::down},
        {"ethernet", with(can, kEthernet), 0, V::not_can},
        {"bond", with(can, [](LinkSpec& s) { s.kind = "bond"; }), 0,
         V::not_can},
        {"vcan has no rate to check", vcan(), 500000, V::ok},
        {"vcan down", with(vcan(), kDown), 0, V::down},
        {"a sender", sender(), 500000, V::not_listen_only},
        {"one-shot unoffered", with(usb2can(), kListening), 500000, V::ok},
        {"listen-only unoffered", deaf, 0, V::listen_only_unoffered},
        {"unoffered, down", with(deaf, kDown), 0, V::listen_only_unoffered},
    };
    for (const auto& r : rows) {
        EXPECT_EQ(socketcan_judge(parsed(r.link), r.baud), r.want) << r.what;
    }
}

TEST(SocketCanTest, OnlyAControllerThatCanStopAtOnceMaySend)
{
    using V = socketcan_send_verdict;
    const LinkSpec ok = sender();
    const socketcan_link l = parsed(ok);
    EXPECT_TRUE(l.has_state);
    EXPECT_EQ(l.state, SOCKETCAN_STATE_ERROR_ACTIVE);
    EXPECT_TRUE(l.has_restart_ms);
    EXPECT_EQ(l.restart_ms, 0u);
    EXPECT_TRUE(l.one_shot());

    const LinkSpec offered = with(ok, [](LinkSpec& s) {
        s.ext = true;
        s.supported =
            SOCKETCAN_CTRLMODE_ONE_SHOT | SOCKETCAN_CTRLMODE_LISTENONLY;
    });
    const auto restarts = [](LinkSpec& s) { s.restart_ms = 100; };
    const struct {
        const char* what;
        LinkSpec link;
        uint32_t baud;
        V want;
    } rows[] = {
        {"one-shot at its rate", ok, 500000, V::ok},
        {"listen-only", with(ok, kListening), 500000, V::listen_only},
        {"no mode reported", with(ok, kNoModes), 500000, V::listen_only},
        {"no rate", ok, 0, V::no_rate},
        {"another rate", ok, 250000, V::wrong_rate},
        {"restarts itself", with(ok, restarts), 500000, V::restarts_itself},
        {"no restart-ms reported",
         with(ok, [](LinkSpec& s) { s.restart = false; }), 500000,
         V::restarts_itself},
        {"one-shot off", with(ok, kNormal), 500000, V::no_one_shot},
        {"no state reported", with(ok, [](LinkSpec& s) { s.state = false; }),
         500000, V::not_error_active},
        {"down", with(ok, kDown), 500000, V::down},
        {"ethernet", with(ok, kEthernet), 500000, V::not_can},
        {"vcan", vcan(), 0, V::ok},
        {"vcan has no rate", vcan(), 250000, V::ok},
        {"vcan down", with(vcan(), kDown), 0, V::down},
        {"one-shot offered and on", offered, 500000, V::ok},
        {"one-shot offered, not on", with(offered, kNormal), 500000,
         V::no_one_shot},
        {"one-shot unoffered", usb2can(), 500000, V::one_shot_unoffered},
        {"unoffered, before down", with(usb2can(), kDown), 500000,
         V::one_shot_unoffered},
        {"unoffered, before listen-only and the rate",
         with(usb2can(), kListening), 250000, V::one_shot_unoffered},
        {"unoffered, before the restart", with(usb2can(), restarts), 0,
         V::one_shot_unoffered},
    };
    for (const auto& r : rows) {
        EXPECT_EQ(socketcan_judge_sender(parsed(r.link), r.baud), r.want)
            << r.what;
    }
    LinkSpec s = ok;
    for (uint32_t state : {1u, 2u, 3u, 4u}) {
        s.can_state = state;
        EXPECT_EQ(socketcan_judge_sender(parsed(s), 500000),
                  V::not_error_active)
            << state;
    }
}

TEST(SocketCanTest, TheModesADriverOffersAreRead)
{
    const socketcan_link known = parsed(usb2can());
    EXPECT_TRUE(known.has_supported);
    EXPECT_EQ(known.supported, usb2can().supported);
    EXPECT_TRUE(known.lacks(SOCKETCAN_CTRLMODE_ONE_SHOT));
    EXPECT_FALSE(known.lacks(SOCKETCAN_CTRLMODE_LISTENONLY));

    const socketcan_link older = parsed(sender());
    EXPECT_FALSE(older.has_supported);
    EXPECT_FALSE(older.lacks(SOCKETCAN_CTRLMODE_ONE_SHOT));
    EXPECT_FALSE(older.lacks(SOCKETCAN_CTRLMODE_LISTENONLY));

    LinkSpec v;
    v.kind = "vcan";
    v.ext = true;
    EXPECT_FALSE(parsed(v).lacks(SOCKETCAN_CTRLMODE_ONE_SHOT));

    LinkSpec cut = usb2can();
    cut.supported = 0;
    auto m = link_msg(cut);
    m.resize(m.size() - 2);
    socketcan_link l;
    EXPECT_FALSE(socketcan_parse_link(m.data(), m.size(), &l));
    {
        auto m2 = link_msg(LinkSpec{});
        socketcan_link l2;
        EXPECT_FALSE(socketcan_parse_link(m2.data(), 15, &l2));
        const uint16_t too_long = 0x7FFF;
        std::memcpy(m2.data() + SOCKETCAN_IFINFOMSG_LEN, &too_long, 2);
        EXPECT_FALSE(socketcan_parse_link(m2.data(), m2.size(), &l2));
    }
}

TEST(SocketCanTest, ARefusalNamesOnlyTheModesTheDriverOffers)
{
    char why[512];
    const auto send_text = [&](const LinkSpec& s, uint32_t baud) {
        const socketcan_link l = parsed(s);
        socketcan_send_refusal(l, socketcan_judge_sender(l, baud), baud, why,
                               sizeof why);
        return std::string(why);
    };
    const auto listen_text = [&](const LinkSpec& s, uint32_t baud) {
        const socketcan_link l = parsed(s);
        socketcan_refusal(l, socketcan_judge(l, baud), baud, why, sizeof why);
        return std::string(why);
    };

    LinkSpec s = usb2can();
    EXPECT_EQ(send_text(s, 500000),
              "can0's driver offers no one-shot mode, so a frame that fails "
              "would be sent again by the controller: this profile sends "
              "requests, so nothing was sent; through can0, use a profile "
              "that only listens, with can0 up listen-only");
    s.supported = 0x10u;
    EXPECT_EQ(send_text(s, 500000),
              "can0's driver offers no one-shot mode, so a frame that fails "
              "would be sent again by the controller: this profile sends "
              "requests, so nothing was sent");

    LinkSpec offered = sender();
    offered.modes = 0;
    offered.ext = true;
    offered.supported = SOCKETCAN_CTRLMODE_ONE_SHOT;
    EXPECT_EQ(send_text(offered, 500000),
              "can0 isn't in one-shot mode, so a frame that fails would be "
              "sent again by the controller: sudo ip link set can0 down, then "
              "sudo ip link set can0 up type can bitrate 500000 restart-ms 0 "
              "one-shot on");
    offered.ext = false;
    EXPECT_EQ(send_text(offered, 500000),
              "can0 isn't in one-shot mode, so a frame that fails would be "
              "sent again by the controller: sudo ip link set can0 down, then "
              "sudo ip link set can0 up type can bitrate 500000 restart-ms 0 "
              "one-shot on (where its driver offers it)");

    LinkSpec listening;
    EXPECT_EQ(send_text(listening, 500000),
              "can0 is listen-only, and this profile sends requests: sudo ip "
              "link set can0 down, then sudo ip link set can0 up type can "
              "bitrate 500000 listen-only off restart-ms 0 one-shot on");

    LinkSpec deaf = sender();
    deaf.ext = true;
    deaf.supported = SOCKETCAN_CTRLMODE_ONE_SHOT;
    const std::string t = listen_text(deaf, 0);
    EXPECT_EQ(t, "can0's driver offers no listen-only mode, so a session "
                 "listening through it could transmit on the bus: listen "
                 "through an adapter whose driver offers one");
    LinkSpec normal;
    normal.modes = 0;
    EXPECT_NE(listen_text(normal, 0).find("listen-only on"), std::string::npos)
        << "nothing said: the command";
    EXPECT_EQ(listen_text(LinkSpec{}, 500000), "") << "ok says nothing";
    EXPECT_EQ(send_text(sender(), 500000), "");
}

TEST(SocketCanTest, StatesAndModesHaveIpLinksNames)
{
    const char* const states[] = {
        "",        "error-active", "error-warning", "error-passive",
        "bus-off", "stopped",      "sleeping"};
    for (uint32_t i = 0; i < 7; ++i) {
        EXPECT_STREQ(ecuio_can_state_name(i), states[i]) << i;
    }
    EXPECT_STREQ(ecuio_can_state_name(7), "");
    EXPECT_STREQ(ecuio_can_state_name(UINT32_MAX), "");
    const char* const modes[] = {
        "loopback",    "listen-only",    "triple-sampling",
        "one-shot",    "berr-reporting", "fd",
        "presume-ack", "fd-non-iso",     "cc-len8-dlc"};
    for (uint32_t bit = 0; bit < 9; ++bit) {
        EXPECT_STREQ(ecuio_can_mode_name(1u << bit), modes[bit]) << bit;
    }
    EXPECT_STREQ(ecuio_can_mode_name(0), "");
    EXPECT_STREQ(ecuio_can_mode_name(0x200), "") << "unnamed: TDC";
    EXPECT_STREQ(ecuio_can_mode_name(0x0A), "") << "two bits";
}

TEST(SocketCanTest, AProbeFrameFollowsOnlyAnEchoWithNoErrorFrame)
{
    EXPECT_TRUE(socketcan_probe_goes_on(true, false));
    EXPECT_FALSE(socketcan_probe_goes_on(false, false)) << "never echoed";
    EXPECT_FALSE(socketcan_probe_goes_on(true, true)) << "an error frame";
    EXPECT_FALSE(socketcan_probe_goes_on(false, true));
}

TEST(SocketCanTest, AnEchoThenAReplyOrQuietProvesTheRateAndAnErrorHalts)
{
    constexpr int64_t quiet = SOCKETCAN_PROOF_QUIET_US;
    LinkSpec c = sender();
    socketcan_proof p = socketcan_proof_for(parsed(c));
    EXPECT_FALSE(p.proven);
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::unechoed, 0),
              socketcan_proof_step::send_again);
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::echoed, 1000),
              socketcan_proof_step::confirming);
    EXPECT_FALSE(p.proven) << "an echo alone proves nothing yet";
    EXPECT_EQ(socketcan_proof_settle(p, 1000 + quiet, false),
              socketcan_proof_step::carry_on)
        << "still within the quiet time";
    EXPECT_EQ(socketcan_proof_settle(p, 1000 + quiet + 1, false),
              socketcan_proof_step::proven);
    EXPECT_TRUE(p.proven);
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::error, 2000000),
              socketcan_proof_step::carry_on)
        << "a proven rate: the link health's";
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::unechoed, 2000000),
              socketcan_proof_step::carry_on)
        << "a proven rate: a failed write";
    EXPECT_FALSE(p.halted);

    p = socketcan_proof_for(parsed(c));
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::echoed, 0),
              socketcan_proof_step::confirming);
    EXPECT_EQ(socketcan_proof_settle(p, 10, true),
              socketcan_proof_step::proven);

    p = socketcan_proof_for(parsed(c));
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::echoed, 0),
              socketcan_proof_step::confirming);
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::error, 1500),
              socketcan_proof_step::halt);
    EXPECT_TRUE(p.halted);
    EXPECT_EQ(socketcan_proof_settle(p, 1000000, true),
              socketcan_proof_step::carry_on)
        << "halted for the session";
    EXPECT_FALSE(p.proven);

    p = socketcan_proof_for(parsed(c));
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::error, 0),
              socketcan_proof_step::halt);
    EXPECT_TRUE(p.halted);
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::echoed, 10),
              socketcan_proof_step::carry_on)
        << "halted for the session";
    EXPECT_FALSE(p.proven);

    p = socketcan_proof_for(parsed(c));
    for (uint8_t i = 1; i < SOCKETCAN_PROOF_TRIES; ++i) {
        EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::unechoed, i),
                  socketcan_proof_step::send_again)
            << int(i);
    }
    EXPECT_EQ(socketcan_proof_on(p, socketcan_sent::unechoed, 9),
              socketcan_proof_step::halt);

    LinkSpec v;
    v.kind = "vcan";
    EXPECT_TRUE(socketcan_proof_for(parsed(v)).proven) << "vcan has no rate";
}

TEST(SocketCanTest, ARequestingSessionFiltersItsChannelsIds)
{
    const uint32_t rx[] = {0x7E8, 0x7E9, 0x18DAF110};
    const uint32_t tx[] = {0x7E0, 0x7E0, 0x18DA10F1};
    socketcan_filter f[6];
    ASSERT_EQ(socketcan_channel_filters(rx, tx, 3, UINT32_MAX, f), 5u)
        << "0x7E0 once";
    EXPECT_EQ(f[0].id, 0x7E8u);
    EXPECT_EQ(f[0].mask, SOCKETCAN_SFF_MASK | SOCKETCAN_EFF_FLAG);
    EXPECT_EQ(f[1].id, 0x7E0u);
    EXPECT_EQ(f[2].id, 0x7E9u);
    EXPECT_EQ(f[3].id, 0x18DAF110u | SOCKETCAN_EFF_FLAG);
    EXPECT_EQ(f[3].mask, SOCKETCAN_EFF_MASK | SOCKETCAN_EFF_FLAG);
    EXPECT_EQ(f[4].id, 0x18DA10F1u | SOCKETCAN_EFF_FLAG);
    ASSERT_EQ(socketcan_channel_filters(rx, tx, 3, 0x5u, f), 4u);
    EXPECT_EQ(f[0].id, 0x7E8u);
    EXPECT_EQ(f[1].id, 0x7E0u);
    EXPECT_EQ(f[2].id, 0x18DAF110u | SOCKETCAN_EFF_FLAG);
    EXPECT_EQ(f[3].id, 0x18DA10F1u | SOCKETCAN_EFF_FLAG);
    ASSERT_EQ(socketcan_channel_filters(rx, tx, 3, 0x2u, f), 2u);
    EXPECT_EQ(f[0].id, 0x7E9u);
    EXPECT_EQ(f[1].id, 0x7E0u) << "shared with a closed module, still heard";
    EXPECT_EQ(socketcan_channel_filters(rx, tx, 3, 0u, f), 0u);
}

TEST(SocketCanTest, DiscoveryListsControllersAndVcanOnly)
{
    ecuio_can_interface_t item;
    ASSERT_TRUE(socketcan_interface_from(parsed(LinkSpec{}), &item));
    EXPECT_STREQ(item.name, "can0");
    EXPECT_STREQ(item.kind, "can");
    EXPECT_EQ(item.flags, ECUIO_CAN_UP | ECUIO_CAN_LISTEN_ONLY);
    EXPECT_EQ(item.bitrate, 500000u);
    EXPECT_EQ(item.state, ECUIO_CAN_STATE_ERROR_ACTIVE);
    EXPECT_EQ(item.modes, ECUIO_CAN_MODE_LISTEN_ONLY);
    EXPECT_EQ(item.modes_supported, 0u) << "an older kernel says nothing";
    for (uint32_t r : item.reserved) {
        EXPECT_EQ(r, 0u);
    }

    LinkSpec usb = usb2can();
    usb.can_state = 3;
    ASSERT_TRUE(socketcan_interface_from(parsed(usb), &item));
    EXPECT_EQ(item.flags, ECUIO_CAN_UP | ECUIO_CAN_MODES_KNOWN);
    EXPECT_EQ(item.state, ECUIO_CAN_STATE_BUS_OFF);
    EXPECT_EQ(item.modes, 0u) << "normal mode";
    EXPECT_EQ(item.modes_supported, usb2can().supported);
    usb.state = false;
    ASSERT_TRUE(socketcan_interface_from(parsed(usb), &item));
    EXPECT_EQ(item.state, ECUIO_CAN_STATE_UNKNOWN) << "none reported";
    usb.state = true;
    usb.can_state = 6;
    ASSERT_TRUE(socketcan_interface_from(parsed(usb), &item));
    EXPECT_EQ(item.state, ECUIO_CAN_STATE_UNKNOWN) << "a state past the list";

    LinkSpec v;
    v.name = "vcan0";
    v.kind = "vcan";
    v.mtu = 72;
    v.up = false;
    v.bitrate = v.ctrlmode = false;
    v.ext = true;
    v.supported = SOCKETCAN_CTRLMODE_ONE_SHOT;
    ASSERT_TRUE(socketcan_interface_from(parsed(v), &item));
    EXPECT_EQ(item.flags, ECUIO_CAN_FD) << "a vcan has no modes to know";
    EXPECT_EQ(item.bitrate, 0u);
    EXPECT_EQ(item.state, ECUIO_CAN_STATE_UNKNOWN);
    EXPECT_EQ(item.modes | item.modes_supported, 0u);

    LinkSpec eth;
    eth.kind = nullptr;
    EXPECT_FALSE(socketcan_interface_from(parsed(eth), &item));
    {
        uint32_t count = 99;
        EXPECT_EQ(ecuio_can_interfaces(nullptr, 0, nullptr),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_can_interfaces(nullptr, 1, &count),
                  ECUIO_ERR_NULL_ARGUMENT);
        ASSERT_EQ(ecuio_can_interfaces(nullptr, 0, &count), ECUIO_OK);
    #if !ECUIO_HAVE_SOCKETCAN
        EXPECT_EQ(count, 0u);
    #endif
    }
}

