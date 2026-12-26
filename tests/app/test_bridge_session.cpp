
#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QRegularExpression>
#include <QStringList>
#include <QTemporaryDir>
#include <QThread>
#include <QVariant>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <thread>
#include <vector>

#include "bridge_support.h"

TEST(BridgeTest, SessionLineNamesTheAdapterOrTheReplay)
{
    {
        ecuio_session_info_t mock{};
        mock.backend = ECUIO_BACKEND_MOCK;
        qstrncpy(mock.profile, "mock", sizeof(mock.profile));
        EXPECT_EQ(SessionBridge::sessionInfoText(mock).toStdString(),
                  "Session: mock transport; profile mock");

        ecuio_session_info_t vx{};
        vx.backend = ECUIO_BACKEND_J2534_SURROGATE;
        vx.dll_arch = ECUIO_DLL_ARCH_X86;
        vx.protocol_id = 6;
        vx.baud = 500000;
        vx.channel_count = 2;
        vx.module_count = 2;
        vx.rx_ids[0] = 0x7E8;
        vx.tx_ids[0] = 0x7E0;
        vx.rx_ids[1] = 0x7E9;
        vx.tx_ids[1] = 0x7E1;
        vx.flags = ECUIO_SESSION_INFO_VBATT | ECUIO_SESSION_INFO_VERSIONS;
        vx.vbatt_mv = 12640;
        qstrncpy(vx.firmware_version, "1.2.3", sizeof(vx.firmware_version));
        qstrncpy(vx.dll_version, "4.5", sizeof(vx.dll_version));
        qstrncpy(vx.api_version, "04.04", sizeof(vx.api_version));
        qstrncpy(vx.profile, "obd2", sizeof(vx.profile));
        EXPECT_EQ(
            SessionBridge::sessionInfoText(vx).toStdString(),
            "Session: x86 DLL, through the surrogate; ISO 15765 at 500000 "
            "baud; profile obd2, channels 0x7E8/0x7E0, 0x7E9/0x7E1 (rx/tx); "
            "battery 12.6 V; firmware 1.2.3, DLL 4.5, API 04.04");
        EXPECT_EQ(SessionBridge::versionsText(vx).toStdString(),
                  "firmware 1.2.3, DLL 4.5, API 04.04");

        ecuio_session_info_t car = vx;
        car.module_count = 6;
        car.channel_count = ECUIO_SESSION_INFO_MAX_CHANNELS;
        car.rx_ids[2] = 0x7EA;
        car.tx_ids[2] = 0x7E2;
        car.rx_ids[3] = 0x7EB;
        car.tx_ids[3] = 0x7E3;
        EXPECT_EQ(
            SessionBridge::sessionInfoText(car).toStdString(),
            "Session: x86 DLL, through the surrogate; ISO 15765 at 500000 "
            "baud; profile obd2, channels 0x7E8/0x7E0, 0x7E9/0x7E1, "
            "0x7EA/0x7E2, 0x7EB/0x7E3 and 2 more (rx/tx); "
            "battery 12.6 V; firmware 1.2.3, DLL 4.5, API 04.04");
        EXPECT_TRUE(SessionBridge::versionsText(mock).isEmpty());

        ecuio_session_info_t bare{};
        bare.backend = ECUIO_BACKEND_J2534_SURROGATE;
        bare.dll_arch = ECUIO_DLL_ARCH_X64;
        bare.protocol_id = 6;
        bare.baud = 250000;
        bare.connect_flags = 0x100;
        bare.channel_count = 1;
        bare.module_count = 1;
        bare.rx_ids[0] = 0x18DAF110;
        bare.tx_ids[0] = 0x18DA10F1;
        qstrncpy(bare.profile, "raw", sizeof(bare.profile));
        EXPECT_EQ(SessionBridge::sessionInfoText(bare).toStdString(),
                  "Session: x64 DLL, through the surrogate; ISO 15765 at "
                  "250000 baud, flags 0x100; "
                  "profile raw, channel 0x18DAF110/0x18DA10F1 (rx/tx); "
                  "no battery reading; no version reading");
        EXPECT_TRUE(SessionBridge::versionsText(bare).isEmpty());

        ecuio_session_info_t elm{};
        elm.backend = ECUIO_BACKEND_ELM327;
        elm.protocol_id = 6;
        elm.baud = 500000;
        elm.channel_count = 1;
        elm.module_count = 1;
        elm.rx_ids[0] = 0x7E8;
        elm.tx_ids[0] = 0x7E0;
        elm.flags = ECUIO_SESSION_INFO_VBATT | ECUIO_SESSION_INFO_VERSIONS;
        elm.vbatt_mv = 13800;
        qstrncpy(elm.firmware_version, "ELM327 v1.4b, STN2255 v9.9.9",
                 sizeof(elm.firmware_version));
        qstrncpy(elm.profile, "obd2", sizeof(elm.profile));
        EXPECT_EQ(SessionBridge::sessionInfoText(elm).toStdString(),
                  "Session: ELM327 adapter (ELM327 v1.4b, STN2255 v9.9.9); "
                  "ISO 15765 at 500000 baud; profile obd2, channel "
                  "0x7E8/0x7E0 (rx/tx); battery 13.8 V");
        EXPECT_EQ(SessionBridge::versionsText(elm).toStdString(),
                  "ELM327 v1.4b, STN2255 v9.9.9");

        elm.flags = ECUIO_SESSION_INFO_PENDING_OFF;
        elm.baud = 250000;
        EXPECT_EQ(SessionBridge::sessionInfoText(elm).toStdString(),
                  "Session: ELM327 adapter (no version reading); ISO 15765 "
                  "at 250000 baud; profile obd2, channel 0x7E8/0x7E0 "
                  "(rx/tx); no battery reading; the adapter is set not to "
                  "wait past 7F xx 78 (STN parameter 2A), so a pending "
                  "reply's answer is lost");
        EXPECT_TRUE(SessionBridge::versionsText(elm).isEmpty());

        ecuio_session_info_t dvi = elm;
        dvi.backend = ECUIO_BACKEND_DVI;
        dvi.flags = ECUIO_SESSION_INFO_VERSIONS;
        qstrncpy(dvi.firmware_version, "OBDX Pro VX 1.2",
                 sizeof(dvi.firmware_version));
        EXPECT_EQ(SessionBridge::sessionInfoText(dvi).toStdString(),
                  "Session: OBDX Pro in DVI (OBDX Pro VX 1.2); ISO 15765 at "
                  "250000 baud; profile obd2, channel 0x7E8/0x7E0 (rx/tx); "
                  "no battery reading");

        ecuio_session_info_t can{};
        can.backend = ECUIO_BACKEND_SOCKETCAN;
        can.baud = 500000;
        can.flags = ECUIO_SESSION_INFO_LISTEN_ONLY;
        qstrncpy(can.profile, "raw", sizeof(can.profile));
        EXPECT_EQ(SessionBridge::sessionInfoText(can).toStdString(),
                  "Session: SocketCAN, a CAN controller in listen-only mode at "
                  "500000 bit/s, listening; profile raw");
        can.baud = 0;
        can.flags = 0;
        qstrncpy(can.profile, "mock", sizeof(can.profile));
        EXPECT_EQ(
            SessionBridge::sessionInfoText(can).toStdString(),
            "Session: SocketCAN, a virtual CAN bus, listening; profile mock");
        EXPECT_TRUE(SessionBridge::versionsText(can).isEmpty());
        can.baud = 500000;
        can.channel_count = 2;
        can.module_count = 2;
        qstrncpy(can.profile, "obd2", sizeof(can.profile));
        EXPECT_EQ(SessionBridge::sessionInfoText(can).toStdString(),
                  "Session: SocketCAN, a CAN controller at 500000 bit/s, "
                  "requesting on 2 channels; profile obd2");
        can.baud = 0;
        can.channel_count = 1;
        can.module_count = 1;
        qstrncpy(can.profile, "user.sim-car-own", sizeof(can.profile));
        EXPECT_EQ(SessionBridge::sessionInfoText(can).toStdString(),
                  "Session: SocketCAN, a virtual CAN bus, requesting on 1 "
                  "channel; profile user.sim-car-own");

        ecuio_session_info_t later{};
        later.backend = 99;
        EXPECT_EQ(SessionBridge::sessionInfoText(later).toStdString(),
                  "Session: backend 99");
        later.backend = ECUIO_BACKEND_J2534_INPROC;
        EXPECT_EQ(SessionBridge::sessionInfoText(later).toStdString(),
                  "Session: backend 2");
    }
    {
        SessionBridge bridge;
        LogTap log(bridge);
        ASSERT_TRUE(
            connectNow(bridge, QStringLiteral("mock://demo")).isEmpty());
        ASSERT_GE(log.size(), 2);
        EXPECT_EQ(log.at(log.size() - 2),
                  QStringLiteral("Connected: mock://demo"));
        EXPECT_EQ(log.last(),
                  QStringLiteral("Session: mock transport; profile mock"));
        EXPECT_TRUE(bridge.adapterVersions().isEmpty())
            << "no adapter, nothing to keep";
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
}

TEST(BridgeTest, ChannelTextSaysEachSessionStateAndWhatTheEcuDropped)
{
    {
        ecuio_channel_support_t s{};
        s.rx_id = 0x7E8;
        s.session_state = ECUIO_SESSION_STATE_REFUSED;
        s.session_nrc = 0x12;
        EXPECT_TRUE(SessionBridge::channelSessionText(s).isEmpty());
        s.session_asked = 0x03;
        s.session = 0x01;
        EXPECT_EQ(SessionBridge::channelSessionText(s).toStdString(),
                  "ECU 0x7E8: refused the extended session (sub function not "
                  "supported, 7F 10 12): reading in the default session");
        s.session_nrc = 0x99;
        EXPECT_EQ(
            SessionBridge::channelSessionText(s).toStdString(),
            "ECU 0x7E8: refused the extended session (7F 10 99): reading in "
            "the default session");
        s.session_state = ECUIO_SESSION_STATE_NOT_ASKED;
        EXPECT_TRUE(SessionBridge::channelSessionText(s).isEmpty());
        s.session_state = ECUIO_SESSION_STATE_ENTERING;
        EXPECT_TRUE(SessionBridge::channelSessionText(s).isEmpty());
        s.session_state = ECUIO_SESSION_STATE_ENTERED;
        s.session = 0x03;
        s.session_nrc = 0;
        s.session_entries = 1;
        EXPECT_EQ(SessionBridge::channelSessionText(s).toStdString(),
                  "ECU 0x7E8: reading in the extended session (50 03)");
        s.session_entries = 2;
        s.session_lost = 1;
        EXPECT_EQ(SessionBridge::channelSessionText(s).toStdString(),
                  "ECU 0x7E8: left the extended session and entered it again "
                  "(1 time so far)");
        s.session_lost = 2;
        EXPECT_EQ(SessionBridge::channelSessionText(s).toStdString(),
                  "ECU 0x7E8: left the extended session and entered it again "
                  "(2 times so far)");
        s.session_state = ECUIO_SESSION_STATE_UNANSWERED;
        s.session = 0x01;
        EXPECT_EQ(
            SessionBridge::channelSessionText(s).toStdString(),
            "ECU 0x7E8: no answer to 10 03: reading in the default session, "
            "asked again when the link recovers");
        s.session_state = ECUIO_SESSION_STATE_ABANDONED;
        s.session_nrc = 0x7F;
        EXPECT_EQ(SessionBridge::channelSessionText(s).toStdString(),
                  "ECU 0x7E8: kept leaving the extended session "
                  "(service not supported in active session, code 7F, 3 times "
                  "within 60 s): "
                  "reading in the default session");
        s.session_state = 9;
        EXPECT_TRUE(SessionBridge::channelSessionText(s).isEmpty());

        ecuio_channel_support_t r{};
        r.rx_id = 0x7E9;
        r.session_asked = 0x03;
        EXPECT_TRUE(SessionBridge::sessionReturnedText(r).isEmpty());
        r.session_entries = 1;
        EXPECT_EQ(SessionBridge::sessionReturnedText(r).toStdString(),
                  "ECU 0x7E9: returning to the default session (10 01)");
        r.session_asked = 0;
        EXPECT_TRUE(SessionBridge::sessionReturnedText(r).isEmpty());

        ecuio_channel_support_t u{};
        u.rx_id = 0x7E8;
        u.requests = 1;
        u.dropped = 1;
        u.dropped_list[0] = {
            {0x22, 0xD8, 0x01}, 3, ECUIO_DROP_ACCESS, 0x33, {0, 0}};
        EXPECT_EQ(
            SessionBridge::channelSupportText(u).toStdString(),
            "ECU 0x7E8: 1 request, 1 dropped: 22 D8 01 (needs security access "
            "or another session: 7F 22 33)");
        u.session_asked = 0x03;
        u.session = 0x03;
        EXPECT_EQ(
            SessionBridge::channelSupportText(u).toStdString(),
            "ECU 0x7E8: 1 request, 1 dropped: 22 D8 01 (needs security access, "
            "or a session Havne doesn't enter: 7F 22 33); extended session");
        u.session = 0x01;
        EXPECT_EQ(
            SessionBridge::channelSupportText(u).toStdString(),
            "ECU 0x7E8: 1 request, 1 dropped: 22 D8 01 (needs security access "
            "or another session: 7F 22 33); default session");
    }
    {
        ecuio_channel_support_t car{};
        car.flags = ECUIO_SUPPORT_PROBED;
        car.rx_id = 0x7E8;
        car.requests = 10;
        car.ranges = 0x7;
        car.pids_supported = 44;
        car.pids_through = 0x60;
        car.dropped = 1;
        car.dropped_list[0] = {
            {0x01, 0x5C, 0x00}, 2, ECUIO_DROP_BITMAP, 0, {0, 0}};
        EXPECT_EQ(
            SessionBridge::channelSupportText(car).toStdString(),
            "ECU 0x7E8: supports 44 PIDs up to 0x60, no answer past that; "
            "10 requests, 1 dropped: 01 5C (not in its supported PIDs)");

        ecuio_channel_support_t later = car;
        later.dropped_list[0].reason = 99;
        EXPECT_EQ(
            SessionBridge::channelSupportText(later).toStdString(),
            "ECU 0x7E8: supports 44 PIDs up to 0x60, no answer past that; "
            "10 requests, 1 dropped: 01 5C (reason 99)");

        ecuio_channel_support_t all{};
        all.flags = ECUIO_SUPPORT_PROBED | ECUIO_SUPPORT_COMPLETE;
        all.rx_id = 0x18DAF110;
        all.requests = 1;
        all.ranges = 0x1;
        all.pids_supported = 2;
        all.pids_through = 0x20;
        EXPECT_EQ(SessionBridge::channelSupportText(all).toStdString(),
                  "ECU 0x18DAF110: supports 2 PIDs; 1 request, none dropped");

        ecuio_channel_support_t packed = all;
        packed.flags |= ECUIO_SUPPORT_PACKED;
        EXPECT_EQ(SessionBridge::channelSupportText(packed).toStdString(),
                  "ECU 0x18DAF110: supports 2 PIDs; 1 request, none dropped; "
                  "several PIDs per request");
        packed.flags |= ECUIO_SUPPORT_UNPACKED;
        EXPECT_EQ(SessionBridge::channelSupportText(packed).toStdString(),
                  "ECU 0x18DAF110: supports 2 PIDs; 1 request, none dropped; "
                  "one PID per request, several went unanswered");

        ecuio_channel_support_t part = all;
        part.flags = ECUIO_SUPPORT_PROBED;
        part.ranges = 0;
        part.pids_supported = 0;
        part.pids_through = 0;
        EXPECT_EQ(SessionBridge::channelSupportText(part).toStdString(),
                  "ECU 0x18DAF110: no answer to the supported-PID query; "
                  "1 request, none dropped");

        ecuio_channel_support_t dids{};
        dids.rx_id = 0x7E9;
        dids.requests = 12;
        dids.dropped = 10;
        dids.dropped_list[0] = {
            {0x22, 0x1E, 0x1D}, 3, ECUIO_DROP_NOT_SUPPORTED, 0x31, {0, 0}};
        dids.dropped_list[1] = {
            {0x22, 0x1E, 0x1E}, 3, ECUIO_DROP_ACCESS, 0x33, {0, 0}};
        for (int i = 2; i < ECUIO_SUPPORT_MAX_DROPPED; ++i) {
            dids.dropped_list[i] = {{0x22, 0x40, static_cast<uint8_t>(i)},
                                    3,
                                    ECUIO_DROP_SERVICE,
                                    0x11,
                                    {0, 0}};
        }
        EXPECT_EQ(
            SessionBridge::channelSupportText(dids).toStdString(),
            "ECU 0x7E9: 12 requests, 10 dropped: "
            "22 1E 1D (not supported: 7F 22 31), "
            "22 1E 1E (needs security access or another session: 7F 22 33), "
            "22 40 02 (service not supported: 7F 22 11), "
            "22 40 03 (service not supported: 7F 22 11), "
            "22 40 04 (service not supported: 7F 22 11), "
            "22 40 05 (service not supported: 7F 22 11), "
            "22 40 06 (service not supported: 7F 22 11), "
            "22 40 07 (service not supported: 7F 22 11), and 2 more");

        ecuio_channel_support_t scan{};
        scan.flags = ECUIO_SUPPORT_SCAN_COMPLETE;
        scan.rx_id = 0x7E8;
        scan.requests = 1;
        scan.scan_total = 9;
        scan.scan_done = 9;
        scan.scan_found = 1;
        scan.scan_refused = 8;
        scan.scan_polled = 1;
        EXPECT_EQ(SessionBridge::channelSupportText(scan).toStdString(),
                  "ECU 0x7E8: 1 request, none dropped; scan: 9 DIDs, 1 found, "
                  "8 refused");

        ecuio_channel_support_t running{};
        running.rx_id = 0x7E9;
        running.requests = 128;
        running.scan_total = 256;
        running.scan_done = 250;
        running.scan_found = 130;
        running.scan_refused = 120;
        running.scan_polled = 128;
        EXPECT_EQ(SessionBridge::channelSupportText(running).toStdString(),
                  "ECU 0x7E9: 128 requests, none dropped; "
                  "scan: 256 DIDs, 130 found (128 polled), 120 refused, 6 "
                  "unanswered");
    }
}

TEST(BridgeTest, LinkStateMapsEveryPublishedCode)
{
    EXPECT_EQ(SessionBridge::linkStateForError(ECUIO_OK), QStringLiteral("ok"));
    EXPECT_EQ(SessionBridge::linkStateForError(ECUIO_ERR_VEHICLE_TIMEOUT), QStringLiteral("quiet"));
    EXPECT_EQ(SessionBridge::linkStateForError(ECUIO_ERR_VEHICLE_TIMEOUT, true),
              QStringLiteral("refused"));
    EXPECT_EQ(SessionBridge::linkStateForError(ECUIO_ERR_REQUEST_FAILED), QStringLiteral("requests"));
    ecuio_channel_support_t some[2] = {};
    const auto left = [&] {
        return SessionBridge::nothingLeftAfterRefusals(some, 2);
    };
    EXPECT_FALSE(left()) << "no request at all";
    some[0].requests = some[0].dropped = 2;
    some[0].dropped_list[0].reason = ECUIO_DROP_NOT_SUPPORTED;
    some[1].requests = 1;
    EXPECT_FALSE(left());
    some[1].dropped = 1;
    EXPECT_TRUE(left());
    some[0].dropped_list[0].reason = ECUIO_DROP_BITMAP;
    EXPECT_FALSE(left()) << "a bitmap drop is no refusal";
    some[0].dropped_list[0].reason = ECUIO_DROP_ACCESS;
    some[1].open_reasons = ECUIO_MODULE_REASON_VISIT;
    EXPECT_FALSE(left()) << "a visit is still asking";
    some[1].open_reasons = 0;
    some[1].flags = ECUIO_SUPPORT_CONVERSATION;
    EXPECT_FALSE(left());
    EXPECT_EQ(SessionBridge::linkStateForError(ECUIO_ERR_TRANSPORT_HARD_FAILURE), QStringLiteral("fault"));
    EXPECT_EQ(SessionBridge::linkStateForError(ECUIO_ERR_RECORDING_CHANGED), QStringLiteral("stopped"));
    EXPECT_EQ(SessionBridge::linkStateForError(static_cast<ecuio_status_t>(999)), QStringLiteral("degraded"));
}

TEST(BridgeTest, AConnectAppliesItsStateBeforeAHandlerCanDisconnect)
{
    SessionBridge bridge;
    ASSERT_TRUE(connectNow(bridge, QStringLiteral("mock://demo")).isEmpty());
    ASSERT_TRUE(
        spinUntil([&]() { return !bridge.diagnostics().isEmpty(); }, 2000));
    ASSERT_TRUE(disconnectAndWait(bridge));
    ASSERT_FALSE(bridge.diagnostics().isEmpty());

    qsizetype rowsOfTheLastSession = -1;
    QObject::connect(&bridge, &SessionBridge::connectedChanged,
                     [&](bool connected) {
                         if (connected && rowsOfTheLastSession < 0) {
                             rowsOfTheLastSession = bridge.diagnostics().size();
                             bridge.disconnectSession();
                         }
                     });
    EXPECT_TRUE(connectNow(bridge, QStringLiteral("mock://demo")).isEmpty());
    EXPECT_EQ(rowsOfTheLastSession, 0)
        << "the handler ran before the connect's state was whole";
    EXPECT_FALSE(bridge.connected());
    ASSERT_TRUE(spinUntil([&]() { return !bridge.disconnecting(); }, 5000, 10));
}

TEST(BridgeTest, AConnectStopsAnnouncingOnceAnEarlierHandlerDisconnects)
{
    SessionBridge bridge;
    bool disconnected = false;
    int connectedTrue = 0;
    int connectedLines = 0;
    QObject::connect(&bridge, &SessionBridge::currentUriChanged, [&]() {
        if (bridge.connected() && !disconnected) {
            disconnected = true;
            bridge.disconnectSession();
        }
    });
    QObject::connect(&bridge, &SessionBridge::connectedChanged,
                     [&](bool connected) { connectedTrue += connected ? 1 : 0; });
    QObject::connect(&bridge, &SessionBridge::logMessage,
                     [&](const QString& line) {
                         connectedLines +=
                             line.startsWith(QStringLiteral("Connected:")) ? 1 : 0;
                     });
    EXPECT_TRUE(connectNow(bridge, QStringLiteral("mock://demo")).isEmpty());
    EXPECT_TRUE(disconnected);
    EXPECT_EQ(connectedTrue, 0);
    EXPECT_EQ(connectedLines, 0);
    EXPECT_FALSE(bridge.connected());
    ASSERT_TRUE(spinUntil([&]() { return !bridge.disconnecting(); }, 5000, 10));
}
