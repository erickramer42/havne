
import QtQuick
import QtQuick.Layouts

Rectangle {
    id: track
    default property alias segments: row.data

    implicitWidth: row.implicitWidth + 4
    implicitHeight: row.implicitHeight + 4
    radius: Theme.radius
    color: Theme.surface
    border.width: 1
    border.color: Theme.hairline

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 2
        spacing: 2
    }
}
