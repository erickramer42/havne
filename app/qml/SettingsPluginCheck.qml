
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    objectName: "pluginCheck"
    required property var entry
    required property bool open

    property var report: null
    readonly property int signalsShown: 20
    readonly property string sha: root.entry.sha256

    function run() {
        root.report = Bridge.checkPlugin(root.sha)
    }
    function list(name) {
        return root.report !== null && root.report.ok ? root.report[name] : []
    }

    onOpenChanged: {
        if (!root.open)
            root.report = null
    }
    onShaChanged: root.report = null

    visible: root.open && root.report !== null
    Layout.fillWidth: true
    spacing: Theme.spacing / 2

    Label {
        textFormat: Text.PlainText
        objectName: "checkRefused"
        visible: root.report !== null && !root.report.ok
        text: root.report !== null ? root.report.words : ""
        color: Theme.warning
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    Label {
        textFormat: Text.PlainText
        objectName: "checkNothing"
        visible: root.report !== null && root.report.ok && root.report.nothingToFix
        text: qsTr("Nothing to fix")
        color: Theme.text
        font.bold: true
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Label {
        textFormat: Text.PlainText
        visible: root.list("pages").length > 0
        text: qsTr("Pages that fail:")
        color: Theme.text
        font.bold: true
    }
    Repeater {
        objectName: "checkPages"
        model: root.list("pages")
        Label {
            textFormat: Text.PlainText
            required property var modelData
            text: modelData.text
            color: Theme.warning
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }

    Label {
        textFormat: Text.PlainText
        visible: root.list("requiresCore").length > 0
        text: qsTr("Its requires.core is too old:")
        color: Theme.text
        font.bold: true
    }
    Repeater {
        objectName: "checkRequires"
        model: root.list("requiresCore")
        Label {
            textFormat: Text.PlainText
            required property var modelData
            text: modelData.text
            color: Theme.warning
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }

    Label {
        textFormat: Text.PlainText
        visible: root.list("noGauge").length > 0
        text: qsTr("Signals with no gauge range:")
        color: Theme.text
        font.bold: true
    }
    Repeater {
        objectName: "checkNoGauge"
        model: root.list("noGauge").slice(0, root.signalsShown)
        Label {
            textFormat: Text.PlainText
            required property var modelData
            text: modelData.text
            color: Theme.textDim
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }
    Label {
        textFormat: Text.PlainText
        objectName: "checkNoGaugeMore"
        readonly property int more: root.list("noGauge").length - root.signalsShown
        visible: more > 0
        text: qsTr("and %1 more").arg(more)
        color: Theme.textDim
    }

    Label {
        textFormat: Text.PlainText
        visible: root.list("variants").length > 0
        text: qsTr("Licenses:")
        color: Theme.text
        font.bold: true
    }
    Repeater {
        objectName: "checkVariants"
        model: root.list("variants")
        Label {
            textFormat: Text.PlainText
            required property var modelData
            text: modelData.text
            color: modelData.shareAlike ? Theme.warning : Theme.textDim
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }

    Label {
        textFormat: Text.PlainText
        objectName: "checkConversation"
        visible: text !== ""
        text: root.report !== null && root.report.ok ? root.report.conversation : ""
        color: Theme.textDim
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
    Repeater {
        objectName: "checkPlans"
        model: root.list("plans")
        Label {
            textFormat: Text.PlainText
            required property var modelData
            text: modelData
            color: Theme.textDim
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }

    Label {
        textFormat: Text.PlainText
        objectName: "checkFixtures"
        visible: root.report !== null && root.report.ok
        text: root.report !== null && root.report.ok ? root.report.fixtures : ""
        color: Theme.textDim
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }
}
