
#include "test_bridge_fake_support.h"
#include "start_probe_seam.h"
#ifdef _WIN32

namespace {
[[maybe_unused]] ::testing::Environment* const kStartProbeOff =
    ::testing::AddGlobalTestEnvironment(new StartProbeOff);

std::vector<uint8_t> nextPids()
{
    fake_control::reset(fakePage());
    if (!spinUntil([]() { return fake_control::writes(fakePage()) >= 16; },
                   5000, 10)) {
        return {};
    }
    std::vector<uint8_t> pids;
    for (uint32_t i = 0; i < 16; ++i) {
        fake_control::Write w{};
        if (!fake_control::recorded_write(fakePage(), i, &w) || w.size < 6 ||
            w.data[4] != 0x01) {
            return {};
        }
        pids.push_back(w.data[5]);
    }
    return pids;
}

const std::vector<uint8_t> kRankedPids = {0x0C, 0x05, 0x0F, 0x10, 0x5C,
                                          0x0D, 0x04, 0x0E, 0x06, 0x07,
                                          0x0B, 0x42, 0x49, 0x44};

std::vector<uint8_t> rankedAnd(std::initializer_list<uint8_t> more)
{
    std::vector<uint8_t> pids = kRankedPids;
    pids.insert(pids.end(), more.begin(), more.end());
    return pids;
}

bool onlyOf(const std::vector<uint8_t>& pids, const std::vector<uint8_t>& picks)
{
    return !pids.empty() &&
           std::all_of(pids.begin(), pids.end(), [&picks](uint8_t pid) {
               return std::find(picks.begin(), picks.end(), pid) != picks.end();
           });
}

int modelRowOf(SignalListModel* model, uint16_t id)
{
    for (int r = 0; r < model->rowCount(); ++r) {
        if (model->data(model->index(r), SignalListModel::IdRole).toUInt() ==
            id) {
            return r;
        }
    }
    return -1;
}

bool unaskedRow(SignalListModel* model, uint16_t id)
{
    const int row = modelRowOf(model, id);
    return row >= 0 &&
           model->data(model->index(row), SignalListModel::UnaskedRole)
               .toBool();
}

int lineStarting(const QStringList& log, const QString& prefix)
{
    for (int i = 0; i < log.size(); ++i) {
        if (log[i].startsWith(prefix)) {
            return i;
        }
    }
    return -1;
}

QString fakeObd2PickUri()
{
    return QStringLiteral(
               "j2534://%1?profile=obd2&probe=0&identify=0&diagnose=0")
        .arg(QString::fromUtf8(FAKE_J2534_DLL_PATH));
}

const char* const kCarSet = "bridge-car";
const char* const kCarRanked = "bridge-car-ranked";

const ecuio_signal_set_t* rankedCarSet()
{
    static std::vector<ecuio_signal_def_t> defs;
    static ecuio_signal_set_t made = {};
    if (made.count == 0) {
        const ecuio_signal_set_t* base = car_sized::set();
        defs.assign(base->defs, base->defs + base->count);
        for (ecuio_signal_def_t& d : defs) {
            d.plot_rank = 1;
        }
        made = *base;
        made.defs = defs.data();
    }
    return &made;
}

QString carUri(const char* profile)
{
    return QStringLiteral("j2534://%1?profile=%2&identify=0&diagnose=0")
        .arg(QString::fromUtf8(FAKE_J2534_DLL_PATH),
             QString::fromUtf8(profile));
}

const QString kNoneToPick = QStringLiteral(
    "Asking no signal: this profile is asked only what is picked. Tick "
    "signals on Live or place gauges");

bool anyAskedEvery(const QStringList& log)
{
    return std::any_of(log.begin(), log.end(), [](const QString& l) {
        return l.startsWith(QStringLiteral("Asking every"));
    });
}

} // namespace

TEST(BridgeTest, ThePickAsksTheProbesAnswererTheRankedRowsTheGaugesAndTheTicks)
{
    {
        {
            FakeHooks hooks;
            StartProbe probe;
            FakeEnvArm module("ECUIO_FAKE_MODULE_DIDS", "7E9:1003=11");
            ASSERT_EQ(
                ecuio_profile_register(kCarSet, car_sized::set(), nullptr),
                ECUIO_OK);
            {
                SessionBridge bridge;
                LogTap log(bridge);
                ASSERT_TRUE(
                    bridge
                        .connectSession(
                            QStringLiteral("j2534://%1?profile=%2&diagnose=0")
                                .arg(QString::fromUtf8(FAKE_J2534_DLL_PATH),
                                     QString::fromUtf8(kCarSet)))
                        .isEmpty());
                const auto of = [&log](const char* ecu) {
                    return log.filter(QStringLiteral("ECU %1 ").arg(ecu));
                };
                ASSERT_TRUE(
                    spinUntil([&]() { return !of("0x7E8").isEmpty(); }, 8000))
                    << log.join('\n').toStdString();
                QElapsedTimer quiet;
                quiet.start();
                ASSERT_TRUE(
                    spinUntil([&]() { return quiet.elapsed() >= 1000; }, 5000));
                EXPECT_TRUE(of("0x7E9").isEmpty())
                    << log.join('\n').toStdString();

                SignalListModel* model = bridge.signalModel();
                model->toggleSubscribed(
                    modelRowOf(model, car_sized::id_of(car_sized::kMost + 3)));
                EXPECT_TRUE(
                    spinUntil([&]() { return !of("0x7E9").isEmpty(); }, 8000))
                    << "the ticked row opened 7E9: "
                    << log.join('\n').toStdString();
                ASSERT_TRUE(disconnectAndWait(bridge));
            }
            EXPECT_EQ(ecuio_profile_unregister(kCarSet), ECUIO_OK);
        }
        {
            FakeHooks hooks;
            SessionBridge bridge;
            LogTap log(bridge);
            bridge.setPickGauges({QVariant(QStringList{
                QStringLiteral("id:9"), QStringLiteral("id:7006")})});
            ASSERT_TRUE(bridge.connectSession(fakeObd2PickUri()).isEmpty());
            const int session = lineStarting(log, QStringLiteral("Session: "));
            const int asking = lineStarting(log, QStringLiteral("Asking "));
            ASSERT_GE(asking, 0) << log.join('\n').toStdString();
            EXPECT_GT(asking, session);
            EXPECT_TRUE(log[asking].startsWith(QStringLiteral(
                "Asking 15 signals: Engine Load, Coolant Temp, RPM, Vehicle "
                "Speed, "
                "Intake Air Temp, Throttle Position, Battery Voltage")))
                << log[asking].toStdString();
            EXPECT_TRUE(log[asking].endsWith(QStringLiteral(" and 3 more")))
                << log[asking].toStdString();
            ASSERT_TRUE(spinUntil(
                []() { return onlyOf(nextPids(), rankedAnd({0x11})); }, 15000,
                10))
                << "the rotation never kept to the pick";

            SignalListModel* model = bridge.signalModel();
            ASSERT_TRUE(spinUntil(
                [&]() {
                    return unaskedRow(model, ECUIO_OBD2_SIG_FUEL_LEVEL_ID);
                },
                5000))
                << "Fuel Level never read not asked";
            EXPECT_FALSE(unaskedRow(model, ECUIO_OBD2_SIG_THROTTLE_ID));
            EXPECT_FALSE(unaskedRow(model, ECUIO_OBD2_SIG_RPM_ID));
            EXPECT_GT(model->unaskedCount(), 0);

            model->toggleSubscribed(
                modelRowOf(model, ECUIO_OBD2_SIG_FUEL_LEVEL_ID));
            ASSERT_TRUE(spinUntil(
                [&]() {
                    return !unaskedRow(model, ECUIO_OBD2_SIG_FUEL_LEVEL_ID);
                },
                5000))
                << "the tick never asked Fuel Level";
            EXPECT_GE(lineStarting(log, QStringLiteral("Asking 16 signals: ")),
                      0)
                << log.join('\n').toStdString();
            ASSERT_TRUE(spinUntil(
                []() {
                    const std::vector<uint8_t> pids = nextPids();
                    return onlyOf(pids, rankedAnd({0x11, 0x2F})) &&
                           std::find(pids.begin(), pids.end(), 0x2F) !=
                               pids.end();
                },
                15000, 10))
                << "Fuel Level's PID never went out";

            bridge.setPickGauges({});
            ASSERT_TRUE(spinUntil(
                [&]() { return unaskedRow(model, ECUIO_OBD2_SIG_THROTTLE_ID); },
                5000))
                << "Throttle Position stayed asked";
            EXPECT_GE(lineStarting(log, QStringLiteral("Asking 15 signals: ")),
                      0);
            ASSERT_TRUE(disconnectAndWait(bridge));
        }
        {
            FakeHooks hooks;
            ScratchDir root;
            RootedBridge bridge(root);
            bridge.setRecording(true);
            LogTap log(bridge);
            ASSERT_TRUE(bridge.connectSession(fakeObd2PickUri()).isEmpty());
            spinLoop(500);
            SignalListModel* model = bridge.signalModel();
            model->toggleSubscribed(
                modelRowOf(model, ECUIO_OBD2_SIG_FUEL_LEVEL_ID));
            ASSERT_TRUE(spinUntil(
                [&]() {
                    return lineStarting(
                               log, QStringLiteral("Asking 15 signals: ")) >= 0;
                },
                5000))
                << log.join('\n').toStdString();
            ASSERT_TRUE(disconnectAndWait(bridge));
            const QStringList folders = recordingFolders(root.path());
            ASSERT_EQ(folders.size(), 1);
            const QString folder = root.path() + QLatin1Char('/') + folders[0];
            const QByteArray events =
                readFile(folder + QStringLiteral("/events.log"));
            EXPECT_TRUE(events.contains(
                "\npick  7E8:4104:2.0:8,7E8:4105:2.0:8,7E8:410C:2.0:16,"))
                << events.toStdString();
            EXPECT_FALSE(events.contains("\nfocus  ")) << events.toStdString();
            const int change =
                events.indexOf("  pick  15 signals: 7E8:4104:2.0:8,");
            ASSERT_GE(change, 0) << events.toStdString();
            EXPECT_GT(events.indexOf("7E8:412F:2.0:8", change), change);
            EXPECT_FALSE(events.contains("note  Asking "))
                << events.toStdString();
            EXPECT_FALSE(bridge.recordingRow(folder)
                             .value(QStringLiteral("log"))
                             .toBool());
        }
    }
    {
        {
            FakeHooks hooks;
            FakeEnvArm module("ECUIO_FAKE_MODULE_DIDS",
                              "7E8:1007=2A;7E9:1003=11");
            ASSERT_EQ(
                ecuio_profile_register(kCarSet, car_sized::set(), nullptr),
                ECUIO_OK);
            {
                ScratchDir root;
                RootedBridge bridge(root);
                LogTap log(bridge);
                ASSERT_TRUE(bridge.connectSession(carUri(kCarSet)).isEmpty());
                EXPECT_TRUE(log.contains(kNoneToPick))
                    << log.join('\n').toStdString();
                EXPECT_FALSE(anyAskedEvery(log))
                    << log.join('\n').toStdString();
                const auto writes = [] {
                    return fake_control::writes(fakePage());
                };
                const auto stillWrites = [&]() -> uint32_t {
                    uint32_t last = writes();
                    QElapsedTimer still;
                    still.start();
                    const bool quiet = spinUntil(
                        [&]() {
                            if (writes() != last) {
                                last = writes();
                                still.restart();
                            }
                            return still.elapsed() >= 300;
                        },
                        5000, 10);
                    EXPECT_TRUE(quiet) << "the asking never stopped";
                    return last;
                };
                QElapsedTimer quiet;
                quiet.start();
                ASSERT_TRUE(
                    spinUntil([&]() { return quiet.elapsed() >= 400; }, 5000));
                EXPECT_EQ(writes(), 0u) << "nothing is asked before a pick";

                SignalListModel* model = bridge.signalModel();
                const uint16_t picked = car_sized::id_of(7);
                model->toggleSubscribed(modelRowOf(model, picked));
                ASSERT_TRUE(spinUntil(
                    [&]() {
                        return lineStarting(log,
                                            QStringLiteral("Asking 1 signal: "
                                                           "Signal 7")) >= 0;
                    },
                    5000))
                    << log.join('\n').toStdString();
                ASSERT_TRUE(spinUntil([&]() { return writes() >= 4; }, 5000))
                    << "the ticked row is asked";
                fake_control::Write w{};
                ASSERT_TRUE(fake_control::recorded_write(fakePage(), 0, &w));
                EXPECT_EQ(w.size, 7u);
                EXPECT_EQ(w.data[5], 0x10);
                EXPECT_EQ(w.data[6], 0x07);

                model->toggleSubscribed(modelRowOf(model, picked));
                ASSERT_TRUE(spinUntil(
                    [&]() { return log.count(kNoneToPick) == 2; }, 5000))
                    << log.join('\n').toStdString();
                const auto after = stillWrites();
                QElapsedTimer settle;
                settle.start();
                ASSERT_TRUE(
                    spinUntil([&]() { return settle.elapsed() >= 400; }, 5000));
                EXPECT_EQ(writes(), after) << "unticked: the asking stops";

                EXPECT_FALSE(bridge.startLog());
                model->toggleSubscribed(modelRowOf(model, picked));
                ASSERT_TRUE(spinUntil(
                    [&]() { return model->tickedCount() == 1; }, 5000));
                ASSERT_TRUE(bridge.startLog());
                model->toggleSubscribed(modelRowOf(model, picked));
                log.clear();
                bridge.stopLog();
                EXPECT_TRUE(log.contains(kNoneToPick))
                    << log.join('\n').toStdString();
                EXPECT_FALSE(anyAskedEvery(log))
                    << log.join('\n').toStdString();
                const auto afterLog = stillWrites();
                settle.restart();
                ASSERT_TRUE(
                    spinUntil([&]() { return settle.elapsed() >= 400; }, 5000));
                EXPECT_EQ(writes(), afterLog);
                ASSERT_TRUE(disconnectAndWait(bridge));
            }
            EXPECT_EQ(ecuio_profile_unregister(kCarSet), ECUIO_OK);
        }
        {
            FakeHooks hooks;
            FakeEnvArm module("ECUIO_FAKE_MODULE_DIDS",
                              "7E8:1007=2A;7E9:1003=11");
            ASSERT_EQ(
                ecuio_profile_register(kCarRanked, rankedCarSet(), nullptr),
                ECUIO_OK);
            {
                SessionBridge bridge;
                LogTap log(bridge);
                ASSERT_TRUE(
                    bridge.connectSession(carUri(kCarRanked)).isEmpty());
                const int at =
                    lineStarting(log, QStringLiteral("Asking no signal: "));
                ASSERT_GE(at, 0) << log.join('\n').toStdString();
                EXPECT_TRUE(log[at].contains(QStringLiteral(
                    "ask 2048 requests: a session asks 1024 at a time")))
                    << log[at].toStdString();
                EXPECT_FALSE(anyAskedEvery(log))
                    << log.join('\n').toStdString();
                QElapsedTimer quiet;
                quiet.start();
                ASSERT_TRUE(
                    spinUntil([&]() { return quiet.elapsed() >= 400; }, 5000));
                EXPECT_EQ(fake_control::writes(fakePage()), 0u);
                ASSERT_TRUE(disconnectAndWait(bridge));
            }
            EXPECT_EQ(ecuio_profile_unregister(kCarRanked), ECUIO_OK);
        }
    }
}

#endif  // _WIN32
