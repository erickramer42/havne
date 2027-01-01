
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: topBar
    required property DashboardPage host
    readonly property Loader stripLoader: stripHost
    visible: !topBar.host.drivePart.driving
    z: 1
    x: topBar.host.margin
    y: topBar.host.topGap
    width: Math.max(0, topBar.host.width - 2 * topBar.host.margin
                       - (topBar.host.sideTools ? topBar.host.sideToolsWidth : 0))
    spacing: topBar.host.gap / 2

    Item {
        id: headerHolder
        Layout.fillWidth: true
        Layout.preferredHeight: topBar.host.sideTools ? 0 : header.implicitHeight
        visible: !topBar.host.sideTools
    }
    GridLayout {
        id: header
        objectName: "dashToolRow"
        readonly property bool side: topBar.host.sideTools
        parent: side ? topBar.host.toolSlot : headerHolder
        width: parent ? parent.width : 0
        columns: side ? 2 : 99
        columnSpacing: side ? 0 : topBar.host.phoneForm ? 8 : 10
        rowSpacing: 4
        readonly property real touchMin: Theme.touchTarget

        Label {
            textFormat: Text.PlainText
            visible: !topBar.host.phoneForm
            Layout.fillWidth: true
            Layout.maximumWidth: Math.ceil(implicitWidth)
            elide: Text.ElideRight
            text: qsTr("Dashboard")
            font.pixelSize: Theme.fontTitle
            font.weight: Font.DemiBold
            color: Theme.text
        }
        Loader {
            objectName: "linkInRow"
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            active: !topBar.host.phoneForm
            visible: active
            sourceComponent: linkState
        }
        ThemedButton {
            id: driveButton
            objectName: "dashDrive"
            flat: true
            compact: true
            Layout.minimumWidth: Theme.touchTarget
            Layout.columnSpan: header.side ? 2 : 1
            Layout.fillWidth: header.side
            visible: topBar.host.phoneForm
            enabled: Bridge.connected && !topBar.host.editing
            text: !Bridge.connected ? qsTr("Connect first")
                : topBar.host.drivePart.driving ? qsTr("Exit drive") : qsTr("Drive")
            Accessible.name: !Bridge.connected ? qsTr("Connect first: a session shows the gauges full screen")
                           : topBar.host.drivePart.driving ? qsTr("Exit drive: leave the full-screen gauges")
                                          : qsTr("Drive: show the gauges full screen")
            onClicked: topBar.host.drivePart.driving ? topBar.host.drivePart.leaveDrive(true) : topBar.host.drivePart.enterDrive()
        }
        Item {
            objectName: "toolRowStart"
            Layout.fillWidth: true
            visible: topBar.host.phoneForm && !header.side
        }
        readonly property real toolsWidth: {
            let ahead = 0
            for (const item of children) {
                if (item === resetPeaksButton)
                    break
                if (item.visible)
                    ahead += columnSpacing + (item === driveButton ? Math.ceil(item.implicitWidth) : 0)
            }
            return ahead + Math.ceil(resetPeaksButton.implicitWidth) + columnSpacing
                + Math.ceil(editButton.implicitWidth)
                + (nightLoader.active ? columnSpacing + Math.ceil(nightLoader.implicitWidth) : 0)
        }
        readonly property bool holdsResetPeaks: side
            || topBar.width >= Math.max(topBar.host.toolRowFull, toolsWidth)
        ThemedButton {
            id: resetPeaksButton
            objectName: "resetPeaks"
            flat: true
            compact: topBar.host.compact || topBar.host.phoneForm
            Layout.columnSpan: header.side ? 2 : 1
            Layout.fillWidth: header.side
            visible: header.holdsResetPeaks
            text: qsTr("Reset peaks")
            onClicked: topBar.host.resetPeaks()
        }
        ThemedButton {
            id: editButton
            objectName: "dashEdit"
            compact: topBar.host.compact || topBar.host.phoneForm
            horizontalPadding: header.side ? 10 : topBar.host.phoneForm ? 18 : (compact ? 6 : 8)
            Layout.fillWidth: header.side
            visible: !topBar.host.editing && !topBar.host.drivePart.driving
            text: qsTr("Edit")
            onClicked: topBar.host.startEditing()
        }
        Loader {
            id: nightLoader
            objectName: "toolRowNight"
            Layout.fillWidth: header.side
            active: topBar.host.phoneForm
            visible: active
            sourceComponent: topBar.host.nightSwitch
        }
    }

    LogNotice { name: "dashLogNotice" }

    RowLayout {
        objectName: "dashEditBar"
        readonly property real touchMin: Theme.touchTarget
        Layout.fillWidth: true
        visible: topBar.host.editing
        spacing: topBar.host.form === "phone" ? 4 : 8
        ThemedButton {
            objectName: "dashUndo"
            flat: true
            enabled: topBar.host.historyPart.canUndo
            text: qsTr("Undo")
            Accessible.name: topBar.host.historyPart.canUndo ? qsTr("Undo: %1").arg(topBar.host.historyPart.undoWords) : qsTr("Undo")
            onClicked: topBar.host.historyPart.undo()
        }
        ThemedButton {
            objectName: "dashRedo"
            flat: true
            enabled: topBar.host.historyPart.canRedo
            text: qsTr("Redo")
            Accessible.name: topBar.host.historyPart.canRedo ? qsTr("Redo: %1").arg(topBar.host.historyPart.redoWords) : qsTr("Redo")
            onClicked: topBar.host.historyPart.redo()
        }
        Item { Layout.fillWidth: true }
        ThemedButton {
            objectName: "dashAdd"
            compact: topBar.host.form === "phone"
            enabled: DashboardEdit.canAddCell(topBar.host.doc, topBar.host.pageIndex)
            text: topBar.host.compact ? qsTr("Add") : qsTr("Add gauge")
            Accessible.name: qsTr("Add a gauge")
            onClicked: topBar.host.addFlowPart.startAdd()
        }
        ThemedButton {
            objectName: "dashMore"
            compact: topBar.host.form === "phone"
            checkable: true
            checked: topBar.host.moreShown
            text: qsTr("Page")
            onClicked: {
                topBar.host.moreShown = !topBar.host.moreShown
                topBar.host.confirmReset = false
                topBar.host.confirmRemovePage = false
                topBar.host.confirmExport = 0
            }
        }
        ThemedButton {
            objectName: "dashDone"
            compact: topBar.host.form === "phone"
            highlighted: true
            text: qsTr("Done")
            onClicked: topBar.host.stopEditing()
        }
    }

    Connections {
        target: topBar.host
        function onPageNameWanted() {
            Qt.callLater(() => {
                pageName.forceActiveFocus()
                pageName.selectAll()
            })
        }
    }

    RowLayout {
        objectName: "dashPhoneRow"
        readonly property real touchMin: Theme.touchTarget
        Layout.fillWidth: true
        visible: topBar.host.phoneSwitchShown
        spacing: 8
        ThemedButton {
            objectName: "dashPhoneSwitch"
            compact: topBar.host.phoneForm
            checkable: true
            checked: topBar.host.phoneEdit
            text: qsTr("Phone layout")
            Accessible.name: qsTr("Edit the phone's layout in a phone-sized frame")
            Accessible.description: qsTr("Switching drops the undo history")
            onClicked: topBar.host.setPhoneEdit(!topBar.host.phoneEdit)
        }
        Label {
            textFormat: Text.PlainText
            objectName: "dashPhoneNote"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredWidth: 0
            wrapMode: Text.WordWrap
            color: Theme.textDim
            font.pixelSize: Theme.fontCaption
            text: topBar.host.phoneEdit
                  ? qsTr("The phone's layout, %1 px wide. A phone may be narrower or wider: the columns hold either way.")
                        .arg(topBar.host.phoneFrameWidth)
                  : qsTr("Edit the phone's layout here, then Export layout writes a file for the phone")
        }
    }

    Label {
        textFormat: Text.PlainText
        objectName: "dashEditHint"
        visible: topBar.host.editing && topBar.host.panel === ""
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textDim
        font.pixelSize: Theme.fontCaption
        text: topBar.host.form === "phone" ? qsTr("Tap a gauge to change it; hold it to move it")
                                    : qsTr("Click a gauge to change it; hold it to move it")
    }

    Flow {
        id: moreRow
        objectName: "dashMoreRow"
        readonly property real touchMin: Theme.touchTarget
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        visible: topBar.host.editing && topBar.host.moreShown && !topBar.host.confirmReset && !topBar.host.confirmRemovePage && topBar.host.confirmReplaceKey === ""
                 && topBar.host.confirmExport === 0 && topBar.host.presetList === ""
        spacing: 8
        ThemedTextField {
            id: pageName
            objectName: "moreRename"
            width: Math.min(220, topBar.width)
            height: Theme.touchTarget
            maximumLength: DashboardBook.maxLabel
            text: topBar.host.pages[topBar.host.pageIndex] ? topBar.host.pages[topBar.host.pageIndex].name : ""
            placeholderText: qsTr("Page name")
            Accessible.name: qsTr("This page's name")
            onEditingFinished: {
                topBar.host.editsPart.renamePage(text)
                text = Qt.binding(() => topBar.host.pages[topBar.host.pageIndex]
                                        ? topBar.host.pages[topBar.host.pageIndex].name : "")
            }
        }
        ThemedButton {
            id: moreAddPage
            objectName: "moreAddPage"
            visible: topBar.host.phoneForm
            enabled: DashboardEdit.canAddPage(topBar.host.doc)
            text: qsTr("Add page")
            Accessible.name: qsTr("Add a page: choose a blank page or a preset")
            onClicked: topBar.host.editsPart.openPresets("add")
        }
        ThemedButton {
            id: moreReplace
            objectName: "moreReplace"
            text: qsTr("Replace this page with...")
            onClicked: topBar.host.editsPart.openPresets("replace")
        }
        ThemedButton {
            id: moreLeft
            objectName: "moreLeft"
            visible: topBar.host.pages.length > 1
            enabled: topBar.host.pageIndex > 0
            text: qsTr("Move page left")
            onClicked: topBar.host.editsPart.movePage(-1)
        }
        ThemedButton {
            id: moreRight
            objectName: "moreRight"
            visible: topBar.host.pages.length > 1
            enabled: topBar.host.pageIndex < topBar.host.pages.length - 1
            text: qsTr("Move page right")
            onClicked: topBar.host.editsPart.movePage(1)
        }
        ThemedButton {
            id: moreRemovePage
            objectName: "moreRemovePage"
            enabled: DashboardEdit.canRemovePage(topBar.host.doc)
            text: qsTr("Remove page")
            onClicked: topBar.host.confirmRemovePage = true
        }
        ThemedButton {
            id: moreExport
            objectName: "moreExport"
            text: qsTr("Export layout")
            onClicked: {
                topBar.host.layoutFilePart.noteLayout("")
                if (!topBar.host.layoutFilePart.askBeforeExport())
                    layoutSaveDialog.open()
            }
        }
        ThemedButton {
            id: moreLoad
            objectName: "moreLoad"
            text: qsTr("Load layout (all pages)")
            Accessible.name: qsTr("Load a layout from a file: it replaces every page")
            onClicked: {
                topBar.host.layoutFilePart.noteLayout("")
                topBar.host.fileAdds = false
                layoutOpenDialog.open()
            }
        }
        Item {
            objectName: "moreResetGap"
            readonly property real used: pageName.width + moreRemovePage.width + moreReplace.width
                + moreRow.spacing * 2
                + moreExport.width + moreLoad.width + 2 * moreRow.spacing
                + (moreAddPage.visible ? moreAddPage.width + moreRow.spacing : 0)
                + (moreLeft.visible ? moreLeft.width + moreRight.width + 2 * moreRow.spacing : 0)
            readonly property real tail: moreReset.width
                + (moreResetPeaks.visible ? moreResetPeaks.width + moreRow.spacing : 0)
            width: Math.max(16, topBar.width - used - tail - 2 * moreRow.spacing)
            height: 1
        }
        ThemedButton {
            id: moreReset
            objectName: "moreReset"
            flat: true
            text: qsTr("Reset all pages")
            Accessible.name: qsTr("Reset all pages: replace this form's pages with the built-in layout")
            onClicked: topBar.host.confirmReset = true
        }
        ThemedButton {
            id: moreResetPeaks
            objectName: "moreResetPeaks"
            flat: true
            visible: !header.holdsResetPeaks
            text: qsTr("Reset peaks")
            onClicked: topBar.host.resetPeaks()
        }
    }
    Label {
        textFormat: Text.PlainText
        objectName: "dashLayoutNote"
        visible: topBar.host.editing && topBar.host.layoutFilePart.layoutNote !== ""
                 && (topBar.host.moreShown || topBar.host.layoutFilePart.layoutNoteBad)
        Layout.fillWidth: true
        Layout.preferredWidth: 0
        wrapMode: Text.WordWrap
        color: topBar.host.layoutFilePart.layoutNoteBad ? Theme.danger : Theme.textDim
        font.pixelSize: Theme.fontCaption
        text: topBar.host.layoutFilePart.layoutNote
    }
    DocumentSaveDialog {
        id: layoutSaveDialog
        objectName: "layoutSaveDialog"
        title: qsTr("Export this layout")
        defaultSuffix: "json"
        nameFilters: [qsTr("Layout files (*.json)"), qsTr("All files (*)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        currentFile: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
                     + "/" + topBar.host.layoutFilePart.layoutFileName()
        onAccepted: topBar.host.layoutFilePart.exportLayoutTo(layoutSaveDialog.selectedFile)
        onFailed: words => topBar.host.layoutFilePart.noteLayout(qsTr("Not saved: %1").arg(words), true)
    }
    DocumentOpenDialog {
        id: layoutOpenDialog
        objectName: "layoutOpenDialog"
        title: qsTr("Load a layout")
        nameFilters: [qsTr("Layout files (*.json)"), qsTr("All files (*)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: {
            const adds = topBar.host.fileAdds
            topBar.host.fileAdds = false
            topBar.host.layoutFilePart.loadLayoutFrom(layoutOpenDialog.selectedFile, adds)
        }
        onRejected: topBar.host.fileAdds = false
        onFailed: words => {
            topBar.host.fileAdds = false
            topBar.host.layoutFilePart.noteLayout(words, true)
        }
    }
    RowLayout {
        objectName: "dashRemovePageConfirm"
        readonly property real touchMin: Theme.touchTarget
        Layout.fillWidth: true
        visible: topBar.host.editing && topBar.host.confirmRemovePage
        spacing: 8
        Label {
            textFormat: Text.PlainText
            objectName: "removePageQuestion"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: qsTr("Remove the page \"%1\" and its gauges?")
                  .arg(topBar.host.pages[topBar.host.pageIndex] ? topBar.host.pages[topBar.host.pageIndex].name : "")
        }
        ThemedButton {
            objectName: "removePageConfirm"
            compact: topBar.host.form === "phone"
            text: qsTr("Remove")
            onClicked: topBar.host.editsPart.removePage()
        }
        ThemedButton {
            objectName: "removePageKeep"
            compact: topBar.host.form === "phone"
            text: qsTr("Keep")
            onClicked: topBar.host.confirmRemovePage = false
        }
    }
    Flow {
        id: presetFlow
        objectName: "dashPresetList"
        readonly property real touchMin: Theme.touchTarget
        readonly property bool adding: topBar.host.presetList === "add"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        Layout.maximumWidth: topBar.width
        visible: topBar.host.editing && topBar.host.presetList !== ""
        spacing: 8
        ThemedButton {
            objectName: "preset_blank"
            compact: topBar.host.form === "phone"
            visible: presetFlow.adding
            enabled: DashboardEdit.canAddPage(topBar.host.doc)
            text: qsTr("Blank page")
            Accessible.name: qsTr("Add a blank page")
            onClicked: topBar.host.editsPart.addBlankPage()
        }
        Repeater {
            model: DashboardBook.presets
            ThemedButton {
                required property var modelData
                objectName: "preset_" + modelData.key
                compact: topBar.host.form === "phone"
                enabled: !presetFlow.adding || DashboardEdit.canAddPage(topBar.host.doc)
                text: modelData.label
                Accessible.name: presetFlow.adding
                    ? qsTr("Add the %1 preset as a new page").arg(modelData.label)
                    : qsTr("Replace this page with the %1 preset").arg(modelData.label)
                onClicked: presetFlow.adding ? topBar.host.editsPart.addPresetPage(modelData.key)
                                             : topBar.host.editsPart.replaceChosen(modelData.key)
            }
        }
        ThemedButton {
            objectName: "preset_file"
            compact: topBar.host.form === "phone"
            visible: presetFlow.adding
            enabled: DashboardEdit.canAddPage(topBar.host.doc)
            text: qsTr("From a file...")
            onClicked: {
                topBar.host.layoutFilePart.noteLayout("")
                topBar.host.fileAdds = true
                layoutOpenDialog.open()
            }
        }
        ThemedButton {
            objectName: "preset_cancel"
            compact: topBar.host.form === "phone"
            flat: true
            text: qsTr("Cancel")
            onClicked: topBar.host.editsPart.closePresets()
        }
    }
    DashPluginPages { host: topBar.host }
    RowLayout {
        objectName: "dashReplaceConfirm"
        readonly property real touchMin: Theme.touchTarget
        Layout.fillWidth: true
        visible: topBar.host.editing && topBar.host.confirmReplaceKey !== ""
        spacing: 8
        Label {
            textFormat: Text.PlainText
            objectName: "replaceQuestion"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: qsTr("Replace the gauges of the page \"%1\" with the %2 preset? They aren't kept.")
                  .arg(topBar.host.pages[topBar.host.pageIndex] ? topBar.host.pages[topBar.host.pageIndex].name : "")
                  .arg(topBar.host.editsPart.presetLabel(topBar.host.confirmReplaceKey))
        }
        ThemedButton {
            objectName: "replaceConfirm"
            compact: topBar.host.form === "phone"
            text: qsTr("Replace")
            onClicked: topBar.host.editsPart.replaceWithPreset(topBar.host.confirmReplaceKey)
        }
        ThemedButton {
            objectName: "replaceKeep"
            compact: topBar.host.form === "phone"
            text: qsTr("Keep")
            onClicked: topBar.host.confirmReplaceKey = ""
        }
    }
    RowLayout {
        objectName: "dashExportConfirm"
        readonly property real touchMin: Theme.touchTarget
        Layout.fillWidth: true
        visible: topBar.host.editing && topBar.host.confirmExport > 0
        spacing: 8
        Label {
            textFormat: Text.PlainText
            objectName: "exportQuestion"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: qsTr("%1. Save anyway?").arg(topBar.host.layoutFilePart.unboundWords(topBar.host.confirmExport))
        }
        ThemedButton {
            objectName: "exportConfirm"
            compact: topBar.host.form === "phone"
            text: qsTr("Save anyway")
            onClicked: {
                topBar.host.confirmExport = 0
                layoutSaveDialog.open()
            }
        }
        ThemedButton {
            objectName: "exportKeep"
            compact: topBar.host.form === "phone"
            text: qsTr("Don't save")
            onClicked: topBar.host.confirmExport = 0
        }
    }
    RowLayout {
        objectName: "dashResetConfirm"
        readonly property real touchMin: Theme.touchTarget
        Layout.fillWidth: true
        visible: topBar.host.editing && topBar.host.confirmReset
        spacing: 8
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: qsTr("Replace all of this form's pages with the built-in layout?")
        }
        ThemedButton {
            objectName: "resetConfirm"
            compact: topBar.host.form === "phone"
            text: qsTr("Reset all")
            onClicked: topBar.host.layoutFilePart.resetForm()
        }
        ThemedButton {
            objectName: "resetKeep"
            compact: topBar.host.form === "phone"
            text: qsTr("Keep")
            onClicked: topBar.host.confirmReset = false
        }
    }

    RowLayout {
        objectName: "dashProblem"
        Layout.fillWidth: true
        visible: (topBar.host.problem === "damaged" || topBar.host.problem === "newer"
                  || topBar.host.problem === "dropped") && !topBar.host.problemDismissed
        Label {
            textFormat: Text.PlainText
            objectName: "dashProblemText"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: topBar.host.problem === "newer"
                  ? qsTr("The saved dashboard was made by a newer version of Havne. "
                         + "This shows the built-in one; the saved one is kept.")
                  : topBar.host.problem === "dropped"
                  ? qsTr("Part of the saved dashboard couldn't be read: %1 left out. "
                         + "The saved text is kept.").arg(topBar.host.droppedWords)
                  : qsTr("The saved dashboard couldn't be read. "
                         + "This shows the built-in one; the saved text is kept.")
        }
        ThemedButton {
            objectName: "dashProblemDismiss"
            compact: true
            text: qsTr("Dismiss")
            onClicked: topBar.host.problemDismissed = true
        }
    }

    Loader {
        id: stripHost
        objectName: "dashPageStripHost"
        Layout.fillWidth: true
        Layout.preferredHeight: item ? (item as DashPageStrip).implicitHeight : 0
        active: !topBar.host.phoneForm
        visible: topBar.host.stripShown
        sourceComponent: Component {
            DashPageStrip {
                pages: topBar.host.pages
                current: topBar.host.pageIndex
                editing: topBar.host.editing
                canAddPage: DashboardEdit.canAddPage(topBar.host.doc)
                hairlineWidth: topBar.host.hairlineWidth
                onPageChosen: (i) => topBar.host.goTo(i)
                onAddRequested: topBar.host.editsPart.openPresets("add")
                onRenamed: (i, name) => {
                    if (i !== topBar.host.pageIndex)
                        topBar.host.goTo(i)
                    topBar.host.editsPart.renamePage(name)
                }
            }
        }
    }

    Component {
        id: linkState
        RowLayout {
            spacing: 10
            Rectangle {
                objectName: "linkDot"
                implicitWidth: 8; implicitHeight: 8   // layout-managed
                radius: 4
                color: Theme.linkColor(Bridge.linkState)
                opacity: linkLabel.opacity
            }
            Label {
                textFormat: Text.PlainText
                id: linkLabel
                objectName: "linkLabel"
                Layout.fillWidth: true
                opacity: width >= 60 ? 1 : 0
                elide: reads !== "" ? Text.ElideRight : Text.ElideMiddle
                readonly property bool roomForAddress: width >= 150
                readonly property string withAddress: qsTr("Live · %1").arg(SessionLabel.address(Bridge.uriLabel))
                readonly property string reads: roomForAddress && addressFit.advanceWidth <= width
                    ? SessionLabel.reads(topBar.host.sessionProfile, topBar.host.profileNames,
                                         Bridge.vehicleLabel) : ""
                TextMetrics { id: addressFit; font: linkLabel.font; text: linkLabel.withAddress }
                text: Bridge.linkState === "ok"
                      ? (roomForAddress ? (reads !== "" ? qsTr("%1 · %2").arg(withAddress).arg(reads)
                                                       : withAddress)
                                        : qsTr("Live"))
                      : Theme.linkLabel(Bridge.linkState)
                font.pixelSize: Theme.fontCaption
                color: Theme.linkColor(Bridge.linkState)
            }
            NightSwitch { objectName: "nightSwitch" }
        }
    }
}
