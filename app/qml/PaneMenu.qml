import QtQuick
import QtQuick.Controls

pragma ComponentBehavior: Bound

Menu {
    id: menu
    objectName: "paneMenu"
    required property var panes
    Instantiator {
        model: menu.panes.host.paneMenuItems
        delegate: PlainMenuItem {
            required property var modelData
            objectName: "paneChoice_" + (modelData.key === "" ? "unit" : modelData.key === "new" ? "new" : modelData.key)
            text: modelData.text
            checkable: modelData.key !== "more" && modelData.key !== "fewer"
            checked: modelData.checked
            onTriggered: menu.panes.choosePane(modelData.key)
        }
        onObjectAdded: (index, object) => menu.insertItem(index, object)
        onObjectRemoved: (index, object) => menu.removeItem(object)
    }
}
