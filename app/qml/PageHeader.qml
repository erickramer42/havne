
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

RowLayout {
    id: header
    property string title: ""
    property bool titleShrinks: false

    Layout.fillWidth: true
    spacing: 10

    Label {
        textFormat: Text.PlainText
        visible: header.title !== ""
        Layout.fillWidth: header.titleShrinks
        Layout.maximumWidth: header.titleShrinks ? Math.ceil(implicitWidth)
                                                 : Number.POSITIVE_INFINITY
        elide: header.titleShrinks ? Text.ElideRight : Text.ElideNone
        text: header.title
        font.pixelSize: Theme.fontTitle
        font.weight: Font.DemiBold
        color: Theme.text
    }
}
