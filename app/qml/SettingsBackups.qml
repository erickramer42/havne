import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    objectName: "settingsBackups"
    required property SettingsPage host

    readonly property var copies: JSON.parse(JSON.stringify(Bridge.operation.copies))
    property string note: ""
    property string removing: ""
    property string exporting: ""

    function dateOf(c) {
        return c.utc > 0 ? new Date(c.utc * 1000).toLocaleDateString(Qt.locale(), Locale.ShortFormat) : ""
    }
    function rowWords(c) {
        if (c.unfinished)
            return qsTr("Unfinished: a copy that stopped before its end")
        if (!c.copy)
            return c.words !== "" ? qsTr("Can't be read: %1").arg(c.words) : qsTr("Can't be read")
        const kb = Math.round(c.imageBytes / 1024)
        return qsTr("ECU %1 · %2 · %3 KiB").arg(c.ecu).arg(dateOf(c)).arg(kb)
    }
    function removeWords(name) {
        const c = copies.find(x => x.name === name)
        return c !== undefined && c.copy && c.writesBefore === 0
               ? qsTr("Remove %1? It was read before Havne ever wrote to the module: it may be the only copy of the software the module came with.").arg(name)
               : qsTr("Remove %1? It can't be brought back unless it was exported.").arg(name)
    }

    Layout.fillWidth: true
    spacing: Theme.spacing
    onVisibleChanged: if (visible) Bridge.operation.refreshCopies()

    Connections {
        target: Bridge.operation
        function onCopyAnswered(what, name, ok, words) {
            root.note = name !== "" ? qsTr("%1: %2").arg(name).arg(words) : words
        }
    }

    Label {
        textFormat: Text.PlainText
        text: qsTr("Backups")
        font.weight: Font.DemiBold
        color: Theme.text
    }
    Label {
        textFormat: Text.PlainText
        objectName: "backupsHint"
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: Theme.mobile
              ? qsTr("The copies of a module's memory a run saved, kept only on this phone: export one to keep it elsewhere")
              : qsTr("The copies of a module's memory a run saved: a restore writes one back")
        color: Theme.textDim
    }
    Label {
        textFormat: Text.PlainText
        objectName: "backupsEmpty"
        visible: root.copies.length === 0
        text: qsTr("No copies yet")
        color: Theme.textDim
    }
    Repeater {
        model: root.copies
        ColumnLayout {
            id: copyRow
            required property var modelData
            objectName: "backup_" + modelData.name
            Layout.fillWidth: true
            spacing: 2
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                elide: Text.ElideMiddle
                text: copyRow.modelData.name
                font.family: Theme.monoFamily
                color: Theme.text
            }
            Label {
                textFormat: Text.PlainText
                objectName: "backupWords"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: root.rowWords(copyRow.modelData)
                color: copyRow.modelData.copy ? Theme.textDim : Theme.warning
            }
            Flow {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1
                spacing: Theme.spacing
                ThemedButton {
                    objectName: "backupVerify"
                    visible: copyRow.modelData.copy
                    compact: true
                    flat: true
                    text: qsTr("Verify")
                    onClicked: Bridge.operation.verifyCopy(copyRow.modelData.name)
                }
                ThemedButton {
                    objectName: "backupExport"
                    visible: copyRow.modelData.copy
                    compact: true
                    flat: true
                    text: qsTr("Export…")
                    onClicked: {
                        root.exporting = copyRow.modelData.name
                        exportDialog.selectedFile = exportDialog.currentFolder.toString().replace(/\/$/, "")
                                                    + "/" + copyRow.modelData.name + ".havnedump"
                        exportDialog.open()
                    }
                }
                ThemedButton {
                    objectName: "backupRemove"
                    compact: true
                    flat: true
                    enabled: root.removing === ""
                    text: qsTr("Remove…")
                    onClicked: root.removing = copyRow.modelData.name
                }
            }
            ColumnLayout {
                visible: root.removing === copyRow.modelData.name
                Layout.fillWidth: true
                spacing: 4
                Label {
                    textFormat: Text.PlainText
                    objectName: "backupRemoveQuestion"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: root.removeWords(copyRow.modelData.name)
                    color: Theme.warning
                }
                Flow {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 1
                    spacing: Theme.spacing
                    ThemedButton {
                        objectName: "backupRemoveCancel"
                        focus: true
                        text: qsTr("Keep it")
                        onClicked: root.removing = ""
                    }
                    ThemedButton {
                        objectName: "backupRemoveConfirm"
                        text: qsTr("Remove")
                        onClicked: {
                            Bridge.operation.removeCopy(root.removing)
                            root.removing = ""
                        }
                    }
                }
            }
        }
    }
    ThemedButton {
        objectName: "backupImport"
        text: qsTr("Import a copy…")
        onClicked: importDialog.open()
    }
    Label {
        textFormat: Text.PlainText
        objectName: "backupsNote"
        visible: text !== ""
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        text: root.note
        color: Theme.textDim
    }

    DocumentOpenDialog {
        id: importDialog
        title: qsTr("Import a copy")
        nameFilters: [qsTr("Havne copies (*.havnedump)"), qsTr("All files (*)")]
        onAccepted: Bridge.operation.importCopy(selectedFile)
        onFailed: words => root.note = words
    }
    DocumentSaveDialog {
        id: exportDialog
        title: qsTr("Export a copy")
        nameFilters: [qsTr("Havne copies (*.havnedump)")]
        defaultSuffix: "havnedump"
        onAccepted: Bridge.operation.exportCopy(root.exporting, selectedFile)
        onFailed: words => root.note = words
    }
}
