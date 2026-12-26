
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: root
    objectName: "settingsConsents"
    required property SettingsPage host

    readonly property var allRecords: JSON.parse(JSON.stringify(Bridge.consent.records))
    readonly property var installed: JSON.parse(JSON.stringify(host.picksPart.pluginList))
    readonly property var records: currentRecords(allRecords, installed)
    readonly property var talking: host.picksPart.pluginList.filter(p => p.ok && p.conversation === true)
    property string note: ""

    function currentRecords(all, plugins) {
        return all.filter(r => r.file === true || !plugins.some(p => p.id === r.id)
                               || plugins.some(p => p.id === r.id && p.fingerprint === r.fingerprint))
    }
    function recordOf(plugin) {
        return root.records.find(r => r.fingerprint === plugin.fingerprint) ?? null
    }
    function againOf(plugin) {
        return recordOf(plugin) === null ? "" : Bridge.consent.againWords(plugin.fingerprint, plugin.consentSet ?? 0)
    }
    function allowedRecord(plugin) {
        return againOf(plugin) === "" ? recordOf(plugin) : null
    }
    function stateWords(plugin) {
        const record = allowedRecord(plugin)
        if (record !== null)
            return qsTr("Allowed for %1").arg(record.version)
        const again = againOf(plugin)
        return again !== "" ? qsTr("Asks again at the next connect: %1").arg(again)
                            : qsTr("Not allowed. Reads signals only.")
    }
    property string withdrawing: ""
    function withdrawnWords() {
        const live = Bridge.connected && Bridge.consent.conversations.length > 0
                     && root.talking.some(p => p.fingerprint === root.withdrawing)
        return live ? qsTr("Consent withdrawn. The session open now keeps talking until it ends; "
                           + "the next connect asks again.")
                    : qsTr("Consent withdrawn.")
    }
    function givenOn(record) {
        return new Date(record.givenMs).toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }

    visible: talking.length > 0 || records.length > 0
    Layout.fillWidth: true
    spacing: Theme.spacing

    onVisibleChanged: if (visible) Bridge.consent.refresh()
    Component.onCompleted: Bridge.consent.refresh()

    onTalkingChanged: note = ""
    Timer {
        id: noteTimer
        interval: 8000
        onTriggered: root.note = ""
    }
    Connections {
        target: Bridge.consent
        function onGiven(ok, words) {
            root.note = ok ? qsTr("Consent saved.") : qsTr("Consent not saved: %1").arg(words)
            noteTimer.restart()
        }
        function onWithdrawn(ok, words) {
            root.note = ok ? root.withdrawnWords() : qsTr("Consent not withdrawn: %1").arg(words)
            root.withdrawing = ""
            noteTimer.restart()
        }
    }

    Label {
        textFormat: Text.PlainText
        text: qsTr("Plugins")
        font.pixelSize: Theme.fontEmphasis
        font.weight: Font.DemiBold
        color: Theme.text
        Layout.fillWidth: true
    }
    Label {
        textFormat: Text.PlainText
        objectName: "consentsNote"
        visible: text !== ""
        text: root.note
        color: Theme.textDim
        wrapMode: Text.Wrap
        Layout.fillWidth: true
    }

    Repeater {
        model: root.talking
        RowLayout {
            id: pluginRow
            required property var modelData
            required property int index
            objectName: "consentPlugin_" + index
            Layout.fillWidth: true
            spacing: Theme.spacing
            readonly property bool allowed: root.allowedRecord(modelData) !== null

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    textFormat: Text.PlainText
                    text: pluginRow.modelData.name + " " + pluginRow.modelData.version
                    color: Theme.text
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "consentPluginState"
                    text: root.stateWords(pluginRow.modelData)
                    color: pluginRow.allowed ? Theme.text : Theme.textDim
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
            }
            ThemedButton {
                objectName: "consentReview"
                visible: pluginRow.modelData.publisher !== ""
                compact: true
                Layout.minimumWidth: Theme.touchTarget
                text: pluginRow.allowed ? qsTr("Terms…") : qsTr("Review…")
                enabled: !Bridge.consent.busy && !Bridge.connecting
                Accessible.name: pluginRow.allowed ? qsTr("Terms of %1").arg(pluginRow.modelData.name)
                                                   : qsTr("Review %1").arg(pluginRow.modelData.name)
                onClicked: root.host.reviewRequested(pluginRow.modelData.sha256)
            }
        }
    }

    Repeater {
        model: root.records
        RowLayout {
            id: recordRow
            required property var modelData
            required property int index
            objectName: "consentRecord_" + index
            Layout.fillWidth: true
            spacing: Theme.spacing

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                Label {
                    textFormat: Text.PlainText
                    text: recordRow.modelData.file ? recordRow.modelData.name : recordRow.modelData.id + " " + recordRow.modelData.version
                    color: Theme.text
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "consentRecordWords"
                    text: (recordRow.modelData.file ? qsTr("Own file, allowed %1").arg(root.givenOn(recordRow.modelData))
                                    : qsTr("%1, allowed %2").arg(recordRow.modelData.publisher).arg(root.givenOn(recordRow.modelData)))
                          + qsTr(", fingerprint %1").arg(recordRow.modelData.fingerprintShort.toUpperCase())
                    color: Theme.textDim
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                }
            }
            ThemedButton {
                objectName: "consentWithdraw"
                flat: true
                compact: true
                Layout.minimumWidth: Theme.touchTarget
                text: qsTr("Withdraw")
                enabled: !Bridge.consent.busy
                Accessible.name: (recordRow.modelData.file ? qsTr("Withdraw consent for %1").arg(recordRow.modelData.name)
                                                           : qsTr("Withdraw consent for %1 %2").arg(recordRow.modelData.id).arg(recordRow.modelData.version))
                                 + qsTr(", fingerprint %1").arg(recordRow.modelData.fingerprintShort.toUpperCase())
                onClicked: {
                    root.withdrawing = recordRow.modelData.fingerprint
                    Bridge.consent.withdraw(recordRow.modelData.id, recordRow.modelData.fingerprint)
                }
            }
        }
    }
}
