// File/layer: tests/qml/tst_sessionlabel.qml | Qt Quick Test, QML tier
// Testing: SessionLabel.address drops only the profile= pair from a
//          session's address and keeps the other keys; reads names the
//          vehicle and plugin a session reads. No session.

import QtQuick
import QtTest
import App
import AppTest
TestCase {
    name: "SessionLabel"

    function test_address_data() {
        return [
            { tag: "a plugin profile is dropped", from: "elm327://COM6?profile=plugin.example-sim.my2019", to: "elm327://COM6" },
            { tag: "other keys stay", from: "elm327://COM6?speed=500000&profile=obd2&session=03", to: "elm327://COM6?speed=500000&session=03" },
            { tag: "other keys stay on mock", from: "mock://?profile=obd2&did=0xF190", to: "mock://?did=0xF190" },
            { tag: "no profile", from: "mock://demo", to: "mock://demo" },
            { tag: "no profile, a query", from: "j2534://Vendor?speed=1", to: "j2534://Vendor?speed=1" },
            { tag: "empty", from: "", to: "" },
            { tag: "an empty query loses its question mark", from: "mock://?profile=obd2", to: "mock://" },
            { tag: "a key that only ends in profile", from: "mock://?subprofile=1", to: "mock://?subprofile=1" },
        ]
    }
    function test_address(data) {
        compare(SessionLabel.address(data.from), data.to)
    }

    readonly property var names: ({ "plugin.daily.base": "Daily driver extras" })

    function test_reads_data() {
        return [
            { tag: "vehicle then plugin", profile: "plugin.daily.base", vehicle: "Project car", reads: "Project car · Daily driver extras" },
            { tag: "no vehicle", profile: "plugin.daily.base", vehicle: "", reads: "Daily driver extras" },
            { tag: "toString", profile: "toString", vehicle: "Project car", reads: "" },
            { tag: "constructor", profile: "constructor", vehicle: "", reads: "" },
            { tag: "__proto__", profile: "__proto__", vehicle: "", reads: "" },
            { tag: "built in", profile: "obd2", vehicle: "Project car", reads: "" },
            { tag: "unknown", profile: "plugin.gone.base", vehicle: "Project car", reads: "" },
            { tag: "none", profile: "", vehicle: "", reads: "" },
        ]
    }
    function test_reads(data) {
        compare(SessionLabel.reads(data.profile, names, data.vehicle), data.reads)
    }

    function test_aCutPercentEscapeStaysAsTyped() {
        compare(SessionLabel.decoded("%E0%A4%A"), "%E0%A4%A")
        compare(SessionLabel.decoded("a%20b"), "a b")
    }
}
