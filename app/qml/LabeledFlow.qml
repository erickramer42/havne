
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Flow {
    property alias label: caption.text
    Layout.fillWidth: true
    spacing: Theme.spacing

    Label {
        textFormat: Text.PlainText
        id: caption
        visible: text !== ""
        color: Theme.textDim
        topPadding: 8
    }
}
