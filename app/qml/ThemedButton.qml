
import QtQuick
import QtQuick.Controls

Button {
    id: control

    readonly property bool quiet: control.flat && !control.checked
    readonly property bool primary: control.highlighted && control.enabled

    property color baseColor: control.checked ? Theme.elevatedLight
                            : control.primary ? Theme.primary
                            : control.quiet ? "transparent"
                            : Theme.elevated
    property color hoverColor: control.checked ? Qt.lighter(Theme.elevatedLight, 1.15)
                             : control.primary ? (Theme.primary.hslLightness > 0.5
                                                  ? Qt.darker(Theme.primary, 1.08)
                                                  : Qt.lighter(Theme.primary, 1.15))
                             : control.quiet ? Theme.elevated
                             : Theme.elevatedLight
    property color pressedColor: control.checked ? Qt.darker(Theme.elevatedLight, 1.2)
                               : control.primary ? Qt.darker(Theme.primary, 1.2)
                               : control.quiet ? Theme.elevated
                               : Theme.surface
    property color textColor: control.checked ? Theme.text
                            : control.primary ? Theme.textOnPrimary
                            : Theme.text

    onToggled: control.toggle()

    property bool compact: false
    horizontalPadding: compact || quiet ? 6 : 8
    implicitWidth: compact ? Math.max(40, implicitContentWidth + leftPadding + rightPadding)
                 : quiet ? Math.max(touchMin, implicitContentWidth + leftPadding + rightPadding)
                 : Math.max(implicitBackgroundWidth + leftInset + rightInset,
                            implicitContentWidth + leftPadding + rightPadding)

    // qmllint disable missing-property
    readonly property real touchMin: {
        for (let p = control.parent; p; p = p.parent) {
            if (p.touchMin !== undefined)
                return p.touchMin
        }
        return 0
    }
    // qmllint enable missing-property
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset,
                             implicitContentHeight + topPadding + bottomPadding, touchMin)

    opacity: enabled ? 1.0 : 0.45

    background: Rectangle {
        implicitWidth: 120
        implicitHeight: Theme.controlHeight
        radius: Theme.radius
        color: control.down    ? control.pressedColor
             : control.hovered ? control.hoverColor
             :                   control.baseColor
        border.width: control.visualFocus ? 2 : control.checked ? 1 : 0
        border.color: control.visualFocus ? Theme.text : Theme.outline
    }

    contentItem: Text {
        textFormat: Text.PlainText
        text: control.text
        font.pixelSize: Theme.fontBody
        color: control.textColor
        wrapMode: Text.Wrap
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
