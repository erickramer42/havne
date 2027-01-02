
import QtQuick
import App

Item {
    id: live

    property bool active: false
    property var clock: function() { return Bridge.signalModel.nowMs() }
    property int staleMs: Theme.staleMs
    property real batchMs: 100
    property real gapMs: 0
    readonly property bool slow: gapMs > 1.5 * batchMs
    readonly property bool framing: active && slow && !stalled
    property real paintShare: 3
    property real paintedAt: -Infinity
    property real paintMs: 0
    signal frame()

    property real newest: -1
    property real cameAt: 0
    property real edge: -Infinity
    property bool stalled: false

    function reset() {
        newest = -1
        gapMs = 0
        edge = -Infinity
        stalled = false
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
        stalled = false
    }

    function painted(tookMs) {
        paintMs = tookMs
        paintedAt = clock()
    }

    function endMs() {
        if (newest < 0)
            return -1
        const passed = Math.max(0, clock() - cameAt)
        stalled = passed >= staleMs
        const since = Math.min(passed, staleMs)
        edge = Math.max(edge, newest + since)
        return edge
    }

    onActiveChanged: if (!active) reset()

    FrameAnimation {
        running: live.framing
        onTriggered: {
            if (live.clock() - live.paintedAt >= live.paintShare * live.paintMs)
                live.frame()
        }
    }
}
