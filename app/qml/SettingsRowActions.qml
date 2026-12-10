
import QtQuick

pragma ComponentBehavior: Bound

Item {
    required property SettingsPage host

    property string openRow: ""
    property bool copyShown: false
    property string exportNote: ""
    onOpenRowChanged: {
        copyShown = false
        exportNote = ""
    }

    function markMine(sha) {
        host.picksPart.signalNote = ""
        const p = host.picksPart.pluginBySha[sha]
        const r = Bridge.markPluginMine(sha)
        host.picksPart.signalProblem = r.ok ? "" : r.words
        if (r.ok) {
            copyShown = false   // Copy is for someone else's
            host.picksPart.signalNote = qsTr("%1 is yours now").arg(p !== undefined ? p.name : qsTr("The plugin"))
                         + host.importPart.saidToo(r)
        }
        ++host.picksPart.storeRev
    }

    function copyVariantTo(row, into) {
        host.picksPart.signalNote = ""
        const r = Bridge.copyVariant(row.sha256, row.variant, into, "")
        host.picksPart.signalProblem = r.ok ? "" : r.words
        if (!r.ok)
            return false
        copyShown = false
        ++host.picksPart.storeRev
        host.picksPart.signalNote = qsTr("%1 copied into %2 %3").arg(host.picksPart.profileName(row.profile), r.name, r.version)
                     + host.importPart.saidToo(r)
        return true
    }

    function removeVariant(row) {
        host.picksPart.signalNote = ""
        const r = Bridge.dropPluginVariant(row.sha256, row.variant)
        host.picksPart.signalProblem = r.ok ? "" : r.words
        if (!r.ok)
            return false
        host.saveVehicles(VehicleBook.dropProfiles(host.vehicles, [row.profile]))
        if (host.uriPart.profileChoice === row.profile)
            host.uriPart.chooseProfile("default")
        openRow = ""
        ++host.picksPart.storeRev
        return true
    }

    function askRemoveVariant(row) {
        host.confirming = "removeVariant:" + row.profile
    }

    function askRemovePlugin(sha) {
        const p = host.picksPart.pluginBySha[sha]
        if (p !== undefined && p.mine)
            host.confirming = "removePlugin:" + sha
        else
            removePlugin(sha)
    }

    function confirmingPlugin() {
        for (const head of ["removePlugin:", "removeOwn:"]) {
            if (host.confirming.startsWith(head))
                return host.picksPart.pluginBySha[host.confirming.substring(head.length)] || null
        }
        return null
    }
    function pluginQuestion(p) {
        return qsTr("Remove %1? It is yours, and no other copy exists").arg(p.name)
    }
    function rowQuestion(entry, open) {
        if (open && host.confirming === "removePlugin:" + entry.sha256 && confirmingPlugin() !== null)
            return pluginQuestion(confirmingPlugin())
        if (host.confirming === "removeVariant:" + entry.profile)
            return qsTr("Remove the variant %1 of %2? It is yours, and no other copy exists")
                       .arg(entry.variant, entry.name)
        return ""
    }
    function ownQuestion() {
        const p = confirmingPlugin()
        if (!host.confirming.startsWith("removeOwn:") || p === null || host.ownPlace === null)
            return ""
        return p.variants.length > 1
            ? qsTr("Remove the variant %1 of %2? It is yours, and no other copy exists")
                  .arg(host.ownPlace.variant, p.name)
            : pluginQuestion(p)
    }
    function confirmRemoval() {
        const asked = host.confirming
        const p = confirmingPlugin()
        host.confirming = ""
        if (asked.startsWith("removeVariant:")) {
            const row = host.picksPart.variantRows.find(r => "removeVariant:" + r.profile === asked)
            return row !== undefined && removeVariant(row)
        }
        if (asked.startsWith("removeUnmigrated:")) {
            const record = unmigratedRows.find(r => "removeUnmigrated:" + unmigratedKey(r) === asked)
            if (record !== undefined)
                removeUnmigrated(record)
            return record !== undefined
        }
        if (p !== null && asked.startsWith("removeOwn:") && p.variants.length > 1 && host.ownPlace !== null)
            return removeVariant({ sha256: p.sha256, variant: host.ownPlace.variant,
                                   profile: host.pickedVehicle.own })
        return p !== null && removePlugin(p.sha256)
    }

    function removePlugin(sha) {
        host.confirming = ""
        host.picksPart.signalNote = ""
        const p = host.picksPart.pluginBySha[sha]
        const profiles = p !== undefined ? p.profiles : []
        const r = Bridge.removePlugin(sha)
        host.picksPart.signalProblem = r.ok ? "" : r.words
        if (r.ok && profiles.length > 0) {
            host.saveVehicles(VehicleBook.dropProfiles(host.vehicles, profiles))
            if (profiles.indexOf(host.uriPart.profileChoice) >= 0)
                host.uriPart.chooseProfile("default")
        }
        if (r.ok)
            openRow = ""
        ++host.picksPart.storeRev
        return r.ok
    }

    property var saving: null

    function openSave(what) {
        saving = what
        host.signalsPart.saveDialog.title = what.kind === "plugin" ? qsTr("Export the plugin")
                                                  : qsTr("Save as a signal file")
        host.signalsPart.saveDialog.nameFilters = what.kind === "plugin"
            ? [qsTr("Plugins (*.havne-plugin.json)"), qsTr("All files (*)")]
            : [qsTr("Signal files (*.json)"), qsTr("All files (*)")]
        host.signalsPart.saveDialog.selectedFile = host.signalsPart.saveDialog.currentFolder.toString().replace(/\/$/, "")
                                  + "/" + what.file
        host.signalsPart.saveDialog.open()
    }

    function variantSave(row) {
        return { kind: "variant", sha256: row.sha256, variant: row.variant,
                 name: host.picksPart.profileName(row.profile),
                 file: (row.several ? row.id + "-" + row.variant : row.id) + ".json" }
    }
    function pluginSave(sha) {
        const p = host.picksPart.pluginBySha[sha]
        return p === undefined ? null
             : { kind: "plugin", sha256: sha, variant: "", name: p.name,
                 file: p.id + ".havne-plugin.json" }
    }
    function unmigratedSave(record) {
        return { kind: "unmigrated", sha256: record.sha256, variant: "", name: record.name,
                 file: "signals.json" }
    }

    function saveVariantAs(row) {
        openSave(variantSave(row))
    }

    function exportPluginAs(sha) {
        if (!exportWaits(sha))
            openExport(sha)
    }

    function exportWaits(sha) {
        host.picksPart.signalNote = ""
        const r = Bridge.pluginExportNote(sha)
        host.picksPart.signalProblem = r.ok ? "" : r.words
        exportNote = r.ok ? r.note : ""
        return !r.ok || r.note !== ""
    }

    function openExport(sha) {
        const what = pluginSave(sha)
        exportNote = ""
        if (what !== null)
            openSave(what)
    }

    function saveUnmigratedAs(record) {
        openSave(unmigratedSave(record))
    }

    function saveTo(url) {
        const what = saving
        saving = null
        if (what === null) {
            Bridge.dropPicked(url)
            return false
        }
        const r = what.kind === "variant" ? Bridge.saveVariantFile(what.sha256, what.variant, url)
                : what.kind === "plugin" ? Bridge.exportPlugin(what.sha256, url)
                : Bridge.saveUnmigratedFile(what.sha256, url)
        host.picksPart.signalProblem = r.ok ? "" : r.words
        host.picksPart.signalNote = !r.ok ? ""
                   : what.kind === "plugin" ? qsTr("%1 exported to the file you chose").arg(what.name)
                   : qsTr("%1 saved to the file you chose").arg(what.name)
        return r.ok
    }

    readonly property var unmigratedRows:
        (host.pickedVehicle !== null && host.pickedVehicle.unmigrated !== undefined
         ? host.pickedVehicle.unmigrated.map(r => ({ sha256: r.sha256, name: unmigratedName(r.name), words: r.words,
                                                kept: r.kept !== false, loose: false })) : [])
        .concat(host.vehicles.unmigrated !== undefined
                ? host.vehicles.unmigrated.map(r => ({ sha256: r.sha256, name: unmigratedName(r.name), words: r.words,
                                                  kept: r.kept !== false, loose: true })) : [])

    function unmigratedName(name) {
        return typeof name === "string" && name.trim() !== "" ? name : qsTr("A signal file")
    }

    function unmigratedText(r) {
        return qsTr("%1: %2").arg(r.name, r.words)
               + (r.kept ? "" : qsTr(" (its copy is still in the earlier version's folder)"))
    }

    function unmigratedKey(r) {
        return (r.loose ? "book:" : "vehicle:") + r.sha256
    }
    function askRemoveUnmigrated(record) {
        const after = record.loose ? VehicleBook.dropLooseUnmigrated(host.vehicles, record.sha256)
                                   : VehicleBook.dropUnmigrated(host.vehicles, record.sha256)
        if (record.kept && !VehicleBook.hashListed(after, record.sha256))
            host.confirming = "removeUnmigrated:" + unmigratedKey(record)
        else
            removeUnmigrated(record)
    }
    function unmigratedQuestion(record) {
        return host.confirming === "removeUnmigrated:" + unmigratedKey(record)
            ? qsTr("Remove %1? Its kept copy goes with it").arg(record.name) : ""
    }

    function removeUnmigrated(record) {
        host.picksPart.signalProblem = ""
        host.picksPart.signalNote = ""
        host.saveVehicles(record.loose ? VehicleBook.dropLooseUnmigrated(host.vehicles, record.sha256)
                                  : VehicleBook.dropUnmigrated(host.vehicles, record.sha256))
        if (!VehicleBook.hashListed(host.vehicles, record.sha256))
            Bridge.removeUnmigratedFile(record.sha256)
    }

    function noteVinMatches() {
        if (host.pickedVehicle === null || host.pickedVehicle.vinKey === ""
                || Bridge.vinKey(host.vehicles.salt) !== host.pickedVehicle.vinKey)
            return
        const profiles = Bridge.pluginMatches("").map(m => m.profile)
        if (JSON.stringify(profiles) !== JSON.stringify(host.pickedVehicle.vinMatches))
            host.saveVehicles(VehicleBook.setVinMatches(host.vehicles, profiles))
    }
}
