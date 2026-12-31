
import QtQuick

pragma ComponentBehavior: Bound

GaugeBase {
    id: gauge

    property int cells: 24
    property real rise: 1.6

    readonly property int count: Math.max(2, Math.min(64, Math.round(cells)))
    readonly property real curve: Math.max(0, Math.min(4, rise))
    readonly property real cellGap: width > 240 ? 3 : 2
    readonly property int drawn: Math.max(2, Math.min(count,
        Math.floor((field.width + cellGap) / (cellGap + 3))))
    readonly property real headroom: 7

    function heightOf(i) {
        return 0.2 + 0.8 * (curve === 0 ? 1 : Math.pow(i / (drawn - 1), curve))
    }
    function valueAt(i) { return from + (i + 0.5) / drawn * (to - from) }

    implicitHeight: 96

    Text {
        textFormat: Text.PlainText
        id: title
        objectName: "gaugeTitle"
        Accessible.ignored: true
        anchors { left: parent.left; top: parent.top }
        text: gauge.label
        font.pixelSize: Theme.fontGlance
        font.weight: Font.DemiBold
        color: gauge.titleColor
        elide: Text.ElideRight
        width: Math.max(0, Math.min(implicitWidth, gauge.width - readout.width - 8))
        visible: !gauge.noteAlone
    }
    readonly property bool noteAlone: noteTakesLine(title.implicitWidth, width - readout.width - 8)
    Text {
        textFormat: Text.PlainText
        id: note
        objectName: "gaugeNote"
        Accessible.ignored: true
        anchors { left: gauge.noteAlone ? parent.left : title.right
                  leftMargin: gauge.noteAlone ? 0 : 10
                  right: readout.left; rightMargin: 8 }
        y: gauge.noteAlone ? 0 : title.y + title.baselineOffset - baselineOffset
        visible: (!gauge.hasValue || gauge.stale) && (gauge.noteAlone || width > 0)
        elide: Text.ElideRight
        wrapMode: gauge.noteAlone ? Text.WordWrap : Text.NoWrap
        maximumLineCount: gauge.noteAlone ? 2 : 1
        text: gauge.noteAlone ? gauge.titledNote : gauge.shownNote
        font.pixelSize: Theme.fontGlanceSmall
        color: Qt.alpha(Theme.textDim, 0.7)
    }
    Row {
        id: readout
        anchors { right: parent.right; top: parent.top }
        spacing: 3
        opacity: gauge.stale ? 0.45 : 1.0
        Text {
            textFormat: Text.PlainText
            id: valueLabel
            objectName: "readout"
            Accessible.ignored: true
            text: gauge.valueText
            font.pixelSize: 22
            font.weight: Font.Bold
            font.family: Theme.valueFamily
            font.features: Theme.valueFeatures
            color: gauge.valueColor
        }
        DangerMark {
            visible: gauge.dangerSlot
            opacity: gauge.showsDanger ? 1 : 0
            size: 18
            anchors.verticalCenter: valueLabel.verticalCenter
        }
        Text {
            textFormat: Text.PlainText
            objectName: "unit"
            Accessible.ignored: true
            visible: gauge.hasValue
            anchors.baseline: valueLabel.baseline
            text: gauge.unit
            font.pixelSize: Theme.fontGlance
            color: Theme.textDim
        }
    }

    Item {
        id: field
        objectName: "cellField"
        anchors { left: parent.left; right: parent.right; top: readout.bottom
                  topMargin: 8 + (gauge.noteAlone ? Math.max(0, note.height - readout.height) : 0)
                  bottom: ends.top; bottomMargin: 4 }

        Repeater {
            model: gauge.drawn
            delegate: Rectangle {
                id: cell
                required property int index
                objectName: "cell"
                readonly property color lit: gauge.zoneColor(gauge.valueAt(index), gauge.accent)
                readonly property real fill: Math.max(0, Math.min(1,
                    gauge.fraction * gauge.drawn - index))
                readonly property bool inDangerZone: gauge.inDangerAt(gauge.valueAt(index))

                width: (field.width - (gauge.drawn - 1) * gauge.cellGap) / gauge.drawn
                height: (field.height - gauge.headroom) * gauge.heightOf(index)
                x: index * (width + gauge.cellGap)
                y: field.height - height
                radius: 2
                color: Qt.alpha(cell.lit, 0.09)
                border.width: cell.inDangerZone ? 2 : 0
                border.color: Qt.alpha(Theme.gaugeDanger, 0.55)

                Rectangle {
                    anchors.fill: parent
                    radius: parent.radius
                    opacity: cell.fill
                    color: cell.lit
                }
            }
        }

        Rectangle {
            objectName: "peakNotch"
            readonly property int at: isNaN(gauge.peakValue) ? 0
                : Math.max(0, Math.min(gauge.drawn - 1,
                      Math.floor(gauge.fractionOf(gauge.peakValue) * gauge.drawn)))
            visible: gauge.showPeak && !isNaN(gauge.peakValue)
            width: (field.width - (gauge.drawn - 1) * gauge.cellGap) / gauge.drawn
            height: 3
            radius: 1
            x: at * (width + gauge.cellGap)
            y: field.height - (field.height - gauge.headroom) * gauge.heightOf(at) - 6
            color: Theme.gaugeTick
        }
    }

    Item {
        id: ends
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: scaleFrom.implicitHeight
        Text {
            textFormat: Text.PlainText
            id: scaleFrom
            Accessible.ignored: true
            anchors.left: parent.left
            text: gauge.formatScale(gauge.from)
            font.pixelSize: 10
            font.features: Theme.valueFeatures
            color: Qt.alpha(Theme.textDim, 0.8)
        }
        Text {
            textFormat: Text.PlainText
            Accessible.ignored: true
            anchors.right: parent.right
            text: gauge.formatScale(gauge.to)
            font.pixelSize: 10
            font.features: Theme.valueFeatures
            color: Qt.alpha(Theme.textDim, 0.8)
        }
    }
}
