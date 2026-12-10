
pragma Singleton
import QtQml

QtObject {
    readonly property int format: 1
    readonly property int maxConditions: 64
    readonly property int maxTerms: 4
    readonly property int maxRefs: 8
    readonly property int maxName: 40
    readonly property int maxKey: 31
    readonly property real clearShare: 0.02

    function empty() {
        return { havne_conditions: format, conditions: [] }
    }
    function parse(text) {
        if (text === "")
            return empty()
        let doc
        try {
            doc = JSON.parse(text)
        } catch (e) {
            return null
        }
        if (doc === null || typeof doc !== "object" || Array.isArray(doc)
                || !Array.isArray(doc.conditions))
            return null
        return doc
    }
    function text(doc) {
        return JSON.stringify(doc, null, 2) + "\n"
    }
    function copy(value) {
        return JSON.parse(JSON.stringify(value))
    }
    function conditions(doc) {
        return doc !== null && Array.isArray(doc.conditions) ? doc.conditions : []
    }
    function canAdd(doc) {
        return conditions(doc).length < maxConditions
    }

    function withCondition(doc, i, c) {
        const next = copy(doc)
        if (i < 0 || i >= next.conditions.length)
            next.conditions.push(copy(c))
        else
            next.conditions[i] = copy(c)
        return next
    }
    function without(doc, i) {
        const next = copy(doc)
        if (i >= 0 && i < next.conditions.length)
            next.conditions.splice(i, 1)
        return next
    }
    function withEnabled(doc, i, on) {
        const next = copy(doc)
        const c = next.conditions[i]
        if (c === undefined)
            return next
        if (on)
            delete c.enabled
        else
            c.enabled = false
        return next
    }

    function newKey(name, taken) {
        let base = String(name).toLowerCase().replace(/[^a-z0-9]+/g, "_")
                       .replace(/^_+|_+$/g, "").slice(0, maxKey)
        if (base === "")
            base = "alert"
        if (taken.indexOf(base) < 0)
            return base
        for (let n = 2; ; ++n) {
            const tail = "_" + n
            const key = base.slice(0, maxKey - tail.length) + tail
            if (taken.indexOf(key) < 0)
                return key
        }
    }
    function keysOf(doc) {
        return conditions(doc).map(c => String(c.key))
    }
    function namesOf(doc) {
        return conditions(doc).map(c => String(c.name))
    }

    function nameBytes(name) {
        let n = 0
        for (const ch of String(name)) {
            const code = ch.codePointAt(0)
            n += code < 0x80 ? 1 : code < 0x800 ? 2 : code < 0x10000 ? 3 : 4
        }
        return n
    }
    function cutName(name, bytes) {
        let out = ""
        let n = 0
        for (const ch of String(name)) {
            n += nameBytes(ch)
            if (n > bytes)
                break
            out += ch
        }
        return out
    }
    function newName(name, taken) {
        const base = cutName(String(name).trim(), maxName)
        if (taken.indexOf(base) < 0)
            return base
        for (let n = 2; ; ++n) {
            const tail = " " + n
            const named = cutName(base, maxName - tail.length).trim() + tail
            if (taken.indexOf(named) < 0)
                return named
        }
    }

    function carryOver(doc, beside, has) {
        const d = copy(doc)
        let count = 0
        for (const c of conditions(d)) {
            let changed = false
            const terms = termsOf(c).map(t => {
                const refs = Array.isArray(t.signal) ? VehicleBook.carryRefs(t.signal, beside, has, maxRefs) : null
                if (refs === null)
                    return t
                changed = true
                const n = copy(t)
                n.signal = refs
                return n
            })
            if (changed) {
                c.when = whenOf(terms, joinOf(c), c.when)
                ++count
            }
        }
        return { doc: count > 0 ? d : doc, count: count }
    }

    function cantFire(c, has) {
        if (c.enabled === false)
            return false
        const terms = termsOf(c)
        const lacking = terms.filter(t => Array.isArray(t.signal) && !t.signal.some(r => has(r)))
        return joinOf(c) === "any" ? lacking.length === terms.length : lacking.length > 0
    }

    function termsOf(c) {
        const w = c.when ?? ({})
        if (Array.isArray(w.all))
            return w.all
        if (Array.isArray(w.any))
            return w.any
        return [w]
    }
    function joinOf(c) {
        const w = c.when ?? ({})
        return Array.isArray(w.all) ? "all" : Array.isArray(w.any) ? "any" : ""
    }
    function whenOf(terms, join, was) {
        const grouped = Array.isArray(was?.all) || Array.isArray(was?.any)
        if (terms.length === 1 && !grouped)
            return copy(terms[0])
        const list = join === "any" ? "any" : "all"
        const old = was ?? ({})
        const keys = grouped ? Object.keys(old) : [list]
        const w = {}
        for (const k of keys) {
            if (k === "all" || k === "any")
                w[list] = copy(terms)
            else
                w[k] = copy(old[k])
        }
        return w
    }
    function kindOf(term) {
        return term.link !== undefined ? "link" : term.check !== undefined ? "check" : "signal"
    }
    function comparisonOf(term) {
        for (const k of ["above", "below", "equals", "differs"]) {
            if (term[k] !== undefined)
                return k
        }
        return ""
    }
    function withComparison(term, comparison, level) {
        const t = copy(term)
        for (const k of ["above", "below", "equals", "differs"])
            delete t[k]
        t[comparison] = level
        if (comparison !== "above" && comparison !== "below")
            delete t.clear
        return t
    }

    function signalTerm(refs, unit, comparison, level, clear) {
        const t = { signal: refs.slice(0, maxRefs), unit: unit }
        t[comparison] = level
        if (clear !== undefined && clear !== null)
            t.clear = clear
        return t
    }
    function alertCondition(name, term, level, taken) {
        const shown = cutName(String(name).trim(), maxName)
        return { key: newKey(shown, taken), name: shown, when: copy(term),
                 alert: { level: level, banner: true } }
    }

    function alertFromLevels(name, refs, unit, levels, from, to, taken) {
        const span = typeof from === "number" && typeof to === "number" && to > from
                     ? to - from : 0
        const margin = span * clearShare
        const pick = [["dangerFrom", "above", "danger"], ["warnFrom", "above", "warning"],
                      ["dangerBelow", "below", "danger"], ["warnBelow", "below", "warning"]]
        for (const [option, comparison, level] of pick) {
            const at = levels[option]
            if (typeof at !== "number" || !isFinite(at))
                continue
            const clear = span > 0 ? (comparison === "above" ? at - margin : at + margin) : undefined
            return alertCondition(name, signalTerm(refs, unit, comparison, at, clear), level, taken)
        }
        return null
    }
    function gaugeLevels(gauge) {
        const g = gauge ?? ({})
        const levels = {}
        if (typeof g.warnHigh === "number")
            levels.warnFrom = g.warnHigh
        if (typeof g.warnLow === "number")
            levels.warnBelow = g.warnLow
        return levels
    }
}
