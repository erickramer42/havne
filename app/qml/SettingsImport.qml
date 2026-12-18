
import QtQuick

pragma ComponentBehavior: Bound

Item {
    required property SettingsPage host

    property var pendingImport: null
    property string importInto: ""
    property var replaceTarget: null

    function saidToo(r) {
        const parts = [r.notes, r.words].filter(t => t !== undefined && t !== "")
        return parts.length === 0 ? "" : qsTr(" (%1)").arg(parts.join("; "))
    }

    function vehicleForImport() {
        if (host.pickedVehicle === null && host.vehicles.list.length === 0 && !host.bookLater)
            host.saveVehicles(VehicleBook.add(host.vehicles, VehicleBook.defaultNewLabel(host.vehicles)))
    }

    function pickKept(profile, note) {
        vehicleForImport()
        if (host.pickedVehicle === null || !host.ownPart.idle || host.picksPart.picks.indexOf(profile) >= 0) {
            host.picksPart.signalNote = note
            return
        }
        const how = host.picksPart.pickProfile(profile)
        host.picksPart.signalNote = how === "" ? note
                   : how === "read" && host.picksPart.together.totals.plugins > 1
                     ? qsTr("%1: picked for %2, now reading its picks together")
                                          .arg(note, host.pickedVehicle.label)
                   : qsTr("%1: picked for %2").arg(note, host.pickedVehicle.label)
    }

    function importFile(url) {
        host.picksPart.signalProblem = ""
        host.picksPart.signalNote = ""
        const target = replaceTarget
        discardImport()
        const r = Bridge.readImport(url, target !== null ? "signals" : "")
        if (!r.ok) {
            host.picksPart.signalProblem = r.words
            return false
        }
        if (r.kind === "plugin") {
            notePackage(r)
            return true
        }
        if (r.kind === "signals") {
            pendingImport = { kind: "signals", name: r.name, id: r.id, variant: r.variant }
            if (target !== null)
                return keepPending(target.sha256, target.variant, true)
            importInto = ""
            host.signalsPart.importVariantField.text = r.variant
            return true
        }
        const y = obdbVinYear()
        host.signalsPart.obdbYearField.text = y > 0 ? String(y) : ""
        obdbYearFromVin = y > 0
        pendingImport = { kind: "obdb" }
        obdbVehicle = host.ownPart.pickedId
        return previewObdb()
    }

    function notePackage(r) {
        const before = r.replacedProfiles !== undefined ? r.replacedProfiles : []
        if (before.length > 0)
            host.saveVehicles(VehicleBook.dropVinMatches(host.vehicles, before))
        ++host.picksPart.storeRev
        const note = r.updated !== "" ? qsTr("%1 updated from %2 to %3").arg(r.name, r.updated, r.version)
                   : r.replaced !== "" ? qsTr("%1 %2 replaces %3").arg(r.name, r.version, r.replaced)
                   : r.kept ? qsTr("%1 %2 is here already").arg(r.name, r.version)
                   : qsTr("%1 %2 added").arg(r.name, r.version)
        if (r.profiles.length === 1 && !r.kept)
            pickKept(r.profiles[0], note)
        else {
            if (!r.kept)
                vehicleForImport()
            host.picksPart.signalNote = r.kept || r.updated !== "" || r.replaced !== "" || host.pickedVehicle === null
                       ? note : qsTr("%1: pick a variant below").arg(note)
        }
    }

    function importVariantId(typed) {
        const id = String(typed).trim()
        return id !== "" || pendingImport === null || pendingImport.kind !== "signals"
            ? id : pendingImport.variant
    }

    function keepPending(into, variant, replacing) {
        host.picksPart.signalNote = ""
        if (pendingImport === null || pendingImport.kind !== "signals")
            return false
        const before = host.picksPart.pluginBySha[into]
        const id = importVariantId(variant)
        const had = before !== undefined && before.variants.indexOf(id) >= 0
        const r = Bridge.keepSignals(into, variant, into === "" ? host.ownPart.pickedId : "")
        if (!r.ok) {
            host.picksPart.signalProblem = r.words
            return false
        }
        host.picksPart.signalProblem = ""
        pendingImport = null
        importInto = ""
        ++host.picksPart.storeRev
        const at = into === "" ? 0 : r.variants.indexOf(id)
        const profile = at >= 0 && at < r.profiles.length ? r.profiles[at] : ""
        const made = at >= 0 && at < r.variants.length ? r.variants[at] : id
        const note = (had ? qsTr("%1 %2: variant %3 replaced").arg(r.name, r.version, made)
                      : into !== "" ? qsTr("%1 %2 now has the variant %3").arg(r.name, r.version, made)
                      : r.kept ? qsTr("%1 %2 is here already").arg(r.name, r.version)
                      : qsTr("%1 %2 added").arg(r.name, r.version)) + saidToo(r)
        if (profile !== "" && replacing !== true)
            pickKept(profile, note)
        else
            host.picksPart.signalNote = note
        return true
    }

    function discardImport() {
        Bridge.dropImport()
        pendingImport = null
        importInto = ""
        replaceTarget = null
        obdbReport = null
        host.signalsPart.obdbYearField.text = ""   // the set's year, and with it the VIN's mark
        host.picksPart.signalProblem = ""
        host.picksPart.signalNote = ""
    }

    function startReplace(row) {
        replaceTarget = { sha256: row.sha256, variant: row.variant, name: host.picksPart.profileName(row.profile) }
    }

    function importReplaces(variant) {
        const p = host.picksPart.pluginBySha[importInto]
        const id = importVariantId(variant)
        return p !== undefined && p.variants.indexOf(id) >= 0 ? qsTr("replaces %1").arg(id) : ""
    }

    property var obdbReport: null
    property string obdbVehicle: ""
    property bool obdbYearFromVin: false
    readonly property int obdbRowsShown: 50
    readonly property bool obdbShown: obdbReport !== null && host.ownPart.pickedId === obdbVehicle

    function obdbName() {
        return host.pickedVehicle !== null ? qsTr("%1 OBDb").arg(host.pickedVehicle.label) : qsTr("OBDb set")
    }
    readonly property var obdbEarlier: host.pickedVehicle === null ? null
        : host.picksPart.pluginList.find(p => p.ok && p.obdb === true && p.importedFor === host.pickedVehicle.id
                               && p.name === obdbName()) || null
    readonly property bool obdbReplaces: obdbEarlier !== null && obdbEarlier.variants.length === 1

    property int obdbCarYear: 0
    property string obdbCarVehicle: ""

    function noteCarYear() {
        if (host.pickedVehicle === null || host.pickedVehicle.vinKey === ""
                || Bridge.vinKey(host.vehicles.salt) !== host.pickedVehicle.vinKey)
            return
        obdbCarYear = Bridge.vinModelYear("")
        obdbCarVehicle = host.pickedVehicle.id
    }

    function obdbVinYear() {
        if (host.vinLookupPart.vinLookupField.text.trim() !== "")
            return Bridge.vinModelYear(host.vinLookupPart.vinLookupField.text)
        return host.pickedVehicle !== null && host.pickedVehicle.id === obdbCarVehicle ? obdbCarYear : 0
    }

    function obdbYear() {
        const t = host.signalsPart.obdbYearField.text.trim()
        if (t === "")
            return 0
        const y = Number(t)
        return /^[0-9]{4}$/.test(t) && y >= 1980 && y <= 2039 ? y : -1
    }

    function previewObdb(typing) {
        host.picksPart.signalNote = ""
        obdbReport = null
        if (pendingImport === null || pendingImport.kind !== "obdb")
            return false
        const year = obdbYear()
        if (year < 0) {
            host.picksPart.signalProblem = typing === true && /^[0-9]{1,3}$/.test(host.signalsPart.obdbYearField.text.trim())
                ? "" : qsTr("A model year is 1980 to 2039, or empty for none")
            return false
        }
        const r = Bridge.previewObdbImport(year, obdbName())
        if (!r.ok) {
            host.picksPart.signalProblem = r.words
            return false
        }
        host.picksPart.signalProblem = ""
        obdbReport = r
        return true
    }

    function obdbSummary(r) {
        if (r === null)
            return ""
        const parts = [r.converted === 1 ? qsTr("1 signal converted")
                                         : qsTr("%1 signals converted").arg(r.converted),
                       r.changed.length === 1 ? qsTr("1 field differs")
                                              : qsTr("%1 fields differ").arg(r.changed.length),
                       qsTr("%1 left out").arg(r.skipped.length),
                       r.year > 0 ? qsTr("model year %1").arg(r.year)
                                  : qsTr("no model year, so the commands OBDb gives for some years only are left out")]
        let s = qsTr("%1 from OBDb: %2").arg(r.name).arg(parts.join(", "))
        if (obdbReplaces)
            s += qsTr("; replaces the vehicle's earlier OBDb import")
        return s
    }

    function keepObdb() {
        host.picksPart.signalNote = ""
        if (!obdbShown)
            return false
        const typed = host.signalsPart.obdbYearField.text.trim() !== "" && !obdbYearFromVin
        const r = Bridge.keepObdbPlugin(obdbVehicle, typed)
        if (!r.ok) {
            host.picksPart.signalProblem = r.words
            return false
        }
        host.picksPart.signalProblem = ""
        pendingImport = null
        obdbReport = null
        const gone = (r.replacedProfiles !== undefined ? r.replacedProfiles : [])
            .filter(p => r.profiles.indexOf(p) < 0)
        if (gone.length > 0 && r.profiles.length === 1) {
            if (gone.indexOf(host.uriPart.profileChoice) >= 0)
                host.uriPart.chooseProfile(r.profiles[0])
            host.saveVehicles(VehicleBook.movePicks(host.vehicles, gone, r.profiles[0]))
        }
        ++host.picksPart.storeRev
        const made = r.merged === true ? r.profiles[r.profiles.length - 1] : r.profiles[0]
        const note = (r.merged === true ? qsTr("%1 %2: kept as a variant of the earlier OBDb import").arg(r.name, r.version)
                      : r.replaced !== undefined && r.replaced !== ""
                        ? qsTr("%1 replaced the vehicle's earlier OBDb import").arg(r.name)
                      : r.kept ? qsTr("%1 is here already").arg(r.name)
                      : qsTr("%1 %2 added").arg(r.name, r.version)) + saidToo(r)
        pickKept(made, note)
        return true
    }
}
