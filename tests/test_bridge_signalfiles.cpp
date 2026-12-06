
#include "test_bridge_signalfiles_support.h"

#include "exprcheck.h"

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

namespace {

QVariantMap exprValue(const char* ref, double v, double ageMs = 0)
{
    return {{QStringLiteral("ref"), QString::fromLatin1(ref)},
            {QStringLiteral("value"), v},
            {QStringLiteral("ageMs"), ageMs}};
}

bool exprOk(const QVariantMap& m)
{
    return m.value(QStringLiteral("ok")).toBool();
}

QString exprWhy(const QVariantMap& m)
{
    return m.value(QStringLiteral("why")).toString();
}

} // namespace

TEST(BridgeTest, ExprEditorMarshalsCoreAgainstItsFileAndTheVehicleSet)
{
    SettingsDirScope dir;
    SessionBridge bridge;
    const auto file = [](const char* key, const char* did) {
        return QStringLiteral(
                   R"({"havne_signals":2,"name":"%1","extends":"obd2",)"
                   R"("source":{"name":"t"},"ecus":[{"id":"pcm","rx":"7E8"}],)"
                   R"("signals":[{"key":"%1","name":"N %1","read":)"
                   R"({"service":"22","number":"%2"},"field":{"byte":0}},)"
                   R"({"key":"2nd","name":"Second","read":{"service":"22",)"
                   R"("number":"F40F"},"field":{"byte":0}},)"
                   R"({"key":"label","name":"Label","kind":"text","read":)"
                   R"({"service":"22","number":"F40E"},"field":{"byte":0}},)"
                   R"({"key":"twice","name":"Twice","kind":"computed",)"
                   R"("expr":"%1 * 2"}]})")
            .arg(QLatin1String(key), QLatin1String(did));
    };
    ExprEditor e;
    EXPECT_FALSE(exprOk(e.check({}, QStringLiteral("1 + 1")))) << "no file";
    EXPECT_FALSE(exprOk(e.evaluate({})));
    EXPECT_TRUE(e.names().isEmpty());
    const QVariantMap bad = e.setFile(QStringLiteral("{not json"));
    EXPECT_FALSE(exprOk(bad));
    EXPECT_FALSE(bad.value(QStringLiteral("words")).toString().isEmpty());

    ASSERT_TRUE(exprOk(e.setFile(file("oil", "F40D"))));
    EXPECT_FALSE(
        exprOk(e.check(QStringLiteral("twice"), QStringLiteral("twice + 1"))))
        << "a circle through the signal being edited";
    EXPECT_TRUE(exprOk(e.check({}, QStringLiteral("twice + 1"))));
    for (const QVariant& n : e.names()) {
        const QVariantMap row = n.toMap();
        const QString name = row.value(QStringLiteral("name")).toString();
        if (name == QStringLiteral("Second")) {
            EXPECT_FALSE(row.value(QStringLiteral("usable")).toBool());
            EXPECT_TRUE(row.value(QStringLiteral("why"))
                            .toString()
                            .contains(QStringLiteral("digit")));
        } else if (name == QStringLiteral("Label")) {
            EXPECT_FALSE(row.value(QStringLiteral("usable")).toBool());
            EXPECT_FALSE(row.value(QStringLiteral("why")).toString().isEmpty());
        }
    }

    ASSERT_TRUE(exprOk(e.check({}, QStringLiteral("oil - obd2.rpm"))));
    QVariantMap r = e.evaluate({exprValue("oil", 1)});
    EXPECT_FALSE(r.value(QStringLiteral("hasValue")).toBool());
    EXPECT_EQ(exprWhy(r), QStringLiteral("missing"));
    EXPECT_EQ(r.value(QStringLiteral("leafName")).toString(),
              QStringLiteral("RPM"));
    ASSERT_TRUE(exprOk(e.check({}, QStringLiteral("oil + 1"))));
    r = e.evaluate({exprValue("oil", 1, 10000)});
    EXPECT_EQ(exprWhy(r), QStringLiteral("stale"));
    EXPECT_GT(r.value(QStringLiteral("boundMs")).toDouble(), 0.0);
    EXPECT_EQ(exprWhy(e.evaluate(
                  {exprValue("nope", 1), exprValue("oil", std::nan(""))})),
              QStringLiteral("missing"));
    EXPECT_TRUE(e.evaluate({exprValue("nope", 1), exprValue("oil", 2)})
                    .value(QStringLiteral("hasValue"))
                    .toBool());
    ASSERT_TRUE(exprOk(e.check({}, QStringLiteral("oil / obd2.rpm"))));
    EXPECT_EQ(
        exprWhy(e.evaluate({exprValue("oil", 1), exprValue("obd2.rpm", 0)})),
        QStringLiteral("noNumber"));
    EXPECT_FALSE(exprOk(e.check({}, QStringLiteral("bost"))));
    EXPECT_FALSE(exprOk(e.evaluate({exprValue("oil", 1)})))
        << "a refused check leaves nothing to work out";

    const QVariantMap names = e.readNames(
        QStringLiteral("boost * 2 + obd2.map - boost + max(sec, 3)"));
    EXPECT_EQ(names.value(QStringLiteral("names")).toStringList(),
              (QStringList{"boost", "obd2.map", "sec"}));
    const QVariantMap refused = e.readNames(QStringLiteral("boost +"));
    EXPECT_FALSE(exprOk(refused));
    EXPECT_TRUE(
        refused.value(QStringLiteral("names")).toStringList().isEmpty());

    const auto keep = [&](const char* key, const char* did) {
        return bridge.keepSignalText(file(key, did), {}, {}, {})
            .value(QStringLiteral("profiles"))
            .toStringList()
            .value(0);
    };
    const QString mine = keep("mine", "D100");
    const QString theirs = keep("theirs", "D200");
    const QString profile =
        bridge.vehicleSet({QStringLiteral("obd2"), mine, theirs}, mine)
            .value(QStringLiteral("profile"))
            .toString();
    ASSERT_TRUE(exprOk(e.setFile(file("mine", "D100"))));
    EXPECT_FALSE(exprOk(e.check({}, QStringLiteral("mine + theirs"))))
        << "the own file alone has no 'theirs'";
    const QString text = bridge.vehicleSetText(profile);
    ASSERT_FALSE(text.isEmpty());
    EXPECT_TRUE(bridge.vehicleSetText(QStringLiteral("obd2")).isEmpty());
    ASSERT_TRUE(exprOk(e.setVehicleFile(text)));
    EXPECT_TRUE(
        exprOk(e.check({}, QStringLiteral("mine + theirs + obd2.rpm"))));
    QStringList refs;
    for (const QVariant& n : e.names()) {
        refs << n.toMap().value(QStringLiteral("ref")).toString();
    }
    EXPECT_TRUE(refs.contains(QStringLiteral("theirs")));
    ASSERT_TRUE(exprOk(e.setVehicleFile({})));
    EXPECT_FALSE(exprOk(e.check({}, QStringLiteral("mine + theirs"))))
        << "back to the own file";
    removeEveryPlugin(bridge);
}
