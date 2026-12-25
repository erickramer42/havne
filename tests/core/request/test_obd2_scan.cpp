
#include "test_obd2_support.h"

namespace {
ecuio_reply answer_did(ecuio_request_engine* e, uint32_t c, uint16_t did,
                       int64_t now)
{
    const uint8_t reply[5] = {0x62, static_cast<uint8_t>(did >> 8),
                              static_cast<uint8_t>(did), 0x12, 0x34};
    return ecuio_engine_on_frame(e, c, reply, sizeof(reply), now, nullptr);
}
} // namespace

TEST(RequestEngineTest, ScanFirstAsksEveryDidBeforeTheRotation)
{
    {
        SCOPED_TRACE("scan first asks every did before the rotation");
        ecuio_request_engine e;
        ecuio_engine_init(&e, 1);
        e.scan_first = true;
        const uint8_t did_c[3] = {0x22, 0x1E, 0x1C};
        ASSERT_EQ(ecuio_engine_add(&e, 0, did_c, 3),
                  ecuio_engine_add_result::added);
        for (uint16_t d = 0x1E20; d < 0x1E24; ++d) {
            ASSERT_TRUE(ecuio_engine_scan_add(&e, 0, d));
        }

        int64_t now = 0;
        for (uint16_t d = 0x1E20; d < 0x1E24; ++d) {
            ASSERT_NO_FATAL_FAILURE(send_scan_request(&e, 0, d, now))
                << "the scan's turn, back to back";
            if (d == 0x1E21) {
                EXPECT_EQ(answer_did(&e, 0, d, now + 4 * kMs),
                          ecuio_reply::positive);
            } else {
                EXPECT_EQ(answer_negative(&e, 0, 0x22, 0x31, now + 4 * kMs),
                          ecuio_reply::negative);
            }
            now += ECUIO_ENGINE_GAP_US;
        }
        EXPECT_EQ(e.chans[0].requests, 2u)
            << "the found DID joined the rotation";
        ASSERT_NO_FATAL_FAILURE(send_rotation(&e, 0, 0, now))
            << "the scan is over";
        EXPECT_EQ(answer_did(&e, 0, 0x1E1C, now + 4 * kMs),
                  ecuio_reply::positive);
        now += ECUIO_ENGINE_GAP_US;
        ASSERT_NO_FATAL_FAILURE(send_rotation(&e, 0, 1, now));

        ecuio_channel_support_t s;
        ecuio_engine_support(&e, 0, &s);
        EXPECT_EQ(s.flags, ECUIO_SUPPORT_SCAN_COMPLETE);
        EXPECT_EQ(s.scan_found, 1u);
        EXPECT_EQ(s.scan_refused, 3u);
    }
    {
        SCOPED_TRACE("a late reply still answers its scanned did");
        ecuio_request_engine e;
        ecuio_engine_init(&e, 1);
        ASSERT_TRUE(ecuio_engine_scan_add(&e, 0, 0x1E20));
        ASSERT_TRUE(ecuio_engine_scan_add(&e, 0, 0x1E21));

        int64_t now = 0;
        ASSERT_NO_FATAL_FAILURE(send_scan_request(&e, 0, 0x1E20, now));
        now += ECUIO_ENGINE_WAIT_US;
        EXPECT_TRUE(ecuio_engine_expire(&e, 0, now));
        EXPECT_EQ(e.scan[0].outcome, ECUIO_SCAN_UNANSWERED);
        ASSERT_NO_FATAL_FAILURE(send_scan_request(&e, 0, 0x1E21, now));
        EXPECT_EQ(answer_did(&e, 0, 0x1E20, now + 4 * kMs), ecuio_reply::none)
            << "1E21's request still waits";
        EXPECT_EQ(e.scan[0].outcome, ECUIO_SCAN_FOUND);
        EXPECT_EQ(e.scan[0].polled, 1u);
        EXPECT_EQ(e.chans[0].outstanding, ECUIO_ENGINE_ONCE);

        now += ECUIO_ENGINE_WAIT_US;
        EXPECT_TRUE(ecuio_engine_expire(&e, 0, now));
        EXPECT_EQ(e.scan[1].outcome, ECUIO_SCAN_UNASKED)
            << "the round's last: asked once more, since 1E20 answered";
        EXPECT_EQ(e.chans[0].outstanding, ECUIO_ENGINE_NONE);
        EXPECT_EQ(answer_did(&e, 0, 0x1E21, now + 4 * kMs), ecuio_reply::none);
        EXPECT_EQ(e.scan[1].outcome, ECUIO_SCAN_FOUND);

        ecuio_channel_support_t s;
        ecuio_engine_support(&e, 0, &s);
        EXPECT_EQ(s.flags, ECUIO_SUPPORT_SCAN_COMPLETE);
        EXPECT_EQ(s.scan_found, 2u);
        EXPECT_EQ(s.scan_polled, 2u);
        EXPECT_EQ(e.count, 2u);
    }
}

TEST(RequestEngineTest, ScanFindingAPolledDidAddsNoSecondRequest)
{
    {
        SCOPED_TRACE("scan found with a full table is counted but not polled");
        ecuio_request_engine e;
        ecuio_engine_init(&e, 1);
        for (uint32_t i = 0; i < ECUIO_PROFILE_MAX_REQUESTS; ++i) {
            const uint16_t did = static_cast<uint16_t>(0x2000 + i);
            const uint8_t req[3] = {0x22, static_cast<uint8_t>(did >> 8),
                                    static_cast<uint8_t>(did)};
            ASSERT_EQ(ecuio_engine_add(&e, 0, req, 3),
                      ecuio_engine_add_result::added);
        }
        ASSERT_TRUE(ecuio_engine_scan_add(&e, 0, 0x1E1C));
        int64_t now = 0;
        ASSERT_NO_FATAL_FAILURE(send_rotation(&e, 0, 0, now));
        EXPECT_EQ(answer_did(&e, 0, 0x2000, now + kMs), ecuio_reply::positive);
        now += ECUIO_ENGINE_GAP_US;
        ASSERT_NO_FATAL_FAILURE(send_scan_request(&e, 0, 0x1E1C, now));
        EXPECT_EQ(answer_did(&e, 0, 0x1E1C, now + kMs), ecuio_reply::positive);
        EXPECT_EQ(e.count, ECUIO_PROFILE_MAX_REQUESTS);
        EXPECT_EQ(e.scan[0].outcome, ECUIO_SCAN_FOUND);
        EXPECT_EQ(e.scan[0].polled, 0u);
        ecuio_channel_support_t s;
        ecuio_engine_support(&e, 0, &s);
        EXPECT_EQ(s.scan_found, 1u);
        EXPECT_EQ(s.scan_polled, 0u);
        EXPECT_EQ(s.flags, ECUIO_SUPPORT_SCAN_COMPLETE);
    }
    {
        SCOPED_TRACE("scan finding a polled did adds no second request");
        ecuio_request_engine e;
        ecuio_engine_init(&e, 1);
        const uint8_t req[3] = {0x22, 0x1E, 0x1C};
        ASSERT_EQ(ecuio_engine_add(&e, 0, req, 3),
                  ecuio_engine_add_result::added);
        ASSERT_TRUE(ecuio_engine_scan_add(&e, 0, 0x1E1C));
        int64_t now = 0;
        ASSERT_NO_FATAL_FAILURE(send_rotation(&e, 0, 0, now));
        EXPECT_EQ(answer_did(&e, 0, 0x1E1C, now + kMs), ecuio_reply::positive);
        now += ECUIO_ENGINE_GAP_US;
        ASSERT_NO_FATAL_FAILURE(send_scan_request(&e, 0, 0x1E1C, now));
        EXPECT_EQ(answer_did(&e, 0, 0x1E1C, now + kMs), ecuio_reply::positive);
        EXPECT_EQ(e.scan[0].outcome, ECUIO_SCAN_FOUND);
        EXPECT_EQ(e.scan[0].polled, 1u) << "its request is the one polled";
        EXPECT_EQ(e.count, 1u);
    }
    {
        SCOPED_TRACE(
            "scan add keeps a did once per channel and stops at its limit");
        ecuio_request_engine e;
        ecuio_engine_init(&e, 2);
        EXPECT_TRUE(ecuio_engine_scan_add(&e, 0, 0x1E1C));
        EXPECT_TRUE(ecuio_engine_scan_add(&e, 0, 0x1E1C)) << "kept once";
        EXPECT_EQ(e.scan_count, 1u);
        EXPECT_TRUE(ecuio_engine_scan_add(&e, 1, 0x1E1C)) << "another ECU";
        EXPECT_EQ(e.scan_count, 2u);
        EXPECT_FALSE(ecuio_engine_scan_add(&e, 2, 0x1E1C))
            << "past the channels";
        for (uint32_t d = 0; e.scan_count < ECUIO_ENGINE_SCAN_MAX; ++d) {
            ASSERT_TRUE(ecuio_engine_scan_add(
                &e, 0, static_cast<uint16_t>(0x2000 + d)));
        }
        EXPECT_FALSE(ecuio_engine_scan_add(&e, 0, 0x3000))
            << "the scan is full";
        EXPECT_EQ(e.chans[0].scan_pending, ECUIO_ENGINE_SCAN_MAX - 1);
    }
}

namespace {
ecuio_status_t build_uds(const std::string& query, ecuio_uds_session* out)
{
    ecuio_uri_query q;
    if (ecuio_uri::split(query.c_str(), &q) != ecuio_uri::split_result::ok) {
        return ECUIO_ERR_BAD_URI;
    }
    return ecuio_uds_build(q, out);
}

uint32_t derived_requests(const ecuio_uds_session& u)
{
    uint32_t rx[ECUIO_MAX_CHANNELS] = {};
    for (size_t i = 0; i < u.channels.size(); ++i) {
        rx[i] = u.channels[i].rx_id;
    }
    ecuio_request_engine e;
    ecuio_engine_init(&e, static_cast<uint32_t>(u.channels.size()));
    const ecuio_signal_set_t head = ecuio_uds_polled_set(u);
    EXPECT_TRUE(ecuio_engine_derive(&e, &head, rx,
                                    static_cast<uint32_t>(u.channels.size()),
                                    nullptr));
    return e.count;
}
} // namespace

TEST(UdsGenericTest, ResponseCandidatesFollowTheCommonConventions)
{
    uint32_t c[ECUIO_UDS_RX_CANDIDATES] = {};
    ASSERT_EQ(2u, ecuio_uds_rx_candidates(0x7E0, c));
    EXPECT_EQ(0x7E8u, c[0]);
    EXPECT_EQ(0x7E1u, c[1]);
    ASSERT_EQ(1u, ecuio_uds_rx_candidates(0x18DA10F1u, c));
    EXPECT_EQ(0x18DAF110u, c[0]);
    EXPECT_EQ(2u, ecuio_uds_rx_candidates(0x7F7, c));
    EXPECT_EQ(0u, ecuio_uds_rx_candidates(0x7F8, c));
    EXPECT_EQ(0u, ecuio_uds_rx_candidates(0, c));
    EXPECT_EQ(0u, ecuio_uds_rx_candidates(0x18DB33F1u, c));
}

TEST(UdsGenericTest, RequestKeyedEntriesOfferTheConventionAndTakeAnOverride)
{
    ecuio_uds_session u;
    ASSERT_EQ(ECUIO_OK,
              build_uds("did=tx=7E0:F190,tx=7E2:rx=7EA:F190:text,"
                        "tx=18DA10F1:1E1C-1E1D,7E9:1E1C",
                        &u));
    ASSERT_EQ(4u, u.channels.size());
    EXPECT_EQ(0x7E8u, u.channels[0].rx_id);
    EXPECT_EQ(0x7E0u, u.channels[0].tx_id);
    EXPECT_EQ(0x7EAu, u.channels[1].rx_id);
    EXPECT_EQ(0x7E2u, u.channels[1].tx_id);
    EXPECT_EQ(0x18DAF110u, u.channels[2].rx_id);
    EXPECT_EQ(0x18DA10F1u, u.channels[2].tx_id);
    EXPECT_EQ(0x7E1u, u.channels[3].tx_id);
    for (const char* bad : {"did=tx=7E0", "did=tx=0:F190", "did=tx=7F8:F190",
                            "did=tx=7E0:rx=7E0:F190", "did=tx=7E0:rx=:F190",
                            "did=tx=7E0:7E8:F190",
                            "did=tx=7E0:F190,tx=7E1:rx=7E8:F191",
                            "did=tx=7E0:F190,tx=7E1:rx=7E8:F190",
                            "did=tx=18DA1010:F190",
                            "did=tx=7E0:rx=18DAF110:F190",
                            "did=tx=18DA10F1:rx=7E8:F190"}) {
        EXPECT_NE(ECUIO_OK, build_uds(bad, &u)) << bad;
    }
    ASSERT_EQ(ECUIO_OK, build_uds("did=tx=18DA1010:rx=18DA2010:F190", &u));
    EXPECT_EQ(0x18DA2010u, u.channels[0].rx_id);
    ASSERT_EQ(ECUIO_OK, build_uds("did=tx=7E0:F190,7E8:F190", &u));
    EXPECT_EQ(1u, u.channels.size());
}

namespace {
struct FakeBus {
    uint32_t answers = 0;
    uint32_t asked = 0;
};
bool fake_probe(void* ctx, uint32_t, uint32_t rx)
{
    auto* b = static_cast<FakeBus*>(ctx);
    ++b->asked;
    return rx == b->answers;
}
}

TEST(UdsGenericTest, PickRxConfirmsTheFirstCandidateThatAnswers)
{
    uint32_t rx = 0;
    FakeBus bus{0x7E8, 0};
    ASSERT_TRUE(ecuio_uds_pick_rx(0x7E0, fake_probe, &bus, &rx));
    EXPECT_EQ(0x7E8u, rx);
    EXPECT_EQ(1u, bus.asked);
    bus = FakeBus{0x7E1, 0};
    ASSERT_TRUE(ecuio_uds_pick_rx(0x7E0, fake_probe, &bus, &rx));
    EXPECT_EQ(0x7E1u, rx);
    EXPECT_EQ(2u, bus.asked);
    bus = FakeBus{0x7EA, 0};
    EXPECT_FALSE(ecuio_uds_pick_rx(0x7E0, fake_probe, &bus, &rx));
    EXPECT_EQ(2u, bus.asked);
    bus = FakeBus{0x18DAF110u, 0};
    EXPECT_TRUE(ecuio_uds_pick_rx(0x18DA10F1u, fake_probe, &bus, &rx));
    EXPECT_FALSE(ecuio_uds_pick_rx(0, fake_probe, &bus, &rx));
    EXPECT_FALSE(ecuio_uds_pick_rx(0x7E0, nullptr, &bus, &rx));
}

TEST(UdsGenericTest, RangesAreScannedAndRepeatsKeptOnce)
{
    {
        SCOPED_TRACE("types set the kind and width");
        const struct {
            const char* name;
            uint8_t kind;
            uint8_t bits;
        } kCases[] = {
            {"hex", ECUIO_VALUE_HEX, 0},   {"text", ECUIO_VALUE_TEXT, 0},
            {"u8", ECUIO_VALUE_UINT, 8},   {"u24", ECUIO_VALUE_UINT, 24},
            {"u32", ECUIO_VALUE_UINT, 32}, {"i8", ECUIO_VALUE_INT, 8},
            {"i32", ECUIO_VALUE_INT, 32},
        };
        for (const auto& c : kCases) {
            ecuio_uds_session u;
            ASSERT_EQ(build_uds(std::string("did=1e1c:") + c.name, &u),
                      ECUIO_OK)
                << c.name;
            ASSERT_EQ(u.set.count, 1u) << c.name;
            const ecuio_signal_def_t& d = u.set.defs[0];
            EXPECT_EQ(d.kind, c.kind) << c.name;
            EXPECT_EQ(d.bit_length, c.bits) << c.name;
            EXPECT_EQ(d.byte_order, ECUIO_BYTE_ORDER_BE) << c.name;
            EXPECT_EQ(d.start_byte, 3u) << c.name;
            EXPECT_EQ(d.mux_key, 0x621E1Cu) << c.name;
            EXPECT_EQ(ecuio_validate_signal_set(&u.set, nullptr),
                      ECUIO_VALIDATE_OK)
                << c.name;
        }

        ecuio_uds_session u;
        ASSERT_EQ(build_uds("did=1E1C:u16,1E1D:i8", &u), ECUIO_OK);
        const uint8_t word[5] = {0x62, 0x1E, 0x1C, 0x12, 0x34};
        double v = 0.0;
        ASSERT_EQ(ecuio_decode_signal(&u.set.defs[0], word, sizeof(word), &v),
                  ECUIO_DECODE_OK);
        EXPECT_EQ(v, 0x1234);
        const uint8_t byte[4] = {0x62, 0x1E, 0x1D, 0xFF};
        ASSERT_EQ(ecuio_decode_signal(&u.set.defs[1], byte, sizeof(byte), &v),
                  ECUIO_DECODE_OK);
        EXPECT_EQ(v, -1.0);
    }
    {
        SCOPED_TRACE("ranges are scanned and repeats kept once");
        ecuio_uds_session u;
        ASSERT_EQ(build_uds("did=1E1A-1E1D,1E1C,1E1C&did=1E1B,1E1F-1E1F", &u),
                  ECUIO_OK);
        ASSERT_EQ(u.set.count, 5u);
        EXPECT_EQ(u.polled, 2u);
        EXPECT_STREQ(u.set.defs[0].name, "DID 1E1B");
        EXPECT_STREQ(u.set.defs[1].name, "DID 1E1C");
        EXPECT_STREQ(u.set.defs[2].name, "DID 1E1A");
        EXPECT_STREQ(u.set.defs[3].name, "DID 1E1D");
        EXPECT_STREQ(u.set.defs[4].name, "DID 1E1F") << "a range of one scans";
        for (uint32_t i = 0; i < u.set.count; ++i) {
            EXPECT_EQ(u.set.defs[i].id, ECUIO_UDS_GENERIC_SIG_ID_BASE + i) << i;
        }
        ASSERT_EQ(u.scan.size(), 3u);
        EXPECT_EQ(u.scan[0].did, 0x1E1Au);
        EXPECT_EQ(u.scan[0].rx_id, 0x7E8u);
        EXPECT_EQ(u.scan[1].did, 0x1E1Du);
        EXPECT_EQ(u.scan[2].did, 0x1E1Fu);
        EXPECT_EQ(ecuio_validate_signal_set(&u.set, nullptr),
                  ECUIO_VALIDATE_OK);
        EXPECT_EQ(derived_requests(u), 2u) << "the scanned DIDs enrol nothing";
    }
}

TEST(UdsGenericTest, RefusalsNameTheirCause) {
    const char* const shape =
        "?did= needs a DID like 1E1C, an ECU and a type as in 7E9:1E1C:u16, "
        "or a range like 1E00-1EFF, not '";
    const char* const types =
        "?did= needs a type of hex, text, u8, u16, u24, u32, i8, i16, i24 or "
        "i32, not '";
    const char* const ecu =
        "?did= needs an ECU response ID of 9 to 7FF, or 29-bit 18DAxxyy, not '";
    std::string crowd = "did=";
    for (unsigned i = 0; i <= ECUIO_MAX_CHANNELS; ++i) {
        char item[16];
        std::snprintf(item, sizeof item, "%s%03X:1E1C", i > 0 ? "," : "",
                      0x700u + i);
        crowd += item;
    }
    const struct {
        const char* query;
        std::string detail;
    } kCases[] = {
        {"did=", "?did= needs at least one DID"},
        {"did=1E1C,", std::string(shape) + "'"},
        {"did=0x1E1C", std::string(shape) + "0x1E1C'"},
        {"did=12345", std::string(shape) + "12345'"},
        {"did=1E1C-", std::string(shape) + "1E1C-'"},
        {"did=7E8:1E1C:u8:x", std::string(shape) + "7E8:1E1C:u8:x'"},
        {"did=7E8:1E1C-:u8", std::string(shape) + "7E8:1E1C-:u8'"},
        {"did=1E1C:", std::string(types) + "'"},
        {"did=1E1C:u12", std::string(types) + "u12'"},
        {"did=1E1C:U8", std::string(types) + "U8'"},
        {"did=7E8:1E1C:7E9", std::string(types) + "7E9'"},
        {"did=7E8:7E9:1E1C", std::string(types) + "1E1C'"},
        {"did=7E9:1E1C-1E1G", std::string(shape) + "7E9:1E1C-1E1G'"},
        {"did=1EFF-1E00",
         "?did= needs a range whose end isn't before its start, not '1EFF-1E00'"},
        {"did=7:1E1C", std::string(ecu) + "7'"},
        {"did=8:1E1C", std::string(ecu) + "8'"},
        {"did=:1E1C", std::string(ecu) + "'"},
        {"did=18DB1234:1E1C", std::string(ecu) + "18DB1234'"},
        {crowd.c_str(),
         "?did= names 33 ECUs, more than the 32 channels a session has"},
        {"did=0000-0400", "?did= scans 1025 DIDs, more than the 1024 a session scans"},
        {"did=0000-03FF,0400-0400",
         "?did= scans 1025 DIDs, more than the 1024 a session scans"},
    };
    for (const auto& c : kCases) {
        ecuio_uds_session u;
        EXPECT_EQ(build_uds(c.query, &u), ECUIO_ERR_BAD_URI) << c.query;
        EXPECT_EQ(std::string(ecuio_last_error_detail()), c.detail) << c.query;
    }

    std::string many = "did=";
    for (unsigned i = 0; i <= ECUIO_PROFILE_MAX_REQUESTS; ++i) {
        char one[8];
        snprintf(one, sizeof(one), "%s%04X", (i == 0) ? "" : ",", 0x1000 + i);
        many += one;
    }
    ecuio_uds_session u;
    EXPECT_EQ(build_uds(many, &u), ECUIO_ERR_BAD_URI);
    char detail[96];
    snprintf(detail, sizeof detail,
             "?did= lists %u DIDs to poll, more than the %u a session "
             "asks for; scan a range instead",
             ECUIO_PROFILE_MAX_REQUESTS + 1u, ECUIO_PROFILE_MAX_REQUESTS);
    EXPECT_STREQ(ecuio_last_error_detail(), detail);

    many.erase(many.rfind(','));
    ASSERT_EQ(build_uds(many + "&profile=uds-generic", &u), ECUIO_OK);
    EXPECT_EQ(u.polled, ECUIO_PROFILE_MAX_REQUESTS);
    ASSERT_EQ(build_uds("did=0000-03FF", &u), ECUIO_OK);
    EXPECT_EQ(u.scan.size(), size_t{ECUIO_ENGINE_SCAN_MAX});
    EXPECT_EQ(ecuio_validate_signal_set(&u.set, nullptr), ECUIO_VALIDATE_OK);
}

TEST(RequestEngineTest, ADidAnsweringOnly78IsGivenUpAtTheBoundAndTheScanMovesOn)
{
    ecuio_request_engine e;
    ecuio_engine_init(&e, 1);
    ASSERT_TRUE(ecuio_engine_scan_add(&e, 0, 0xF110));
    ASSERT_TRUE(ecuio_engine_scan_add(&e, 0, 0xF111));
    int64_t now = 0;
    ASSERT_NO_FATAL_FAILURE(send_scan_request(&e, 0, 0xF110, now));
    const int64_t sent = now;
    for (now = sent + 5 * kMs; now < sent + ECUIO_ENGINE_PENDING_MOST_US;
         now += 4990 * kMs) {
        EXPECT_FALSE(ecuio_engine_expire(&e, 0, now));
        EXPECT_EQ(answer_negative(&e, 0, 0x22, 0x78, now),
                  ecuio_reply::pending);
    }
    EXPECT_EQ(e.chans[0].deadline_us, sent + ECUIO_ENGINE_PENDING_MOST_US)
        << "the last 78 waits only to the bound";
    EXPECT_FALSE(
        ecuio_engine_expire(&e, 0, sent + ECUIO_ENGINE_PENDING_MOST_US - 1));
    now = sent + ECUIO_ENGINE_PENDING_MOST_US;
    EXPECT_TRUE(ecuio_engine_expire(&e, 0, now));
    EXPECT_EQ(e.scan[0].outcome, ECUIO_SCAN_UNANSWERED);
    EXPECT_EQ(e.scan[0].nrc, 0x78u);

    ASSERT_NO_FATAL_FAILURE(send_scan_request(&e, 0, 0xF111, now))
        << "the next DID runs";
    EXPECT_EQ(answer_did(&e, 0, 0xF111, now + 4 * kMs), ecuio_reply::positive);
    now += ECUIO_ENGINE_GAP_US;
    ASSERT_NO_FATAL_FAILURE(send_rotation(&e, 0, 0, now))
        << "F110 isn't asked again to wait out the bound once more";

    ecuio_channel_support_t s;
    ecuio_engine_support(&e, 0, &s);
    EXPECT_EQ(s.scan_found, 1u);
    EXPECT_EQ(s.scan_capped, 1u);
    EXPECT_EQ(s.scan_done, 1u);
}
