
import QtQuick
import QtQuick.Shapes

GaugeBase {
    id: gauge

    property real startAngle: 150   // degrees; 0 = 3 o'clock, clockwise
    property real sweepAngle: 240

    readonly property real rr: Math.max(1, Math.min(width / 2.4, height / 2.1))
    readonly property real ringWidth: rr * 0.17
    readonly property real zoneRadius: rr + ringWidth / 2 + rr * 0.09
    readonly property real zoneWidth: Math.max(2, rr * 0.035)
    readonly property real cx: width / 2
    readonly property real cy: height / 2 + rr * 0.18
    readonly property real endAngle: startAngle + sweepAngle
    readonly property real valueAngle: startAngle + fraction * sweepAngle
    readonly property color fillColor: zoneColor(from + fraction * (to - from), accent)

    function angleOf(v) { return startAngle + fractionOf(v) * sweepAngle }
    function px(deg, radius) { return cx + radius * Math.cos(deg * Math.PI / 180) }
    function py(deg, radius) { return cy + radius * Math.sin(deg * Math.PI / 180) }

    readonly property real coldEnd: isNaN(coldBelow) ? lowWarnEnd : Math.max(coldBelow, lowWarnEnd)
    readonly property real dangerStart: isNaN(dangerFrom) ? to : dangerFrom
    readonly property real warnStart: isNaN(warnFrom) ? dangerStart : warnFrom
    readonly property real gapDeg: 1.5   // hairline gap between zone segments

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.zoneRadius
            startAngle: gauge.startAngle
            sweepAngle: Math.max(0, gauge.angleOf(gauge.lowDangerEnd) - startAngle - gauge.gapDeg)
            strokeColor: Theme.gaugeDanger
            strokeWidth: gauge.zoneWidth * 2
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.zoneRadius
            startAngle: gauge.angleOf(gauge.lowDangerEnd)
            sweepAngle: Math.max(0, gauge.angleOf(gauge.lowWarnEnd) - startAngle - gauge.gapDeg)
            strokeColor: Theme.gaugeWarn
            strokeWidth: gauge.zoneWidth
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.zoneRadius
            startAngle: gauge.angleOf(gauge.lowWarnEnd)
            sweepAngle: Math.max(0, gauge.angleOf(gauge.coldEnd) - startAngle - gauge.gapDeg)
            strokeColor: Theme.info
            strokeWidth: gauge.zoneWidth
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.zoneRadius
            startAngle: gauge.angleOf(gauge.coldEnd)
            sweepAngle: Math.max(0, gauge.angleOf(gauge.warnStart) - startAngle - gauge.gapDeg)
            strokeColor: Qt.alpha(Theme.gaugeTick, 0.14)
            strokeWidth: gauge.zoneWidth
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.zoneRadius
            startAngle: gauge.angleOf(gauge.warnStart)
            sweepAngle: Math.max(0, gauge.angleOf(gauge.dangerStart) - startAngle - gauge.gapDeg)
            strokeColor: Theme.gaugeWarn
            strokeWidth: gauge.zoneWidth
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.zoneRadius
            startAngle: gauge.angleOf(gauge.dangerStart)
            sweepAngle: gauge.endAngle - startAngle
            strokeColor: Theme.gaugeDanger
            strokeWidth: gauge.zoneWidth * 2
        }

        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.rr
            startAngle: gauge.startAngle; sweepAngle: gauge.sweepAngle
            strokeColor: Qt.alpha(Theme.gaugeTick, 0.07)
            strokeWidth: gauge.ringWidth
            capStyle: ShapePath.RoundCap
        }
    }

    Shape {
        anchors.fill: parent
        visible: gauge.hasValue || gauge.sweeping
        preferredRendererType: Shape.CurveRenderer

        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.rr
            startAngle: gauge.startAngle; sweepAngle: gauge.fraction * gauge.sweepAngle
            strokeColor: Qt.alpha(gauge.fillColor, 0.16)
            strokeWidth: gauge.ringWidth * 1.9
            capStyle: ShapePath.RoundCap
        }
        GaugeArc {
            centerX: gauge.cx; centerY: gauge.cy; radius: gauge.rr
            startAngle: gauge.startAngle; sweepAngle: gauge.fraction * gauge.sweepAngle
            strokeColor: gauge.fillColor
            strokeWidth: gauge.ringWidth
            capStyle: ShapePath.RoundCap
        }
    }

    Rectangle {
        objectName: "peakMark"
        visible: gauge.showPeak && !isNaN(gauge.peakValue)
        readonly property real a: gauge.angleOf(isNaN(gauge.peakValue) ? gauge.from : gauge.peakValue)
        width: gauge.zoneWidth * 2.6; height: width; radius: width / 2
        x: gauge.px(a, gauge.zoneRadius) - width / 2
        y: gauge.py(a, gauge.zoneRadius) - height / 2
        color: Theme.gaugeTick   // no zone's color: it sits on the strip
    }

    Rectangle {
        visible: gauge.hasValue || gauge.sweeping
        width: gauge.ringWidth * 0.46; height: width; radius: width / 2
        x: gauge.px(gauge.valueAngle, gauge.rr) - width / 2
        y: gauge.py(gauge.valueAngle, gauge.rr) - height / 2
        color: Qt.alpha(Theme.gaugeTick, 0.92)
    }

    readonly property real opening: 2 * Math.max(0, rr - ringWidth / 2)
    readonly property real titlePx: Math.max(9, rr * 0.13)
    readonly property real notePx: Math.max(9, rr * 0.12)
    readonly property real wordsWidth: opening >= titlePx * 2.5 ? opening : width
    readonly property real numbersTop: Math.min(scaleFrom.y, scaleTo.y)
    readonly property real numbersBottom: Math.max(scaleFrom.y + scaleFrom.height, scaleTo.y + scaleTo.height)
    function gapFromCenterTo(n) { return n.x >= cx ? n.x - cx : n.x + n.width <= cx ? cx - (n.x + n.width) : 0 }
    readonly property real numbersRoom: 2 * Math.max(0, Math.min(gapFromCenterTo(scaleFrom), gapFromCenterTo(scaleTo)) - 2)
    readonly property real wordsTop: cy + valueRow.height / 2
    function besideNumbers(top, px) { return top + px * 1.4 > numbersTop && top < numbersBottom }
    readonly property real wordsDrop: numbersRoom < titlePx * 2 && besideNumbers(wordsTop, titlePx)
                                      ? numbersBottom - wordsTop : 0
    readonly property real titleTop: wordsTop + wordsDrop
    function widthAt(top, px) { return besideNumbers(top, px) ? Math.min(wordsWidth, numbersRoom) : wordsWidth }
    function linesAt(top, px) {
        return top + px * 1.4 > numbersTop ? 2 : Math.max(1, Math.min(2, Math.floor((numbersTop - top) / (px * 1.4))))
    }

    function linesInCell(top, lineH, reserved) {
        return Math.max(0, Math.floor((height - top - reserved + 0.01) / lineH))
    }
    readonly property real noteReserve: shownNote !== "" ? noteWhole.implicitHeight : 0

    Text {
        id: scaleFrom
        objectName: "scaleFrom"
        textFormat: Text.PlainText
        Accessible.ignored: true
        text: gauge.formatScale(gauge.from)
        x: gauge.px(gauge.startAngle, gauge.rr) - width / 2
        y: gauge.py(gauge.startAngle, gauge.rr) + gauge.ringWidth * 0.75
        font.pixelSize: Math.max(9, gauge.rr * 0.14)
        font.features: Theme.valueFeatures
        color: Theme.textDim
    }
    Text {
        id: scaleTo
        objectName: "scaleTo"
        textFormat: Text.PlainText
        Accessible.ignored: true
        text: gauge.formatScale(gauge.to)
        x: gauge.px(gauge.endAngle, gauge.rr) - width / 2
        y: gauge.py(gauge.endAngle, gauge.rr) + gauge.ringWidth * 0.75
        font.pixelSize: Math.max(9, gauge.rr * 0.14)
        font.features: Theme.valueFeatures
        color: Theme.textDim
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: gauge.cy - valueRow.height / 2
        opacity: gauge.stale ? 0.45 : 1.0

        Row {
            id: valueRow
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: gauge.rr * 0.03
            Text {
                textFormat: Text.PlainText
                id: readout
                objectName: "readout"
                Accessible.ignored: true
                text: gauge.valueText
                font.pixelSize: Math.max(16, gauge.rr * 0.5)
                font.weight: Font.Bold
                font.family: Theme.valueFamily
                font.features: Theme.valueFeatures
                color: gauge.valueColor
            }
            DangerMark {
                visible: gauge.dangerSlot
                opacity: gauge.showsDanger ? 1 : 0
                size: Math.max(12, gauge.rr * 0.3)
                anchors.verticalCenter: readout.verticalCenter
            }
            Text {
                textFormat: Text.PlainText
                objectName: "unit"
                Accessible.ignored: true
                visible: gauge.hasValue
                anchors.baseline: readout.baseline
                text: gauge.unit
                font.pixelSize: Math.max(10, gauge.rr * 0.17)
                color: Theme.textDim
            }
        }
        Item {
            width: 1
            height: gauge.wordsDrop
        }
        Text {
            textFormat: Text.PlainText
            Accessible.ignored: true
            anchors.horizontalCenter: parent.horizontalCenter
            id: titleText
            objectName: "gaugeTitle"
            text: gauge.label
            width: Math.min(titleWhole.implicitWidth, gauge.widthAt(gauge.titleTop, gauge.titlePx))
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            visible: text !== "" && gauge.linesInCell(gauge.titleTop, titleWhole.implicitHeight, gauge.noteReserve) >= 1
            maximumLineCount: Math.max(1, Math.min(gauge.linesAt(gauge.titleTop, gauge.titlePx),
                                                   gauge.linesInCell(gauge.titleTop, titleWhole.implicitHeight,
                                                                     gauge.noteReserve)))
            elide: Text.ElideRight
            font.pixelSize: gauge.titlePx
            color: gauge.titleColor
        }
        Text {
            textFormat: Text.PlainText
            Accessible.ignored: true
            anchors.horizontalCenter: parent.horizontalCenter
            id: noteText
            objectName: "gaugeNote"
            visible: text !== "" && gauge.linesInCell(rowTop, noteWhole.implicitHeight, 0) >= 1
            text: gauge.shownNote
            readonly property real rowTop: gauge.titleTop + (titleText.visible ? titleText.height : 0)
            width: Math.min(noteWhole.implicitWidth, gauge.widthAt(rowTop, gauge.notePx))
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            maximumLineCount: Math.max(1, Math.min(gauge.linesAt(rowTop, gauge.notePx),
                                                   gauge.linesInCell(rowTop, noteWhole.implicitHeight, 0)))
            elide: Text.ElideRight
            font.pixelSize: gauge.notePx
            color: Qt.alpha(Theme.textDim, 0.7)
        }
    }

    Text {
        id: titleWhole
        visible: false
        textFormat: Text.PlainText
        Accessible.ignored: true
        text: titleText.text
        font: titleText.font
    }
    Text {
        id: noteWhole
        visible: false
        textFormat: Text.PlainText
        Accessible.ignored: true
        text: noteText.text
        font: noteText.font
    }
}
