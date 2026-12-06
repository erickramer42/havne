
#include "test_bridge_signalfiles_support.h"

TEST(BridgeTest, AFormat2SignalFileImportsAndIsUsedAsAny)
{
    SettingsDirScope dir;
    SessionBridge bridge;
    const auto keep = [&bridge](const char* format, const char* expr) {
        const QString text =
            QStringLiteral(
                R"({"havne_signals":%1,"name":"Chained","source":{"name":"t"},)"
                R"("ecus":[{"id":"pcm","rx":"7E8"}],"signals":[)"
                R"({"key":"a","name":"A","read":{"service":"22","number":"D100"},)"
                R"("field":{"byte":0,"bits":8}},)"
                R"({"key":"b","name":"B","kind":"computed","expr":"%2"},)"
                R"({"key":"c","name":"C","kind":"computed","expr":"b * 2"}]})")
                .arg(QLatin1String(format), QLatin1String(expr));
        return bridge.keepSignalText(text, QString(), QString(), QString());
    };
    QVariantMap r = keep("2", "max(a, 1)");
    ASSERT_TRUE(isOk(r))
        << r.value(QStringLiteral("words")).toString().toStdString();
    EXPECT_EQ(r.value(QStringLiteral("counts")).toList().value(0).toInt(), 3);
    const QByteArray profile =
        r.value(QStringLiteral("profiles")).toStringList().value(0).toUtf8();
    EXPECT_TRUE(registered(profile.constData())) << profile.constData();

    r = keep("1", "max(a, 1)");
    EXPECT_FALSE(isOk(r));
    EXPECT_TRUE(r.value(QStringLiteral("words"))
                    .toString()
                    .contains(QStringLiteral("\"havne_signals\": 2")))
        << r.value(QStringLiteral("words")).toString().toStdString();

    r = keep("4", "a");
    EXPECT_FALSE(isOk(r));
    EXPECT_TRUE(r.value(QStringLiteral("words"))
                    .toString()
                    .contains(QStringLiteral("format 4")))
        << r.value(QStringLiteral("words")).toString().toStdString();
    EXPECT_EQ(bridge.plugins().size(), 1);

    r = keep("3", "a");
    ASSERT_TRUE(isOk(r))
        << r.value(QStringLiteral("words")).toString().toStdString();
    const QByteArray third =
        r.value(QStringLiteral("profiles")).toStringList().value(0).toUtf8();
    EXPECT_TRUE(registered(third.constData())) << third.constData();
}

namespace {
QVariantList modelRows(SessionBridge& bridge)
{
    SignalListModel* model = bridge.signalModel();
    const QHash<int, QByteArray> roles = model->roleNames();
    QVariantList rows;
    for (int i = 0; i < model->rowCount(); ++i) {
        QVariantMap row;
        for (auto it = roles.begin(); it != roles.end(); ++it) {
            row.insert(QString::fromUtf8(it.value()),
                       model->data(model->index(i, 0), it.key()));
        }
        rows.append(row);
    }
    return rows;
}

QVariantMap rowNamed(const QVariantList& rows, const QString& name)
{
    for (const QVariant& r : rows) {
        if (r.toMap().value(QStringLiteral("name")).toString() == name) {
            return r.toMap();
        }
    }
    return {};
}

QStringList refsOf(const QVariantList& rows)
{
    QStringList refs;
    for (const QVariant& r : rows) {
        refs << r.toMap().value(QStringLiteral("ref")).toString();
    }
    return refs;
}

QString useFile(SessionBridge& bridge, const QByteArray& bytes)
{
    const QVariantMap r = bridge.keepSignalText(
        QString::fromUtf8(bytes), QString(), QString(), QString());
    EXPECT_TRUE(isOk(r))
        << r.value(QStringLiteral("words")).toString().toStdString();
    return r.value(QStringLiteral("profiles")).toStringList().value(0);
}

} // namespace

TEST(BridgeTest, ABuiltInSetsRowsAreReferencedByTheirIds)
{
    SessionBridge bridge;
    ASSERT_TRUE(bridge.connectSession(QStringLiteral("mock://demo")).isEmpty());
    const QVariantList rows = modelRows(bridge);
    ASSERT_GT(rows.size(), 0);
    for (const QVariant& r : rows) {
        const QVariantMap m = r.toMap();
        EXPECT_EQ(
            m.value(QStringLiteral("ref")).toString(),
            QStringLiteral("id:%1").arg(m.value(QStringLiteral("id")).toInt()))
            << m.value(QStringLiteral("name")).toString().toStdString();
    }
    EXPECT_EQ(
        rowNamed(rows, QStringLiteral("RPM")).value(QStringLiteral("ref")),
        QStringLiteral("id:1001"));
    EXPECT_EQ(refsOf(bridge.profileSignals(QStringLiteral("mock://demo"))),
              refsOf(rows));
    ASSERT_TRUE(disconnectAndWait(bridge));

    const QString obd2 =
        QStringLiteral(
            "replay://%1/2026-10-25-engine-start?profile=obd2&speed=max")
            .arg(QString::fromStdString(ECUIO_REPLAY_FIXTURES));
    ASSERT_TRUE(bridge.connectSession(obd2).isEmpty());
    const QVariantList obd2Rows = modelRows(bridge);
    EXPECT_TRUE(refsOf(obd2Rows).contains(QStringLiteral("id:7003")));
    for (const QString& ref : refsOf(obd2Rows)) {
        EXPECT_TRUE(ref.startsWith(QStringLiteral("id:"))) << ref.toStdString();
    }
    EXPECT_EQ(refsOf(bridge.profileSignals(obd2)), refsOf(obd2Rows));
    EXPECT_EQ(refsOf(bridge.profileSignals(QStringLiteral("elm327://COM9"))),
              refsOf(obd2Rows))
        << "an adapter's default, obd2";
    ASSERT_TRUE(disconnectAndWait(bridge));
}

TEST(BridgeTest, ASignalFilesRowsAreReferencedByTheirKeys)
{
    {
        SettingsDirScope dir;
        SessionBridge bridge;
        QByteArray extending = signalFile(QStringLiteral("Extending"));
        extending.replace(R"("source":{"name":"t"},)",
                          R"("source":{"name":"t"},"extends":"obd2",)");
        const QString profile = useFile(bridge, extending);
        ASSERT_FALSE(profile.isEmpty());
        const QString uri = QStringLiteral("mock://demo?profile=") + profile;
        ASSERT_TRUE(bridge.connectSession(uri).isEmpty());
        const QVariantList rows = modelRows(bridge);
        EXPECT_EQ(
            rowNamed(rows, QStringLiteral("A")).value(QStringLiteral("ref")),
            QStringLiteral("key:a"));
        const QStringList refs = refsOf(rows);
        EXPECT_TRUE(refs.contains(QStringLiteral("id:7003"))) << "obd2's RPM";
        EXPECT_EQ(refs.filter(QStringLiteral("key:")).size(), 1);
        EXPECT_FALSE(refs.contains(QString()));
        EXPECT_EQ(refsOf(bridge.profileSignals(uri)), refs);

        ASSERT_TRUE(disconnectAndWait(bridge));

        ASSERT_EQ(removeEveryPlugin(bridge), 1);
        EXPECT_TRUE(bridge.profileSignals(uri).isEmpty());

        const QString alone =
            useFile(bridge, signalFile(QStringLiteral("Alone")));
        ASSERT_FALSE(alone.isEmpty());
        EXPECT_EQ(refsOf(bridge.profileSignals(
                      QStringLiteral("mock://demo?profile=") + alone)),
                  QStringList{QStringLiteral("key:a")});
    }
    {
        SettingsDirScope dir;
        SessionBridge bridge;
        QByteArray gauged = signalFile(QStringLiteral("Gauged"));
        gauged.replace(
            R"("field":{"byte":0,"bits":8}})",
            R"("field":{"byte":0,"bits":8},)"
            R"("gauge":{"min":10,"max":16,"warn_low":11.5,"warn_high":15.25}})");
        const QString profile = useFile(bridge, gauged);
        ASSERT_FALSE(profile.isEmpty());
        const QVariantList rows = bridge.profileSignals(
            QStringLiteral("mock://demo?profile=") + profile);
        const QVariantMap gauge = rowNamed(rows, QStringLiteral("A"))
                                      .value(QStringLiteral("gauge"))
                                      .toMap();
        EXPECT_EQ(gauge.value(QStringLiteral("min")).toDouble(), 10.0);
        EXPECT_EQ(gauge.value(QStringLiteral("max")).toDouble(), 16.0);
        EXPECT_EQ(gauge.value(QStringLiteral("warnLow")).toDouble(), 11.5);
        EXPECT_EQ(gauge.value(QStringLiteral("warnHigh")).toDouble(), 15.25);

        QByteArray lowOnly =
            signalFile(QStringLiteral("LowOnly"), QStringLiteral("D101"));
        lowOnly.replace(R"("field":{"byte":0,"bits":8}})",
                        R"("field":{"byte":0,"bits":8},)"
                        R"("gauge":{"min":0,"max":100,"warn_low":20}})");
        const QString lowProfile = useFile(bridge, lowOnly);
        ASSERT_FALSE(lowProfile.isEmpty());
        const QVariantMap low =
            rowNamed(bridge.profileSignals(
                         QStringLiteral("mock://demo?profile=") + lowProfile),
                     QStringLiteral("A"))
                .value(QStringLiteral("gauge"))
                .toMap();
        EXPECT_TRUE(low.contains(QStringLiteral("warnLow")));
        EXPECT_FALSE(low.contains(QStringLiteral("warnHigh")));

        const QVariantList plain =
            bridge.profileSignals(QStringLiteral("mock://demo"));
        ASSERT_FALSE(plain.isEmpty());
        for (const QVariant& row : plain) {
            EXPECT_TRUE(
                row.toMap().value(QStringLiteral("gauge")).toMap().isEmpty());
        }
    }
}

TEST(BridgeTest, ProfileSignalsGivesTheProfilesRows)
{
    SessionBridge bridge;
    const QVariantList mock =
        bridge.profileSignals(QStringLiteral("mock://demo"));
    ASSERT_EQ(mock.size(), static_cast<int>(ecuio_mock_signal_set()->count));
    const QVariantMap rpm = rowNamed(mock, QStringLiteral("RPM"));
    EXPECT_EQ(rpm.value(QStringLiteral("id")).toInt(), 1001);
    EXPECT_EQ(rpm.value(QStringLiteral("ref")).toString(),
              QStringLiteral("id:1001"));
    EXPECT_EQ(rpm.value(QStringLiteral("unit")).toString(),
              QStringLiteral("RPM"));
    EXPECT_FALSE(rpm.value(QStringLiteral("isText")).toBool());
    EXPECT_FALSE(rpm.value(QStringLiteral("isEnum")).toBool());
    EXPECT_EQ(rpm.value(QStringLiteral("group")).toInt(),
              static_cast<int>(ECUIO_SIGNAL_GROUP_ENGINE));
    EXPECT_EQ(rpm.value(QStringLiteral("decimals")).toInt(), 0);
    EXPECT_NEAR(rpm.value(QStringLiteral("rangeHigh")).toDouble(), 65535 * 0.25,
                1e-9);

    for (const char* none :
         {"mock://demo?profile=uds-generic", "mock://demo?profile=no-such",
          "mock://demo?profile=raw", "replay://somewhere", "bogus://x",
          "mock://demo?profile="}) {
        EXPECT_TRUE(bridge.profileSignals(QString::fromLatin1(none)).isEmpty())
            << none;
    }
}

TEST(BridgeTest, ProfileOfUriIsTheProfileCoreChooses)
{
    EXPECT_EQ(SessionBridge::profileOfUri(
                  QStringLiteral("mock://demo?profile=raw&profile=obd2")),
              QStringLiteral("obd2"));
    EXPECT_EQ(SessionBridge::profileOfUri(QStringLiteral("Mock://demo")),
              QString());
}
