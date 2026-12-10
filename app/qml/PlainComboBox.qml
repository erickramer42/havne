
import QtQuick
import QtQuick.Controls

ComboBox {
    id: control

    // qmllint disable unqualified
    delegate: ItemDelegate {
        id: row
        required property var modelData
        required property int index
        width: ListView.view ? ListView.view.width : control.width
        font.weight: control.currentIndex === row.index ? Font.DemiBold : Font.Normal
        highlighted: control.highlightedIndex === row.index
        hoverEnabled: control.hoverEnabled
        readonly property string rowText: control.textRole
                                          ? (Array.isArray(control.model) ? row.modelData[control.textRole]
                                                                          : (row.modelData?.[control.textRole] ?? ""))
                                          : String(row.modelData)
        text: row.rowText
        contentItem: Text {
            text: row.rowText
            textFormat: Text.PlainText
            font: row.font
            color: row.highlighted ? control.palette.highlightedText : control.palette.text
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
    }

    // qmllint enable unqualified

    contentItem: Text {
        leftPadding: control.mirrored ? 1 : 12
        rightPadding: control.mirrored ? 12 : 1
        text: control.displayText
        textFormat: Text.PlainText
        font: control.font
        color: control.palette.buttonText
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
    }
}
