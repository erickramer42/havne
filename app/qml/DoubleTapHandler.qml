
import QtQuick

TapHandler {
    id: handler

    signal doubleTap

    readonly property real kDoubleTapSlop: 40

    property double lastTapMs: -1
    property point lastTapAt: Qt.point(0, 0)

    onTapped: eventPoint => {
        const now = eventPoint.timestamp > 0 ? eventPoint.timestamp : Date.now()
        const at = eventPoint.scenePosition
        const gap = now - lastTapMs
        if (lastTapMs >= 0 && gap >= 0 && gap <= Application.styleHints.mouseDoubleClickInterval
                && Math.hypot(at.x - lastTapAt.x, at.y - lastTapAt.y) <= kDoubleTapSlop) {
            lastTapMs = -1
            handler.doubleTap()
        } else {
            lastTapMs = now
            lastTapAt = at
        }
    }
}
