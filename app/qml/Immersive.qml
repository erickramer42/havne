
pragma Singleton
import QtQuick

QtObject {
    property var window: null
    property int restoreTo: Window.Hidden

    function enter(w, form) {
        if (form !== "phone" || window !== null)
            return
        window = w
        restoreTo = w.visibility
        w.visibility = Window.FullScreen
    }

    function leave() {
        if (window === null)
            return
        window.visibility = restoreTo
        window = null
    }
}
