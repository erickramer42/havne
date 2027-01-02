
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

GaugeCard {
    id: needsCard
    required property DashboardPage host
    readonly property DashNeeds part: host.needsPart
    objectName: "dashNeedsPanel"
    readonly property real touchMin: Theme.touchTarget
    implicitHeight: needsColumn.implicitHeight + 2 * padding
    padding: 12

    function rowWords(r) {
        const gauges = r.gauges === 1 ? qsTr("1 gauge") : qsTr("%1 gauges").arg(r.gauges)
        const name = r.other ? qsTr("%1, another version than the layout names").arg(r.name) : r.name
        return r.absent ? qsTr("%1: not in the store, import it (%2)").arg(name, gauges)
             : r.picked ? qsTr("%1: picked, not read by this session (%2)").arg(name, gauges)
                        : qsTr("%1: in the store, not picked (%2)").arg(name, gauges)
    }

    ColumnLayout {
        id: needsColumn
        width: parent.width
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                font.pixelSize: Theme.fontBody
                font.bold: true
                color: Theme.text
                wrapMode: Text.WordWrap
                text: qsTr("What these gauges need")
            }
            ThemedButton {
                objectName: "needsClose"
                text: qsTr("Close")
                onClicked: needsCard.host.closePanel()
            }
        }
        Repeater {
            model: needsCard.part.needs.rows
            Label {
                required property var modelData
                textFormat: Text.PlainText
                objectName: "needsRow_" + (modelData.absent ? modelData.sha256 : modelData.profile)
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.text
                text: needsCard.rowWords(modelData)
            }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "needsAbsent"
            visible: needsCard.part.needs.absent > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.text
            text: needsCard.part.needs.absent === 1
                  ? qsTr("1 gauge reads a signal no plugin in the store has: import its plugin")
                  : qsTr("%1 gauges read signals no plugin in the store has: import their plugins").arg(needsCard.part.needs.absent)
        }
        Label {
            textFormat: Text.PlainText
            objectName: "needsNone"
            visible: needsCard.part.needs.rows.length === 0 && needsCard.part.needs.absent === 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: qsTr("Every gauge here has its signal.")
        }
        ColumnLayout {
            objectName: "needsWhich"
            visible: needsCard.part.whichFirst && needsCard.part.present.length > 0
                     && needsCard.part.step === ""
            Layout.fillWidth: true
            spacing: 8
            Label {
                textFormat: Text.PlainText
                objectName: "needsWhichText"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.text
                text: qsTr("No vehicle is picked. Which one are these for?")
            }
            Flow {
                Layout.fillWidth: true
                spacing: 8
                Repeater {
                    model: needsCard.host.vehicles.list
                    ThemedButton {
                        required property var modelData
                        objectName: "needsVehicle_" + modelData.id
                        checkable: true
                        checked: needsCard.part.chosenVehicle === modelData.id
                        text: modelData.label
                        onClicked: needsCard.part.chosenVehicle = modelData.id
                    }
                }
            }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "needsRefusal"
            visible: needsCard.part.refusal !== "" && needsCard.part.present.length > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.warning
            text: needsCard.part.refusal
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            visible: needsCard.part.step === "" && needsCard.part.settings !== null
            ThemedButton {
                objectName: "needsPick"
                visible: needsCard.part.offered
                enabled: needsCard.part.idle
                highlighted: true
                text: needsCard.part.buttonText
                onClicked: needsCard.part.start()
            }
            ThemedButton {
                objectName: "needsImport"
                text: qsTr("Import...")
                enabled: needsCard.part.idle
                onClicked: importDialog.open()
            }
        }
        ColumnLayout {
            objectName: "needsAsk"
            visible: needsCard.part.step === "asking"
            Layout.fillWidth: true
            spacing: 8
            Label {
                textFormat: Text.PlainText
                objectName: "needsQuestion"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.warning
                text: needsCard.part.question
            }
            RowLayout {
                spacing: 8
                ThemedButton {
                    objectName: "needsYes"
                    highlighted: true
                    text: needsCard.part.toPick.length > 0 ? qsTr("Pick and reconnect") : qsTr("Reconnect")
                    onClicked: needsCard.part.answer(true)
                }
                ThemedButton {
                    objectName: "needsNo"
                    text: qsTr("Don't")
                    onClicked: needsCard.part.answer(false)
                }
            }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "needsBusy"
            visible: needsCard.part.step === "leaving" || needsCard.part.step === "joining"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textDim
            text: qsTr("Reconnecting...")
        }
        Label {
            textFormat: Text.PlainText
            objectName: "needsNote"
            visible: text !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: needsCard.part.problem ? Theme.warning : Theme.textDim
            text: needsCard.part.note
        }
    }

    DocumentOpenDialog {
        id: importDialog
        objectName: "needsImportDialog"
        title: qsTr("Import a plugin or a signal file")
        nameFilters: [qsTr("Plugins and signal files (*.json)"), qsTr("All files (*)")]
        onAccepted: needsCard.part.importFrom(importDialog.selectedFile)
        onFailed: words => needsCard.part.say(words, true)
    }
}
