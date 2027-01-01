import QtQuick
import QtTest
import App
import AppTest

DemoRealKit {
    id: testCase
    name: "DemoReal"

    function test_everyDeadGaugeSaysWhy() {
        const s = loaded(sizes[1])
        try {
            for (let p = 0; p < 4; ++p) {
                s.dash.goTo(p)
                settled(s, p)
            }
            tryVerify(() => Bridge.signalModel.hiddenCount >= unsent.length, 5000,
                      "the PIDs the ECU leaves out are listed")
        } finally {
            restore(s)
        }
    }

    function test_aPageFitsItsGauges_data() {
        return sizes
    }

    function test_aPageFitsItsGauges(data) {
        const s = loaded(data)
        const bad = []
        try {
            for (let p = 0; p < 4; ++p) {
                s.dash.goTo(p)
                checkPage(s, p, "on the page, " + data.tag, bad)
            }
        } finally {
            restore(s)
        }
        clean(bad)
    }

    function test_theDriveViewFitsItsGaugesAtEntry_data() {
        return sizes
    }

    function test_theDriveViewFitsItsGaugesAtEntry(data) {
        const s = loaded(data)
        const bad = []
        try {
            enterOn(s)
            checkPage(s, 0, "after entry, " + data.tag, bad)
        } finally {
            restore(s)
        }
        clean(bad)
    }

    function test_theDriveViewFitsItsGaugesAfterAPageChange_data() {
        return sizes
    }

    function test_theDriveViewFitsItsGaugesAfterAPageChange(data) {
        const s = loaded(data)
        const bad = []
        try {
            enterOn(s)
            for (let p = 1; p < 4; ++p) {
                s.dash.goTo(p)
                checkPage(s, p, "after a page change, " + data.tag, bad)
            }
        } finally {
            restore(s)
        }
        clean(bad)
    }

    function test_theDriveViewFitsItsGaugesWhenTheBarsHide_data() {
        return sizes
    }

    function test_theDriveViewFitsItsGaugesWhenTheBarsHide(data) {
        const s = loaded(data)
        const bad = []
        try {
            enterOn(s)
            for (let p = 0; p < 4; ++p) {
                s.dash.goTo(p)
                tryCompare(s.dash, "pageIndex", p, 3000)
                revealedOn(s)
                s.dash.drivePart.driveTap()
                verify(!s.dash.drivePart.barsUp, "hidden again")
                tryCompare(s.dash.drivePart, "barsShown", 0, 2000, "slid out")
                checkPage(s, p, "when the bars hide, " + data.tag, bad)
            }
        } finally {
            restore(s)
        }
        clean(bad)
    }

    function test_aSignalThatGoesQuietDimsAndSaysSo() {
        const s = loaded(sizes[1])
        const bad = []
        try {
            s.dash.goTo(1)
            const view = settled(s, 1)
            const cards = []
            s.dash.pages[1].cells.forEach((c, i) => {
                if (quiet.indexOf(c.refs[0]) >= 0)
                    cards.push(find(view, "dashCell_1_" + i))
            })
            compare(cards.length, quiet.length, "both quiet signals are on the page")
            for (const card of cards) {
                tryVerify(() => card.stale, 25000, "it goes quiet")
                verify(card.hasValue, "its last value stays")
                const note = find(card, "gaugeNote")
                tryVerify(() => note.visible && note.text.indexOf("no new data") >= 0, 3000, "it says why")
            }
            checkPage(s, 1, "after the signals go quiet", bad)
        } finally {
            restore(s)
        }
        clean(bad)
    }
}
