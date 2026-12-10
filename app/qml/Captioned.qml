
import QtQuick
import QtQuick.Controls

Column {
    property alias caption: captionText.text
    spacing: 2
    Label {
        textFormat: Text.PlainText
        id: captionText
        color: Theme.textDim
    }
}
