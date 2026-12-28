
pragma Singleton
import QtQml

QtObject {
    readonly property int viewsMax: 100
    readonly property int viewsMaxSignals: 64
    readonly property int viewsMaxText: 262144
    readonly property int viewsMaxPanes: 8

    function canKeep(assign, id) {
        return id.length > 0 && id.length <= 200
            && (assign[id] !== undefined || Object.keys(assign).length < viewsMaxSignals)
    }

    function viewEntry(e) {
        if (e === null || typeof e !== "object" || Array.isArray(e))
            return null
        const out = { used: isFinite(e.used) ? Number(e.used) : 0, assign: {}, shares: {} }
        if (e.assign !== undefined) {
            if (e.assign === null || typeof e.assign !== "object" || Array.isArray(e.assign))
                return null
            const names = Object.keys(e.assign)
            if (names.length > viewsMaxSignals)
                return null
            for (const n of names) {
                const k = e.assign[n]
                if (n.length === 0 || n.length > 200 || typeof k !== "string" || k.length === 0 || k.length > 40)
                    return null
                out.assign[n] = k
            }
        }
        if (e.shares !== undefined) {
            if (e.shares === null || typeof e.shares !== "object" || Array.isArray(e.shares))
                return null
            for (const c of Object.keys(e.shares)) {
                const n = Number(c)
                const v = e.shares[c]
                if (!Number.isInteger(n) || n < 2 || n > viewsMaxPanes || !Array.isArray(v) || v.length !== n
                        || !v.every(x => typeof x === "number" && isFinite(x) && x > 0))
                    return null
                out.shares[c] = v
            }
        }
        if (e.count !== undefined) {
            if (!Number.isInteger(e.count) || e.count < 1 || e.count > viewsMaxPanes)
                return null
            out.count = e.count
        }
        return out
    }

    readonly property var pairRules: [
        { key: "pair:mixture", test: /lambda|\bafr\b|air[- ]?fuel ratio|equivalence ratio/i },
        { key: "pair:trim", test: /fuel trim|\b[sl]tft\b/i, banked: true },
        { key: "pair:engine", test: /^(engine )?rpm$|^engine (speed|load)$|^(calculated |absolute )?load$/i }
    ]

    function pairOf(name) {
        const text = String(name)
        for (const r of pairRules) {
            if (!r.test.test(text))
                continue
            if (!r.banked)
                return r.key
            const bank = /\b(?:b|bank ?)(\d)\b/i.exec(text)
            return r.key + (bank ? " " + bank[1] : "")
        }
        return ""
    }

    function viewsParse(text) {
        if (typeof text !== "string" || text.length > viewsMaxText)
            return {}
        let doc
        try {
            doc = JSON.parse(text)
        } catch (e) {
            return {}
        }
        if (doc === null || typeof doc !== "object" || Array.isArray(doc))
            return {}
        const out = {}
        for (const name of Object.keys(doc)) {
            if (name.length === 0 || name.length > 300)
                continue
            const e = viewEntry(doc[name])
            if (e !== null)
                out[name] = e
        }
        return out
    }

    function viewsWith(views, name, patch, now) {
        const next = Object.assign({}, views)
        const before = views[name] !== undefined ? views[name] : { assign: {}, shares: {} }
        const e = { used: now, assign: patch.assign !== undefined ? patch.assign : before.assign,
                    shares: patch.shares !== undefined ? patch.shares : before.shares }
        const count = patch.count !== undefined ? patch.count : before.count
        if (count !== undefined && count !== null)
            e.count = count
        if (Object.keys(e.assign).length === 0 && Object.keys(e.shares).length === 0 && e.count === undefined)
            delete next[name]
        else
            next[name] = e
        return viewsTrim(next)
    }

    function viewsTouched(views, name, now) {
        if (views[name] === undefined)
            return views
        const next = Object.assign({}, views)
        next[name] = Object.assign({}, views[name], { used: now })
        return next
    }

    function viewsTrim(views) {
        const names = Object.keys(views)
        if (names.length <= viewsMax)
            return views
        names.sort((a, b) => views[b].used - views[a].used)
        const next = {}
        for (const n of names.slice(0, viewsMax))
            next[n] = views[n]
        return next
    }
}
