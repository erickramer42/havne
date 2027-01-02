#include "test_bridge_fake_support.h"
#ifdef _WIN32

namespace {
const char kRoomFile[] =
    R"({"havne_signals":1,"name":"Room","source":{"name":"t"},"ecus":[)"
    R"({"id":"m1","rx":"7E9","name":"M1"},{"id":"m2","rx":"7EA","name":"M2"},)"
    R"({"id":"m3","rx":"7EB","name":"M3"},{"id":"door","rx":"7EC"},)"
    R"({"id":"m5","rx":"7ED","name":"M5"},{"id":"m6","rx":"7EE","name":"M6"}],)"
    R"("signals":[)"
    R"({"key":"s1","name":"N s1","ecu":"m1","read":{"service":"22","number":"1000"},"field":{"byte":0},"plot":1},)"
    R"({"key":"s1b","name":"N s1b","ecu":"m1","read":{"service":"22","number":"1009"},"field":{"byte":0}},)"
    R"({"key":"s2","name":"N s2","ecu":"m2","read":{"service":"22","number":"1001"},"field":{"byte":0},"plot":2},)"
    R"({"key":"s2b","name":"N s2b","ecu":"m2","read":{"service":"22","number":"1007"},"field":{"byte":0}},)"
    R"({"key":"s3","name":"N s3","ecu":"m3","read":{"service":"22","number":"1002"},"field":{"byte":0},"plot":3},)"
    R"({"key":"s3b","name":"N s3b","ecu":"m3","read":{"service":"22","number":"1006"},"field":{"byte":0}},)"
    R"({"key":"s4","name":"N s4","ecu":"door","read":{"service":"22","number":"1003"},"field":{"byte":0}},)"
    R"({"key":"s5","name":"N s5","ecu":"m5","read":{"service":"22","number":"1004"},"field":{"byte":0}},)"
    R"({"key":"s5b","name":"N s5b","ecu":"m5","read":{"service":"22","number":"1008"},"field":{"byte":0}}]})";
const char kRoomDids[] =
    "7E9:1000=11;7E9:1009=19;7EA:1001=12;7EA:1007=17;7EB:1002=13;"
    "7EB:1006=16;7EC:1003=14;7ED:1004=15;7ED:1008=18";
const QStringList kKeys{"s1",  "s1b", "s2", "s2b", "s3",
                        "s3b", "s4",  "s5", "s5b"};

class EnvScope
{
public:
    EnvScope(const char* name, const char* value)
        : m_name(name), m_before(qgetenv(name)),
          m_had(qEnvironmentVariableIsSet(name))
    {
        qputenv(name, value);
    }
    ~EnvScope()
    {
        if (m_had) {
            qputenv(m_name, m_before);
        } else {
            qunsetenv(m_name);
        }
    }
    EnvScope(const EnvScope&) = delete;
    EnvScope& operator=(const EnvScope&) = delete;

private:
    const char* m_name;
    QByteArray m_before;
    bool m_had;
};

struct RoomCase {
    SettingsDirScope dir;
    FakeHooks hooks;
    EnvScope dids{"ECUIO_FAKE_MODULE_DIDS", kRoomDids};
    FakeEnvArm gating{"ECUIO_FAKE_FILTER_GATING", "1"};
    FakeEnvArm max;
    SessionBridge bridge;
    QStringList log;

    explicit RoomCase(const char* filterMax)
        : max("ECUIO_FAKE_FILTER_MAX", filterMax)
    {
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [this](const QString& l) { log << l; });
    }
    ~RoomCase()
    {
        disconnectAndWait(bridge);
        removeEveryPlugin(bridge);
    }

    bool connect()
    {
        const QVariantMap kept =
            bridge.keepSignalText(QString::fromUtf8(kRoomFile), {}, {}, {});
        const QString profile =
            kept.value(QStringLiteral("profiles")).toStringList().value(0);
        const QString err = connectNow(
            bridge,
            QStringLiteral("j2534://%1?profile=%2&identify=0&diagnose=0")
                .arg(QString::fromUtf8(FAKE_J2534_DLL_PATH), profile));
        EXPECT_TRUE(err.isEmpty()) << err.toStdString();
        return err.isEmpty();
    }
    int row(const QString& key) const
    {
        return static_cast<int>(kKeys.indexOf(key));
    }
    QString why(const QString& key) const
    {
        SignalListModel* m = bridge.signalModel();
        return m->data(m->index(row(key)), SignalListModel::UnaskedWhyRole)
            .toString();
    }
    void tick(const QString& key)
    {
        bridge.signalModel()->toggleSubscribed(row(key));
    }
    QStringList noRoom(const QVariantMap& r) const
    {
        QStringList names;
        for (const QVariant& m : r.value(QStringLiteral("noRoom")).toList()) {
            names << m.toMap().value(QStringLiteral("name")).toString();
        }
        return names;
    }
    QVariantMap waitNoRoom(int count, const QVariantList& pages = {})
    {
        QVariantMap r;
        spinUntil(
            [&] {
                r = bridge.roomHolders(pages);
                return noRoom(r).size() == count;
            },
            8000);
        return r;
    }
};

const QVariantList kPages{
    QVariantMap{{QStringLiteral("name"), QStringLiteral("Track")},
                {QStringLiteral("cells"),
                 QVariantList{QStringList{QStringLiteral("key:s5")}}}},
    QVariantMap{{QStringLiteral("name"), QStringLiteral("Home")},
                {QStringLiteral("cells"),
                 QVariantList{QStringList{QStringLiteral("key:s5")},
                              QStringList{QStringLiteral("key:s5b")},
                              QStringList{QStringLiteral("key:s2b")},
                              QStringList{QStringLiteral("key:s1b")}}}}};

void fourHeldAndDoorWaiting(RoomCase& t)
{
    ASSERT_TRUE(t.connect());
    t.tick(QStringLiteral("s5"));
    t.tick(QStringLiteral("s1b"));
    ASSERT_TRUE(spinUntil(
        [&] { return t.bridge.roomHolders({}).value("budget").toInt() == 4; },
        8000));
    t.tick(QStringLiteral("s4"));
    ASSERT_EQ(t.noRoom(t.waitNoRoom(1)), QStringList{QStringLiteral("DOOR")});
}

} // namespace

TEST(BridgeTest, NoRoomNamesTheModuleByNameInTheWordsTheLogAndTheSupportText)
{
    {
        RoomCase t("4");
        ASSERT_NO_FATAL_FAILURE(fourHeldAndDoorWaiting(t));
        const QString words = t.bridge.roomHolders(kPages)
                                  .value(QStringLiteral("words"))
                                  .toString();
        EXPECT_TRUE(words.startsWith(QStringLiteral("DOOR isn't read")))
            << words.toStdString();
        EXPECT_FALSE(words.contains(QStringLiteral("7E4")))
            << "never the request ID";
        EXPECT_EQ(t.why(QStringLiteral("s4")).toStdString(), "room");
        EXPECT_EQ(t.bridge.signalModel()->noRoomNames(),
                  QStringList{QStringLiteral("DOOR's N s4")});
    }
    {
        RoomCase t("4");
        ScratchDir root;
        t.bridge.setRecordingsRootForTesting(root.path());
        ASSERT_NO_FATAL_FAILURE(fourHeldAndDoorWaiting(t));
        ASSERT_TRUE(spinUntil(
            [&] { return t.bridge.signalModel()->noRoomCount() == 1; }, 5000));
        ASSERT_TRUE(t.bridge.startLog());
        EXPECT_TRUE(t.log.contains(QStringLiteral(
            "Logging 1 signal the adapter has no room for: DOOR's N s4: their "
            "columns stay empty")))
            << t.log.join(QLatin1Char('\n')).toStdString();
        t.bridge.stopLog();
    }
    {
        ecuio_channel_support_t s{};
        s.rx_id = 0x7EC;
        s.flags = ECUIO_SUPPORT_CLOSED;
        EXPECT_TRUE(SessionBridge::channelSupportText(s).contains(
            QStringLiteral("ECU 0x7EC: closed: nothing read on it; ")));
        s.flags = ECUIO_SUPPORT_NO_ROOM;
        EXPECT_TRUE(SessionBridge::channelSupportText(s).contains(
            QStringLiteral("ECU 0x7EC: no room: every module the adapter "
                           "listens to is in use; ")));
    }
}

#endif

TEST(BridgeTest, AModuleThatNeverAnswersIsNamedAndAModuleStillWaitingIsNot)
{
    const auto expect = [](const char* id, uint8_t state, const char* words) {
        ecuio_session_expected_t e{};
        e.struct_size = sizeof e;
        e.state = state;
        std::strcpy(e.id, id);
        std::strcpy(e.words, words);
        return e;
    };
    const auto report = [](uint32_t rx, uint32_t flags, uint32_t ranges) {
        ecuio_channel_support_t s{};
        s.rx_id = rx;
        s.flags = flags;
        s.ranges = ranges;
        return s;
    };
    {
        const std::vector<ecuio_session_expected_t> listed{
            expect("pcm", ECUIO_EXPECTED_ANSWERED, ""),
            expect("tcm", ECUIO_EXPECTED_SILENT, "expected at 0x7E9, silent"),
            expect("abs", ECUIO_EXPECTED_WAITING, ""),
            expect("body", ECUIO_EXPECTED_NOT_ASKED,
                   "expected at 0x520, not asked")};
        const ecuio_channel_support_t probed[] = {
            report(0x7E8, ECUIO_SUPPORT_PROBED, 0)};
        EXPECT_EQ(SessionBridge::silentModuleLines(listed, probed, 1, {}),
                  (QStringList{QStringLiteral("tcm: expected at 0x7E9, silent"),
                               QStringLiteral("body: expected at 0x520, not asked")}))
            << "core's words for each; none for the answered or the waiting, "
               "and the list stands in for the support query";
    }
    {
        ecuio_channel_support_t reports[] = {
            report(0x7E8, ECUIO_SUPPORT_PROBED | ECUIO_SUPPORT_COMPLETE, 1),
            report(0x7E9, ECUIO_SUPPORT_PROBED, 0),
            report(0x7EA, 0, 0),
            report(0x7EB, ECUIO_SUPPORT_PROBED | ECUIO_SUPPORT_CLOSED, 0),
            report(0x7EC, ECUIO_SUPPORT_PROBED | ECUIO_SUPPORT_NO_ROOM, 0),
            report(0x7ED, ECUIO_SUPPORT_PROBED, 0),
            report(0x7EE, ECUIO_SUPPORT_PROBED, 0)};
        reports[6].dropped = 1;
        reports[6].dropped_list[0].reason = ECUIO_DROP_SERVICE;
        reports[6].dropped_list[0].nrc = 0x11;
        EXPECT_EQ(
            SessionBridge::silentModuleLines(
                {}, reports, 7,
                {QStringLiteral("Engine"), QStringLiteral("Trans")}),
            (QStringList{
                QStringLiteral("Trans: no answer to the supported-PID query"),
                QStringLiteral("ECU 0x7ED: no answer to the supported-PID "
                               "query")}))
            << "only a module whose first walk ended with no bitmap answered, "
               "not one that refused service 01 (7F 01 11)";
    }
}

#ifdef _WIN32
namespace {
const char kSilentPlugin[] =
    R"({"havne_plugin":4,"id":"silent-car","name":"Silent car","version":"1.0.0",)"
    R"("requires":{"core":"0.1.0"},"source":{"name":"t"},)"
    R"("protocol":"uds","target":"pcm",)"
    R"("ecus":[{"id":"pcm","rx":"7E8"},{"id":"tcm","rx":"7E9"}],)"
    R"("expected":["pcm","tcm"],)"
    R"("variants":[{"id":"base","files":["a.json"]}],"files":{"a.json":)"
    R"({"havne_signals":1,"signals":[)"
    R"({"key":"p","name":"P","ecu":"pcm","read":{"service":"22","number":"1000"},"field":{"byte":0}},)"
    R"({"key":"t","name":"T","ecu":"tcm","read":{"service":"22","number":"1001"},"field":{"byte":0}}]}}})";
}

TEST(BridgeTest, AnExpectedModuleTheEcuNeverAnswersIsSaidSilentAndNeverWhileWaiting)
{
    SettingsDirScope dir;
    FakeHooks hooks;
    EnvScope dids{"ECUIO_FAKE_MODULE_DIDS", "7E8:1000=11;7E9:1001=12"};
    FakeEnvArm absent{"ECUIO_FAKE_ABSENT_ECU", "7E9"};
    SessionBridge bridge;
    QTemporaryDir from;
    QStringList seen;
    QObject::connect(&bridge, &SessionBridge::silentModulesChanged, [&] {
        seen << bridge.silentModules().join(QLatin1Char('|'));
    });
    const QVariantMap r = bridge.readImport(writeScratch(
        from.path(), "silent.havne-plugin.json", QByteArray(kSilentPlugin)));
    ASSERT_TRUE(r.value(QStringLiteral("ok")).toBool())
        << r.value(QStringLiteral("words")).toString().toStdString();
    const QString err = connectNow(
        bridge, QStringLiteral("j2534://%1?profile=plugin.silent-car.base")
                    .arg(QString::fromUtf8(FAKE_J2534_DLL_PATH)));
    ASSERT_TRUE(err.isEmpty()) << err.toStdString();
    EXPECT_TRUE(bridge.silentModules().isEmpty())
        << "nothing said before the ECU has had its turn";
    ASSERT_TRUE(spinUntil([&] { return !bridge.silentModules().isEmpty(); },
                          15000))
        << seen.join(QLatin1Char('\n')).toStdString();
    EXPECT_EQ(bridge.silentModules(),
              QStringList{QStringLiteral("tcm: expected at 0x7E9, silent")});
    for (const QString& s : seen) {
        EXPECT_TRUE(s.isEmpty() || s == QStringLiteral("tcm: expected at 0x7E9, silent"))
            << s.toStdString() << ": the module that answers is never named";
    }
    ASSERT_TRUE(disconnectAndWait(bridge));
    EXPECT_TRUE(bridge.silentModules().isEmpty())
        << "no module is silent once the session is gone";
    EXPECT_EQ(seen.last(), QString())
        << "and the change is announced";
    removeEveryPlugin(bridge);
}

TEST(BridgeTest, AModuleWithNoSupportedPidAnswerIsNamedWhenNothingIsExpected)
{
    SettingsDirScope dir;
    FakeHooks hooks;
    EnvScope dids{"ECUIO_FAKE_MODULE_DIDS", "7E8:1000=11;7E9:1001=12"};
    FakeEnvArm absent{"ECUIO_FAKE_ABSENT_ECU", "7E9"};
    SessionBridge bridge;
    QTemporaryDir from;
    QStringList seen;
    QObject::connect(&bridge, &SessionBridge::silentModulesChanged, [&] {
        seen << bridge.silentModules().join(QLatin1Char('|'));
    });
    QByteArray noExpected(kSilentPlugin);
    noExpected.replace(R"("expected":["pcm","tcm"],)", "");
    noExpected.replace(R"("service":"22","number":"1000")",
                       R"("service":"01","number":"0C")");
    noExpected.replace(R"("service":"22","number":"1001")",
                       R"("service":"01","number":"0D")");
    ASSERT_FALSE(noExpected.contains("expected"));
    ASSERT_FALSE(noExpected.contains(R"("service":"22")"));
    const QVariantMap r = bridge.readImport(
        writeScratch(from.path(), "silent.havne-plugin.json", noExpected));
    ASSERT_TRUE(r.value(QStringLiteral("ok")).toBool())
        << r.value(QStringLiteral("words")).toString().toStdString();
    const QString err = connectNow(
        bridge, QStringLiteral("j2534://%1?profile=plugin.silent-car.base")
                    .arg(QString::fromUtf8(FAKE_J2534_DLL_PATH)));
    ASSERT_TRUE(err.isEmpty()) << err.toStdString();
    EXPECT_TRUE(bridge.silentModules().isEmpty())
        << "nothing said before the support query has been walked";
    ASSERT_TRUE(spinUntil([&] { return !bridge.silentModules().isEmpty(); },
                          15000))
        << seen.join(QLatin1Char('\n')).toStdString();
    const QString said =
        QStringLiteral("TCM: no answer to the supported-PID query");
    EXPECT_EQ(bridge.silentModules(), QStringList{said});
    for (const QString& s : seen) {
        EXPECT_TRUE(s.isEmpty() || s == said)
            << s.toStdString() << ": the module that answers is never named";
    }
    ASSERT_TRUE(disconnectAndWait(bridge));
    removeEveryPlugin(bridge);
}
#endif
