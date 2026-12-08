pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: card
    required property DiagnosticsPage host
    required property var modelData
    required property int index
    readonly property var ecu: modelData
    // The module's conversation, null where no plugin talks to it
    readonly property var conversation: card.host.conversationOf(modelData)

    objectName: "ecu_" + ecu.ecu
    Layout.fillWidth: true
    implicitHeight: body.implicitHeight + 2 * Theme.pageMargin
    radius: Theme.radius
    color: Theme.surface

    ColumnLayout {
        id: body
        anchors.fill: parent
        anchors.margins: Theme.pageMargin
        spacing: 10

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacing
            Label {
                textFormat: Text.PlainText
                text: qsTr("ECU %1").arg(card.ecu.ecu)
                font.pixelSize: Theme.fontEmphasis
                font.weight: Font.DemiBold
                color: Theme.text
            }
            Label {
                textFormat: Text.PlainText
                objectName: "ecuState"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: card.host.ecuState(card.ecu)
                color: Theme.textDim
            }
            // A plugin that talks to this module: the question's way in
            ThemedButton {
                objectName: "unlockOpen"
                visible: card.host.canUnlock(card.conversation) && card.host.unlocking !== card.conversation.channel
                enabled: card.host.unlocking < 0
                flat: true
                compact: true
                Layout.minimumWidth: Theme.touchTarget
                text: qsTr("Unlock…")
                Accessible.name: qsTr("Unlock ECU %1").arg(card.ecu.ecu)
                onClicked: card.host.unlockOpen(card.conversation)
            }
        }
        Flow {
            id: actions
            objectName: "operationActions"
            readonly property var plans: card.host.plansOf(card.ecu)
            readonly property var held: card.host.heldOf(card.ecu)
            visible: plans.length > 0 || held !== null
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 1
            spacing: Theme.spacing
            Repeater {
                model: actions.plans
                Row {
                    id: planRow
                    required property var modelData
                    spacing: Theme.spacing
                    ThemedButton {
                        objectName: "opDump_" + planRow.modelData.id
                        visible: planRow.modelData.kind === "dump"
                        enabled: card.host.canOperate
                        compact: true
                        text: qsTr("Copy memory…")
                        onClicked: card.host.operationOpen(planRow.modelData, "dump")
                    }
                    ThemedButton {
                        objectName: "opFlash_" + planRow.modelData.id
                        visible: planRow.modelData.kind === "flash" && !planRow.modelData.restoreOnly
                        enabled: card.host.canOperate
                        compact: true
                        text: qsTr("Flash…")
                        onClicked: card.host.operationOpen(planRow.modelData, "flash")
                    }
                    ThemedButton {
                        objectName: "opRestore_" + planRow.modelData.id
                        visible: planRow.modelData.kind === "flash" && planRow.modelData.restores
                        enabled: card.host.canOperate
                        compact: true
                        text: qsTr("Restore…")
                        onClicked: card.host.operationOpen(planRow.modelData, "restore")
                    }
                }
            }
            ThemedButton {
                objectName: "opRecover"
                visible: actions.held !== null
                enabled: card.host.canOperate
                compact: true
                text: qsTr("Recover…")
                onClicked: card.host.recoverOpen(card.ecu.ecu)
            }
        }
        Label {
            textFormat: Text.PlainText
            objectName: "heldState"
            visible: actions.held !== null
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: actions.held === null ? ""
                  : qsTr("Its software was left part-written: recover it before the vehicle is driven")
            color: Theme.danger
        }

        // What the plugin's unlock of this module did, and why not
        Label {
            textFormat: Text.PlainText
            objectName: "unlockState"
            visible: text !== ""
            text: card.host.unlockText(card.conversation)
            color: card.conversation !== null && card.conversation.unlock === "unlocked" ? Theme.success : Theme.warning
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }

        // The last clear's outcome, above the read that followed it
        Label {
            textFormat: Text.PlainText
            objectName: "clearState"
            visible: text !== ""
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: card.host.clearText(card.ecu)
            color: card.ecu.clear === "cleared" ? Theme.success : Theme.warning
        }

        ColumnLayout {
            visible: card.ecu.asked
            Layout.fillWidth: true
            spacing: 10

            // The check-engine light (the MIL), from readiness
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacing
                Rectangle {
                    implicitWidth: 12
                    implicitHeight: 12
                    radius: 6
                    color: card.host.milColor(card.ecu)
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "milLabel"
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: card.host.milText(card.ecu)
                    color: Theme.text
                }
            }

            SectionLabel { text: qsTr("Trouble codes") }
            Repeater {
                model: card.ecu.lists
                delegate: ColumnLayout {
                    id: listRow
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: card.host.listTitle(listRow.modelData.key) + "  ·  " +
                              card.host.listHint(listRow.modelData.key)
                        color: Theme.textDim
                        font.pixelSize: Theme.fontCaption
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "codes_" + listRow.modelData.key
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: card.host.codesText(listRow.modelData)
                        // An empty family is a bitmap face on Windows
                        font.family: listRow.modelData.codes.length > 0 ? Theme.monoFamily
                                                                        : card.host.font.family
                        font.pixelSize: listRow.modelData.codes.length > 0 ? Theme.fontEmphasis : Theme.fontBody
                        color: listRow.modelData.codes.length > 0 ? Theme.text : Theme.textDim
                    }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "titles_" + listRow.modelData.key
                        visible: text !== ""
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: card.host.titlesText(listRow.modelData)
                        color: Theme.textDim
                        font.pixelSize: Theme.fontCaption
                    }
                }
            }

            EnhancedCodesSection {
                ecu: card.ecu
                plainFamily: card.host.font.family
                clearText: card.host.clearText(card.ecu.enhanced)
                canClear: card.host.canClearModule(card.ecu) && !card.host.confirming
                showClear: Bridge.connected
                onClearWanted: card.host.moduleClearOpen(card.index)
            }

            SectionLabel {
                text: card.ecu.readiness === "answered"
                      ? qsTr("Readiness monitors · %1").arg(card.host.readinessSummary(card.ecu))
                      : qsTr("Readiness monitors")
            }
            Label {
                textFormat: Text.PlainText
                visible: card.ecu.readiness === "answered" && card.ecu.monitors.length === 0
                text: qsTr("The ECU reports none")
                color: Theme.textDim
            }
            // One row a monitor: its name, this drive cycle's state
            // (PID 41, once answered: a column with its head) and
            // its state since the last clear (PID 01). A grid, so
            // the states line up under their heads; a hidden cell
            // takes no place, so without PID 41 a row is two cells.
            GridLayout {
                id: monitorGrid
                objectName: "monitors"
                readonly property bool cycleShown: card.ecu.cycle === "answered"
                Layout.fillWidth: true
                Layout.maximumWidth: card.host.rowsMaxWidth
                visible: card.ecu.monitors.length > 0
                columns: cycleShown ? 3 : 2
                columnSpacing: Theme.spacing
                rowSpacing: 2
                Item {
                    visible: monitorGrid.cycleShown
                    Layout.fillWidth: true
                }
                Label {
                    textFormat: Text.PlainText
                    visible: monitorGrid.cycleShown
                    text: qsTr("This drive")
                    color: Theme.textDim
                    font.pixelSize: Theme.fontCaption
                }
                Label {
                    textFormat: Text.PlainText
                    visible: monitorGrid.cycleShown
                    text: qsTr("Since clear")
                    color: Theme.textDim
                    font.pixelSize: Theme.fontCaption
                }
                Repeater {
                    // three cells a monitor: name, this drive, since the clear
                    model: card.ecu.monitors.length * 3
                    delegate: Label {
                        textFormat: Text.PlainText
                        id: monitorCell
                        required property int index
                        readonly property var monitor: card.ecu.monitors[Math.floor(index / 3)]
                        readonly property int column: index % 3
                        objectName: column === 1 ? "monitorCycle"
                                  : column === 2 ? "monitorState" : "monitorName"
                        visible: column !== 1 || monitorGrid.cycleShown
                        Layout.fillWidth: column === 0
                        elide: column === 0 ? Text.ElideRight : Text.ElideNone
                        text: column === 0 ? monitor.name
                              : column === 1 ? card.host.cycleText(monitor)
                              : monitor.complete ? qsTr("Complete") : qsTr("Incomplete")
                        color: column === 0 ? Theme.text
                               : column === 1 ? (!monitor.cycleEnabled ? Theme.textDim
                                                 : monitor.cycleComplete ? Theme.success
                                                 : Theme.warning)
                               : monitor.complete ? Theme.success : Theme.warning
                    }
                }
            }

            SectionLabel { text: qsTr("Freeze frame") }
            Label {
                textFormat: Text.PlainText
                objectName: "freezeLabel"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: card.host.freezeText(card.ecu.freeze)
                color: card.ecu.freeze.stored ? Theme.text : Theme.textDim
            }
            ColumnLayout {
                objectName: "freezeValues"
                Layout.fillWidth: true
                Layout.maximumWidth: card.host.rowsMaxWidth
                spacing: 2
                Repeater {
                    model: card.ecu.freeze.values
                    delegate: RowLayout {
                        id: valueRow
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: Theme.spacing
                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            text: valueRow.modelData.name
                            color: Theme.text
                        }
                        Label {
                            textFormat: Text.PlainText
                            objectName: "freezeValue"
                            text: NumberText.valueText(valueRow.modelData.value,
                                                 valueRow.modelData.decimals,
                                                 valueRow.modelData.unit)
                            font.family: Theme.monoFamily
                            color: Theme.text
                        }
                    }
                }
            }
        }
    }
}
