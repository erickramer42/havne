
import QtQuick
import QtQuick.Shapes

pragma ComponentBehavior: Bound

GaugeBase {
    id: gauge

    property real majorStep: 10
    property real minorStep: 5
    property real labelDivisor: 1       // tach: 1000, numerals read 0..8
    property real startAngle: 135       // degrees; 0 = 3 o'clock, clockwise
    property real sweepAngle: 270
    property string caption: ""         // above the hub, e.g. "×1000 r/min"
    property string peakLabel: qsTr("Peak")
    property bool showProgress: false   // lit arc from `from` to the needle
    property color needleColor: Theme.gaugeNeedle

    readonly property real box: Math.min(width, height)
    readonly property real size: Math.max(0, Math.min(box * 1.06, (box - 10) / 0.89))
    readonly property real r: size / 2
    readonly property real cx: width / 2
    readonly property real cy: height / 2
    readonly property real tickOuter: r * 0.84
    readonly property real majorLen: size * 0.055
    readonly property real minorLen: size * 0.028
    readonly property real ringRadius: r * 0.89
    readonly property real ringWidth: Math.max(2.5, size * 0.013)
    readonly property real numRadius: r * 0.63

    readonly property int majorCount: Math.max(0, Math.floor((to - from) / majorStep + 1e-9) + 1)
    readonly property int minorCount: Math.max(0, Math.floor((to - from) / minorStep + 1e-9) + 1)
    readonly property real labelGap: numRadius * sweepAngle * Math.PI / 180
                                     / Math.max(1, majorCount - 1)
    readonly property real labelEm: 0.62 * formatScale(to / labelDivisor).length + 0.6
    readonly property real numSize: Math.max(9, Math.min(size * 0.07, labelGap / labelEm))
    readonly property int labelEvery: Math.max(1, Math.ceil(numSize * labelEm / labelGap))

    readonly property real warnStart: isNaN(warnFrom) ? dangerStart : warnFrom
    readonly property real dangerStart: isNaN(dangerFrom) ? to : dangerFrom
    readonly property real needleAngle: startAngle + fraction * sweepAngle
    readonly property color progressColor: zoneColor(from + fraction * (to - from), accent)

    function angleOf(v) { return startAngle + fractionOf(v) * sweepAngle }
    function px(deg, radius) { return cx + radius * Math.cos(deg * Math.PI / 180) }
    function py(deg, radius) { return cy + radius * Math.sin(deg * Math.PI / 180) }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.tickOuter
            startAngle: gauge.startAngle; sweepAngle: gauge.sweepAngle
            strokeColor: Qt.alpha(Theme.gaugeTick, 0.16)
            strokeWidth: Math.max(1, gauge.size * 0.004)
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy
            radius: gauge.tickOuter - gauge.majorLen / 2
            startAngle: gauge.angleOf(gauge.warnStart)
            sweepAngle: gauge.angleOf(gauge.dangerStart) - startAngle
            strokeColor: Qt.alpha(Theme.gaugeWarn, 0.14)
            strokeWidth: gauge.majorLen
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy
            radius: gauge.tickOuter - gauge.majorLen / 2
            startAngle: gauge.angleOf(gauge.dangerStart)
            sweepAngle: gauge.angleOf(gauge.to) - startAngle
            strokeColor: Qt.alpha(Theme.gaugeDanger, 0.30)
            strokeWidth: gauge.majorLen
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy
            radius: gauge.tickOuter - gauge.majorLen / 2
            startAngle: gauge.angleOf(gauge.lowDangerEnd)
            sweepAngle: gauge.angleOf(gauge.lowWarnEnd) - startAngle
            strokeColor: Qt.alpha(Theme.gaugeWarn, 0.14)
            strokeWidth: gauge.majorLen
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy
            radius: gauge.tickOuter - gauge.majorLen / 2
            startAngle: gauge.startAngle
            sweepAngle: gauge.angleOf(gauge.lowDangerEnd) - startAngle
            strokeColor: Qt.alpha(Theme.gaugeDanger, 0.30)
            strokeWidth: gauge.majorLen
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.tickOuter
            startAngle: gauge.angleOf(gauge.lowDangerEnd)
            sweepAngle: gauge.angleOf(gauge.lowWarnEnd) - startAngle
            strokeColor: Theme.gaugeWarn
            strokeWidth: Math.max(2, gauge.size * 0.009)
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.tickOuter
            startAngle: gauge.startAngle
            sweepAngle: gauge.angleOf(gauge.lowDangerEnd) - startAngle
            strokeColor: Theme.gaugeDanger
            strokeWidth: Math.max(4, gauge.size * 0.02)
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.tickOuter
            startAngle: gauge.angleOf(gauge.warnStart)
            sweepAngle: gauge.angleOf(gauge.dangerStart) - startAngle
            strokeColor: Theme.gaugeWarn
            strokeWidth: Math.max(2, gauge.size * 0.009)
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.tickOuter
            startAngle: gauge.angleOf(gauge.dangerStart)
            sweepAngle: gauge.angleOf(gauge.to) - startAngle
            strokeColor: Theme.gaugeDanger
            strokeWidth: Math.max(4, gauge.size * 0.02)
        }
    }

    Shape {
        anchors.fill: parent
        visible: gauge.showProgress
        preferredRendererType: Shape.CurveRenderer
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.ringRadius
            startAngle: gauge.startAngle; sweepAngle: gauge.sweepAngle
            strokeColor: Qt.alpha(Theme.gaugeTick, 0.06)
            strokeWidth: gauge.ringWidth
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.ringRadius
            startAngle: gauge.startAngle; sweepAngle: gauge.fraction * gauge.sweepAngle
            strokeColor: Qt.alpha(gauge.progressColor, 0.07)
            strokeWidth: gauge.ringWidth * 4
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.ringRadius
            startAngle: gauge.startAngle; sweepAngle: gauge.fraction * gauge.sweepAngle
            strokeColor: Qt.alpha(gauge.progressColor, 0.18)
            strokeWidth: gauge.ringWidth * 2.2
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.ringRadius
            startAngle: gauge.startAngle; sweepAngle: gauge.fraction * gauge.sweepAngle
            strokeColor: gauge.progressColor
            strokeWidth: gauge.ringWidth
        }
    }

    Repeater {
        model: gauge.minorCount
        delegate: Item {
            id: tick
            required property int index
            readonly property real v: gauge.from + index * gauge.minorStep
            readonly property real steps: (v - gauge.from) / gauge.majorStep
            readonly property bool major: Math.abs(steps - Math.round(steps)) < 1e-6

            width: gauge.width; height: gauge.height
            rotation: gauge.angleOf(v) + 90   // 0 degrees rotation = 12 o'clock

            Rectangle {
                antialiasing: true
                width: tick.major ? Math.max(2, gauge.size * 0.009)
                                  : Math.max(1, gauge.size * 0.0045)
                height: tick.major ? gauge.majorLen : gauge.minorLen
                x: gauge.cx - width / 2
                y: gauge.cy - gauge.tickOuter
                color: gauge.zoneColor(tick.v, tick.major ? Theme.gaugeTick
                                                          : Qt.alpha(Theme.gaugeTick, 0.5))
            }
        }
    }

    Repeater {
        model: gauge.majorCount
        delegate: Text {
            textFormat: Text.PlainText
            required property int index
            Accessible.ignored: true
            readonly property real v: gauge.from + index * gauge.majorStep
            readonly property real a: gauge.angleOf(v)

            visible: index % gauge.labelEvery === 0
            text: gauge.formatScale(v / gauge.labelDivisor)
            x: gauge.px(a, gauge.numRadius) - width / 2
            y: gauge.py(a, gauge.numRadius) - height / 2
            font.pixelSize: gauge.numSize
            font.weight: Font.DemiBold
            font.features: Theme.valueFeatures
            color: gauge.zoneColor(v, Theme.gaugeTick)
        }
    }

    Item {
        width: gauge.width; height: gauge.height
        visible: gauge.showPeak && !isNaN(gauge.peakValue)
        rotation: gauge.angleOf(isNaN(gauge.peakValue) ? gauge.from : gauge.peakValue)
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                id: wedge
                readonly property real m: gauge.size * 0.02
                readonly property real tip: gauge.cx + gauge.ringRadius - gauge.ringWidth
                strokeColor: "transparent"
                fillColor: Theme.gaugeWarn
                startX: wedge.tip; startY: gauge.cy
                PathLine { x: wedge.tip + wedge.m * 1.6; y: gauge.cy - wedge.m }
                PathLine { x: wedge.tip + wedge.m * 1.6; y: gauge.cy + wedge.m }
                PathLine { x: wedge.tip; y: gauge.cy }
            }
        }
    }

    Text {
        textFormat: Text.PlainText
        Accessible.ignored: true
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(gauge.cy - gauge.r * 0.36 - height / 2,
                    gauge.cy - gauge.numRadius * Math.SQRT1_2 + gauge.numSize * 0.7 + 1)
        objectName: "gaugeCaption"
        text: gauge.caption
        width: Math.max(0, Math.min(implicitWidth,
                                    2 * (gauge.numRadius - gauge.numSize * gauge.labelEm / 2 - 2)))
        elide: Text.ElideRight
        font.pixelSize: Math.max(10, gauge.size * 0.038)
        color: gauge.titleColor
    }
    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: gauge.cy + gauge.r * 0.2
        opacity: gauge.stale ? 0.45 : 1.0

        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: valueLabel.width
            height: valueLabel.height
            Text {
                textFormat: Text.PlainText
                id: valueLabel
                objectName: "readout"
                Accessible.ignored: true
                text: gauge.valueText
                font.pixelSize: Math.max(16, gauge.size * 0.1)
                font.weight: Font.Bold
                font.family: Theme.valueFamily
                font.features: Theme.valueFeatures
                color: gauge.valueColor
            }
            DangerMark {
                visible: gauge.dangerSlot
                opacity: gauge.showsDanger ? 1 : 0
                size: valueLabel.font.pixelSize * 0.8
                anchors { left: valueLabel.right; leftMargin: 4; verticalCenter: valueLabel.verticalCenter }
            }
        }
        Text {
            textFormat: Text.PlainText
            Accessible.ignored: true
            anchors.horizontalCenter: parent.horizontalCenter
            text: gauge.unit
            font.pixelSize: Math.max(10, gauge.size * 0.036)
            color: Theme.textDim
        }
        Text {
            textFormat: Text.PlainText
            Accessible.ignored: true
            anchors.horizontalCenter: parent.horizontalCenter
            topPadding: gauge.size * 0.012
            objectName: "gaugeNote"
            text: gauge.shownNote !== "" ? gauge.shownNote
                 : gauge.showPeak && !isNaN(gauge.peakValue)
                   ? "%1 %2".arg(gauge.peakLabel).arg(gauge.format(gauge.peakValue))
                   : ""
            font.pixelSize: Math.max(9, gauge.size * 0.032)
            font.features: Theme.valueFeatures
            color: gauge.shownNote !== "" ? Theme.textDim : Theme.gaugeWarn
        }
    }

    Shape {
        id: needle
        objectName: "needle"

        width: body.len * Math.SQRT2; height: width
        x: gauge.cx - width / 2
        y: gauge.cy - height / 2
        rotation: gauge.needleAngle
        opacity: gauge.hasValue || gauge.sweeping ? 1.0 : 0.4
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            id: body
            readonly property real len: gauge.r * 0.80
            readonly property real tail: gauge.r * 0.18
            readonly property real baseW: gauge.size * 0.013
            readonly property real tipW: gauge.size * 0.0035
            readonly property real tailW: gauge.size * 0.010

            strokeColor: "transparent"
            fillColor: gauge.needleColor
            startX: needle.width / 2 - body.tail; startY: needle.height / 2 - body.tailW
            PathLine { x: needle.width / 2; y: needle.height / 2 - body.baseW }
            PathLine { x: needle.width / 2 + body.len; y: needle.height / 2 - body.tipW }
            PathLine { x: needle.width / 2 + body.len; y: needle.height / 2 + body.tipW }
            PathLine { x: needle.width / 2; y: needle.height / 2 + body.baseW }
            PathLine { x: needle.width / 2 - body.tail; y: needle.height / 2 + body.tailW }
            PathLine { x: needle.width / 2 - body.tail; y: needle.height / 2 - body.tailW }
        }
    }

    Rectangle {
        objectName: "hub"
        anchors.centerIn: parent
        width: gauge.size * 0.11; height: width; radius: width / 2
        color: Theme.elevatedLight
        Rectangle {
            objectName: "hubPin"
            anchors.centerIn: parent
            width: parent.width * 0.36; height: width; radius: width / 2
            color: gauge.needleColor
        }
    }
}
