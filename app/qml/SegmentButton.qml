
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AbstractButton {
    id: seg
    property bool selected: false
    property real tapHeight: 30
    property alias wrapMode: segLabel.wrapMode
    property real labelSize: Theme.fontCaption
    property bool share: false
    Layout.fillWidth: seg.share
    Layout.preferredWidth: seg.share ? 0 : -1

    implicitWidth: segLabel.implicitWidth + 24
    implicitHeight: seg.tapHeight
    opacity: seg.enabled ? 1 : 0.45
    hoverEnabled: true
    Accessible.checkable: true
    Accessible.checked: seg.selected

    background: Rectangle {
        radius: Theme.radius - 2
        color: seg.selected ? Theme.elevatedLight
             : seg.hovered ? Qt.alpha(Theme.text, 0.05)
             : "transparent"
        border.width: seg.visualFocus ? 2 : seg.selected ? 1 : 0
        border.color: seg.visualFocus ? Theme.text : Theme.outline
    }
    contentItem: Text {
        textFormat: Text.PlainText
        id: segLabel
        text: seg.text
        font.pixelSize: seg.labelSize
        color: seg.selected ? Theme.text : Theme.textDim
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
