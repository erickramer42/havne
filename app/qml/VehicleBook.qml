
pragma Singleton
import QtQml

QtObject {
    readonly property int maxLabel: 40
    readonly property int format: 2

    readonly property var bookKeys: ["format", "salt", "picked", "list", "unmigrated", "migrated"]
    readonly property string obd2Picked: "obd2-picked"
    readonly property var entryKeys: ["id", "label", "vinKey", "uri", "plotted", "unplotted",
                                      "picks", "own", "vinMatches", "baseline", "unmigrated",
                                      "migrated", "besideNote", "talker"]
    readonly property string besideObd2: "beside-obd2"
    readonly property string besideSaid: "beside-obd2-said"

    function empty() {
        return { format: format, salt: "", picked: "", list: [], migrated: [obd2Picked] }
    }

    function isLiveUri(uri) {
        const u = String(uri).trim().toLowerCase()
        return !u.startsWith("replay://") && !u.startsWith("mock://")
    }

    function isTestUri(uri) {
        const u = String(uri).trim().toLowerCase()
        return /^j2534:\/\/([^?]*[\/\\:])?fake_j2534(_legacy)?\.dll(\?|$)/.test(u)
    }

    function isAdapterUri(uri) {
        const u = String(uri).toLowerCase()
        return u.startsWith("j2534://") || u.startsWith("elm327://") || u.startsWith("dvi://")
    }

    function deviceKey(base) {
        const found = /^(?:elm327|dvi):\/\/((?:bt|ble):.+)$/.exec(base)
        return found === null ? base : found[1]
    }

    function isString(v) {
        return typeof v === "string"
    }

    function isStrings(v) {
        return Array.isArray(v) && v.every(isString)
    }

    function isSha(s) {
        return typeof s === "string" && /^[0-9a-f]{64}$/.test(s)
    }

    function carried(o, known) {
        const out = {}
        for (const key of Object.keys(o)) {
            if (known.indexOf(key) < 0)
                out[key] = JSON.parse(JSON.stringify(o[key]))
        }
        return out
    }

    function records(list) {
        if (!Array.isArray(list))
            return []
        return list.filter(r => r !== null && typeof r === "object" && isSha(r.sha256)
                                && isString(r.name) && isString(r.words))
                   .map(r => r.kept === false
                             ? { sha256: r.sha256, name: r.name, words: r.words, kept: false }
                             : { sha256: r.sha256, name: r.name, words: r.words })
    }

    function entryOk(v) {
        const optional = (value, ok) => value === undefined || ok(value)
        return v !== null && typeof v === "object" && !Array.isArray(v)
            && isString(v.id) && v.id !== "" && isString(v.label) && v.label.trim() !== ""
            && optional(v.vinKey, isString) && optional(v.uri, isString)
            && optional(v.plotted, isStrings) && optional(v.unplotted, isStrings)
            && optional(v.picks, isStrings) && optional(v.own, isString)
            && optional(v.vinMatches, isStrings) && optional(v.baseline, isString)
    }

    function parse(text) {
        let d
        try {
            d = JSON.parse(text)
        } catch (e) {
            return empty()
        }
        if (d === null || typeof d !== "object" || Array.isArray(d))
            return empty()
        if (d.format !== undefined && (typeof d.format !== "number" || d.format > format)) {
            const later = empty()
            later.format = d.format
            return later
        }
        const doc = carried(d, bookKeys)
        doc.format = format
        doc.salt = isString(d.salt) ? d.salt : ""
        doc.list = []
        const ids = {}
        for (const v of Array.isArray(d.list) ? d.list : []) {
            if (!entryOk(v) || ids[v.id])
                continue
            ids[v.id] = true
            doc.list.push(entry(v))
        }
        doc.picked = isString(d.picked) && ids[d.picked] ? d.picked : ""
        const left = records(d.unmigrated)
        if (left.length > 0)
            doc.unmigrated = left
        if (isStrings(d.migrated))
            doc.migrated = d.migrated.slice()
        return doc
    }

    function migrate(doc) {
        const done = doc.migrated === undefined ? [] : doc.migrated
        if (isLater(doc) || done.indexOf(obd2Picked) >= 0)
            return { doc: doc, added: 0 }
        const d = copy(doc)
        let added = 0
        for (const v of d.list) {
            if (v.picks.indexOf("obd2") >= 0)
                continue
            v.picks = ["obd2"].concat(v.picks)
            ++added
        }
        d.migrated = done.concat([obd2Picked])
        return { doc: d, added: added }
    }

    function isLater(doc) {
        return typeof doc.format !== "number" || doc.format > format
    }

    function serialize(doc) {
        return JSON.stringify(doc)
    }

    function entry(v) {
        const e = carried(v, entryKeys)
        e.id = v.id
        e.label = v.label
        e.vinKey = v.vinKey === undefined ? "" : v.vinKey
        e.uri = v.uri === undefined ? "" : v.uri
        e.plotted = v.plotted === undefined ? [] : v.plotted.slice()
        e.unplotted = v.unplotted === undefined ? [] : v.unplotted.slice()
        e.picks = v.picks === undefined ? [] : v.picks.slice()
        e.own = v.own === undefined ? "" : v.own
        e.vinMatches = v.vinMatches === undefined ? [] : v.vinMatches.slice()
        e.baseline = v.baseline === undefined ? "" : v.baseline
        const left = records(v.unmigrated)
        if (left.length > 0)
            e.unmigrated = left
        if (isStrings(v.migrated))
            e.migrated = v.migrated.slice()
        if (isString(v.besideNote) && v.besideNote !== "")
            e.besideNote = v.besideNote
        if (isString(v.talker) && v.talker !== "")
            e.talker = v.talker
        return e
    }

    function stepDone(v, step) {
        return v !== null && Array.isArray(v.migrated) && v.migrated.indexOf(step) >= 0
    }

    function carryRefs(refs, beside, has, cap) {
        const first = refs.find(r => has(r))
        const b = first === undefined ? undefined : beside.find(x => x.baseRef === first)
        if (b === undefined)
            return null
        return ["key:" + b.standingKey].concat(refs).slice(0, cap)
    }

    function carryOver(doc, beside, note) {
        const v = picked(doc)
        if (v === null || stepDone(v, besideObd2))
            return { doc: doc, ticks: 0 }
        let ticks = 0
        const moved = list => list.map(k => {
            const b = beside.find(x => x.baseTick === k)
            if (b === undefined)
                return k
            ++ticks
            return b.standingKey
        })
        const d = change(doc, e => {
            e.plotted = moved(e.plotted)
            e.unplotted = moved(e.unplotted)
            e.migrated = (e.migrated || []).concat([besideObd2])
            if (note !== "")
                e.besideNote = note
        })
        return { doc: d, ticks: ticks }
    }

    function dismissBesideNote(doc) {
        return change(doc, e => {
            delete e.besideNote
            if (!stepDone(e, besideSaid))
                e.migrated = (e.migrated || []).concat([besideSaid])
        })
    }

    function copy(doc) {
        const d = carried(doc, bookKeys)
        d.format = doc.format
        d.salt = doc.salt
        d.picked = doc.picked
        d.list = doc.list.map(v => entry(v))
        const left = records(doc.unmigrated)
        if (left.length > 0)
            d.unmigrated = left
        if (doc.migrated !== undefined)
            d.migrated = doc.migrated.slice()
        return d
    }

    function find(doc, id) {
        return doc.list.find(v => v.id === id) || null
    }

    function picked(doc) {
        return find(doc, doc.picked)
    }

    function labelProblem(doc, label, exceptId) {
        const t = String(label).trim()
        if (t === "")
            return qsTr("A label needs at least one character")
        if (t.length > maxLabel)
            return qsTr("At most %1 characters").arg(maxLabel)
        const lower = t.toLowerCase()
        if (doc.list.some(v => v.id !== exceptId && v.label.trim().toLowerCase() === lower))
            return qsTr("Another vehicle is called that")
        return ""
    }

    function taken(doc, label) {
        const lower = label.toLowerCase()
        return doc.list.some(v => v.label.trim().toLowerCase() === lower)
    }

    function defaultNewLabel(doc) {
        for (let n = 1; ; ++n) {
            const label = qsTr("Vehicle %1").arg(n)
            if (!taken(doc, label))
                return label
        }
    }

    function defaultCopyLabel(doc, label) {
        const base = label.replace(/ \(copy( \d+)?\)$/, "")
        for (let n = 1; ; ++n) {
            const tail = n === 1 ? qsTr(" (copy)") : qsTr(" (copy %1)").arg(n)
            const candidate = base.substring(0, maxLabel - tail.length).trim() + tail
            if (!taken(doc, candidate))
                return candidate
        }
    }

    function nextId(doc) {
        let n = 0
        for (const v of doc.list) {
            const m = /^v(\d+)$/.exec(v.id)
            if (m)
                n = Math.max(n, Number(m[1]))
        }
        return "v" + (n + 1)
    }

    function pick(doc, id) {
        const d = copy(doc)
        d.picked = find(d, id) ? id : ""
        return d
    }

    function add(doc, label) {
        const d = copy(doc)
        const id = nextId(d)
        d.list.push(entry({ id: id, label: String(label).trim(), picks: ["obd2"] }))
        d.picked = id
        return d
    }

    function duplicate(doc, label) {
        const from = picked(doc)
        if (from === null)
            return doc
        const d = add(doc, label)
        const v = picked(d)
        v.uri = from.uri
        v.plotted = from.plotted.slice()
        v.unplotted = from.unplotted.slice()
        v.picks = from.picks.slice()
        return d
    }

    function change(doc, apply) {
        const d = copy(doc)
        const v = picked(d)
        if (v !== null)
            apply(v)
        return d
    }

    function chooseTalker(doc, id) {
        return change(doc, v => v.talker = String(id))
    }

    function rename(doc, label) {
        return change(doc, v => v.label = String(label).trim())
    }

    function forgetVin(doc) {
        return change(doc, v => {
            v.vinKey = ""
            v.vinMatches = []
        })
    }

    function forget(doc) {
        const d = copy(doc)
        const gone = d.list.find(v => v.id === d.picked)
        d.list = d.list.filter(v => v.id !== d.picked)
        d.picked = ""
        keepRecords(d, gone === undefined ? [] : records(gone.unmigrated))
        return d
    }

    function forgetAll(doc) {
        const d = empty()
        keepRecords(d, doc.list.reduce((all, v) => all.concat(records(v.unmigrated)),
                                       records(doc.unmigrated)))
        return d
    }

    function keepRecords(d, more) {
        const all = records(d.unmigrated)
        for (const r of more) {
            if (!all.some(a => a.sha256 === r.sha256))
                all.push(r)
        }
        if (all.length > 0)
            d.unmigrated = all
    }

    function setPicks(doc, picks) {
        return change(doc, v => v.picks = picks.map(p => String(p)))
    }

    function movePick(doc, profile, by) {
        const v = picked(doc)
        if (v === null || profile === "obd2" || profile === v.own)
            return doc
        const plugins = v.picks.filter(p => p !== "obd2" && p !== v.own)
        const at = plugins.indexOf(profile)
        if (at < 0 || at + by < 0 || at + by >= plugins.length)
            return doc
        const other = plugins[at + by]
        return setPicks(doc, v.picks.map(p => p === profile ? other : p === other ? profile : p))
    }

    function setOwn(doc, profile) {
        return change(doc, v => v.own = String(profile))
    }

    function setVinMatches(doc, profiles) {
        return change(doc, v => v.vinMatches = profiles.map(p => String(p)))
    }

    function dropVinMatches(doc, profiles) {
        const d = copy(doc)
        for (const v of d.list)
            v.vinMatches = v.vinMatches.filter(p => profiles.indexOf(p) < 0)
        return d
    }

    function dropProfiles(doc, profiles) {
        const d = dropVinMatches(doc, profiles)
        for (const v of d.list) {
            v.picks = v.picks.filter(p => profiles.indexOf(p) < 0)
            if (profiles.indexOf(v.own) >= 0)
                v.own = ""
        }
        return d
    }

    function movePicks(doc, profiles, to) {
        const d = dropVinMatches(doc, profiles)
        for (const v of d.list) {
            const moved = v.picks.map(p => profiles.indexOf(p) >= 0 ? to : p)
            v.picks = moved.filter((p, i) => moved.indexOf(p) === i)
            if (profiles.indexOf(v.own) >= 0)
                v.own = to
        }
        return d
    }

    function pickedBy(doc, profiles) {
        return doc.list.some(v => v.picks.some(p => profiles.indexOf(p) >= 0))
    }

    function dropUnmigrated(doc, sha256) {
        return change(doc, v => {
            const left = records(v.unmigrated).filter(r => r.sha256 !== sha256)
            if (left.length > 0)
                v.unmigrated = left
            else
                delete v.unmigrated
        })
    }

    function dropLooseUnmigrated(doc, sha256) {
        const d = copy(doc)
        const left = records(d.unmigrated).filter(r => r.sha256 !== sha256)
        if (left.length > 0)
            d.unmigrated = left
        else
            delete d.unmigrated
        return d
    }

    function hashListed(doc, sha256) {
        return records(doc.unmigrated).some(r => r.sha256 === sha256)
            || doc.list.some(v => records(v.unmigrated).some(r => r.sha256 === sha256))
    }

    function setBaseline(doc, folder) {
        return change(doc, v => v.baseline = String(folder))
    }

    function clearBaseline(doc) {
        return setBaseline(doc, "")
    }

    function rememberUri(doc, uri) {
        if (!isAdapterUri(uri))
            return doc
        return change(doc, v => v.uri = uri)
    }

    function rememberPlotting(doc, plotted, unplotted) {
        return change(doc, v => {
            v.plotted = plotted.slice()
            v.unplotted = unplotted.slice()
        })
    }

    function recognize(doc, key, uri) {
        const before = picked(doc)
        const previous = before === null ? "" : before.label
        if (before !== null && before.vinKey === key)
            return { doc: doc, outcome: "same", label: previous, previous: previous }
        const other = doc.list.find(v => v.vinKey === key)
        if (other)
            return { doc: doc, outcome: "switched", label: other.label,
                     previous: previous }
        if (before !== null && before.vinKey === "")
            return { doc: change(doc, v => v.vinKey = key), outcome: "learned",
                     label: previous, previous: previous }
        const label = defaultNewLabel(doc)
        const d = add(doc, label)
        const v = picked(d)
        v.vinKey = key
        if (isAdapterUri(uri))
            v.uri = withoutFileProfile(uri)
        d.picked = before === null ? "" : before.id
        return { doc: d, outcome: "new", label: label, previous: previous }
    }

    function withoutFileProfile(uri) {
        const s = String(uri)
        const q = s.indexOf("?")
        if (q < 0)
            return s
        const kept = s.slice(q + 1).split("&").filter(p => {
            const v = p.startsWith("profile=") ? p.slice(8) : ""
            return !v.startsWith("user.") && !v.startsWith("plugin.")
        })
        return kept.length === 0 ? s.slice(0, q) : s.slice(0, q + 1) + kept.join("&")
    }

    function namesProfile(uri) {
        const s = String(uri)
        const q = s.indexOf("?")
        return q >= 0 && s.slice(q + 1).split("&")
                          .some(p => p === "profile" || p.startsWith("profile="))
    }

    function withProfile(uri, profile) {
        const s = String(uri)
        if (profile === "" || namesProfile(s))
            return s
        const q = s.indexOf("?")
        const sep = q < 0 ? "?" : s.endsWith("?") || s.endsWith("&") ? "" : "&"
        return s + sep + "profile=" + profile
    }

    function withVehicleSet(uri, reads, profile) {
        const s = String(uri)
        const q = s.indexOf("?")
        if (q < 0 || !isLiveUri(s) || (reads !== "merged" && reads !== "obd2"))
            return s
        const pairs = s.slice(q + 1).split("&")
            .map(p => p.startsWith("profile=merged.") ? "profile=" + profile : p)
        return s.slice(0, q + 1) + pairs.join("&")
    }

    function pickNote(r) {
        if (r.outcome !== "switched")
            return ""
        return r.previous === ""
                ? qsTr("This car's VIN is %1's and no vehicle is picked. Pick %1 to read its signals at the next connect")
                      .arg(r.label)
                : qsTr("This car's VIN is %1's and %2 is picked. Pick %1 to read its signals at the next connect")
                      .arg(r.label, r.previous)
    }

    function logLine(r) {
        switch (r.outcome) {
        case "same":
            return qsTr("Vehicle: %1").arg(r.label)
        case "learned":
            return qsTr("Vehicle: %1 (recognized from now on)").arg(r.label)
        case "switched":
            return r.previous === ""
                    ? qsTr("Vehicle: none picked (the car's VIN is %1's; pick it for the next connect)").arg(r.label)
                    : qsTr("Vehicle: %2 (the car's VIN is %1's; pick %1 for the next connect)")
                          .arg(r.label, r.previous)
        default:
            return r.previous === ""
                    ? qsTr("Vehicle: none picked (the car's VIN is new; saved as %1)").arg(r.label)
                    : qsTr("Vehicle: %1 (the car's VIN differs; saved as %2, not picked)")
                          .arg(r.previous, r.label)
        }
    }
}
