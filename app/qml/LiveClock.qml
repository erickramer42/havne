
import QtQuick
import App

Item {
    id: live

    property bool active: false
    property var clock: function() { return Bridge.signalModel.nowMs() }
    property int staleMs: Theme.staleMs
    property real displayMs: Screen.refreshRate > 0 ? 1000 / Screen.refreshRate : 1000 / 60
    property real gapMs: 0
    readonly property bool slow: gapMs > displayMs
    readonly property bool framing: active && slow
    signal frame()

    property real newest: -1
    property real cameAt: 0
    property real edge: -Infinity

    function reset() {
        newest = -1
        gapMs = 0
        edge = -Infinity
    }

    function seen(sampleMs) {
        if (!(sampleMs >= 0) || sampleMs === newest)
            return
        const at = clock()
        if (newest >= 0 && sampleMs > newest) {
            const gap = Math.max(0, at - cameAt)
            gapMs = gapMs > 0 ? 0.5 * gapMs + 0.5 * gap : gap
        }
        newest = sampleMs
        cameAt = at
    }

    function endMs() {
        if (newest < 0)
            return -1
        const since = Math.min(Math.max(0, clock() - cameAt), staleMs)
        edge = Math.max(edge, newest + since)
        return edge
    }

    onActiveChanged: if (!active) reset()

    FrameAnimation {
        running: live.framing
        onTriggered: live.frame()
    }
}
