// File/layer: tests/test_bridge_replay_end.cpp | GTest + QtCore/Network, app-layer tests
// Testing: BRIDGE: BridgeTest.AReplay*Finished* (test_bridge)
//
// What a replay's end says about the profile's signals: a row with no value
// when the last frame has played is one the recording doesn't hold.

#include <gtest/gtest.h>

#include <QFile>
#include <QStringList>
#include <QTemporaryDir>

#include "bridge_support.h"
#include "sessionbridge.h"

namespace {

// A recording of mock://, played back under `profile` at full speed to its
// end; the bridge is left connected, with its log in `log`
struct Played {
    QTemporaryDir recorded;
    QStringList log;
    bool finished = false;
};

bool playUnder(SessionBridge& bridge, Played& played, const QString& profile,
               bool dropValues = false, bool oneLongLine = false)
{
    if (!played.recorded.isValid()) {
        return false;
    }
    bridge.setRecording(true);
    bridge.setRecordingsRootForTesting(played.recorded.path());
    if (!bridge.connectSession(QStringLiteral("mock://ends")).isEmpty() ||
        !spinUntil([&bridge]() { return bridge.frameCount() > 30; }, 10000) ||
        !disconnectAndWait(bridge)) {
        return false;
    }
    bridge.setRecording(false);
    const QStringList folders = recordingFolders(played.recorded.path());
    if (folders.size() != 1) {
        return false;
    }
    if (dropValues &&
        !QFile::remove(played.recorded.path() + QStringLiteral("/") +
                       folders.first() + QStringLiteral("/signals.csv"))) {
        return false;
    }
    if (oneLongLine) {
        QFile csv(played.recorded.path() + QStringLiteral("/") +
                  folders.first() + QStringLiteral("/signals.csv"));
        if (!csv.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return false;
        }
        csv.write(QByteArray(8 * 1024 * 1024, 'x'));
    }
    QObject::connect(&bridge, &SessionBridge::logMessage,
                     [&played](const QString& line) { played.log << line; });
    const QString uri = QStringLiteral("replay://") + played.recorded.path() +
                        QStringLiteral("/") + folders.first() +
                        QStringLiteral("?profile=") + profile +
                        QStringLiteral("&speed=max");
    if (!bridge.connectSession(uri).isEmpty()) {
        return false;
    }
    played.finished =
        spinUntil([&bridge]() { return bridge.replayFinished(); }, 10000);
    return played.finished;
}

} // namespace

TEST(BridgeTest, AReplaysFirstLineSaysWhenTheRecordingHoldsNoValues)
{
    SessionBridge bridge;
    Played played;
    ASSERT_TRUE(playUnder(bridge, played, QStringLiteral("obd2"), true))
        << played.log.join(QLatin1Char('\n')).toStdString();
    const QStringList made = played.log.filter(QStringLiteral("recorded under"));
    ASSERT_EQ(made.size(), 1) << played.log.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(made.first().contains(QStringLiteral("holds no signal values")))
        << made.first().toStdString();
    EXPECT_FALSE(made.first().contains(played.recorded.path()));
}

/* A signals.csv that is one long line holds no values: the connect reads
 * it in bounded pieces and says so, never taking the file's size. */
TEST(BridgeTest, AReplayOfAOneLineSignalsCsvSaysItHoldsNoValues)
{
    SessionBridge bridge;
    Played played;
    ASSERT_TRUE(playUnder(bridge, played, QStringLiteral("obd2"), false, true))
        << played.log.join(QLatin1Char('\n')).toStdString();
    const QStringList made =
        played.log.filter(QStringLiteral("recorded under"));
    ASSERT_EQ(made.size(), 1)
        << played.log.join(QLatin1Char('\n')).toStdString();
    EXPECT_TRUE(made.first().contains(QStringLiteral("holds no signal values")))
        << made.first().toStdString();
}
