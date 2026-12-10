
import QtQuick
import QtQuick.Controls

TextField {
    id: control

    // qmllint disable missing-property
    readonly property real touchMin: {
        for (let p = control.parent; p; p = p.parent) {
            if (p.touchMin !== undefined)
                return p.touchMin
        }
        return 0
    }
    // qmllint enable missing-property

    color: Theme.text
    placeholderTextColor: Theme.textDim
    selectionColor: Theme.textDim
    selectedTextColor: Theme.bg
    font.pixelSize: Theme.fontBody
    verticalAlignment: TextInput.AlignVCenter
    leftPadding: 8
    rightPadding: 8
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             contentHeight + topPadding + bottomPadding,
                             Theme.touchTarget, touchMin)
    opacity: enabled ? 1.0 : 0.45

    background: Rectangle {
        implicitWidth: 120
        implicitHeight: Theme.controlHeight
        radius: Theme.radius
        color: Theme.elevated
        border.width: control.activeFocus ? 2 : 1
        border.color: control.activeFocus ? Theme.text : Theme.outline
    }
}
