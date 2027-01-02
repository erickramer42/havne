
import QtQuick
import QtTest
import App
import AppTest

RecordingsKit {
    id: testCase
    name: "Recordings"

    SignalSpy {
        id: replaySpy
        signalName: "replayRequested"
    }

    function test_theComparesButtonOpensItsControlsAboveTheChart() {
        const page = createPage()
        page.recordings = [twiceRow, earlyRow]
        openRow(page, twiceRow)
        const choice = find(page, "compareChoice")
        const chart = find(page, "chartFrame")
        verify(!choice.visible, "the controls wait for the button")
        find(page, "compareButton").clicked()
        verify(page.compareOpen)
        verify(waitForPolish(page.Window.window), "laid out")
        verify(choice.visible, "open")
        verify(choice.mapToItem(page, 0, 0).y < chart.mapToItem(page, 0, 0).y, "above the chart")
        find(page, "compareButton").clicked()
        verify(!page.compareOpen && !choice.visible, "closed again")
        page.comparePart.compareWith(earlyRow)
        verify(page.compareOpen, "a started compare opens them")
        tryVerify(() => page.compareAligned, 10000, "the compared recording opens")
        verify(waitForPolish(page.Window.window), "laid out")
        verify(find(page, "compareStatus").visible, "with the status")
        find(page, "stopCompare").clicked()
        verify(!page.compareOpen, "Stop closes them")
        verify(!find(page, "compareStatus").visible)
    }

    function test_aRecordingThatEndsJoinsTheList() {
        const page = createPage()
        const list = find(page, "recordingList")
        const before = list.count
        Bridge.recording = true
        Bridge.connectSessionAsync("mock://recordings-page")
        tryVerify(() => Bridge.connected, 10000, "the mock connects")
        tryVerify(() => Bridge.frameCount > 0, 10000, "a frame is recorded")
        Bridge.disconnectSession()
        tryVerify(() => list.count === Math.min(before + 1, page.recordingsListed), 10000,
                  "the recording that ended is listed")
        const at = page.recordings.findIndex(r => r.source === "mock://recordings-page")
        verify(at >= 0, "the recording that ended is in the list")
        tryVerify(() => list.itemAtIndex(at) !== null, 2000, "the row has a delegate")
        compare(find(list.itemAtIndex(at), "recordingDetail").text, "mock://recordings-page",
                "a mock address replays as mock: the address alone")
        verify(page.recordings[at].folder !== "", "a row knows its folder")
    }

    function test_importMakesARecordingOfALoggersFile() {
        const page = createPage()
        verify(find(page, "importButton").visible)
        const panel = find(page, "importPanel")
        const note = find(page, "importNote")
        verify(!panel.visible, "closed until a file is picked")

        const csv = Harness.writeScratchFile("import-log.csv",
                                             "time,rpm,note\n0,800,a\n0.5,900,b\n")
        const map = Harness.writeScratchFile("import-map.json",
            '{"havne_column_map": 1, "time": {"column": "time", "unit": "s"}, '
            + '"signals": [{"column": "rpm", "name": "RPM", "unit": "rpm"}]}')
        page.openPart.chooseImportFile(csv)
        verify(panel.visible)
        compare(find(page, "importFileName").text, "Import import-log.csv")
        verify(find(page, "importKind_csv").selected, "guessed from its first line")
        compare(find(page, "importMapName").text, "Guessed from the header")
        verify(!find(page, "importInterface").visible)
        tryVerify(() => !Bridge.recordingImport.busy, 10000, "the guess ends")
        verify(!find(page, "importStart").enabled, "a time with fractions has no unit yet")
        page.openPart.chooseImportMap(map)
        verify(!find(page, "guessPreview").visible, "a map file skips the guess")
        compare(find(page, "importMapName").text, "import-map.json")
        verify(find(page, "importStart").enabled)
        runImport(page)
        compare(note.text, "Imported 2 values; columns ignored: 1")
        verify(note.visible)
        verify(Qt.colorEqual(note.color, Theme.success))
        verify(!panel.visible, "done with the file")
        verify(page.viewing, "the import opens its recording")
        verify(note.visible, "its words stay above the viewer")
        page.openPart.backToList()
        verify(!note.visible)
        verify(page.recordings.some(r => r.title.endsWith(" · CSV import")),
               "it joins the list")

        const log = Harness.writeScratchFile("import-two.log",
            "(1.000000) can0 7E8#01\n(1.100000) can1 123#02\n(1.600000) can1 123#03\n")
        page.openPart.chooseImportFile(log)
        verify(!note.visible, "a new file, no old words")
        verify(find(page, "importKind_candump").selected, "guessed from its first line")
        verify(!find(page, "importMapName").visible, "a candump log has no column map")
        verify(!find(page, "importInterface").visible, "until core asks for it")
        verify(find(page, "importStart").enabled)
        runImport(page)
        compare(note.text, "the log has several interfaces: name one of can0 and can1")
        verify(Qt.colorEqual(note.color, Theme.danger))
        verify(panel.visible, "the file kept")
        verify(find(page, "importInterface").visible)
        find(page, "importInterface").text = "can1"
        runImport(page)
        compare(note.text, "Imported 2 frames over 0.5 s")
        verify(!panel.visible)
        page.openPart.backToList()
        verify(page.recordings.some(r => r.title.endsWith(" · candump import")))

        page.openPart.chooseImportFile(log)
        find(page, "importCancel").clicked()
        verify(!panel.visible, "with nothing under way Cancel closes the panel")
    }

    function test_aLoggersLogOfMinutesImportsOpensPlotsAndExportsItsValues() {
        const facts = Harness.loggerLogFacts()
        const page = createPage()
        page.openPart.chooseImportFile(Harness.writeLoggerLog("bench-log.csv"))
        const preview = guessed(page)
        verify(preview.visible)
        verify(preview.included >= facts.names.length, "a column each: " + preview.included)
        verify(find(page, "importStart").enabled, "its time's unit is in the header")
        runImport(page)
        const note = find(page, "importNote")
        verify(note.text.indexOf("Imported " + facts.count + " values") === 0, note.text)
        verify(Qt.colorEqual(note.color, Theme.success))
        tryVerify(() => page.viewing && find(page, "signalRows").visible, 20000, "the import opens its recording")
        verify(waitForPolish(page.Window.window), "the viewer laid out")

        const plots = ["Engine speed", "Vehicle speed", "Boost", "Coolant temp", "Battery"]
        const picks = {}
        for (const name of plots) {
            const shown = page.shownSignals.find(s => s.name === name)
            verify(shown !== undefined, "no signal " + name)
            picks[shown.index] = true
        }
        page.plotted = picks
        tryVerify(() => page.plottedNames.length === plots.length, 5000, "the signals are plotted")
        const chart = find(page, "chart")
        tryVerify(() => chart.drawn && chart.drawn.panes.length >= 1, 10000, "the chart is drawn")

        const panel = openExport(page)
        panel.longLayout = true
        const marker = Harness.writeScratchFile("bench-export-marker", "").toString()
        const url = marker.substring(0, marker.lastIndexOf("/")) + "/bench-export.csv"
        verify(panel.exportTo(url))
        const exported = find(panel, "exportNote")
        tryVerify(() => exported.text.indexOf("Saved: ") === 0, 30000, exported.text)
        const got = {}
        const lines = Harness.readScratchFile(url).split("\n").filter(l => l.charAt(0) !== "#")
        compare(lines[0].trim(), "time_s,signal,unit,value")
        for (const line of lines.slice(1)) {
            const c = line.trim().split(",")
            if (c.length === 4)
                (got[c[1]] = got[c[1]] || []).push(c[3])
        }
        let wrong = ""
        for (let s = 0; s < facts.names.length && wrong === ""; ++s) {
            const want = facts.text[s] ? [] : facts.values[facts.names[s]]
            const have = got[facts.names[s]] || []
            if (have.length !== want.length)
                wrong = facts.names[s] + ": " + have.length + " values, not " + want.length
            for (let i = 0; i < want.length && wrong === ""; ++i) {
                if (Math.abs(Number(have[i]) - Number(want[i])) > 1e-6)
                    wrong = facts.names[s] + " value " + i + ": " + have[i] + " for " + want[i]
            }
        }
        compare(wrong, "", "the export gives the values back")
    }

    function runImport(page) {
        find(page, "importStart").clicked()
        tryVerify(() => !Bridge.recordingImport.busy && page.importNote !== "", 10000, "the import ends")
    }

    function guessRow(preview, i) {
        return find(preview, "guessRow_" + i)
    }

    function test_aCsvIsImportedThroughItsGuessedMapWithEdits() {
        const page = createPage()
        const csv = Harness.writeScratchFile("guess-log.csv",
            "Time (ms),RPM [rpm],Note,Load [%]\n0,800,a,12\n500,900,b,30\n1000,950,c,55\n")
        page.openPart.chooseImportFile(csv)
        const preview = guessed(page)
        verify(preview.visible)
        compare(find(page, "importMapName").text, "Guessed from the header")
        compare(preview.columns.length, 3, "the header columns but the time's")
        const rpm = guessRow(preview, 0)
        compare(find(rpm, "name").text, "RPM")
        compare(find(rpm, "unit").text, "rpm")
        compare(find(guessRow(preview, 1), "kind").text, "text")
        verify(find(page, "importStart").enabled, "its unit is known")

        find(rpm, "name").text = "Engine speed"
        const note = find(guessRow(preview, 1), "include")
        note.toggle()
        note.toggled()
        compare(preview.included, 2)
        find(guessRow(preview, 2), "kind").clicked()
        compare(find(guessRow(preview, 2), "kind").text, "text")
        const map = JSON.parse(preview.mapText())
        compare(map.signals.length, 2)
        compare(map.signals[0].name, "Engine speed")
        compare(map.signals[1].column, "Load [%]")
        compare(map.signals[1].kind, "text")

        runImport(page)
        compare(find(page, "importNote").text, "Imported 6 values; columns ignored: 1")
        verify(!find(page, "importPanel").visible, "done with the file")
    }

    function test_saveWaitsForATimeImportCanRead() {
        const page = createPage()
        page.openPart.chooseImportFile(Harness.writeScratchFile("guess-save-unit.csv",
            "time,rpm\n0,800\n1,900\n2,950\n"))
        let preview = guessed(page)
        verify(preview.ready)
        verify(find(preview, "saveMapButton").enabled, "ms, as the guess read it")
        page.openPart.chooseImportFile(Harness.writeScratchFile("guess-save-zone.csv",
            "time,rpm\n2026-11-05T22:03:22,800\n2026-11-05T22:03:23,900\n"))
        preview = guessed(page)
        verify(!preview.ready)
        verify(preview.included > 0)
        verify(!find(preview, "saveMapButton").enabled, "no zone to read it by")
    }

    function test_anImportThatCouldntStartSaysSo() {
        const page = createPage()
        const note = find(page, "importNote")
        Harness.failImportThreads(Bridge.recordingImport, true)
        try {
            page.openPart.chooseImportFile(Harness.writeScratchFile("nostart.csv",
                "time (s),rpm\n0,800\n1,900\n"))
            verify(page.importFailed)
            verify(!Bridge.recordingImport.busy)
            verify(note.visible)
            verify(note.text.indexOf("The file couldn't be read") === 0, note.text)
            verify(Qt.colorEqual(note.color, Theme.danger))

            page.openPart.chooseImportFile(Harness.writeScratchFile("nostart.log",
                "(1.000000) can0 7E8#01\n"))
            verify(!note.visible, "a new file, no old words")
            verify(find(page, "importStart").enabled)
            find(page, "importStart").clicked()
            compare(note.text, "Not imported: the import couldn't start")
            verify(Qt.colorEqual(note.color, Theme.danger))
            verify(find(page, "importPanel").visible, "the panel stays")
        } finally {
            Harness.failImportThreads(Bridge.recordingImport, false)
        }
        find(page, "importStart").clicked()
        tryVerify(() => !Bridge.recordingImport.busy && page.importNote !== "", 10000,
                  "the importer is still usable")
        verify(!page.importFailed)
    }

    function test_cancelStopsAnImportUnderWay() {
        const page = createPage()
        const panel = find(page, "importPanel")
        const note = find(page, "importNote")
        const cancel = find(page, "importCancel")
        const busy = find(page, "importBusy")
        page.refreshPart.refresh()
        const before = page.recordings.length
        Harness.holdImports(Bridge.recordingImport, 15000)
        try {
            page.openPart.chooseImportFile(Harness.writeScratchFile("cancel-one.log",
                "(1.000000) can0 7E8#01\n"))
            verify(cancel.enabled)
            find(page, "importStart").clicked()
            verify(Bridge.recordingImport.busy)
            verify(cancel.enabled, "an import under way can be stopped")
            compare(busy.text, "Importing...")
            cancel.clicked()
            verify(page.importStopping)
            verify(!cancel.enabled, "asked once")
            compare(busy.text, "Stopping...")
            verify(panel.visible, "the panel stays while it stops")
            tryVerify(() => !Bridge.recordingImport.busy && page.importNote !== "", 10000,
                      "the canceled import ends")
            compare(note.text, "Import canceled: nothing was imported")
            verify(note.visible)
            verify(Qt.colorEqual(note.color, Theme.textDim), "neither made nor failed")
            verify(!page.importFailed)
            verify(!page.importStopping)
            verify(panel.visible, "its choices are kept for another try")
            verify(!page.importAsksInterface, "a canceled log isn't asked for its interface")
            verify(cancel.enabled)
            verify(find(page, "importStart").enabled)
        } finally {
            Harness.holdImports(Bridge.recordingImport, 0)
            Bridge.recordingImport.cancel()
            tryVerify(() => !Bridge.recordingImport.busy, 20000, "the held import ends")
        }
        page.refreshPart.refresh()
        compare(page.recordings.length, before, "nothing was imported")

        find(page, "importStart").clicked()
        tryVerify(() => !Bridge.recordingImport.busy && page.importNote !== "", 10000,
                  "the next import ends")
        compare(note.text, "Imported 1 frames over 0.0 s")
        verify(Qt.colorEqual(note.color, Theme.success))
        verify(!panel.visible)
        page.openPart.backToList()   // the import opened its recording
        compare(page.recordings.length, before + 1)
    }

    function test_aGuessedMapIsSavedAndOfferedNextTime() {
        const page = createPage()
        page.openPart.chooseImportFile(Harness.writeScratchFile("guess-save.csv",
            "time (s),rpm\n0,800\n1,900\n2,950\n"))
        const preview = guessed(page)
        const stamp = String(Date.now())
        const safe = "my-map-" + stamp
        find(preview, "saveMapName").text = "my map " + stamp
        find(preview, "saveMapButton").clicked()
        compare(find(preview, "saveMapNote").text, "Saved as " + safe)
        verify(!preview.saveFailed)
        verify(page.savedMaps.some(m => m.name === safe), "listed")
        find(preview, "saveMapButton").clicked()
        verify(preview.saveFailed, "never over another")
        compare(find(preview, "saveMapNote").text, "a map named " + safe + " is saved already")
        find(preview, "saveMapName").text = ""
        find(preview, "saveMapButton").clicked()
        compare(find(preview, "saveMapNote").text, "give the map a name")
        find(preview, "saveMapName").text = "left over"

        page.openPart.chooseImportFile(Harness.writeScratchFile("guess-next.csv",
            "time (s),rpm\n0,800\n1,900\n"))
        verify(page.importGuessing, "reading the second file")
        compare(find(preview, "saveMapNote").text, "", "the last file's note is gone while reading")
        verify(!find(preview, "saveMapNote").visible)
        const second = guessed(page)
        compare(second, preview, "one preview serves each file")
        compare(find(second, "saveMapNote").text, "", "the last file's note is gone")
        verify(!find(second, "saveMapNote").visible)
        compare(find(second, "saveMapName").text, "")
        compare(second.columns.length, 1, "the second file's columns")
        verify(find(page, "savedMaps").visible)
        const at = page.savedMaps.findIndex(m => m.name === safe)
        page.openPart.chooseImportMap(page.savedMaps[at].url)
        compare(find(page, "importMapName").text, safe + ".json")
        verify(!preview.visible)
        verify(find(page, "importStart").enabled)
        find(page, "useTheGuess").clicked()
        guessed(page)
        verify(preview.visible)
        compare(find(page, "importMapName").text, "Guessed from the header")
    }

    function test_replayHandsItsUriOn() {
        const page = createPage()
        page.recordings = [findingsRow]
        replaySpy.target = page
        replaySpy.clear()
        mouseClick(find(listRow(page, 0), "replayButton"))
        compare(replaySpy.count, 1)
        compare(replaySpy.signalArguments[0][0], findingsRow.uri)
        verify(!page.viewing, "Replay doesn't open the viewer")
    }

    function test_replayViewHandsOnTheStretchInView() {
        const page = openFindings()
        replaySpy.target = page
        replaySpy.clear()
        const button = find(page, "replayView")
        verify(button.visible)
        button.clicked()
        compare(replaySpy.signalArguments[0][0], findingsRow.uri, "all in view")
        page.cursorsPart.setView(2500, 7250)
        button.clicked()
        compare(replaySpy.signalArguments[1][0], findingsRow.uri + "&from=2.5&to=7.25")
        page.cursorsPart.setView(0, 4000)
        button.clicked()
        compare(replaySpy.signalArguments[2][0], findingsRow.uri + "&from=0&to=4")
        compare(replaySpy.count, 3)
        compare(button.text, "Replay", "one tap replays the part in view")
        compare(button.Accessible.name, "Replay the part in view as a session")

        Bridge.connectSessionAsync("mock://replay-view")
        tryVerify(() => Bridge.connected, 10000, "the mock connects")
        verify(!button.enabled, "off while connected")
        compare(button.text, "Disconnect to replay", "and it says why")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.connected && !Bridge.disconnecting, 5000)
        verify(button.enabled, "on again")
    }
}
