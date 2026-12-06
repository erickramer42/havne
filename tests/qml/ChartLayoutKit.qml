
import QtQuick
import QtTest
import App

TestCase {
    property alias stripChart: stripChart

    readonly property int chartW: 400

    readonly property int chartH: 200

    function opts(over) {
        const o = { gapMs: 3000, minSpanUnits: 20,
                    measure: text => 7 * text.length,
                    format: (v, decimals, unit) => Number(v).toFixed(decimals)
                                                   + (unit !== "" ? " " + unit : "") }
        for (const k in over)
            o[k] = over[k]
        return o
    }

    function series(row, pairs, decimals, unit) {
        return { row: row, samples: [].concat.apply([], pairs), decimals: decimals || 0, unit: unit || "" }
    }

    function layout(seriesList, over) {
        return ChartLayout.layout(seriesList, chartW, chartH, opts(over))
    }

    function near(actual, expected, tolerance, what) {
        verify(Math.abs(actual - expected) <= tolerance,
               what + ": " + actual + ", expected " + expected + " ± " + tolerance)
    }

    Component {
        id: stripChart
        StripChart { shownW: 400; shownH: 200 }
    }

    function ramp(row, unit, lo, hi) {
        return series(row, [[0, lo], [10000, (lo + hi) / 2], [20000, hi]], 0, unit)
    }
}
