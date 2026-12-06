
import QtCore
import QtQuick
import QtQuick.Controls
import QtTest
import App
import AppTest

DashboardKit {
    id: testCase
    name: "Dashboard"

    function test_hubFindsSignalsByRef() {
        const hub = createTemporaryObject(hubComponent, testCase)
        connect("mock://demo")
        verify(hub.count > 0)
        compare(Object.keys(hub.byRef).length, hub.count, "one entry per def")
        for (const label in gaugeSignals) {
            const entry = hub.lookup(refsOf(label))
            verify(entry, label + "'s signal is in the mock set")
            compare(entry.ref, refsOf(label)[0], label + ": the mock's ref")
            compare("id:" + entry.id, entry.ref, label + ": by the mock's ID")
            compare(entry.name, gaugeSignals[label][1])
        }
        const rpm = refsOf("Engine speed")
        verify(hub.lookup(["id:65535", rpm[0]]) === hub.lookup(rpm))
        compare(hub.lookup(["id:65535"]), null)
        compare(hub.lookup(["1001", 1001]), null, "only a ref matches")
        compare(hub.lookup([]), null)
        compare(hub.lookup(undefined), null)

        cleanup()
        connect("mock://demo?profile=raw")
        compare(hub.count, 0, "raw decodes nothing")
        compare(Object.keys(hub.byRef).length, 0)
        compare(hub.lookup(rpm), null)

        cleanup()
        connect("mock://demo")
        verify(hub.lookup(rpm), "RPM is back with the mock set")
    }

    function test_gaugesShowTheirSignals() {
        const page = createTemporaryObject(pageComponent, testCase)
        const hub = createTemporaryObject(hubComponent, testCase)
        const all = gauges(page)
        for (const label in gaugeSignals) {
            compare(all[label].note, "no session", label)
            compare(all[label].hasValue, false, label)
            compare(all[label].valueText, "—", label)
        }
        connect("mock://demo")
        for (const label in gaugeSignals) {
            compare(all[label].note, "waiting for data", label)
            compare(all[label].hasValue, false, label)
        }

        tryVerify(() => Object.keys(gaugeSignals).every(label => all[label].hasValue),
                  3000, "every gauge gets a value")
        for (const label in gaugeSignals) {
            const g = all[label]
            const entry = hub.lookup(refsOf(label))
            compare(g.note, "", label)
            compare(g.decimals, entry.decimals, label + " decimals")
            if (entry.unit !== "")
                compare(g.unit, entry.unit, label + " unit")
            compare(g.valueText,
                    Number(entry.value).toLocaleString(Qt.locale(), 'f', entry.decimals),
                    label + " readout")
        }

        const first = Object.keys(gaugeSignals)[0]
        const name = hub.lookup(refsOf(first)).name
        Harness.markUnasked([name])
        tryCompare(all[first], "note", "not asked", 1000, first)
        compare(all[first].hasValue, false, first)
        Harness.markUnasked([])
        tryVerify(() => all[first].hasValue, 1000, first + " shows its value again")
        compare(all[first].note, "", first)

        const speedo = all["Vehicle speed"]
        const coolant = all["Coolant"]
        compare(speedo.unit, "km/h")
        compare(speedo.to, 260)
        compare(coolant.to, 130)
        tryVerify(() => !isNaN(speedo.peakValue), 3000, "the speedo holds a peak")

        Bridge.unitSystem = 1
        compare(speedo.unit, "mph")
        compare(speedo.to, 160)
        verify(isNaN(speedo.peakValue), "the old units' peak is cleared")
        compare(coolant.unit, "°F")
        fuzzyCompare(coolant.from, 32, 1e-9)
        fuzzyCompare(coolant.to, 266, 1e-9)
        fuzzyCompare(coolant.dangerFrom, 239, 1e-9)
        compare(all["MAF"].unit, "lb/min")
        fuzzyCompare(all["MAF"].to, 500 * 0.132277357312033, 1e-9)
        compare(all["Engine speed"].unit, "RPM", "a unit with no imperial form stays")
        compare(all["Battery"].unit, "V")
        compare(all["Lambda"].unit, "\u03BB")
        compare(all["Boost"].unit, "psi")
        compare(all["Boost"].from, -15)
        compare(all["Boost"].to, 30)

        Bridge.unitSystem = 0
        compare(speedo.unit, "km/h")
        compare(coolant.to, 130)

        cleanup()
        connect("mock://demo?profile=raw")
        wait(300)   // past a batch or two
        for (const label in gaugeSignals) {
            compare(all[label].note, "not in raw", label)
            compare(all[label].hasValue, false, label)
            compare(all[label].valueText, "—", label)
        }

        cleanup()
        connect("mock://demo")
        tryVerify(() => Object.keys(gaugeSignals).every(label => all[label].hasValue),
                  3000, "the same gauges read again")
    }

    function test_aGaugeBindsByRefNotByName() {
        const r = keptFile(JSON.stringify({
            havne_signals: 1, name: "Named alike", source: { name: "t" },
            extends: "obd2",
            ecus: [{ id: "pcm", rx: "7E8" }],
            signals: [
                { key: "rpm_too", name: "Engine speed",
                  read: { service: "22", number: "D100" }, field: { byte: 0, bits: 8 } },
                { key: "rpm_mock", name: "Rpm",
                  read: { service: "22", number: "D101" }, field: { byte: 0, bits: 8 } }
            ]
        }))
        verify(r.ok, r.words)
        const page = createTemporaryObject(pageComponent, testCase)
        const hub = createTemporaryObject(hubComponent, testCase)
        const tach = gauges(page)["Engine speed"]
        connect("replay://" + Harness.replayFixtures
                + "/2026-10-25-engine-start?profile=" + r.profile + "&speed=100")
        compare(hub.byRef["key:rpm_too"].name, "Engine speed")
        compare(hub.byRef["key:rpm_mock"].name, "Rpm")
        const rpm = hub.lookup(refsOf("Engine speed"))
        compare(rpm.ref, "id:7003", "obd2's def, by its ID")
        tryVerify(() => tach.hasValue, 5000, "the tach reads it")
        compare(tach.valueText,
                Number(rpm.value).toLocaleString(Qt.locale(), 'f', rpm.decimals))
    }

    function test_aReplacingDefIsFoundByTheBaseIdAndByKey() {
        const r = keptFile(JSON.stringify({
            havne_signals: 1, name: "Replaces", source: { name: "t" },
            extends: "obd2",
            ecus: [{ id: "pcm", rx: "7E8" }],
            signals: [
                { key: "revs", name: "RPM",
                  read: { service: "22", number: "D100" }, field: { byte: 0, bits: 8 } }
            ]
        }))
        verify(r.ok, r.words)
        const hub = createTemporaryObject(hubComponent, testCase)
        connect("replay://" + Harness.replayFixtures
                + "/2026-10-25-engine-start?profile=" + r.profile + "&speed=100")
        const byKey = hub.byRef["key:revs"]
        verify(byKey, "the file's def by its key")
        compare(byKey.id, 7003, "it has obd2's RPM ID")
        verify(hub.byRef["id:7003"] === byKey, "a cell naming obd2's RPM by ID reads it")
        compare(hub.lookup(["id:7003"]).name, "RPM")
    }

    function test_aGaugeWithoutItsSignalNamesWhatHasIt() {
        const file = { havne_signals: 1, name: "Extras", source: { name: "t" },
                       ecus: [{ id: "pcm", rx: "7E8" }],
                       signals: [{ key: "a", name: "A", read: { service: "22", number: "D100" },
                                   field: { byte: 0, bits: 8 } }] }
        const r = keptFile(JSON.stringify(file))
        verify(r.ok, "the file imports")
        const cellA = { kind: "digital", w: 2, h: 4, label: "A", refs: ["key:a"], unit: "", options: {} }
        const cellZ = { kind: "digital", w: 2, h: 4, label: "Z", refs: ["key:z"], unit: "", options: {} }
        const d = DashboardBook.builtIn("desktop")
        d.pages = [{ name: "Test", cells: [cellA, cellZ] }]
        const page = pageOf({}, d, true)
        page.pickedSets = [{ profile: r.profile, name: "Extras", variant: "" }]
        page.profileNames = { [r.profile]: "Extras" }
        const a = findChild(page, "dashCell_0_0")
        const z = findChild(page, "dashCell_0_1")

        connect("mock://demo")
        tryVerify(() => a.note === "needs Extras", 3000, "the vehicle's file has it: " + a.note)
        compare(z.note, "not in mock", "no set has it")

        page.profileNames = { [r.profile]: "Extras", "mock": "Extras" }
        page.pickedSets = [{ profile: r.profile, name: "Extras", variant: "v2" }]
        tryVerify(() => a.note === "needs variant v2", 3000, a.note)
        page.profileNames = { [r.profile]: "Extras" }
        page.pickedSets = [{ profile: r.profile, name: "Extras", variant: "v2" }]
        tryVerify(() => a.note === "needs Extras", 3000, "no variant where the names differ: " + a.note)

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        connect("mock://demo?profile=" + r.profile)
        tryVerify(() => z.note === "not in Extras", 3000, "the file's own name: " + z.note)
        verify(a.note.indexOf("needs") < 0 && a.note.indexOf("not in") < 0, "read here: " + a.note)
    }

}
