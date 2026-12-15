
import QtQuick

pragma ComponentBehavior: Bound

Item {
    required property SettingsPage host

    property string profileChoice: "default"
    property bool extSession: false

    readonly property var profiles: builtInProfiles

    readonly property bool adapterUri: VehicleBook.isAdapterUri(host.connectPart.uriField.text)
    readonly property var together: host.picksPart.together
    readonly property var vehicleSet: together !== null && together.reads === "merged" ? together : null
    readonly property var unreadPick: adapterUri && vehicleSet !== null && vehicleSet.totals.plugins > 0
                                      ? vehicleSet : null
    readonly property var defaultProfile: ({
        name: "default", label: qsTr("Default"),
        hint: unreadPick !== null && host.pickedVehicle !== null
              ? qsTr("Plain OBD-II, without the signals picked for %1; choose %1 to read them")
                    .arg(host.pickedVehicle.label)
              : qsTr("Default reads OBD-II values on an adapter; a recording or a "
                     + "CAN interface shows its frames") })
    function vehicleSetHint(set, label) {
        const n = set.totals.plugins
        if (n === 0)
            return qsTr("Nothing is picked for %1: no signals; the emissions codes are still read").arg(label)
        const plugins = n === 1 ? qsTr("the plugin") : qsTr("the %1 plugins").arg(n)
        return set.base === "obd2"
               ? qsTr("obd2's standard signals and those of %1 picked for %2, read together").arg(plugins, label)
               : qsTr("The signals of %1 picked for %2, read together").arg(plugins, label)
    }
    readonly property var builtInProfiles: [defaultProfile].concat(
        vehicleSet === null || host.pickedVehicle === null ? []
        : [{ name: vehicleSet.profile, label: host.pickedVehicle.label,
             hint: vehicleSetHint(vehicleSet, host.pickedVehicle.label) }]).concat([
        { name: "raw", label: qsTr("raw (log only)"),
          hint: qsTr("Raw (log only): no decode, frames reach the Activity page only. On an adapter it listens "
                     + "to the engine ECU (0x7E8); add ?filter= for another ID. An ELM327 "
                     + "hears only replies to its requests, so add ?poll= there") },
        { name: "uds-generic", label: qsTr("uds-generic (DIDs)"),
          hint: qsTr("UDS DIDs (uds-generic): Service 0x22 reads of the DIDs below, polled; a range is scanned "
                     + "once and the DIDs the ECU answers join the polling") }
    ])
    onTogetherChanged: {
        if (!profileChoice.startsWith("merged."))
            return
        const set = host.picksPart.together
        const now = set !== null && set.reads === "merged" ? set.profile : "default"
        if (profileChoice !== now)
            chooseProfile(now)
    }

    readonly property var pickedSets: host.picksPart.pickRows.filter(r => !r.missing && !r.builtIn)
        .map(r => ({ profile: r.profile, name: r.name, variant: r.variant }))
    readonly property var profileNames: {
        const names = {}
        for (const p of host.picksPart.pluginList) {
            for (const profile of (p.ok ? p.profiles : []))
                names[profile] = p.name
        }
        if (vehicleSet !== null && host.pickedVehicle !== null)
            names[vehicleSet.profile] = host.pickedVehicle.label
        return names
    }

    readonly property string offlineUri: {
        const typed = host.connectPart.uriField.text.trim()
        if (typed !== "") {
            return profileChoice === "default" && VehicleBook.isAdapterUri(typed) && vehicleSet !== null
                   ? "mock://?profile=" + vehicleSet.profile : typed
        }
        if (profileChoice !== "default")
            return composeUri("mock://", [])
        return together !== null && (together.reads === "merged" || together.reads === "obd2")
               ? "mock://?profile=" + together.profile : ""
    }

    property bool syncing: false
    property bool composing: false

    function setUri(text) {
        composing = true
        host.connectPart.uriField.text = text
        composing = false
    }

    function profileHint() {
        for (const p of profiles) {
            if (p.name === profileChoice)
                return p.hint
        }
        return qsTr("The address names profile '%1'; core judges it at connect").arg(profileChoice)
    }

    function splitUri(text) {
        const q = text.indexOf("?")
        const pairs = []
        if (q >= 0) {
            for (const part of text.substring(q + 1).split("&")) {
                if (part === "")
                    continue
                const eq = part.indexOf("=")
                pairs.push(eq < 0 ? [part, null] : [part.substring(0, eq), part.substring(eq + 1)])
            }
        }
        return { base: q < 0 ? text : text.substring(0, q), pairs: pairs }
    }

    function joinUri(base, pairs) {
        if (pairs.length === 0)
            return base
        return base + "?" + pairs.map(p => p[1] === null ? p[0] : p[0] + "=" + p[1]).join("&")
    }

    function queryValue(pairs, key) {
        for (const p of pairs) {
            if (p[0] === key)
                return p[1]
        }
        return undefined
    }

    function setQuery(pairs, key, value) {
        for (let i = 0; i < pairs.length; ++i) {
            if (pairs[i][0] !== key)
                continue
            if (value === null)
                pairs.splice(i, 1)
            else
                pairs[i] = [key, value]
            return
        }
        if (value !== null)
            pairs.push([key, value])
    }

    function uriBase() {
        return splitUri(host.connectPart.uriField.text).base
    }

    function composeUri(base, pairs) {
        if (base === "")
            return ""
        const out = pairs.slice()
        setQuery(out, "profile", profileChoice === "default" ? null : profileChoice)
        const dids = profileChoice === "uds-generic" ? host.profilePart.didField.text.replace(/\s+/g, "") : ""
        setQuery(out, "did", dids === "" ? null : dids)
        if (profileChoice !== "uds-generic")
            setQuery(out, "session", null)
        else if (sessionOffered(base))
            setQuery(out, "session", extSession ? "03" : null)
        else if (out.some(p => p[0] === "session" && p[1] !== "01"))
            setQuery(out, "session", null)
        return joinUri(base, out)
    }

    function sessionOffered(base) {
        const scheme = schemeOf(base)
        return scheme !== "mock" && scheme !== "replay"
    }

    readonly property var schemeKeys: ({
        "mock": ["profile", "did", "diagnose", "session"],
        "replay": ["profile", "did", "speed", "loop"],
        "j2534": ["baud", "flags", "filter", "txid", "poll", "probe", "identify", "diagnose",
                  "pack", "packframes", "scan", "gap", "session", "keepalive_ms", "profile",
                  "did", "hold"],
        "elm327": ["baud", "serial", "filter", "txid", "poll", "probe", "identify", "diagnose",
                   "pack", "packframes", "scan", "gap", "session", "keepalive_ms", "profile",
                   "did", "protocol"],
        "dvi": ["baud", "serial", "filter", "txid", "poll", "probe", "identify", "diagnose",
                "pack", "packframes", "scan", "gap", "session", "keepalive_ms", "profile",
                "did"],
        "socketcan": ["profile", "did", "baud", "filter", "txid", "poll", "probe", "identify",
                      "diagnose", "pack", "packframes", "scan", "gap", "session",
                      "keepalive_ms"]
    })
    readonly property var socketcanListenKeys: ["profile", "did", "baud", "filter"]

    function schemeOf(text) {
        const i = text.indexOf("://")
        return i < 0 ? "" : text.substring(0, i).trim().toLowerCase()
    }

    function fillUri(base) {
        let pairs = splitUri(host.connectPart.uriField.text).pairs
        const scheme = schemeOf(base)
        const keys = schemeKeys[scheme]
        if (keys !== undefined && scheme !== schemeOf(host.connectPart.uriField.text)) {
            pairs = pairs.filter(p => keys.indexOf(p[0]) >= 0)
            if (profileChoice === "mock" && (scheme === "j2534" || scheme === "elm327" || scheme === "dvi"))
                profileChoice = "default"
            if (scheme === "socketcan" && ["default", "raw", "mock"].indexOf(profileChoice) >= 0)
                pairs = pairs.filter(p => socketcanListenKeys.indexOf(p[0]) >= 0)
        }
        setUri(composeUri(base, pairs))
    }

    function chooseProfile(name) {
        const uri = splitUri(host.connectPart.uriField.text)
        profileChoice = name
        setUri(composeUri(uri.base, uri.pairs))
    }

    function recompose() {
        const uri = splitUri(host.connectPart.uriField.text)
        setUri(composeUri(uri.base, uri.pairs))
    }

    function readChoices() {
        const pairs = splitUri(host.connectPart.uriField.text).pairs
        const profile = queryValue(pairs, "profile")
        const did = queryValue(pairs, "did")
        syncing = true
        profileChoice = (profile === undefined || profile === null || profile === "")
                        ? "default" : profile
        if (profileChoice === "uds-generic") {
            host.profilePart.didField.text = did === undefined || did === null ? "" : did
            const session = queryValue(pairs, "session")
            extSession = session !== undefined && session !== null && Number(session) === 3
        }
        else if (did !== undefined && did !== null)
            host.profilePart.didField.text = did
        syncing = false
    }
}
