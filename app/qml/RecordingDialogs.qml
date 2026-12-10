
import QtQuick
import QtCore

pragma ComponentBehavior: Bound

Item {
    id: root
    required property RecordingsPage host
    visible: false
    property alias importDialog: importDialog
    property alias mapDialog: mapDialog
    property alias reportDialog: reportDialog
    DocumentOpenDialog {
        id: importDialog
        objectName: "importDialog"
        title: qsTr("Import a log")
        nameFilters: [qsTr("Logs (*.csv *.log *.txt)"), qsTr("All files (*)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: root.host.openPart.chooseImportFile(root.importDialog.selectedFile, root.importDialog.selectedName)
        onFailed: words => root.host.openPart.importPickFailed(words)
    }
    DocumentOpenDialog {
        id: mapDialog
        objectName: "mapDialog"
        title: qsTr("The logger's column map")
        nameFilters: [qsTr("Column maps (*.json)"), qsTr("All files (*)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        onAccepted: root.host.openPart.chooseImportMap(root.mapDialog.selectedFile, root.mapDialog.selectedName)
        onFailed: words => root.host.openPart.importPickFailed(words)
    }

    DocumentSaveDialog {
        id: reportDialog
        objectName: "reportDialog"
        title: qsTr("Save the health report")
        defaultSuffix: "txt"
        nameFilters: [qsTr("Text (*.txt)"), qsTr("JSON (*.json)")]
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        currentFile: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
                     + "/health-report.txt"
        onAccepted: root.host.reportPart.saveReportTo(root.reportDialog.selectedFile,
                                      root.reportDialog.selectedNameFilter.index)
        onFailed: words => { root.host.reportFailed = true; root.host.reportNote = qsTr("Report not saved: %1").arg(words) }
    }
}
