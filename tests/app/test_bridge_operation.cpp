#ifdef _WIN32
#include "bridge_property_support.h"
#endif

#include <gtest/gtest.h>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTemporaryDir>
#include <QThread>

#include <utility>
#include <vector>

#include "bridge/sessionbridge.h"
#include "ecuio/dump.h"
#include "bridge_support.h"

#ifdef _WIN32

namespace {

using bridge_property::flashPackage;
using bridge_property::restoreOnlyPackage;

using Stamps = QHash<QString, QDateTime>;

Stamps journalStamps()
{
    Stamps stamps;
    const QDir dir(OperationFlow::folder());
    for (const QFileInfo& f :
         dir.entryInfoList({QStringLiteral("*.havnejournal")}, QDir::Files)) {
        stamps.insert(f.fileName(), f.lastModified());
    }
    return stamps;
}

QList<QJsonObject> journalsChanged(const Stamps& before)
{
    QList<QJsonObject> journals;
    const Stamps now = journalStamps();
    for (auto it = now.cbegin(); it != now.cend(); ++it) {
        if (before.value(it.key()) == it.value()) {
            continue;
        }
        QFile f(QDir(OperationFlow::folder()).filePath(it.key()));
        QJsonParseError error{};
        const QJsonDocument doc = QJsonDocument::fromJson(
            f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(), &error);
        EXPECT_TRUE(doc.isObject()) << it.key().toStdString() << ": "
                                    << error.errorString().toStdString();
        journals.append(doc.object());
    }
    return journals;
}

struct Running {
    ConsentCase k;
    SessionBridge bridge;

    bool up(const std::string& package)
    {
        if (!k.setUp(bridge, package)) {
            return false;
        }
        bridge.setVehicleLabel(QStringLiteral("bench"));
        bridge.connectSessionAsync(k.uri());
        if (!waitsForConsent(bridge)) {
            ADD_FAILURE() << "no consent asked\n"
                          << k.log.join(QLatin1Char('\n')).toStdString();
            return false;
        }
        bridge.consent()->answer(true);
        if (!connects(bridge) || !talks(bridge, 10000)) {
            ADD_FAILURE() << k.log.join('\n').toStdString();
            return false;
        }
        return true;
    }

    OperationFlow* op()
    {
        return bridge.property("operation").value<OperationFlow*>();
    }

    QVariantMap ask(const QString& kind, int index = 0) const
    {
        return {{QStringLiteral("kind"), kind},
                {QStringLiteral("index"), index},
                {QStringLiteral("parked"), true},
                {QStringLiteral("battery"), true},
                {QStringLiteral("confirmed"), true}};
    }

    QString endOf(const QVariantMap& ask, int ms = 30000)
    {
        QString end;
        const QMetaObject::Connection ended = QObject::connect(
            op(), &OperationFlow::ended,
            [&end](const QString& e, const QString&) { end = e; });
        const QMetaObject::Connection refused = QObject::connect(
            op(), &OperationFlow::started, [&end](bool ok, const QString& w) {
                if (!ok) {
                    end = QStringLiteral("not started: ") + w;
                }
            });
        const QVariantMap r = op()->start(ask);
        const bool came = r.value(QStringLiteral("ok")).toBool() &&
                          spinUntil([&]() { return !end.isEmpty(); }, ms, 20);
        QObject::disconnect(ended);
        QObject::disconnect(refused);
        if (!r.value(QStringLiteral("ok")).toBool()) {
            return QStringLiteral("refused: ") +
                   r.value(QStringLiteral("words")).toString();
        }
        return came
                   ? end
                   : QStringLiteral("no end: ") + k.log.join(QLatin1Char('\n'));
    }

    bool swapTo(const std::string& package)
    {
        if (!disconnectAndWait(bridge)) {
            return false;
        }
        const QString path =
            k.folder.filePath(QStringLiteral("talker.havne-plugin.json"));
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
            f.write(package.data(), static_cast<qint64>(package.size())) !=
                static_cast<qint64>(package.size())) {
            return false;
        }
        f.close();
        const QVariantMap entry = bridge.readImport(QUrl::fromLocalFile(path));
        if (!entry.value(QStringLiteral("ok")).toBool()) {
            ADD_FAILURE() << entry.value(QStringLiteral("words"))
                                 .toString()
                                 .toStdString();
            return false;
        }
        bridge.connectSessionAsync(k.uri());
        if (waitsForConsent(bridge)) {
            bridge.consent()->answer(true);
        }
        return connects(bridge) && talks(bridge, 10000);
    }

    ~Running() { EXPECT_TRUE(disconnectAndWait(bridge)); }
};

QStringList keysOf(const QVariantList& lines)
{
    QStringList keys;
    for (const QVariant& l : lines) {
        keys << l.toMap().value(QStringLiteral("key")).toString();
    }
    return keys;
}

struct CopyAnswer {
    bool ok = false;
    QString name;
    QString words;
};

template <typename Act> CopyAnswer copyAnswerOf(OperationFlow* op, Act act)
{
    CopyAnswer a;
    bool came = false;
    QObject scope;
    QObject::connect(op, &OperationFlow::copyAnswered, &scope,
                     [&](const QString&, const QString& name, bool ok,
                         const QString& words) {
                         a = {ok, name, words};
                         came = true;
                     });
    act();
    EXPECT_TRUE(spinUntil([&]() { return came; }, 10000, 20));
    return a;
}

QStringList copyNames(OperationFlow* op)
{
    QStringList names;
    for (const QVariant& c : op->copies()) {
        names << c.toMap().value(QStringLiteral("name")).toString();
    }
    return names;
}

struct Restore {
    Running r;
    QVariantMap ask;

    bool upWithACopy()
    {
        if (!r.up(restoreOnlyPackage())) {
            return false;
        }
        FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
        FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
        if (r.endOf(r.ask(QStringLiteral("dump"), 0)).toStdString() !=
            "saved") {
            ADD_FAILURE() << "no copy was saved";
            return false;
        }
        r.op()->refreshCopies();
        if (!spinUntil([&]() { return !copyNames(r.op()).isEmpty(); }, 10000,
                       20)) {
            ADD_FAILURE() << "the copy isn't listed";
            return false;
        }
        ask = r.ask(QStringLiteral("restore"), 1);
        ask.insert(QStringLiteral("image"), copyNames(r.op()).first());
        return true;
    }

    QStringList warningsOf(const QString& end)
    {
        QStringList seen;
        QObject scope;
        QObject::connect(r.op(), &OperationFlow::stateChanged, &scope, [&]() {
            const QStringList now = r.op()
                                        ->state()
                                        .value(QStringLiteral("warnings"))
                                        .toStringList();
            for (const QString& w : now) {
                if (!seen.contains(w)) {
                    seen << w;
                }
            }
        });
        EXPECT_EQ(r.endOf(ask).toStdString(), end.toStdString());
        return seen;
    }
};

bool anyContains(const QStringList& words, const QString& part)
{
    return !words.filter(part).isEmpty();
}

} // namespace

TEST(BridgeTest, AnOperationRunsOffTheGuiThreadToItsEnd)
{
    const struct {
        std::string package;
        const char* kind;
        const char* end;
        const char* line;
    } rows[] = {
        {session_operation::made().json(), "dump", "saved", "blurb-read"},
        {flashPackage(), "flash", "written", "blurb-write"},
    };
    for (const auto& row : rows) {
        Running r;
        ASSERT_TRUE(r.up(row.package));
        FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
        FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
        const QString kind = QString::fromLatin1(row.kind);
        ASSERT_EQ(r.op()->plans().size(), 1);
        EXPECT_EQ(r.op()->plans().first().toMap().value("kind").toString(),
                  kind);
        const QStringList keys = keysOf(r.op()->confirmFor(0, kind));
        EXPECT_TRUE(keys.contains(QString::fromLatin1(row.line))) << row.kind;
        EXPECT_FALSE(keys.contains(QStringLiteral("clear-caused"))) << row.kind;
        QVariantMap unconfirmed = r.ask(kind);
        unconfirmed.remove(QStringLiteral("confirmed"));
        EXPECT_FALSE(r.op()->start(unconfirmed).value("ok").toBool());
        EXPECT_FALSE(r.op()
                         ->start(r.ask(kind == QLatin1String("dump")
                                           ? QStringLiteral("flash")
                                           : QStringLiteral("dump")))
                         .value("ok")
                         .toBool())
            << "a plan runs under its own kind's question alone";
        EXPECT_FALSE(r.op()->running());
        if (kind == QLatin1String("flash")) {
            QVariantMap unticked = r.ask(kind);
            unticked.insert(QStringLiteral("image"), QStringLiteral("own.bin"));
            EXPECT_TRUE(
                r.endOf(unticked).startsWith(QStringLiteral("not started: ")));
            EXPECT_EQ(
                r.op()->startFlagsForTesting() &
                    (ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE),
                0u)
                << "an unticked flash names no raw image";
        }
        EXPECT_EQ(r.endOf(r.ask(kind)).toStdString(), row.end);
        EXPECT_NE(r.op()->startFlagsForTesting() &
                      ECUIO_OPERATION_MAY_CLEAR_CAUSED,
                  0u)
            << "the confirm's clear-caused line is the clear's word";
        EXPECT_EQ(r.k.log
                      .filter(QStringLiteral("a plan's run asks the module "
                                             "no row"))
                      .size(),
                  1)
            << r.k.log.join('\n').toStdString();
        EXPECT_NE(r.op()->startThreadForTesting(), nullptr);
        EXPECT_NE(r.op()->startThreadForTesting(), QThread::currentThreadId());
        EXPECT_FALSE(r.op()->running());
        EXPECT_TRUE(r.op()->held().isEmpty());
        const QStringList files =
            QDir(OperationFlow::folder()).entryList(QDir::Files);
        EXPECT_FALSE(files
                         .filter(kind == QLatin1String("dump")
                                     ? QStringLiteral(".havnedump")
                                     : QStringLiteral(".havnejournal"))
                         .isEmpty())
            << files.join(' ').toStdString();
    }
}

TEST(BridgeTest, AStartedRunShowsNothingOfTheLastRunsEnd)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    EXPECT_EQ(r.endOf(r.ask(QStringLiteral("flash"))).toStdString(), "written");
    EXPECT_TRUE(r.op()->state().value("sectorsWhole").toBool());
    EXPECT_TRUE(r.op()
                    ->state()
                    .value("words")
                    .toString()
                    .contains(QStringLiteral(
                        "codes the run caused: none; read ")))
        << "a clean codes result says which modules were read: "
        << r.op()->state().value("words").toString().toStdString();
    ASSERT_TRUE(
        r.op()->start(r.ask(QStringLiteral("flash"))).value("ok").toBool());
    r.op()->poll();
    EXPECT_TRUE(r.op()->state().value("end").toString().isEmpty())
        << "core still holds the last run's end until the worker starts";
    EXPECT_FALSE(r.op()->state().value("sectorsWhole").toBool());
    EXPECT_TRUE(spinUntil([&]() { return !r.op()->running(); }, 30000, 20));
}

TEST(BridgeTest, AFlashCanceledBeforeItsFirstEraseEndsCleanAndHoldsNothing)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    FakeEnvArm slow("ECUIO_FAKE_REPLY_DELAY_MS", "100");
    QObject scope;
    QVariantMap answered;
    QObject::connect(r.op(), &OperationFlow::started, &scope,
                     [&](bool ok, const QString&) {
                         if (ok) {
                             answered = r.op()->cancel();
                         }
                     });
    EXPECT_EQ(r.endOf(r.ask(QStringLiteral("flash"))).toStdString(),
              "canceled");
    EXPECT_TRUE(answered.value("ok").toBool());
    EXPECT_FALSE(answered.value("pastFloor").toBool());
    EXPECT_TRUE(r.op()->held().isEmpty()) << "nothing was erased";
}

TEST(BridgeTest, ACloseStopsAFlashBeforeItsFirstEraseAndWaitsPastIt)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    FakeEnvArm slow("ECUIO_FAKE_REPLY_DELAY_MS", "100");
    QObject scope;
    std::vector<bool> held;
    QObject::connect(r.op(), &OperationFlow::started, &scope,
                     [&](bool ok, const QString&) {
                         if (ok && held.empty()) {
                             held.push_back(r.op()->stopForClose());
                         }
                     });
    EXPECT_EQ(r.endOf(r.ask(QStringLiteral("flash"))).toStdString(),
              "canceled");
    EXPECT_TRUE(r.op()->held().isEmpty()) << "nothing was erased";
    FakeEnvArm pending("ECUIO_FAKE_PENDING", "1");
    QObject::connect(r.op(), &OperationFlow::started, &scope,
                     [&](bool ok, const QString&) {
                         if (!ok || held.size() != 1) {
                             return;
                         }
                         const auto erase_out = [&]() {
                             ecuio_operation_state_t s{};
                             s.struct_size = sizeof s;
                             ecuio_session_get_operation(
                                 r.op()->sessionForTesting(), &s);
                             return (s.checks &
                                     (ECUIO_OPERATION_CHECK_PAST_FLOOR |
                                      ECUIO_OPERATION_CHECK_ERASED)) ==
                                    ECUIO_OPERATION_CHECK_PAST_FLOOR;
                         };
                         for (int i = 0; i < 4000 && !erase_out(); ++i) {
                             QThread::msleep(5);
                         }
                         ASSERT_TRUE(erase_out()) << "the first erase is out";
                         EXPECT_FALSE(r.op()->writing()) << "no poll since";
                         held.push_back(r.op()->stopForClose());
                     });
    EXPECT_EQ(r.endOf(r.ask(QStringLiteral("flash"))).toStdString(),
              "written");
    EXPECT_EQ(held, (std::vector<bool>{false, true}));
}

TEST(BridgeTest, APlanRowSaysWhetherItsFlashIsOverwriteSafe)
{
    flash_test::Flash f = session_flash::restoring_flash();
    session_flash::bound(f);
    f.flash_extra += R"(, "overwrite_safe": true)";
    f.op_extra = R"(, "leave": "reset", )"
                 R"("ident": [{"did": "D220", "role": "hardware"}])";
    for (const bool safe : {false, true}) {
        Running r;
        ASSERT_TRUE(
            r.up(safe ? session_flash::flash_made(f).json() : flashPackage()));
        EXPECT_EQ(
            r.op()->plans().at(0).toMap().value("overwriteSafe").toBool(),
            safe);
    }
}

TEST(BridgeTest, ARestoreOnlyPlanRecoversOnlyFromTheCopyThePersonPicks)
{
    Running r;
    ASSERT_TRUE(r.up(restoreOnlyPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    ASSERT_EQ(r.op()->plans().size(), 2);
    const QVariantMap plan = r.op()->plans().at(1).toMap();
    ASSERT_TRUE(plan.value("restoreOnly").toBool());
    {
        FakeEnvArm ok("ECUIO_FAKE_FLASH", "1");
        EXPECT_EQ(r.endOf(r.ask(QStringLiteral("dump"), 0)).toStdString(),
                  "saved");
    }
    r.op()->refreshCopies();
    ASSERT_TRUE(
        spinUntil([&]() { return !copyNames(r.op()).isEmpty(); }, 10000, 20));
    const QString copy = copyNames(r.op()).first();
    QVariantMap restore = r.ask(QStringLiteral("restore"), 1);
    restore.insert(QStringLiteral("image"), copy);
    ASSERT_TRUE(disconnectAndWait(r.bridge));
    auto silent = std::make_unique<FakeEnvArm>("ECUIO_FAKE_FLASH", "silent");
    r.bridge.connectSessionAsync(r.k.uri());
    ASSERT_TRUE(connects(r.bridge) && talks(r.bridge, 10000));
    EXPECT_EQ(r.endOf(restore).toStdString(), "recovery_needed");
    silent.reset();
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    ASSERT_TRUE(disconnectAndWait(r.bridge));
    r.bridge.connectSessionAsync(r.k.uri());
    ASSERT_TRUE(connects(r.bridge) && talks(r.bridge, 10000));
    ASSERT_EQ(r.op()->held().size(), 1);
    const QString none = r.endOf(r.ask(QStringLiteral("recover"), 1));
    EXPECT_TRUE(none.contains(QStringLiteral("carries no image")))
        << none.toStdString();
    EXPECT_EQ(r.op()->held().size(), 1) << "a refused start changes nothing";
    QVariantMap picked = r.ask(QStringLiteral("recover"), 1);
    picked.insert(QStringLiteral("image"), copy);
    EXPECT_EQ(r.endOf(picked).toStdString(), "recovered");
    EXPECT_TRUE(r.op()->held().isEmpty());
}

TEST(BridgeTest, AFlashOfAFileOfYourOwnIsWrittenAndJournaledByItsHash)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    QByteArray bytes;
    for (const uint8_t b : session_flash::image_two_sectors()) {
        bytes.append(static_cast<char>(b ^ 0x5A));
    }
    const QDir dir(OperationFlow::folder());
    ASSERT_TRUE(QDir().mkpath(dir.path()));
    const QString path = dir.filePath(QStringLiteral("tune.bin"));
    {
        QFile f(path);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        ASSERT_EQ(f.write(bytes), bytes.size());
    }
    const QString sha = QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    QString picked;
    const QMetaObject::Connection hashed = QObject::connect(
        r.op(), &OperationFlow::copyAnswered,
        [&](const QString& what, const QString& name, bool ok,
            const QString& words) {
            if (what == QLatin1String("hash") && name == path && ok) {
                picked = words;
            }
        });
    r.op()->hashFile(path);
    ASSERT_TRUE(spinUntil([&]() { return !picked.isEmpty(); }, 10000, 20));
    QObject::disconnect(hashed);
    EXPECT_EQ(picked, sha) << "the pick's hash, read off the GUI thread";
    QVariantMap ask = r.ask(QStringLiteral("flash_file"), 0);
    ask.insert(QStringLiteral("image"), path);
    ask.insert(QStringLiteral("sha256"), picked);
    {
        QFile f(path);
        QByteArray other = bytes;
        other[0] = static_cast<char>(other[0] ^ 0x01);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        ASSERT_EQ(f.write(other), other.size());
    }
    const QString swapped = r.endOf(ask);
    EXPECT_TRUE(swapped.startsWith(QStringLiteral("not started")) &&
                swapped.contains(QStringLiteral("changed")))
        << "a file changed after its pick: " << swapped.toStdString();
    {
        QFile f(path);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        ASSERT_EQ(f.write(bytes), bytes.size());
    }

    const Stamps before = journalStamps();
    EXPECT_EQ(r.endOf(ask).toStdString(), "written");
    const QList<QJsonObject> journals = journalsChanged(before);
    ASSERT_EQ(journals.size(), 1);
    EXPECT_EQ(journals[0]
                  .value(QStringLiteral("restore"))
                  .toObject()
                  .value(QStringLiteral("raw"))
                  .toString(),
              sha);
    EXPECT_TRUE(r.op()->held().isEmpty());
}

TEST(BridgeTest, ARestoreOfTheModulesOwnCopyIsWrittenWithNoVersionWarning)
{
    Restore t;
    ASSERT_TRUE(t.upWithACopy());
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    const QStringList warned = t.warningsOf(QStringLiteral("written"));
    EXPECT_FALSE(anyContains(warned, QStringLiteral("another version")))
        << warned.join('|').toStdString();
    EXPECT_TRUE(t.r.op()->held().isEmpty());
}

TEST(BridgeTest, ARestoreOfACopyFromAnotherPluginVersionWarns)
{
    Restore t;
    ASSERT_TRUE(t.upWithACopy());
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    std::string changed = restoreOnlyPackage();
    const std::string was = "\"version\": \"1.2.0\"";
    ASSERT_NE(changed.find(was), std::string::npos);
    changed.replace(changed.find(was), was.size(), "\"version\": \"1.3.0\"");
    ASSERT_TRUE(t.r.swapTo(changed));
    const QStringList warned = t.warningsOf(QStringLiteral("written"));
    EXPECT_TRUE(anyContains(
        warned, QStringLiteral("the copy was made by another version")))
        << warned.join('|').toStdString();
}

TEST(BridgeTest, ARestoreCanceledBeforeItsFirstEraseEndsCleanAndHoldsNothing)
{
    Restore t;
    ASSERT_TRUE(t.upWithACopy());
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    FakeEnvArm slow("ECUIO_FAKE_REPLY_DELAY_MS", "100");
    QObject scope;
    QVariantMap answered;
    QObject::connect(t.r.op(), &OperationFlow::started, &scope,
                     [&](bool ok, const QString&) {
                         if (ok) {
                             answered = t.r.op()->cancel();
                         }
                     });
    EXPECT_EQ(t.r.endOf(t.ask).toStdString(), "canceled");
    EXPECT_TRUE(answered.value("ok").toBool());
    EXPECT_FALSE(answered.value("pastFloor").toBool());
    EXPECT_TRUE(t.r.op()->held().isEmpty()) << "nothing was erased";
}

TEST(BridgeTest, AHeldWriteIsRecoveredAndAskedBeforeADisconnect)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    auto silent = std::make_unique<FakeEnvArm>("ECUIO_FAKE_FLASH", "silent");
    const Stamps beforeUntick = journalStamps();
    EXPECT_EQ(r.endOf(r.ask(QStringLiteral("flash"))).toStdString(),
              "recovery_needed");
    const QList<QJsonObject> unticked = journalsChanged(beforeUntick);
    ASSERT_EQ(unticked.size(), 1) << "the unticked flash's journal is read";
    const QJsonValue noOwn = unticked.first().value(QStringLiteral("own"));
    EXPECT_TRUE(noOwn.isUndefined() || noOwn.isNull())
        << "an untick records no own-restore word";
    silent.reset();
    {
        FakeEnvArm ok("ECUIO_FAKE_FLASH", "1");
        ASSERT_TRUE(disconnectAndWait(r.bridge));
        r.bridge.connectSessionAsync(r.k.uri());
        ASSERT_TRUE(connects(r.bridge) && talks(r.bridge, 10000));
        EXPECT_EQ(r.endOf(r.ask(QStringLiteral("recover"))).toStdString(),
                  "recovered");
    }
    silent = std::make_unique<FakeEnvArm>("ECUIO_FAKE_FLASH", "silent");
    ASSERT_TRUE(disconnectAndWait(r.bridge));
    r.bridge.connectSessionAsync(r.k.uri());
    ASSERT_TRUE(connects(r.bridge) && talks(r.bridge, 10000));
    const Stamps beforeTick = journalStamps();
    QVariantMap ticked = r.ask(QStringLiteral("flash"));
    ticked.insert(QStringLiteral("ownRestore"), true);
    bool askedWriting = false;
    bool startSeen = false;
    QObject scope;
    bool shown = false;
    bool startedSeen = false;
    QObject::connect(r.op(), &OperationFlow::stateChanged, &scope,
                     [&]() { shown = r.op()->writing(); });
    QObject::connect(r.op(), &OperationFlow::started, &scope,
                     [&](bool ok, const QString&) {
                         startedSeen = ok;
                         EXPECT_EQ(shown, r.op()->writing())
                             << "writing() changed without a stateChanged";
                     });
    QObject::connect(r.op(), &OperationFlow::stateChanged, &scope, [&]() {
        if (!startSeen && r.op()->running()) {
            startSeen = true;
            EXPECT_FALSE(r.op()->writing())
                << "a flash's start holds no close before its first erase";
        }
        if (!askedWriting && r.op()->state().value("phase").toString() ==
                                 QLatin1String("writing")) {
            askedWriting = true;
            EXPECT_TRUE(r.op()->writing());
            const QVariantMap c = r.op()->cancel();
            EXPECT_FALSE(c.value("ok").toBool());
            EXPECT_TRUE(c.value("pastFloor").toBool());
            EXPECT_TRUE(c.value("words").toString().startsWith(
                QStringLiteral("past the point of no return")));
        }
    });
    EXPECT_EQ(r.endOf(ticked).toStdString(), "recovery_needed");
    EXPECT_EQ(r.op()->startFlagsForTesting() &
                  (ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE),
              ECUIO_OPERATION_OWN_RESTORE)
        << "a tick sends the own-restore word and no raw image";
    EXPECT_TRUE(startSeen);
    EXPECT_TRUE(startedSeen) << "the start answered ok";
    EXPECT_TRUE(askedWriting);
    const QList<QJsonObject> ticks = journalsChanged(beforeTick);
    ASSERT_EQ(ticks.size(), 1) << "the ticked flash's journal is read";
    EXPECT_TRUE(ticks.first().value(QStringLiteral("own")).isObject())
        << "a tick records the own-restore word";
    ASSERT_EQ(r.op()->held().size(), 1);
    EXPECT_EQ(r.op()->held().first().toMap().value("state").toString(),
              QStringLiteral("needed"));
    silent.reset();
    FakeEnvArm flash("ECUIO_FAKE_FLASH", "1");
    ASSERT_TRUE(disconnectAndWait(r.bridge));
    r.bridge.connectSessionAsync(r.k.uri());
    ASSERT_TRUE(connects(r.bridge) && talks(r.bridge, 10000));
    EXPECT_EQ(r.op()->held().size(), 1) << "the journal holds it at connect";
    EXPECT_EQ(r.endOf(r.ask(QStringLiteral("recover"))).toStdString(),
              "recovered");
    EXPECT_TRUE(r.op()->held().isEmpty());
    EXPECT_FALSE(r.op()->writing());
}

TEST(BridgeTest, AReadOnAHeldModuleEndsAtCoresRefusalNotAtTheStepLimit)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm silent("ECUIO_FAKE_FLASH", "silent");
    EXPECT_EQ(r.endOf(r.ask(QStringLiteral("flash"))).toStdString(),
              "recovery_needed");
    ASSERT_EQ(r.op()->held().size(), 1);
    r.bridge.readModuleCodes();
    EXPECT_TRUE(spinUntil([&]() { return !r.bridge.readingCodes(); }, 3000))
        << "a held module gets no read, so none is waited for";
}

TEST(BridgeTest, ARecoveryNamesTheCandidateThePersonPickedAndNoOther)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    EXPECT_TRUE(r.op()->candidates().isEmpty());
    const auto sent = [&r](int candidate, bool sameCar = false) {
        QVariantMap ask = r.ask(QStringLiteral("recover"));
        if (candidate >= 0) {
            ask.insert(QStringLiteral("candidate"), candidate);
        }
        ask.insert(QStringLiteral("sameCar"), sameCar);
        EXPECT_TRUE(r.endOf(ask).startsWith(QStringLiteral("not started: ")))
            << "no journal is held, so core refuses either way";
        return std::make_pair(r.op()->startFlagsForTesting(),
                              r.op()->startCandidateForTesting());
    };
    const auto none = sent(-1);
    EXPECT_EQ(none.first & ECUIO_OPERATION_RECOVER, ECUIO_OPERATION_RECOVER);
    EXPECT_EQ(none.first & ECUIO_OPERATION_RECOVER_CANDIDATE, 0u);
    EXPECT_EQ(none.first & ECUIO_OPERATION_SAME_CAR, 0u)
        << "no confirm of the car without the person's yes";
    EXPECT_EQ(none.second, -1);
    EXPECT_EQ(sent(-1, true).first & ECUIO_OPERATION_SAME_CAR,
              ECUIO_OPERATION_SAME_CAR);
    for (const QString& kind :
         {QStringLiteral("flash"), QStringLiteral("flash_file")}) {
        for (const bool yes : {false, true}) {
            QVariantMap ask = r.ask(kind);
            ask.insert(QStringLiteral("image"), QStringLiteral("own.bin"));
            ask.insert(QStringLiteral("sameCar"), yes);
            EXPECT_TRUE(
                r.endOf(ask).startsWith(QStringLiteral("not started: ")));
            EXPECT_EQ(r.op()->startFlagsForTesting() & ECUIO_OPERATION_SAME_CAR,
                      yes ? ECUIO_OPERATION_SAME_CAR : 0u)
                << kind.toStdString() << " carries the person's answer";
        }
    }
    const auto picked = sent(1);
    EXPECT_EQ(picked.first & (ECUIO_OPERATION_RECOVER |
                              ECUIO_OPERATION_RECOVER_CANDIDATE),
              ECUIO_OPERATION_RECOVER | ECUIO_OPERATION_RECOVER_CANDIDATE);
    EXPECT_EQ(picked.second, 1);
}

TEST(BridgeTest, AJournalWithNoCarReadIsACandidateRowNamingTheFlashesPlugin)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm noVin("ECUIO_FAKE_NO_VIN", "1");
    {
        FakeEnvArm silent("ECUIO_FAKE_FLASH", "silent");
        EXPECT_EQ(r.endOf(r.ask(QStringLiteral("flash"))).toStdString(),
                  "recovery_needed");
    }
    const QString print =
        r.op()->plugin().value(QStringLiteral("fingerprint")).toString();
    ASSERT_FALSE(print.isEmpty());
    ASSERT_TRUE(disconnectAndWait(r.bridge));
    r.bridge.connectSessionAsync(r.k.uri());
    ASSERT_TRUE(connects(r.bridge) && talks(r.bridge, 10000));
    ASSERT_TRUE(spinUntil([&]() { return !r.op()->candidates().isEmpty(); },
                          10000, 20));
    const QVariantMap row = r.op()->candidates().first().toMap();
    EXPECT_EQ(row.value(QStringLiteral("fingerprint")).toString(), print)
        << "the candidate names the plugin that began its flash";
    EXPECT_FALSE(row.value(QStringLiteral("vinKnown")).toBool());
}

TEST(BridgeTest, AJournalBegunWithTheVinUnreadAsksTheCarOnceTheVinIsRead)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    {
        FakeEnvArm noVin("ECUIO_FAKE_NO_VIN", "1");
        FakeEnvArm silent("ECUIO_FAKE_FLASH", "silent");
        EXPECT_EQ(r.endOf(r.ask(QStringLiteral("flash"))).toStdString(),
                  "recovery_needed");
        ASSERT_EQ(r.op()->held().size(), 1);
        const QVariantMap row = r.op()->held().first().toMap();
        ASSERT_TRUE(row.contains(QStringLiteral("sameCar")))
            << "the held row carries the report's flag";
        EXPECT_FALSE(row.value(QStringLiteral("sameCar")).toBool())
            << "no car to confirm while the VIN is unread";
    }
    ASSERT_TRUE(disconnectAndWait(r.bridge));
    QString identifying = r.k.uri();
    ASSERT_TRUE(identifying.contains(QStringLiteral("identify=0")));
    r.bridge.connectSessionAsync(identifying.replace(
        QStringLiteral("identify=0"), QStringLiteral("identify=1")));
    ASSERT_TRUE(connects(r.bridge) && talks(r.bridge, 10000));
    EXPECT_TRUE(spinUntil(
        [&]() {
            return !r.op()->held().isEmpty() &&
                   r.op()->held().first().toMap().value("sameCar").toBool();
        },
        10000, 20))
        << "the VIN read now, the unread VIN's journal asks the car";
}

TEST(BridgeTest,
     AnUnfinishedFlashIsListedWithNoCarAndItsExportSaysWhenThereIsNoImage)
{
    Running r;
    ASSERT_TRUE(r.up(flashPackage()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm silent("ECUIO_FAKE_FLASH", "silent");
    EXPECT_EQ(r.endOf(r.ask(QStringLiteral("flash"))).toStdString(),
              "recovery_needed");
    ASSERT_EQ(r.op()->held().size(), 1);
    EXPECT_EQ(r.op()->held().first().toMap().value("operation").toInt(), 0)
        << "the held row names the journal's plan";
    const QString print =
        r.op()->plugin().value(QStringLiteral("fingerprint")).toString();
    EXPECT_FALSE(
        r.op()->plugin().value(QStringLiteral("name")).toString().isEmpty());
    ASSERT_TRUE(disconnectAndWait(r.bridge));
    EXPECT_TRUE(r.op()->plugin().isEmpty()) << "no session, no plugin";
    r.op()->refreshJournals();
    ASSERT_TRUE(
        spinUntil([&]() { return !r.op()->journals().isEmpty(); }, 10000, 20));
    const QVariantMap row = r.op()->journals().first().toMap();
    EXPECT_FALSE(row.value(QStringLiteral("name")).toString().isEmpty());
    EXPECT_EQ(row.value(QStringLiteral("fingerprint")).toString(), print)
        << "the journal names the session's plugin as the app reads it";
    EXPECT_GT(row.value(QStringLiteral("sectors")).toInt(), 0);
    EXPECT_GT(row.value(QStringLiteral("utc")).toLongLong(), 0);

    QTemporaryDir out;
    ASSERT_TRUE(out.isValid());
    const CopyAnswer a = copyAnswerOf(r.op(), [&]() {
        r.op()->exportJournal(row.value(QStringLiteral("name")).toString(),
                              QUrl::fromLocalFile(out.path()));
    });
    EXPECT_FALSE(a.ok) << "a plain flash holds no backup image to export";
    EXPECT_TRUE(a.words.contains(QStringLiteral("no image to export")))
        << a.words.toStdString();
    EXPECT_TRUE(QDir(out.path()).isEmpty())
        << "a refusal leaves nothing behind";
    const CopyAnswer none = copyAnswerOf(r.op(), [&]() {
        r.op()->exportJournal(QStringLiteral("missing.havnejournal"),
                              QUrl::fromLocalFile(out.path()));
    });
    EXPECT_FALSE(none.ok);
}

TEST(BridgeTest, ACancelBeforeTheFloorEndsTheRunCanceled)
{
    Running r;
    ASSERT_TRUE(r.up(session_operation::made().json()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    FakeEnvArm slow("ECUIO_FAKE_REPLY_DELAY_MS", "100");
    QObject scope;
    QObject::connect(r.op(), &OperationFlow::started, &scope,
                     [&](bool ok, const QString&) {
                         if (ok) {
                             EXPECT_TRUE(r.op()->cancel().value("ok").toBool());
                         }
                     });
    bool startSeen = false;
    QObject::connect(r.op(), &OperationFlow::stateChanged, &scope, [&]() {
        if (!startSeen && r.op()->running()) {
            startSeen = true;
            EXPECT_FALSE(r.op()->writing()) << "a dump's start writes nothing";
        }
    });
    EXPECT_EQ(r.endOf(r.ask(QStringLiteral("dump"))).toStdString(), "canceled");
    EXPECT_TRUE(startSeen);
    EXPECT_FALSE(r.op()->cancel().value("ok").toBool()) << "nothing runs";
}

TEST(BridgeTest, ASavedCopyIsVerifiedExportedRemovedAndImported)
{
    Running r;
    ASSERT_TRUE(r.up(session_operation::made().json()));
    FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    ASSERT_EQ(r.endOf(r.ask(QStringLiteral("dump"))).toStdString(), "saved");
    ASSERT_TRUE(
        spinUntil([&]() { return r.op()->copies().size() == 1; }, 10000, 20));
    const QString name = copyNames(r.op()).first();
    OperationFlow* op = r.op();

    CopyAnswer a = copyAnswerOf(op, [&]() { op->verifyCopy(name); });
    EXPECT_TRUE(a.ok) << a.words.toStdString();
    {
        const QByteArray path =
            QDir(OperationFlow::folder()).filePath(name).toUtf8();
        ecuio_dump_t* d = nullptr;
        ASSERT_EQ(ecuio_dump_open(path.constData(), &d), ECUIO_OK);
        ecuio_dump_info_t info{};
        info.struct_size = sizeof info;
        ASSERT_EQ(ecuio_dump_get_info(d, &info), ECUIO_OK);
        ecuio_dump_close(d);
        const QByteArray image(reinterpret_cast<const char*>(info.image_sha256),
                               32);
        EXPECT_TRUE(a.words.endsWith(QStringLiteral(". Image ") +
                                     QString::fromLatin1(image.toHex())))
            << a.words.toStdString();
    }

    QTemporaryDir out;
    const QUrl to = QUrl::fromLocalFile(out.filePath(QStringLiteral("kept")));
    a = copyAnswerOf(op, [&]() { op->exportCopy(name, to); });
    EXPECT_TRUE(a.ok) << a.words.toStdString();
    EXPECT_EQ(a.name, name);

    a = copyAnswerOf(op, [&]() { op->removeCopy(name); });
    EXPECT_TRUE(a.ok) << a.words.toStdString();
    EXPECT_TRUE(spinUntil([&]() { return op->copies().isEmpty(); }, 10000, 20));

    a = copyAnswerOf(op, [&]() { op->importCopy(to); });
    EXPECT_TRUE(a.ok) << a.words.toStdString();
    EXPECT_EQ(a.name, name);
    EXPECT_TRUE(spinUntil([&]() { return copyNames(op) == QStringList{name}; },
                          10000, 20));

    QFile junk(out.filePath(QStringLiteral("junk")));
    ASSERT_TRUE(junk.open(QIODevice::WriteOnly));
    junk.write("not a copy");
    junk.close();
    a = copyAnswerOf(
        op, [&]() { op->importCopy(QUrl::fromLocalFile(junk.fileName())); });
    EXPECT_FALSE(a.ok);
    EXPECT_FALSE(a.words.isEmpty());
    a = copyAnswerOf(op, [&]() { op->removeCopy(QStringLiteral("../x")); });
    EXPECT_FALSE(a.ok);
}

#endif
