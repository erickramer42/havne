
import QtQuick

pragma ComponentBehavior: Bound

Item {
    id: root
    required property RecordingsPage host
    visible: false
    property alias settle: settle
    property alias framesRefill: framesRefill
    property alias viewFrames: viewFrames
    Timer {
        id: settle
        interval: root.host.settleMs
        onTriggered: root.host.chart.moving = false
    }

    RecordingFrames { id: viewFrames }
    Timer {
        id: framesRefill
        interval: root.host.settleMs
        onTriggered: root.host.cursorsPart.refillFrames()
    }

    FrameAnimation {
        running: root.host.frameTesting
        onTriggered: {
            const elapsed = (Date.now() - root.host.frameTest.begun) / 1000
            if (elapsed >= root.host.frameTestSeconds)
                root.host.frameTestPart.finishFrameTest()
            else
                root.host.frameTestPart.frameStep(elapsed)
        }
    }
    Connections {
        target: root.host.Window.window
        enabled: root.host.frameTesting
        function onFrameSwapped() {
            const zooming = (Date.now() - root.host.frameTest.begun) / 1000 >= root.host.frameTestSeconds / 2
            root.host.frameTest.frames[zooming ? 1 : 0] += 1
        }
    }
}
