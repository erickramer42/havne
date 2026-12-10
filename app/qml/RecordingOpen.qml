
import QtQuick
import App

pragma ComponentBehavior: Bound

Item {
    id: part
    required property RecordingsPage host
    visible: false

    function fileNameOf(url) {
        const text = decodeURIComponent(url.toString())
        return text.substring(text.lastIndexOf("/") + 1)
    }

    function chooseImportFile(url, name) {
        part.host.importFile = url
        part.host.importFileName = name || part.fileNameOf(url)
        part.host.importKind = Bridge.recordingImport.guessKind(url)
        part.host.importMap = ""
        part.host.importAsksInterface = false
        part.host.importInterface.text = ""
        part.host.importLabel.text = ""
        part.host.importNote = ""
        part.host.importFailed = false
        part.host.importOpen = true
        part.host.savedMaps = Bridge.recordingImport.savedMaps()
        part.guessImportFile()
    }

    function guessImportFile() {
        part.host.guessPreview.clear()
        if (part.host.importKind !== RecordingImport.Csv || part.host.importMap.toString() !== "")
            return
        part.host.importGuessing = Bridge.recordingImport.guess(part.host.importFile, "")
        if (!part.host.importGuessing) {
            part.host.importFailed = true
            part.host.importNote = qsTr("The file couldn't be read. Column map... picks a map instead.")
        }
    }

    function chooseImportMap(url, name) {
        part.host.importMap = url
        part.host.importMapFileName = name || part.fileNameOf(url)
        part.host.importNote = ""
        part.host.importFailed = false
        part.host.guessPreview.clear()
    }

    function importPickFailed(words) {
        part.host.importNote = words
        part.host.importFailed = true
    }

    function useTheGuess() {
        part.host.importMap = ""
        part.host.importNote = ""
        part.host.importFailed = false
        part.guessImportFile()
    }

    function startImport() {
        part.host.importNote = ""
        part.host.importFailed = false
        const started = part.host.importUsesGuess
            ? Bridge.recordingImport.startWithMap(part.host.importFile, part.host.guessPreview.mapText())
            : Bridge.recordingImport.start(part.host.importFile, part.host.importKind, part.host.importMap,
                                           part.host.importKind === RecordingImport.Candump
                                           ? part.host.importInterface.text : "")
        if (!started) {
            part.host.importFailed = true
            part.host.importNote = qsTr("Not imported: the import couldn't start")
        }
    }

    function importedWords(result) {
        if (part.host.importKind === RecordingImport.Candump)
            return qsTr("Imported %1 frames over %2 s")
                       .arg(result.frames).arg((result.durationUs / 1e6).toFixed(1))
        const words = result.columnsIgnored > 0
                      ? qsTr("Imported %1 values; columns ignored: %2")
                            .arg(result.values).arg(result.columnsIgnored)
                      : qsTr("Imported %1 values").arg(result.values)
        if (!(result.rowsNoTime > 0))
            return words
        const left = result.rowsNoTime === 1
                     ? qsTr("1 row with no time left out")
                     : qsTr("%1 rows with no time left out").arg(result.rowsNoTime)
        return words + (result.columnsIgnored > 0 ? "; " : ", ") + left
    }

    function checkBaseline() {
        if (part.host.baselineFolder === "") {
            part.host.baselineRow = null
            return
        }
        const row = Bridge.recordingRow(part.host.baselineFolder)
        part.host.baselineRow = row.folder !== undefined ? row : null
    }
    function useAsBaseline() {
        part.host.vehiclesEdited(VehicleBook.setBaseline(part.host.vehicles, part.host.recording.folder))
    }
    function clearBaseline() {
        part.host.vehiclesEdited(VehicleBook.clearBaseline(part.host.vehicles))
    }
    function compareWithBaseline() {
        part.checkBaseline()
        if (part.host.baselineRow === null)
            return
        part.host.alignChoice.currentIndex = part.host.alignChoice.indexOfValue("engine")
        part.host.comparePart.setAlignOn("engine")
        part.host.comparePart.compareWith(part.host.baselineRow)
    }

    function open(row) {
        part.checkBaseline()
        part.host.importNote = ""
        part.host.importFailed = false
        part.host.openedTitle = row.title
        part.host.openedUri = row.uri !== undefined ? row.uri : ""
        part.host.recording.open(row.folder)
    }

    function openFolder(folder) {
        if (part.host.viewing)
            part.backToList()
        else
            part.host.refreshPart.refresh()
        const row = Bridge.recordingRow(folder)
        if (row.folder !== undefined)
            part.open(row)
    }

    function backToList() {
        part.host.importNote = ""
        part.host.reportPart.closeExport()
        part.host.stretchesOpen = false
        part.host.recording.close()
        part.host.viewFrames.clear()
        part.host.detailView = "values"
        part.host.decodeReopen = false
        part.host.comparePart.stopComparing()
        part.host.alignChoice.currentIndex = 0
        part.host.alignOn = "start"
        part.host.alignLabel = ""
        part.host.alignSignal = ""
        part.host.alignSignalName = ""
        part.host.alignLevel = NaN
        part.host.alignHysteresis = 0
        part.host.openedTitle = ""
        part.host.openedUri = ""
        part.host.signalFilter.clear()
        part.host.refreshPart.refresh()
    }

    function stretchUri() {
        const from = Math.max(0, Math.floor(part.host.viewT0))
        const to = Math.min(part.host.cursorsPart.durationMs(), Math.ceil(part.host.viewT1))
        if (from <= 0 && to >= part.host.cursorsPart.durationMs())
            return part.host.openedUri
        return part.host.openedUri + (part.host.openedUri.indexOf("?") >= 0 ? "&" : "?")
               + "from=" + part.host.textsPart.secondsText(from) + "&to=" + part.host.textsPart.secondsText(to)
    }
}
