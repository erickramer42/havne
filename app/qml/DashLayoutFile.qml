
import QtQuick

pragma ComponentBehavior: Bound

Item {
    id: part
    required property DashboardPage host
    visible: false

    property string layoutNote: ""
    property bool layoutNoteBad: false
    function noteLayout(words, bad) {
        layoutNote = words
        layoutNoteBad = bad === true
    }
    function noteFilesFull(lead) {
        noteLayout(qsTr("%1: the layout's gauges would name more plugins than a file lists, "
                        + "which is %2 plugins in %3 bytes at most")
                   .arg(lead).arg(DashboardBook.maxFiles).arg(DashboardBook.fileKeysBytes), true)
    }
    function formWord(f) {
        return f === "phone" ? qsTr("phone") : qsTr("desktop")
    }
    function vehicleFiles() {
        const v = VehicleBook.picked(part.host.vehicles)
        if (!v)
            return []
        return Bridge.pickFiles(v.picks).map(f => ({
            name: f.name, sha256: f.sha256, from: f.from, profile: f.profile,
            refs: Bridge.profileSignals("mock://?profile=" + f.profile).map(r => r.ref) }))
    }
    function layoutFileName() {
        const v = VehicleBook.picked(part.host.vehicles)
        const slug = v ? v.label.toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "") : ""
        return "dashboard-" + (slug !== "" ? slug + "-" : "") + part.host.form + ".json"
    }
    function unboundWords(n) {
        return n === 1 ? qsTr("1 gauge reads a signal no plugin in the store or the layout names, so the file can't name a plugin for it")
                       : qsTr("%1 gauges read signals no plugin in the store or the layout names, so the file can't name a plugin for them").arg(n)
    }
    function askBeforeExport() {
        part.host.commitTyping()
        const n = DashboardBook.unnamedKeyCells(part.host.sourced(part.host.doc).doc)
        part.host.confirmExport = n
        return n > 0
    }
    function exportLayoutTo(url) {
        part.host.commitTyping()
        const sourced = part.host.sourced(part.host.doc)
        if (sourced.leftOut > 0) {
            Bridge.dropPicked(url)
            noteLayout(qsTr("Not saved: the layout's gauges name more plugins than a file lists, "
                            + "which is %1 plugins in %2 bytes at most")
                       .arg(DashboardBook.maxFiles)
                       .arg(DashboardBook.fileKeysBytes), true)
            return false
        }
        const needed = Array.isArray(sourced.doc.files) ? sourced.doc.files : []
        const unbound = DashboardBook.unnamedKeyCells(sourced.doc)
        const text = DashboardBook.exportText(sourced.doc, part.host.form, needed)
        if (text === "") {
            Bridge.dropPicked(url)
            noteLayout(qsTr("Not saved: this layout can't be written as a file"), true)
            return false
        }
        const r = Bridge.saveLayoutFile(text, url)
        if (!r.ok) {
            noteLayout(qsTr("Not saved: %1").arg(r.words), true)
            return false
        }
        noteLayout(qsTr("Saved this layout to a file. It's a %1 layout: it loads on a %1, not on a %2. "
                        + "A layout isn't scaled between forms")
                       .arg(formWord(part.host.form)).arg(formWord(part.host.form === "phone" ? "desktop" : "phone"))
                   + (needed.length === 0 ? ""
                      : (needed.length === 1 ? qsTr(". It needs the plugin %1") : qsTr(". It needs the plugins %1"))
                            .arg(needed.map(f => f.name).join(", ")))
                   + (unbound === 0 ? "" : ". " + unboundWords(unbound))
                   + ".")
        return true
    }
    function loadLayoutFrom(url, adding) {
        if (part.host.confirmReset || part.host.confirmRemovePage || part.host.confirmReplaceKey !== ""
                || part.host.confirmExport > 0) {
            noteLayout(qsTr("Answer the question first"), true)
            return false
        }
        const r = Bridge.layoutFileText(url)
        if (!r.ok) {
            noteLayout(qsTr("Not loaded: %1").arg(r.words), true)
            return false
        }
        const files = vehicleFiles()
        const have = []
        for (const f of files) {
            have.push(f.sha256)
            for (let i = 0; i < f.from.length; ++i)
                have.push(f.from[i])
        }
        const read = DashboardBook.importProblem(r.text, part.host.form, have)
        if (read.problem === "none") {
            noteLayout(qsTr("Not loaded: the file is empty"), true)
        } else if (read.problem === "damaged") {
            noteLayout(qsTr("Not loaded: the file isn't a dashboard layout this version can read"), true)
        } else if (read.problem === "newer") {
            noteLayout(qsTr("Not loaded: the file was made by a newer version of Havne"), true)
        } else if (read.problem === "otherform") {
            noteLayout(qsTr("Not loaded: the file is a %1 layout and this is the %2 form. "
                            + "A layout isn't scaled between forms")
                       .arg(formWord(read.form)).arg(formWord(part.host.form)), true)
        } else {
            part.host.commitTyping()
            part.host.cancelHold()
            const words = [adding === true ? qsTr("Added the file's pages") : qsTr("Loaded the layout")]
            if (read.problem === "dropped")
                words.push(qsTr("%1 left out because they couldn't be read").arg(part.host.droppedText(read.dropped)))
            if (read.notes.indexOf("no-form") >= 0)
                words.push(qsTr("the file named no form, so it was read as the %1 form").arg(formWord(part.host.form)))
            const changedPicks = DashboardBook.changedFiles(read.missing, files)
            const absent = read.missing.filter(m => changedPicks.indexOf(m) < 0)
            if (changedPicks.length > 0)
                words.push(qsTr("it was saved with another version of %1: a gauge reading a signal the "
                                + "picked version lacks reads not in profile")
                           .arg(changedPicks.map(f => f.name).join(", ")))
            if (absent.length > 0)
                words.push(qsTr("it needs plugins this vehicle doesn't pick: %1. Import or pick them under "
                                + "Signals; until then those gauges read not in profile")
                           .arg(absent.map(f => f.name).join(", ")))
            const unanswered = DashboardBook.unboundKeyCells(read.doc, files)
            if (unanswered > 0)
                words.push(unanswered === 1
                           ? qsTr("1 gauge reads a signal none of this vehicle's picked plugins has")
                           : qsTr("%1 gauges read signals none of this vehicle's picked plugins has").arg(unanswered))
            let changed
            if (adding === true) {
                part.host.presetList = ""
                const after = part.host.pageIndex
                const added = DashboardBook.insertPages(part.host.doc, after, read.doc.pages)
                const own = Array.isArray(added.files) ? added.files : []
                const brought = (read.doc.files ?? []).filter(f => !own.some(g => g.sha256 === f.sha256))
                if (brought.length > 0 && added.pages.length !== part.host.doc.pages.length)
                    added.files = own.concat(brought)
                if (part.host.sourcedWithin(added) === null) {
                    noteFilesFull(qsTr("Not added"))
                    return false
                }
                changed = part.host.edit(added,
                               part.host.historyPart.stepOf("", qsTr("added pages from a file"), -1, -1, after + 1))
                if (!changed) {
                    noteLayout(qsTr("Not added: a form holds %1 pages at most").arg(DashboardBook.maxPages), true)
                    return false
                }
                part.host.selected = -1
                part.host.panel = ""
                part.host.goTo(after + 1)
            } else {
                if (part.host.sourcedWithin(read.doc) === null) {
                    noteFilesFull(qsTr("Not loaded"))
                    return false
                }
                changed = part.host.edit(read.doc, part.host.historyPart.stepOf("", qsTr("load a layout"), -1, -1, 0))
                if (!changed)
                    words[0] = qsTr("The file holds the layout already shown")
                else {
                    part.host.selected = -1
                    part.host.panel = ""
                    part.host.goTo(0)
                }
            }
            noteLayout(words.join(". "))
            if (changed && unanswered > 0)
                part.host.needsPart.open()
            return changed
        }
        return false
    }

    function storedLayouts() {
        part.host.commitTyping()
        const out = { docs: {}, unread: [] }
        for (const key of ["phone", "desktop"]) {
            const text = part.host.layoutStore[key]
            if (text === "")
                continue
            const problem = DashboardBook.parse(text, key).problem
            if (problem === "" || problem === "dropped")
                out.docs[key] = JSON.parse(text)
            else
                out.unread.push(key)
        }
        return out
    }
    function restoreLayouts(docs) {
        const out = { done: 0, full: [] }
        for (const key of ["phone", "desktop"]) {
            if (docs[key] === undefined)
                continue
            const read = DashboardBook.parse(JSON.stringify(docs[key]), key)
            if (read.problem !== "" && read.problem !== "dropped")
                continue
            if (key === part.host.formKey) {
                part.host.commitTyping()
                part.host.cancelHold()
                if (part.host.sourcedWithin(read.doc) === null) {
                    out.full.push(key)
                    continue
                }
                if (part.host.edit(read.doc, part.host.historyPart.stepOf("", qsTr("restore a setup file"), -1, -1, 0))) {
                    part.host.selected = -1
                    part.host.panel = ""
                    part.host.goTo(0)
                }
            } else {
                const stored = part.host.layoutStore[key]
                const texts = DashboardBook.saveTexts(DashboardBook.parse(stored, key).problem, stored,
                                                      part.host.sourced(read.doc).doc)
                if (texts.unread !== "")
                    part.host.layoutStore[key + "Unread"] = texts.unread
                part.host.layoutStore[key] = texts.text
            }
            ++out.done
        }
        return out
    }

    function resetForm() {
        if (part.host.layoutStore[part.host.formKey] !== "")
            part.host.historyPart.record(part.host.historyPart.shownText(), "", part.host.historyPart.stepOf("", qsTr("reset the layout"), -1, -1, 0))
        const texts = DashboardBook.saveTexts(part.host.problem, part.host.layoutStore[part.host.formKey], part.host.doc)
        if (texts.unread !== "")
            part.host.layoutStore[part.host.formKey + "Unread"] = texts.unread
        part.host.layoutStore[part.host.formKey] = ""
        part.host.historyPart.showStoredLayout()
        part.host.confirmReset = false
        part.host.moreShown = false
        part.host.selected = -1
        part.host.panel = ""
        part.host.goTo(0)
    }
}
