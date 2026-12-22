
import QtQuick
import QtQuick.Shapes

pragma ComponentBehavior: Bound

GaugeBase {
    id: gauge

    property string description: ""   // second line under the label
    readonly property int windowMs: 8000
    property bool shown: true
    property var traceSource: null
    property int signalId: -1
    property var samples: []

    Timer {
        objectName: "traceReader"
        interval: 100
        repeat: true
        running: gauge.visible && gauge.shown && !gauge.brief && gauge.traceSource !== null
                 && gauge.signalId >= 0
        triggeredOnStart: true
        onTriggered: gauge.readTrace()
    }
    function readTrace() {
        if (traceSource === null || signalId < 0)
            return
        samples = traceSource.trace(signalId, windowMs, Math.max(1, Math.floor(trace.width / 3)))
    }
    onSignalIdChanged: samples = []

    readonly property bool roomy: height >= 160
    readonly property bool brief: height < 84
    readonly property color levelColor: gauge.valueColor

    function tracePoints(w, h) {
        const e = traceExtent(samples)
        return tracePieces(samples, windowMs, w, h, e.lo, e.hi)
    }

    Column {
        id: heading
        anchors { left: parent.left; right: parent.right; top: parent.top }
        Text {
            textFormat: Text.PlainText
            objectName: "gaugeTitle"
            Accessible.ignored: true
            width: parent.width
            text: gauge.label
            elide: Text.ElideRight
            font.pixelSize: Theme.fontGlance
            font.weight: Font.DemiBold
            color: gauge.titleColor
        }
        Text {
            textFormat: Text.PlainText
            Accessible.ignored: true
            width: parent.width
            visible: gauge.roomy && text !== ""
            text: gauge.description
            elide: Text.ElideRight
            font.pixelSize: Theme.fontGlanceSmall
            color: Qt.alpha(Theme.textDim, 0.7)
        }
    }


    Row {
        id: valueRow
        anchors.left: parent.left
        anchors.verticalCenter: valueBand.verticalCenter
        spacing: 4
        opacity: gauge.stale ? 0.45 : 1.0
        Text {
            textFormat: Text.PlainText
            id: readout
            objectName: "readout"
            Accessible.ignored: true
            text: gauge.valueText
            font.pixelSize: Math.max(18, Math.min(valueBand.height * 0.9, gauge.width * 0.24))
            font.weight: Font.Bold
            font.family: Theme.valueFamily
            font.features: Theme.valueFeatures
            color: gauge.levelColor
        }
        DangerMark {
            visible: gauge.dangerSlot
            opacity: gauge.showsDanger ? 1 : 0
            size: Math.max(14, readout.font.pixelSize * 0.55)
            anchors.verticalCenter: readout.verticalCenter
        }
        Text {
            textFormat: Text.PlainText
            objectName: "unit"
            Accessible.ignored: true
            visible: gauge.hasValue
            anchors.baseline: readout.baseline
            text: gauge.unit
            font.pixelSize: Math.max(11, readout.font.pixelSize * 0.36)
            color: Theme.textDim
        }
    }
    Item {
        id: valueBand
        anchors { left: parent.left; right: parent.right; top: heading.bottom
                  bottom: gauge.brief ? parent.bottom : trace.top }
    }

    Shape {
        id: trace
        objectName: "trace"
        visible: !gauge.brief
        anchors { left: parent.left; right: parent.right; bottom: footer.top; bottomMargin: 6 }
        height: Math.max(20, gauge.height * 0.24)
        preferredRendererType: Shape.CurveRenderer

        readonly property var points: gauge.tracePoints(width, height)

        ShapePath {   // baseline
            strokeColor: Qt.alpha(Theme.gaugeTick, 0.06)
            strokeWidth: 1
            fillColor: "transparent"
            startX: 0; startY: trace.height - 0.5
            PathLine { x: trace.width; y: trace.height - 0.5 }
        }
        ShapePath {
            strokeColor: gauge.stale ? Theme.textDim : gauge.accent
            strokeWidth: 1.5
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap
            PathMultiline { paths: trace.points }
        }
    }
    Text {
        textFormat: Text.PlainText
        objectName: "gaugeNote"
        Accessible.ignored: true
        readonly property bool atHolds: !gauge.brief && gauge.hasValue
        anchors.left: gauge.brief ? valueRow.right : atHolds ? footer.right : parent.left
        anchors.leftMargin: gauge.brief || atHolds ? 8 : 0
        anchors.right: parent.right
        anchors.verticalCenter: gauge.brief ? valueBand.verticalCenter
                              : atHolds ? footer.verticalCenter : trace.verticalCenter
        horizontalAlignment: gauge.brief ? Text.AlignLeft : atHolds ? Text.AlignRight : Text.AlignHCenter
        elide: Text.ElideRight
        visible: text !== ""
        text: gauge.shownNote
        font.pixelSize: Theme.fontGlanceSmall
        color: Qt.alpha(Theme.textDim, 0.8)
    }

    function holdText(tag, held) {
        return "%1  %2".arg(tag).arg(isNaN(held) ? qsTr("\u2014") : gauge.format(held))
    }

    TextMetrics {
        id: lowFull
        font.pixelSize: Theme.fontGlanceSmall
        font.features: Theme.valueFeatures
        text: gauge.holdText(qsTr("MIN"), gauge.lowValue)
    }
    TextMetrics {
        id: peakFull
        font.pixelSize: Theme.fontGlanceSmall
        font.features: Theme.valueFeatures
        text: gauge.holdText(qsTr("MAX"), gauge.peakValue)
    }

    Row {
        id: footer
        objectName: "footer"
        visible: !gauge.brief
        anchors { left: parent.left; bottom: parent.bottom }
        readonly property bool roomy: lowFull.advanceWidth + peakFull.advanceWidth + 14 <= footer.parent.width
        spacing: roomy ? 14 : 8
        component Hold: Text {
            textFormat: Text.PlainText
            required property string tag
            required property real held
            text: gauge.holdText(tag, held)
            elide: Text.ElideRight
            property Text other: null
            width: Math.min(implicitWidth, Math.max(0, (footer.parent.width - footer.spacing) / 2,
                                                    footer.parent.width - footer.spacing - (other ? other.implicitWidth : 0)))
            font.pixelSize: footer.roomy ? Theme.fontGlanceSmall : Theme.fontGlanceSmall - 2
            font.features: Theme.valueFeatures
            color: Theme.textDim
            Accessible.ignored: true
        }
        Hold { id: lowHold; objectName: "lowHold"; tag: qsTr("MIN"); held: gauge.lowValue; other: peakHold }
        Hold { id: peakHold; objectName: "peakHold"; tag: qsTr("MAX"); held: gauge.peakValue; other: lowHold }
    }
}
