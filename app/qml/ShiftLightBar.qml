
import QtQuick

pragma ComponentBehavior: Bound

GaugeBase {
    id: gauge

    property int count: 15
    property real ledSpacing: Theme.compact ? 4 : 8

    smoothingMs: 60   // shift lights must not lag the engine

    readonly property bool shiftNow: hasValue && value >= to && !sweeping
    property bool flashOn: false
    Timer {
        id: flasher
        interval: 167   // a flash of 3 Hz at most
        repeat: true
        running: gauge.shiftNow
        onTriggered: gauge.flashOn = !gauge.flashOn
        onRunningChanged: gauge.flashOn = flasher.running
    }

    readonly property real gap: Math.max(1, Math.min(ledSpacing, (width - count * 6) / Math.max(1, count - 1)))
    readonly property real led: Math.max(3, Math.min(height * 0.62,
        (width - (count - 1) * gap) / count))

    Row {
        id: lights
        objectName: "lights"
        anchors.centerIn: parent
        spacing: gauge.gap
        opacity: gauge.stale ? 0.45 : 1.0

        Repeater {
            model: gauge.count
            delegate: Item {
                id: slot
                objectName: "slot"
                required property int index
                readonly property real pos: (index + 1) / gauge.count
                readonly property color hue: pos <= 0.4 ? Theme.success
                                           : pos <= 0.74 ? Theme.gaugeWarn
                                           : Theme.gaugeDanger
                readonly property bool lit: gauge.shiftNow ? gauge.flashOn
                                                           : gauge.fraction >= pos - 1e-6
                readonly property color glow: hue

                width: gauge.led; height: gauge.led

                Rectangle {   // halo
                    anchors.centerIn: parent
                    width: parent.width * 1.5; height: width; radius: width / 2
                    opacity: slot.lit ? 1 : 0
                    color: Qt.alpha(slot.glow, 0.16)
                }
                Rectangle {   // lens
                    anchors.fill: parent
                    radius: width / 2
                    color: slot.lit ? slot.glow : Qt.alpha(slot.hue, 0.10)
                    border.width: 1
                    border.color: slot.lit ? Qt.lighter(slot.glow, 1.35) : Qt.alpha(slot.hue, 0.28)
                }
                Rectangle {   // specular highlight
                    x: parent.width * 0.24; y: parent.height * 0.14
                    width: parent.width * 0.42; height: width * 0.55; radius: height / 2
                    color: Qt.alpha(Theme.gaugeTick, slot.lit ? 0.45 : 0.07)
                }
            }
        }
    }

    Text {
        textFormat: Text.PlainText
        objectName: "gaugeNote"
        Accessible.ignored: true
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        visible: gauge.hasValue && gauge.stale && implicitWidth + 8 <= (gauge.width - lights.width) / 2
        text: gauge.shownNote
        font.pixelSize: Theme.fontGlanceSmall
        color: Qt.alpha(Theme.textDim, 0.8)
    }
}
