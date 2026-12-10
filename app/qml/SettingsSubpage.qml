
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Flickable {
    id: flick
    property string title
    property bool backShown: false
    property string backName: qsTr("Back to Settings")
    signal backRequested
    default property alias content: column.data

    readonly property Item body: column
    readonly property real touchMin: Theme.touchTarget
    readonly property real headerHeight: headerBar.height
    contentWidth: width
    contentHeight: headerBar.height + column.height + Theme.pageMargin
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {
        policy: flick.contentHeight > flick.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded
    }

    Rectangle {
        id: headerBar
        objectName: flick.objectName + "Header"
        y: flick.contentY
        z: 1
        width: flick.width
        height: Theme.pageMargin + headerRow.implicitHeight + Theme.spacing * 2
        color: Theme.bg

        RowLayout {
            id: headerRow
            x: Theme.pageMargin
            y: Theme.pageMargin
            width: parent.width - 2 * Theme.pageMargin
            spacing: 10

            ThemedButton {
                objectName: "settingsBack"
                visible: flick.backShown
                flat: true
                text: "←"   // a left arrow
                Accessible.name: flick.backName
                implicitWidth: Theme.touchTarget
                implicitHeight: Theme.touchTarget
                onClicked: flick.backRequested()
            }
            PageHeader {
                title: flick.title
            }
        }
    }

    ColumnLayout {
        id: column
        objectName: flick.objectName + "Column"
        x: Theme.pageMargin
        y: headerBar.height
        width: flick.width - 2 * Theme.pageMargin
        height: implicitHeight
        spacing: Theme.spacing * 2
    }
}
