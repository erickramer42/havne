
import QtQuick
import QtQuick.Controls

MenuItem {
    id: item

    contentItem: Text {
        leftPadding: item.checkable ? item.indicator.width + item.spacing : 0
        text: item.text
        textFormat: Text.PlainText
        font: item.font
        color: item.palette.text
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
}
