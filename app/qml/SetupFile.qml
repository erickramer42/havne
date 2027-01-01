
pragma Singleton
import QtQml

QtObject {
    readonly property string fileName: "havne-setup.json"
    readonly property var forms: ["phone", "desktop"]

    function stays(book) {
        return book.list.reduce((n, v) => n + VehicleBook.records(v.unmigrated).length,
                                VehicleBook.records(book.unmigrated).length)
    }

    function bookFor(book, identifies) {
        const out = { format: book.format, picked: book.picked, list: [] }
        if (identifies && book.salt !== "")
            out.salt = book.salt
        if (Array.isArray(book.migrated))
            out.migrated = book.migrated.slice()
        for (const v of book.list) {
            const e = { id: v.id, label: v.label, plotted: v.plotted.slice(),
                        unplotted: v.unplotted.slice(), picks: v.picks.slice(), own: v.own }
            if (identifies && v.vinKey !== "")
                e.vinKey = v.vinKey
            if (identifies && v.vinMatches.length > 0)
                e.vinMatches = v.vinMatches.slice()
            if (identifies && v.uri !== "")
                e.uri = v.uri
            if (Array.isArray(v.migrated))
                e.migrated = v.migrated.slice()
            if (VehicleBook.isString(v.besideNote) && v.besideNote !== "")
                e.besideNote = v.besideNote
            out.list.push(e)
        }
        return out
    }

    function head(book, layouts, identifies) {
        const h = { dashboards: layouts, vehicles: bookFor(book, identifies) }
        if (identifies)
            h.identifies = true
        return JSON.stringify(h)
    }

    function bookOf(file) {
        return VehicleBook.parse(JSON.stringify(file.vehicles ?? {}))
    }

    function plan(file, book, stored) {
        const from = bookOf(file)
        const identifies = file.identifies === true
        const fileSalt = identifies ? from.salt : ""
        const salt = fileSalt === "" ? "none" : book.salt === "" ? "taken"
                   : book.salt === fileSalt ? "same" : "other"
        const grown = VehicleBook.copy(book)
        const ids = {}
        const keys = book.list.map(v => v.vinKey).filter(k => k !== "")
        const vehicles = []
        for (const v of from.list) {
            if (VehicleBook.taken(grown, v.label.trim())) {
                vehicles.push({ from: v.id, id: "", label: v.label, skipped: true, keyDropped: false })
                continue
            }
            const id = VehicleBook.nextId(grown)
            grown.list.push(VehicleBook.entry({ id: id, label: v.label }))
            ids[v.id] = id
            const key = identifies ? v.vinKey : ""
            const keyDropped = key !== "" && (salt === "other" || salt === "none" || keys.indexOf(key) >= 0)
            if (key !== "" && !keyDropped)
                keys.push(key)
            vehicles.push({ from: v.id, id: id, label: v.label, skipped: false, keyDropped: keyDropped })
        }
        const listed = file.vehicles !== undefined && Array.isArray(file.vehicles.list) ? file.vehicles.list.length : 0
        const added = from.list.filter(v => ids[v.id] !== undefined)
        const layouts = forms.filter(f => file.dashboards !== undefined && file.dashboards[f] !== undefined)
            .map(f => ({ form: f, stored: stored[f] === true,
                         problem: DashboardBook.parse(JSON.stringify(file.dashboards[f]), f).problem }))
        return {
            later: VehicleBook.isLater(from),
            vehicles: vehicles, unread: Math.max(0, listed - from.list.length), ids: ids, salt: salt, layouts: layouts,
            plugins: Array.isArray(file.plugins) ? file.plugins : [],
            talkers: added.filter(v => v.talker !== undefined).length,
            baselines: added.filter(v => v.baseline !== "").length,
            unmigrated: stays(from)
        }
    }

    function renamer(plugins, landed) {
        const to = {}
        for (const p of plugins) {
            if (!VehicleBook.isString(p.id) || p.id === "")
                continue
            const r = landed.find(l => l.sha256 === p.sha256)
            to[p.id] = r !== undefined && r.ok === true ? r.id : null
        }
        return profile => {
            const s = String(profile)
            if (!s.startsWith("plugin."))
                return s
            let best = undefined
            for (const id of Object.keys(to)) {
                if (s.startsWith("plugin." + id + ".") && (best === undefined || id.length > best.length))
                    best = id
            }
            if (best === undefined || to[best] === null)
                return null
            return "plugin." + to[best] + s.slice(("plugin." + best).length)
        }
    }

    function uriRenamed(uri, kept) {
        const q = uri.indexOf("?")
        if (q < 0)
            return uri
        const pairs = []
        for (const p of uri.slice(q + 1).split("&")) {
            if (!p.startsWith("profile=")) {
                pairs.push(p)
                continue
            }
            const to = kept(p.slice(8))
            if (to !== null)
                pairs.push("profile=" + to)
        }
        return pairs.length === 0 ? uri.slice(0, q) : uri.slice(0, q + 1) + pairs.join("&")
    }

    function apply(file, book, plan, landed) {
        const from = bookOf(file)
        const identifies = file.identifies === true
        const rename = renamer(plan.plugins, landed)
        const d = VehicleBook.copy(book)
        if (plan.salt === "taken")
            d.salt = from.salt
        const dropped = []
        for (const row of plan.vehicles) {
            if (row.skipped)
                continue
            const e = VehicleBook.entry(VehicleBook.find(from, row.from))
            const kept = p => {
                const to = rename(p)
                if (to === null && dropped.every(x => x.label !== e.label || x.profile !== p))
                    dropped.push({ label: e.label, profile: p })
                return to
            }
            e.id = row.id
            e.baseline = ""
            delete e.talker
            delete e.unmigrated
            const picks = e.picks.map(kept)
            e.picks = picks.filter((p, i) => p !== null && picks.indexOf(p) === i)
            e.own = e.own === "" ? "" : kept(e.own) ?? ""
            const keyKept = identifies && !row.keyDropped
            e.vinKey = keyKept ? e.vinKey : ""
            e.vinMatches = keyKept ? e.vinMatches.map(kept).filter(p => p !== null) : []
            e.uri = identifies ? uriRenamed(e.uri, kept) : ""
            d.list.push(e)
        }
        if (d.picked === "" && plan.ids[from.picked] !== undefined)
            d.picked = plan.ids[from.picked]
        return { doc: d, dropped: dropped }
    }

    function layoutsToRestore(file, plan, replace) {
        const out = {}
        for (const l of plan.layouts) {
            if ((l.problem === "" || l.problem === "dropped") && (!l.stored || replace[l.form] === true))
                out[l.form] = file.dashboards[l.form]
        }
        return out
    }
}
