// File/layer: tests/qml/DashEditSuiteKit.qml | Qt Quick Test, QML tier
// Testing: QML: QmlTest.dashedit (tst_dashedit.qml; test_qml); not a test itself

import QtQuick

// The Dashboard's edit-mode cases in one process: each is a TestCase of its
// own DashEdit*Kit.qml, run one after another in this window
Item {
    width: 1280
    height: 800

    DashEditMainKit {}
    DashEditCellsKit {}
    DashEditColorKit {}
    DashEditGestureKit {}
    DashEditLayoutKit {}
    DashEditPanelKit {}
    DashEditPlugpagesKit {}
    DashEditSideKit {}
    DashEditUndoKit {}
}
