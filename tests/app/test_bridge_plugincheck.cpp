#include <gtest/gtest.h>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

#include <string>

#include "../test_paths.h"
#include "bridge_support.h"
#include "plugins/pluginstore.h"

namespace {

QByteArray fixture(const char* name)
{
    QFile f(QString::fromStdString(ECUIO_PLUGIN_FIXTURES + "/") +
            QString::fromUtf8(name));
    EXPECT_TRUE(f.open(QIODevice::ReadOnly)) << name;
    return f.readAll();
}

QString str(const QVariantMap& m, const char* key)
{
    return m.value(QString::fromUtf8(key)).toString();
}

bool flag(const QVariantMap& m, const char* key)
{
    return m.value(QString::fromUtf8(key)).toBool();
}

QVariantList list(const QVariantMap& m, const char* key)
{
    return m.value(QString::fromUtf8(key)).toList();
}

QList<QVariantMap> golden(const char* name, const char* type)
{
    QFile f(QString::fromStdString(TEST_SOURCE("tests/golden/cli/")) +
            QString::fromUtf8(name));
    EXPECT_TRUE(f.open(QIODevice::ReadOnly)) << name;
    QList<QVariantMap> out;
    for (const QByteArray& line : f.readAll().split('\n')) {
        const QVariantMap o =
            QJsonDocument::fromJson(line).object().toVariantMap();
        if (str(o, "type") == QString::fromUtf8(type)) {
            out << o;
        }
    }
    return out;
}

QVariantMap checkedOf(SessionBridge& bridge, const QByteArray& bytes)
{
    QTemporaryDir from;
    const QString id = QJsonDocument::fromJson(bytes)
                           .object()
                           .value(QStringLiteral("id"))
                           .toString();
    const QVariantMap r = bridge.readImport(
        writeScratch(from.path(), QStringLiteral("p.json"), bytes));
    EXPECT_TRUE(flag(r, "ok")) << str(r, "words").toStdString();
    for (const QVariant& v : bridge.plugins()) {
        if (str(v.toMap(), "id") == id) {
            return bridge.checkPlugin(str(v.toMap(), "sha256"));
        }
    }
    ADD_FAILURE() << "the plugin isn't in the store";
    return {};
}

QString fixturesWords()
{
    return QStringLiteral(
        "Value fixtures run from a plugin's folder with havne-cli plugins "
        "check: a packed plugin carries none");
}

}

TEST(BridgeTest, PluginCheckSaysWhatTheCliSaysOfAFailingPageAndAnOldCore)
{
    SettingsDirScope dir;
    SessionBridge bridge;
    const QVariantMap c = checkedOf(bridge, fixture("pages-bad.json"));
    ASSERT_TRUE(flag(c, "ok"));
    EXPECT_FALSE(flag(c, "nothingToFix"));

    QList<QVariantMap> failing;
    for (const QVariantMap& o : golden("plugins-check-pages-bad.jsonl", "page")) {
        if (!flag(o, "ok")) {
            failing << o;
        }
    }
    ASSERT_EQ(failing.size(), 3) << "the golden holds three failing pages";
    EXPECT_EQ(c.value(QStringLiteral("pageCount")).toInt(), 3);
    const QVariantList pages = list(c, "pages");
    ASSERT_EQ(pages.size(), failing.size());
    for (int i = 0; i < pages.size(); ++i) {
        const QVariantMap p = pages.at(i).toMap();
        EXPECT_EQ(str(p, "file"), str(failing.at(i), "file"));
        EXPECT_EQ(str(p, "form"), str(failing.at(i), "form"));
        EXPECT_EQ(str(p, "name"), str(failing.at(i), "name"));
        EXPECT_EQ(str(p, "words"), str(failing.at(i), "words"));
        EXPECT_TRUE(str(p, "text").endsWith(str(p, "words")));
    }

    const QList<QVariantMap> core =
        golden("plugins-check-pages-bad.jsonl", "requires_core");
    ASSERT_EQ(core.size(), 1);
    const QVariantList old = list(c, "requiresCore");
    ASSERT_EQ(old.size(), 1);
    EXPECT_EQ(str(old.at(0).toMap(), "words"), str(core.at(0), "warning"));
    EXPECT_EQ(str(old.at(0).toMap(), "declared"), str(core.at(0), "declared"));
    EXPECT_EQ(str(old.at(0).toMap(), "needs"), str(core.at(0), "needs"));

    const QList<QVariantMap> bare =
        golden("plugins-check-pages-bad.jsonl", "no_gauge");
    ASSERT_EQ(bare.size(), 1);
    const QVariantList noGauge = list(c, "noGauge");
    ASSERT_EQ(noGauge.size(), 1);
    EXPECT_EQ(str(noGauge.at(0).toMap(), "words"), str(bare.at(0), "words"));
    EXPECT_EQ(str(noGauge.at(0).toMap(), "key"), str(bare.at(0), "key"));
    EXPECT_EQ(str(noGauge.at(0).toMap(), "variant"), str(bare.at(0), "variant"));
    EXPECT_EQ(str(noGauge.at(0).toMap(), "signal"), str(bare.at(0), "name"));

    const QList<QVariantMap> variantLines =
        golden("plugins-check-pages-bad.jsonl", "variant");
    ASSERT_EQ(variantLines.size(), 1);
    const QVariantList variants = list(c, "variants");
    ASSERT_EQ(variants.size(), 1);
    EXPECT_EQ(str(variants.at(0).toMap(), "license"),
              str(variantLines.at(0), "license"));
    EXPECT_FALSE(flag(variants.at(0).toMap(), "shareAlike"));
    EXPECT_EQ(str(c, "conversation"), QString());
    EXPECT_TRUE(list(c, "plans").isEmpty());
    EXPECT_EQ(str(c, "fixtures"), fixturesWords());
}

TEST(BridgeTest, PluginCheckSaysNothingToFixOfACleanPluginAndTheLicenseOfEachVariant)
{
    const QByteArray clean = fixture("packed.json");
    {
        SettingsDirScope dir;
        SessionBridge bridge;
        const QVariantMap c = checkedOf(bridge, clean);
        ASSERT_TRUE(flag(c, "ok"));
        EXPECT_TRUE(flag(c, "nothingToFix"));
        EXPECT_TRUE(list(c, "pages").isEmpty());
        EXPECT_TRUE(list(c, "requiresCore").isEmpty());
        EXPECT_TRUE(list(c, "noGauge").isEmpty());
        ASSERT_EQ(list(c, "variants").size(), 1);
        EXPECT_EQ(str(list(c, "variants").at(0).toMap(), "text"),
                  QStringLiteral("Variant 'base' is under MIT"));
        EXPECT_EQ(str(c, "fixtures"), fixturesWords());
    }
    {
        QByteArray old = clean;
        ASSERT_TRUE(old.contains("\"core\": \"0.7.2\""));
        old.replace("\"core\": \"0.7.2\"", "\"core\": \"0.7.1\"");
        SettingsDirScope dir;
        SessionBridge bridge;
        const QVariantMap c = checkedOf(bridge, old);
        EXPECT_FALSE(flag(c, "nothingToFix"));
        const QVariantList core = list(c, "requiresCore");
        ASSERT_EQ(core.size(), 1);
        EXPECT_EQ(str(core.at(0).toMap(), "declared"), QStringLiteral("0.7.1"));
        EXPECT_EQ(str(core.at(0).toMap(), "needs"), QStringLiteral("0.7.2"));
        EXPECT_EQ(str(core.at(0).toMap(), "words"),
                  QStringLiteral(
                      "the data files use \"gauge\", which core reads from "
                      "0.7.2 on: raise the manifest's \"requires\" core to "
                      "0.7.2, so an older Havne names that version instead "
                      "of refusing a signal file"));
    }
    {
        QByteArray shared = clean;
        ASSERT_TRUE(shared.contains("\"license\": \"MIT\""));
        shared.replace("\"license\": \"MIT\"", "\"license\": \"CC-BY-SA-4.0\"");
        SettingsDirScope dir;
        SessionBridge bridge;
        const QVariantMap c = checkedOf(bridge, shared);
        ASSERT_EQ(list(c, "variants").size(), 1);
        const QVariantMap v = list(c, "variants").at(0).toMap();
        EXPECT_TRUE(flag(v, "shareAlike"));
        EXPECT_EQ(str(v, "license"), QStringLiteral("CC-BY-SA-4.0"));
        EXPECT_EQ(str(v, "words"),
                  QStringLiteral(
                      "variant 'base' holds data under CC-BY-SA-4.0, a "
                      "share-alike license: whoever passes the plugin on "
                      "keeps that license and the variant's source with it"));
        EXPECT_EQ(str(v, "text"),
                  QStringLiteral(
                      "Variant 'base' holds data under CC-BY-SA-4.0, a "
                      "share-alike license: whoever passes the plugin on "
                      "keeps that license and the variant's source with it"));
        EXPECT_TRUE(flag(c, "nothingToFix"))
            << "a license is said, not a thing to fix";
    }
}

TEST(BridgeTest, PluginCheckNamesAConversationAndItsPlansAsTheCliDoes)
{
    SettingsDirScope dir;
    SessionBridge bridge;
    const QVariantMap c = checkedOf(bridge, fixture("operation.json"));
    ASSERT_TRUE(flag(c, "ok"));

    const QList<QVariantMap> talk =
        golden("plugins-check-operation.jsonl", "conversation");
    ASSERT_EQ(talk.size(), 1);
    QStringList ecus;
    for (const QVariant& e : list(talk.at(0), "ecus")) {
        ecus << str(e.toMap(), "id");
    }
    EXPECT_EQ(str(c, "conversation"),
              QStringLiteral(
                  "Its conversation talks to %1 (%2 services, %3 security "
                  "levels)")
                  .arg(ecus.join(QStringLiteral(", ")))
                  .arg(list(talk.at(0), "services").size())
                  .arg(list(talk.at(0), "security").size()));

    const QList<QVariantMap> plans =
        golden("plugins-check-operation.jsonl", "operation");
    const QVariantList named = list(c, "plans");
    ASSERT_EQ(plans.size(), 3);
    ASSERT_EQ(named.size(), plans.size());
    for (int i = 0; i < plans.size(); ++i) {
        EXPECT_EQ(named.at(i).toString(),
                  QStringLiteral("Plan %1, \"%2\": a %3 of class %4 on %5")
                      .arg(str(plans.at(i), "id"), str(plans.at(i), "title"),
                           str(plans.at(i), "kind"), str(plans.at(i), "class"),
                           str(plans.at(i), "ecu")));
    }
}

TEST(BridgeTest, PluginCheckReadsTheKeptCopyAndChangesNothing)
{
    SettingsDirScope dir;
    SessionBridge bridge;
    (void)checkedOf(bridge, fixture("pages-bad.json"));

    const auto snapshot = [] {
        QStringList files;
        const QDir root(PluginStore::root());
        for (const QString& name : root.entryList(QDir::Files, QDir::Name)) {
            QFile f(root.filePath(name));
            EXPECT_TRUE(f.open(QIODevice::ReadOnly));
            files << name + QLatin1Char('=') +
                         QString::fromLatin1(f.readAll().toHex());
        }
        return files;
    };
    const QStringList before = snapshot();
    const QVariantList plugins = bridge.plugins();
    ASSERT_EQ(plugins.size(), 1);
    const QString sha = str(plugins.at(0).toMap(), "sha256");
    const QVariantMap first = bridge.checkPlugin(sha);
    EXPECT_EQ(bridge.checkPlugin(sha), first) << "the same copy says the same";
    EXPECT_EQ(snapshot(), before) << "the store's files are as they were";
    EXPECT_EQ(bridge.plugins(), plugins);

    const QVariantMap none = bridge.checkPlugin(QStringLiteral("0123"));
    EXPECT_FALSE(flag(none, "ok"));
    EXPECT_EQ(str(none, "words"), QStringLiteral("The store has no such plugin"));
}
