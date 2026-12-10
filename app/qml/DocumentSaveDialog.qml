
import QtQuick
import QtQuick.Dialogs
import App

QtObject {
    id: root

    property string title
    property var nameFilters: []
    property string defaultSuffix
    property url currentFolder
    property url currentFile
    property url selectedFile
    property string selectedName
    component NameFilterChoice: QtObject {
        property int index: 0
    }
    readonly property NameFilterChoice selectedNameFilter: NameFilterChoice {}
    property bool usePicker: DocumentPicker.available
    property int request: 0

    signal accepted()
    signal rejected()
    signal failed(string words)

    property url answeredFile

    function open() {
        const initial = currentFile.toString() !== "" ? currentFile
                      : selectedFile.toString() !== answeredFile.toString() ? selectedFile
                      : ""
        if (!usePicker) {
            if (initial.toString() !== "")
                fileDialog.selectedFile = initial
            fileDialog.open()
            return
        }
        request = DocumentPicker.pickSave(nameOf(initial), pickSuffix())
    }

    function suffixesOf(filters) {
        const out = []
        for (const f of filters) {
            for (const p of f.match(/\*\.[^\s;)]+/g) || []) {
                const s = p.substring(2).toLowerCase()
                if (out.indexOf(s) < 0)
                    out.push(s)
            }
        }
        return out
    }

    function pickSuffix() {
        return suffixesOf(nameFilters).length > 1 ? "" : defaultSuffix
    }

    function nameOf(url) {
        const text = decodeURIComponent(url.toString())
        return text.substring(text.lastIndexOf("/") + 1)
    }

    function filterOf(name) {
        const lower = name.toLowerCase()
        for (let i = 0; i < nameFilters.length; ++i) {
            for (const s of suffixesOf([nameFilters[i]])) {
                if (lower.endsWith("." + s))
                    return i
            }
        }
        return 0
    }

    readonly property FileDialog fileDialog: FileDialog {
        title: root.title
        nameFilters: root.nameFilters
        defaultSuffix: root.defaultSuffix
        fileMode: FileDialog.SaveFile
        onAccepted: {
            root.selectedFile = selectedFile
            root.answeredFile = selectedFile
            root.selectedName = root.nameOf(selectedFile)
            root.selectedNameFilter.index = selectedNameFilter.index
            root.accepted()
        }
        onRejected: root.rejected()
    }

    Component.onCompleted: {
        if (currentFolder.toString() !== "")
            fileDialog.currentFolder = currentFolder
    }

    readonly property Connections answers: Connections {
        target: DocumentPicker
        function onPicked(request: int, url: url, name: string) {
            if (request !== root.request)
                return
            root.request = 0
            root.selectedFile = url
            root.answeredFile = url
            root.selectedName = name !== "" ? name : root.nameOf(url)
            root.selectedNameFilter.index = root.filterOf(root.selectedName)
            root.accepted()
        }
        function onCanceled(request: int) {
            if (request !== root.request)
                return
            root.request = 0
            root.rejected()
        }
        function onFailed(request: int, words: string) {
            if (request !== root.request)
                return
            root.request = 0
            root.failed(words)
        }
    }
}
