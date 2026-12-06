
import QtQuick
import QtTest
import App
import AppTest

TestCase {
    id: testCase
    name: "DocumentPicker"
    when: windowShown

    readonly property int ok: -1
    readonly property int canceled: 0
    readonly property string providerUri:
        "content://com.android.externalstorage.documents/document/primary%3ADownload%2Fname%20(1).json"

    Component { id: plainComponent; DocumentOpenDialog {} }
    Component { id: pickerComponent; DocumentOpenDialog { usePicker: true } }
    Component {
        id: saveComponent
        DocumentSaveDialog {
            usePicker: true
            defaultSuffix: "json"
            nameFilters: ["JSON (*.json)", "All files (*)"]
        }
    }
    Component { id: plainSaveComponent; DocumentSaveDialog { nameFilters: ["Text (*.txt)", "JSON (*.json)"] } }
    readonly property string pageName: "file:///C:/Docs/dashboard-phone.json"
    readonly property string downloadsUri:
        "content://com.android.providers.downloads.documents/document/89"
    SignalSpy { id: pickedSpy; target: DocumentPicker; signalName: "picked" }

    function init() {
        DocumentPicker.setPickerForTesting(true)
        pickedSpy.clear()
    }
    function cleanup() {
        DocumentPicker.setPickerForTesting(false)
        DocumentPicker.setPlatformTypesForTesting({})
    }

    function spied() {
        const d = createTemporaryObject(pickerComponent, testCase)
        verify(d)
        const s = { d: d, accepted: 0, rejected: 0, failed: [] }
        d.accepted.connect(() => s.accepted++)
        d.rejected.connect(() => s.rejected++)
        d.failed.connect(words => s.failed.push(words))
        return s
    }

    function test_theDesktopUsesQtsDialogs() {
        verify(!DocumentPicker.available, "the system's picker is Android's")
        const d = createTemporaryObject(plainComponent, testCase)
        verify(d)
        verify(!d.usePicker, "a desktop dialog opens Qt's FileDialog")
        let accepted = 0
        let rejected = 0
        d.accepted.connect(() => accepted++)
        d.rejected.connect(() => rejected++)
        const url = Harness.writeScratchFile("qt-dialog (1).json", "{}")
        d.fileDialog.selectedFile = url
        d.fileDialog.accepted()
        compare(accepted, 1)
        compare(d.selectedFile, url, "the dialog's pick")
        compare(d.selectedName, "qt-dialog (1).json")
        d.fileDialog.rejected()
        compare(rejected, 1)
        compare(accepted, 1, "a cancel accepts nothing")
        const save = createTemporaryObject(plainSaveComponent, testCase)
        verify(save)
        verify(!save.usePicker)
        let saved = 0
        save.accepted.connect(() => saved++)
        const target = Harness.writeScratchFile("qt-save.json", "{}")
        save.fileDialog.selectedFile = target
        save.fileDialog.accepted()
        compare(saved, 1)
        compare(save.selectedFile, target)
        compare(save.selectedName, "qt-save.json")
        compare(save.selectedNameFilter.index, save.fileDialog.selectedNameFilter.index)
    }

    function test_aPickReachesTheDialogWithItsUrlAsItCame() {
        const s = spied()
        s.d.open()
        verify(s.d.request > 0, "a pick under way")
        DocumentPicker.deliver(s.d.request, ok, providerUri, "name (1).json")
        compare(s.accepted, 1)
        compare(s.d.selectedFile, Qt.url(providerUri), "the URI as it came")
        compare(s.d.selectedName, "name (1).json", "the picker's name for it")
        compare(s.d.request, 0, "answered")
        s.d.open()
        DocumentPicker.deliver(s.d.request, ok,
                               "content://com.android.providers.downloads.documents/document/msf%3A1000000034",
                               "report.csv")
        compare(s.d.selectedName, "report.csv")
        s.d.open()
        DocumentPicker.deliver(s.d.request, ok, providerUri, "")
        compare(s.d.selectedName, "name (1).json", "with no name from the provider, the URL's last part")
    }

    function test_aCancelReadsNothingAndSaysNothing() {
        const s = spied()
        s.d.open()
        DocumentPicker.deliver(s.d.request, ok, providerUri, "name (1).json")
        s.d.open()
        DocumentPicker.deliver(s.d.request, canceled, "", "")
        compare(s.rejected, 1)
        compare(s.accepted, 1, "no second accept")
        compare(s.failed, [])
        compare(s.d.selectedFile, Qt.url(providerUri), "the last pick stays as it was")
        s.d.open()
        DocumentPicker.deliver(s.d.request, ok, "", "")
        compare(s.failed, ["The picker returned no document"])
        compare(s.accepted, 1, "a pick with no document accepts nothing")
    }

    function test_anAnswerIsTheAskingDialogsAlone() {
        const a = spied()
        const b = spied()
        a.d.open()
        DocumentPicker.deliver(a.d.request, ok, providerUri, "a.json")
        compare(a.accepted, 1)
        compare(b.accepted, 0, "the other dialog didn't ask")
        compare(b.d.selectedFile.toString(), "")
    }

    function test_aNewerPickMakesAnOlderAnswerStale() {
        const a = spied()
        const b = spied()
        a.d.open()
        const older = a.d.request
        b.d.open()
        DocumentPicker.deliver(older, ok, providerUri, "late.json")
        compare(a.accepted, 0, "the older pick's answer is dropped")
        compare(pickedSpy.count, 0)
        DocumentPicker.deliver(b.d.request, ok, providerUri, "b.json")
        compare(b.accepted, 1)
        compare(b.d.selectedName, "b.json")
    }

    function test_aDialogGoneWithItsPickOutHoldsNothingUp() {
        const gone = pickerComponent.createObject(testCase)
        verify(gone)
        gone.open()
        const request = gone.request
        gone.destroy()
        wait(0)
        const s = spied()
        s.d.open()
        verify(s.d.request > 0 && s.d.request !== request, "a pick of its own")
        DocumentPicker.deliver(s.d.request, ok, providerUri, "next.json")
        compare(s.accepted, 1)
        compare(s.d.selectedName, "next.json")
        DocumentPicker.deliver(request, ok, providerUri, "late.json")
        compare(pickedSpy.count, 1, "the late answer is dropped")
        compare(s.accepted, 1)
    }

    function saving(props) {
        const d = createTemporaryObject(saveComponent, testCase, props || {})
        verify(d)
        const s = { d: d, accepted: 0, rejected: 0, failed: [] }
        d.accepted.connect(() => s.accepted++)
        d.rejected.connect(() => s.rejected++)
        d.failed.connect(words => s.failed.push(words))
        return s
    }

    function test_aSaveOffersItsNameAndTypeAndAnswersItsDialog() {
        const s = saving({ currentFile: pageName })
        s.d.open()
        verify(s.d.request > 0, "a pick under way")
        compare(DocumentPicker.titleForTesting(), "dashboard-phone.json")
        compare(DocumentPicker.mimeTypeForTesting(), "application/json")
        DocumentPicker.deliver(s.d.request, ok, providerUri, "name (1).json",
                               DocumentPicker.launchedMsForTesting())
        compare(s.accepted, 1)
        compare(s.d.selectedFile, Qt.url(providerUri), "the URI as it came")
        compare(s.d.selectedName, "name (1).json")
        compare(s.d.selectedNameFilter.index, 0, "the one JSON filter")
    }

    function test_aSavesAnswerNotesItsVerdict() {
        const made = "content://test/document/verdict-made"
        const replaced = "content://test/document/verdict-replaced"
        const s = saving()
        s.d.open()
        const launched = DocumentPicker.launchedMsForTesting()
        verify(launched > 0, "the launch is kept")
        DocumentPicker.deliver(s.d.request, ok, made, "a.json", launched + 50)
        compare(DocumentPicker.verdictOfForTesting(made), 1, "made by the pick")
        s.d.open()
        DocumentPicker.deliver(s.d.request, ok, replaced, "b.json",
                               DocumentPicker.launchedMsForTesting() - 3600 * 1000)
        compare(DocumentPicker.verdictOfForTesting(replaced), 2, "chosen to replace")
        s.d.open()
        DocumentPicker.deliver(s.d.request, ok, made, "a.json", -1)
        compare(DocumentPicker.verdictOfForTesting(made), 0, "no time clears it")
        s.d.open()
        DocumentPicker.deliver(s.d.request, ok, made, "a.json", Date.now() + 60000)
        compare(DocumentPicker.verdictOfForTesting(made), 0,
                "a time past the answer says nothing")
        s.d.open()
        DocumentPicker.setLaunchedMsForTesting(DocumentPicker.launchedMsForTesting() - 2500)
        DocumentPicker.deliver(s.d.request, ok, made, "a.json", Date.now())
        compare(DocumentPicker.verdictOfForTesting(made), 1, "made at the answer")
        compare(s.accepted, 5)

        const opened = "content://test/document/verdict-opened"
        const o = spied()
        o.d.open()
        DocumentPicker.deliver(o.d.request, ok, opened, "c.json", Date.now())
        compare(o.accepted, 1)
        compare(DocumentPicker.verdictOfForTesting(opened), 0, "an open notes nothing")
        compare(s.accepted, 5, "the open's answer isn't the save's")
        DocumentPicker.deliver(0, ok, replaced, "", -1)
        compare(DocumentPicker.verdictOfForTesting(replaced), 2, "a stale answer notes nothing")
    }

    function test_aPickThatCantStartSaysWhyToTheDialog() {
        DocumentPicker.setPickerForTesting(false)
        const s = spied()
        s.d.open()
        verify(s.d.request > 0)
        compare(s.failed, [], "not before the dialog knows its request")
        tryVerify(() => s.failed.length === 1)
        compare(s.failed[0], "This build has no document picker")
        compare(s.d.request, 0)
        const save = saving()
        save.d.open()
        tryVerify(() => save.failed.length === 1)
        compare(save.failed[0], "This build has no document picker")
        const a = spied()
        const b = spied()
        a.d.open()
        b.d.open()
        tryVerify(() => b.failed.length === 1)
        wait(0)
        compare(a.failed, [], "the older pick's words are dropped")
    }
}
