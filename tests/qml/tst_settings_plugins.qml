
import QtCore
import QtQuick
import QtTest
import App
import AppTest

SettingsKit {
    id: testCase
    name: "SettingsPlugins"

    function test_aReplacedPluginShowsItsCurrentConsentOnly() {
        const page = createPage()
        const part = find(page, "settingsConsents")
        const old = { id: "acme", fingerprint: "aa", file: false }
        const now = { id: "acme", fingerprint: "bb", file: false }
        const gone = { id: "gone", fingerprint: "cc", file: false }
        const own = { id: "acme", fingerprint: "dd", file: true }
        compare(part.currentRecords([old, now, gone, own], [{ id: "acme", fingerprint: "bb" }]), [now, gone, own])
        compare(part.currentRecords([old], []), [old], "a plugin no longer installed keeps its record to withdraw")
    }

    function test_aWaitingIntoChoiceGoesWithItsPlugin() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        verify(importFile(page, "trip.json", "Trip extras"))
        verify(page.importPart.importFile(Harness.writeScratchFile("two.json", signalFileText("Two", "D101"))))
        verify(page.importPart.keepPending(page.picksPart.pluginList[0].sha256, "two"))
        verify(page.importPart.importFile(Harness.writeScratchFile("three.json", signalFileText("Three", "D102"))))
        press(page, "importInto_0")
        verify(find(page, "importKeep").visible, "Into chosen: Keep shows")

        verify(page.rowActionsPart.removeVariant(rowData(page, "plugin.trip-extras.two")))
        compare(page.importPart.importInto, "", "the rewritten plugin's old sha256 is no choice")
        verify(!find(page, "importKeep").visible, "Keep waits for Into again")
        press(page, "importInto_0")
        verify(find(page, "importKeep").visible)

        verify(page.rowActionsPart.removePlugin(page.picksPart.pluginList[0].sha256))
        compare(page.importPart.importInto, "")
        verify(!find(page, "importKeep").visible)
        verify(page.importPart.pendingImport !== null, "the file still waits")
    }

    function test_mineMarksAPluginAsTheUsersAndItsNewerExportUpdatesIt() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        verify(importFile(page, "trip.json", "Trip extras"))
        verify(page.importPart.importFile(Harness.writeScratchFile("two.json", signalFileText("Two", "D101"))))
        verify(page.importPart.keepPending(page.picksPart.pluginList[0].sha256, "two"))
        const first = Harness.writeScratchFile("trip-1.havne-plugin.json", "")
        page.rowActionsPart.saving = page.rowActionsPart.pluginSave(page.picksPart.pluginList[0].sha256)
        compare(page.rowActionsPart.saving.file, "trip-extras.havne-plugin.json", "the name the dialog starts from")
        verify(page.rowActionsPart.saveTo(first))
        compare(find(page, "signalNote").text, "Trip extras exported to the file you chose")
        verify(page.importPart.importFile(Harness.writeScratchFile("three.json", signalFileText("Three", "D102"))))
        verify(page.importPart.keepPending(page.picksPart.pluginList[0].sha256, "three"))
        const second = Harness.writeScratchFile("trip-2.havne-plugin.json", "")
        page.rowActionsPart.saving = page.rowActionsPart.pluginSave(page.picksPart.pluginList[0].sha256)
        verify(page.rowActionsPart.saveTo(second))

        page.rowActionsPart.openRow = "plugin.trip-extras.base"
        const asking = rowOf(page, "plugin.trip-extras.base")
        find(asking, "rowRemove").clicked()
        verify(find(asking, "signalsConfirm").visible)
        verify(!find(asking, "rowActions").visible, "the question in the actions' place")
        compare(find(asking, "signalsConfirmText").text,
                "Remove Trip extras? It is yours, and no other copy exists")
        verify(!find(page, "signalImport").enabled, "nothing else past the question")
        verify(!find(asking, "rowMore").enabled, "the asking row stays open")
        find(asking, "signalsConfirmCancel").clicked()
        compare(page.picksPart.pluginList.length, 1, "Cancel keeps it")
        verify(find(asking, "rowActions").visible, "the actions back")
        find(asking, "rowRemove").clicked()
        find(asking, "signalsConfirmRemove").clicked()
        compare(page.picksPart.pluginList.length, 0)
        compare(page.picksPart.picks, ["obd2"])

        verify(page.importPart.importFile(first))
        compare(find(page, "signalNote").text, "Trip extras 1.1.0 added: pick a variant below")
        page.rowActionsPart.openRow = "plugin.trip-extras.base"
        let row = rowOf(page, "plugin.trip-extras.base")
        compare(find(row, "rowReads").text, "1 signal")
        verify(find(row, "rowMine").visible)
        verify(find(row, "rowCopy").visible)
        verify(!find(row, "rowReplace").visible, "someone else's variants aren't changed here")
        verify(find(row, "rowMineLine").visible)
        compare(find(row, "rowMineLine").text,
                "Mine marks it as yours, so its variants can be changed here; a newer export "
                + "of the same plugin then updates it in place.")
        find(row, "rowCopy").clicked()
        verify(find(row, "rowCopyPanel").visible)
        find(row, "rowMine").clicked()
        compare(find(page, "signalNote").text, "Trip extras is yours now")
        row = rowOf(page, "plugin.trip-extras.base")
        compare(find(row, "rowReads").text, "1 signal · yours")
        verify(find(row, "rowReplace").visible)
        verify(!find(row, "rowMine").visible)
        verify(!find(row, "rowMineLine").visible)
        verify(!find(row, "rowCopy").visible)
        verify(!find(row, "rowCopyPanel").visible, "Copy's choices go with Copy")
        verify(!page.rowActionsPart.copyShown)
        pressRow(page, "plugin.trip-extras.two")

        verify(page.importPart.importFile(second))
        compare(find(page, "signalNote").text, "Trip extras updated from 1.1.0 to 1.2.0")
        compare(page.picksPart.variantRows.map(r => r.variant), ["base", "two", "three"])
        verify(page.picksPart.variantRows.every(r => r.mine), "still the user's")
        compare(page.picksPart.picks, ["obd2", "plugin.trip-extras.two"], "the pick stays")
        compare(Harness.storedPlugins().length, 1)
    }

    function test_aVariantIsCopiedIntoAPluginOfTheUsersOwnAndSavedAsASignalFile() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        verify(importExample(page))
        const theirs = page.picksPart.pluginList[0].sha256
        page.rowActionsPart.openRow = "plugin.example-sim.my2019"
        let row = rowOf(page, "plugin.example-sim.my2019")
        verify(!find(row, "rowCopyPanel").visible)
        find(row, "rowCopy").clicked()
        verify(find(row, "rowCopyPanel").visible)
        verify(findChild(row, "copyInto_0") === null, "no plugin of the user's own yet")
        find(row, "copyAsNew").clicked()
        compare(find(page, "signalProblem").text, "")
        compare(page.picksPart.ownPlugins.length, 1)
        const copy = page.picksPart.ownPlugins[0]
        compare(find(page, "signalNote").text,
                "Example: the simulated car: my2019 copied into " + copy.name + " " + copy.version
                + " (The copy won't follow Example: the simulated car's updates to my2019)")
        verify(!page.rowActionsPart.copyShown, "the choice closes")
        compare(page.picksPart.pluginList.length, 2, "the original stays")
        compare(page.picksPart.picks, ["obd2"], "a copy is no pick")
        verify(rowData(page, copy.profiles[0]).mine)

        page.rowActionsPart.openRow = "plugin.example-sim.base"
        row = rowOf(page, "plugin.example-sim.base")
        find(row, "rowCopy").clicked()
        const intoOwn = find(row, "copyInto_0")
        compare(intoOwn.text, "Into " + copy.name)
        intoOwn.clicked()
        compare(find(page, "signalProblem").text, "")
        compare(page.picksPart.ownPlugins.length, 1)
        compare(page.picksPart.ownPlugins[0].variants.length, 2, "a variant of its own beside the first")

        const what = page.rowActionsPart.variantSave(rowData(page, "plugin.example-sim.my2019"))
        compare(what.file, "example-sim-my2019.json", "the variant, where the plugin has several")
        const url = Harness.writeScratchFile("saved.json", "x".repeat(2000))
        page.rowActionsPart.saving = what
        verify(page.rowActionsPart.saveTo(url))
        compare(page.rowActionsPart.saving, null)
        compare(Harness.readScratchFile(url), Bridge.pluginVariantText(theirs, "my2019").text)
        compare(find(page, "signalNote").text,
                "Example: the simulated car: my2019 saved to the file you chose")
        verify(page.importPart.importFile(url), "it reads back as a signal file")
        compare(page.importPart.pendingImport.kind, "signals")
        press(page, "importDiscard")
        compare(page.importPart.pendingImport, null)
        verify(!find(page, "importPanel").visible)

        verify(importFile(page, "extras.json", "Extras"))
        compare(page.rowActionsPart.variantSave(rowData(page, "plugin.extras.base")).file, "extras.json")
        page.rowActionsPart.saving = { kind: "variant", sha256: "a".repeat(64), variant: "base", name: "Gone",
                        file: "gone.json" }
        verify(!page.rowActionsPart.saveTo(url))
        compare(find(page, "signalProblem").text, "The store has no such plugin")
        compare(find(page, "signalNote").text, "")

        find(page, "uriField").text = "mock://demo"
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 5000, "connected")
        page.open("signals")
        page.rowActionsPart.openRow = "plugin.example-sim.base"
        row = rowOf(page, "plugin.example-sim.base")
        verify(find(row, "rowSave").enabled, "Save reads the copy alone")
        verify(find(row, "rowExport").enabled)
        verify(find(row, "rowCheck").enabled, "Check reads the copy alone")
        find(row, "rowCheck").clicked()
        verify(find(row, "pluginCheck").visible)
        compare(find(row, "checkNoGauge").count, 9, "the example's signals with no gauge, of both variants")
        verify(!find(row, "checkNothing").visible)
        verify(Bridge.connected, "the session was left as it was")
        verify(!find(row, "rowCopy").enabled)
        verify(!find(row, "rowRemove").enabled)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000)
    }

    function test_exportSaysWhatAShareAlikeVariantAsksAndWritesTheStoresCopy() {
        const page = createPage()
        find(page, "vehicleLabelField").text = "Daily driver"
        press(page, "vehicleNew")
        page.open("signals")
        verify(obdbRead(page, "2021"))
        press(page, "obdbKeep")
        const profile = "plugin.daily-driver-obdb.my2021"
        const sha = rowData(page, profile).sha256
        page.rowActionsPart.openRow = profile
        const row = rowOf(page, profile)
        verify(!find(row, "rowExportNote").visible)
        verify(page.rowActionsPart.exportWaits(sha), "the note comes before the dialog")
        verify(find(row, "rowExportNote").visible)
        compare(find(row, "exportNoteText").text,
                "Variant 'my2021' holds data under CC-BY-SA-4.0, a share-alike license: whoever "
                + "passes the plugin on keeps that license and the variant's source with it")
        find(row, "exportCancel").clicked()
        verify(!find(row, "rowExportNote").visible)

        verify(!find(row, "pluginCheck").visible, "Check says nothing until pressed")
        find(row, "rowCheck").clicked()
        compare(find(row, "checkVariants").count, 1)
        compare(find(row, "checkVariants").itemAt(0).text,
                "Variant 'my2021' is under CC-BY-SA-4.0: variant 'my2021' holds data under CC-BY-SA-4.0, a "
                + "share-alike license: whoever passes the plugin on keeps that license and the variant's "
                + "source with it")
        page.rowActionsPart.openRow = ""
        verify(!find(row, "pluginCheck").visible, "the report goes with More")
        page.rowActionsPart.openRow = profile
        verify(!find(row, "pluginCheck").visible, "and comes back only when Check is pressed")

        const url = Harness.writeScratchFile("out.havne-plugin.json", "")
        page.rowActionsPart.saving = page.rowActionsPart.pluginSave(sha)
        compare(page.rowActionsPart.saving.file, "daily-driver-obdb.havne-plugin.json")
        verify(page.rowActionsPart.saveTo(url))
        compare(find(page, "signalNote").text, "Daily driver OBDb exported to the file you chose")
        verify(page.importPart.importFile(url))
        compare(find(page, "signalNote").text, "Daily driver OBDb 1.0.0 is here already")
        compare(page.picksPart.pluginList.length, 1)

        const packed = Harness.writeExamplePlugin("example-sim.havne-plugin.json")
        verify(page.importPart.importFile(packed))
        const example = page.picksPart.pluginList.find(p => p.id === "example-sim").sha256
        verify(!page.rowActionsPart.exportWaits(example))
        compare(page.rowActionsPart.exportNote, "")
        const copy = Harness.writeScratchFile("example-out.havne-plugin.json", "")
        page.rowActionsPart.saving = page.rowActionsPart.pluginSave(example)
        verify(page.rowActionsPart.saveTo(copy))
        compare(Harness.readScratchFile(copy), Harness.readScratchFile(packed))
        verify(page.rowActionsPart.exportWaits("0123"), "a plugin the store lacks opens no dialog")
        compare(find(page, "signalProblem").text, "The store has no such plugin")
    }

    function test_checkListsEachPageThatFailsWhatItsCoreIsTooOldForAndSaysNothingToFixOfACleanPlugin() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        verify(page.importPart.importFile(Harness.pluginFixture("pages-bad.json")))
        verify(page.importPart.importFile(Harness.pluginFixture("packed.json")))

        page.rowActionsPart.openRow = "plugin.pages-bad.base"
        let row = rowOf(page, "plugin.pages-bad.base")
        find(row, "rowCheck").clicked()
        verify(find(row, "pluginCheck").visible)
        verify(!find(row, "checkNothing").visible)
        const pages = find(row, "checkPages")
        compare(pages.count, 3)
        compare(pages.itemAt(0).text, "pages/unknown.json (phone, Exhaust): a cell reads key:egt, which no variant "
                                      + "of the plugin has")
        compare(pages.itemAt(1).text, "pages/wide.json (phone, Engine): 1 cell doesn't read: a field of the wrong "
                                      + "kind or past its bound")
        compare(pages.itemAt(2).text, "pages/twice.json (phone, Engine): another phone page is named \"Engine\": "
                                      + "the list of pages would show two the same")
        const core = find(row, "checkRequires")
        compare(core.count, 1)
        verify(core.itemAt(0).text.startsWith("requires core 0.1.0, and 0.9.0 is needed: the manifest has \"pages\""))
        compare(find(row, "checkNoGauge").count, 1)
        verify(find(row, "checkNoGauge").itemAt(0).text.startsWith("Oil Temp (base): no gauge block: "))
        compare(find(row, "checkFixtures").text, "Value fixtures run from a plugin's folder with havne-cli plugins "
                                                  + "check: a packed plugin carries none")
        verify(!find(row, "checkConversation").visible)
        compare(find(row, "checkPlans").count, 0)

        page.rowActionsPart.openRow = "plugin.packed.base"
        row = rowOf(page, "plugin.packed.base")
        verify(!find(row, "pluginCheck").visible)
        find(row, "rowCheck").clicked()
        verify(find(row, "checkNothing").visible)
        compare(find(row, "checkNothing").text, "Nothing to fix")
        compare(find(row, "checkPages").count, 0)
        compare(find(row, "checkRequires").count, 0)
        compare(find(row, "checkNoGauge").count, 0)
        compare(find(row, "checkVariants").itemAt(0).text, "Variant 'base' is under MIT")
        verify(find(row, "checkFixtures").visible)
    }

    function test_theFilesThatDidntMoveAreListedAndRemoved() {
        const a = "a".repeat(64)
        const b = "b".repeat(64)
        const book = VehicleBook.change(VehicleBook.add(VehicleBook.empty(), "Daily driver"), v => {
            v.unmigrated = [{ sha256: a, name: "Old extras", words: "line 3: no such key 'bitz'" }]
        })
        book.unmigrated = [{ sha256: b, name: "Loose", words: "Its vehicle was not read", kept: false }]
        storedVehicles.setValue("book", VehicleBook.serialize(book))
        storedVehicles.sync()
        const page = createPage()
        page.open("signals")
        verify(find(page, "unmigratedTitle").visible)
        compare(find(page, "unmigratedTitle").text, "Not moved from the earlier version:")
        compare(find(find(page, "unmigrated_0"), "unmigratedText").text,
                "Old extras: line 3: no such key 'bitz'")
        compare(find(find(page, "unmigrated_1"), "unmigratedText").text,
                "Loose: Its vehicle was not read (its copy is still in the earlier version's folder)")
        compare(page.rowActionsPart.unmigratedSave(page.rowActionsPart.unmigratedRows[0]).file, "signals.json")

        page.rowActionsPart.saving = page.rowActionsPart.unmigratedSave(page.rowActionsPart.unmigratedRows[0])
        verify(!page.rowActionsPart.saveTo(Harness.writeScratchFile("left.json", "")))
        compare(find(page, "signalProblem").text, "Its copy is gone from the earlier version's folder")

        const kept = find(page, "unmigrated_0")
        find(kept, "unmigratedRemove").clicked()
        compare(page.rowActionsPart.unmigratedRows.map(r => r.name), ["Old extras", "Loose"], "asked first")
        const question = find(kept, "unmigratedConfirm")
        verify(question.visible, "in the file's row")
        compare(find(question, "signalsConfirmText").text, "Remove Old extras? Its kept copy goes with it")
        verify(!find(kept, "unmigratedSave").visible, "the question in the buttons' place")
        verify(!find(page, "signalImport").enabled, "nothing else past the question")
        find(question, "signalsConfirmCancel").clicked()
        compare(page.rowActionsPart.unmigratedRows.length, 2, "Cancel keeps it")
        find(kept, "unmigratedRemove").clicked()
        find(question, "signalsConfirmRemove").clicked()
        compare(page.rowActionsPart.unmigratedRows.map(r => r.name), ["Loose"])
        verify(page.pickedVehicle.unmigrated === undefined, "the vehicle's record is gone")
        find(find(page, "unmigrated_0"), "unmigratedRemove").clicked()
        compare(page.rowActionsPart.unmigratedRows, [])
        verify(page.vehicles.unmigrated === undefined)
        tryVerify(() => !find(page, "unmigratedTitle").visible, 1000)

        page.saveVehicles(Object.assign(VehicleBook.copy(page.vehicles),
                                        { unmigrated: [{ sha256: b, name: "Loose", words: "w" }] }))
        page.ownPart.forgetVehicles(true)
        compare(page.rowActionsPart.unmigratedRows.map(r => r.name), ["Loose"])
    }

    function test_aBookFromALaterHavneIsLeftAsItIs() {
        const later = JSON.stringify({ format: 3, salt: "s", picked: "v1",
                                       list: [{ id: "v1", label: "Daily driver", shape: "new" }] })
        storedVehicles.setValue("book", later)
        storedVehicles.sync()
        const page = createPage()
        verify(page.bookLater)
        compare(page.pickedVehicle, null)
        page.open("vehicle")
        verify(find(page, "vehicleBookLater").visible)
        verify(!find(page, "vehicleNew").enabled)
        page.saveVehicles(VehicleBook.add(VehicleBook.empty(), "Mine"))
        compare(page.pickedVehicle, null, "no vehicle is made over it")
        verify(importFile(page, "extras.json", "Extras"), "the store works without the book")
        page.destroy()
        wait(10)
        storedVehicles.sync()
        compare(storedVehicles.value("book"), later, "the stored book is as it was")
    }

}
