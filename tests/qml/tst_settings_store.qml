
import QtCore
import QtQuick
import QtTest
import App
import AppTest

SettingsKit {
    id: testCase
    name: "SettingsStore"

    function test_aPluginNoVehiclePicksSaysItIsNotInUse() {
        const page = createPage()
        page.open("signals")
        verify(find(page, "signalsNone").visible)
        compare(signalsRow(page).summary, "none yet")
        verify(find(page, "signalImport").visible, "Import needs no vehicle")
        verify(!find(page, "settingsOwnSignalsPart").visible, "no own signals with no vehicle")
        verify(importFile(page, "extras.json", "Extras"))
        compare(find(page, "signalNote").text, "Extras 1.0.0 added")
        verify(!find(page, "signalsNone").visible)
        compare(signalsRow(page).summary, "1 plugin")
        let row = rowOf(page, "plugin.extras.base")
        verify(!find(row, "rowPick").enabled, "no vehicle to pick it for")
        verify(find(row, "rowUnused").visible)
        compare(find(row, "rowUnused").text, "Not in use: add or pick a vehicle, then pick it here.")
        verify(!find(row, "rowCaption").visible, "no car, no groups")

        press(page, "vehicleNew")
        compare(signalsRow(page).summary, "1 plugin, none picked")
        row = rowOf(page, "plugin.extras.base")
        verify(find(row, "rowUnused").visible, "still no vehicle's")
        compare(find(row, "rowUnused").text, "Not in use: press it to pick it for Vehicle 1.")
        verify(!find(row, "rowCaption").visible, "imported for no vehicle, and not picked")
        verify(find(page, "settingsOwnSignalsPart").visible, "own signals with a vehicle")
        pressRow(page, "plugin.extras.base")
        compare(page.picksPart.picks, ["obd2", "plugin.extras.base"])
        row = rowOf(page, "plugin.extras.base")
        compare(find(row, "rowCaption").text, "For this car:", "a pick is this car's")
        verify(find(row, "rowPick").checked)
        verify(find(row, "rowPickMark").visible, "a mark, not the fill alone")
        verify(!find(row, "rowUnused").visible)
        compare(find(row, "rowPick").Accessible.name, "Extras 1.0.0, 1 signal · yours, picked")
        compare(signalsRow(page).summary, "1 plugin: Extras")
        verify(signalsRow(page).warn !== true)

        press(page, "vehicleNew")
        compare(page.picksPart.picks, ["obd2"])
        verify(!find(rowOf(page, "plugin.extras.base"), "rowUnused").visible, "Vehicle 1 picks it")
        verify(!rowData(page, "plugin.extras.base").forCar, "Vehicle 1's pick, not this one's")
        compare(signalsRow(page).summary, "1 plugin, none picked")
        pressRow(page, "plugin.extras.base")
        verify(rowData(page, "plugin.extras.base").forCar)
        pressRow(page, "plugin.extras.base")
        compare(page.picksPart.picks, ["obd2"], "pressed again, undone")
        verify(!rowData(page, "plugin.extras.base").forCar, "and no longer this car's")
    }

    function test_aSignalFileWaitsThenIsKeptAsAPluginAndPicked() {
        storedVehicles.setValue("document", "an earlier version's text")
        storedVehicles.sync()
        let page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        verify(page.importPart.importFile(Harness.writeScratchFile("extras.json", signalFileText("Extras"))))
        verify(find(page, "importPanel").visible, "it waits for where it goes")
        compare(find(page, "importText").text, "Extras: a signal file")
        verify(findChild(page, "importInto_0") === null, "no plugin of the user's own to take it")
        compare(Harness.storedPlugins(), [], "nothing kept yet")
        press(page, "importAsNew")
        verify(!find(page, "importPanel").visible)
        compare(Harness.storedPlugins().length, 1)
        compare(page.picksPart.picks, ["obd2", "plugin.extras.base"], "picked at once for the picked vehicle")
        compare(find(page, "signalNote").text, "Extras 1.0.0 added: picked for Vehicle 1")
        const row = rowOf(page, "plugin.extras.base")
        compare(find(row, "rowCaption").text, "For this car:")
        compare(find(row, "rowTitle").text, "Extras 1.0.0")
        compare(find(row, "rowReads").text, "1 signal · yours")
        verify(find(row, "rowPick").checked)

        find(page, "uriField").text = "mock://demo"
        const set = page.picksPart.together.profile
        const choice = find(page, "profile_" + set)
        compare(choice.text, "Vehicle 1")
        choice.clicked()
        compare(find(page, "uriField").text, "mock://demo?profile=" + set)
        compare(find(page, "profileHint").text,
                "obd2's standard signals and those of the plugin picked for Vehicle 1, read together")
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 5000, "a session decodes with it")
        compare(find(page, "errorLabel").text, "")
        page.open("signals")
        verify(find(page, "signalLockedNote").visible)
        verify(!find(page, "signalImport").enabled)
        verify(!find(rowOf(page, "plugin.extras.base"), "rowPick").enabled)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000)

        page.destroy()
        wait(10)
        tryVerify(() => { storedVehicles.sync(); return String(storedVehicles.value("book", "")) !== "" },
                  2000, "the book is written")
        const book = JSON.parse(storedVehicles.value("book"))
        compare(book.format, 2)
        compare(book.list[0].picks, ["obd2", "plugin.extras.base"])
        compare(storedVehicles.value("document"), "an earlier version's text",
                "the earlier version's key is never written")
        page = createPage()
        compare(page.picksPart.picks, ["obd2", "plugin.extras.base"], "a restart keeps the pick")
        verify(find(rowOf(page, "plugin.extras.base"), "rowPick").checked)

        verify(importFile(page, "again.json", "Extras"))
        compare(find(page, "signalNote").text, "Extras 1.0.0 is here already")
        compare(Harness.storedPlugins().length, 1)
        const pair = JSON.parse(signalFileText("Pair"))
        pair.signals.push({ key: "b", name: "B", read: { service: "22", number: "D101" },
                            field: { byte: 0, bits: 8 } })
        verify(page.importPart.importFile(Harness.writeScratchFile("pair.json", JSON.stringify(pair))))
        press(page, "importAsNew")
        compare(find(rowOf(page, "plugin.pair.base"), "rowReads").text, "2 signals · yours")
        compare(signalsRow(page).summary, "2 plugins: Extras and 1 more")
    }

    function test_theSignalsPagesPickReachesItsImport() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        DocumentPicker.setPickerForTesting(true)
        const dialog = find(page, "signalImportDialog")
        dialog.usePicker = true
        dialog.open()
        DocumentPicker.deliver(dialog.request, -1,
            Harness.writeScratchFile("picked (1).json", signalFileText("Picked")).toString(),
            "picked (1).json")
        verify(find(page, "importPanel").visible, "the pick reached the import: the file waits")
        compare(find(page, "importText").text, "Picked: a signal file")
        verify(page.importPart.keepPending("", ""))
        compare(find(page, "signalNote").text, "Picked 1.0.0 added: picked for Vehicle 1")

        dialog.open()
        DocumentPicker.deliver(dialog.request, -1, "", "")
        compare(find(page, "signalProblem").text, "The picker returned no document")
        compare(find(page, "signalNote").text, "", "no earlier note beside the words")

        page.picksPart.signalProblem = ""
        page.importPart.startReplace(rowData(page, "plugin.picked.base"))
        dialog.open()
        DocumentPicker.deliver(dialog.request, -1, "", "")
        compare(find(page, "signalProblem").text, "The picker returned no document")
        compare(page.importPart.replaceTarget, null, "and the next Import is an import")
    }

    function test_theSignalsPagesSavePickReachesItsWrite() {
        const page = createPage()
        press(page, "vehicleNew")
        verify(page.importPart.importFile(Harness.writeScratchFile("picked.json", signalFileText("Picked")))
               && page.importPart.keepPending("", ""))
        page.open("signals")
        DocumentPicker.setPickerForTesting(true)
        const row = rowData(page, "plugin.picked.base")
        const save = find(page, "signalSaveDialog")
        save.usePicker = true
        page.rowActionsPart.saveVariantAs(row)
        compare(DocumentPicker.titleForTesting(), "picked.json")
        const out = Harness.writeScratchFile("picked out (1).json", "")
        DocumentPicker.deliver(save.request, -1, out.toString(), "89", -1)
        compare(find(page, "signalProblem").text, "")
        compare(find(page, "signalNote").text, "Picked saved to the file you chose")
        verify(Harness.readScratchFile(out).includes("Picked"), "the picked document holds the file")

        page.rowActionsPart.saveVariantAs(row)
        compare(DocumentPicker.titleForTesting(), "picked.json",
                "the page's name again, never the last answer's")
        DocumentPicker.deliver(save.request, -1, "", "")
        compare(find(page, "signalProblem").text, "The picker returned no document")
        compare(find(page, "signalNote").text, "", "no earlier note beside the words")
        compare(page.rowActionsPart.saving, null, "and no save waits")

        page.rowActionsPart.exportPluginAs(row.sha256)
        compare(DocumentPicker.titleForTesting(), "picked.havne-plugin.json",
                "an export's own name")
        DocumentPicker.deliver(save.request, 0, "", "")
        compare(page.rowActionsPart.saving, null, "a cancel leaves no save waiting")
        compare(find(page, "signalProblem").text, "", "and says nothing")

        const uri = "content://com.android.externalstorage.documents/document/"
                    + "primary%3ADownload%2Fpicked.json"
        page.rowActionsPart.saveVariantAs(row)
        page.rowActionsPart.saving = null
        DocumentPicker.deliver(save.request, -1, uri, "picked.json",
                               DocumentPicker.launchedMsForTesting() + 50)
        compare(DocumentPicker.verdictOfForTesting(uri), 0, "the refusal took the verdict")
    }

    function test_aFileCoreRefusesOrOfNoKindIsNotKept() {
        const page = createPage()
        press(page, "vehicleNew")
        const bad = Harness.writeScratchFile("bad.json", signalFileText("Bad").replace("bits", "bitz"))
        verify(!(page.importPart.importFile(bad) && page.importPart.keepPending("", "")))
        let words = find(page, "signalProblem").text
        verify(words.includes("bitz") && words.includes("line"), words)
        verify(!words.includes("bad.json"), "never the path")
        compare(page.picksPart.picks, ["obd2"])
        compare(Harness.storedPlugins(), [])
        page.importPart.discardImport()

        verify(!page.importPart.importFile(Harness.writeScratchFile("other.json", "{\"ecu\": 1}")))
        compare(find(page, "signalProblem").text,
                "The file is neither a plugin, a signal file nor an OBDb signal set")
        verify(!find(page, "importPanel").visible, "nothing waits")

        verify(!page.importPart.importFile(Harness.writeScratchFile("broken.havne-plugin.json",
                                                         "{\"havne_plugin\": 2}")))
        words = find(page, "signalProblem").text
        verify(words !== "" && !words.includes("broken.havne"), words)
        compare(Harness.storedPlugins(), [])

        verify(importFile(page, "good.json", "Extras"))
        compare(find(page, "signalProblem").text, "", "a good import clears the last refusal")
    }

    function test_aSignalFileGoesIntoAPluginOfTheUsersOwnOrInAVariantsPlace() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        verify(importFile(page, "extras.json", "Extras"))
        verify(page.importPart.importFile(Harness.writeScratchFile("track.json", signalFileText("Track day", "D101"))))
        const into = find(page, "importInto_0")
        compare(into.text, "Into Extras")
        verify(!find(page, "importVariantField").visible, "no variant asked before Into")
        into.clicked()
        verify(find(page, "importVariantField").visible)
        compare(page.signalsPart.importVariantField.text, "track-day", "the id the file's name gives")
        verify(!find(page, "importReplaces").visible)
        page.signalsPart.importVariantField.text = "base"
        compare(find(page, "importReplaces").text, "replaces base")
        page.signalsPart.importVariantField.text = "Bad Id"
        press(page, "importKeep")
        verify(find(page, "signalProblem").text !== "", "core refuses the id")
        verify(find(page, "importPanel").visible, "and the file still waits")
        compare(page.picksPart.pluginList[0].version, "1.0.0", "nothing changed")
        page.signalsPart.importVariantField.text = "track"
        press(page, "importKeep")
        compare(find(page, "signalProblem").text, "")
        verify(!find(page, "importPanel").visible)
        compare(find(page, "signalNote").text,
                "Extras 1.1.0 now has the variant track: picked for Vehicle 1")
        compare(page.picksPart.variantRows.map(r => page.picksPart.rowTitle(r)),
                ["Extras 1.1.0: base", "Extras 1.1.0: track"])
        compare(page.picksPart.picks, ["obd2", "plugin.extras.base", "plugin.extras.track"])
        compare(Harness.storedPlugins().length, 1, "one copy: the plugin's newest")
        compare(signalsRow(page).summary, "1 plugin: Extras: base and 1 more")

        verify(page.importPart.importFile(Harness.writeScratchFile("other.json", signalFileText("Other", "D102"))))
        find(page, "importInto_0").clicked()
        page.signalsPart.importVariantField.text = "track"
        press(page, "importKeep")
        compare(find(page, "signalNote").text, "Extras 1.2.0: variant track replaced")
        compare(page.picksPart.picks.length, 3)

        pressRow(page, "plugin.extras.base")
        compare(page.picksPart.picks, ["obd2", "plugin.extras.track"])
        verify(page.importPart.importFile(Harness.writeScratchFile("base.json", signalFileText("Base", "D104"))))
        find(page, "importInto_0").clicked()
        compare(page.signalsPart.importVariantField.text, "base")
        page.signalsPart.importVariantField.text = ""
        compare(find(page, "importReplaces").text, "replaces base")
        press(page, "importKeep")
        compare(find(page, "signalNote").text, "Extras 1.3.0: variant base replaced: picked for Vehicle 1")
        compare(page.picksPart.picks, ["obd2", "plugin.extras.track", "plugin.extras.base"], "not the plugin's last variant")
        verify(Bridge.pluginVariantText(page.picksPart.pluginList[0].sha256, "base").text.includes("D104"))

        page.importPart.startReplace(rowData(page, "plugin.extras.base"))
        compare(find(page, "signalImportDialog").title, "Replace Extras: base with a signal file")
        verify(!page.importPart.importFile(Harness.writeExamplePlugin("example-sim.havne-plugin.json")))
        compare(find(page, "signalProblem").text, "Not a signal file: only one takes a variant's place")
        compare(page.picksPart.pluginList.length, 1, "the package was not imported")
        compare(page.importPart.replaceTarget, null, "and the next Import is an import")
        pressRow(page, "plugin.extras.base")
        compare(page.uriPart.profileChoice, page.picksPart.together.profile, "the field follows the set of now")
        page.importPart.startReplace(rowData(page, "plugin.extras.base"))
        verify(page.importPart.importFile(Harness.writeScratchFile("third.json", signalFileText("Third", "D103"))))
        verify(!find(page, "importPanel").visible, "kept at once")
        compare(find(page, "signalNote").text, "Extras 1.4.0: variant base replaced")
        verify(Bridge.pluginVariantText(page.picksPart.pluginList[0].sha256, "base").text.includes("D103"),
               "the row reads the new file")
        compare(page.picksPart.picks, ["obd2", "plugin.extras.track"], "Replace picks nothing")
        compare(page.uriPart.profileChoice, page.picksPart.together.profile, "and the field reads the set of now")
        pressRow(page, "plugin.extras.base")

        page.rowActionsPart.openRow = "plugin.extras.track"
        const remove = find(rowOf(page, "plugin.extras.track"), "rowRemoveVariant")
        verify(remove.visible)
        remove.clicked()
        find(rowOf(page, "plugin.extras.track"), "signalsConfirmRemove").clicked()
        compare(page.picksPart.picks, ["obd2", "plugin.extras.base"])
        compare(page.picksPart.variantRows.map(r => page.picksPart.rowTitle(r)), ["Extras 1.5.0"])
        page.rowActionsPart.openRow = "plugin.extras.base"
        const row = rowOf(page, "plugin.extras.base")
        verify(find(row, "rowReplace").visible)
        verify(!find(row, "rowRemoveVariant").visible, "never a plugin's last variant")
        verify(!find(row, "rowCopy").visible, "the user's own needs no copy")
    }

    function test_aPackageGoesInAsItIsAndItsVariantsArePickedHere() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        verify(importExample(page))
        verify(!find(page, "importPanel").visible, "a package asks nothing")
        compare(find(page, "signalNote").text,
                "Example: the simulated car 1.0.0 added: pick a variant below")
        compare(page.picksPart.variantRows.map(r => page.picksPart.rowTitle(r)),
                ["Example: the simulated car 1.0.0: base", "Example: the simulated car 1.0.0: my2019"])
        compare(page.picksPart.variantRows.map(r => page.picksPart.rowReads(r)),
                ["obd2, Boost replaced, 4 more", "obd2, Boost replaced, 5 more"])
        compare(page.picksPart.picks, ["obd2"], "several variants: the pick is the user's")
        verify(!find(rowOf(page, "plugin.example-sim.base"), "rowCaption").visible, "no VIN, no groups")
        compare(find(rowOf(page, "plugin.example-sim.my2019"), "rowUnused").text,
                "Not in use: press a variant to pick it for Vehicle 1.")
        compare(Harness.storedPlugins().length, 1)

        find(page, "vinLookupField").text = "ZZZFAKE11G0000001"   // 2016: before my2019
        compare(page.picksPart.variantRows.map(r => r.variant), ["base", "my2019"])
        compare(page.picksPart.variantRows.map(r => r.caption), ["For this car:", ""], "a match lifts the plugin whole")
        verify(!find(rowOf(page, "plugin.example-sim.my2019"), "rowCaption").visible)
        find(page, "vinLookupField").text = "ZZZFAKE11M0000001"   // 2021
        compare(page.picksPart.variantRows.map(r => r.caption), ["For this car:", ""])
        find(page, "vinLookupField").text = ""
        verify(!rowData(page, "plugin.example-sim.base").forCar, "no VIN, no match")

        const field = find(page, "uriField")
        field.text = "mock://demo"
        pressRow(page, "plugin.example-sim.my2019")
        compare(page.picksPart.picks, ["obd2", "plugin.example-sim.my2019"])
        compare(field.text, "mock://demo?profile=" + page.picksPart.together.profile, "read at once under Default")
        compare(page.picksPart.variantRows.map(r => r.variant), ["base", "my2019"])
        compare(page.picksPart.variantRows.map(r => r.caption), ["For this car:", ""], "a pick lifts its plugin")
        verify(find(rowOf(page, "plugin.example-sim.my2019"), "rowPickMark").visible, "with its mark")
        verify(!rowData(page, "plugin.example-sim.base").picked, "the other variant beside it")
        const set = page.picksPart.together.profile
        const choice = find(page, "profile_" + set)
        compare(choice.text, "Vehicle 1")
        verify(choice.checked)
        compare(find(page, "profileHint").text,
                "obd2's standard signals and those of the plugin picked for Vehicle 1, read together")
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 5000, "a session decodes with the variant")
        compare(find(page, "errorLabel").text, "")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000)

        verify(importExample(page, "1.1.0"))
        compare(find(page, "signalNote").text, "Example: the simulated car 1.1.0 replaces 1.0.0")
        compare(Harness.storedPlugins().length, 1)
        compare(page.picksPart.picks, ["obd2", "plugin.example-sim.my2019"], "the pick is the new version's")
        verify(importExample(page, "1.1.0"))
        compare(find(page, "signalNote").text, "Example: the simulated car 1.1.0 is here already")

        page.rowActionsPart.openRow = "plugin.example-sim.base"
        const row = rowOf(page, "plugin.example-sim.base")
        compare(find(row, "rowRemove").text, "Remove the plugin")
        find(row, "rowRemove").clicked()
        compare(page.confirming, "")
        verify(find(page, "signalsNone").visible)
        compare(Harness.storedPlugins(), [])
        compare(page.picksPart.picks, ["obd2"], "a removed plugin's variant is no pick")
        compare(field.text, "mock://demo", "the field reads Default again")
        tryVerify(() => findChild(page, "profile_" + set) === null, 1000,
                  "a set no vehicle reads isn't offered")
    }

    function test_aPluginWithAVariantOfThisCarsListsWhole() {
        const page = createPage()
        page.open("signals")
        verify(importExample(page))   // with no vehicle: nobody's import
        press(page, "vehicleNew")
        verify(importFile(page, "extras.json", "Extras"))
        const extras = "plugin.extras.base"
        const base = "plugin.example-sim.base"
        const my2019 = "plugin.example-sim.my2019"
        pressRow(page, extras)   // the import's pick, undone: still this vehicle's import
        compare(page.picksPart.picks, ["obd2"])
        compare(page.picksPart.variantRows.map(r => r.profile), [extras, base, my2019])
        compare(page.picksPart.variantRows.map(r => r.caption), ["For this car:", "Other plugins:", ""])
        compare(find(rowOf(page, base), "rowCaption").text, "Other plugins:")

        pressRow(page, my2019)
        compare(page.picksPart.picks, ["obd2", my2019])
        compare(page.picksPart.variantRows.map(r => r.caption), ["For this car:", "", ""], "the pick lifts its plugin")
        verify(rowData(page, base).forCar, "the variant beside the picked one")
        verify(!rowData(page, base).picked)
        verify(find(rowOf(page, my2019), "rowPickMark").visible)
        const order = page.picksPart.variantRows.map(r => r.profile)
        compare(order.indexOf(my2019), order.indexOf(base) + 1, "the plugin's variants in their order")
        pressRow(page, my2019)
        pressRow(page, base)
        compare(page.picksPart.variantRows.map(r => r.profile), order, "another variant picked moves nothing")
        pressRow(page, base)
        compare(page.picksPart.picks, ["obd2"])
        compare(page.picksPart.variantRows.map(r => r.caption), ["For this car:", "Other plugins:", ""],
                "the picks undone, the plugin is back with the others")

        find(page, "vinLookupField").text = "ZZZFAKE11G0000001"   // 2016: base's, before my2019
        compare(page.picksPart.variantRows.map(r => r.caption), ["For this car:", "", ""], "a VIN's match lifts it too")
        verify(rowData(page, my2019).forCar, "the variant the VIN doesn't cover, beside the one it does")
    }

    function test_aPickKeepsTheFocusOnItsRow() {
        const page = createPage()
        page.open("signals")
        verify(importExample(page))
        verify(importFile(page, "zed.json", "Zed"))   // with no vehicle: nobody's, after the example
        press(page, "vehicleNew")
        const my2019 = "plugin.example-sim.my2019"
        const zed = "plugin.zed.base"
        compare(page.picksPart.variantRows.map(r => r.profile), ["plugin.example-sim.base", my2019, zed])

        const button = find(rowOf(page, my2019), "rowPick")
        button.forceActiveFocus()
        verify(button.activeFocus)
        button.clicked()
        compare(page.picksPart.picks, ["obd2", my2019])
        verify(find(rowOf(page, my2019), "rowPick") === button, "the same button after the pick")
        verify(button.checked)
        verify(button.activeFocus, "the pick keeps the focus")
        button.clicked()
        compare(page.picksPart.picks, ["obd2"], "pressed again, undone")
        verify(find(rowOf(page, my2019), "rowPick") === button && button.activeFocus, "and once undone")

        const last = find(rowOf(page, zed), "rowPick")
        last.forceActiveFocus()
        last.clicked()
        compare(page.picksPart.variantRows.map(r => r.profile), [zed, "plugin.example-sim.base", my2019])
        const moved = find(rowOf(page, zed), "rowPick")
        verify(moved !== last, "the row is in another place")
        verify(moved.activeFocus, "the focus is on the variant pressed")
        verify(moved.checked)
        moved.clicked()
        compare(page.picksPart.variantRows.map(r => r.profile), ["plugin.example-sim.base", my2019, zed])
        verify(find(rowOf(page, zed), "rowPick").activeFocus, "and back with it")
    }

    function test_aSessionsVinMatchesStayWithItsVehicle() {
        let page = createPage()
        press(page, "vehicleNew")
        const car = page.pickedVehicle.id
        page.open("signals")
        verify(importExample(page))
        const base = "plugin.example-sim.base"
        find(page, "uriField").text = "mock://demo"
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 5000, "connected")
        Bridge.identifyForTesting("ZZZFAKE11G0000001")   // a 2016: base alone
        tryVerify(() => rowData(page, base).forCar, 1000, "marked while it runs")
        compare(page.pickedVehicle.vinMatches, [], "the VIN is no vehicle's: nothing kept")

        const salt = page.vehicles.salt !== "" ? page.vehicles.salt : Bridge.newSalt()
        const doc = VehicleBook.copy(page.vehicles)
        doc.salt = salt
        page.saveVehicles(VehicleBook.change(doc, v => v.vinKey = Bridge.vinKey(salt)))
        Bridge.identifyForTesting("ZZZFAKE11G0000001")
        compare(page.pickedVehicle.vinMatches, [base])
        verify(!VehicleBook.serialize(page.vehicles).includes("ZZZFAKE"), "never the VIN")

        Bridge.identifyForTesting("ZZZFAKE11M0000001")   // 2021: both variants
        compare(page.pickedVehicle.vinMatches, [base], "not another car's")

        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000)
        compare(Bridge.pluginMatches(""), [], "the VIN went with the session")
        verify(rowData(page, base).forCar, "the vehicle's matches stay")

        page.destroy()
        wait(10)
        page = createPage()
        page.open("signals")
        compare(page.pickedVehicle.id, car)
        verify(rowData(page, base).forCar)

        find(page, "vinLookupField").text = "1FAFAKE13Y0000001"   // another manufacturer
        verify(!rowData(page, base).forCar, "the typed VIN's: none")
        find(page, "vinLookupField").text = ""
        verify(rowData(page, base).forCar)

        press(page, "vehicleNew")
        verify(!rowData(page, base).forCar, "not this one's")
        page.ownPart.pickVehicle(car)
        verify(rowData(page, base).forCar)

        pressRow(page, base)
        verify(importExample(page, "1.1.0"))
        compare(page.pickedVehicle.vinMatches, [])
        compare(page.picksPart.picks, ["obd2", base], "the pick kept")
        pressRow(page, base)
        verify(!rowData(page, base).forCar, "no match left, and no pick")

        press(page, "vehicleNew")
        find(page, "uriField").text = "mock://demo"
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 5000, "connected again")
        Bridge.identifyForTesting("ZZZFAKE11M0000001")
        tryVerify(() => rowData(page, base).forCar, 1000, "marked")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000)
        tryVerify(() => !rowData(page, base).forCar, 1000, "gone with the VIN")
        compare(page.pickedVehicle.vinMatches, [], "nothing kept on this one")
    }

    function test_aSessionsVinMarksItsVariantsPickedOnceItEnds() {
        const page = createPage()
        press(page, "vehicleNew")
        page.open("signals")
        verify(importExample(page))
        verify(importFile(page, "extras.json", "Extras"))
        pressRow(page, "plugin.extras.base")   // the import's pick, undone
        const doc = VehicleBook.copy(page.vehicles)
        doc.salt = Bridge.newSalt()
        find(page, "uriField").text = "mock://demo"
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 5000, "connected")
        Bridge.identifyForTesting("ZZZFAKE11M0000001")   // a 2021 the example covers
        page.saveVehicles(VehicleBook.change(doc, v => v.vinKey = Bridge.vinKey(doc.salt)))
        Bridge.identifyForTesting("ZZZFAKE11M0000001")
        tryVerify(() => rowData(page, "plugin.example-sim.my2019").forCar, 1000, "marked")
        compare(page.picksPart.variantRows.map(r => r.caption), ["For this car:", "", ""],
                "the plugin imported for this vehicle and the VIN's two")
        verify(!find(rowOf(page, "plugin.example-sim.base"), "rowPick").enabled)
        verify(!find(page, "signalImport").enabled)
        verify(!find(page, "formSave").enabled)
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.disconnecting, 5000)
        compare(page.pickedVehicle.vinMatches,
                ["plugin.example-sim.base", "plugin.example-sim.my2019"], "kept on the vehicle")
        verify(rowData(page, "plugin.example-sim.base").forCar, "the session's matches stay")
        pressRow(page, "plugin.example-sim.base")
        compare(page.picksPart.picks, ["obd2", "plugin.example-sim.base"])
        compare(find(page, "uriField").text, "mock://demo?profile=" + page.picksPart.together.profile)
        pressRow(page, "plugin.example-sim.base")
        compare(page.picksPart.picks, ["obd2"], "pressed again, undone")
        compare(find(page, "uriField").text, "mock://demo")

        press(page, "vehicleNew")
        verify(!rowData(page, "plugin.example-sim.base").forCar)
    }
}
