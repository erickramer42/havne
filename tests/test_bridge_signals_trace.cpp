// File/layer: tests/test_bridge_signals_trace.cpp | GTest + QtCore/Network, app-layer tests
// Testing: BRIDGE: BridgeTest (test_bridge)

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

#include "sessionbridge.h"   // SessionBridge + FrameListModel
#include <ecuio/profile.h>
#include <ecuio/signals.h>
#include <ecuio/version.h>
#include <ecuio/serial.h>
#include <ecuio/signal_sets.h>
#include "ecuio/internal.h" // core's recorder seams (a failed write)
#include <ecuio/obdb.h> // ECUIO_OBDB_MAX_BYTES
#include "bridge_support.h"

// ---------------------------------------------------------------------------
// ADR-0013: the bridge renders the SESSION's profile, not a hardcoded
// set
// ---------------------------------------------------------------------------

TEST(BridgeTest, RawProfileLeavesSignalModelEmpty)
{
    /* A raw session after a mock session must CLEAR the signal model.
     * Failure shape guarded: a setSignalSet that early-returns on NULL
     * without clearing leaves a raw session displaying the PREVIOUS
     * session's rows with no live updates: stale data posing as live.
     * Frames still flow to the Log page; decode alone is silenced. */
    SessionBridge bridge;
    ASSERT_TRUE(bridge.connectSession("mock://profile-then-raw").isEmpty());
    ASSERT_TRUE(spinUntil(
        [&bridge]() { return bridge.signalModel()->rowCount() > 0; }, 5000));
    EXPECT_GT(bridge.signalModel()->rowCount(), 0);

    ASSERT_TRUE(disconnectAndWait(bridge));

    ASSERT_TRUE(bridge.connectSession("mock://profile-raw-stage2?profile=raw")
                    .isEmpty());
    /* Frames keep arriving (mock streams regardless of profile):
     * the Log page stays live while LiveView stays empty. */
    ASSERT_TRUE(spinUntil(
        [&bridge]() { return bridge.frameCount() > 0; }, 5000));
    EXPECT_EQ(bridge.signalModel()->rowCount(), 0);

    bridge.disconnectSession();
}

TEST(BridgeTest, AgeMsRoleEmittedAndRefreshesWhileStalled)
{
    /* Freshness contract: (a) updateValues emits dataChanged carrying
     * AgeMsRole; (b) refreshAges emits over all rows for AgeMsRole
     * ONLY: the stalled-row dimming path; (c) ageMs is -1 before the
     * first sample and a sane clock delta after. ageMs's wall-clock
     * basis is nondeterministic by nature, so assert ranges, not
     * exact values. */
    SignalListModel model;
    ecuio_signal_def_t defs[2];
    ecuio_signal_set_t set;
    buildTestSignalSet(defs, set);
    model.setSignalSet(&set);

    // -1 before any sample
    EXPECT_EQ(model.data(model.index(0, 0),
                         SignalListModel::AgeMsRole).toInt(), -1);

    int ageEmissions = 0;
    QObject::connect(&model, &QAbstractItemModel::dataChanged,
        [&ageEmissions](const QModelIndex&, const QModelIndex&,
                        const QList<int>& roles) {
            if (roles.contains(SignalListModel::AgeMsRole)) ++ageEmissions;
        });

    std::vector<std::pair<uint16_t, double>> batch;
    batch.emplace_back(uint16_t(1001), 1500.0);
    model.updateValues(batch, 0);   // deterministic stamp of 0
    EXPECT_GE(ageEmissions, 1);

    const int age = model.data(model.index(0, 0),
                               SignalListModel::AgeMsRole).toInt();
    EXPECT_GE(age, 0);
    EXPECT_LT(age, 5000);   // clock basis sanity, not timing

    const int before = ageEmissions;
    model.refreshAges();   // the stalled-row path
    EXPECT_EQ(ageEmissions, before + 1);

    SignalListModel empty;
    empty.refreshAges();   // no rows: silent, no crash
}

/* ADR-0027 section 1: a vehicle's plotted signals are the rows ticked
 * past the default and unticked from it, read and set by name. The
 * mock's set ranks none, so every numeric row is its default. */
/* The chart's window (LiveViewPage's 10 to 120 s): chartData keeps the
 * samples of the last windowMs before the newest plotted one, and with
 * columns, each slice's lowest and highest in time order and the newest
 * sample, never more than two a slice plus it. Slices are counted from
 * time 0, so the window's first may be partial */
TEST(BridgeTest, ChartDataKeepsTheWindowAndEachSlicesExtremes)
{
    SignalListModel model;
    ecuio_signal_def_t defs[2];
    ecuio_signal_set_t set;
    buildTestSignalSet(defs, set);
    model.setSignalSet(&set);
    /* 1001 rises and falls every second; 2001 tracks the time */
    for (qint64 t = 0; t < 20000; t += 10) {
        const double wave = static_cast<double>((t / 10) % 100 < 50 ? (t / 10) % 50
                                                                    : 50 - (t / 10) % 50);
        model.updateValues({{uint16_t(1001), wave}, {uint16_t(2001), double(t)}}, t);
    }
    const auto samples = [](const QVariantList& data, int s) {
        return data.at(s).toMap().value("samples").toList();
    };

    const QVariantList all = model.chartData();
    ASSERT_EQ(all.size(), 2);
    EXPECT_EQ(samples(all, 1).size(), 2 * 2000) << "no window: every sample";

    const QVariantList win = model.chartData(5000);
    const QVariantList w = samples(win, 1);
    EXPECT_EQ(w.at(0).toDouble(), 19990.0 - 5000.0) << "from the window's start";
    EXPECT_EQ(w.at(w.size() - 2).toDouble(), 19990.0) << "to the newest";
    EXPECT_EQ(w.size(), 2 * 501);

    const int columns = 10;
    const QVariantList cut = model.chartData(5000, columns);
    for (int s = 0; s < 2; ++s) {
        const QVariantList c = samples(cut, s);
        EXPECT_LE(c.size(), 2 * (2 * (columns + 1) + 1)) << s;
        for (int i = 2; i < c.size(); i += 2) {
            EXPECT_LT(c.at(i - 2).toDouble(), c.at(i).toDouble()) << "in time order";
        }
        EXPECT_EQ(c.at(c.size() - 2).toDouble(), 19990.0) << "the newest kept";
    }
    /* Each slice of the wave keeps its own lowest and highest, as the
     * whole window's samples show them */
    const QVariantList full = samples(model.chartData(5000), 0);
    const QVariantList wave = samples(cut, 0);
    const double slice = 5000.0 / columns;
    std::map<int, std::pair<double, double>> want, got;
    const auto note = [&](std::map<int, std::pair<double, double>>& m,
                          const QVariantList& v) {
        for (int i = 0; i < v.size(); i += 2) {
            const int k =
                static_cast<int>(std::floor(v.at(i).toDouble() / slice));
            const double x = v.at(i + 1).toDouble();
            auto it = m.find(k);
            if (it == m.end()) {
                m[k] = {x, x};
            } else {
                it->second.first = std::min(it->second.first, x);
                it->second.second = std::max(it->second.second, x);
            }
        }
    };
    note(want, full);
    note(got, wave);
    EXPECT_EQ(got, want) << "each slice's lowest and highest";
}

TEST(BridgeTest, ATraceSlicesAnyNumericRowInTheUnitSystemAndBreaksOnlyAtAStall)
{
    {
        {
            SignalListModel model;
            ecuio_signal_def_t defs[2];
            ecuio_signal_set_t set;
            buildTestSignalSet(defs, set);
            model.setSignalSet(&set);
            EXPECT_TRUE(model.trace(1001, 5000, 10).isEmpty())
                << "no history yet";
            for (qint64 t = 0; t < 20000; t += 10) {
                const double wave = static_cast<double>(
                    (t / 10) % 100 < 50 ? (t / 10) % 50 : 50 - (t / 10) % 50);
                model.updateValues(
                    {{uint16_t(1001), wave}, {uint16_t(2001), double(t)}}, t);
            }
            const auto chartOf = [&model](int s, qint64 windowMs, int columns) {
                QList<double> out;
                for (const QVariant& v : model.chartData(windowMs, columns)
                                             .at(s)
                                             .toMap()
                                             .value("samples")
                                             .toList())
                    out << v.toDouble();
                return out;
            };
            const std::pair<qint64, int> shapes[] = {
                {0, 0}, {5000, 0}, {5000, 10}, {5000, 300}, {120000, 40}};
            for (const auto& shape : shapes) {
                EXPECT_EQ(model.trace(1001, shape.first, shape.second),
                          chartOf(0, shape.first, shape.second))
                    << shape.first << " ms, " << shape.second << " columns";
                EXPECT_EQ(model.trace(2001, shape.first, shape.second),
                          chartOf(1, shape.first, shape.second))
                    << shape.first << " ms, " << shape.second << " columns";
            }

            const QList<double> plotted = model.trace(1001, 5000, 10);
            model.toggleSubscribed(0);
            ASSERT_EQ(model.chartData().size(), 1) << "Live no longer plots it";
            EXPECT_EQ(model.trace(1001, 5000, 10), plotted)
                << "the Dashboard still traces it";

            model.updateValues({{uint16_t(2001), 1.0}}, 30000);
            const QList<double> own = model.trace(1001, 5000, 0);
            ASSERT_FALSE(own.isEmpty());
            EXPECT_EQ(own.first(), 19990.0 - 5000.0)
                << "the window ends at the row's own newest";

            EXPECT_TRUE(model.trace(4242, 5000, 10).isEmpty()) << "no such def";
            EXPECT_TRUE(model.trace(-1, 5000, 10).isEmpty());
            EXPECT_TRUE(model.trace(1001 + 65536, 5000, 10).isEmpty())
                << "an id past 16 bits is no def's";
        }
        {
            SignalListModel model;
            ecuio_signal_def_t defs[2];
            ecuio_signal_set_t set;
            buildTestSignalSet(defs, set);
            defs[1].kind = ECUIO_VALUE_HEX; /* id 2001, a text row */
            model.setSignalSet(&set);
            model.updateTexts({{uint16_t(2001), QStringLiteral("62 F1 90")}},
                              10);
            model.updateValues({{uint16_t(1001), 5.0}}, 10);
            EXPECT_TRUE(model.trace(2001, 0, 0).isEmpty());
            EXPECT_EQ(model.trace(1001, 0, 0), (QList<double>{10, 5}));
        }
        {
            SignalListModel model;
            ecuio_signal_def_t defs[2];
            ecuio_signal_set_t set;
            buildTestSignalSet(defs, set);
            std::memset(defs[0].unit, 0, sizeof defs[0].unit);
            std::memcpy(defs[0].unit, "km/h", 4);
            model.setSignalSet(&set);
            model.updateValues({{uint16_t(1001), 100.0}}, 0);
            model.updateValues({{uint16_t(1001), 110.0}}, 100);
            model.setUnitSystem(ECUIO_UNITS_IMPERIAL);
            const QList<double> mph = model.trace(1001, 0, 0);
            ASSERT_EQ(mph.size(), 4);
            EXPECT_NEAR(mph.at(1), 100.0 * 0.621371192237334, 1e-9);
            EXPECT_NEAR(mph.at(3), 110.0 * 0.621371192237334, 1e-9);
            model.setUnitSystem(ECUIO_UNITS_METRIC);
            EXPECT_EQ(model.trace(1001, 0, 0),
                      (QList<double>{0, 100, 100, 110}));
        }
        {
            SignalListModel model;
            ecuio_signal_def_t defs[2];
            ecuio_signal_set_t set;
            buildTestSignalSet(defs, set);
            model.setSignalSet(&set);
            const auto breaks = [](const QList<double>& t) {
                int n = 0;
                for (int i = 1; i < t.size(); i += 2) {
                    n += std::isnan(t.at(i)) ? 1 : 0;
                }
                return n;
            };
            qint64 t = 0;
            for (; t < 120000; t += 100) {
                model.updateValues(
                    {{uint16_t(1001), static_cast<double>(t % 900)}}, t);
            }
            const QList<double> narrow = model.trace(1001, 120000, 40);
            ASSERT_GT(narrow.size(), 40);
            EXPECT_EQ(breaks(narrow), 0) << "slices 3 s wide are no stall";

            const qint64 stall = SessionBridge::valueStaleMs() + 500;
            t += stall;
            model.updateValues({{uint16_t(1001), 1.99}}, t);
            t += stall;
            for (const qint64 end = t + 2000; t < end; t += 100) {
                model.updateValues({{uint16_t(1001), 1.0}}, t);
            }
            const QList<double> after = model.trace(1001, 120000, 40);
            EXPECT_EQ(breaks(after), 2) << "one break for each stall";
            bool lone = false;
            for (int i = 3; i + 2 < after.size(); i += 2) {
                lone = lone ||
                       (std::isnan(after.at(i - 2)) && after.at(i) == 1.99 &&
                        std::isnan(after.at(i + 2)));
            }
            EXPECT_TRUE(lone)
                << "the lone sample between the stalls, at its value";
            EXPECT_EQ(breaks(model.trace(1001, 120000, 0)), 2)
                << "unsliced too";
        }
        {
            SignalListModel model;
            ecuio_signal_def_t defs[2];
            ecuio_signal_set_t set;
            buildTestSignalSet(defs, set);
            model.setSignalSet(&set);
            model.updateValues(
                {{uint16_t(1001), std::numeric_limits<double>::quiet_NaN()}},
                1000);
            model.updateValues({{uint16_t(1001), 1.0}}, 1100);
            model.updateValues({{uint16_t(1001), 9.0}}, 1200);
            model.updateValues({{uint16_t(1001), 5.0}}, 1300);
            model.updateValues({{uint16_t(1001), 4.0}}, 1400);
            /* one slice of 5 s holds them all */
            const QList<double> t = model.trace(1001, 5000, 1);
            QList<double> numbers;
            int breaks = 0;
            for (int i = 0; i + 1 < t.size(); i += 2) {
                if (std::isnan(t.at(i + 1))) {
                    ++breaks;
                    EXPECT_TRUE(numbers.isEmpty())
                        << "the break comes first, at its time";
                } else {
                    numbers << t.at(i) << t.at(i + 1);
                }
            }
            EXPECT_GE(breaks, 1);
            EXPECT_EQ(numbers, (QList<double>{1100, 1, 1200, 9, 1400, 4}))
                << "the slice's low, its high and the newest";
        }
    }
    {
        /* Two minutes of windows, each with its lowest, highest and newest apart
     * (three points for each window), fit the ring: the longest trace is whole */
        SignalListModel model;
        ecuio_signal_def_t defs[2];
        ecuio_signal_set_t set;
        buildTestSignalSet(defs, set);
        model.setSignalSet(&set);
        const qint64 longestMs = 120000;
        for (qint64 end = 0; end <= longestMs; end += 100) {
            SignalListModel::WindowValue w;
            w.id = 1001;
            w.last = static_cast<double>(end % 7);
            w.lastMs = end;
            w.min = -1.0;
            w.minMs = end - 60;
            w.max = 50.0;
            w.maxMs = end - 30;
            model.updateWindow({w});
        }
        const QList<double> t = model.trace(1001, longestMs, 0);
        ASSERT_FALSE(t.isEmpty());
        EXPECT_LE(t.first(), 100.0)
            << "the trace reaches back to its window's start";
        EXPECT_EQ(t.at(t.size() - 2), double(longestMs));
    }
}

namespace {

/* The names of the rows the chart plots, in set order */
QStringList plottedRows(const SignalListModel& model)
{
    QStringList names;
    for (int r = 0; r < model.rowCount(); ++r) {
        const QModelIndex i = model.index(r);
        if (model.data(i, SignalListModel::SubscribedRole).toBool()
                && !model.data(i, SignalListModel::HiddenRole).toBool()) {
            names << model.data(i, SignalListModel::NameRole).toString();
        }
    }
    return names;
}

} // namespace

/* A refused row never has a value to draw: it gives its place among the
 * default plotted rows to the next, as a hidden one does, and takes it
 * back once it isn't refused; a tick still plots it. In a set that ranks
 * none, it is no default either */
TEST(BridgeTest, ARefusedRowGivesItsDefaultPlotToTheNext)
{
    SignalListModel model;
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    model.setSignalSet(set);
    const QStringList topSix = plottedRows(model);
    int oilRow = -1;
    for (uint32_t i = 0; i < set->count; ++i) {
        if (std::strcmp(set->defs[i].name, "Engine Oil Temp") == 0) {
            oilRow = static_cast<int>(i);
        }
    }
    ASSERT_GE(oilRow, 0);
    ASSERT_TRUE(topSix.contains(QStringLiteral("Engine Oil Temp")));
    const SignalListModel::Refusal oil{
        static_cast<uint16_t>(set->defs[oilRow].id),
        QStringLiteral("Refused: sub function not supported (7F 01 12)"),
        QStringLiteral("7F 01 12")};

    model.applyRefused({oil});
    QStringList withLoad = topSix;
    withLoad.removeOne(QStringLiteral("Engine Oil Temp"));
    withLoad.prepend(QStringLiteral("Engine Load"));
    EXPECT_EQ(plottedRows(model), withLoad)
        << "rank 7 takes the refused row's place";
    EXPECT_EQ(model.subscribedCount(), SignalListModel::DefaultPlotted);
    model.applyRefused({});
    EXPECT_EQ(plottedRows(model), topSix) << "and gives it back";

    model.applyRefused({oil});
    model.toggleSubscribed(oilRow);
    EXPECT_TRUE(plottedRows(model).contains(QStringLiteral("Engine Oil Temp")))
        << "a tick plots it all the same";

    SignalListModel plain;
    ecuio_signal_def_t defs[2];
    ecuio_signal_set_t two;
    buildTestSignalSet(defs, two);
    plain.setSignalSet(&two);
    ASSERT_EQ(plottedRows(plain).size(), 2)
        << "an unranked set plots every row";
    plain.applyRefused(
        {{static_cast<uint16_t>(defs[1].id),
          QStringLiteral("Refused: request out of range (7F 22 31)"),
          QStringLiteral("7F 22 31")}});
    EXPECT_EQ(plottedRows(plain), QStringList{QStringLiteral("Engine_RPM")});
    EXPECT_EQ(plain.subscribedCount(), 1);
}

/* The chart keeps a peak (ADR-0005's appendix): the vehicle fixture's
 * engine start peaks at 1,261 rpm, and replayed at 100x under obd2,
 * ten seconds of the recording to a window, the chart reaches it. Each
 * sample sits at its frame's time in the recording, in order */
TEST(BridgeTest, TheChartKeepsTheFixturesPeak)
{
    const QString uri =
        QStringLiteral("replay://%1/2026-10-25-engine-start?profile=obd2&speed=100")
            .arg(QString::fromStdString(ECUIO_REPLAY_FIXTURES));
    SessionBridge bridge;
    ASSERT_TRUE(bridge.connectSession(uri).isEmpty());
    SignalListModel* model = bridge.signalModel();
    double peak = 0.0;
    bool ordered = true;
    qint64 lastMs = -1;
    QObject::connect(model, &SignalListModel::valuesUpdated, model, [&]() {
        for (const QVariant& s : model->chartData()) {
            const QVariantMap m = s.toMap();
            if (m.value("name").toString() != QStringLiteral("RPM"))
                continue;
            const QVariantList samples = m.value("samples").toList();
            qint64 prev = -1;
            for (qsizetype i = 0; i + 1 < samples.size(); i += 2) {
                const qint64 t = samples.at(i).toLongLong();
                ordered = ordered && t >= prev && t <= 297446;
                prev = t;
                peak = std::max(peak, samples.at(i + 1).toDouble());
            }
            lastMs = prev;
        }
    });
    ASSERT_TRUE(spinUntil(
        [&bridge]() { return bridge.frameCount() + bridge.droppedFrames() >= 7074; },
        20000));
    spinLoop(300);
    ASSERT_TRUE(disconnectAndWait(bridge));
    EXPECT_NEAR(peak, 1261.25, 0.01) << "the recording's peak, the sheet's 1,261";
    EXPECT_TRUE(ordered) << "times in order, inside the recording";
    EXPECT_GT(lastMs, 290000) << "the last sample near the recording's end";
}
