
#include <gtest/gtest.h>

#include <QStringList>
#include <QTemporaryDir>
#include <QVariant>

#include <cstdio>

#include "obdbimport.h"
#include "bridge_support.h"

namespace {
QUrl obdbUrl()
{
    return QUrl::fromLocalFile(QString::fromStdString(ECUIO_OBDB_FIXTURE));
}

} // namespace

TEST(BridgeTest, ObdbPreviewKeepsNothingUntilKeptAndARefusalNamesNoPath)
{
    {
        {
            SettingsDirScope dir;
            SessionBridge bridge;
            LogTap log(bridge);

            QVariantMap r = bridge.previewObdb(
                obdbUrl(), 2021, QStringLiteral("Daily driver OBDb"));
            ASSERT_TRUE(isOk(r))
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
            ASSERT_TRUE(isOk(r))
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

            r = bridge.keepObdbPlugin(QString(), false);
            EXPECT_FALSE(isOk(r));
            EXPECT_EQ(r.value(QStringLiteral("words")).toString().toStdString(),
                      "No OBDb set is waiting: import it again");
            ASSERT_TRUE(isOk(bridge.previewObdb(obdbUrl(), 2019,
                                                QStringLiteral("Other OBDb"))));
            bridge.dropObdb();
            EXPECT_FALSE(isOk(bridge.keepObdbPlugin(QString(), false)));
            ASSERT_TRUE(isOk(bridge.previewObdb(obdbUrl(), 2019,
                                                QStringLiteral("Other OBDb"))));
            QTemporaryDir from;
            EXPECT_FALSE(isOk(
                bridge.previewObdb(writeScratch(from.path(), "x.json", "[]"), 0,
                                   QStringLiteral("Other OBDb"))));
            EXPECT_FALSE(isOk(bridge.keepObdbPlugin(QString(), false)));
            EXPECT_EQ(bridge.plugins().size(), 1);
        }
        {
            SettingsDirScope dir;
            QTemporaryDir from;
            const QString folder =
                from.path() + QStringLiteral("/jdoe-private");
            SessionBridge bridge;
            LogTap log(bridge);
            QVariantMap r = bridge.previewObdb(
                writeScratch(folder, "car.json", "{\"commands\": 3}"), 0,
                QStringLiteral("A OBDb"));
            EXPECT_FALSE(isOk(r));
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
