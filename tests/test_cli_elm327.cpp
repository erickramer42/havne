
#include "test_cli_support.h"

TEST(CliViewFramesTest, TheGivenProfileThenTheOwnFileThenTheRecordedOne)
{
    cli::RecordedSignals rec;
    rec.profile = "user.extras";
    rec.sha256 = std::string(64, 'a');
    cli::FramesSource s = cli::frames_source("obd2", rec, true);
    EXPECT_FALSE(s.own_file);
    EXPECT_EQ(s.profile, "obd2") << "--profile first";
    s = cli::frames_source("", rec, true);
    EXPECT_TRUE(s.own_file) << "the own file while it matches";
    EXPECT_TRUE(s.profile.empty());
    s = cli::frames_source("", rec, false);
    EXPECT_FALSE(s.own_file);
    EXPECT_EQ(s.profile, "user.extras") << "a changed copy: the recorded name";
    rec.sha256.clear();
    rec.profile = "obd2";
    s = cli::frames_source("", rec, true);
    EXPECT_FALSE(s.own_file) << "no file named, none to match";
    EXPECT_EQ(s.profile, "obd2");
}

TEST(CliViewFramesTest, AProfileWithNothingToDecodeIsRefused)
{
    EXPECT_EQ(cli::profile_refusal("obd2", true, 120), "");
    EXPECT_EQ(cli::profile_refusal("user.gone", false, 0),
              "no profile 'user.gone' is loaded: give its --signals file or "
              "--plugin");
    EXPECT_EQ(cli::profile_refusal("raw", true, 0),
              "the profile 'raw' has no signals to decode with");
}

namespace {
struct Emu {
    ecuio_sim_t* sim = nullptr;
    cli::Elm327Emulator* emu = nullptr;
    int64_t t = 1000000; /* the next command's time, us */

    explicit Emu(const char* uri = "mock://emu?values=canned")
    {
        EXPECT_EQ(ecuio_sim_create_unbound(uri, 0, &sim), ECUIO_OK)
            << ecuio_last_error_detail();
        emu = new cli::Elm327Emulator(sim);
    }
    ~Emu()
    {
        delete emu;
        ecuio_sim_destroy(sim);
    }
    Emu(const Emu&) = delete;
    Emu& operator=(const Emu&) = delete;

    std::string heard(int64_t at)
    {
        std::string s;
        uint8_t buf[256];
        for (;;) {
            const size_t n = emu->to_host(buf, sizeof buf, at);
            if (n == 0) {
                return s;
            }
            s.append(reinterpret_cast<const char*>(buf), n);
        }
    }

    std::string say(const std::string& cmd)
    {
        const std::string line = cmd + "\r";
        emu->from_host(reinterpret_cast<const uint8_t*>(line.data()),
                       line.size(), t);
        const std::string got = heard(t + 10000000);
        t += 20000000;
        return got;
    }

    void send(const std::string& cmd)
    {
        const std::string line = cmd + "\r";
        emu->from_host(reinterpret_cast<const uint8_t*>(line.data()),
                       line.size(), t);
    }

    void quiet() { (void)say("ATE0"); }
};

constexpr int64_t kWait = 0x32 * 4096;

} // namespace

TEST(CliElm327Test, FaultsAsAnAdapterSeesThem)
{
    {
        Emu e("mock://emu?values=canned&faults=pending:1");
        e.quiet();
        (void)e.say("ATSP6");
        const int64_t at = e.t;
        e.send("010C");
        EXPECT_EQ(e.heard(at), "7F 01 78\r");
        EXPECT_EQ(e.heard(at + 299999), "");
        EXPECT_EQ(e.heard(at + 300000), "41 0C 1F 40\r");
        EXPECT_EQ(e.heard(at + 300000 + kWait), "\r>");
    }
    {
        Emu e("mock://emu?values=canned&faults=late:1");
        e.quiet();
        (void)e.say("ATSP6");
        const int64_t at = e.t;
        e.send("010C");
        EXPECT_EQ(e.heard(at + 129999), "");
        EXPECT_EQ(e.heard(at + 130000), "41 0C 1F 40\r");
        EXPECT_EQ(e.heard(at + 130000 + kWait), "\r>");
        e.t += 20000000;
        EXPECT_EQ(e.say("ATST19"), "OK\r\r>");
        const int64_t at2 = e.t;
        e.send("010C");
        EXPECT_EQ(e.heard(at2 + 0x19 * 4096), "NO DATA\r\r>") << "lost";
    }
    {
        Emu e("mock://emu?values=canned&faults=stalled:1");
        e.quiet();
        (void)e.say("ATSP6");
        (void)e.say("ATH1");
        EXPECT_EQ(e.say("0902"), "7E8 10 14 49 02 01 5A 5A 5A\r"
                                 "7E8 21 46 41 4B 45 31 31 4D\r"
                                 "7E8 22 30 30 30 30 30 30 31\r\r>");
        (void)e.say("ATST19");
        EXPECT_EQ(e.say("0902"), "7E8 10 14 49 02 01 5A 5A 5A\r"
                                 "7E8 21 46 41 4B 45 31 31 4D\r\r>")
            << "past the shorter wait, the last frame is lost";
    }
    {
        Emu e("mock://emu?values=canned&faults=bad_sequence:1");
        e.quiet();
        (void)e.say("ATSP6");
        (void)e.say("ATH1");
        EXPECT_EQ(e.say("0902"), "7E8 10 14 49 02 01 5A 5A 5A\r"
                                 "7E8 21 46 41 4B 45 31 31 4D\r"
                                 "7E8 23 30 30 30 30 30 30 31\r\r>")
            << "the last frame's number skips one";
    }
    {
        Emu e("mock://emu?values=canned&faults=silent:1");
        e.quiet();
        (void)e.say("ATSP6");
        EXPECT_EQ(e.say("010C"), "NO DATA\r\r>");
    }
}

TEST(CliElm327Test, AddressesAndLines)
{
    cli::Elm327Address a;
    ASSERT_TRUE(cli::parse_elm327_address("tcp:35000", &a));
    EXPECT_EQ(a.ip, 0x7F000001u);
    EXPECT_EQ(a.port, 35000);
    ASSERT_TRUE(cli::parse_elm327_address("tcp:0", &a));
    EXPECT_EQ(a.port, 0);
    ASSERT_TRUE(cli::parse_elm327_address("tcp:192.168.4.1:65535", &a));
    EXPECT_EQ(a.ip, 0xC0A80401u);
    EXPECT_EQ(a.port, 65535);
    ASSERT_TRUE(cli::parse_elm327_address("tcp:0.0.0.0:23", &a));
    EXPECT_EQ(a.ip, 0u);
    for (const char* bad :
         {"35000", "udp:35000", "tcp:", "tcp:65536", "tcp:035000", "tcp:-1",
          "tcp:1.2.3:5", "tcp:1.2.3.4.5:5", "tcp:256.0.0.1:5", "tcp:01.2.3.4:5",
          "tcp:localhost:5", "tcp:1.2.3.4:", "tcp::5", "tcp:1..3.4:5",
          "tcp:[::1]:5"}) {
        EXPECT_FALSE(cli::parse_elm327_address(bad, &a)) << bad;
    }
    EXPECT_EQ(cli::address_text(0x7F000001u, 35000), "127.0.0.1:35000");

    char buf[512];
    cli::Line l(buf, sizeof buf);
    cli::elm327_line(l, "mock://emu?modules=2", "127.0.0.1:35000");
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"type\":\"elm327\",\"uri\":\"mock://emu?modules=2\","
              "\"listen\":\"127.0.0.1:35000\"}");
    cli::Line c(buf, sizeof buf);
    cli::client_line(c, "refused", "127.0.0.1:50123");
    EXPECT_EQ(std::string(c.data(), c.size()),
              "{\"type\":\"client\",\"event\":\"refused\","
              "\"peer\":\"127.0.0.1:50123\"}");
}
