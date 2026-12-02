// File/layer: tests/qml/tst_plaintext.qml | Qt Quick Test, QML tier
// Testing: QML: QmlTest.plaintext (test_qml)

import QtQuick
import QtQuick.Controls
import QtTest
import App
import AppTest

// A name from a file is drawn as text by the app's own ComboBox and MenuItem
// (the stock ones draw AutoText: markup with an image crashes Qt 6.12's
// Basic style), and a URL naming another host never reaches an Image, a
// Loader or a component (a Text's <img> asks no interceptor: every Text
// sets textFormat, which tests/plaintext_pin.py checks)
TestCase {
    id: testCase
    name: "PlainText"
    when: windowShown
    width: 400
    height: 300
    visible: true

    readonly property string markup: "<img src=\"qrc:/n.png\"><b>x</b>"

    function findText(item, wanted) {
        if (item.text === wanted && item.textFormat !== undefined)
            return item
        for (let i = 0; i < item.children.length; i++) {
            const f = findText(item.children[i], wanted)
            if (f)
                return f
        }
        return null
    }

    function test_aComboBoxDrawsANameAsText() {
        const box = createTemporaryObject(plainBox, testCase)
        verify(box)
        const shown = findText(box, markup)
        verify(shown, "the shown name is a Text")
        compare(shown.textFormat, Text.PlainText)
        box.popup.open()
        tryVerify(() => box.popup.opened)
        const row = findText(box.popup.contentItem, markup)
        verify(row, "the row's name is a Text")
        compare(row.textFormat, Text.PlainText)
        box.popup.close()
    }

    // Basic's look is kept: the current row is bold and the shown text
    // has the stock box's paddings, so the plain box changes only the
    // format
    function test_theBoxKeepsBasicsBoldCurrentRowAndPaddings() {
        const box = createTemporaryObject(twoRowBox, testCase)
        const stock = createTemporaryObject(stockBox, testCase)
        verify(box)
        verify(stock)
        const shown = findText(box, "Two")
        verify(shown, "the shown name is a Text")
        // Basic's own content (a TextField) holds the paddings to match
        compare(stock.contentItem.text, "Two")
        compare(shown.leftPadding, stock.contentItem.leftPadding)
        compare(shown.rightPadding, stock.contentItem.rightPadding)
        box.popup.open()
        tryVerify(() => box.popup.opened)
        const current = findText(box.popup.contentItem, "Two")
        const other = findText(box.popup.contentItem, "One")
        verify(current)
        verify(other)
        compare(current.font.weight, Font.DemiBold, "the current row is bold")
        compare(other.font.weight, Font.Normal)
        box.popup.close()
    }

    // A right-to-left layout swaps the paddings: the plain box follows the
    // stock one there too
    function test_theBoxKeepsBasicsPaddingsMirrored() {
        const box = createTemporaryObject(mirroredPlainBox, testCase)
        const stock = createTemporaryObject(mirroredStockBox, testCase)
        verify(box)
        verify(stock)
        const shown = findText(box, "Two")
        verify(shown, "the shown name is a Text")
        verify(stock.mirrored, "the stock box is mirrored")
        compare(shown.leftPadding, stock.contentItem.leftPadding)
        compare(shown.rightPadding, stock.contentItem.rightPadding)
        verify(shown.leftPadding !== shown.rightPadding)
    }

    function test_aComboBoxOfMapsDrawsTheNamesRole() {
        const box = createTemporaryObject(plainMapBox, testCase)
        verify(box)
        box.popup.open()
        tryVerify(() => box.popup.opened)
        const row = findText(box.popup.contentItem, markup)
        verify(row, "a role's value is the row's Text")
        compare(row.textFormat, Text.PlainText)
        box.popup.close()
    }

    function test_aMenuItemDrawsANameAsText() {
        const menu = createTemporaryObject(plainMenu, testCase)
        verify(menu)
        menu.popup(10, 10)
        tryVerify(() => menu.opened)
        const item = menu.itemAt(0)
        verify(item)
        compare(item.contentItem.text, markup)
        compare(item.contentItem.textFormat, Text.PlainText)
        menu.close()
    }

    function test_aUrlNamingAnotherHostLoadsNothing() {
        const local = Harness.writeScratchFile("one.ppm", "P3
1 1
255
255 0 0
")
        const before = Harness.urlsRefused()
        const here = Qt.createQmlObject("import QtQuick; Image { asynchronous: false; source: \"" + local + "\" }", testCase)
        compare(here.status, Image.Ready, "a file on this machine still loads")
        compare(Harness.urlsRefused(), before, "and is not refused")
        here.destroy()
        // The engine's interceptor empties each of these before a loader
        // can open it as a UNC path
        for (const url of ["file://127.0.0.1/share/a.ppm", "file:////127.0.0.1/share/a.ppm",
                           "file://localhost.invalid/share/a.ppm"]) {
            const was = Harness.urlsRefused()
            const probe = Qt.createQmlObject("import QtQuick; Image {}", testCase)
            probe.source = url
            verify(Harness.urlsRefused() > was, "the interceptor emptied " + url)
            probe.destroy()
        }
    }

    function test_theRuleNamesEveryOtherHost() {
        // Win32 reads "/" and "\" alike, so a UNC path may be written with
        // either, mixed, or percent-encoded; a local extended-length path
        // (a "\\?\C:" path) is refused with them, which costs nothing here
        const another = ["file://host/share/a.png", "file:////host/share/a.png", "file://127.0.0.1/a.png",
                         "file:///\\host\\share\\a.png", "file:///\\\\host/share/a.png",
                         "file:///%5C%5Chost/share/a.png", "file:///%5Chost%5Cshare%5Ca.png",
                         "file:///\\\\?\\UNC\\host\\share\\a.png", "file:////?/UNC/host/share/a.png",
                         "file:///\\\\.\\pipe\\x", "file:////./pipe/x", "file:///\\\\?\\C:\\x\\a.png"]
        for (const u of another)
            verify(Harness.namesAnotherHost(u), u)
        // On Windows only a path with a drive letter is this machine's, and
        // its NT spellings are another host's
        const windows = Qt.platform.os === "windows"
        if (windows) {
            for (const u of ["file:%5C%3F%3F%5CUNC%5Chost%5Cshare%5Ca.png", "file:%5C%3F%3F%5CC:%5Ca.png",
                             "file:///tmp/a.png"])
                verify(Harness.namesAnotherHost(u), u)
        }
        const here = ["file:///D:/data/a.png", "qrc:/qt/qml/App/a.png", "data:image/png;base64,AA=="]
        if (!windows)
            here.push("file:///tmp/a.png")
        for (const u of here)
            verify(!Harness.namesAnotherHost(u), u)
    }

    // A QML, JS or qmldir file on a host-named URL passes: an install run
    // from a share keeps its qml/ folder there. A string URL does not.
    function test_onlyAStringUrlIsEmptied() {
        const url = "file://host/share/qml/QtQuick/qmldir"
        for (const kind of ["qml", "js", "qmldir"])
            compare(Harness.intercepted(url, kind).toString(), url, kind)
        compare(Harness.intercepted(url, "string").toString(), "")
        compare(Harness.intercepted("file:///D:/data/a.png", "string").toString(), "file:///D:/data/a.png")
    }

    // A load the interceptor never sees (an XMLHttpRequest) is refused by
    // the network manager on the same rule
    function test_theNetworkManagerRefusesTheSameUrls() {
        verify(Harness.networkStays("file:///D:/data/a.png"))
        verify(Harness.networkStays("qrc:/qt/qml/App/a.png"))
        verify(Harness.networkStays("data:text/plain,x"))
        verify(!Harness.networkStays("file:////host/share/a.png"))
        verify(!Harness.networkStays("file://host/share/a.png"))
        verify(!Harness.networkStays("http://127.0.0.1/a.png"))
    }

    function test_aMixedSeparatorUncPathIsRefusedBeforeALoaderOpensIt() {
        for (const url of ["file:///\\host\\share\\a.ppm", "file:///%5C%5Chost/share/a.ppm"]) {
            const was = Harness.urlsRefused()
            const probe = Qt.createQmlObject("import QtQuick; Image {}", testCase)
            probe.source = url
            verify(Harness.urlsRefused() > was, "the interceptor emptied " + url)
            verify(probe.status !== Image.Ready, url)
            probe.destroy()
        }
    }

    Component {
        id: plainBox
        PlainComboBox { model: [testCase.markup] }
    }
    Component {
        id: twoRowBox
        PlainComboBox { model: ["One", "Two"]; currentIndex: 1 }
    }
    Component {
        id: stockBox
        ComboBox { model: ["One", "Two"]; currentIndex: 1 }
    }
    Component {
        id: mirroredPlainBox
        PlainComboBox { LayoutMirroring.enabled: true; model: ["One", "Two"]; currentIndex: 1 }
    }
    Component {
        id: mirroredStockBox
        ComboBox { LayoutMirroring.enabled: true; model: ["One", "Two"]; currentIndex: 1 }
    }
    Component {
        id: plainMapBox
        PlainComboBox { textRole: "name"; model: [{ name: testCase.markup }] }
    }
    Component {
        id: plainMenu
        Menu { PlainMenuItem { text: testCase.markup } }
    }

    // Two panes' worth of units; short units, so the axis column is led by
    // the captions' digits and not by a unit's width
    function seriesFor(widthPx) {
        const a = [], b = []
        for (let i = 0; i < 40; ++i) {
            a.push(i * 500, 1110 + 100 * Math.abs(Math.sin(i / 5)))
            b.push(i * 500, -20 + 120 * Math.abs(Math.cos(i / 7)))
        }
        return [{ row: 0, samples: a, decimals: 1, unit: "V" },
                { row: 1, samples: b, decimals: 1, unit: "A" }]
    }

    Component {
        id: chartMaker
        StripChart {
            fetch: seriesFor
            layoutOpts: ({ gapMs: 3000, minSpanUnits: 20,
                           panes: { max: 3, minH: ChartLayout.paneMinH },
                           format: (v, d, u) => Number(v).toFixed(d) + (u !== "" ? " " + u : "") })
        }
    }

    // The same, with a unit that is free text
    function longSeries(widthPx) {
        return seriesFor(widthPx).map(s => Object.assign({}, s, { unit: "degrees BTDC" }))
    }
    Component {
        id: longMaker
        StripChart {
            fetch: longSeries
            layoutOpts: ({ gapMs: 3000, minSpanUnits: 20,
                           panes: { max: 3, minH: ChartLayout.paneMinH },
                           format: (v, d, u) => Number(v).toFixed(d) + (u !== "" ? " " + u : "") })
        }
    }

    function chartAt(w, h) {
        const c = createTemporaryObject(chartMaker, this, { shownW: w, shownH: h })
        verify(c)
        tryVerify(() => c.drawn !== null, 2000, "drawn")
        return c
    }

    // The chart's own font, with its digit cell set as draw() sets it
    function fontedContext(chart) {
        const ctx = chart.getContext("2d")
        ctx.font = ChartLayout.labelPx + "px " + (Theme.fontFamily || "sans-serif")
        chart.setDigitW(ctx)
        return ctx
    }

    // Measured as the chart does, in the face it draws
    function widthOf(chart, text) {
        return chart.tabularWidth(fontedContext(chart), text)
    }

    function near(actual, expected, tolerance, what) {
        verify(Math.abs(actual - expected) <= tolerance, what + ": " + actual + ", expected " + expected)
    }

    function test_digitsKeepOneWidthWhateverTheValue() {
        compare(typeof Theme.fontFamily, "string")
        verify(Theme.fontFamily !== Theme.monoFamily, "the face is the text face, not mono")
        const c = chartAt(360, 220)
        const w = widthOf(c, "0000.0")
        for (const t of ["1111.1", "8888.8", "5050.5", "9179.4"])
            compare(widthOf(c, t), w, t)
    }

    // A non-digit run is measured whole, so kerning and combining marks stay
    function test_textAroundDigitsIsMeasuredWhole() {
        const c = chartAt(360, 220)
        const ctx = fontedContext(c)
        for (const t of ["Coolant temp 12", "AVAWA 7", "é 5"]) {
            const run = t.replace(/[0-9]+/g, "")
            const digits = t.length - run.length
            near(c.tabularWidth(ctx, t), ctx.measureText(run).width + digits * c.digitW, 0.001, t)
        }
        // the case is worth something only where whole differs from the sum
        let apart = 0
        for (const ch of "AVAWA")
            apart += ctx.measureText(ch).width
        verify(Math.abs(apart - ctx.measureText("AVAWA").width) > 0.01
               || Math.abs(ctx.measureText("é").width - ctx.measureText("e").width
                           - ctx.measureText("́").width) > 0.01,
               "the face kerns or composes in these labels")
    }

    // An imported column's unit is free text: a pane's name and a value's
    // label are cut to their columns, never drawn past them
    function test_aLongUnitIsCutToItsColumn() {
        for (const w of [200, 320, 384, 600]) {
            const c = createTemporaryObject(longMaker, this, { shownW: w, shownH: 320 })
            tryVerify(() => c.drawn !== null && c.drawn.traces.length === 2, 2000, "drawn at " + w)
            const l = c.drawn
            for (const tr of l.traces) {
                if (!tr.labeled) continue
                const right = l.labelX + ChartLayout.swatchW + 4 + widthOf(c, tr.label)
                verify(right <= w + 0.5, "label '" + tr.label + "' ends at " + right + " of " + w)
                // the number is whole, whatever happens to the unit
                verify(/^-?\d+\.\d( |$)/.test(tr.label), "label '" + tr.label + "' keeps its number whole")
            }
            for (const pane of l.panes) {
                if (pane.label !== "")
                    verify(widthOf(c, pane.label) <= l.left - ChartLayout.axisGap + 0.5,
                           "pane label '" + pane.label + "' is " + widthOf(c, pane.label) + " of " + l.left + " at " + w)
            }
        }
    }

    function test_labelsFitEveryWidth() {
        for (const w of [200, 280, 320, 384, 600]) {
            const c = chartAt(w, 320)
            const l = c.drawn
            verify(l !== null, "layout at " + w)
            verify(l.left > 0 && l.panes.length === 2, "the axes are drawn at " + w)
            for (const tr of l.traces) {
                if (!tr.labeled) continue
                const right = l.labelX + ChartLayout.swatchW + 4 + widthOf(c, tr.label)
                verify(right <= w + 0.5, "label '" + tr.label + "' ends at " + right + " of " + w)
            }
            for (const pane of l.panes) {
                if (pane.label !== "")
                    verify(widthOf(c, pane.label) <= l.left, "pane label '" + pane.label + "' clipped at " + w)
                for (const tick of pane.ticks)
                    if (tick.captioned)
                        verify(widthOf(c, tick.caption) + ChartLayout.axisGap <= l.left,
                               "axis caption '" + tick.caption + "' clipped at " + w)
            }
            const shown = l.ticks.filter(t => t.captioned)
            for (let i = 1; i < shown.length; ++i) {
                // neighbors in time order never overlap
                const a = shown[i - 1], b = shown[i]
                const left = a.x < b.x ? a : b, right = a.x < b.x ? b : a
                const lEnd = left.x + (left.align === "right" ? 0 : widthOf(c, left.caption) / 2)
                const rStart = right.x - (right.align === "right" ? widthOf(c, right.caption)
                                                                  : widthOf(c, right.caption) / 2)
                verify(lEnd <= rStart + 0.5, "time captions '" + left.caption + "' and '"
                       + right.caption + "' overlap at " + w)
            }
        }
    }
}
