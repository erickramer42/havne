#include "test_one_store_support.h"

namespace {

QUrl scratchUrl(const QTemporaryDir& dir, const QString& name)
{
    return QUrl::fromLocalFile(dir.filePath(name));
}

QVariantMap onlyPlugin(SessionBridge& bridge)
{
    const QVariantList all = bridge.plugins();
    return all.size() == 1 ? all.at(0).toMap() : QVariantMap();
}

}

TEST(BridgeTest, SetupFilePastItsBoundIsRefusedUnread)
{
    SettingsDir settings;
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QFile big(dir.filePath(QStringLiteral("big.json")));
    ASSERT_TRUE(big.open(QIODevice::WriteOnly));
    ASSERT_TRUE(big.resize(SessionBridge::setupFileMaxBytes + 1));
    big.close();
    Logged l;
    const QVariantMap r =
        l.bridge.readSetupFile(scratchUrl(dir, QStringLiteral("big.json")));
    EXPECT_FALSE(ok(r));
    EXPECT_EQ(words(r), "The file is over 64 MiB, a setup file's most");
    EXPECT_NE(l.lines().find("Setup file not read"), std::string::npos)
        << l.lines();
}

TEST(BridgeTest, SetupFileGivesItsFactsOnlyToAPluginItBrings)
{
    SettingsDir settings;
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QUrl url = scratchUrl(dir, QStringLiteral("havne-setup.json"));
    QString sha;
    {
        Logged l;
        ASSERT_TRUE(ok(l.bridge.keepSignalText(
            QString::fromUtf8(signalFile(QStringLiteral("Trip"))), QString(),
            QString(), QStringLiteral("v1"))));
        const QVariantMap saved = l.bridge.saveSetupFile(
            QStringLiteral(R"({"vehicles":{"list":[]}})"), url);
        ASSERT_TRUE(ok(saved)) << words(saved);
        EXPECT_EQ(saved.value(QStringLiteral("plugins")).toInt(), 1);
        sha = onlyPlugin(l.bridge).value(QStringLiteral("sha256")).toString();
        ASSERT_TRUE(ok(l.bridge.removePlugin(sha)));
    }
    QFile f(url.toLocalFile());
    ASSERT_TRUE(f.open(QIODevice::ReadOnly));
    const QByteArray text = f.readAll();
    EXPECT_TRUE(text.startsWith(R"({"havne_setup":1,"vehicles":)")) << text.left(40).constData();
    EXPECT_TRUE(text.contains(R"("importedFor":"v1")"));

    Logged l;
    const QVariantMap read = l.bridge.readSetupFile(url);
    ASSERT_TRUE(ok(read)) << words(read);
    const QVariantMap listed =
        read.value(QStringLiteral("plugins")).toList().at(0).toMap();
    EXPECT_EQ(listed.value(QStringLiteral("id")).toString(), "trip");
    EXPECT_EQ(listed.value(QStringLiteral("here")).toString(), "");
    const QVariantMap none = l.bridge.restoreSetupPlugins({});
    const QVariantList done = none.value(QStringLiteral("plugins")).toList();
    ASSERT_EQ(done.size(), 1);
    EXPECT_TRUE(ok(done.at(0).toMap())) << words(done.at(0).toMap());
    QVariantMap back = onlyPlugin(l.bridge);
    EXPECT_EQ(back.value(QStringLiteral("sha256")).toString(), sha);
    EXPECT_TRUE(back.value(QStringLiteral("mine")).toBool());
    EXPECT_EQ(back.value(QStringLiteral("importedFor")).toString(), "")
        << "a vehicle the restore didn't add takes no import";

    ASSERT_TRUE(ok(l.bridge.removePlugin(sha)));
    ASSERT_TRUE(ok(l.bridge.readSetupFile(url)));
    ASSERT_TRUE(ok(l.bridge.restoreSetupPlugins(
        {{QStringLiteral("v1"), QStringLiteral("v7")}})));
    back = onlyPlugin(l.bridge);
    EXPECT_EQ(back.value(QStringLiteral("importedFor")).toString(), "v7");

    ASSERT_TRUE(ok(l.bridge.readSetupFile(url)));
    ASSERT_TRUE(ok(l.bridge.restoreSetupPlugins(
        {{QStringLiteral("v1"), QStringLiteral("v9")}})));
    EXPECT_EQ(onlyPlugin(l.bridge).value(QStringLiteral("importedFor")).toString(),
              "v7")
        << "a plugin here already keeps its own facts";
    EXPECT_EQ(l.bridge.restoreSetupPlugins({}).value(QStringLiteral("plugins"))
                  .toList()
                  .size(),
              0)
        << "a restore takes what one read holds, once";
}
