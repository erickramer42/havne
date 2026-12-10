
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

GridLayout {
    id: panel
    objectName: "filterPanel"
    Layout.fillWidth: true
    columns: 2
    columnSpacing: Theme.spacing
    rowSpacing: Theme.spacing / 2

    required property var frames
    property int direction: 0
    // qmllint disable missing-property
    readonly property real touchMin: {
        for (let p = panel.parent; p; p = p.parent) {
            if (p.touchMin !== undefined)
                return p.touchMin
        }
        return 0
    }
    // qmllint enable missing-property

    function apply() {
        const r = panel.frames.setFilter(filterIds.text, filterData.text,
                                         panel.direction, filterFlag.currentIndex,
                                         filterLengths.text, filterTimes.text)
        filterIdsProblem.text = r.ids
        filterDataProblem.text = r.data
        filterLengthsProblem.text = r.lengths
        filterTimesProblem.text = r.times
    }

    function clear() {
        filterIds.text = ""
        filterData.text = ""
        filterLengths.text = ""
        filterTimes.text = ""
        filterFlag.currentIndex = 0
        panel.direction = 0
        apply()
    }

    function showId(id, extended) {
        filterIds.text = id.toString(16).toUpperCase()
        filterFlag.currentIndex = extended ? 1 : 2   // Extended (29-bit), Standard (11-bit)
        apply()
    }

    Label { textFormat: Text.PlainText; text: qsTr("ID"); color: Theme.textDim; font.pixelSize: Theme.fontCaption }
    ThemedTextField {
        id: filterIds
        objectName: "filterIds"
        Layout.fillWidth: true
        Layout.preferredWidth: 0   // the panel's width, not its text's
        placeholderText: qsTr("7E8, 7E0-7EF")
        font.family: Theme.monoFamily
        inputMethodHints: Qt.ImhPreferUppercase | Qt.ImhNoPredictiveText
        onTextEdited: panel.apply()
    }
    Item { visible: filterIdsProblem.visible }  // the label column, empty
    Label {
        textFormat: Text.PlainText
        id: filterIdsProblem
        objectName: "filterIdsProblem"
        visible: text !== ""
        color: Theme.warning
        font.pixelSize: Theme.fontCaption
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.preferredWidth: 0   // the panel's width, not its text's
    }

    Label { textFormat: Text.PlainText; text: qsTr("Data"); color: Theme.textDim; font.pixelSize: Theme.fontCaption }
    ThemedTextField {
        id: filterData
        objectName: "filterData"
        Layout.fillWidth: true
        Layout.preferredWidth: 0   // the panel's width, not its text's
        placeholderText: qsTr("^62 F1 ??")
        font.family: Theme.monoFamily
        inputMethodHints: Qt.ImhPreferUppercase | Qt.ImhNoPredictiveText
        onTextEdited: panel.apply()
    }
    Item { visible: filterDataProblem.visible }  // the label column, empty
    Label {
        textFormat: Text.PlainText
        id: filterDataProblem
        objectName: "filterDataProblem"
        visible: text !== ""
        color: Theme.warning
        font.pixelSize: Theme.fontCaption
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.preferredWidth: 0   // the panel's width, not its text's
    }

    Label { textFormat: Text.PlainText; text: qsTr("Length"); color: Theme.textDim; font.pixelSize: Theme.fontCaption }
    RowLayout {
        Layout.fillWidth: true
        Layout.preferredWidth: 0   // the panel's width, not its text's
        spacing: Theme.spacing
        ThemedTextField {
            id: filterLengths
            objectName: "filterLengths"
            Layout.fillWidth: true
            Layout.preferredWidth: 0   // half the row, not its text's
            placeholderText: qsTr("8, 1-7")
            font.family: Theme.monoFamily
            inputMethodHints: Qt.ImhPreferNumbers | Qt.ImhNoPredictiveText
            onTextEdited: panel.apply()
        }
        Label { textFormat: Text.PlainText; text: qsTr("Time"); color: Theme.textDim; font.pixelSize: Theme.fontCaption }
        ThemedTextField {
            id: filterTimes
            objectName: "filterTimes"
            Layout.fillWidth: true
            Layout.preferredWidth: 0   // half the row, not its text's
            placeholderText: qsTr("12.5-30")
            font.family: Theme.monoFamily
            inputMethodHints: Qt.ImhFormattedNumbersOnly | Qt.ImhNoPredictiveText
            onTextEdited: panel.apply()
        }
    }
    Item { visible: filterLengthsProblem.visible }  // the label column, empty
    Label {
        textFormat: Text.PlainText
        id: filterLengthsProblem
        objectName: "filterLengthsProblem"
        visible: text !== ""
        color: Theme.warning
        font.pixelSize: Theme.fontCaption
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.preferredWidth: 0   // the panel's width, not its text's
    }
    Item { visible: filterTimesProblem.visible }  // the label column, empty
    Label {
        textFormat: Text.PlainText
        id: filterTimesProblem
        objectName: "filterTimesProblem"
        visible: text !== ""
        color: Theme.warning
        font.pixelSize: Theme.fontCaption
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.preferredWidth: 0   // the panel's width, not its text's
    }

    Flow {
        Layout.columnSpan: 2
        Layout.fillWidth: true
        Layout.preferredWidth: 0   // the panel's width, not its text's
        spacing: Theme.spacing

        SegmentRow {
            Repeater {
                model: [qsTr("All"), qsTr("Received"), qsTr("Sent")]
                SegmentButton {
                    required property string modelData
                    required property int index
                    objectName: "direction_" + index
                    tapHeight: Math.max(30, panel.touchMin)
                    text: modelData
                    selected: panel.direction === index
                    onClicked: {
                        panel.direction = index
                        panel.apply()
                    }
                }
            }
        }
        ComboBox {
            id: filterFlag
            objectName: "filterFlag"
            model: [qsTr("Any flag"), qsTr("Extended (29-bit)"),
                    qsTr("Standard (11-bit)"), qsTr("CAN FD"),
                    qsTr("Reassembled"), qsTr("Truncated"),
                    qsTr("After a loss"), qsTr("Error")]
            implicitHeight: Math.max(Theme.controlHeight, panel.touchMin)
            onActivated: panel.apply()
        }
        ThemedButton {
            objectName: "filterClear"
            text: qsTr("Clear the filter")
            enabled: panel.frames.filterTerms > 0 || filterIds.text !== ""
                     || filterData.text !== "" || filterLengths.text !== ""
                     || filterTimes.text !== ""
            onClicked: panel.clear()
        }
    }
    Label {
        textFormat: Text.PlainText
        objectName: "sentNote"
        visible: panel.direction === 2
        Layout.columnSpan: 2
        Layout.fillWidth: true
        Layout.preferredWidth: 0   // the panel's width, not its text's
        text: qsTr("No adapter reports the frames the session sends yet, so Sent shows none")
        color: Theme.textDim
        font.pixelSize: Theme.fontCaption
        wrapMode: Text.Wrap
    }
}
