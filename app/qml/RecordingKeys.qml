
import QtQuick

pragma ComponentBehavior: Bound

Item {
    id: root
    required property RecordingsPage host
    visible: false
    Shortcut {
        sequence: "F"
        enabled: root.host.visible && root.host.recording.state === RecordingView.Open && !Theme.mobile
                 && !root.host.boxFocused
        onActivated: root.host.refreshPart.toggleMaximized()
    }
    Shortcut {
        sequence: "Left"
        enabled: root.host.cursorKeys
        onActivated: root.host.cursorsPart.stepCursor(false)
    }
    Shortcut {
        sequence: "Right"
        enabled: root.host.cursorKeys
        onActivated: root.host.cursorsPart.stepCursor(true)
    }
    Shortcut {
        sequence: "Home"
        enabled: root.host.editKeys
        onActivated: root.host.cursorsPart.cursorToEnd(false)
    }
    Shortcut {
        sequence: "End"
        enabled: root.host.editKeys
        onActivated: root.host.cursorsPart.cursorToEnd(true)
    }
    Shortcut {
        sequence: "B"
        enabled: root.host.editKeys
        onActivated: root.host.arrowsMoveB = root.host.hasCursorB && !root.host.arrowsMoveB
    }
}
