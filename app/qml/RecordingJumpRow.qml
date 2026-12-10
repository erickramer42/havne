
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import App

pragma ComponentBehavior: Bound

Flow {
    id: row
    spacing: Theme.compact ? 4 : Theme.spacing

    property string status: ""
    property string statusSpoken: ""
    property bool canPreviousPull: false
    property bool canNextPull: false
    property bool canPreviousCruise: false
    property bool canNextCruise: false
    property bool bandsShown: true
    property bool stretchesOpen: false
    property bool conditionsShown: false
    property bool conditionsOpen: false
    signal jumpRequested(string kind, int direction)
    signal bandsToggled()
    signal stretchesToggled()
    signal conditionsToggled()

    component Group: RowLayout {
        id: group
        required property string kind
        required property string word
        required property bool canPrevious
        required property bool canNext
        spacing: 4
        ThemedButton {
            objectName: "jumpPrevious_" + group.kind
            compact: true
            flat: true
            text: "←"
            Accessible.name: qsTr("Previous %1").arg(group.word)
            enabled: group.canPrevious
            Layout.preferredWidth: Theme.touchTarget
            Layout.minimumHeight: Theme.touchTarget
            onClicked: row.jumpRequested(group.kind, -1)
        }
        Label {
            textFormat: Text.PlainText
            text: group.word.charAt(0).toUpperCase() + group.word.slice(1)
            color: Theme.text
            font.pixelSize: Theme.fontBody
        }
        ThemedButton {
            objectName: "jumpNext_" + group.kind
            compact: true
            flat: true
            text: "→"
            Accessible.name: qsTr("Next %1").arg(group.word)
            enabled: group.canNext
            Layout.preferredWidth: Theme.touchTarget
            Layout.minimumHeight: Theme.touchTarget
            onClicked: row.jumpRequested(group.kind, 1)
        }
    }

    Group {
        kind: "pull"
        word: qsTr("pull")
        canPrevious: row.canPreviousPull
        canNext: row.canNextPull
    }
    Group {
        kind: "cruise"
        word: qsTr("cruise")
        canPrevious: row.canPreviousCruise
        canNext: row.canNextCruise
    }
    ThemedCheckBox {
        objectName: "jumpBands"
        visible: !Theme.compact
        text: qsTr("Bands")
        checked: row.bandsShown
        onToggled: row.bandsToggled()
    }
    ThemedButton {
        objectName: "jumpStretches"
        compact: Theme.compact
        checkable: true
        checked: row.stretchesOpen
        height: Theme.touchTarget
        text: qsTr("Stretches…")
        onClicked: row.stretchesToggled()
    }
    ThemedButton {
        objectName: "jumpConditions"
        visible: row.conditionsShown
        compact: Theme.compact
        checkable: true
        checked: row.conditionsOpen
        height: Theme.touchTarget
        text: qsTr("Conditions…")
        onClicked: row.conditionsToggled()
    }
    Label {
        textFormat: Text.PlainText
        objectName: "jumpStatus"
        width: Math.min(implicitWidth, row.width)
        height: Theme.touchTarget
        verticalAlignment: Text.AlignVCenter
        text: row.status
        Accessible.name: row.statusSpoken !== "" ? row.statusSpoken : row.status
        color: Theme.textDim
        font.pixelSize: Theme.fontCaption
        elide: Text.ElideRight
    }
}
