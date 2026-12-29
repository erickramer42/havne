#ifdef _WIN32

// trap: before any Qt header, as fake_ecus.h names a member slots
#include "../cli/write_plugins.h"
#include "test_bridge_consent_support.h"

#include <gtest/gtest.h>

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <memory>

namespace {

QByteArray digestOf(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly)
               ? QCryptographicHash::hash(f.readAll(),
                                          QCryptographicHash::Sha256)
                     .toHex()
               : QByteArray();
}

struct Front {
    ConsentCase k;
    SessionBridge bridge;
    bool asked = false;

    OperationFlow* op()
    {
        return bridge.property("operation").value<OperationFlow*>();
    }

    QString run(const QString& action, bool vin, const QByteArray& flash,
                const QJsonArray& confirm, QString& words)
    {
        words.clear();
        const std::unique_ptr<FakeEnvArm> noVin =
            vin ? nullptr : std::make_unique<FakeEnvArm>("ECUIO_FAKE_NO_VIN", "1");
        const FakeEnvArm armed("ECUIO_FAKE_FLASH", flash.constData());
        QString uri = k.uri();
        uri.replace(QStringLiteral("identify=0"), QStringLiteral("identify=1"));
        bridge.connectSessionAsync(uri.remove(QStringLiteral("&gap=150")));
        if (!asked) {
            asked = waitsForConsent(bridge);
            if (!asked) {
                return QStringLiteral("no consent asked");
            }
            bridge.consent()->answer(true);
        }
        if (!connects(bridge) || !talks(bridge, 10000)) {
            return QStringLiteral("no talk: ") + k.log.join(QLatin1Char('\n'));
        }
        QVariantMap ask{{QStringLiteral("kind"), action},
                        {QStringLiteral("index"), 0},
                        {QStringLiteral("parked"), true},
                        {QStringLiteral("battery"), true},
                        {QStringLiteral("confirmed"), true}};
        if (action == QLatin1String("flash")) {
            ask.insert(QStringLiteral("ownRestore"), true);
        }
        if (confirm.contains(QStringLiteral("same_car"))) {
            ask.insert(QStringLiteral("sameCar"), true);
        }
        if (confirm.contains(QStringLiteral("candidate"))) {
            if (!spinUntil([&]() { return !op()->candidates().isEmpty(); },
                           10000, 20)) {
                return QStringLiteral("no candidate listed");
            }
            ask.insert(QStringLiteral("candidate"),
                       op()->candidates().first().toMap().value(
                           QStringLiteral("index")));
        }
        QString end;
        QObject scope;
        QObject::connect(op(), &OperationFlow::ended, &scope,
                         [&end, &words](const QString& e, const QString& w) {
                             end = e;
                             words = w;
                         });
        QObject::connect(op(), &OperationFlow::started, &scope,
                         [&end, &words](bool ok, const QString& w) {
                             if (!ok) {
                                 end = QStringLiteral("refused");
                                 words = w;
                             }
                         });
        const QVariantMap began = op()->start(ask);
        if (!began.value(QStringLiteral("ok")).toBool()) {
            end = QStringLiteral("refused");
            words = began.value(QStringLiteral("words")).toString();
        } else if (!spinUntil([&]() { return !end.isEmpty(); }, 30000, 20)) {
            end = QStringLiteral("no end");
        }
        EXPECT_TRUE(disconnectAndWait(bridge));
        return end;
    }
};

QString scenarioFails(const QJsonObject& table, const QJsonObject& sc,
                      const QString& memory)
{
    const QString plugin = sc.value(QStringLiteral("plugin")).toString();
    Front f;
    if (!f.k.setUp(f.bridge, write_plugins::windowed(
                                 plugin == QLatin1String("pinned")
                                     ? write_plugins::pinned_plugin()
                                     : write_plugins::flash_plugin()))) {
        return QStringLiteral("no plugin");
    }
    const FakeEnvArm engine("ECUIO_FAKE_ENGINE_OFF", "1");
    f.bridge.setVehicleLabel(QStringLiteral("bench"));
    QString words;
    const QString held = f.run(QStringLiteral("flash"),
                               sc.value(QStringLiteral("held_vin")).toBool(),
                               table.value(QStringLiteral("held_flash"))
                                   .toString()
                                   .toLatin1(),
                               {}, words);
    const QByteArray heldBytes = digestOf(memory);
    if (held != QLatin1String("recovery_needed") ||
        heldBytes != table.value(QStringLiteral("held_sha256")).toString().toLatin1()) {
        return QStringLiteral("held: %1 %2 %3")
            .arg(held, QString::fromLatin1(heldBytes), words);
    }
    for (const QJsonValue& v : sc.value(QStringLiteral("steps")).toArray()) {
        const QJsonObject s = v.toObject();
        const QByteArray before = digestOf(memory);
        const QString end = f.run(
            s.value(QStringLiteral("action")).toString(),
            s.value(QStringLiteral("vin")).toBool(),
            s.value(QStringLiteral("flash")).toString().toLatin1(),
            s.value(QStringLiteral("confirm")).toArray(), words);
        const QByteArray want =
            s.value(QStringLiteral("bytes")).toString() == QLatin1String("held")
                ? before
                : table.value(QStringLiteral("image_sha256")).toString().toLatin1();
        const QByteArray now = digestOf(memory);
        const bool refusedInItsWords =
            end != QLatin1String("refused") ||
            words.contains(s.value(QStringLiteral("words")).toString());
        if (end != s.value(QStringLiteral("end")).toString() || now != want ||
            !refusedInItsWords) {
            return QStringLiteral("%1: %2, bytes %3: %4")
                .arg(s.value(QStringLiteral("row")).toString(), end,
                     QString::fromLatin1(now), words);
        }
    }
    return {};
}

}

TEST(BridgeTest, EachRecoveryCaseOfTheParityTableEndsAsHavneCliAndPython)
{
    QFile file(QString::fromStdString(
        TEST_SOURCE("tests/fixtures/recovery-parity.json")));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QJsonObject table = QJsonDocument::fromJson(file.readAll()).object();
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    for (const QJsonValue& v : table.value(QStringLiteral("scenarios")).toArray()) {
        const QJsonObject sc = v.toObject();
        const QString name = sc.value(QStringLiteral("name")).toString();
        const QString memory = dir.filePath(name + QStringLiteral(".bin"));
        // trap: a path outruns the fake page's 32-byte value
        qputenv("ECUIO_FAKE_FLASH_MEMORY", memory.toUtf8());
        const QString why = scenarioFails(table, sc, memory);
        qunsetenv("ECUIO_FAKE_FLASH_MEMORY");
        const QJsonValue gap =
            sc.value(QStringLiteral("gaps")).toObject().value(QStringLiteral("app"));
        if (gap.isString()) {
            EXPECT_FALSE(why.isEmpty())
                << name.toStdString() << ": the app reaches it now: drop the gap";
        } else {
            EXPECT_TRUE(why.isEmpty())
                << name.toStdString() << ": " << why.toStdString();
        }
    }
}

#endif
