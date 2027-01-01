
import QtQuick

pragma ComponentBehavior: Bound

Item {
    id: part
    required property DashboardPage host

    readonly property SettingsPage settings: host.settingsHost
    property bool relayRunning: Relay.running
    property bool operationRunning: Bridge.operation.running
    property string step: ""
    property string chosenVehicle: ""
    property string address: ""
    property var picking: []
    property var reading: []
    property string note: ""
    property bool problem: false

    readonly property int storeRev: settings !== null ? settings.picksPart.storeRev : 0
    readonly property var vehicle: VehicleBook.picked(host.vehicles)
    readonly property var picks: forVehicle !== null ? forVehicle.picks : []
    readonly property bool whichFirst: host.vehicles.picked === "" && host.vehicles.list.length > 0
    readonly property var chosen: whichFirst && chosenVehicle !== "" ? VehicleBook.find(host.vehicles, chosenVehicle) : null
    readonly property var forVehicle: chosen !== null ? chosen : vehicle
    readonly property string vehicleLabel: forVehicle !== null ? forVehicle.label
                                                               : VehicleBook.defaultNewLabel(host.vehicles)

    readonly property var named: {
        void storeRev
        const map = {}
        const sets = chosen === null ? host.pickedSets : []
        const offered = Bridge.offeredVariants(forVehicle !== null ? forVehicle.id : "", "", picks)
        const rank = o => picks.indexOf(o.profile) < 0 ? picks.length : picks.indexOf(o.profile)
        const ordered = offered.map((o, i) => ({ o: o, rank: rank(o), i: i }))
                               .sort((a, b) => a.rank - b.rank || a.i - b.i).map(e => e.o)
        for (const o of ordered) {
            const name = offered.some(p => p !== o && p.sha256 === o.sha256)
                         ? qsTr("%1: %2").arg(o.name).arg(o.variant) : o.name
            const picked = picks.indexOf(o.profile) >= 0 || sets.some(s => s.profile === o.profile)
            for (const row of Bridge.profileSignals("mock://?profile=" + o.profile)) {
                if (row.ref.startsWith("key:") && map[row.ref] === undefined)
                    map[row.ref] = { profile: o.profile, name: name, picked: picked }
            }
        }
        return map
    }

    // trap: a child, not a property: a save's storeFiles() fills it for a store `stored` never saw
    QtObject {
        id: storeMemo
        readonly property var entry: ({ key: "", files: [] })
    }
    function storeFiles() {
        const storeCache = storeMemo.entry
        const picks = vehicle !== null ? vehicle.picks : []
        const all = []
        const records = Bridge.plugins()
        for (const p of records) {
            for (const profile of (p.ok ? Array.from(p.profiles ?? []) : []))
                all.push(profile)
        }
        const order = picks.filter(p => all.indexOf(p) >= 0).concat(all.filter(p => picks.indexOf(p) < 0))
        const key = JSON.stringify([storeRev, order, records.map(p => [p.sha256, p.name, p.ok])])
        if (storeCache.key === key)
            return storeCache.files
        const files = Bridge.pickFiles(order).map(f => ({
            name: f.name, sha256: f.sha256, also: Array.from(f.from ?? []), profile: f.profile,
            refs: Bridge.profileSignals("mock://?profile=" + f.profile).map(r => r.ref) }))
        storeCache.key = key
        storeCache.files = files
        return files
    }
    readonly property var stored: {
        void storeRev
        return storeFiles()
    }
    function inStore(sha) {
        return stored.some(f => f.sha256 === sha || f.also.indexOf(sha) >= 0)
    }
    readonly property var fileNames: {
        const out = {}
        for (const f of (host.doc && Array.isArray(host.doc.files) ? host.doc.files : [])) {
            if (DashboardBook.fileFits(f))
                out[f.sha256] = f.name
        }
        return out
    }
    function fromName(from, ref) {
        return DashboardBook.isObject(from) && DashboardBook.isSha(from[ref]) ? fileNames[from[ref]] : undefined
    }

    readonly property var needs: {
        const rows = []
        const at = {}
        let absent = 0
        const connected = Bridge.connected
        const shaOf = {}
        for (const f of stored)
            shaOf[f.profile] = f.sha256
        const add = (id, row) => {
            if (at[id] === undefined) {
                at[id] = rows.length
                rows.push(Object.assign(row, { gauges: 0, other: false }))
            }
            ++rows[at[id]].gauges
            return rows[at[id]]
        }
        for (const p of host.pages) {
            for (const c of (Array.isArray(p.cells) ? p.cells : [])) {
                const refs = host.lookupRefs(c && Array.isArray(c.refs) ? c.refs : [])
                const keys = refs.filter(r => r.startsWith("key:"))
                if (keys.length === 0)
                    continue
                if (connected ? host.signalHub.lookup(refs) !== null
                              : refs.length > keys.length || keys.some(r => named[r] !== undefined && named[r].picked))
                    continue
                const from = c.from
                const listed = {}
                for (const ref of keys) {
                    const n = named[ref]
                    const wanted = DashboardBook.isObject(from) && DashboardBook.isSha(from[ref]) ? from[ref] : ""
                    if (n === undefined) {
                        const name = fromName(from, ref)
                        if (name === undefined || listed[wanted] || inStore(wanted))
                            continue
                        listed[wanted] = true
                        add(wanted, { profile: "", sha256: wanted, name: name, picked: false, absent: true })
                        continue
                    }
                    if (listed[n.profile] || (n.picked && !connected))
                        continue
                    listed[n.profile] = true
                    const row = add(n.profile, { profile: n.profile, name: n.name, picked: n.picked, absent: false })
                    if (wanted !== "" && wanted !== shaOf[n.profile] && !inStore(wanted))
                        row.other = true
                }
                if (Object.keys(listed).length === 0)
                    ++absent
            }
        }
        return { rows: rows, absent: absent }
    }
    readonly property var present: needs.rows.filter(r => !r.absent)
    readonly property var toPick: present.filter(r => !r.picked)

    function nameList(names) {
        return names.length <= 1 ? names.join("")
             : qsTr("%1 and %2").arg(names.slice(0, -1).join(qsTr(", ")), names[names.length - 1])
    }

    readonly property string refusal: {
        if (operationRunning)
            return qsTr("An operation is running: pick or reconnect once it ends")
        if (relayRunning)
            return qsTr("The relay is running: stop it before picking here")
        if (Bridge.connected && !VehicleBook.isLiveUri(Bridge.currentUri))
            return qsTr("This session is a demo or a replay, which reads no vehicle's picks: pick under Settings, Signals")
        if (VehicleBook.isLater(host.vehicles))
            return qsTr("The vehicle list is from a later version of Havne, so this one doesn't change its picks")
        let list = forVehicle !== null ? forVehicle.picks : ["obd2"]
        for (const r of toPick) {
            const p = Bridge.pickVariant(list, r.profile)
            if (!p.ok)
                return p.words
            list = p.picks
        }
        return ""
    }
    readonly property bool idle: !Bridge.connecting && !Bridge.disconnecting
    readonly property bool offered: settings !== null && present.length > 0 && refusal === ""
                                    && (!whichFirst || chosen !== null)
                                    && (Bridge.connected || toPick.length > 0)

    readonly property string buttonText: !Bridge.connected
        ? qsTr("Pick for %1").arg(vehicleLabel)
        : toPick.length > 0 ? qsTr("Pick and reconnect") : qsTr("Reconnect")

    readonly property string question: {
        const ends = Bridge.recordingActive && Bridge.logActive ? qsTr("This session ends, and so do its recording and its log")
                   : Bridge.recordingActive ? qsTr("This session ends, and so does its recording")
                   : Bridge.logActive ? qsTr("This session ends, and so does its log")
                   : qsTr("This session ends")
        return toPick.length > 0
            ? qsTr("Pick %1 for %2 and reconnect? %3").arg(nameList(toPick.map(r => r.name)), vehicleLabel, ends)
            : qsTr("Reconnect to read %1? %2").arg(nameList(present.map(r => r.name)), ends)
    }

    function open() {
        host.commitTyping()
        host.selected = -1
        if (step === "") {
            note = ""
            chosenVehicle = ""
        }
        host.panel = "needs"
    }

    function addressOf(uri) {
        const s = String(uri)
        const q = s.indexOf("?")
        if (q < 0)
            return s
        const kept = s.slice(q + 1).split("&").filter(p => p !== "profile" && !p.startsWith("profile="))
        return kept.length === 0 ? s.slice(0, q) : s.slice(0, q + 1) + kept.join("&")
    }

    function say(words, bad) {
        note = words
        problem = bad === true
    }

    function capture() {
        picking = toPick.map(r => ({ profile: r.profile, name: r.name }))
        reading = present.map(r => r.name)
    }

    function start() {
        if (!offered || !idle || step !== "")
            return
        say("")
        capture()
        if (Bridge.connected) {
            step = "asking"
            return
        }
        const label = vehicleLabel
        const words = applyPicks()
        if (words !== "")
            say(words, true)
        else
            say(qsTr("Picked %1 for %2: they're read at the next connect").arg(nameList(picking.map(r => r.name)), label))
        picking = []
    }

    function answer(yes) {
        if (step !== "asking")
            return
        const words = !yes ? ""
                    : !Bridge.connected ? qsTr("The session ended before the answer, so nothing is picked")
                    : !offered ? (refusal !== "" ? refusal : qsTr("This pick is no longer offered, so nothing is picked"))
                    : null
        if (words !== null) {
            step = ""
            picking = []
            if (words !== "")
                say(words, true)
            return
        }
        capture()
        address = addressOf(Bridge.currentUri)
        step = "leaving"
        WriteGuard.disconnect()
        if (step === "leaving" && Bridge.connected && !Bridge.disconnecting) {
            step = ""
            picking = []
            say(qsTr("An operation is running: pick or reconnect once it ends"), true)
        }
    }

    function applyPicks() {
        const id = chosen !== null ? chosen.id : ""
        chosenVehicle = ""
        if (id !== "" && (settings.pickedVehicle === null || settings.pickedVehicle.id !== id))
            settings.ownPart.pickVehicle(id)
        settings.importPart.vehicleForImport()
        if (settings.pickedVehicle === null)
            return qsTr("No vehicle is picked: pick one under Settings, Vehicle")
        settings.picksPart.signalProblem = ""
        for (const r of picking) {
            if (settings.picksPart.pickProfile(r.profile) === "")
                return settings.picksPart.signalProblem
        }
        return ""
    }

    function rejoin() {
        if (step !== "leaving" || Bridge.connected || Bridge.disconnecting)
            return
        const words = applyPicks()
        if (words !== "") {
            step = ""
            say(words, true)
            return
        }
        step = "joining"
        settings.connectFromPart.connectFromList(address)
    }

    Connections {
        target: Bridge
        function onConnectedChanged() { part.rejoin() }
        function onDisconnectingChanged() { part.rejoin() }
        function onConnectResult(uri: string, error: string) {
            if (part.step !== "joining")
                return
            part.step = ""
            if (error !== "")
                part.say(qsTr("The connect didn't finish: %1").arg(error), true)
            else
                part.say(qsTr("Reconnected, reading %1").arg(part.nameList(part.reading)))
            part.picking = []
        }
    }
    Connections {
        target: part.settings !== null ? part.settings.connectFromPart : null
        function onRefusedWords(words: string) {
            if (part.step !== "joining")
                return
            part.step = ""
            part.picking = []
            part.say(words, true)
        }
    }

    function importFrom(url) {
        if (settings === null)
            return false
        say("")
        settings.importPart.replaceTarget = null
        settings.importPart.importFile(url)
        const pending = settings.importPart.pendingImport
        const kind = pending !== null ? pending.kind : ""
        if (kind === "signals")
            settings.importPart.keepPending("", "")
        const bad = settings.picksPart.signalProblem
        if (bad !== "")
            say(bad, true)
        else if (kind === "obdb")
            say(qsTr("An OBDb set shows its preview under Settings, Signals: keep it there"))
        else
            say(settings.picksPart.signalNote)
        return bad === ""
    }
}
