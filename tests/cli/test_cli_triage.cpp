#include "test_cli_support.h"

#include "triage_lines.h"

#include <cstring>

namespace {

cli::TriageModule module_at(uint32_t rx)
{
    cli::TriageModule m;
    m.rx_id = rx;
    m.identity.rx_id = rx;
    m.identity.items = 2;
    m.identity.list[0].request[0] = 0x09;
    m.identity.list[0].request[1] = 0x02;
    m.identity.list[0].length = 2;
    m.identity.list[1].request[0] = 0x22;
    m.identity.list[1].request[1] = 0xF1;
    m.identity.list[1].request[2] = 0x88;
    m.identity.list[1].length = 3;
    for (uint32_t i = 0; i < 2; ++i) {
        m.identity.list[i].outcome = ECUIO_IDENTITY_UNANSWERED;
    }
    m.diagnostics.readiness = ECUIO_DIAG_UNANSWERED;
    m.codes.count_outcome = ECUIO_DIAG_UNANSWERED;
    m.codes.list_outcome = ECUIO_DIAG_UNANSWERED;
    return m;
}

void answer(ecuio_identity_item_t& it, const char* text)
{
    it.outcome = ECUIO_IDENTITY_ANSWERED;
    std::strncpy(it.text, text, sizeof it.text - 1);
    it.text_length = static_cast<uint8_t>(std::strlen(it.text));
}

cli::TriageState state_of(const cli::TriageModule& m,
                          const std::vector<cli::TriageModule>& all = {})
{
    return cli::triage_judge(m, cli::triage_lost(all)).state;
}

}

TEST(TriageTest, SilentReadsAndATesterPresentAnsweredIsTheBootloader)
{
    cli::TriageModule m = module_at(0x7E8);
    EXPECT_EQ(state_of(m), cli::TriageState::unprobed);
    EXPECT_STREQ(cli::triage_state_word(cli::TriageState::unprobed),
                 "unprobed");
    m.probe = ECUIO_DID_READ_ANSWERED;
    const cli::TriageWord w = cli::triage_judge(m, {});
    EXPECT_EQ(w.state, cli::TriageState::bootloader);
    EXPECT_STREQ(cli::triage_verdict(w.state),
                 "answers, likely in its bootloader: recoverable over OBD by "
                 "a flash tool");
    m.probe = ECUIO_DID_READ_UNANSWERED;
    EXPECT_EQ(state_of(m), cli::TriageState::silent);
    EXPECT_STREQ(cli::triage_verdict(cli::TriageState::silent),
                 "not answering");
    m.support.session_state = ECUIO_SESSION_STATE_REFUSED;
    EXPECT_EQ(state_of(m), cli::TriageState::bootloader);
}

TEST(TriageTest, ARefusalForItsSessionOrUnderAPeersLostCodeIsTheBootloader)
{
    cli::TriageModule m = module_at(0x7E8);
    m.identity.list[1].outcome = ECUIO_IDENTITY_REFUSED;
    m.identity.list[1].nrc = 0x31;
    EXPECT_EQ(state_of(m), cli::TriageState::refusing);

    cli::TriageModule peer = module_at(0x7E9);
    answer(peer.identity.list[1], "PART-2");
    peer.codes.format = ECUIO_DTC_FORMAT_ISO14229;
    peer.codes.held = 1;
    peer.codes.codes[0].code = 0xC10000;
    const std::vector<cli::TriageModule> car = {m, peer};
    const cli::TriageWord w = cli::triage_judge(m, cli::triage_lost(car));
    EXPECT_EQ(w.state, cli::TriageState::bootloader);
    EXPECT_EQ(w.reasons.back(), "peers report it lost: U0100 from 0x7E9");
    EXPECT_EQ(state_of(peer, car), cli::TriageState::answering);

    m.identity.list[1].nrc = 0x7F;
    EXPECT_EQ(state_of(m), cli::TriageState::bootloader);
}

TEST(TriageTest, OnePositiveReadIsAnsweringWhateverPeersHold)
{
    cli::TriageModule m = module_at(0x7E8);
    m.diagnostics.readiness = ECUIO_DIAG_ANSWERED;
    m.probe = ECUIO_DID_READ_ANSWERED;
    EXPECT_EQ(state_of(m), cli::TriageState::answering);
}

TEST(TriageTest, IdentityArrivingInTwoStepsIsJudgedOnlyOnceComplete)
{
    cli::TriageModule m = module_at(0x7E8);
    m.identity.items = 2;
    m.identity.list[2] = m.identity.list[1];
    m.identity.list[2].request[2] = 0x87;
    answer(m.identity.list[2], "HW-0001");
    EXPECT_FALSE(cli::triage_identity_done(ECUIO_OK, m.identity));
    m.identity.items = 3;
    answer(m.identity.list[1], "SW-1234");
    m.identity.flags |= ECUIO_IDENTITY_COMPLETE;
    EXPECT_TRUE(cli::triage_identity_done(ECUIO_OK, m.identity));
    EXPECT_TRUE(cli::triage_identity_done(ECUIO_ERR_INVALID_ARGUMENT, {}));
    const std::string t = cli::triage_text({m});
    EXPECT_NE(t.find("HW-0001"), std::string::npos) << t;
    EXPECT_NE(t.find("SW-1234"), std::string::npos) << t;
}

TEST(TriageTest, TheSharedTextHoldsNoVinAndNoSerial)
{
    cli::TriageModule m = module_at(0x7E8);
    const std::string vin = std::string("1HGCM8") + "2633A004352";
    answer(m.identity.list[0], vin.c_str());
    answer(m.identity.list[1], "SW-1234");
    m.identity.items = 4;
    m.identity.list[2] = m.identity.list[1];
    m.identity.list[2].request[2] = 0x8C;
    answer(m.identity.list[2], "SN99887766");
    m.identity.list[3] = m.identity.list[1];
    m.identity.list[3].request[2] = 0x87;
    answer(m.identity.list[3], vin.c_str());
    m.identity.items = 5;
    m.identity.list[4] = m.identity.list[1];
    m.identity.list[4].request[2] = 0x88;
    answer(m.identity.list[4], ("PN" + vin + "-REV").c_str());
    m.diagnostics.lists[ECUIO_DIAG_STORED].outcome = ECUIO_DIAG_ANSWERED;
    m.diagnostics.lists[ECUIO_DIAG_STORED].held = 1;
    m.diagnostics.lists[ECUIO_DIAG_STORED].codes[0] = 0xC115;
    const std::string t = cli::triage_text({m});
    EXPECT_EQ(t.find("1HGCM"), std::string::npos) << t;
    EXPECT_EQ(t.find("SN998"), std::string::npos) << t;
    EXPECT_NE(t.find("SW-1234"), std::string::npos) << t;
    EXPECT_NE(t.find("Module 0x7E8: answers its reads"), std::string::npos)
        << t;
    EXPECT_NE(t.find("Lost communication reported: U0115 from 0x7E8\n"),
              std::string::npos)
        << t;

    std::vector<char> buf(cli::kTriageLineBytes);
    cli::Line l(buf.data(), buf.size());
    cli::triage_line(l, m, cli::triage_judge(m, {}));
    const std::string line(l.data(), l.size());
    EXPECT_EQ(line.find("1HGCM"), std::string::npos) << line;
    EXPECT_NE(line.find("\"state\":\"answering\""), std::string::npos) << line;
    EXPECT_NE(line.find("\"codes\":[\"U0115\"]"), std::string::npos) << line;
}

TEST(TriageTest, AnExpectedModuleThatIsMissingOrNotAnsweringIsAGapInWords)
{
    cli::TriageModule alive = module_at(0x7E8);
    alive.diagnostics.readiness = ECUIO_DIAG_ANSWERED;
    cli::TriageModule quiet = module_at(0x7E9);
    quiet.probe = ECUIO_DID_READ_UNANSWERED;
    cli::TriageModule unprobed = module_at(0x7EA);
    cli::TriageModule boot = module_at(0x7EC);
    boot.probe = ECUIO_DID_READ_ANSWERED;
    const std::vector<cli::TriageExpected> expected = {{"engine", 0x7E8},
                                                       {"trans", 0x7E9},
                                                       {"abs", 0x7EA},
                                                       {"body", 0x7EB},
                                                       {"brake", 0x7EC}};

    const std::vector<cli::TriageGap> gaps =
        cli::triage_gaps(expected, {alive, quiet, unprobed, boot});
    ASSERT_EQ(gaps.size(), 3u);
    EXPECT_EQ(cli::triage_gap_words(gaps[0]), "expected at 0x7E9, silent");
    EXPECT_EQ(cli::triage_gap_words(gaps[1]), "expected at 0x7EA, not probed");
    EXPECT_STREQ(gaps[1].state, "unprobed");
    EXPECT_EQ(cli::triage_gap_words(gaps[2]), "expected at 0x7EB, not asked");
    EXPECT_STREQ(gaps[2].state, "not_asked");
    EXPECT_EQ(gaps[2].id, "body");

    std::vector<char> buf(cli::kTriageLineBytes);
    cli::Line l(buf.data(), buf.size());
    cli::triage_gap_line(l, gaps[0]);
    EXPECT_EQ(
        std::string(l.data(), l.size()),
        "{\"type\":\"triage_gap\",\"ecu\":\"trans\",\"rx\":\"0x7E9\","
        "\"state\":\"not_answering\",\"words\":\"expected at 0x7E9, silent\"}");
    EXPECT_TRUE(cli::triage_gaps({{"engine", 0x7E8}}, {alive}).empty());
}
