pragma Singleton
import QtQuick

QtObject {
    property bool writing: Bridge.operation.writing
    property bool running: Bridge.operation.running
    property bool heldForTesting: false
    signal asked(bool quitting)

    function stopForClose() {
        return Bridge.operation.stopForClose() || heldForTesting
    }

    function disconnect() {
        if (stopForClose())
            asked(false)
        else
            Bridge.disconnectSession()
    }
}
