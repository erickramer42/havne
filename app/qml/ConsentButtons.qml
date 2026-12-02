// File/layer: app/qml/ConsentButtons.qml | Qt6 Quick, UI layer
// Testing: QML: QmlTest.consent, QmlTest.phone_* (test_qml)
// The consent's last words and its two buttons: what Allow does, what
// Decline leaves, Decline and Allow side by side (the consent words,
// sections 1 and 3)

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    // The consent screen's map (Bridge.consent.ask)
    required property var ask
    readonly property bool again: (ask.changed ?? ({})).version !== undefined
    readonly property bool review: ask.review === true
    readonly property bool reading: ask.reading === true
    // A short window drops the two notes the buttons stand without
    readonly property bool notes: !Theme.shortLayout
    readonly property alias declineButton: decline
    signal allowChosen()
    signal declineChosen()

    Layout.fillWidth: true
    spacing: Theme.spacing

    Label {
        textFormat: Text.PlainText
        objectName: "consentAllowLine"
        visible: root.notes && !root.reading
        text: root.ask.allow ?? ""
        color: Theme.text
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }
    Label {
        textFormat: Text.PlainText
        objectName: "consentDeclineLine"
        visible: !root.reading
        text: root.review ? qsTr("If you decline, nothing changes. Connecting with this plugin asks again.")
                          : qsTr("If you decline, Havne still reads with this plugin's signals. It sends nothing else.")
        color: Theme.text
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }
    // Decline is the default: it holds the focus, and Escape is Decline.
    // Neither is the page's primary, so the screen doesn't steer
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.spacing
        ThemedButton {
            id: decline
            objectName: "consentDecline"
            text: root.reading ? qsTr("Close") : qsTr("Decline")
            focus: true
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            Layout.minimumHeight: Theme.touchTarget
            onClicked: root.declineChosen()
        }
        ThemedButton {
            objectName: "consentAllow"
            visible: !root.reading
            text: root.again ? qsTr("Allow this version") : qsTr("Allow")
            Layout.fillWidth: true
            Layout.preferredWidth: 0
            Layout.minimumHeight: Theme.touchTarget
            onClicked: root.allowChosen()
        }
    }
    Label {
        textFormat: Text.PlainText
        objectName: "consentWithdrawLine"
        visible: root.notes && !root.review
        text: qsTr("You can withdraw this in Settings, under Plugins.")
        color: Theme.textDim
        font.pixelSize: Theme.fontCaption
        wrapMode: Text.Wrap
        Layout.fillWidth: true
        Layout.minimumWidth: 0
    }
}
