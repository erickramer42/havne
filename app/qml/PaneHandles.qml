import QtQuick

pragma ComponentBehavior: Bound

Item {
    id: root
    required property var panes
    required property Item chart
    anchors.fill: parent

    Repeater {
        model: Theme.mobile ? 0 : root.panes.host.paneBoxes.length
        delegate: Item {
            id: paneAxis
            required property int index
            readonly property var box: root.panes.host.paneBoxes[index]
            objectName: "paneAxis_" + index
            visible: box !== undefined && box.axis
            x: root.chart.x
            y: root.chart.y + (box ? box.top : 0)
            width: box ? box.left : 0
            height: box ? box.h : 0
            HoverHandler { cursorShape: Qt.SizeVerCursor }
            DragHandler {
                target: null
                xAxis.enabled: false
                property var startRange: null
                onActiveChanged: {
                    const p = active && root.chart.drawn ? root.chart.drawn.panes[paneAxis.index] : null
                    startRange = p ? { vMin: p.vMin, vMax: p.vMax, key: p.key, h: p.h } : null
                }
                onActiveTranslationChanged: {
                    if (active && startRange)
                        root.panes.setPaneRange(startRange.key, ChartLayout.pannedRange(
                            startRange, startRange.h, activeTranslation.y))
                }
            }
        }
    }
    Repeater {
        model: Math.max(0, root.panes.host.paneBoxes.length - 1)
        delegate: Item {
            id: seam
            required property int index
            readonly property var box: root.panes.host.paneBoxes[index]
            objectName: "paneSeam_" + index
            x: root.chart.x + (box ? box.left : 0)
            y: root.chart.y + (box ? box.top + box.h + ChartLayout.paneGap / 2 : 0) - height / 2
            width: box ? box.plotW : 0
            height: 24
            Rectangle {
                anchors.centerIn: parent
                width: 40
                height: 4
                radius: 2
                color: seamDrag.active || seamHover.hovered ? Theme.textDim : Theme.outline
            }
            HoverHandler { id: seamHover; cursorShape: Qt.SizeVerCursor }
            DragHandler {
                id: seamDrag
                objectName: "seamDrag"
                target: null
                margin: root.panes.host.phoneShape ? Math.max(0, (Theme.touchTarget - seam.height) / 2) : 0
                xAxis.enabled: false
                property var startHeights: []
                onActiveChanged: if (active) startHeights = root.panes.host.paneBoxes.map(b => b.h)
                onActiveTranslationChanged: {
                    if (active && startHeights.length > seam.index + 1)
                        root.panes.setPaneShares(startHeights.length, ChartLayout.seamShares(
                            startHeights, seam.index, activeTranslation.y, ChartLayout.paneMinH))
                }
            }
        }
    }
}
