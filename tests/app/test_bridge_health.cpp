
#ifdef _WIN32
#include "bridge_property_support.h"
#endif

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTemporaryDir>

#include <cstdio>
#include <cstring>
#include <vector>

#include "bridge/healthreport.h"
#include "../fakes/fake_theme.h"
#include "platform/sessionendguard.h"
#include "platform/windowtheme.h"
#include "bridge_support.h"
#include "../../cli/operation/operation_words.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

struct TempDirScope {
    EnvRestore tmp{"TMP"};
    EnvRestore temp{"TEMP"};
    EnvRestore tmpdir{"TMPDIR"};
    QTemporaryDir dir;
    TempDirScope()
    {
        const QByteArray path = QDir::toNativeSeparators(dir.path()).toUtf8();
        qputenv("TMP", path);
        qputenv("TEMP", path);
        qputenv("TMPDIR", path);
    }
    QStringList left() const
    {
        return QDir(dir.path())
            .entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
    }
};

TEST(BridgeTest, HealthReportOfTheMockIsWrittenWhereChosen)
{
    ScratchDir out;
    SessionBridge bridge;
    QStringList lines;
    QObject::connect(&bridge, &SessionBridge::logMessage,
                     [&](const QString& line) { lines << line; });

    TempDirScope temp;
    ASSERT_TRUE(temp.dir.isValid());
    const QString target = out.path() + QStringLiteral("/report.txt");
    const QVariantMap none =
        bridge.saveHealthReport(QUrl::fromLocalFile(target), 0);
    EXPECT_FALSE(isOk(none));
    EXPECT_EQ(none.value(QStringLiteral("words")).toString().toStdString(),
              "No session");
    EXPECT_FALSE(QFile::exists(target));

    ASSERT_TRUE(
        connectNow(bridge, QStringLiteral("mock://Daily driver")).isEmpty());
    ASSERT_TRUE(
        spinUntil([&]() { return !bridge.diagnostics().isEmpty(); }, 2000));

    {
        QFile old(target);
        ASSERT_TRUE(old.open(QIODevice::WriteOnly));
        old.write("the old report");
    }
    lines.clear();
    const QVariantMap r =
        bridge.saveHealthReport(QUrl::fromLocalFile(target), 0);
    ASSERT_TRUE(isOk(r))
        << r.value(QStringLiteral("words")).toString().toStdString();
    EXPECT_EQ(r.value(QStringLiteral("ecus")).toInt(), 1);
    const int codes = r.value(QStringLiteral("codes")).toInt();
    EXPECT_GT(codes, 0);
    EXPECT_FALSE(r.value(QStringLiteral("vinDecoded")).toBool());
    const QByteArray text = readFile(target);
    EXPECT_FALSE(text.contains("the old report"));
    EXPECT_TRUE(text.contains("mock://<label>")) << text.toStdString();
    EXPECT_FALSE(text.contains("Daily"));
    EXPECT_FALSE(text.startsWith("{"));
    EXPECT_TRUE(temp.left().isEmpty()) << temp.left().join(' ').toStdString();
    ASSERT_EQ(lines.size(), 1);
    EXPECT_EQ(lines[0],
              QStringLiteral("Health report saved: 1 ECU, %1 trouble codes, "
                             "0 key values (0 identification items left out)")
                  .arg(codes));
    EXPECT_EQ(
        r.value(QStringLiteral("summary")).toString(),
        QStringLiteral("1 ECU, %1 trouble codes, 0 key values").arg(codes));

    const QVariantMap byFilter =
        bridge.saveHealthReport(QUrl::fromLocalFile(target), 1);
    ASSERT_TRUE(isOk(byFilter));
    const QJsonDocument doc = QJsonDocument::fromJson(readFile(target));
    ASSERT_TRUE(doc.isObject());
    EXPECT_EQ(doc.object().value(QStringLiteral("havne_health")).toInt(), 1);
    EXPECT_EQ(doc.object().value(QStringLiteral("ecus")).toArray().size(), 1);
    const QString named = out.path() + QStringLiteral("/report.json");
    ASSERT_TRUE(isOk(bridge.saveHealthReport(QUrl::fromLocalFile(named), 0)));
    EXPECT_TRUE(QJsonDocument::fromJson(readFile(named)).isObject());
    EXPECT_TRUE(temp.left().isEmpty()) << temp.left().join(' ').toStdString();

    lines.clear();
    const QVariantMap folder =
        bridge.saveHealthReport(QUrl::fromLocalFile(out.path()), 0);
    EXPECT_FALSE(isOk(folder));
    EXPECT_EQ(folder.value(QStringLiteral("words")).toString().toStdString(),
              "Couldn't write the file");
    ASSERT_EQ(lines.size(), 1);
    EXPECT_EQ(lines[0].toStdString(),
              "Health report not saved: Couldn't write the file");
    EXPECT_TRUE(temp.left().isEmpty()) << temp.left().join(' ').toStdString();
    ASSERT_TRUE(disconnectAndWait(bridge));
    for (const QString& line : lines) {
        EXPECT_FALSE(line.contains(out.path())) << line.toStdString();
    }
}

TEST(BridgeTest, SessionEndGuardRefusesOnlyWhileAWriteIsPastItsFloor)
{
    bool writing = false;
    SessionEndGuard guard([&writing] { return writing; }, {}, nullptr);
    guard.refresh();
    EXPECT_FALSE(guard.refusing());
    writing = true;
    guard.refresh();
    EXPECT_TRUE(guard.refusing());
    writing = false;
    guard.refresh();
    EXPECT_FALSE(guard.refusing());
    EXPECT_EQ(SessionEndGuard::reasonWords().toStdString(), cli::kEndHoldWords);
}

TEST(BridgeTest, ASessionEndAskedCancelsARunBeforeItsFirstEraseAndIsRefusedPastIt)
{
    bool running = false;
    bool past = false;
    int stops = 0;
    int canceled = 0;
    SessionEndGuard guard(
        [&] { return running && past; },
        [&] {
            ++stops;
            if (running && !past) {
                running = false;
                ++canceled;
            }
            return running && past;
        },
        nullptr);

    EXPECT_FALSE(guard.asked()) << "no run: the end is allowed";
    EXPECT_EQ(stops, 1);
    EXPECT_FALSE(guard.refusing());

    running = true;
    EXPECT_FALSE(guard.asked()) << "before the first erase: allowed";
    EXPECT_EQ(canceled, 1) << "and the run is stopped in the same step";
    EXPECT_FALSE(guard.refusing());

    running = true;
    past = true;
    EXPECT_TRUE(guard.asked());
    EXPECT_EQ(canceled, 1);
    EXPECT_TRUE(guard.refusing());

    running = false;
    guard.refresh();
    EXPECT_FALSE(guard.refusing());
    EXPECT_FALSE(guard.asked()) << "the run has ended";

#ifdef Q_OS_WIN
    MSG query{};
    query.message = WM_QUERYENDSESSION;
    qintptr answer = 1;
    running = true;
    EXPECT_TRUE(guard.nativeEventFilter("windows_generic_MSG", &query, &answer));
    EXPECT_EQ(answer, 0);
    past = false;
    answer = 1;
    EXPECT_FALSE(guard.nativeEventFilter("windows_generic_MSG", &query, &answer));
    EXPECT_EQ(answer, 1);
    EXPECT_EQ(canceled, 2);
    const int before = stops;
    query.message = WM_ENDSESSION;
    EXPECT_FALSE(guard.nativeEventFilter("windows_generic_MSG", &query, &answer));
    EXPECT_EQ(stops, before);
#endif
}

#ifdef _WIN32
TEST(BridgeTest, ASessionEndQueryStopsAFlashOrItsStartAndLeavesACopyRunning)
{
    const struct {
        const char* name;
        const char* kind;
        bool started;
        const char* end;
    } rows[] = {
        {"a copy's start", "dump", false, "saved"},
        {"a copy under way", "dump", true, "saved"},
        {"a flash's start", "flash", false, "canceled"},
        {"a flash before its erase", "flash", true, "canceled"},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.name);
        const bool flash = QLatin1String(row.kind) == QLatin1String("flash");
        ConsentCase k;
        SessionBridge bridge;
        ASSERT_TRUE(k.setUp(bridge, flash ? bridge_property::flashPackage()
                                          : bridge_property::dumpPackage()));
        bridge.setVehicleLabel(QStringLiteral("bench"));
        bridge.connectSessionAsync(k.uri());
        ASSERT_TRUE(waitsForConsent(bridge));
        bridge.consent()->answer(true);
        ASSERT_TRUE(connects(bridge) && talks(bridge, 10000))
            << k.log.join('\n').toStdString();
        FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
        FakeEnvArm writes("ECUIO_FAKE_FLASH", "1");
        const auto slow =
            flash ? std::make_unique<FakeEnvArm>("ECUIO_FAKE_REPLY_DELAY_MS",
                                                 "100")
                  : nullptr;
        auto* op = bridge.property("operation").value<OperationFlow*>();
        ASSERT_NE(op, nullptr);
        QObject scope;
        QString end;
        std::vector<bool> held;
        QObject::connect(op, &OperationFlow::ended, &scope,
                         [&](const QString& e, const QString&) { end = e; });
        QObject::connect(op, &OperationFlow::started, &scope,
                         [&](bool ok, const QString& words) {
                             if (!ok) {
                                 end = QStringLiteral("not started: ") + words;
                             } else if (row.started) {
                                 held.push_back(op->stopForEndQuery());
                             }
                         });
        ASSERT_TRUE(op->start({{QStringLiteral("kind"),
                                QString::fromLatin1(row.kind)},
                               {QStringLiteral("index"), 0},
                               {QStringLiteral("parked"), true},
                               {QStringLiteral("battery"), true},
                               {QStringLiteral("confirmed"), true}})
                        .value(QStringLiteral("ok"))
                        .toBool());
        if (!row.started) {
            held.push_back(op->stopForEndQuery());
        }
        ASSERT_TRUE(spinUntil([&]() { return !end.isEmpty(); }, 30000, 20))
            << k.log.join('\n').toStdString();
        EXPECT_EQ(held, std::vector<bool>{false}) << "the query is allowed";
        if (flash && !row.started) {
            EXPECT_TRUE(end == QLatin1String(row.end) ||
                        end == QLatin1String("not started: canceled before "
                                             "it started"))
                << end.toStdString();
        } else {
            EXPECT_EQ(end.toStdString(), row.end);
        }
        EXPECT_TRUE(op->held().isEmpty()) << "nothing was erased";
    }
}
#endif

namespace {
QStringList g_themeWarnings;

} // namespace