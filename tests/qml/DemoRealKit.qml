import QtCore
import QtQuick
import QtQuick.Controls
import QtTest
import App
import AppTest

DriveViewKit {
    id: testCase
    name: "DemoRealKit"

    readonly property string realUri: "mock://demo?real=1"
    readonly property var sizes: [
        { tag: "360x800", w: 360, h: 800 },
        { tag: "412x915", w: 412, h: 915 },
        { tag: "landscape", w: 915, h: 412 }]
    readonly property var unsent: ["id:11080", "id:11112", "id:11280", "id:11352", "id:11368",
                                   "id:11048", "id:11056"]
    readonly property var refused: ["id:18001"]
    readonly property var pluginOnly: ["id:31001", "id:31002", "id:31003"]
    readonly property var quiet: ["id:17001", "id:17002"]

    function loaded(data) {
        uiStore.setValue("driveHideMs", 0)
        uiStore.sync()
        const s = driven(realUri)
        s.main.width = data.w
        s.main.height = data.h
        verify(waitForPolish(s.main), "laid out")
        verify(s.dash.layoutFilePart.loadLayoutFrom(Harness.layoutFixture("crowded-phone")),
               s.dash.layoutFilePart.layoutNote)
        compare(s.dash.pages.length, 4, "four pages")
        for (const page of s.dash.pages) {
            verify(page.cells.length >= 10 && page.cells.length <= 12,
                   page.name + " holds " + page.cells.length + " gauges")
        }
        verify(waitForPolish(s.main), "laid out")
        return s
    }

    function clean(bad) {
        const count = {}
        const order = []
        for (const b of bad) {
            const key = b.replace(/'[^']*'/, "'..'")
            if (count[key] === undefined) {
                count[key] = 0
                order.push(key)
            }
            ++count[key]
        }
        verify(order.length === 0, order.length + " faults:\n" + order.map(k => count[k] + "x " + k).join("\n"))
    }

    function restore(s) {
        find(s.dash, "dashStore").phone = ""
        s.dash.doc = s.dash.parsed.doc
        dashStore.setValue("phone", "")
        dashStore.sync()
    }

    function boxOf(item, root) {
        const at = item.mapToItem(root, 0, 0)
        return { x: at.x, y: at.y, w: item.width, h: item.height }
    }

    function paintedOf(item, root) {
        const at = item.mapToItem(root, 0, 0)
        if (typeof item.contentWidth !== "number" || item.contentWidth <= 0)
            return { x: at.x, y: at.y, w: item.width, h: item.height }
        const w = Math.min(item.width, item.contentWidth)
        const h = Math.min(item.height, item.contentHeight)
        const across = item.effectiveHorizontalAlignment !== undefined ? item.effectiveHorizontalAlignment
                                                                       : item.horizontalAlignment
        const down = item.verticalAlignment
        return { x: at.x + (across === Text.AlignHCenter ? (item.width - w) / 2
                            : across === Text.AlignRight ? item.width - w : 0),
                 y: at.y + (down === Text.AlignVCenter ? (item.height - h) / 2
                            : down === Text.AlignBottom ? item.height - h : 0),
                 w: w, h: h }
    }

    function crosses(a, b) {
        return Math.min(a.x + a.w, b.x + b.w) - Math.max(a.x, b.x) > 0.5
            && Math.min(a.y + a.h, b.y + b.h) - Math.max(a.y, b.y) > 0.5
    }

    function within(inner, outer, slack) {
        return inner.x >= outer.x - slack && inner.y >= outer.y - slack
            && inner.x + inner.w <= outer.x + outer.w + slack
            && inner.y + inner.h <= outer.y + outer.h + slack
    }

    function texts(item, out) {
        for (const c of item.children) {
            if (typeof c.text === "string" && typeof c.contentWidth === "number" && c.visible
                    && c.text !== "" && c.width > 0 && c.opacity > 0)
                out.push(c)
            texts(c, out)
        }
        return out
    }

    function words(s, cell) {
        const ref = cell.refs[0]
        if (unsent.indexOf(ref) >= 0)
            return "not sent by this ECU"
        if (refused.indexOf(ref) >= 0)
            return "refused ("
        if (pluginOnly.indexOf(ref) >= 0)
            return s.dash.missingNote(s.dash.lookupRefs(cell.refs))
        return ""
    }

    function settled(s, p) {
        const view = find(s.dash, "dashPage_" + p)
        tryCompare(s.dash, "pageIndex", p, 3000, "on page " + p)
        tryVerify(() => Math.abs(boxOf(view, s.main.contentItem).x) < 0.5, 3000, "page " + p + " in place")
        const cells = s.dash.pages[p].cells
        for (let i = 0; i < cells.length; ++i) {
            const card = find(view, "dashCell_" + p + "_" + i)
            tryVerify(() => find(card, "gauge").item !== null, 5000, "cell " + i + " drawn")
            if (cells[i].kind === "blank")
                continue
            const want = words(s, cells[i])
            if (want === "") {
                tryVerify(() => card.hasValue, 5000, cells[i].label + " has a value, its note: '" + card.note
                          + "', entry " + card.entry + " " + Bridge.connected + " " + Bridge.currentUri)
            } else {
                tryVerify(() => card.note.indexOf(want) === 0, 8000,
                          cells[i].label + " says why: " + card.note)
            }
        }
        verify(waitForPolish(s.main), "laid out")
        return view
    }

    function checkPage(s, p, when, bad) {
        const view = settled(s, p)
        const root = s.main.contentItem
        const port = boxOf(view, root)
        const bar = view.ScrollBar.vertical
        const barBox = bar && bar.visible && bar.size < 1 ? boxOf(bar, root) : null
        const chip = s.dash.drivePart.driving ? find(s.dash, "driveExitChip") : null
        if (chip) {
            const part = s.dash.drivePart
            const state = () => "barsUp " + part.barsUp + ", barsHeld " + part.barsHeld + ", barsShown "
                               + part.barsShown + ", link " + Bridge.linkState + ", notice '" + Bridge.logNotice + "'"
            if (!chip.visible) {
                const first = state()
                console.warn("the Exit chip is hidden on page " + p + " (" + when + "): " + first)
                verify(!part.barsUp, "the Exit chip is hidden because the bars are up, not a slide tail: " + first)
                let waited = 0
                for (; !chip.visible && waited < 3000; waited += 50)
                    wait(50)
                console.warn("the Exit chip " + (chip.visible ? "showed after " + waited + " ms" : "stayed hidden for "
                             + waited + " ms") + " on page " + p + " (" + when + "): " + state())
                verify(chip.visible, "the Exit chip shows in the drive view: first " + first + ", now " + state())
            }
        }
        const chipBox = chip && chip.visible ? boxOf(chip, root) : null
        if (view.contentHeight > view.height + 1)
            verify(barBox, "page " + p + " is taller than its view, so the scroll bar shows")
        if (s.dash.drivePart.driving)
            verify(chipBox, "the Exit chip shows in the drive view")
        const ctx = { root: root, barBox: barBox }
        const cells = s.dash.pages[p].cells
        const rest = -view.topMargin
        const end = Math.max(rest, view.contentHeight - view.height)
        const done = []
        try {
            for (let aim = -1; aim < cells.length; ++aim) {
                if (aim >= 0 && done[aim])
                    continue
                const top = aim < 0 ? rest
                                    : find(view, "dashCell_" + p + "_" + aim).mapToItem(view.contentItem, 0, 0).y
                scrollTo(s, view, Math.max(rest, Math.min(end, top)))
                for (let i = 0; i < cells.length; ++i) {
                    const card = find(view, "dashCell_" + p + "_" + i)
                    const at = " (" + when + ", page " + p + ", " + cells[i].kind + " " + i + " " + cells[i].label + ")"
                    const box = boxOf(card, root)
                    const seen = { x: Math.max(box.x, port.x), y: Math.max(box.y, port.y),
                                   w: Math.min(box.x + box.w, port.x + port.w) - Math.max(box.x, port.x),
                                   h: Math.min(box.y + box.h, port.y + port.h) - Math.max(box.y, port.y) }
                    const visible = seen.w > 0 && seen.h > 0
                    // trap: a page scrolls under the chip and rests below it, so only the rest stop checks it
                    if (aim < 0 && visible && chipBox && crosses(seen, chipBox))
                        bad.push("[chip] a gauge sits under the Exit chip" + at)
                    const whole = box.y >= port.y - 0.5 && box.y + box.h <= port.y + port.h + 0.5
                    if (done[i] || !(whole || i === aim))
                        continue
                    done[i] = true
                    if (!visible)
                        bad.push("[scroll] the gauge is out of the view after scrolling to it" + at)
                    else
                        checkCell(card, cells[i], box, seen, ctx, at, bad)
                }
            }
        } finally {
            view.contentY = rest
        }
    }

    function scrollTo(s, view, y) {
        view.contentY = y
        verify(waitForPolish(s.main), "laid out")
        tryVerify(() => !view.moving, 2000, "the page is at rest")
        fuzzyCompare(view.contentY, y, 1, "the page is at " + y)
    }

    function checkCell(card, cell, box, seen, ctx, at, bad) {
        if (ctx.barBox && crosses(seen, ctx.barBox))
            bad.push("[bar] a gauge sits under the scroll bar" + at)
        if (cell.kind === "blank")
            return
        const note = findChild(card, "gaugeNote")
        const digits = findChild(card, "readout") || findChild(card, "digits")
        if (note && note.visible && note.text !== "" && digits && digits.visible
                && crosses(paintedOf(note, ctx.root), paintedOf(digits, ctx.root)))
            bad.push("[note] the note is over the digits: '" + note.text + "'" + at)
        for (const t of texts(card, [])) {
            const own = boxOf(t, ctx.root)
            if (!within(own, box, 1))
                bad.push("[text] '" + t.text + "' leaves its cell by " + Math.round(Math.max(box.x - own.x,
                         own.y + own.h - box.y - box.h, own.x + own.w - box.x - box.w, box.y - own.y)) + at)
            if (t.contentWidth > t.width + 1)
                bad.push("[width] '" + t.text + "' runs past its width " + t.width + " by "
                         + Math.round(t.contentWidth - t.width) + at)
        }
        if (!card.hasValue) {
            if (!(note && note.visible && note.text !== ""))
                bad.push("[dead] a dead gauge says nothing" + at)
            else if (card.note === "" || note.text.indexOf(card.note) < 0)
                bad.push("[dead] a dead gauge's note '" + note.text + "' isn't '" + card.note + "'" + at)
        }
    }
}
