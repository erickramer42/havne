pragma Singleton
import QtQuick

QtObject {
    property bool writing: Bridge.operation.writing
    property bool running: Bridge.operation.running
    signal asked(bool quitting)

    function holds() {
        return writing || Bridge.operation.holdsClose()
    }

    function disconnect() {
        if (holds())
            asked(false)
        else
            Bridge.disconnectSession()
    }
}
