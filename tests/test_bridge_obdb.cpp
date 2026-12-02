// File/layer: tests/test_bridge_obdb.cpp | GTest + QtCore/Network, app-layer tests
// Testing: BRIDGE: ObdbImportTest, BridgeTest.Obdb* (test_bridge)
//
// Cases for an OBDb set imported in the app.

#include <gtest/gtest.h>

#include <QStringList>
#include <QTemporaryDir>
#include <QVariant>

#include <cstdio>

#include "obdbimport.h"
#include "sessionbridge.h"   // SessionBridge + FrameListModel
#include <ecuio/profile.h>
#include <ecuio/signals.h>
#include <ecuio/version.h>
#include <ecuio/serial.h>
#include <ecuio/signal_sets.h>
#include "ecuio/internal.h" // core's recorder seams (a failed write)
#include <ecuio/obdb.h> // ECUIO_OBDB_MAX_BYTES
#include "bridge_support.h"

// ---- An OBDb set imported in the app (ADR-0051's appendix of 2026-11-06)
namespace {

QByteArray obdbFixture()
{
    return readFile(QString::fromStdString(ECUIO_OBDB_FIXTURE));
}

QUrl obdbUrl()
{
    return QUrl::fromLocalFile(QString::fromStdString(ECUIO_OBDB_FIXTURE));
}

} // namespace

TEST(ObdbImportTest, AConversionIsKnownByItsSourceBlockAndNotASetIsRefused)
{
    {
        {
            const ObdbImport::Preview p =
                ObdbImport::read(obdbFixture(), 0, QString());
            ASSERT_TRUE(p.ok);
            EXPECT_TRUE(ObdbImport::isConversion(p.json));
            EXPECT_FALSE(
                ObdbImport::isConversion(signalFile(QStringLiteral("X"))));
            QByteArray byHand = p.json;
            byHand.replace("Converted to Havne's signal-file format",
                           "By hand");
            EXPECT_FALSE(ObdbImport::isConversion(byHand));
            QByteArray otherSource = p.json;
            otherSource.replace("OBDb editors and contributors", "Someone");
            EXPECT_FALSE(ObdbImport::isConversion(otherSource));
            EXPECT_FALSE(ObdbImport::isConversion(QByteArray()));
        }
        {
            ObdbImport::Preview p =
                ObdbImport::read("{\"ecu\": 1}", 0, QString());
            EXPECT_FALSE(p.ok);
            EXPECT_TRUE(p.words.startsWith(
                QStringLiteral("Not an OBDb set Havne can read: ")))
                << p.words.toStdString();
            EXPECT_TRUE(p.json.isEmpty());
            p = ObdbImport::read(
                QByteArray(static_cast<qsizetype>(ECUIO_OBDB_MAX_BYTES) + 1,
                           ' '),
                0, QString());
            EXPECT_FALSE(p.ok);
            EXPECT_EQ(p.words.toStdString(),
                      "The file is over 1 MiB, an OBDb set's most");
            const QVariantMap r = ObdbImport::report(p, QStringLiteral("X"), 0);
            EXPECT_FALSE(r.value(QStringLiteral("ok")).toBool());
            EXPECT_FALSE(r.contains(QStringLiteral("converted")));
        }
    }
    {
        /* ADR-0043's year: a typed VIN's, spaces dropped and upper-cased; none
     * for a position 10 that isn't a year code or a text that isn't a VIN */
        EXPECT_EQ(
            ObdbImport::modelYear(QStringLiteral("1FAFAKE10M0000001"), 2027),
            2021);
        EXPECT_EQ(
            ObdbImport::modelYear(QStringLiteral("1fa fake10m 0000001"), 2027),
            2021);
        EXPECT_EQ(
            ObdbImport::modelYear(QStringLiteral("1FAFAKE13Y0000001"), 2027),
            2000)
            << "2030 is still ahead";
        EXPECT_EQ(
            ObdbImport::modelYear(QStringLiteral("ZZZFAKE10U0000001"), 2027),
            0);
        EXPECT_EQ(ObdbImport::modelYear(QStringLiteral("1FAFAKE10M"), 2027), 0);
        EXPECT_EQ(ObdbImport::modelYear(QString(), 2027), 0);
    }
}

TEST(BridgeTest, ObdbPreviewKeepsNothingUntilKeptAndARefusalNamesNoPath)
{
    {
        {
            SettingsDirScope dir;
            ASSERT_TRUE(dir.valid());
            SessionBridge bridge;
            QStringList log;
            QObject::connect(&bridge, &SessionBridge::logMessage,
                             [&log](const QString& line) { log << line; });

            QVariantMap r = bridge.previewObdb(
                obdbUrl(), 2021, QStringLiteral("Daily driver OBDb"));
            ASSERT_TRUE(r.value(QStringLiteral("ok")).toBool())
                << r.value(QStringLiteral("words")).toString().toStdString();
            EXPECT_EQ(r.value(QStringLiteral("name")).toString().toStdString(),
                      "Daily driver OBDb");
            EXPECT_EQ(r.value(QStringLiteral("year")).toInt(), 2021);
            EXPECT_EQ(r.value(QStringLiteral("converted")).toInt(), 7);
            EXPECT_TRUE(bridge.plugins().isEmpty()) << "nothing kept yet";
            EXPECT_TRUE(log.contains(
                QStringLiteral("OBDb set read for Daily driver OBDb: "
                               "7 converted, 6 fields differ, "
                               "5 left out (model year 2021)")))
                << log.join(QLatin1Char('\n')).toStdString();

            r = bridge.keepObdbPlugin(QString(), false);
            ASSERT_TRUE(r.value(QStringLiteral("ok")).toBool())
                << r.value(QStringLiteral("words")).toString().toStdString();
            EXPECT_EQ(
                r.value(QStringLiteral("profiles")).toStringList(),
                QStringList{QStringLiteral("plugin.daily-driver-obdb.base")});
            EXPECT_EQ(r.value(QStringLiteral("extends")).toStringList(),
                      QStringList{QStringLiteral("obd2")});
            EXPECT_TRUE(r.value(QStringLiteral("obdb")).toBool());
            EXPECT_EQ(bridge.plugins().size(), 1);
            EXPECT_TRUE(log.contains(
                QStringLiteral("Plugin from OBDb: Daily driver OBDb 1.0.0 "
                               "(plugin.daily-driver-obdb.base)")))
                << log.join(QLatin1Char('\n')).toStdString();

            // Kept once: a second keep, or one after a drop, has nothing to keep
            r = bridge.keepObdbPlugin(QString(), false);
            EXPECT_FALSE(r.value(QStringLiteral("ok")).toBool());
            EXPECT_EQ(r.value(QStringLiteral("words")).toString().toStdString(),
                      "No OBDb set is waiting: import it again");
            ASSERT_TRUE(
                bridge
                    .previewObdb(obdbUrl(), 2019, QStringLiteral("Other OBDb"))
                    .value(QStringLiteral("ok"))
                    .toBool());
            bridge.dropObdb();
            EXPECT_FALSE(bridge.keepObdbPlugin(QString(), false)
                             .value(QStringLiteral("ok"))
                             .toBool());
            // A refused preview leaves none pending either
            ASSERT_TRUE(
                bridge
                    .previewObdb(obdbUrl(), 2019, QStringLiteral("Other OBDb"))
                    .value(QStringLiteral("ok"))
                    .toBool());
            QTemporaryDir from;
            EXPECT_FALSE(
                bridge
                    .previewObdb(writeScratch(from.path(), "x.json", "[]"), 0,
                                 QStringLiteral("Other OBDb"))
                    .value(QStringLiteral("ok"))
                    .toBool());
            EXPECT_FALSE(bridge.keepObdbPlugin(QString(), false)
                             .value(QStringLiteral("ok"))
                             .toBool());
            EXPECT_EQ(bridge.plugins().size(), 1);
        }
        {
            SettingsDirScope dir;
            ASSERT_TRUE(dir.valid());
            QTemporaryDir from;
            const QString folder =
                from.path() + QStringLiteral("/jdoe-private");
            SessionBridge bridge;
            QStringList log;
            QObject::connect(&bridge, &SessionBridge::logMessage,
                             [&log](const QString& line) { log << line; });
            QVariantMap r = bridge.previewObdb(
                writeScratch(folder, "car.json", "{\"commands\": 3}"), 0,
                QStringLiteral("A OBDb"));
            EXPECT_FALSE(r.value(QStringLiteral("ok")).toBool());
            const QString words = r.value(QStringLiteral("words")).toString();
            EXPECT_TRUE(words.startsWith(QStringLiteral("Not an OBDb set")))
                << words.toStdString();
            r = bridge.previewObdb(
                QUrl::fromLocalFile(folder + QStringLiteral("/gone.json")), 0,
                QStringLiteral("A OBDb"));
            EXPECT_EQ(r.value(QStringLiteral("words")).toString().toStdString(),
                      "Couldn't read the file");
            ASSERT_EQ(log.size(), 2);
            for (const QString& line : log + QStringList{words}) {
                EXPECT_FALSE(line.contains(QStringLiteral("jdoe")))
                    << line.toStdString();
                EXPECT_FALSE(line.contains(QStringLiteral("car.json")))
                    << line.toStdString();
            }
        }
    }
    {
        /* The bridge's year: the typed VIN's, or with "" the session's */
        SessionBridge bridge;
        EXPECT_EQ(bridge.vinModelYear(QString()), 0);
        EXPECT_EQ(bridge.vinModelYear(QStringLiteral("1FAFAKE10M0000001")),
                  2021);
        bridge.identifyForTesting(QStringLiteral("1FAFAKE13Y0000001"));
        EXPECT_EQ(bridge.vinModelYear(QString()), 2000);
        EXPECT_EQ(bridge.vinModelYear(QStringLiteral("  ")), 2000);
        EXPECT_EQ(bridge.vinModelYear(QStringLiteral("1FAFAKE10M0000001")),
                  2021)
            << "a typed VIN is the one asked about";
    }
}
