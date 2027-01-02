
#include <gtest/gtest.h>

#include <QFile>
#include <QRegularExpression>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariant>

#include <cstring>
#include <initializer_list>
#include <utility>
#include <vector>

#include "bridge_support.h"

TEST(BridgeTest, ARowSaysWhenItIsUntickedUnaskedOrHidden)
{
    {
        SignalListModel model;
        ecuio_signal_def_t defs[2];
        ecuio_signal_set_t set;
        buildTestSignalSet(defs, set);
        model.setSignalSet(&set);
        ASSERT_GT(model.tickedCount(), 0);
        int changes = 0;
        QObject::connect(&model, &SignalListModel::tickedCountChanged,
                         [&changes]() { ++changes; });
        model.setSignalSet(nullptr);
        EXPECT_EQ(model.tickedCount(), 0);
        EXPECT_EQ(changes, 1);

        model.setSignalSet(&set);
        ASSERT_GT(model.tickedCount(), 0);
        ecuio_signal_set_t none = set;
        none.count = 0;
        model.setSignalSet(&none);
        EXPECT_EQ(model.tickedCount(), 0);
    }
    {
        SignalListModel model;
        model.setSignalSet(ecuio_obd2_signal_set());
        int counted = 0;
        QObject::connect(&model, &SignalListModel::unaskedCountChanged,
                         [&counted]() { ++counted; });
        const auto rowOf = [&model](uint16_t id) {
            for (int r = 0; r < model.rowCount(); ++r) {
                if (model.data(model.index(r), SignalListModel::IdRole)
                        .toUInt() == id) {
                    return model.index(r);
                }
            }
            return QModelIndex();
        };
        const QModelIndex throttle = rowOf(ECUIO_OBD2_SIG_THROTTLE_ID);
        const QModelIndex fuel = rowOf(ECUIO_OBD2_SIG_FUEL_LEVEL_ID);
        const QModelIndex rpm = rowOf(ECUIO_OBD2_SIG_RPM_ID);
        ASSERT_TRUE(throttle.isValid() && fuel.isValid() && rpm.isValid());
        EXPECT_FALSE(
            model.data(throttle, SignalListModel::UnaskedRole).toBool());

        model.applyUnasked(
            {ECUIO_OBD2_SIG_THROTTLE_ID, ECUIO_OBD2_SIG_FUEL_LEVEL_ID});
        EXPECT_TRUE(
            model.data(throttle, SignalListModel::UnaskedRole).toBool());
        EXPECT_TRUE(model.data(fuel, SignalListModel::UnaskedRole).toBool());
        EXPECT_FALSE(model.data(rpm, SignalListModel::UnaskedRole).toBool());
        EXPECT_EQ(model.unaskedCount(), 2);
        EXPECT_EQ(counted, 1);

        model.applyUnsupported({ECUIO_OBD2_SIG_FUEL_LEVEL_ID});
        EXPECT_EQ(model.unaskedCount(), 1);

        model.applyUnasked({ECUIO_OBD2_SIG_RPM_ID});
        EXPECT_FALSE(
            model.data(throttle, SignalListModel::UnaskedRole).toBool());
        EXPECT_TRUE(model.data(rpm, SignalListModel::UnaskedRole).toBool());
        EXPECT_EQ(model.unaskedCount(), 1);

        model.setSignalSet(ecuio_obd2_signal_set());
        EXPECT_EQ(model.unaskedCount(), 0);
        EXPECT_FALSE(model
                         .data(rowOf(ECUIO_OBD2_SIG_RPM_ID),
                               SignalListModel::UnaskedRole)
                         .toBool());
    }
    {
        SignalListModel model;
        model.setSignalSet(ecuio_obd2_signal_set());
        const int b3 = obd2RowOf(ECUIO_OBD2_PID_SIG_ID(0x55, 1));
        const int coolant = obd2RowOf(ECUIO_OBD2_SIG_COOLANT_TEMP_ID);
        const int rpm = obd2RowOf(ECUIO_OBD2_SIG_RPM_ID);
        ASSERT_GE(b3, 0);
        ASSERT_GE(coolant, 0);
        ASSERT_GE(rpm, 0);
        const auto why = [&model](int row) {
            return model.data(model.index(row), SignalListModel::HiddenWhyRole)
                .toString();
        };
        EXPECT_EQ(why(b3), QString()) << "a shown row says nothing";

        model.applyAbsent(
            {ECUIO_OBD2_PID_SIG_ID(0x55, 1), ECUIO_OBD2_SIG_COOLANT_TEMP_ID});
        EXPECT_EQ(why(b3), QStringLiteral("absent"));
        EXPECT_EQ(why(coolant), QStringLiteral("absent"));

        std::vector<std::pair<int, int>> spans;
        QObject::connect(
            &model, &SignalListModel::dataChanged, &model,
            [&](const QModelIndex& from, const QModelIndex& to,
                const QList<int>& roles) {
                if (roles.contains(SignalListModel::HiddenWhyRole)) {
                    spans.emplace_back(from.row(), to.row());
                }
            });
        ecuio_channel_support_t car{};
        car.flags = ECUIO_SUPPORT_PROBED;
        car.rx_id = 0x7E8;
        car.generation = 1;
        car.ranges = 0x1;
        std::memset(car.pid_bitmap, 0xFF, 4);
        car.pid_bitmap[(0x05 - 1) / 8] &=
            static_cast<uint8_t>(~(0x80u >> ((0x05 - 1) % 8)));
        model.applyUnsupported(unsupportedIds(&car, 1));
        EXPECT_EQ(why(coolant), QStringLiteral("unsupported"))
            << "the bitmaps' reason comes first";
        EXPECT_EQ(why(b3), QStringLiteral("absent"))
            << "the bitmaps say nothing of 0x55";
        EXPECT_EQ(why(rpm), QString()) << "a PID the bitmaps list is shown";
        ASSERT_EQ(spans.size(), 1u) << "one judgment, one notification";
        EXPECT_EQ(spans[0], std::make_pair(coolant, coolant))
            << "the range is the one row whose reason changed";

        model.applyAbsent({});
        EXPECT_EQ(why(b3), QString());
        EXPECT_EQ(why(coolant), QStringLiteral("unsupported"));
    }
    {
        const auto hiddenOf = [](const QByteArray& text) {
            ecuio_signal_file_t* file = nullptr;
            EXPECT_EQ(ecuio_signal_file_load(text.constData(),
                                             static_cast<size_t>(text.size()),
                                             &file),
                      ECUIO_OK)
                << ecuio_last_error_detail();
            const ecuio_signal_set_t* set = ecuio_signal_file_set(file);
            SignalListModel model;
            model.setSignalSet(set, file);
            std::vector<uint16_t> ids;
            for (uint32_t i = 0; i < set->count; ++i) {
                ids.push_back(set->defs[i].id);
            }
            model.applyAbsent(ids);
            const QVariantList rows = model.hiddenSignals();
            ecuio_signal_file_free(file);
            return rows;
        };
        const QByteArray one =
            R"({"havne_signals":1,"name":"One","source":{"name":"t"},)"
            R"("ecus":[{"id":"a","rx":"7E8","name":"Engine"}],"signals":[)"
            R"({"key":"s1","name":"S1","ecu":"a","read":{"service":"22","number":"1000"},"field":{"byte":0}}]})";
        const QByteArray two =
            R"({"havne_signals":1,"name":"Two","source":{"name":"t"},)"
            R"("ecus":[{"id":"a","rx":"7E8","name":"Engine"},{"id":"b","rx":"7E9"}],"signals":[)"
            R"({"key":"s1","name":"S1","ecu":"a","read":{"service":"22","number":"1000"},"field":{"byte":0}},)"
            R"({"key":"s2","name":"S2","ecu":"b","read":{"service":"22","number":"1001"},"field":{"byte":0}}]})";
        const QVariantList alone = hiddenOf(one);
        ASSERT_EQ(alone.size(), 1);
        EXPECT_FALSE(alone.at(0).toMap().contains(QStringLiteral("module")))
            << "a set of one module names none";
        const QVariantList both = hiddenOf(two);
        ASSERT_EQ(both.size(), 2);
        EXPECT_EQ(both.at(0).toMap().value(QStringLiteral("module")).toString(),
                  QStringLiteral("Engine"))
            << "the module's name";
        EXPECT_EQ(both.at(1).toMap().value(QStringLiteral("module")).toString(),
                  QStringLiteral("B"))
            << "its id, upper case, where it has no name";
        EXPECT_EQ(both.at(1).toMap().value(QStringLiteral("name")).toString(),
                  QStringLiteral("S2"));
    }
}

TEST(BridgeTest,
     TheGaugesPickIsEachCellsFirstRefAndASessionThatAsksNothingTakesNone)
{
    {
        const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();
        const auto cells = [](std::initializer_list<QStringList> lists) {
            QVariantList out;
            for (const QStringList& refs : lists) {
                out.append(refs);
            }
            return out;
        };
        EXPECT_EQ(SessionBridge::gaugeIds(obd2, nullptr,
                                          cells({{QStringLiteral("key:none"),
                                                  QStringLiteral("id:7006"),
                                                  QStringLiteral("id:7003")},
                                                 {},
                                                 {QStringLiteral("id:99")},
                                                 {QStringLiteral("id:7003")},
                                                 {QStringLiteral("id:7006")}})),
                  (std::vector<uint16_t>{7006, 7003}));
        EXPECT_TRUE(SessionBridge::gaugeIds(
                        nullptr, nullptr, cells({{QStringLiteral("id:7003")}}))
                        .empty());

        const QByteArray text =
            R"({"havne_signals":1,"name":"Pick","source":{"name":"t"},)"
            R"("extends":"obd2","ecus":[{"id":"pcm","rx":"7E8"}],"signals":[)"
            R"({"key":"rpm","name":"RPM","read":{"service":"22","number":"1E1C"},)"
            R"("field":{"byte":0,"bits":16}},)"
            R"({"key":"own","name":"Own","read":{"service":"22","number":"1E1D"},)"
            R"("field":{"byte":0,"bits":8}}]})";
        ecuio_signal_file_t* file = nullptr;
        ASSERT_EQ(ecuio_signal_file_load(text.constData(),
                                         static_cast<size_t>(text.size()),
                                         &file),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_signal_set_t* set = ecuio_signal_file_set(file);
        const ecuio_signal_def_t* own = ecuio_signal_file_find(file, "own");
        ASSERT_NE(own, nullptr);
        EXPECT_EQ(SessionBridge::gaugeIds(set, file,
                                          cells({{QStringLiteral("id:7003")},
                                                 {QStringLiteral("key:own")}})),
                  (std::vector<uint16_t>{ECUIO_OBD2_SIG_RPM_ID, own->id}));
        EXPECT_EQ(SessionBridge::gaugeIds(set, file,
                                          cells({{QStringLiteral("key:rpm")}})),
                  std::vector<uint16_t>{ECUIO_OBD2_SIG_RPM_ID});
        EXPECT_TRUE(
            SessionBridge::gaugeIds(
                set, file, cells({{QStringLiteral("id:%1").arg(own->id)}}))
                .empty())
            << "a file's own signal answers to its key alone";
        ecuio_signal_file_free(file);
    }
    {
        ScratchDir root;
        RootedBridge bridge(root);
        bridge.setRecording(true);
        LogTap log(bridge);
        bridge.setPickGauges(
            {QVariant(QStringList{QStringLiteral("id:7006")})});
        ASSERT_TRUE(
            connectNow(bridge, QStringLiteral("mock://demo?profile=obd2"))
                .isEmpty());
        bridge.signalModel()->toggleSubscribed(0);
        spinLoop(400);
        EXPECT_TRUE(log.filter(QRegularExpression(QStringLiteral("^Asking ")))
                        .isEmpty())
            << log.join('\n').toStdString();
        EXPECT_EQ(bridge.signalModel()->unaskedCount(), 0);
        ASSERT_TRUE(disconnectAndWait(bridge));
        const QStringList folders = recordingFolders(root.path());
        ASSERT_EQ(folders.size(), 1);
        const QByteArray events =
            readFile(root.path() + QLatin1Char('/') + folders[0] +
                     QStringLiteral("/events.log"));
        EXPECT_FALSE(events.contains("\npick  ")) << events.toStdString();
    }
}

TEST(BridgeTest, LiveListFollowsAFilterOfWordsPlottedRowsAndGroups)
{
    {
        SignalFilter f;
        int changes = 0;
        QObject::connect(&f, &SignalFilter::changed,
                         [&changes]() { ++changes; });
        EXPECT_FALSE(f.active());
        EXPECT_TRUE(
            f.matches(QStringLiteral("RPM"), QStringLiteral("RPM"), 1, false));

        f.setText(QStringLiteral("  COOL   temp "));
        EXPECT_TRUE(f.active());
        EXPECT_TRUE(f.matches(QStringLiteral("Coolant Temp"),
                              QStringLiteral("°C"), 1, false));
        EXPECT_FALSE(f.matches(QStringLiteral("Engine Oil Temp"),
                               QStringLiteral("°C"), 1, false))
            << "every word";
        f.setText(QStringLiteral("temp °c"));
        EXPECT_TRUE(f.matches(QStringLiteral("Engine Oil Temp"),
                              QStringLiteral("°C"), 1, false))
            << "a word in the unit";
        f.setText(QStringLiteral("psi"));
        EXPECT_TRUE(f.matches(QStringLiteral("Fuel Pressure"),
                              QStringLiteral("psi"), 3, false));
        EXPECT_FALSE(f.matches(QStringLiteral("Fuel Pressure"),
                               QStringLiteral("kPa"), 3, false));
        f.setText(QString());
        EXPECT_FALSE(f.active());

        f.setPlottedOnly(true);
        EXPECT_FALSE(
            f.matches(QStringLiteral("RPM"), QStringLiteral("RPM"), 1, false));
        EXPECT_TRUE(
            f.matches(QStringLiteral("RPM"), QStringLiteral("RPM"), 1, true));
        f.setPlottedOnly(false);

        f.toggleGroup(ECUIO_SIGNAL_GROUP_ENGINE);
        EXPECT_TRUE(f.chosen(ECUIO_SIGNAL_GROUP_ENGINE));
        EXPECT_TRUE(f.matches(QStringLiteral("RPM"), QString(),
                              ECUIO_SIGNAL_GROUP_ENGINE, false));
        EXPECT_FALSE(f.matches(QStringLiteral("MAF"), QString(),
                               ECUIO_SIGNAL_GROUP_AIR, false));
        f.toggleGroup(ECUIO_SIGNAL_GROUP_AIR);
        EXPECT_TRUE(f.matches(QStringLiteral("MAF"), QString(),
                              ECUIO_SIGNAL_GROUP_AIR, false))
            << "either chosen group";
        f.toggleGroup(200);
        EXPECT_TRUE(f.chosen(ECUIO_SIGNAL_GROUP_OTHER))
            << "an unknown code is Other's";
        EXPECT_TRUE(f.matches(QStringLiteral("DID 1E1C"), QString(), 0, false));
        EXPECT_TRUE(
            f.matches(QStringLiteral("Next year's"), QString(), 250, false));
        EXPECT_EQ(f.groups(), (QVariantList{0, 1, 2}));
        f.toggleGroup(ECUIO_SIGNAL_GROUP_ENGINE);
        EXPECT_FALSE(f.chosen(ECUIO_SIGNAL_GROUP_ENGINE))
            << "a second tap lets it go";

        const QVariantList choices =
            f.groupChoices(QVariantList{3, 1, 1, 200, 0});
        ASSERT_EQ(choices.size(), 3);
        EXPECT_EQ(choices[0].toMap().value(QStringLiteral("code")).toInt(), 0);
        EXPECT_EQ(choices[0].toMap().value(QStringLiteral("name")).toString(),
                  QStringLiteral("Other"));
        EXPECT_EQ(choices[1].toMap().value(QStringLiteral("name")).toString(),
                  QStringLiteral("Engine"));
        EXPECT_EQ(choices[2].toMap().value(QStringLiteral("name")).toString(),
                  QStringLiteral("Fuel"));

        f.clear();
        EXPECT_FALSE(f.active());
        EXPECT_TRUE(f.groups().isEmpty());
        EXPECT_EQ(changes, 11);
    }
    {
        SignalListModel model;
        model.setSignalSet(ecuio_mock_signal_set());
        LiveSignalModel live(&model);
        const int rows = model.rowCount();
        ASSERT_EQ(live.rowCount(), rows);
        EXPECT_EQ(live.shownCount(), rows);
        EXPECT_EQ(live.groups(), (QVariantList{1, 2, 4, 6, 7}))
            << "Engine, Air, Oxygen sensors, Vehicle, Electrical";
        const auto names = [&live]() {
            QStringList n;
            for (int r = 0; r < live.rowCount(); ++r) {
                n << live.data(live.index(r, 0), SignalListModel::NameRole)
                         .toString();
            }
            return n;
        };

        live.filter()->setText(QStringLiteral("temp"));
        EXPECT_EQ(names(), (QStringList{QStringLiteral("Coolant Temp"),
                                        QStringLiteral("Intake Air Temp"),
                                        QStringLiteral("Engine Oil Temp"),
                                        QStringLiteral("Ambient Air Temp")}));
        live.filter()->toggleGroup(ECUIO_SIGNAL_GROUP_AIR);
        EXPECT_EQ(names(), (QStringList{QStringLiteral("Intake Air Temp"),
                                        QStringLiteral("Ambient Air Temp")}));
        live.filter()->clear();
        EXPECT_EQ(live.rowCount(), rows);

        live.filter()->setPlottedOnly(true);
        EXPECT_EQ(live.rowCount(), rows) << "the mock plots every row";
        model.toggleSubscribed(0);
        EXPECT_EQ(live.rowCount(), rows - 1);
        EXPECT_FALSE(names().contains(QStringLiteral("RPM")));
        EXPECT_EQ(live.shownCount(), rows) << "the count before the filter";
        live.filter()->clear();

        model.setSignalSet(ecuio_obd2_signal_set());
        const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
        std::vector<uint16_t> diag;
        for (uint32_t i = 0; i < set->count; ++i) {
            if (set->defs[i].group == ECUIO_SIGNAL_GROUP_DIAGNOSTICS) {
                diag.push_back(set->defs[i].id);
            }
        }
        ASSERT_FALSE(diag.empty());
        EXPECT_TRUE(live.groups().contains(QVariant(8)));
        model.applyAbsent(diag);
        EXPECT_FALSE(live.groups().contains(QVariant(8)));
        EXPECT_EQ(live.shownCount(),
                  model.rowCount() - static_cast<int>(diag.size()));
    }
}
TEST(BridgeTest, ARowsSettledLabelIsItsRoleAndTheFilterMatchesItAndTheName)
{
    SignalListModel model;
    ecuio_signal_def_t defs[2];
    ecuio_signal_set_t set;
    buildTestSignalSet(defs, set);
    model.setSignalSet(&set);
    LiveSignalModel live(&model);
    const QModelIndex first = model.index(0);
    const QString name = model.data(first, SignalListModel::NameRole).toString();
    EXPECT_EQ(model.data(first, SignalListModel::SignalLabelRole).toString(),
              name);

    int changed = 0;
    QObject::connect(&model, &QAbstractItemModel::dataChanged,
                     [&changed](const QModelIndex&, const QModelIndex&,
                                const QList<int>& roles) {
                         changed += roles.contains(SignalListModel::SignalLabelRole);
                     });
    const uint16_t id = model.data(first, SignalListModel::IdRole).toUInt();
    const auto ask = [id](const QString& label) {
        return [id, label](uint16_t asked) {
            return asked == id ? label : QString();
        };
    };
    model.refreshLabels(ask(QStringLiteral("Bank 1 Sensor 1")));
    EXPECT_EQ(model.data(first, SignalListModel::SignalLabelRole).toString(),
              QStringLiteral("Bank 1 Sensor 1"));
    EXPECT_EQ(model.data(first, SignalListModel::NameRole).toString(), name)
        << "the name stays the identity";
    EXPECT_EQ(changed, 1);
    model.refreshLabels(ask(QStringLiteral("Bank 1 Sensor 1")));
    EXPECT_EQ(changed, 1) << "an unchanged label notifies nothing";

    live.filter()->setText(QStringLiteral("bank 1"));
    EXPECT_EQ(live.rowCount(), 1) << "the label is matched";
    live.filter()->setText(name.left(3));
    EXPECT_GE(live.rowCount(), 1) << "and the name";
    model.refreshLabels(ask(name));
    EXPECT_EQ(model.data(first, SignalListModel::SignalLabelRole).toString(),
              name);
}
