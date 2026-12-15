
import QtCore
import QtQuick
import QtTest
import App
import AppTest

SettingsKit {
    id: testCase
    name: "SettingsUri"

    function test_thePresetsOfferJ2534OnlyWhereThereIsADriverAndFillWifiAddresses() {
        const page = createPage()
        const adapter = find(page, "adapterSection")
        compare(adapter.j2534Offered, Qt.platform.os === "windows" || Qt.platform.os === "linux",
                "by platform: Windows and Linux reach a J2534 driver")
        adapter.presetsOpen = true
        adapter.j2534Offered = false
        verify(!find(page, "preset_j2534").visible, "no J2534 drivers here")
        adapter.j2534Offered = true
        verify(find(page, "preset_j2534").visible, "Windows and Linux offer it")
        compare(find(page, "preset_wifi_obdx").text, "WiFi: OBDX")
        compare(find(page, "preset_wifi_obdx").Accessible.name, "WiFi: OBDX 192.168.4.1:23")
        compare(find(page, "preset_wifi_elm").text, "WiFi: other adapters")
        compare(find(page, "preset_elm327").text, "elm327:// (type an address)")
        const uri = find(page, "uriField")
        press(page, "preset_wifi_obdx")
        compare(uri.text, "elm327://192.168.4.1:23")
        press(page, "profile_raw")
        press(page, "preset_wifi_elm")
        compare(uri.text, "elm327://192.168.0.10:35000?profile=raw")
    }

    function test_theDisplayButtonsSetNightLookAndStyle() {
        const page = createPage()
        page.open("display")
        for (const name of ["on", "schedule", "off"]) {
            const b = find(page, "choice_night_" + name)
            verify(b.visible, name + " is offered")
            b.clicked()
            compare(Theme.night, name)
            verify(b.selected, name + " is chosen")
            for (const other of Theme.nightModes.filter(n => n !== name))
                verify(!find(page, "choice_night_" + other).selected, other + " is not")
        }
        compare(find(page, "choice_night_off").text, "Off")
        compare(find(page, "choice_night_on").text, "On")
        compare(find(page, "choice_night_schedule").text, "Scheduled")

        for (const name of ["daylight", "dark"]) {
            const b = find(page, "choice_look_" + name)
            verify(b.visible, name + " is offered")
            b.clicked()
            compare(Theme.look, name)
            compare(Theme.active, name)
            verify(b.selected, name + " is chosen")
            verify(!find(page, "choice_look_" + (name === "dark" ? "daylight" : "dark")).selected)
        }
        compare(find(page, "choice_look_dark").text, "Dark")
        compare(find(page, "choice_look_daylight").text, "Light")
        find(page, "choice_night_on").clicked()
        find(page, "choice_look_daylight").clicked()
        compare(Theme.active, "nightAmber", "Night over Light")
        find(page, "choice_night_off").clicked()
        compare(Theme.active, "daylight")

        compare(Theme.night, "off")
        for (const name of ["red", "amber"]) {
            const b = find(page, "choice_nightStyle_" + name)
            verify(b.visible && b.enabled, name + " is offered")
            b.clicked()
            compare(Theme.nightStyle, name)
            verify(b.selected, name + " is chosen")
            verify(!find(page, "choice_nightStyle_" + (name === "red" ? "amber" : "red")).selected)
        }
        compare(find(page, "choice_nightStyle_amber").text, "Amber")
        compare(find(page, "choice_nightStyle_red").text, "Red")
        find(page, "choice_night_on").clicked()
        find(page, "choice_nightStyle_red").clicked()
        compare(Theme.active, "nightRed")

        Theme.night = "nonsense"
        Theme.nightStyle = "nonsense"
        Theme.look = "nonsense"
        verify(find(page, "choice_look_dark").selected, "Dark is shown as the look in use")
        verify(!find(page, "choice_look_daylight").selected)
        verify(find(page, "choice_night_off").selected, "off is shown as the mode in use")
        verify(!find(page, "choice_night_on").selected)
        verify(!find(page, "choice_night_schedule").selected)
        verify(find(page, "choice_nightStyle_amber").selected)
        verify(!find(page, "choice_nightStyle_red").selected)
    }

    function test_theMockProfileDoesNotFollowAReplayToDvi() {
        const page = createPage()
        const uri = find(page, "uriField")
        type(uri, "replay://C:/rec/x?profile=mock&speed=10")
        page.uriPart.fillUri("dvi://COM5")
        compare(uri.text, "dvi://COM5", "the replay's keys and the mock profile go")
        verify(find(page, "profile_default").checked)
    }

    function test_anotherSchemeDropsWhatItCantUse() {
        const page = createPage()
        const uri = find(page, "uriField")

        type(uri, "replay://C:/rec/x?profile=mock&speed=10&loop=1")
        press(page, "preset_wifi_obdx")
        compare(uri.text, "elm327://192.168.4.1:23", "a replay's keys and the mock profile go")
        verify(find(page, "profile_default").checked)

        type(uri, "replay://C:/rec/x?profile=uds-generic&did=1E1C:u16&speed=max")
        press(page, "preset_j2534")
        compare(uri.text, "j2534://?profile=uds-generic&did=1E1C:u16",
                "an adapter takes the recorded profile and DIDs")

        type(uri, "elm327://COM5?profile=raw&poll=0x0C&serial=1")
        press(page, "preset_mock")
        compare(uri.text, "mock://demo?profile=raw", "the mock takes no adapter's keys")
        press(page, "preset_wifi_obdx")
        compare(uri.text, "elm327://192.168.4.1:23?profile=raw")

        type(uri, "elm327://COM5?poll=0x0C&later=1")
        press(page, "preset_wifi_elm")
        compare(uri.text, "elm327://192.168.0.10:35000?poll=0x0C&later=1",
                "the same scheme keeps the query whole")
    }

    function test_presetsProfilesAndDidsComposeTheUri() {
        const page = createPage()
        const uri = find(page, "uriField")
        const did = find(page, "didField")
        const didRow = find(page, "didRow")
        compare(uri.text, "", "nothing chosen, nothing composed")
        verify(!didRow.visible, "the DID field belongs to uds-generic")

        press(page, "preset_mock")
        compare(uri.text, "mock://demo")
        press(page, "profile_raw")
        compare(uri.text, "mock://demo?profile=raw")
        press(page, "profile_uds-generic")
        compare(uri.text, "mock://demo?profile=uds-generic", "no DIDs yet: core will say so")
        verify(didRow.visible)
        did.text = " 1E1C:u16, F190:text "
        compare(uri.text, "mock://demo?profile=uds-generic&did=1E1C:u16,F190:text",
                "the DIDs as typed, minus whitespace")

        press(page, "preset_j2534")
        compare(uri.text, "j2534://?profile=uds-generic&did=1E1C:u16,F190:text",
                "a new base keeps the profile and the DIDs")
        press(page, "profile_raw")
        compare(uri.text, "j2534://?profile=raw",
                "core gives raw on an adapter the engine ECU's channel")
        verify(!didRow.visible)
        press(page, "profile_default")
        compare(uri.text, "j2534://", "the default profile needs no query")

        uri.text = "j2534://Vendor?poll=0x0C"
        press(page, "profile_uds-generic")
        compare(uri.text, "j2534://Vendor?poll=0x0C&profile=uds-generic&did=1E1C:u16,F190:text")
        compare(did.text, " 1E1C:u16, F190:text ", "the field keeps what was typed")
    }

    function test_serialPortRowsFillAnElm327Uri() {
        const page = createPage()
        const uri = find(page, "uriField")
        const list = find(page, "deviceList")
        const count = find(page, "deviceCount")

        page.j2534Devices = []
        page.serialPorts = []
        page.canInterfaces = []
        verify(count.text.indexOf("None found") >= 0, "the empty state: " + count.text)
        verify(!list.visible)

        page.j2534Devices = [{ vendorName: "Fake", dllPath: "C:/drivers/fake.dll",
                               architecture: "x64" }]
        page.serialPorts = [{ name: "COM5", device: "\\Device\\BthModem0" },
                            { name: "/dev/ttyUSB0", device: "" }]
        compare(list.count, 3)
        verify(count.text.indexOf("J2534 interfaces: 1, serial ports: 2") >= 0, count.text)
        tryVerify(() => list.itemAtIndex(2) !== null, 2000, "the rows have delegates")
        compare(find(list.itemAtIndex(0), "deviceTitle").text, "Fake  (x64)")
        compare(find(list.itemAtIndex(1), "deviceTitle").text, "COM5")
        compare(find(list.itemAtIndex(1), "deviceDetail").text,
                "Serial port, for elm327:// · \\Device\\BthModem0")
        compare(find(list.itemAtIndex(2), "deviceDetail").text, "Serial port, for elm327://")
        compare(find(list.itemAtIndex(1), "deviceDetail").font.pixelSize, Theme.fontCaption)
        verify(Theme.fontCaption >= 12)

        press(page, "preset_elm327")
        compare(uri.text, "elm327://", "the port is the user's pick")
        press(page, "profile_raw")
        compare(uri.text, "elm327://?profile=raw")
        tap(find(list.itemAtIndex(1), "deviceRowArea"))
        compare(uri.text, "elm327://COM5?profile=raw", "the row's base, the query kept")
        tap(find(list.itemAtIndex(2), "deviceRowArea"))
        compare(uri.text, "elm327:///dev/ttyUSB0?profile=raw")
        tap(find(list.itemAtIndex(0), "deviceRowArea"))
        compare(uri.text, "j2534://Fake?profile=raw")
    }

    function test_bluetoothRowsFillAStreamUri() {
        const page = createPage()
        const uri = find(page, "uriField")
        const list = find(page, "deviceList")
        const count = find(page, "deviceCount")
        page.j2534Devices = []
        page.serialPorts = []
        page.canInterfaces = []
        page.bluetoothAdapters = [
            { name: "OBDLink MX+", address: "00:11:22:33:44:55", kind: "bt" },
            { name: "", address: "AA:BB:CC:DD:EE:FF", kind: "ble" }]
        compare(list.count, 2)
        verify(count.text.indexOf("Bluetooth: 2") >= 0, count.text)
        tryVerify(() => list.itemAtIndex(1) !== null, 2000, "the rows have delegates")
        compare(find(list.itemAtIndex(0), "deviceTitle").text, "OBDLink MX+")
        compare(find(list.itemAtIndex(0), "deviceDetail").text,
                "Bluetooth, paired · 00:11:22:33:44:55")
        compare(find(list.itemAtIndex(1), "deviceTitle").text, "AA:BB:CC:DD:EE:FF",
                "no name: the address")
        compare(find(list.itemAtIndex(1), "deviceDetail").text,
                "Bluetooth LE · AA:BB:CC:DD:EE:FF")

        press(page, "profile_raw")
        tap(find(list.itemAtIndex(0), "deviceRowArea"))
        compare(uri.text, "elm327://bt:00:11:22:33:44:55?profile=raw")
        tap(find(list.itemAtIndex(1), "deviceRowArea"))
        compare(uri.text, "elm327://ble:AA:BB:CC:DD:EE:FF?profile=raw")

        compare(list.itemAtIndex(0).border.width, 0)
        verify(list.itemAtIndex(1).border.width > 0, "the chosen row is outlined")
        uri.text = "elm327://bt:00:11:22:33:44:55"
        verify(list.itemAtIndex(0).border.width > 0, "a typed URI outlines its row")
        compare(list.itemAtIndex(1).border.width, 0)
    }

    function test_canRowsFillASocketcanUri() {
        const page = createPage()
        const uri = find(page, "uriField")
        const list = find(page, "deviceList")
        const count = find(page, "deviceCount")
        page.j2534Devices = []
        page.serialPorts = []
        page.canInterfaces = [
            { name: "vcan0", kind: "vcan", up: true, listenOnly: false, fd: true, bitrate: 0,
              state: "", modes: [], modesKnown: false, modesSupported: [] },
            { name: "can0", kind: "can", up: true, listenOnly: false, fd: false, bitrate: 500000,
              state: "error-active", modes: [], modesKnown: false, modesSupported: [] },
            { name: "can1", kind: "can", up: true, listenOnly: true, fd: false, bitrate: 500000,
              state: "error-active", modes: ["listen-only"], modesKnown: false, modesSupported: [] }]
        compare(list.count, 3)
        verify(count.text.indexOf("CAN interfaces: 3") >= 0, count.text)
        tryVerify(() => list.itemAtIndex(2) !== null, 2000, "the rows have delegates")
        compare(find(list.itemAtIndex(0), "deviceTitle").text, "vcan0")
        compare(find(list.itemAtIndex(0), "deviceDetail").text,
                "Virtual CAN bus, for socketcan://")
        compare(find(list.itemAtIndex(1), "deviceDetail").text,
                "CAN interface at 500000 bit/s, neither listen-only nor one-shot: socketcan:// refuses it until it is one")
        compare(find(list.itemAtIndex(2), "deviceDetail").text,
                "CAN interface, listen-only at 500000 bit/s, for listening")
        compare(page.canDetail({ name: "vcan1", kind: "vcan", up: false }),
                "Virtual CAN bus, down: sudo ip link set vcan1 up")
        compare(page.canDetail({ name: "can2", kind: "can", up: false }),
                "CAN interface, down: bring it up with ip link, listen-only to listen or one-shot to send requests")

        const usb2can = { name: "can3", kind: "can", up: true, bitrate: 500000, state: "error-passive",
                          modes: [], modesKnown: true,
                          modesSupported: ["loopback", "listen-only", "cc-len8-dlc"] }
        compare(page.canDetail(usb2can),
                "CAN interface at 500000 bit/s, error-passive, not listen-only: its driver offers no one-shot mode, so bring it up listen-only to listen")
        usb2can.up = false
        compare(page.canDetail(usb2can),
                "CAN interface, down: bring it up listen-only with ip link (its driver offers no one-shot mode, so it only listens)")
        compare(page.canDetail({ name: "can4", kind: "can", up: false, modesKnown: true,
                                 modesSupported: ["one-shot"] }),
                "CAN interface, down: bring it up one-shot with ip link (its driver offers no listen-only mode, so it only sends requests)")
        compare(page.canDetail({ name: "can5", kind: "can", up: true, modesKnown: true,
                                 modesSupported: ["berr-reporting"] }),
                "CAN interface: its driver offers neither listen-only nor one-shot mode, which socketcan:// needs")
        compare(page.canDetail({ name: "can6", kind: "can", up: true, bitrate: 250000, state: "bus-off",
                                 modes: ["one-shot"], modesKnown: true,
                                 modesSupported: ["listen-only", "one-shot"] }),
                "CAN interface, one-shot at 250000 bit/s, bus-off, for requests")

        uri.text = "j2534://?profile=uds-generic&did=1E1C:u16&identify=0&keepalive_ms=2000"
        compare(page.uriPart.profileChoice, "uds-generic")
        tap(find(list.itemAtIndex(0), "deviceRowArea"))
        compare(uri.text, "socketcan://vcan0?profile=uds-generic&did=1E1C:u16&identify=0&keepalive_ms=2000")
        compare(page.uriPart.profileChoice, "uds-generic")
        uri.text = "j2534://?identify=0&poll=0C&baud=500000"
        compare(page.uriPart.profileChoice, "default")
        tap(find(list.itemAtIndex(0), "deviceRowArea"))
        compare(uri.text, "socketcan://vcan0?baud=500000")
        press(page, "profile_raw")
        tap(find(list.itemAtIndex(2), "deviceRowArea"))
        compare(uri.text, "socketcan://can1?baud=500000&profile=raw", "the row's base, the query kept")
    }

    function test_aRecordingsReplayFillsTheFieldAndConnects() {
        const page = createPage()
        const uri = find(page, "uriField")

        Bridge.recording = true
        uri.text = "mock://recorded?profile=uds-generic&did=F190:text"
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 10000, "the mock connects")
        tryVerify(() => Bridge.frameCount > 0, 10000, "a frame is recorded")
        Bridge.disconnectSession()
        tryVerify(() => !Bridge.recordingActive, 10000, "the recording ends")
        const row = Bridge.recentRecordings(1)[0]
        compare(row.source, "mock://recorded?profile=uds-generic&did=F190:text")

        press(page, "profile_raw")
        page.pickRecording(row.uri)
        verify(uri.text.startsWith("replay://")
               && uri.text.endsWith("?profile=uds-generic&did=F190:text"), uri.text)
        verify(find(page, "profile_uds-generic").checked, "the row reads its profile back")
        compare(find(page, "didField").text, "F190:text")

        Bridge.recording = false
        press(page, "connectButton")
        tryVerify(() => Bridge.connected, 10000, "the replay connects as it stands")
        compare(Bridge.currentUri, uri.text)
    }

    function test_theExtendedSessionBoxComposesSession03() {
        const page = createPage()
        const uri = find(page, "uriField")
        const box = find(page, "extSessionBox")
        verify(!box.visible, "not under the default profile")
        type(uri, "j2534://Vendor")
        press(page, "profile_uds-generic")
        verify(box.visible, "under uds-generic")
        verify(find(page, "optionsNote").visible, "with the line on more options")
        compare(find(page, "optionsNote").text, "More options go after ?: see the address reference")
        verify(!box.checked)
        box.toggle()
        box.toggled()
        compare(uri.text, "j2534://Vendor?profile=uds-generic&session=03")
        find(page, "didField").text = "F190:text"
        compare(uri.text, "j2534://Vendor?profile=uds-generic&session=03&did=F190:text")
        box.toggle()
        box.toggled()
        compare(uri.text, "j2534://Vendor?profile=uds-generic&did=F190:text")
        type(uri, "j2534://Vendor?profile=uds-generic&session=0x03")
        verify(box.checked, "a typed session=0x03 ticks the box")
        press(page, "profile_default")
        verify(!box.visible)
        compare(uri.text, "j2534://Vendor", "core refuses session= under another profile: dropped")
        press(page, "profile_uds-generic")
        verify(box.checked, "the choice is kept for the way back")
        compare(uri.text, "j2534://Vendor?profile=uds-generic&session=03")
        press(page, "profile_raw")
        compare(uri.text, "j2534://Vendor?profile=raw", "and dropped again under Raw")

        press(page, "profile_uds-generic")
        verify(box.visible, "an adapter takes it")
        press(page, "preset_mock")
        verify(!box.visible, "not over mock://")
        verify(uri.text.indexOf("session=") < 0, "no session= composed there: " + uri.text)
        type(uri, "replay:///some/folder?profile=uds-generic")
        verify(!box.visible, "not over replay://")
        type(uri, "socketcan://vcan0?profile=uds-generic")
        verify(box.visible, "a CAN interface requesting under uds-generic takes it")
    }
}
