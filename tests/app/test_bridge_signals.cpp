
#include <cmath>
#include <gtest/gtest.h>

#include <QHash>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariant>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "bridge_support.h"

TEST(BridgeTest, TheBridgeShowsAWindowsEnvelopeAndRecordsDecodedUnits)
{
    {
        static ecuio_signal_def_t defs[2] = {};
        defs[0] = {};
        defs[0].id = 1;
        defs[0].kind = ECUIO_VALUE_UINT;
        defs[0].message_id = 0x123u;
        defs[0].bit_length = 8;
        defs[0].scale = 1.0;
        strncpy(defs[0].name, "Byte", sizeof(defs[0].name) - 1);
        defs[1] = {};
        defs[1].id = 2;
        defs[1].kind = ECUIO_VALUE_HEX;
        defs[1].message_id = 0x123u;
        defs[1].byte_length = 1;
        defs[1].scale = 1.0;
        strncpy(defs[1].name, "Byte as hex", sizeof(defs[1].name) - 1);
        static ecuio_signal_set_t set = {};
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = 2;
        set.defs = defs;
        ASSERT_EQ(ecuio_profile_register("test-newest", &set, nullptr),
                  ECUIO_OK);

        SessionBridge bridge;
        ASSERT_TRUE(
            connectNow(bridge, "mock://newest?profile=test-newest").isEmpty());
        spinLoop(150);
        const int batches = bridge.signalBatchCount();
        uint64_t at = 0;
        for (const char* hex : {"14", "1E", "0A"}) {
            ecuio_value_t values[2] = {};
            values[0].signal_id = 1;
            values[0].kind = ECUIO_VALUE_UINT;
            values[0].value =
                static_cast<double>(std::strtol(hex, nullptr, 16));
            values[1].signal_id = 2;
            values[1].kind = ECUIO_VALUE_HEX;
            values[1].text = hex;
            values[1].text_len = 2;
            ecuio_value_batch_t batch = {};
            batch.timestamp_us = at += 1000;
            batch.arbitration_id = 0x123;
            batch.count = 2;
            batch.values = values;
            bridge.dispatchValuesForTesting(batch);
        }
        ASSERT_TRUE(spinUntil(
            [&]() { return bridge.signalBatchCount() > batches; }, 2000));

        SignalListModel* model = bridge.signalModel();
        ASSERT_EQ(model->rowCount(), 2);
        EXPECT_EQ(model->data(model->index(0, 0), SignalListModel::ValueRole)
                      .toDouble(),
                  10.0)
            << "the newest";
        EXPECT_EQ(
            model->data(model->index(0, 0), SignalListModel::WindowHighRole)
                .toDouble(),
            30.0)
            << "the Dashboard's peak hold sees the window's highest";
        EXPECT_EQ(
            model->data(model->index(0, 0), SignalListModel::WindowLowRole)
                .toDouble(),
            10.0);
        EXPECT_EQ(model->roleNames().value(SignalListModel::WindowHighRole),
                  "windowHigh");
        EXPECT_EQ(model->roleNames().value(SignalListModel::WindowLowRole),
                  "windowLow");
        EXPECT_EQ(model->data(model->index(1, 0), SignalListModel::TextRole)
                      .toString(),
                  QStringLiteral("0A"));
        const QVariantList chart = model->chartData();
        ASSERT_EQ(chart.size(), 1);
        QList<double> samples;
        for (const QVariant& v : chart.at(0).toMap().value("samples").toList())
            samples << v.toDouble();
        EXPECT_EQ(samples, (QList<double>{2, 30, 3, 10}))
            << "the peak at 2 ms and the low, which is the newest, at 3 ms";
        ASSERT_TRUE(disconnectAndWait(bridge));
        EXPECT_EQ(ecuio_profile_unregister("test-newest"), ECUIO_OK);
    }
    {
        ScratchDir root;
        RootedBridge bridge(root);
        EXPECT_EQ(bridge.unitSystem(), 0);
        int changes = 0;
        QObject::connect(&bridge, &SessionBridge::unitSystemChanged,
                         [&changes]() { ++changes; });
        bridge.setUnitSystem(7);
        EXPECT_EQ(bridge.unitSystem(), 0);
        bridge.setUnitSystem(1);
        bridge.setUnitSystem(1);
        EXPECT_EQ(bridge.unitSystem(), 1);
        EXPECT_EQ(changes, 1);
        EXPECT_NEAR(bridge.displayValue(QStringLiteral("km/h"), 160.0),
                    99.4193907579734, 1e-9);
        EXPECT_EQ(bridge.displayUnit(QStringLiteral("km/h")),
                  QStringLiteral("mph"));
        EXPECT_EQ(bridge.displayValue(QStringLiteral("%"), 42.0), 42.0);

        bridge.setRecording(true);
        ASSERT_TRUE(connectNow(bridge, "mock://units").isEmpty());
        ASSERT_TRUE(spinUntil(
            [&bridge]() { return bridge.signalBatchCount() > 2; }, 5000));
        SignalListModel* model = bridge.signalModel();
        bool sawMph = false;
        for (int r = 0; r < model->rowCount(); ++r) {
            sawMph = sawMph ||
                     model->data(model->index(r, 0), SignalListModel::UnitRole)
                             .toString() == QStringLiteral("mph");
        }
        EXPECT_TRUE(sawMph) << "no row shows mph under imperial";
        ASSERT_TRUE(disconnectAndWait(bridge));

        const QStringList folders = recordingFolders(root.path());
        ASSERT_EQ(folders.size(), 1);
        const QByteArray signalsCsv =
            readFile(root.path() + QStringLiteral("/") + folders.first() +
                     QStringLiteral("/signals.csv"));
        EXPECT_TRUE(signalsCsv.contains(",0C0::3.0:8,"))
            << signalsCsv.left(400).toStdString();
        EXPECT_TRUE(signalsCsv.contains(",km/h"))
            << "the recording should keep km/h";
        EXPECT_FALSE(signalsCsv.contains("mph"))
            << "the recording followed the display";
    }
}

TEST(BridgeTest, TheModelChartsPlottedRowsShowsTextAndLabelsAndConvertsUnits)
{
    {
        SignalListModel model;
        ecuio_signal_def_t defs[2];
        ecuio_signal_set_t set;
        buildTestSignalSet(defs, set);
        defs[1].kind = ECUIO_VALUE_HEX;
        model.setSignalSet(&set);

        const QModelIndex row0 = model.index(0, 0);
        const QModelIndex row1 = model.index(1, 0);
        EXPECT_FALSE(model.data(row0, SignalListModel::IsTextRole).toBool());
        EXPECT_TRUE(model.data(row1, SignalListModel::IsTextRole).toBool());
        EXPECT_TRUE(model.data(row0, SignalListModel::SubscribedRole).toBool());
        EXPECT_FALSE(
            model.data(row1, SignalListModel::SubscribedRole).toBool());
        EXPECT_EQ(model.subscribedCount(), 1);
        int ticks = 0;
        QObject::connect(&model, &SignalListModel::ticksChanged,
                         [&ticks]() { ++ticks; });
        model.toggleSubscribed(1);
        EXPECT_EQ(ticks, 1);
        EXPECT_TRUE(model.data(row1, SignalListModel::SubscribedRole).toBool());
        EXPECT_EQ(model.subscribedCount(), 1);
        EXPECT_EQ(model.tickedCount(), 2) << "a log counts the ticked text row";
        const QString textName =
            model.data(row1, SignalListModel::NameRole).toString();
        const QString textKey =
            model.data(row1, SignalListModel::KeyRole).toString();
        ASSERT_FALSE(textKey.isEmpty());
        EXPECT_EQ(model.plottedKeys(), QStringList{textKey});
        EXPECT_EQ(model.tickedIds(), std::vector<uint16_t>{2001});
        EXPECT_EQ(model.plottedIds(), (std::vector<uint16_t>{1001, 2001}));
        EXPECT_FALSE(model.data(row1, SignalListModel::HasValueRole).toBool());
        EXPECT_EQ(model.data(row1, SignalListModel::TextRole).toString(),
                  QString());

        QList<int> notified;
        QObject::connect(&model, &QAbstractItemModel::dataChanged,
                         [&notified](const QModelIndex& topLeft,
                                     const QModelIndex&,
                                     const QList<int>& roles) {
                             if (topLeft.row() == 1)
                                 notified = roles;
                         });
        model.updateTexts({{uint16_t(2001), QStringLiteral("62 F1 90")}}, 10);
        EXPECT_EQ(model.data(row1, SignalListModel::TextRole).toString(),
                  QStringLiteral("62 F1 90"));
        EXPECT_TRUE(model.data(row1, SignalListModel::HasValueRole).toBool());
        EXPECT_NE(model.data(row1, SignalListModel::AgeMsRole).toInt(), -1);
        EXPECT_TRUE(notified.contains(SignalListModel::TextRole));
        EXPECT_TRUE(notified.contains(SignalListModel::HasValueRole));
        EXPECT_TRUE(notified.contains(SignalListModel::AgeMsRole));
        EXPECT_TRUE(model.chartData().isEmpty()) << "a text row was plotted";

        model.updateTexts({{uint16_t(1001), QStringLiteral("no")}}, 11);
        EXPECT_FALSE(model.data(row0, SignalListModel::HasValueRole).toBool());
        EXPECT_EQ(model.data(row0, SignalListModel::TextRole).toString(),
                  QString());

        model.toggleSubscribed(1);
        EXPECT_FALSE(
            model.data(row1, SignalListModel::SubscribedRole).toBool());
        EXPECT_TRUE(model.tickedIds().empty());
        model.setPlotChoices({textName}, {});
        EXPECT_EQ(ticks, 3);
        EXPECT_TRUE(model.data(row1, SignalListModel::SubscribedRole).toBool());
        model.setPlotChoices({}, {textName});
        EXPECT_FALSE(
            model.data(row1, SignalListModel::SubscribedRole).toBool());
        EXPECT_TRUE(model.unplottedKeys().isEmpty());
        model.setPlotChoices({textName}, {textName});
        EXPECT_TRUE(model.data(row1, SignalListModel::SubscribedRole).toBool());
        EXPECT_EQ(model.tickedCount(), 2);
    }
    {
        SignalListModel model;
        ecuio_signal_def_t defs[2];
        ecuio_signal_set_t set;
        buildTestSignalSet(defs, set);
        static const ecuio_enum_entry_t kGears[] = {
            {0, "Park"}, {3, "Drive"}, {7, "Low"}};
        defs[1].kind = ECUIO_VALUE_ENUM;
        defs[1].table_first = 1;
        defs[1].table_count = 2;
        set.enums = kGears;
        set.enum_count = 3;
        model.setSignalSet(&set);

        const QModelIndex row0 = model.index(0, 0);
        const QModelIndex row1 = model.index(1, 0);
        EXPECT_EQ(model.data(row1, SignalListModel::LabelRole).toString(),
                  QString())
            << "a label before any value";
        QList<int> notified;
        QObject::connect(&model, &QAbstractItemModel::dataChanged,
                         [&notified](const QModelIndex& topLeft,
                                     const QModelIndex&,
                                     const QList<int>& roles) {
                             if (topLeft.row() <= 1)
                                 notified = roles;
                         });
        model.updateValues({{uint16_t(2001), 3.0}, {uint16_t(1001), 3.0}}, 10);
        EXPECT_EQ(model.data(row1, SignalListModel::LabelRole).toString(),
                  QStringLiteral("Drive"));
        EXPECT_TRUE(notified.contains(SignalListModel::LabelRole));
        EXPECT_EQ(model.data(row0, SignalListModel::LabelRole).toString(),
                  QString())
            << "a number row has no label";
        model.updateValues({{uint16_t(2001), 7.0}}, 11);
        EXPECT_EQ(model.data(row1, SignalListModel::LabelRole).toString(),
                  QStringLiteral("Low"));
        model.updateValues({{uint16_t(2001), 0.0}}, 12);
        EXPECT_EQ(model.data(row1, SignalListModel::LabelRole).toString(),
                  QString());
        model.updateValues({{uint16_t(2001), 5.0}}, 13);
        EXPECT_EQ(model.data(row1, SignalListModel::LabelRole).toString(),
                  QString())
            << "a raw value with no label shows its number";
        EXPECT_DOUBLE_EQ(
            model.data(row1, SignalListModel::ValueRole).toDouble(), 5.0);
    }
}
TEST(BridgeTest, AFlippedRowShowsTheOtherUnitSystemAndTheKeysOutliveASet)
{
    SignalListModel model;
    ecuio_signal_def_t defs[2];
    ecuio_signal_set_t set;
    buildTestSignalSet(defs, set);
    strncpy(defs[1].unit, "km/h", sizeof(defs[1].unit) - 1);
    model.setSignalSet(&set);
    model.updateValues({{uint16_t(2001), 100.0}, {uint16_t(1001), 3000.0}}, 1);
    const QModelIndex temp = model.index(1, 0);
    const QModelIndex rpm = model.index(0, 0);
    const QString key = model.data(temp, SignalListModel::KeyRole).toString();
    ASSERT_FALSE(key.isEmpty());

    EXPECT_EQ(model.data(temp, SignalListModel::UnitRole).toString(),
              QStringLiteral("km/h"));
    int flips = 0;
    QObject::connect(&model, &SignalListModel::flippedKeysChanged,
                     [&flips]() { ++flips; });
    model.toggleUnitFlip(1);
    EXPECT_EQ(flips, 1);
    EXPECT_EQ(model.data(temp, SignalListModel::UnitRole).toString(),
              QStringLiteral("mph"));
    EXPECT_NEAR(model.data(temp, SignalListModel::ValueRole).toDouble(),
                62.1371192237334, 1e-9);
    EXPECT_EQ(model.flippedKeys(), QStringList{key});
    EXPECT_EQ(model.data(rpm, SignalListModel::UnitRole).toString(),
              QStringLiteral("RPM"))
        << "the other row keeps the app's system";
    EXPECT_EQ(model.data(temp, SignalListModel::UnitSystemRole).toInt(),
              static_cast<int>(ECUIO_UNITS_IMPERIAL))
        << "the Dashboard converts a cell's levels by the row's system";
    EXPECT_EQ(model.data(rpm, SignalListModel::UnitSystemRole).toInt(),
              static_cast<int>(ECUIO_UNITS_METRIC));

    model.setUnitSystem(ECUIO_UNITS_IMPERIAL);
    EXPECT_EQ(model.data(temp, SignalListModel::UnitRole).toString(),
              QStringLiteral("km/h"))
        << "a flip under imperial is metric";
    EXPECT_EQ(model.data(temp, SignalListModel::UnitSystemRole).toInt(),
              static_cast<int>(ECUIO_UNITS_METRIC));

    model.setSignalSet(&set);
    EXPECT_EQ(model.flippedKeys(), QStringList{key}) << "the keys outlive a set";
    model.setFlippedKeys({key});
    EXPECT_EQ(flips, 1) << "the same keys change nothing";
    model.toggleUnitFlip(1);
    EXPECT_EQ(flips, 2);
    EXPECT_TRUE(model.flippedKeys().isEmpty());
    EXPECT_EQ(model.data(temp, SignalListModel::UnitRole).toString(),
              QStringLiteral("mph"));
    model.toggleUnitFlip(9);
    EXPECT_EQ(flips, 2) << "no such row";
}
