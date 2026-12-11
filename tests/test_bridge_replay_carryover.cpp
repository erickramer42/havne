
#include "test_bridge_replay_support.h"

namespace {
struct ScratchSettings {
    QTemporaryDir dir;
    ScratchSettings()
    {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                           dir.path());
    }
    ~ScratchSettings() { QSettings::setDefaultFormat(QSettings::NativeFormat); }
};

QVariant storedValue(const char* org, const char* app, const char* key)
{
    QSettings store(QSettings::IniFormat, QSettings::UserScope,
                    QString::fromUtf8(org), QString::fromUtf8(app));
    return store.value(QString::fromUtf8(key));
}

void storeValue(const char* org, const char* app, const char* key,
                const QVariant& value)
{
    QSettings store(QSettings::IniFormat, QSettings::UserScope,
                    QString::fromUtf8(org), QString::fromUtf8(app));
    store.setValue(QString::fromUtf8(key), value);
}

} // namespace

TEST(BridgeTest, TheEarlierNamesPreferencesAreCopiedOnceAndItsRecordingsListed)
{
    {
        ScratchSettings scratch;
        ASSERT_TRUE(scratch.dir.isValid());
        storeValue("Old", "Old", "ui/zoom", 1.25);
        storeValue("Old", "Old", "session/uri", QStringLiteral("mock://demo"));
        storeValue("Old", "Old", "vehicles/document",
                   QStringLiteral("{\"list\":[]}"));

        EXPECT_EQ(
            carryOverSettings(QStringLiteral("Old"), QStringLiteral("Old"),
                              QStringLiteral("New"), QStringLiteral("New")),
            3);
        EXPECT_EQ(storedValue("New", "New", "ui/zoom").toDouble(), 1.25);
        EXPECT_EQ(storedValue("New", "New", "session/uri").toString(),
                  QStringLiteral("mock://demo"));
        EXPECT_EQ(storedValue("New", "New", "vehicles/document").toString(),
                  QStringLiteral("{\"list\":[]}"));

        storeValue("Old", "Old", "ui/zoom", 2.0);
        EXPECT_EQ(
            carryOverSettings(QStringLiteral("Old"), QStringLiteral("Old"),
                              QStringLiteral("New"), QStringLiteral("New")),
            0);
        EXPECT_EQ(storedValue("New", "New", "ui/zoom").toDouble(), 1.25);
        EXPECT_EQ(storedValue("Old", "Old", "session/uri").toString(),
                  QStringLiteral("mock://demo"));
    }
    {
        QTemporaryDir current;
        QTemporaryDir earlier;
        ASSERT_TRUE(current.isValid());
        ASSERT_TRUE(earlier.isValid());
        const auto make = [](const QTemporaryDir& root, const char* name) {
            const QString dir =
                root.path() + QLatin1Char('/') + QString::fromUtf8(name);
            ASSERT_TRUE(QDir().mkpath(dir));
            QFile frames(dir + QStringLiteral("/frames.csv"));
            ASSERT_TRUE(frames.open(QIODevice::WriteOnly));
        };
        make(current, "20261029-090000");
        make(earlier, "20261028-100000");
        make(earlier, "20261030-080000 Weekend car");

        RootedBridge bridge(current);
        bridge.setEarlierRecordingsRootForTesting(earlier.path());
        const QVariantList rows = bridge.recentRecordings(10);
        ASSERT_EQ(rows.size(), 3) << "both folders are read";
        const auto uri = [&rows](int i) {
            return rows.at(i)
                .toMap()
                .value(QStringLiteral("uri"))
                .toString()
                .toStdString();
        };
        EXPECT_EQ(uri(0), "replay://" + earlier.path().toStdString() +
                              "/20261030-080000 Weekend car?profile=raw");
        EXPECT_EQ(uri(1), "replay://" + current.path().toStdString() +
                              "/20261029-090000?profile=raw");
        EXPECT_EQ(uri(2), "replay://" + earlier.path().toStdString() +
                              "/20261028-100000?profile=raw");
        EXPECT_EQ(bridge.recentRecordings(2).size(), 2)
            << "the limit spans both";
    }
}

TEST(BridgeTest, CarryOverNeverWritesOverAStoreThatHasPreferences)
{
    ScratchSettings scratch;
    ASSERT_TRUE(scratch.dir.isValid());
    storeValue("Old", "Old", "ui/zoom", 1.25);
    storeValue("Old", "Old", "session/uri", QStringLiteral("mock://demo"));
    storeValue("New", "New", "ui/zoom", 1.5);

    EXPECT_EQ(carryOverSettings(QStringLiteral("Old"), QStringLiteral("Old"),
                                QStringLiteral("New"), QStringLiteral("New")),
              0);
    EXPECT_EQ(storedValue("New", "New", "ui/zoom").toDouble(), 1.5);
    EXPECT_FALSE(storedValue("New", "New", "session/uri").isValid());

    EXPECT_EQ(carryOverSettings(QStringLiteral("Old"), QStringLiteral("Old"),
                                QStringLiteral("Old"), QStringLiteral("Old")),
              0);
    EXPECT_EQ(carryOverSettings(QStringLiteral("None"), QStringLiteral("None"),
                                QStringLiteral("Empty"), QStringLiteral("Empty")),
              0);
}

TEST(BridgeTest, AReplayDecodesUnderTheRecordingsOwnProfileAndSignalFile)
{
    {
        QTemporaryDir first, second;
        ASSERT_TRUE(first.isValid() && second.isValid());
        SessionBridge bridge;
        bridge.setRecording(true);
        bridge.setRecordingsRootForTesting(first.path());
        ASSERT_TRUE(
            bridge
                .connectSession(QStringLiteral(
                    "mock://recent?profile=uds-generic&did=F190:text,1E1C:u16"))
                .isEmpty());
        ASSERT_TRUE(
            spinUntil([&bridge]() { return bridge.frameCount() > 3; }, 10000));
        ASSERT_TRUE(disconnectAndWait(bridge));

        const QVariantList rows = bridge.recentRecordings(5);
        ASSERT_EQ(rows.size(), 1);
        const QString uri =
            rows.first().toMap().value(QStringLiteral("uri")).toString();
        EXPECT_TRUE(uri.endsWith(
            QStringLiteral("?profile=uds-generic&did=F190:text,1E1C:u16")))
            << uri.toStdString();

        LogTap log(bridge);
        bridge.setRecordingsRootForTesting(second.path());
        ASSERT_EQ(bridge.connectSession(uri), QString());
        EXPECT_TRUE(std::any_of(log.cbegin(), log.cend(), [](const QString& l) {
            return l.startsWith(
                       QStringLiteral("Session: replay of a recording")) &&
                   l.endsWith(QStringLiteral("; profile uds-generic"));
        })) << log.join(QLatin1Char('\n')).toStdString();
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
    {
        const QString dots = QString(QChar(0x2026));
        EXPECT_EQ(SessionBridge::uriLabelFor(QStringLiteral(
                      "replay://C:/Users/me/Documents/Havne/"
                      "recordings/20261025-165100?profile=obd2")),
                  QStringLiteral("replay://") + dots +
                      QStringLiteral("/20261025-165100?profile=obd2"));
        EXPECT_EQ(
            SessionBridge::uriLabelFor(QStringLiteral(
                "replay://"
                "C:\\Users\\me\\recordings\\20261025-165100\\frames.csv")),
            QStringLiteral("replay://") + dots +
                QStringLiteral("/20261025-165100\\frames.csv"));
        EXPECT_EQ(SessionBridge::uriLabelFor(
                      QStringLiteral("replay:///home/me/rec/20261025-165100/")),
                  QStringLiteral("replay://") + dots +
                      QStringLiteral("/20261025-165100"));
        for (const char* uri :
             {"replay://", "replay://?speed=max", "replay://frames.csv"}) {
            EXPECT_EQ(SessionBridge::uriLabelFor(QString::fromLatin1(uri)),
                      QString::fromLatin1(uri));
        }
    }
    {
        SettingsDirScope dir;
        ScratchDir root;
        SessionBridge bridge;
        LogTap log(bridge);
        const QByteArray v1 = signalFile(QStringLiteral("Recorded"));
        const QString folder = recordWithSignalFile(bridge, root.path(), v1);
        ASSERT_FALSE(folder.isEmpty());
        const QByteArray copy =
            readFile(folder + QStringLiteral("/signals.json"));
        ASSERT_FALSE(copy.isEmpty());
        const QString own = QStringLiteral("rec.") + sha256Of(copy).left(16);

        ASSERT_TRUE(registered("plugin.recorded.base"));
        ASSERT_TRUE(replayFolder(bridge, folder).isEmpty());
        EXPECT_TRUE(bridge.currentUri().endsWith(
            QStringLiteral("?speed=max&profile=") + own))
            << bridge.currentUri().toStdString();
        EXPECT_TRUE(registered(own.toUtf8().constData()));
        EXPECT_TRUE(log.contains(
            QStringLiteral("Replay: decoding with the recording's own "
                           "signal file, Recorded (") +
            own + QLatin1Char(')')))
            << log.join(QLatin1Char('\n')).toStdString();
        ASSERT_TRUE(disconnectAndWait(bridge));

        EXPECT_EQ(removeEveryPlugin(bridge), 1);
        ASSERT_FALSE(registered("plugin.recorded.base"));
        ScratchDir again;
        bridge.setRecordingsRootForTesting(again.path());
        bridge.setRecordReplaysForTesting(true);
        bridge.setRecording(true);
        ASSERT_TRUE(replayFolder(bridge, folder).isEmpty());
        EXPECT_TRUE(bridge.currentUri().endsWith(
            QStringLiteral("?speed=max&profile=") + own))
            << bridge.currentUri().toStdString();
        ASSERT_TRUE(disconnectAndWait(bridge));
        const QStringList replayed = recordingFolders(again.path());
        ASSERT_EQ(replayed.size(), 1);
        EXPECT_EQ(readFile(again.path() + QLatin1Char('/') + replayed.first() +
                           QStringLiteral("/signals.json")),
                  copy);

        bridge.setRecording(false);
        const QString err = bridge.connectSession(
            QStringLiteral("replay://") + QDir::fromNativeSeparators(folder) +
            QStringLiteral("?profile=") + own + QStringLiteral("&speed=max"));
        EXPECT_TRUE(err.isEmpty()) << err.toStdString();
        ASSERT_TRUE(disconnectAndWait(bridge));
    }
}
