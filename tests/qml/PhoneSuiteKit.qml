// File/layer: tests/qml/PhoneSuiteKit.qml | Qt Quick Test, QML tier
// Testing: QML: QmlTest.phone (tst_phone.qml; test_qml); not a test itself

import QtQuick

// The phone-sized app's cases in one process: each is a TestCase of its own
// Phone*Kit.qml, run one after another in this window
Item {
    PhoneConnectKit {}
    PhoneFitKit {}
    PhoneFrameKit {}
    PhoneHeadersKit {}
    PhoneViewerKit {}
}
