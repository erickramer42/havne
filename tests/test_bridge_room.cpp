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
        const QString err = bridge.connectSession(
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
    QStringList freeable(const QVariantMap& r) const
    {
        QStringList names;
        for (const QVariant& m : r.value(QStringLiteral("freeable")).toList()) {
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

#endif // _WIN32
