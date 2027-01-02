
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
        compare(all["Engine speed"].unit, "RPM", "a unit with no imperial form stays")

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

    function test_aGaugeWithoutItsSignalNamesWhatHasIt() {
        const file = { havne_signals: 1, name: "Extras", source: { name: "t" },
                       ecus: [{ id: "pcm", rx: "7E8" }],
                       signals: [{ key: "a", name: "A", read: { service: "22", number: "D100" },
                                   field: { byte: 0, bits: 8 } }] }
        const r = keptFile(JSON.stringify(file))
        verify(r.ok, "the file imports")
        const spare = keptFile(JSON.stringify({ havne_signals: 1, name: "Spare", source: { name: "t" },
                       ecus: [{ id: "pcm", rx: "7E8" }],
                       signals: [{ key: "s", name: "S", read: { service: "22", number: "D101" },
                                   field: { byte: 0, bits: 8 } }] }))
        verify(spare.ok, "the second file imports")
        const cellA = { kind: "digital", w: 2, h: 4, label: "A", refs: ["key:a"], unit: "", options: {} }
        const cellZ = { kind: "digital", w: 2, h: 4, label: "Z", refs: ["key:z"], unit: "", options: {} }
        const cellS = { kind: "digital", w: 2, h: 4, label: "S", refs: ["key:s"], unit: "", options: {} }
        const cellI = { kind: "digital", w: 2, h: 4, label: "I", refs: ["id:65534"], unit: "", options: {} }
        const d = DashboardBook.builtIn("desktop")
        d.pages = [{ name: "Test", cells: [cellA, cellZ, cellS, cellI] }]
        const page = pageOf({}, d, true)
        page.pickedSets = [{ profile: r.profile, name: "Extras", variant: "" }]
        page.profileNames = { [r.profile]: "Extras" }
        const a = findChild(page, "dashCell_0_0")
        const z = findChild(page, "dashCell_0_1")
        const s = findChild(page, "dashCell_0_2")
        const i = findChild(page, "dashCell_0_3")

        connect("mock://demo")
        tryVerify(() => a.note === "needs Extras", 3000, "the vehicle's file has it: " + a.note)
        compare(z.note, "needs a plugin", "no set and no store variant has it")
        compare(s.note, "needs Spare", "a store variant the vehicle doesn't pick has it")
        compare(i.note, "not in mock", "an id: reference keeps its note")

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        connect("mock://demo?profile=" + r.profile)
        tryVerify(() => z.note === "needs a plugin", 3000, "the file's own set lacks it: " + z.note)
        compare(s.note, "needs Spare", "still named")
        verify(a.note.indexOf("needs") < 0 && a.note.indexOf("not in") < 0, "read here: " + a.note)
    }

    function test_aGaugeTheStoreCantNameIsNamedByItsLayout() {
        const boost = "a".repeat(64), oil = "b".repeat(64)
        const cellOf = (label, refs, from) => ({ kind: "digital", w: 2, h: 4, label: label, refs: refs, unit: "",
                                                 options: {}, from: from })
        const d = DashboardBook.builtIn("desktop")
        d.pages = [{ name: "Test", cells: [cellOf("B", ["key:boost"], { "key:boost": boost }),
                                          cellOf("T", ["key:turbo", "key:oil"], { "key:oil": oil }),
                                          cellOf("Z", ["key:z"], undefined)] }]
        d.files = [{ name: "Boost", sha256: boost }, { name: "Oil", sha256: oil }]
        const page = pageOf({}, d, true)
        const b = findChild(page, "dashCell_0_0")
        connect("mock://demo")
        tryVerify(() => b.note === "needs Boost", 3000, "the cell's from names it: " + b.note)
        compare(findChild(page, "dashCell_0_1").note, "needs Oil", "the first key: reference that can be named")
        compare(findChild(page, "dashCell_0_2").note, "needs a plugin")
        mouseClick(b)
        compare(page.panel, "needs")
        const panel = findChild(page, "dashNeedsPanel")
        compare(findChild(panel, "needsRow_" + boost).text, "Boost: not in the store, import it (1 gauge)")
        compare(findChild(panel, "needsRow_" + oil).text, "Oil: not in the store, import it (1 gauge)")
        compare(findChild(panel, "needsAbsent").text, "1 gauge reads a signal no plugin in the store has: import its plugin")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")

        const r = keptFile(JSON.stringify({ havne_signals: 1, name: "Boost", source: { name: "t" },
                           ecus: [{ id: "pcm", rx: "7E8" }],
                           signals: [{ key: "boost", name: "Boost", read: { service: "22", number: "D100" },
                                       field: { byte: 0, bits: 8 } }] }))
        verify(r.ok, r.words)
        const again = pageOf({}, d, true)
        mouseClick(findChild(again, "dashCell_0_0"))
        compare(again.panel, "", "with no session a tap edits nothing and opens nothing")
        again.needsPart.open()
        compare(findChild(findChild(again, "dashNeedsPanel"), "needsRow_" + r.profile).text,
                "Boost, another version than the layout names: in the store, not picked (1 gauge)",
                "a plugin the store has under another SHA-256 than the layout's")
    }

    function test_aGaugeNamesTheStoresPluginBeforeTheLayouts() {
        const r = keptFile(JSON.stringify({ havne_signals: 1, name: "Stored boost", source: { name: "t" },
                           ecus: [{ id: "pcm", rx: "7E8" }],
                           signals: [{ key: "boost", name: "Boost", read: { service: "22", number: "D100" },
                                       field: { byte: 0, bits: 8 } }] }))
        verify(r.ok, r.words)
        const oil = "b".repeat(64)
        const d = DashboardBook.builtIn("desktop")
        d.pages = [{ name: "Test", cells: [{ kind: "digital", w: 2, h: 4, label: "T", refs: ["key:oil", "key:boost"],
                                             unit: "", options: {}, from: { "key:oil": oil } }] }]
        d.files = [{ name: "Oil", sha256: oil }]
        const page = pageOf({}, d, true)
        const t = findChild(page, "dashCell_0_0")
        connect("mock://demo")
        tryVerify(() => t.note === "needs Stored boost", 3000, "a later reference the store names wins: " + t.note)
    }

    function test_aDeadGaugeOpensWhatThePageNeedsAndSaysWhyItCantPick() {
        const signalFile = (name, key, number) => JSON.stringify({ havne_signals: 1, name: name, source: { name: "t" },
                       ecus: [{ id: "pcm", rx: "7E8" }],
                       signals: [{ key: key, name: key, read: { service: "22", number: number },
                                   field: { byte: 0, bits: 8 } }] })
        const extras = keptFile(signalFile("Extras", "a", "D100"))
        const spare = keptFile(signalFile("Spare", "s", "D101"))
        verify(extras.ok && spare.ok, "both files import")
        const cellOf = (label, ref) => ({ kind: "digital", w: 2, h: 4, label: label, refs: [ref], unit: "", options: {} })
        const d = DashboardBook.builtIn("desktop")
        d.pages = [{ name: "Test", cells: [cellOf("S", "key:s"), cellOf("A", "key:a"), cellOf("Z", "key:z"),
                                          cellOf("I", "id:65534")] },
                   { name: "More", cells: [cellOf("S2", "key:s")] }]
        const page = pageOf({}, d, true)
        const book = VehicleBook.add(VehicleBook.empty(), "Bench")
        page.vehicles = VehicleBook.setPicks(book, ["obd2", extras.profile])
        const part = page.needsPart
        const find = (within, name) => {
            const item = findChild(within, name)
            verify(item, name + " is there")
            return item
        }

        connect("mock://demo")
        const dead = find(page, "dashCell_0_0")
        tryVerify(() => dead.note === "needs Spare", 3000, dead.note)
        mouseClick(find(page, "dashCell_0_3"))
        compare(page.panel, "", "an id: gauge opens nothing")
        mouseClick(dead)
        compare(page.panel, "needs", "a tap on a dead plugin gauge opens the panel")
        const panel = find(page, "dashNeedsPanel")
        compare(find(panel, "needsRow_" + extras.profile).text, "Extras: picked, not read by this session (1 gauge)")
        compare(find(panel, "needsRow_" + spare.profile).text, "Spare: in the store, not picked (2 gauges)",
                "every page of the form, each plugin once")
        compare(find(panel, "needsAbsent").text, "1 gauge reads a signal no plugin in the store has: import its plugin")
        compare(part.refusal, "This session is a demo or a replay, which reads no vehicle's picks: pick under Settings, Signals")
        verify(find(panel, "needsRefusal").visible)
        verify(!find(panel, "needsPick").visible, "mock:// offers no pick")
        part.operationRunning = true
        compare(find(panel, "needsRefusal").text, "An operation is running: pick or reconnect once it ends")
        part.operationRunning = false
        part.relayRunning = true
        compare(find(panel, "needsRefusal").text, "The relay is running: stop it before picking here")
        part.relayRunning = false

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        connect("replay://" + Harness.replayFixtures + "/2026-10-25-engine-start?profile=obd2&speed=max")
        tryVerify(() => part.refusal.startsWith("This session is a demo or a replay"), 3000, "replay:// too: " + part.refusal)

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000, "disconnect ends")
        compare(page.panel, "needs", "the panel stays through a disconnect")
        compare(part.toPick.map(r => r.profile), [spare.profile], "with no session the picked variant counts as read")
        const full = ["obd2"]
        for (let i = 0; i < 16; ++i)
            full.push("plugin.none.v" + i)
        page.vehicles = VehicleBook.setPicks(book, full)
        compare(part.refusal, "A vehicle picks at most 16 plugin variants: unpick one first")
        verify(find(panel, "needsRefusal").visible)

        const two = VehicleBook.add(book, "Spare car")
        page.vehicles = VehicleBook.pick(two, "")
        compare(part.refusal, "")
        verify(find(panel, "needsWhich").visible, "None picked: which vehicle first")
        verify(!part.offered)
        waitForItemPolished(find(panel, "needsWhich").parent)
        mouseClick(find(panel, "needsVehicle_v2"))
        compare(part.chosenVehicle, "v2")
        compare(part.buttonText, "Pick for Spare car")
        compare(part.toPick.map(r => r.profile), [spare.profile, extras.profile], "Spare car picks neither")
        page.vehicles = VehicleBook.pick(VehicleBook.setPicks(two, ["obd2", spare.profile]), "")
        compare(part.chosenVehicle, "v2")
        compare(part.toPick.map(r => r.profile), [extras.profile], "the chosen vehicle's own pick isn't offered again")
        mouseClick(find(panel, "needsClose"))
        compare(page.panel, "")
    }

}
