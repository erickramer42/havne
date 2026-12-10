
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: bar

    required property SignalFilter filter
    property var codes: []
    property var modules: []
    property bool filterButtonShown: true
    property bool askedShown: false

    readonly property var choices: bar.filter.groupChoices(bar.codes)
    readonly property alias options: options

    spacing: Theme.spacing

    ThemedTextField {
        objectName: "filterText"
        Layout.fillWidth: true
        Layout.minimumWidth: 80
        placeholderText: Theme.compact ? qsTr("Find") : qsTr("Find a signal")
        text: bar.filter.text
        onTextEdited: bar.filter.text = text
        Accessible.name: qsTr("Find a signal by its name or unit")
    }

    ThemedButton {
        id: filterButton
        objectName: "filterButton"
        visible: bar.filterButtonShown
        text: qsTr("Filter")
        checkable: true
        checked: bar.filter.plottedOnly || bar.filter.askedOnly
                 || bar.filter.groups.length > 0 || bar.filter.modules.length > 0
        onClicked: options.opened ? options.close() : options.open()
        Accessible.name: qsTr("Filter the signals")

        Popup {
            id: options
            objectName: "filterOptions"
            y: filterButton.height + 4
            x: Math.min(0, filterButton.width - width)
            margins: Theme.spacing
            padding: 12

            ColumnLayout {
                spacing: 4

                Switch {
                    objectName: "plottedOnly"
                    text: qsTr("Plotted only")
                    checked: bar.filter.plottedOnly
                    onToggled: bar.filter.plottedOnly = checked
                }
                Switch {
                    objectName: "askedOnly"
                    visible: bar.askedShown
                    text: qsTr("Asked only")
                    checked: bar.filter.askedOnly
                    onToggled: bar.filter.askedOnly = checked
                }
                Repeater {
                    model: bar.choices.length > 1 ? bar.choices : []
                    delegate: ThemedCheckBox {
                        required property var modelData
                        objectName: "group_" + modelData.code
                        text: modelData.name
                        checked: bar.filter.groups.indexOf(modelData.code) >= 0
                        onToggled: bar.filter.toggleGroup(modelData.code)
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "modulesCaption"
                    visible: bar.modules.length > 1
                    text: qsTr("Modules")
                    color: Theme.textDim
                    font.pixelSize: Theme.fontCaption
                }
                Repeater {
                    model: bar.modules.length > 1 ? bar.modules : []
                    delegate: ThemedCheckBox {
                        required property var modelData
                        objectName: "module_" + modelData.index
                        text: modelData.name
                        checked: bar.filter.modules.indexOf(modelData.index) >= 0
                        onToggled: bar.filter.toggleModule(modelData.index)
                    }
                }
                ThemedButton {
                    objectName: "filterClear"
                    text: qsTr("Clear")
                    enabled: bar.filter.active
                    onClicked: bar.filter.clear()
                }
            }
        }
    }
}
