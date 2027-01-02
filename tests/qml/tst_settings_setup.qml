
import QtCore
import QtQuick
import QtTest
import App
import AppTest

SettingsKit {
    id: testCase
    name: "SetupFile"

    Settings {
        id: dashStored
        category: "dashboards"
    }

    readonly property var vinShaped: /(?=[A-HJ-NPR-Z0-9]{17})(?=[0-9]{0,16}[A-HJ-NPR-Z])[A-HJ-NPR-Z0-9]{17}/

    function clearDashboards() {
        for (const key of ["phone", "desktop", "phoneUnread", "desktopUnread"])
            dashStored.setValue(key, "")
        dashStored.sync()
    }
    function initTestCase() {
        clearDashboards()
    }
    function cleanupTestCase() {
        clearDashboards()
        Bridge.dropSetup()
    }

    function wired() {
        const page = createPage()
        const dash = createTemporaryObject(dashComponent, testCase.parent)
        verify(dash, "the Dashboard loads")
        page.setupLayouts = () => dash.layoutFilePart.storedLayouts()
        page.restoreLayouts = docs => dash.layoutFilePart.restoreLayouts(docs)
        page.open("advanced")
        return { page: page, dash: dash }
    }
    function emptied(w) {
        for (const p of Bridge.plugins())
            Bridge.removePlugin(p.sha256)
        w.page.destroy()
        w.dash.destroy()
        wait(0)
        storedVehicles.setValue("book", "")
        storedVehicles.sync()
        clearDashboards()
        compare(Bridge.plugins().length, 0, "the store is empty")
    }
    function fileWith(name, doc) {
        const url = Harness.writeScratchFile(name, typeof doc === "string" ? doc : JSON.stringify(doc))
        verify(url.toString() !== "", "the scratch file is written")
        return url
    }
    function savedFrom(w, name) {
        const url = fileWith(name, "")
        verify(w.page.setupPart.saveTo(url), w.page.setupPart.note)
        return url
    }
    function book(list, extra) {
        return Object.assign({ format: 2, salt: "", picked: "", list: list.map(v => VehicleBook.entry(v)) }, extra || {})
    }

    function test_aRoundTripIntoAnEmptySettingsFolder() {
        const w = wired()
        press(w.page, "vehicleNew")
        const vehicle = w.page.pickedVehicle.id
        w.page.open("signals")
        verify(importFile(w.page, "trip.json", "Trip extras"))
        verify(importExample(w.page))
        const trip = w.page.picksPart.pluginList.find(p => p.name === "Trip extras")
        verify(trip.mine && trip.importedFor === vehicle, "the store's facts to carry")
        const picks = w.page.pickedVehicle.picks.slice()
        verify(picks.indexOf(trip.profiles[0]) >= 0, "the vehicle picks the plugin")
        w.page.saveVehicles(VehicleBook.chooseTalker(w.page.vehicles, "some-plugin"))
        w.page.saveVehicles(VehicleBook.setBaseline(w.page.vehicles, "2026-12-01 run"))
        w.dash.layoutStore.desktop = DashboardBook.serialize(DashboardBook.builtIn("desktop"))
        const layout = w.dash.layoutStore.desktop
        const shas = Bridge.plugins().map(p => p.sha256).sort()

        const url = savedFrom(w, "havne-setup.json")
        const text = Harness.readScratchFile(url)
        verify(text.startsWith('{"havne_setup":1,'), "the format comes first")
        verify(!vinShaped.test(text), "no VIN-shaped text")
        for (const key of ['"salt"', '"vinKey"', '"vinMatches"', '"uri"', '"talker"', '"baseline"', '"unmigrated"'])
            verify(text.indexOf(key) < 0, key + " isn't in the file")
        const consents = Bridge.consent.records.length

        emptied(w)
        const w2 = wired()
        const part = w2.page.setupPart
        verify(part.openFrom(url), part.note)
        compare(Bridge.plugins().length, 0, "nothing is kept before the confirm")
        verify(find(w2.page, "setupReview").visible)
        press(w2.page, "setupConfirm")
        verify(!part.noteBad, part.note)

        compare(Bridge.plugins().map(p => p.sha256).sort(), shas, "the same plugins, byte for byte")
        const v = w2.page.pickedVehicle
        verify(v !== null, "the file's pick is picked")
        compare(v.label, "Vehicle 1")
        compare(v.picks, picks)
        compare(v.talker, undefined, "which plugin talks is asked again")
        compare(v.baseline, "")
        const back = Bridge.plugins().find(p => p.name === "Trip extras")
        verify(back.mine, "mine travels")
        compare(back.importedFor, v.id, "importedFor follows the vehicle's new id")
        compare(JSON.parse(w2.dash.layoutStore.desktop), JSON.parse(layout), "the layout comes back")
        Bridge.consent.refresh()
        tryVerify(() => !Bridge.consent.busy, 5000)
        compare(Bridge.consent.records.length, consents, "no consent record is made")
    }

    function test_eachRefusalOfTheReader() {
        const w = wired()
        w.page.open("signals")
        verify(importExample(w.page))
        const saved = JSON.parse(Harness.readScratchFile(savedFrom(w, "one.json")))
        const plugin = saved.plugins[0]
        const cases = [
            ["not-json.json", "{", /isn't a setup file/],
            ["no-format.json", { vehicles: {} }, /isn't a setup file/],
            ["newer.json", { havne_setup: 2 }, /newer version of Havne \(setup format 2\)/],
            ["top-key.json", { havne_setup: 1, alerts: {} }, /doesn't know, alerts, in the file/],
            ["book-key.json", { havne_setup: 1, vehicles: { list: [], owner: "x" } }, /owner, in the vehicle book/],
            ["vehicle-key.json", { havne_setup: 1, vehicles: { list: [{ id: "v1", label: "A", vin: "x" }] } },
             /vin, in vehicle 1/],
            ["form-key.json", { havne_setup: 1, dashboards: { watch: {} } }, /watch, in the dashboards/],
            ["plugin-key.json", { havne_setup: 1, plugins: [Object.assign({ consent: true }, plugin)] },
             /consent, in plugin 1/],
            ["hash.json", { havne_setup: 1, plugins: [Object.assign({}, plugin, { package: plugin.package + " " })] },
             /doesn't hash to its SHA-256/],
            ["two-ids.json", { havne_setup: 1, plugins: [plugin, plugin] }, /two plugins with the id/]
        ]
        for (const c of cases) {
            const r = Bridge.readSetupFile(fileWith(c[0], c[1]))
            verify(!r.ok, c[0] + " is refused")
            verify(c[2].test(r.words), c[0] + ": " + r.words)
        }
        verify(Bridge.readSetupFile(fileWith("fine.json", saved)).ok, "the saved file itself reads")
        Bridge.dropSetup()
    }

    function test_theTickAloneBringsKeysSaltAndAddresses() {
        const b = book([{ id: "v1", label: "Car", vinKey: "k1", vinMatches: ["plugin.a.b"],
                          uri: "elm327://bt:00:11:22:33:44:55", picks: ["obd2"], talker: "x", baseline: "r",
                          unmigrated: [{ sha256: "a".repeat(64), name: "n", words: "w" }] }],
                       { salt: "s1", unmigrated: [{ sha256: "b".repeat(64), name: "m", words: "w" }] })
        const off = JSON.parse(SetupFile.head(b, {}, false))
        compare(off.identifies, undefined)
        compare(off.vehicles.salt, undefined)
        compare(Object.keys(off.vehicles.list[0]).sort(), ["id", "label", "own", "picks", "plotted", "unplotted"])
        const on = JSON.parse(SetupFile.head(b, {}, true))
        compare(on.identifies, true)
        compare(on.vehicles.salt, "s1")
        compare(on.vehicles.list[0].vinKey, "k1")
        compare(on.vehicles.list[0].uri, "elm327://bt:00:11:22:33:44:55")
        compare(on.vehicles.list[0].talker, undefined)
        compare(on.vehicles.unmigrated, undefined)
        compare(SetupFile.stays(b), 2, "the save counts what stays behind")
    }

    function test_aBookThatUsesTheFilesIdsGivesNewIds() {
        const here = book([{ id: "v1", label: "Car A" }, { id: "v2", label: "Car B" }])
        const file = { vehicles: book([{ id: "v1", label: "Car C", picks: ["obd2", "plugin.trip.base"] },
                                       { id: "v2", label: "car a" }], { picked: "v1" }),
                       plugins: [{ sha256: "s", id: "trip", ok: true }] }
        const plan = SetupFile.plan(file, here, {})
        compare(plan.ids, { v1: "v3" })
        verify(plan.vehicles[1].skipped, "a taken label is skipped")
        const r = SetupFile.apply(file, here, plan, [{ sha256: "s", ok: true, id: "trip" }])
        compare(r.doc.list.map(v => v.id), ["v1", "v2", "v3"])
        compare(VehicleBook.find(r.doc, "v3").picks, ["obd2", "plugin.trip.base"])
        compare(r.doc.picked, "v3", "the file's pick, on its new id, where none is picked")
        const picked = Object.assign({}, here, { picked: "v2" })
        compare(SetupFile.apply(file, picked, SetupFile.plan(file, picked, {}), []).doc.picked, "v2",
                "a book's own pick stays")
        const skippedPick = Object.assign({}, file, { vehicles: Object.assign({}, file.vehicles, { picked: "v2" }) })
        compare(SetupFile.apply(skippedPick, here, SetupFile.plan(skippedPick, here, {}), []).doc.picked, "",
                "a pick naming a skipped vehicle is dropped")
    }

    function test_aPickNamesThePluginThatLanded() {
        const here = book([])
        const file = { identifies: true,
                       vehicles: book([{ id: "v1", label: "Car", picks: ["obd2", "plugin.trip.base", "plugin.gone.x"],
                                         own: "plugin.trip.mine", vinKey: "k", vinMatches: ["plugin.trip.base"],
                                         uri: "elm327://COM3?profile=plugin.trip.base&x=1" }], { salt: "s" }),
                       plugins: [{ sha256: "s1", id: "trip", ok: true }] }
        const plan = SetupFile.plan(file, here, {})
        const moved = SetupFile.apply(file, here, plan, [{ sha256: "s1", ok: true, id: "trip-2" }])
        const v = moved.doc.list[0]
        compare(v.picks, ["obd2", "plugin.trip-2.base"])
        compare(v.own, "plugin.trip-2.mine")
        compare(v.vinMatches, ["plugin.trip-2.base"])
        compare(v.uri, "elm327://COM3?profile=plugin.trip-2.base&x=1")
        compare(moved.dropped, [{ label: "Car", profile: "plugin.gone.x" }], "one the file doesn't hold is named")
        const refused = SetupFile.apply(file, here, plan, [{ sha256: "s1", ok: false, words: "no" }]).doc.list[0]
        compare(refused.picks, ["obd2"], "a refused plugin's picks go")
        compare(refused.own, "")
        compare(refused.uri, "elm327://COM3?x=1")
    }

    function test_aStoreThatHoldsAPluginOfTheFilesId() {
        const w = wired()
        press(w.page, "vehicleNew")
        w.page.open("signals")
        verify(importFile(w.page, "trip.json", "Trip extras"))
        const url = savedFrom(w, "trip-setup.json")
        emptied(w)
        const w2 = wired()
        w2.page.open("signals")
        verify(importFile(w2.page, "trip-other.json", "Trip extras", "D200"))
        const there = Bridge.plugins()[0]
        if (w2.page.pickedVehicle !== null)
            w2.page.saveVehicles(VehicleBook.rename(w2.page.vehicles, "Here"))
        const part = w2.page.setupPart
        verify(part.openFrom(url), part.note)
        compare(part.review.plan.plugins[0].here, "mine")
        verify(part.restore())
        compare(Bridge.plugins().map(p => p.sha256), [there.sha256], "the plugin here stays")
        const v = w2.page.vehicles.list.find(x => x.label === "Vehicle 1")
        verify(v !== undefined, "the file's vehicle is added")
        compare(v.picks.filter(p => p.startsWith("plugin.")), [], "no pick comes to name the plugin already here")
        verify(/Left out.*plugin\.trip-extras/.test(part.note), part.note)
    }

    function test_aReplacedVersionsVinMatchesGo() {
        const w = wired()
        verify(importExample(w.page, "1.1.0"))
        const url = savedFrom(w, "newer-setup.json")
        emptied(w)
        const w2 = wired()
        press(w2.page, "vehicleNew")
        w2.page.open("signals")
        verify(importExample(w2.page))
        w2.page.saveVehicles(VehicleBook.change(w2.page.vehicles, v => {
            v.vinMatches = ["plugin.example-sim.base"]
        }))
        const part = w2.page.setupPart
        verify(part.openFrom(url), part.note)
        compare(part.review.plan.plugins[0].here, "other")
        verify(part.restore(), part.note)
        compare(w2.page.vehicles.list[0].vinMatches, [], "a match learned on the version that went is dropped")
    }

    function test_aChangeBeforeRestoreShowsTheReviewAgain() {
        const w = wired()
        const theirs = DashboardBook.builtIn("desktop")
        theirs.pages[0].name = "Theirs"
        const mine = DashboardBook.builtIn("desktop")
        mine.pages[0].name = "Mine"
        const url = fileWith("late.json", { havne_setup: 1, identifies: true, dashboards: { desktop: theirs },
                                            vehicles: { format: 2, salt: "s1",
                                                        list: [{ id: "v1", label: "Late car", vinKey: "k1" }] } })
        const part = w.page.setupPart
        const changes = [
            ["a vehicle added", () => w.page.saveVehicles(book([{ id: "v1", label: "Late car" }])),
             p => p.vehicles[0].skipped,
             () => compare(w.page.vehicles.list.map(v => v.label), ["Late car"])],
            ["a salt made", () => w.page.saveVehicles(book([], { salt: "s9" })),
             p => p.salt === "other" && p.vehicles[0].keyDropped,
             () => compare([w.page.vehicles.salt, w.page.vehicles.list[0].vinKey], ["s9", ""])],
            ["a layout stored", () => { w.dash.layoutStore.desktop = DashboardBook.serialize(mine) },
             p => p.layouts[0].stored && find(w.page, "setupReplace_desktop").visible,
             () => compare(JSON.parse(w.dash.layoutStore.desktop).pages[0].name, "Mine", "the layout stored meanwhile stays")]
        ]
        for (const c of changes) {
            w.page.saveVehicles(book([]))
            w.dash.layoutStore.desktop = ""
            verify(part.openFrom(url), part.note)
            const at = part.review.plan
            verify(!at.vehicles[0].skipped && at.salt === "taken" && !at.layouts[0].stored, c[0] + ": the plan at the read")
            c[1]()
            verify(!part.restore(), c[0] + ": a plan made against another book isn't applied")
            verify(part.review !== null && find(w.page, "setupReview").visible, c[0] + ": the review shows again")
            verify(c[2](part.review.plan), c[0] + ": the review shows the plan as it is now")
            verify(part.restore(), part.note)
            c[3]()
        }
    }

    function test_theSaltRule() {
        const vehicles = salt => book([{ id: "v1", label: "New", vinKey: "k1" },
                                       { id: "v2", label: "Other", vinKey: "k2", vinMatches: ["obd2"] }], { salt: salt })
        const file = { identifies: true, vehicles: vehicles("s1"), plugins: [] }
        const into = (b) => SetupFile.apply(file, b, SetupFile.plan(file, b, {}), []).doc
        const none = into(book([]))
        compare(none.salt, "s1", "a book with no salt takes the file's")
        compare(none.list.map(v => v.vinKey), ["k1", "k2"])
        const other = into(book([{ id: "v1", label: "Mine", vinKey: "q" }], { salt: "s9" }))
        compare(other.salt, "s9", "a book with another salt keeps its own")
        compare(other.list.map(v => v.vinKey), ["q", "", ""])
        compare(other.list[2].vinMatches, [])
        const same = into(book([{ id: "v1", label: "Mine", vinKey: "k1" }], { salt: "s1" }))
        compare(same.list.map(v => v.vinKey), ["k1", "", "k2"], "a key a vehicle holds is dropped")
        const plain = Object.assign({}, file, { identifies: false })
        const noTick = SetupFile.apply(plain, book([]), SetupFile.plan(plain, book([]), {}), []).doc
        compare(noTick.salt, "", "without the tick no salt is taken")
        compare(noTick.list.map(v => v.vinKey), ["", ""])
    }

    function test_unmigratedTalkerAndBaselineAreDropped() {
        const record = { sha256: "c".repeat(64), name: "old.json", words: "w" }
        const file = { vehicles: book([{ id: "v1", label: "Car", talker: "t", baseline: "run",
                                         unmigrated: [record] }], { unmigrated: [record] }),
                       plugins: [] }
        const here = book([])
        const plan = SetupFile.plan(file, here, {})
        compare([plan.talkers, plan.baselines, plan.unmigrated], [1, 1, 2])
        const d = SetupFile.apply(file, here, plan, []).doc
        compare(d.unmigrated, undefined)
        compare(d.list[0].unmigrated, undefined)
        compare(d.list[0].talker, undefined)
        compare(d.list[0].baseline, "")
    }

    function test_theRowsTickSaveAndCancel() {
        const w = wired()
        press(w.page, "vehicleNew")
        w.page.saveVehicles(VehicleBook.change(Object.assign({}, w.page.vehicles, { salt: "ab" }), v => {
            v.vinKey = "k"
            v.uri = "elm327://COM3"
        }))
        verify(find(w.page, "setupSave").visible && find(w.page, "setupSave").enabled)
        find(w.page, "setupIdentifies").checked = true
        const text = Harness.readScratchFile(savedFrom(w, "ticked.json"))
        for (const key of ['"identifies":true', '"salt":"ab"', '"vinKey":"k"', '"uri":"elm327://COM3"'])
            verify(text.indexOf(key) >= 0, key + " is in the ticked file")
        verify(!vinShaped.test(text), "still no VIN-shaped text")
        find(w.page, "setupIdentifies").checked = false
        const part = w.page.setupPart
        verify(!part.noteBad, part.note)

        const away = w.dash.formKey === "phone" ? "desktop" : "phone"
        w.dash.layoutStore[away] = "{"
        const unreadFile = JSON.parse(Harness.readScratchFile(savedFrom(w, "unread-layout.json")))
        compare(unreadFile.dashboards[away], undefined)
        verify(part.noteBad && part.note.indexOf(qsTr("This version can't read the %1 layout stored here, so it isn't in the file")
                                                 .arg(part.formWord(away))) >= 0, part.note)
        w.dash.layoutStore[away] = ""

        part.shareNote = "A: share-alike"
        verify(find(w.page, "setupSaveAnyway").visible && !find(w.page, "setupSave").visible)
        press(w.page, "setupSaveCancel")
        compare(part.shareNote, "")

        verify(part.openFrom(fileWith("bad-vehicles.json", { havne_setup: 1, vehicles: { list: [
            { id: "v1", label: "A" }, { id: "v1", label: "B" }, { id: "v2", label: " " }] } })), part.note)
        compare(part.review.plan.unread, 2, "a repeated id and a bad entry are counted")
        verify(part.reviewLines(part.review).some(l => l.warn && l.words.startsWith("2 vehicles in the file can't be read")),
               "the review names them")
        verify(!find(w.page, "setupRestore").visible, "one review at a time")
        press(w.page, "setupCancel")
        compare(part.review, null)
        verify(find(w.page, "setupRestore").visible)
    }

    function test_aStoredLayoutStaysUnlessReplaceIsTicked() {
        const w = wired()
        const mine = DashboardBook.builtIn("desktop")
        mine.pages[0].name = "Mine"
        w.dash.layoutStore.desktop = DashboardBook.serialize(mine)
        const theirs = DashboardBook.builtIn("desktop")
        theirs.pages[0].name = "Theirs"
        const url = fileWith("layout.json", { havne_setup: 1, dashboards: { desktop: theirs } })
        const part = w.page.setupPart
        verify(part.openFrom(url))
        verify(find(w.page, "setupReplace_desktop").visible)
        verify(part.restore())
        compare(JSON.parse(w.dash.layoutStore.desktop).pages[0].name, "Mine", "the layout here stays")
        verify(part.openFrom(url))
        part.setReplace("desktop", true)
        verify(part.restore())
        compare(JSON.parse(w.dash.layoutStore.desktop).pages[0].name, "Theirs", "Replace takes the file's")
        compare(w.dash.pages[0].name, "Theirs", "the shown form shows it")

        const full = DashboardBook.builtIn("desktop")
        full.pages = [{ name: "A", cells: [] }, { name: "B", cells: [] }]
        full.files = []
        for (let n = 0; n <= DashboardBook.maxFiles; ++n) {
            const s = n.toString(16).padStart(64, "0")
            full.pages[n % 2].cells.push({ kind: "digital", w: 2, h: 4, label: "K" + n, refs: ["key:k" + n],
                                           unit: "", options: { from: 0, to: 1 }, from: { ["key:k" + n]: s } })
            full.files.push({ name: "F" + n, sha256: s })
        }
        verify(part.openFrom(fileWith("full.json", { havne_setup: 1, dashboards: { desktop: full } })), part.note)
        part.setReplace("desktop", true)
        verify(part.restore(), part.note)
        verify(part.noteBad && /Not restored: the desktop layout, its gauges would name more plugins/.test(part.note), part.note)
        compare(JSON.parse(w.dash.layoutStore.desktop).pages[0].name, "Theirs", "the layout past the bound isn't put in")
    }

    SignalSpy { id: surfacedSpy; signalName: "surfaced" }

    function freshWired() {
        clearDashboards()
        const w = wired()
        w.dash.setupOffer = Qt.binding(() => w.page.setupPart.offer)
        w.dash.setupOfferAnswered.connect(yes => w.page.setupPart.answerOffer(yes))
        surfacedSpy.target = w.page.setupPart
        surfacedSpy.clear()
        return w
    }
    function askedRow(w) {
        return find(w.dash, "dashSetupOffer")
    }

    function test_whatCountsAsFresh() {
        const w = freshWired()
        const part = w.page.setupPart
        verify(part.fresh(), "no vehicle, plugin or layout")
        w.page.saveVehicles(VehicleBook.add(VehicleBook.empty(), "Mine"))
        verify(!part.fresh(), "a vehicle")
        w.page.saveVehicles(VehicleBook.empty())
        verify(part.fresh())
        verify(importExample(w.page))
        verify(!part.fresh(), "a plugin")
        w.page.saveVehicles(VehicleBook.empty())
        verify(!part.fresh(), "a plugin alone, the import having made a vehicle")
        for (const p of Bridge.plugins())
            Bridge.removePlugin(p.sha256)
        verify(part.fresh())
        w.dash.layoutStore.desktop = DashboardBook.serialize(DashboardBook.builtIn("desktop"))
        verify(!part.fresh(), "a stored layout")
        w.dash.layoutStore.desktop = ""
        w.dash.layoutStore.phone = "{"
        verify(!part.fresh(), "a stored layout this version can't read")
        w.dash.layoutStore.phone = ""
        verify(part.fresh())
        w.page.vehicles = VehicleBook.parse(JSON.stringify({ format: 3, salt: "s", picked: "", list: [] }))
        verify(w.page.bookLater)
        verify(!part.fresh(), "a vehicle list from a newer version")
    }

    function test_theOfferShowsOnceAndEitherAnswerEndsIt() {
        const w = freshWired()
        const part = w.page.setupPart
        verify(!askedRow(w).visible, "nothing is asked before the install is judged")
        const pages = find(w.dash, "dashPages")
        const pagesEnd = () => pages.mapToItem(w.dash, 0, pages.height).y
        const endBefore = pagesEnd()
        verify(part.offerIfFresh())
        tryVerify(() => askedRow(w).visible, 2000, "the row shows on Dash")
        tryVerify(() => pagesEnd() <= askedRow(w).mapToItem(w.dash, 0, 0).y - 8 + 0.5, 2000, "the pages end above the row in the desk form")
        verify(pagesEnd() < endBefore, "the row has room of its own")
        verify(String(stored.value("setupOffered")) !== "true", "shown but not answered: not kept")
        const restarted = createPage()
        verify(restarted.setupPart.offerIfFresh(), "a restart with the offer unanswered offers it again")
        restarted.destroy()
        Bridge.connectSessionAsync("mock://setup-offer")
        tryVerify(() => Bridge.connected, 10000)
        verify(!askedRow(w).visible, "not while a session is connected: a restore is refused then")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        tryVerify(() => askedRow(w).visible, 2000, "still asked after it ends")
        w.dash.drivePart.driving = true
        verify(!askedRow(w).visible, "not in the drive view")
        w.dash.drivePart.driving = false
        verify(askedRow(w).visible, "back when the drive view is off")
        w.dash.editing = true
        verify(!askedRow(w).visible, "not while the layout is edited")
        w.dash.editing = false
        press(w.dash, "dashSetupOfferNo")
        verify(!part.offer && !askedRow(w).visible, "Not now ends it")
        tryVerify(() => pagesEnd() === endBefore, 2000, "the room is given back when answered")
        verify(!part.offerIfFresh(), "the same install isn't asked again")
        tryVerify(() => String(stored.value("setupOffered")) === "true", 2000, "kept for the next start")
        w.page.destroy()
        const again = createPage()
        verify(!again.setupPart.offerIfFresh(), "nor at the next start")
    }

    function test_anInstallThatHoldsSomethingIsNotAskedAndNotAskedLater() {
        const w = freshWired()
        w.page.saveVehicles(VehicleBook.add(VehicleBook.empty(), "Mine"))
        verify(!w.page.setupPart.offerIfFresh())
        verify(!askedRow(w).visible)
        w.page.saveVehicles(VehicleBook.empty())
        verify(!w.page.setupPart.offerIfFresh(), "judged once: emptying it later doesn't ask")
        tryVerify(() => String(stored.value("setupOffered")) === "true", 2000, "kept at the judgment, nothing was shown")
    }

    function test_yesOpensThePickerAndTheReviewAndRestoresNothingUntilTheConfirm() {
        const w = freshWired()
        press(w.page, "vehicleNew")
        w.page.open("signals")
        verify(importExample(w.page))
        const url = savedFrom(w, "offer.json")
        emptied(w)
        const x = freshWired()
        const part = x.page.setupPart
        const dialog = find(x.page, "setupOpenDialog")
        dialog.usePicker = true
        DocumentPicker.setPickerForTesting(true)
        verify(part.offerIfFresh())
        tryVerify(() => askedRow(x).visible, 2000)
        Bridge.consent.refresh()
        tryVerify(() => !Bridge.consent.busy, 5000)
        const consents = Bridge.consent.records.length
        press(x.dash, "dashSetupOfferYes")
        verify(!part.offer && !askedRow(x).visible, "answered")
        verify(dialog.request > 0, "the system's picker is open")
        compare(surfacedSpy.count, 0, "nothing shown before a file is picked")
        DocumentPicker.deliver(dialog.request, -1, url.toString(), "offer.json")
        compare(surfacedSpy.count, 1, "Settings, Advanced is brought up for the review")
        verify(find(x.page, "setupReview").visible)
        compare(Bridge.plugins().length, 0, "nothing comes in before the confirm")
        compare(x.page.vehicles.list.length, 0)
        press(x.page, "setupConfirm")
        verify(!part.noteBad, part.note)
        compare(Bridge.plugins().length, 1, "the confirm restores it")
        compare(x.page.vehicles.list.length, 1)
        Bridge.consent.refresh()
        tryVerify(() => !Bridge.consent.busy, 5000)
        compare(Bridge.consent.records.length, consents, "no consent or unlock is given")

        surfacedSpy.clear()
        part.answerOffer(true)
        DocumentPicker.deliver(dialog.request, 0, "", "")
        compare(surfacedSpy.count, 0, "a cancel says nothing")
        verify(!part.fromOffer)

        part.answerOffer(true)
        DocumentPicker.deliver(dialog.request, -1, fileWith("no.json", "{").toString(), "no.json")
        compare(surfacedSpy.count, 1, "a refusal is shown where its note is")
        verify(part.noteBad && /isn't a setup file/.test(part.note), part.note)
        compare(part.review, null)

        part.answerOffer(true)
        DocumentPicker.deliver(dialog.request, -1, "", "")
        compare(surfacedSpy.count, 2, "a picker that fails is shown too")
        verify(part.noteBad, part.note)
        part.openFrom(fileWith("no2.json", "{"))
        compare(surfacedSpy.count, 2, "a restore begun in Settings isn't moved")
        emptied(x)
    }
}
