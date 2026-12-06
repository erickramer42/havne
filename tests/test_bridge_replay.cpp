
#include "test_bridge_replay_support.h"

TEST(BridgeTest, AFaultedReplayFinishesAndRecordsWhatItDelivered)
{
    ScratchDir root;
    SessionBridge bridge;
    bridge.setRecording(true);
    bridge.setRecordReplaysForTesting(true);
    bridge.setRecordingsRootForTesting(root.path());
    LogTap log(bridge);
    const QString uri =
        QStringLiteral("replay://") + QString::fromUtf8(ECUIO_REPLAY_FIXTURES) +
        QStringLiteral("/2026-10-25-engine-start?profile=obd2&speed=100&"
                       "faults=drop:10,overflow:5,corrupt:2,truncate:2,"
                       "stall:1:5&seed=3");
    ASSERT_TRUE(bridge.connectSession(uri).isEmpty());
    const QString finished = QStringLiteral(
        "Replay finished: 7074 frames, faults injected: 735 dropped, 296 lost "
        "to an overflow, 119 corrupted, 109 cut short, 70 held back; the "
        "session stays open");
    ASSERT_TRUE(spinUntil(
        [&log, &finished]() { return log.contains(finished); }, 20000))
        << log.join(QLatin1Char('\n')).toStdString();
    EXPECT_FALSE(log.filter(QStringLiteral("frames over 297.4 s at 100x, with "
                                           "faults injected"))
                     .isEmpty())
        << log.join(QLatin1Char('\n')).toStdString();
    spinLoop(300);
    ASSERT_EQ(bridge.droppedFrames(), 0)
        << "the rows below are whole only without drops";
    const int overflows = bridge.overflowFrames();
    ASSERT_TRUE(disconnectAndWait(bridge));

    const QStringList recorded = recordingFolders(root.path());
    ASSERT_EQ(recorded.size(), 1);
    const QList<QByteArray> rows =
        fileLines(root.path() + QStringLiteral("/") + recorded.first() +
                  QStringLiteral("/frames.csv"));
    ASSERT_EQ(rows.size(), 1 + 6043) << "the header, then each frame delivered";
    int flagged = 0;
    for (qsizetype i = 1; i < rows.size(); ++i) {
        const QList<QByteArray> cols = rows[i].split(',');
        ASSERT_GE(cols.size(), 4) << i;
        bool ok = false;
        const uint32_t flags = cols[3].toUInt(&ok, 0); /* 0x80 */
        ASSERT_TRUE(ok) << cols[3].toStdString();
        flagged += (flags & ECUIO_FRAME_FLAG_OVERFLOW) != 0 ? 1 : 0;
    }
    EXPECT_GT(flagged, 0);
    EXPECT_LE(flagged, 296) << "losses in a row flag one frame";
    EXPECT_EQ(overflows, flagged);
}

TEST(BridgeTest, RecentRecordingsListTheNewestFirstEachRowReadFromItsHeader)
{
    {
        ScratchDir root;
        const auto make = [&root](const char* name, bool log, int marks) {
            const QString dir =
                root.path() + QLatin1Char('/') + QString::fromUtf8(name);
            ASSERT_TRUE(QDir().mkpath(dir));
            QFile frames(dir + QStringLiteral("/frames.csv"));
            ASSERT_TRUE(frames.open(QIODevice::WriteOnly));
            QFile events(dir + QStringLiteral("/events.log"));
            ASSERT_TRUE(events.open(QIODevice::WriteOnly));
            events.write("ecuio session recording, format 2\n"
                         "uri  mock://demo\n"
                         "signal  A,number,km/h,1,1,1\n"
                         "signal  B,number,%,1,2,2\n");
            if (log) {
                events.write("focus  A,B\n");
            }
            events.write("columns  local time, seconds\n\n"
                         "09:00:25.000  +25.500  end  x\n");
            if (marks > 0) {
                QFile m(dir + QStringLiteral("/markers.csv"));
                ASSERT_TRUE(m.open(QIODevice::WriteOnly));
                m.write("host_us,label\n");
                for (int i = 0; i < marks; ++i) {
                    m.write("1000,m\n");
                }
            }
        };
        make("20261110-090000", true, 0);
        make("20261111-090000", false, 2);
        RootedBridge bridge(root);
        const QVariantList rows = bridge.recentRecordings(10);
        ASSERT_EQ(rows.size(), 2);
        const QVariantMap session = rows.at(0).toMap();
        const QVariantMap log = rows.at(1).toMap();
        EXPECT_EQ(session.value(QStringLiteral("durationMs")).toLongLong(),
                  25500);
        EXPECT_EQ(session.value(QStringLiteral("signals")).toInt(), 2);
        EXPECT_FALSE(session.value(QStringLiteral("log")).toBool());
        EXPECT_EQ(session.value(QStringLiteral("marks")).toInt(), 2);
        EXPECT_TRUE(log.value(QStringLiteral("log")).toBool());
        EXPECT_EQ(log.value(QStringLiteral("marks")).toInt(), 0);
    }
    {
        ScratchDir root;
        const QString dir = root.path() + QStringLiteral("/20261113-090000");
        ASSERT_TRUE(QDir().mkpath(dir));
        QFile frames(dir + QStringLiteral("/frames.csv"));
        ASSERT_TRUE(frames.open(QIODevice::WriteOnly));
        QByteArray focus = "focus  ";
        for (int i = 0; focus.size() < 40000; ++i) {
            const QByteArray pad(1 + i % 18, ' ');
            focus += (i == 0 ? "\"" : ",\"") + pad +
                     (i % 2 == 0 ? "columns, x" : "signal  y, z") + "\"";
        }
        for (const int part : {1099, 1100}) {
            int words = 0;
            for (int at = part; at < focus.size(); at += part) {
                const QByteArray rest = focus.mid(at).trimmed();
                words +=
                    rest.startsWith("columns") || rest.startsWith("signal  ");
            }
            EXPECT_GE(words, 2) << part;
        }
        QFile events(dir + QStringLiteral("/events.log"));
        ASSERT_TRUE(events.open(QIODevice::WriteOnly));
        events.write("ecuio session recording, format 3 (ADR-0049)\n"
                     "uri  mock://demo\n" +
                     focus + "\n");
        for (int i = 0; i < 5; ++i) {
            events.write("signal  S" + QByteArray::number(i) +
                         ",number,km/h,1,1,1\n");
        }
        events.write("columns  local time, seconds\n\n"
                     "09:00:25.000  +25.500  end  x\n");
        events.close();
        RootedBridge bridge(root);
        const QVariantList rows = bridge.recentRecordings(10);
        ASSERT_EQ(rows.size(), 1);
        const QVariantMap row = rows.at(0).toMap();
        EXPECT_EQ(row.value(QStringLiteral("signals")).toInt(), 5);
        EXPECT_TRUE(row.value(QStringLiteral("log")).toBool());
    }
    {
        ScratchDir root;
        const auto make = [&root](const char* name, const char* uriLine) {
            const QString dir =
                root.path() + QLatin1Char('/') + QString::fromUtf8(name);
            ASSERT_TRUE(QDir().mkpath(dir));
            QFile frames(dir + QStringLiteral("/frames.csv"));
            ASSERT_TRUE(frames.open(QIODevice::WriteOnly));
            if (uriLine != nullptr) {
                QFile events(dir + QStringLiteral("/events.log"));
                ASSERT_TRUE(events.open(QIODevice::WriteOnly));
                events.write("Havne session recording (ADR-0017)\n"
                             "started  2026-10-28 14:30:12.000 (local time)\n"
                             "core     0.3.2\n");
                events.write(uriLine);
                events.write("\n");
            }
        };
        make("20261027-090000", "uri      mock://demo");
        make("20261028-143012 Daily driver",
             "uri      elm327://192.168.4.1:23?profile=raw&poll=0x0C");
        make("20261028-143012-2 Daily driver", nullptr);
        ASSERT_TRUE(
            QDir().mkpath(root.path() + QStringLiteral("/20261029-080000")))
            << "no frames.csv: not a recording";

        RootedBridge bridge(root);
        const QVariantList rows = bridge.recentRecordings(10);
        ASSERT_EQ(rows.size(), 3);
        const auto field = [&rows](int i, const char* key) {
            return rows.at(i)
                .toMap()
                .value(QString::fromUtf8(key))
                .toString()
                .toStdString();
        };
        const std::string at = "replay://" + root.path().toStdString() + "/";
        EXPECT_EQ(field(0, "title"),
                  "2026-10-28 14:30:12 \xC2\xB7 Daily driver");
        EXPECT_EQ(field(0, "uri"),
                  at + "20261028-143012-2 Daily driver?profile=raw");
        EXPECT_EQ(field(0, "source"), "") << "no events.log";
        EXPECT_EQ(field(0, "folder"), root.path().toStdString() +
                                          "/20261028-143012-2 Daily driver");
        EXPECT_EQ(field(1, "title"),
                  "2026-10-28 14:30:12 \xC2\xB7 Daily driver");
        EXPECT_EQ(field(1, "source"),
                  "elm327://192.168.4.1:23?profile=raw&poll=0x0C");
        EXPECT_EQ(field(1, "profile"), "raw");
        EXPECT_EQ(field(2, "title"), "2026-10-27 09:00:00");
        EXPECT_EQ(field(2, "uri"), at + "20261027-090000?profile=mock");
        EXPECT_EQ(field(2, "profile"), "mock");

        EXPECT_EQ(bridge.recentRecordings(2).size(), 2);
        EXPECT_TRUE(bridge.recentRecordings(0).isEmpty());
        bridge.setRecordingsRootForTesting(root.path() +
                                           QStringLiteral("/none"));
        EXPECT_TRUE(bridge.recentRecordings(10).isEmpty()) << "no folder yet";
    }
}

#ifdef _WIN32

#endif