
import QtQuick

pragma ComponentBehavior: Bound

Item {
    required property SettingsPage host

    property string connectKeeps: ""
    signal refusedWords(string words)
    function requestConnect(uri, kept) {
        if (uri === "")
            return
        if (Relay.running) {
            const words = qsTr("The relay is running: stop it before connecting")
            host.connectPart.errorLabel.text = words
            host.connectPart.errorLabel.visible = true
            Bridge.logEvent(words)
            refusedWords(words)
            return
        }
        const refused = setRefusal(uri)
        if (refused !== "") {
            host.connectPart.errorLabel.text = refused
            host.connectPart.errorLabel.visible = true
            Bridge.logEvent(refused)
            refusedWords(refused)
            return
        }
        const reads = withVehicleSet(uri)
        if (reads !== uri && host.connectPart.uriField.text === uri)
            host.connectPart.uriField.text = reads
        connectKeeps = kept === undefined ? "" : kept
        Bridge.connectSessionAsync(reads)
    }

    readonly property int maxRecentUris: 5
    property var recentUris: []
    function keptUri(uri) {
        return VehicleBook.isLiveUri(uri) && !VehicleBook.isTestUri(uri)
    }
    function parseRecentUris(text, lastUri) {
        let list = []
        try {
            const read = JSON.parse(text)
            if (Array.isArray(read))
                list = read.filter(u => typeof u === "string" && u !== "" && keptUri(u))
        } catch (e) {
        }
        if (list.length === 0 && lastUri !== "" && keptUri(lastUri))
            list = [lastUri]
        return list.slice(0, maxRecentUris)
    }
    function withRecentUri(list, uri) {
        return [uri].concat(list.filter(u => u !== uri)).slice(0, maxRecentUris)
    }
    readonly property string vehicleUri: host.pickedVehicle !== null ? host.pickedVehicle.uri : ""
    function connectRows(recents, vehicle) {
        return vehicle === "" || recents.includes(vehicle) ? recents : [vehicle].concat(recents)
    }
    readonly property var connectUris: connectRows(recentUris, vehicleUri)
    readonly property var connectAdapters: host.devices.map(d => ({
            uri: d.base, title: d.title, kind: d.kind, other: d.other === true,
            likely: d.likely, rssi: d.rssi
        }))
    readonly property var together: host.picksPart.together
    function vehicleProfileAt(uri) {
        if (together === null || !takesVehicleSet(uri))
            return ""
        return together.reads === "merged" ? together.profile
             : together.reads === "obd2" && !VehicleBook.isAdapterUri(uri) ? "obd2" : ""
    }

    function takesVehicleSet(uri) {
        if (VehicleBook.isAdapterUri(uri))
            return true
        const found = /^socketcan:\/\/([^?]+)/.exec(uri)
        const c = found === null ? undefined : host.canInterfaces.find(i => i.name === found[1])
        return c !== undefined && c.up === true
               && (c.kind === "vcan" || (c.modes || []).indexOf("one-shot") >= 0)
    }

    function withVehicleSet(uri) {
        return together === null ? uri : VehicleBook.withVehicleSet(uri, together.reads, together.profile)
    }

    function setRefusal(uri) {
        if (together === null || together.reads !== "refused")
            return ""
        const named = host.uriPart.queryValue(host.uriPart.splitUri(uri).pairs, "profile")
        const merged = typeof named === "string" && named.startsWith("merged.") && VehicleBook.isLiveUri(uri)
        return merged || (named === undefined && takesVehicleSet(uri)) ? together.words : ""
    }

    function listAddress(uri) {
        const named = host.uriPart.queryValue(host.uriPart.splitUri(uri).pairs, "profile")
        return typeof named === "string" && (named.startsWith("plugin.") || named.startsWith("user."))
               && host.picksPart.picksNow().indexOf(named) < 0 ? VehicleBook.withoutFileProfile(uri) : uri
    }

    function listConnectUri(uri) {
        const plain = withVehicleSet(listAddress(uri))
        return VehicleBook.withProfile(plain, vehicleProfileAt(plain))
    }

    function listProfileWord(uri) {
        const plain = listAddress(uri)
        const named = host.uriPart.queryValue(host.uriPart.splitUri(plain).pairs, "profile")
        if (typeof named === "string" && named.startsWith("plugin."))
            return host.picksPart.placeOf(named) !== null ? host.picksPart.profileName(named) : qsTr("a plugin not in the store")
        const reads = host.uriPart.queryValue(host.uriPart.splitUri(listConnectUri(uri)).pairs, "profile")
        if (typeof reads !== "string" || reads === named && !reads.startsWith("merged."))
            return ""
        return reads === "obd2" ? "obd2" : host.uriPart.profileNames[reads] ?? ""
    }
    readonly property var connectProfileWords: {
        const words = {}
        for (const uri of connectUris.concat(connectAdapters.map(a => a.uri))) {
            const word = listProfileWord(uri)
            if (word !== "")
                words[uri] = word
        }
        return words
    }

    readonly property int loadedPlugins: host.picksPart.pluginList.filter(p => p.ok).length
    function profileMissingNote(uri) {
        if (!VehicleBook.isAdapterUri(uri) || VehicleBook.namesProfile(uri) || host.pickedVehicle !== null)
            return ""
        return loadedPlugins > 0
            ? qsTr("No vehicle is picked, so this connects on obd2 with no plugin profile and Restore and Flash are not offered. Pick a vehicle that uses a loaded plugin first")
            : qsTr("No vehicle is picked and no plugin is loaded, so this connects on obd2 and Restore and Flash are not offered")
    }

    function connectFromList(uri) {
        const composed = listConnectUri(uri)
        host.connectPart.uriField.text = composed
        requestConnect(composed, listAddress(uri))
    }
}
