
import QtQuick

pragma ComponentBehavior: Bound

Item {
    id: strip
    objectName: "dashPageStrip"

    property var pages: []
    property int current: 0
    property bool editing: false
    property bool canAddPage: false
    property real hairlineWidth: 1

    signal pageChosen(int index)
    signal addRequested()
    signal renamed(int index, string name)

    property int renaming: -1
    onEditingChanged: {
        if (!editing)
            renaming = -1
    }

    readonly property real tabHeight: Math.max(36, Theme.touchTarget)
    implicitHeight: tabHeight

    function nameOf(i) {
        const p = pages[i]
        return p && p.name ? p.name : qsTr("Page %1").arg(i + 1)
    }
    function tab(i) { return tabs.itemAt(i) as Item }
    function holdsFocus() {
        for (let p = Window.activeFocusItem; p; p = p.parent) {
            if (p === strip)
                return true
        }
        return false
    }
    function focusTab(i) {
        const t = tab(i)
        if (t)
            t.forceActiveFocus()
    }
    function ensureVisible(i) {
        const t = tab(i)
        if (!t || view.width <= 0)
            return
        const most = Math.max(0, view.contentWidth - view.width)
        let x = view.contentX
        if (t.x < x)
            x = t.x
        else if (t.x + t.width > x + view.width)
            x = t.x + t.width - view.width
        x = Math.max(0, Math.min(most, x))
        if (x === view.contentX)
            return
        slide.to = x
        slide.restart()
    }
    onCurrentChanged: follow.restart()
    onWidthChanged: follow.restart()
    onPagesChanged: follow.restart()
    Timer {
        id: follow
        interval: 0
        onTriggered: strip.ensureVisible(strip.current)
    }

    Flickable {
        id: view
        objectName: "dashPageStripView"
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: parent.height + strip.hairlineWidth
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: row.width
        contentHeight: height
        onContentWidthChanged: follow.restart()

        NumberAnimation {
            id: slide
            target: view
            property: "contentX"
            duration: 120
            easing.type: Easing.OutCubic
        }

        WheelHandler {
            objectName: "dashPageStripWheel"
            target: null
            onWheel: (event) => {
                const d = event.angleDelta.x !== 0 ? event.angleDelta.x : event.angleDelta.y
                const most = Math.max(0, view.contentWidth - view.width)
                slide.stop()
                view.contentX = Math.max(0, Math.min(most, view.contentX - d / 120 * 48))
            }
        }

        Row {
            id: row
            Repeater {
                id: tabs
                model: strip.pages.length
                ThemedButton {
                    id: tabButton
                    required property int index
                    objectName: "dashPageTab_" + index
                    checkable: true
                    checked: index === strip.current
                    text: strip.nameOf(index)
                    Accessible.name: text
                    width: Math.max(strip.renaming === index ? 120 : 64, Math.min(220, label.implicitWidth + 32))
                    height: strip.tabHeight
                    leftPadding: 16
                    rightPadding: 16
                    onClicked: strip.pageChosen(index)
                    onDoubleClicked: {
                        if (strip.editing)
                            strip.renaming = index
                    }

                    ThemedTextField {
                        id: renameField
                        objectName: "dashPageRename_" + tabButton.index
                        anchors.fill: parent
                        visible: strip.editing && strip.renaming === tabButton.index
                        maximumLength: DashboardBook.maxLabel
                        Accessible.name: qsTr("This page's name")
                        property bool finished: false
                        onVisibleChanged: {
                            if (visible) {
                                finished = false
                                text = tabButton.text
                                forceActiveFocus()
                                selectAll()
                            }
                        }
                        onEditingFinished: {
                            if (finished)
                                return
                            finished = true
                            strip.renaming = -1
                            strip.renamed(tabButton.index, text)
                        }
                        Keys.onEscapePressed: {
                            finished = true
                            strip.renaming = -1
                        }
                    }

                    background: Item {
                        Item {
                            objectName: "tabSheet"
                            visible: tabButton.checked
                            width: parent.width
                            height: parent.height + strip.hairlineWidth
                            clip: true
                            Rectangle {
                                width: parent.width
                                height: parent.height + Theme.radiusCard + strip.hairlineWidth
                                color: Theme.surface
                                radius: Theme.radiusCard
                                border.color: Theme.hairline
                                border.width: strip.hairlineWidth
                            }
                        }
                        Rectangle {
                            anchors.fill: parent
                            visible: tabButton.visualFocus
                            color: "transparent"
                            radius: Theme.radius
                            border.color: Theme.text
                            border.width: 2
                        }
                    }
                    contentItem: Text {
                        textFormat: Text.PlainText
                        id: label
                        text: tabButton.text
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        wrapMode: Text.NoWrap
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: Theme.fontBody
                        font.weight: tabButton.checked ? Font.DemiBold : Font.Normal
                        color: tabButton.checked || tabButton.hovered ? Theme.text : Theme.textDim
                    }
                }
            }
            ThemedButton {
                objectName: "dashPageAdd"
                visible: strip.editing
                enabled: strip.canAddPage
                flat: true
                width: Math.max(48, implicitWidth)
                height: strip.tabHeight
                text: qsTr("+ Page")
                Accessible.name: qsTr("Add a page")
                onClicked: strip.addRequested()
            }
        }
    }
}
