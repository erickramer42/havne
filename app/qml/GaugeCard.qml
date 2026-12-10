
import QtQuick

Rectangle {
    id: card
    default property alias content: body.data
    property real padding: 12
    property bool plain: false

    radius: plain ? 0 : Theme.radiusCard
    border.color: Theme.hairline
    border.width: plain ? 0 : 1
    color: plain ? "transparent" : Theme.surface

    Item {
        id: body
        anchors.fill: parent
        anchors.margins: card.padding
    }
}
