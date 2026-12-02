pragma Singleton
import QtQuick

QtObject {
    property bool writing: Bridge.operation.writing
    signal asked(bool quitting)

    function disconnect() {
        if (writing)
            asked(false)
        else
            Bridge.disconnectSession()
    }
}
