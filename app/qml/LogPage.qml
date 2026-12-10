
pragma ComponentBehavior: Bound

import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Pane {
    id: page
    readonly property real touchMin: Theme.touchTarget
    padding: Theme.pageMargin
    background: Rectangle { color: Theme.bg }

    property string view: "activity"
    readonly property bool showingFrames: view === "frames"
    readonly property int maxLogLines: 200

    property bool backShown: false
    property string backName: qsTr("Back")
    signal backRequested

    property bool byId: false
    property bool filterOpen: false
    property string exportNote: ""
    property bool exportFailed: false

    function applyFilter() { filterPanel.apply() }

    function showById() {
        page.byId = true
        Bridge.frameIds.refresh()
    }

    function showIdFrames(id, extended) {
        filterPanel.showId(id, extended)
        page.filterOpen = true
        page.byId = false
    }

    function rateText(rate) { return idTable.rateText(rate) }

    function appendLog(message) {
        activityLog.append(Qt.formatTime(new Date(), "hh:mm:ss.zzz") + "  " + message)
        while (activityLog.lineCount > page.maxLogLines) {
            const nl = activityLog.text.indexOf("\n")
            if (nl < 0)
                break
            activityLog.remove(0, nl + 1)
        }
        activityLog.cursorPosition = activityLog.length
    }

    Connections {
        target: Bridge
        function onLogMessage(message) { page.appendLog(message) }
    }

    function showActivityEnd() {
        page.view = "activity"
        activityLog.cursorPosition = activityLog.length
        Qt.callLater(() => {
            const flick = activityScroll.contentItem
            flick.contentY = Math.max(0, flick.contentHeight - flick.height)
        })
    }

    function copySelectedFrames() {
        clipboardBuffer.text = Bridge.model.selectedText()
        clipboardBuffer.selectAll()
        clipboardBuffer.copy()
        clipboardBuffer.text = ""
    }

    function exportFramesTo(url) {
        const r = Bridge.exportFrames(url)
        exportFailed = !r.ok
        exportNote = r.ok ? (r.written === 1 ? qsTr("1 frame exported; ")
                                             : qsTr("%1 frames exported; ").arg(r.written))
                            + qsTr("%n left out (identification, text signals and VIN-shaped messages)", "", r.leftOut)
                          : r.words
        return r.ok
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.spacing

        RowLayout {
            objectName: "logTitleRow"
            Layout.fillWidth: true
            spacing: 10

            ThemedButton {
                objectName: "logBack"
                visible: page.backShown
                flat: true
                text: "←"   // a left arrow
                Accessible.name: page.backName
                implicitWidth: Theme.touchTarget
                implicitHeight: Theme.touchTarget
                onClicked: page.backRequested()
            }

            PageHeader {
                title: qsTr("Activity")

                RowLayout {
                    id: wideSwitchSlot
                    visible: !Theme.compact
                    spacing: 0
                }

                Item { Layout.fillWidth: true }

                ThemedButton {
                    objectName: "copyLog"
                    visible: !page.showingFrames
                    compact: Theme.compact
                    text: qsTr("Copy")
                    onClicked: {
                        activityLog.selectAll()
                        activityLog.copy()
                        activityLog.deselect()
                    }
                }
            }
        }

        RowLayout {
            id: narrowSwitchSlot
            visible: Theme.compact
            spacing: 0

            SegmentRow {
                objectName: "logViewSwitch"
                parent: Theme.compact ? narrowSwitchSlot : wideSwitchSlot
                SegmentButton {
                    tapHeight: page.touchMin
                    objectName: "view_activity"
                    text: qsTr("Activity")
                    selected: !page.showingFrames
                    onClicked: page.view = "activity"
                }
                SegmentButton {
                    tapHeight: page.touchMin
                    objectName: "view_frames"
                    text: qsTr("Frames")
                    selected: page.showingFrames
                    onClicked: page.view = "frames"
                }
            }
        }

        TextEdit {
            id: clipboardBuffer
            visible: false
            Layout.preferredWidth: 0
            Layout.preferredHeight: 0
        }
        Shortcut {
            sequences: [StandardKey.Copy]
            enabled: page.visible && page.showingFrames && Bridge.model.selectedCount > 0
            onActivated: page.copySelectedFrames()
        }

        ScrollView {
            id: activityScroll
            objectName: "activityView"
            visible: !page.showingFrames
            Layout.fillWidth: true
            Layout.fillHeight: true

            TextArea {
                id: activityLog
                objectName: "activityLog"
                readOnly: true
                wrapMode: TextArea.WordWrap
                font.pixelSize: Theme.fontCaption
                color: Theme.text
                background: Rectangle {
                    radius: Theme.radius
                    color: Theme.surface
                }
                text: qsTr("Ready.")
            }
        }

        ColumnLayout {
            objectName: "frameView"
            visible: page.showingFrames
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.spacing

            Flow {
                objectName: "frameTools"
                visible: Bridge.model.selectedCount === 0
                Layout.fillWidth: true
                spacing: Theme.spacing

                ThemedButton {
                    objectName: "pauseFrames"
                    text: Bridge.logPaused ? qsTr("Resume") : qsTr("Pause")
                    checkable: true
                    checked: Bridge.logPaused
                    enabled: Bridge.connected
                    onClicked: Bridge.logPaused = !Bridge.logPaused
                }
                ThemedButton {
                    objectName: "clearFrames"
                    text: qsTr("Clear")
                    enabled: Bridge.frameCount > 0
                    onClicked: Bridge.clearFrames()
                }
                ThemedButton {
                    objectName: "exportFrames"
                    text: qsTr("Export CSV")
                    enabled: Bridge.model.heldCount > 0
                    onClicked: exportDialog.open()
                }
            }
            Label {
                textFormat: Text.PlainText
                objectName: "exportWords"
                visible: Bridge.model.heldCount > 0 || page.exportNote !== ""
                Layout.fillWidth: true
                Layout.preferredWidth: 0
                wrapMode: Text.WordWrap
                text: page.exportNote !== ""
                      ? page.exportNote
                      : qsTr("Export CSV leaves identification replies out; Copy copies the rows as they are.")
                color: page.exportFailed ? Theme.danger : Theme.textDim
                font.pixelSize: Theme.fontCaption
            }
            DocumentSaveDialog {
                id: exportDialog
                objectName: "frameExportDialog"
                title: qsTr("Export the frames as CSV")
                defaultSuffix: "csv"
                nameFilters: [qsTr("CSV files (*.csv)"), qsTr("All files (*)")]
                currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
                onAccepted: page.exportFramesTo(exportDialog.selectedFile)
                onFailed: words => { page.exportFailed = true; page.exportNote = words }
            }
            Flow {
                objectName: "selectionBar"
                visible: Bridge.model.selectedCount > 0
                Layout.fillWidth: true
                spacing: Theme.spacing

                Label {
                    textFormat: Text.PlainText
                    objectName: "selectedLabel"
                    height: Theme.controlHeight
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("%1 selected").arg(Bridge.model.selectedCount)
                    color: Theme.textDim
                    font.pixelSize: Theme.fontCaption
                }
                ThemedButton {
                    objectName: "copyFrames"
                    enabled: Bridge.model.selectedCount > 0
                    text: qsTr("Copy")
                    onClicked: page.copySelectedFrames()
                }
                ThemedButton {
                    objectName: "selectNone"
                    enabled: Bridge.model.selectedCount > 0
                    text: qsTr("Select none")
                    onClicked: Bridge.model.clearSelection()
                }
            }

            Flow {
                Layout.fillWidth: true
                spacing: Theme.spacing

                SegmentRow {
                    SegmentButton {
                        tapHeight: page.touchMin
                        objectName: "table_frames"
                        text: qsTr("Frames")
                        selected: !page.byId
                        onClicked: page.byId = false
                    }
                    SegmentButton {
                        tapHeight: page.touchMin
                        objectName: "table_byId"
                        text: qsTr("By ID")
                        selected: page.byId
                        onClicked: page.showById()
                    }
                }
                ThemedButton {
                    objectName: "filterToggle"
                    text: Bridge.model.filterTerms > 0
                          ? qsTr("Filter (%1)").arg(Bridge.model.filterTerms)
                          : qsTr("Filter")
                    checkable: true
                    checked: page.filterOpen
                    onClicked: page.filterOpen = !page.filterOpen
                }
            }

            FrameFilterPanel {
                id: filterPanel
                visible: page.filterOpen
                frames: Bridge.model
            }

            Flow {
                Layout.fillWidth: true
                spacing: Theme.spacing

                Label {
                    textFormat: Text.PlainText
                    objectName: "frameStatus"
                    width: Math.min(implicitWidth, parent.width)
                    wrapMode: Text.Wrap
                    text: !Bridge.connected ? qsTr("Idle")
                        : Bridge.logPaused && Bridge.recordingActive
                          ? qsTr("Paused: %1 frames received. The table holds still; the recording keeps every frame")
                                .arg(Bridge.frameCount)
                        : Bridge.logPaused
                          ? qsTr("Paused: %1 frames received. The table holds still and leaves new frames out")
                                .arg(Bridge.frameCount)
                        : qsTr("Logging: %1 frames").arg(Bridge.frameCount)
                    color: !Bridge.connected ? Theme.textDim
                         : Bridge.logPaused ? Theme.warning
                         : Theme.success
                    font.pixelSize: Theme.fontCaption
                }

                Label {
                    textFormat: Text.PlainText
                    objectName: "filterStatus"
                    visible: Bridge.model.filterTerms > 0
                    width: Math.min(implicitWidth, parent.width)
                    wrapMode: Text.Wrap
                    text: qsTr("Showing %1 of %2").arg(Bridge.model.count).arg(Bridge.model.heldCount)
                    color: Theme.textDim
                    font.pixelSize: Theme.fontCaption
                }

                Label {
                    textFormat: Text.PlainText
                    width: Math.min(implicitWidth, parent.width)
                    wrapMode: Text.Wrap
                    text: qsTr("%1 dropped").arg(Bridge.droppedFrames)
                    color: Theme.danger
                    font.pixelSize: Theme.fontCaption
                    visible: Bridge.droppedFrames > 0
                }

                Label {
                    textFormat: Text.PlainText
                    width: Math.min(implicitWidth, parent.width)
                    wrapMode: Text.Wrap
                    objectName: "overflowLabel"
                    text: qsTr("%1 after a loss at the adapter")
                        .arg(Bridge.overflowFrames)
                    color: Theme.warning
                    font.pixelSize: Theme.fontCaption
                    visible: Bridge.overflowFrames > 0
                }

                Label {
                    textFormat: Text.PlainText
                    text: qsTr("notify %1 · batch %2")
                        .arg(Bridge.guiNotifyCount)
                        .arg(Bridge.signalBatchCount)
                    color: Theme.textDim
                    font.pixelSize: Theme.fontCaption
                    visible: Bridge.frameCount > 0 && page.width >= 600
                }

            }

            FrameTable {
                visible: !page.byId
                frames: Bridge.model          // the bridge's FrameListModel
                emptyText: !Bridge.connected && Bridge.model.heldCount === 0
                           ? qsTr("No session: connect one from Settings")
                         : Bridge.model.heldCount > 0 ? qsTr("No frame the filter shows")
                         : Bridge.logPaused ? qsTr("Paused")
                         : qsTr("Waiting for frames…")
                onRowClicked: (index, modifiers, timestampUs) => {
                    if (modifiers & Qt.ShiftModifier)
                        Bridge.model.selectThrough(index)
                    else
                        Bridge.model.toggleSelected(index)
                }
            }

            FrameIdList {
                id: idTable
                visible: page.byId
                ids: Bridge.frameIds
                refreshing: page.visible && page.showingFrames && page.byId
                emptyText: Bridge.model.heldCount > 0 ? qsTr("No frame the filter shows")
                                                      : qsTr("No frames yet")
                onIdTapped: (id, extended) => page.showIdFrames(id, extended)
            }
        }
    }
}
