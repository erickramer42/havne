
#include "test_bridge_recorder_support.h"

#ifdef _WIN32

#endif // _WIN32

namespace {
} // namespace

namespace {
QByteArray armedConditions(bool fires)
{
    const QByteArray bound = fires ? R"("below":1)" : R"("above":90000)";
    return QByteArray(
               R"({"havne_conditions":1,"name":"Armed test","conditions":[)"
               R"({"key":"rec","name":"Vehicle stopped","when":{"signal":)"
               R"(["id:3001"],"unit":"km/h",)") +
           bound + R"(},"record":{"before":0.2,"after":0.2}}]})";
}

QStringList windowFolders(const QString& root)
{
    return QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
}

struct ArmedRig {
    SettingsDirScope dir;
    QTemporaryDir root;
    SessionBridge bridge;
    QStringList log;

    explicit ArmedRig(const QByteArray& conditions)
    {
        bridge.setRecordingsRootForTesting(root.path());
        QObject::connect(&bridge, &SessionBridge::logMessage,
                         [this](const QString& line) { log << line; });
        if (!conditions.isEmpty()) {
            bridge.saveConditions(QString::fromUtf8(conditions));
        }
    }
    bool connectMock()
    {
        return bridge.connectSession("mock://armed").isEmpty() &&
               spinUntil([this]() { return bridge.frameCount() > 2; }, 5000);
    }
    bool logHas(const QString& prefix) const
    {
        for (const QString& l : log) {
            if (l.startsWith(prefix)) {
                return true;
            }
        }
        return false;
    }
};

} // namespace

TEST(BridgeTest, ArmedOpensAWindowOnAFiringAndIsRefusedWhereItCantArm)
{
    {
        {
            ArmedRig rig(armedConditions(false));
            ASSERT_TRUE(rig.connectMock());
            ASSERT_TRUE(rig.bridge.startArmed());
            EXPECT_FALSE(rig.bridge.startLog());
            EXPECT_TRUE(rig.logHas(QStringLiteral(
                "Log not started: Armed is recording this session")))
                << rig.log.join('\n').toStdString();
            EXPECT_FALSE(rig.bridge.logActive());
            EXPECT_TRUE(rig.bridge.armedActive())
                << "the refusal leaves Armed be";
            rig.bridge.stopArmed();
        }
        {
            ArmedRig rig(armedConditions(true));
            ASSERT_TRUE(rig.connectMock());
            ASSERT_TRUE(rig.bridge.startArmed())
                << rig.log.join('\n').toStdString();
            ASSERT_TRUE(spinUntil(
                [&rig]() {
                    return rig.bridge.armedWindows() == 1 &&
                           rig.bridge.armedRecording();
                },
                10000))
                << rig.log.join('\n').toStdString();
            const QStringList folders = windowFolders(rig.root.path());
            ASSERT_EQ(folders.size(), 1);
            EXPECT_EQ(rig.bridge.armedFolder(), folders.first());
            EXPECT_TRUE(rig.logHas(
                QStringLiteral("Armed window opened: %1").arg(folders.first())))
                << rig.log.join('\n').toStdString();
            EXPECT_FALSE(rig.log.join(u'\n').contains(rig.root.path()))
                << "a folder name, never a path";
            EXPECT_TRUE(rig.bridge.mark(QStringLiteral("in the window")))
                << "a mark inside a window goes into it";
            EXPECT_EQ(rig.bridge.markCount(), 1);

            rig.bridge.stopArmed();
            EXPECT_FALSE(rig.bridge.armedActive());
            EXPECT_FALSE(rig.bridge.armedRecording());
            EXPECT_TRUE(rig.logHas(QStringLiteral("Armed window closed: %1")
                                       .arg(folders.first())));
            EXPECT_TRUE(rig.logHas(QStringLiteral("Armed ended: 1 window")));
            EXPECT_TRUE(QFileInfo::exists(
                QDir(rig.root.path())
                    .filePath(folders.first() + "/frames.csv")));
        }
        {
            ArmedRig rig(mockConditions());
            ASSERT_TRUE(rig.connectMock());
            rig.bridge.skipArmedJudgmentForTesting(true);
            EXPECT_FALSE(rig.bridge.startArmed());
            EXPECT_TRUE(rig.bridge.logNotice().startsWith(
                QStringLiteral("Armed not started: no condition records")))
                << rig.bridge.logNotice().toStdString();
            EXPECT_TRUE(rig.logHas(
                QStringLiteral("Armed not started: no condition records")))
                << rig.log.join('\n').toStdString();
            EXPECT_FALSE(rig.bridge.armedActive());
            EXPECT_FALSE(rig.bridge.recordingActive());
            EXPECT_TRUE(windowFolders(rig.root.path()).isEmpty());
        }
        {
            ArmedRig rig(armedConditions(true));
            ASSERT_TRUE(
                rig.bridge
                    .connectSession(
                        QStringLiteral("replay://%1/2026-10-25-engine-start"
                                       "?profile=obd2&speed=100")
                            .arg(QString::fromStdString(ECUIO_REPLAY_FIXTURES)))
                    .isEmpty());
            EXPECT_EQ(rig.bridge.armedWhy(),
                      QStringLiteral("a replay plays a recording already"));
            EXPECT_FALSE(rig.bridge.startArmed());
            EXPECT_TRUE(rig.logHas(QStringLiteral(
                "Armed not started: a replay plays a recording already")))
                << rig.log.join('\n').toStdString();
            EXPECT_FALSE(rig.bridge.armedActive());
            EXPECT_TRUE(windowFolders(rig.root.path()).isEmpty());
        }
    }
    {
        ArmedRig rig(armedConditions(false));
        ASSERT_TRUE(rig.dir.valid() && rig.root.isValid());
        ASSERT_TRUE(rig.connectMock());
        EXPECT_EQ(rig.bridge.armedWhy(), QString());
        ASSERT_TRUE(rig.bridge.startArmed())
            << rig.log.join('\n').toStdString();
        EXPECT_TRUE(rig.bridge.armedActive());
        EXPECT_TRUE(rig.bridge.recordingActive()) << "the one recorder slot";
        EXPECT_FALSE(rig.bridge.logActive());
        spinLoop(600);
        EXPECT_EQ(rig.bridge.armedWindows(), 0);
        EXPECT_FALSE(rig.bridge.armedRecording());
        EXPECT_TRUE(windowFolders(rig.root.path()).isEmpty());
        EXPECT_FALSE(rig.bridge.mark(QStringLiteral("x")))
            << "between windows a mark goes nowhere";
        EXPECT_EQ(rig.bridge.markCount(), 0);

        rig.bridge.stopArmed();
        EXPECT_FALSE(rig.bridge.armedActive());
        EXPECT_FALSE(rig.bridge.recordingActive());
        EXPECT_TRUE(rig.logHas(QStringLiteral("Armed ended: no window opened")))
            << rig.log.join('\n').toStdString();
        EXPECT_TRUE(windowFolders(rig.root.path()).isEmpty());
    }
    {
        ArmedRig rig(armedConditions(true));
        ASSERT_TRUE(rig.connectMock());
        ASSERT_TRUE(rig.bridge.startArmed());
        ASSERT_TRUE(
            spinUntil([&rig]() { return rig.bridge.armedRecording(); }, 10000))
            << rig.log.join('\n').toStdString();
        ASSERT_NE(rig.bridge.recorderForTesting(), nullptr);
        ecuio_recorder_test_fail_writes(rig.bridge.recorderForTesting());
        ASSERT_TRUE(
            spinUntil([&rig]() { return !rig.bridge.armedActive(); }, 5000));
        EXPECT_EQ(rig.bridge.logNotice(),
                  QStringLiteral("Armed ended: the disk is full"));
        EXPECT_TRUE(rig.logHas(QStringLiteral("Armed ended: the disk is full")))
            << rig.log.join('\n').toStdString();
        EXPECT_FALSE(rig.logHas(QStringLiteral("Armed ended: no window")));
        EXPECT_TRUE(rig.bridge.connected()) << "the session runs on";
        ASSERT_TRUE(disconnectAndWait(rig.bridge));
    }
}
