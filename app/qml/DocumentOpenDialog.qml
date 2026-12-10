
import QtQuick
import QtQuick.Dialogs
import App

QtObject {
    id: root

    property string title
    property var nameFilters: []
    property url currentFolder
    property url selectedFile
    property string selectedName
    property bool usePicker: DocumentPicker.available
    property int request: 0

    signal accepted()
    signal rejected()
    signal failed(string words)

    function open() {
        if (!usePicker) {
            fileDialog.open()
            return
        }
        request = DocumentPicker.pick()
    }

    function nameOf(url) {
        const text = decodeURIComponent(url.toString())
        return text.substring(text.lastIndexOf("/") + 1)
    }

    readonly property FileDialog fileDialog: FileDialog {
        title: root.title
        nameFilters: root.nameFilters
        fileMode: FileDialog.OpenFile
        onAccepted: {
            root.selectedFile = selectedFile
            root.selectedName = root.nameOf(selectedFile)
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
            root.selectedName = name !== "" ? name : root.nameOf(url)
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
