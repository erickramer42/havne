
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

pragma ComponentBehavior: Bound

ColumnLayout {
    id: list
    property var pages: []
    property string current: ""
    property string logSummary: ""
    property bool stacked: false
    signal chosen(string key)
    spacing: 0

    function rowFor(key) {
        for (let i = 0; i < rows.count; ++i) {
            const r = rows.itemAt(i)
            if (r && r.objectName === "settingsRow_" + key)
                return r
        }
        return null
    }

    Repeater {
        id: rows
        model: list.pages
        ThemedButton {
            id: row
            required property var modelData
            objectName: "settingsRow_" + modelData.key
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(Theme.touchTarget,
                                             list.stacked ? stackedContent.implicitHeight + 16 : 0)
            checkable: true
            checked: list.current === modelData.key
            Accessible.name: modelData.title
            onClicked: list.chosen(modelData.key)
            contentItem: GridLayout {
                id: stackedContent
                columns: list.stacked ? 1 : 2
                columnSpacing: 10
                rowSpacing: 2
                Label {
                    textFormat: Text.PlainText
                    text: row.modelData.title
                    color: Theme.text
                    font.pixelSize: Theme.fontEmphasis
                    font.weight: Font.DemiBold
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "settingsRowSummary"
                    visible: row.width >= 200
                    text: row.modelData.key === "log" ? list.logSummary : row.modelData.summary
                    color: row.modelData.warn === true ? Theme.danger : Theme.textDim
                    wrapMode: list.stacked ? Text.WordWrap : Text.NoWrap
                    maximumLineCount: list.stacked ? 2 : 1
                    elide: Text.ElideRight
                    horizontalAlignment: list.stacked ? Text.AlignLeft : Text.AlignRight
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                }
            }
        }
    }
}
