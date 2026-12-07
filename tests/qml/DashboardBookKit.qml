
import QtQuick
import QtTest
import App
import AppTest

TestCase {
    readonly property string degC: "\u00B0C"

    readonly property string emoji: "\uD83D\uDE97"

    function cell(label, extra) {
        const c = { kind: "digital", w: 1, h: 4, label: label, refs: ["id:1005", "id:7005"],
                    unit: degC, options: { from: 0, to: 120 } }
        for (const k in extra)
            c[k] = extra[k]
        return c
    }

    function book() {
        return {
            format: DashboardBook.format,
            pages: [
                { name: "Engine", cells: [cell("IAT"), cell("Oil")] },
                { name: "Track", cells: [] }
            ]
        }
    }

    function pageOf(n) {
        const cells = []
        for (let i = 0; i < n; ++i)
            cells.push(cell("c" + i))
        return { format: DashboardBook.format, pages: [{ name: "P", cells: cells }] }
    }

    function read(d) {
        return DashboardBook.parse(JSON.stringify(d), "desktop")
    }

    function labels(d, page) {
        return d.pages[page].cells.map(c => c.label)
    }

    function bytes(s) {
        const enc = encodeURIComponent(s)
        return enc.length - 2 * (enc.split("%").length - 1)
    }

    function docOfBytes(n, format) {
        const d = { format: format === undefined ? DashboardBook.format : format,
                    pages: [{ name: "P", cells: [] }], pad: "\u20AC" + emoji }
        let pad = n - bytes(JSON.stringify(d))
        d.pad += "\u00E9".repeat(Math.floor(pad / 2)) + (pad % 2 ? "a" : "")
        return d
    }

    function spots(list) {
        return list.map(s => [s.x, s.y, s.w, s.h])
    }
}
