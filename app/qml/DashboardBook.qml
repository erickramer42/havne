
pragma Singleton
import QtQml

QtObject {
    readonly property int format: 2
    readonly property int maxPages: 10
    readonly property int maxCells: 24
    readonly property int maxRefs: 8
    readonly property int maxLabel: 40
    readonly property int maxColumns: 12
    readonly property int maxRows: 48
    readonly property int format1MaxRows: 16
    readonly property int format1MaxBytes: 65536
    readonly property int maxBytes: format1MaxBytes + 2 * maxPages * maxCells
    readonly property int phoneSpanScale: 3
    readonly property var squareKinds: ["analog", "ring"]

    readonly property var kinds: ["analog", "ring", "bar", "segments", "digital",
                                  "seven-segment", "sparkline", "shift-light", "blank"]

    readonly property var optionRules: ({
        from: { type: "number" }, to: { type: "number" },
        coldBelow: { type: "number" }, warnFrom: { type: "number" },
        dangerFrom: { type: "number" }, rise: { type: "number" },
        warnBelow: { type: "number" }, dangerBelow: { type: "number" },
        majorStep: { type: "positive" }, minorStep: { type: "positive" },
        labelDivisor: { type: "positive" },
        decimals: { type: "whole", min: 0, max: 6 },
        count: { type: "whole", min: 1, max: 32 },
        cells: { type: "whole", min: 2, max: 64 },
        digits: { type: "whole", min: 1, max: 8 },
        window: { type: "whole", min: 10, max: 120 },
        peak: { type: "bool" }, progress: { type: "bool" },
        vertical: { type: "bool" }, marks: { type: "bool" },
        caption: { type: "text", max: 40 },
        description: { type: "text", max: 80 },
        peakLabel: { type: "text", max: 8 },
        accent: { type: "string" },
        color: { type: "string" }
    })

    readonly property var unitRanges: ({
        "RPM": [0, 8000], "km/h": [0, 260], "\u00B0C": [0, 150], "%": [0, 100],
        "kPa": [0, 300], "V": [0, 16], "g/s": [0, 300], "L/h": [0, 60]
    })

    function knownKind(kind) {
        return kinds.indexOf(kind) >= 0
    }

    function parse(text, form) {
        if (typeof text !== "string" || text === "")
            return { doc: builtIn(form), problem: "none" }
        if (utf8Bytes(text) > maxBytes)
            return { doc: builtIn(form), problem: "damaged" }
        let d
        try {
            d = JSON.parse(text)
        } catch (e) {
            return { doc: builtIn(form), problem: "damaged" }
        }
        if (!isObject(d) || !Number.isInteger(d.format) || d.format < 1)
            return { doc: builtIn(form), problem: "damaged" }
        if (d.format > format)
            return { doc: builtIn(form), problem: "newer" }
        if (!Array.isArray(d.pages) || d.pages.length > maxPages
                || d.pages.some(p => isObject(p) && Array.isArray(p.cells)
                                     && p.cells.length > maxCells))
            return { doc: builtIn(form), problem: "damaged" }
        const pagesRead = d.pages.length
        const rows = d.format === 1 ? format1MaxRows : maxRows
        d.pages = d.pages.filter(p => pageProblem(p) === "")
        let cellsDropped = 0
        for (const p of d.pages) {
            const cellsRead = p.cells.length
            p.cells = p.cells.filter(c => cellProblem(c, rows) === "")
            cellsDropped += cellsRead - p.cells.length
        }
        if (d.format === 1) {
            if (utf8Bytes(text) > format1MaxBytes || utf8Bytes(serialize(d)) > format1MaxBytes)
                return { doc: builtIn(form), problem: "damaged" }
            upgrade(d, form)
        }
        if (documentProblem(d) !== "")
            return { doc: builtIn(form), problem: "damaged" }
        const pagesDropped = pagesRead - d.pages.length
        if (pagesDropped > 0 || cellsDropped > 0)
            return { doc: d, problem: "dropped",
                     dropped: { pages: pagesDropped, cells: cellsDropped } }
        return { doc: d, problem: "" }
    }


    readonly property int maxFiles: 32
    readonly property int maxFileName: 80
    readonly property int fileKeysBytes: 16384

    function exportText(doc, form, files) {
        if (documentProblem(doc) !== "" || (form !== "phone" && form !== "desktop")
                || !Array.isArray(files) || files.length > maxFiles
                || !files.every(fileFits))
            return ""
        const listed = files.map(f => ({ name: f.name, sha256: f.sha256 }))
        if (utf8Bytes(serialize(listed)) > fileKeysBytes)
            return ""
        const out = { format: doc.format, form: form, files: listed }
        for (const k in doc) {
            if (!(k in out) && k !== "pages")
                out[k] = doc[k]
        }
        out.pages = doc.pages
        const text = serialize(out)
        return utf8Bytes(text) > maxBytes + fileKeysBytes ? "" : text
    }

    function fittedFileName(name) {
        if (codePoints(name) <= maxFileName)
            return name
        const dots = "..."
        const at = name.lastIndexOf(": ")
        const keep = at >= 0 && codePoints(name.substring(at)) + dots.length < maxFileName
                   ? name.substring(at) : ""
        const head = name.substring(0, name.length - keep.length)
                         .match(/[\uD800-\uDBFF][\uDC00-\uDFFF]|[\s\S]/g)
        return head.slice(0, maxFileName - codePoints(keep) - dots.length).join("") + dots + keep
    }

    function changedFiles(missing, vehicleFiles) {
        return missing.filter(m => vehicleFiles.some(
            f => fittedFileName(f.name) === m.name || f.name.startsWith(m.name + ": ")))
    }

    function keyRefs(c) {
        const out = []
        for (const r of (isObject(c) && Array.isArray(c.refs) ? c.refs : [])) {
            if (typeof r === "string" && r.startsWith("key:") && out.indexOf(r) < 0)
                out.push(r)
        }
        return out
    }

    function isSha(v) {
        return typeof v === "string" && /^[0-9a-f]{64}$/.test(v)
    }

    function keptFrom(c, listed) {
        if (!isObject(c.from))
            return null
        const keys = keyRefs(c)
        const out = {}
        for (const k of Object.keys(c.from)) {
            if (keys.indexOf(k) >= 0 && isSha(c.from[k]) && listed[c.from[k]] === true)
                out[k] = c.from[k]
        }
        return Object.keys(out).length > 0 ? out : null
    }

    function withSources(doc, store) {
        const d = copy(doc)
        const known = {}
        const answers = {}
        for (const f of (Array.isArray(store) ? store : [])) {
            if (!isSha(f.sha256))
                continue
            for (const s of [f.sha256].concat(Array.isArray(f.also) ? f.also : [])) {
                if (isSha(s) && known[s] === undefined)
                    known[s] = fittedFileName(String(f.name))
            }
            for (const r of (Array.isArray(f.refs) ? f.refs : [])) {
                if (typeof r === "string" && r.startsWith("key:") && answers[r] === undefined)
                    answers[r] = f.sha256
            }
        }
        for (const f of (Array.isArray(d.files) ? d.files : [])) {
            if (fileFits(f) && known[f.sha256] === undefined)
                known[f.sha256] = f.name
        }
        const order = []
        for (const p of d.pages) {
            for (const c of p.cells) {
                const old = isObject(c.from) ? c.from : {}
                const next = {}
                for (const k of keyRefs(c)) {
                    const s = isSha(old[k]) && known[old[k]] !== undefined ? old[k] : answers[k]
                    if (s === undefined)
                        continue
                    next[k] = s
                    if (order.indexOf(s) < 0)
                        order.push(s)
                }
                if (Object.keys(next).length > 0)
                    c.from = next
                else
                    delete c.from
            }
        }
        const files = []
        let leftOut = 0
        for (const s of order) {
            const entry = { name: known[s], sha256: s }
            if (leftOut === 0 && files.length < maxFiles
                    && utf8Bytes(serialize(files.concat([entry]))) <= fileKeysBytes)
                files.push(entry)
            else
                ++leftOut
        }
        const listed = {}
        for (const f of files)
            listed[f.sha256] = true
        for (const p of d.pages) {
            for (const c of p.cells) {
                const kept = keptFrom(c, listed)
                if (kept !== null)
                    c.from = kept
                else
                    delete c.from
            }
        }
        if (files.length > 0)
            d.files = files
        else
            delete d.files
        if (utf8Bytes(serialize(d)) > maxBytes)
            return { doc: bare(d), leftOut: leftOut }
        return { doc: d, leftOut: leftOut }
    }

    function bare(doc) {
        const d = copy(doc)
        delete d.files
        for (const p of (Array.isArray(d.pages) ? d.pages : [])) {
            for (const c of (isObject(p) && Array.isArray(p.cells) ? p.cells : [])) {
                if (isObject(c))
                    delete c.from
            }
        }
        return d
    }

    function unnamedKeyCells(doc) {
        let n = 0
        for (const p of doc.pages) {
            for (const c of p.cells) {
                if (keyRefs(c).length > 0 && !isObject(c.from))
                    ++n
            }
        }
        return n
    }

    function unboundKeyCells(doc, vehicleFiles) {
        const given = {}
        for (const f of vehicleFiles) {
            for (const r of f.refs)
                given[r] = true
        }
        let n = 0
        for (const p of doc.pages) {
            for (const c of p.cells) {
                const keys = c.refs.filter(r => r.startsWith("key:"))
                if (keys.length > 0 && !keys.some(r => given[r] === true))
                    ++n
            }
        }
        return n
    }

    function fileFits(f) {
        return isObject(f) && typeof f.name === "string" && f.name.trim() !== ""
               && codePoints(f.name) <= maxFileName
               && typeof f.sha256 === "string" && /^[0-9a-f]{64}$/.test(f.sha256)
    }

    function importProblem(text, form, vehicleSha256s) {
        const refused = problem => ({ doc: builtIn(form), problem: problem, form: "",
                                      files: [], missing: [], notes: [] })
        if (typeof text !== "string" || text === "")
            return refused("none")
        if (utf8Bytes(text) > maxBytes + fileKeysBytes)
            return refused("damaged")
        let d
        try {
            d = JSON.parse(text)
        } catch (e) {
            return refused("damaged")
        }
        if (!isObject(d))
            return refused("damaged")
        const declared = d.form
        const listed = d.files
        delete d.form
        delete d.files
        const r = parse(serialize(d), form)
        if (r.problem === "damaged" || r.problem === "newer")
            return refused(r.problem)
        if ((declared !== undefined && declared !== "phone" && declared !== "desktop")
                || (listed !== undefined
                    && (!Array.isArray(listed) || listed.length > maxFiles
                        || !listed.every(fileFits))))
            return refused("damaged")
        if (declared !== undefined && declared !== form)
            return { doc: builtIn(form), problem: "otherform", form: declared,
                     files: [], missing: [], notes: [] }
        const files = (listed ?? []).map(f => ({ name: f.name, sha256: f.sha256 }))
        const have = Array.isArray(vehicleSha256s) ? vehicleSha256s : []
        const notes = declared === undefined ? ["no-form"] : []
        const isListed = {}
        for (const f of files)
            isListed[f.sha256] = true
        const named = {}
        let fromLeftOut = false
        for (const p of r.doc.pages) {
            for (const c of p.cells) {
                if (c.from === undefined)
                    continue
                const kept = keptFrom(c, isListed)
                if ((kept === null ? 0 : Object.keys(kept).length)
                        !== (isObject(c.from) ? Object.keys(c.from).length : -1))
                    fromLeftOut = true
                if (kept === null) {
                    delete c.from
                    continue
                }
                c.from = kept
                for (const k in kept)
                    named[kept[k]] = true
            }
        }
        if (fromLeftOut)
            notes.push("from-left-out")
        const sourced = files.filter(f => named[f.sha256] === true)
        if (sourced.length > 0)
            r.doc.files = sourced.filter((f, i) => sourced.findIndex(g => g.sha256 === f.sha256) === i)
        const out = { doc: r.doc, problem: r.problem, form: declared ?? "", files: files,
                      missing: files.filter(f => have.indexOf(f.sha256) < 0),
                      notes: notes }
        if (r.dropped !== undefined)
            out.dropped = r.dropped
        return out
    }

    function upgrade(d, form) {
        d.format = format
        if (form !== "phone")
            return
        for (const p of d.pages) {
            for (const c of p.cells) {
                c.w = Math.min(maxColumns, c.w * phoneSpanScale)
                c.h = c.h * phoneSpanScale
            }
        }
    }

    function carryOver(doc, beside, has) {
        const d = JSON.parse(JSON.stringify(doc))
        let count = 0
        for (const p of d.pages) {
            for (const c of p.cells) {
                const refs = Array.isArray(c.refs) ? VehicleBook.carryRefs(c.refs, beside, has, maxRefs) : null
                if (refs !== null) {
                    c.refs = refs
                    ++count
                }
            }
        }
        return { doc: count > 0 ? d : doc, count: count }
    }

    function serialize(doc) {
        return JSON.stringify(doc)
    }

    function saveTexts(problem, stored, doc) {
        const keep = problem === "damaged" || problem === "newer" || problem === "dropped"
        return { text: serialize(doc), unread: keep ? String(stored) : "" }
    }

    function pageProblem(p) {
        if (!isObject(p))
            return qsTr("A page isn't an object")
        if (pageNameProblem(p.name) !== "")
            return pageNameProblem(p.name)
        if (!Array.isArray(p.cells))
            return qsTr("A page needs a list of cells")
        return ""
    }

    function pageNameProblem(name) {
        if (typeof name !== "string" || name.trim() === "")
            return qsTr("A page's name needs at least one character")
        if (codePoints(name.trim()) > maxLabel)
            return qsTr("At most %1 characters").arg(maxLabel)
        return ""
    }

    function cellProblem(c, rows) {
        const rowBound = rows === undefined ? maxRows : rows
        if (!isObject(c))
            return qsTr("A gauge isn't an object")
        if (typeof c.kind !== "string" || c.kind === "")
            return qsTr("A gauge needs a kind")
        if (!Number.isInteger(c.w) || c.w < 1 || c.w > maxColumns)
            return qsTr("A gauge is 1 to %1 columns wide").arg(maxColumns)
        if (!Number.isInteger(c.h) || c.h < 1 || c.h > rowBound)
            return qsTr("A gauge is 1 to %1 rows high").arg(rowBound)
        if (!Array.isArray(c.refs) || !c.refs.every(r => typeof r === "string"))
            return qsTr("A gauge's signals are a list of references")
        if (c.refs.length > maxRefs)
            return qsTr("At most %1 signals").arg(maxRefs)
        if (c.label !== undefined
                && (typeof c.label !== "string" || codePoints(c.label) > maxLabel))
            return qsTr("A label of at most %1 characters").arg(maxLabel)
        if (c.unit !== undefined && typeof c.unit !== "string")
            return qsTr("A unit is text")
        if (c.options === undefined)
            return ""
        if (!isObject(c.options))
            return qsTr("A gauge's options are an object")
        for (const name in optionRules) {
            if (c.options[name] !== undefined && !optionFits(optionRules[name], c.options[name]))
                return qsTr("%1 isn't a value it can take").arg(name)
        }
        const o = c.options
        if (o.from !== undefined && o.to !== undefined && o.from >= o.to)
            return qsTr("The scale's start is below its end")
        return ""
    }

    function optionFits(rule, v) {
        switch (rule.type) {
        case "number":   return typeof v === "number" && isFinite(v)
        case "positive": return typeof v === "number" && isFinite(v) && v > 0
        case "whole":    return Number.isInteger(v) && v >= rule.min && v <= rule.max
        case "bool":     return typeof v === "boolean"
        case "text":     return typeof v === "string" && codePoints(v) <= rule.max
        default:         return typeof v === "string"
        }
    }

    function documentProblem(doc) {
        if (!isObject(doc) || doc.format !== format || !Array.isArray(doc.pages)
                || doc.pages.length < 1 || doc.pages.length > maxPages)
            return "pages"
        for (const p of doc.pages) {
            if (pageProblem(p) !== "" || p.cells.length > maxCells
                    || p.cells.some(c => cellProblem(c) !== ""))
                return "page"
        }
        return utf8Bytes(serialize(bare(doc))) > maxBytes ? "size" : ""
    }

    function labelOf(cell) {
        return cell.label === undefined ? "" : cell.label
    }

    function builtIn(form) {
        return { format: format, pages: [{ name: qsTr("Engine"),
                                           cells: form === "phone" ? phoneCells() : desktopCells() }] }
    }

    function gaugeCell(kind, w, h, label, refs, unit, options) {
        return { kind: kind, w: w, h: h, label: label, refs: refs, unit: unit, options: options }
    }

    readonly property var zoneTable: ({
        coolant: { coldBelow: 60, warnFrom: 105, dangerFrom: 115 },
        oil: { coldBelow: 70, warnFrom: 125, dangerFrom: 140 },
        iat: { warnFrom: 55, dangerFrom: 70 },
        battery: { dangerBelow: 11.8, warnBelow: 12.4, warnFrom: 14.8, dangerFrom: 15.2 },
        rpm: { dangerFrom: 6800 }
    })
    function zonesFor(key) {
        return Object.assign({}, zoneTable[key] ?? {})
    }
    readonly property var shiftBand: ({ from: 4500, to: 6500 })
    readonly property var zoneOptions: ["coldBelow", "warnFrom", "dangerFrom", "warnBelow", "dangerBelow"]

    function phoneCells() {
        const rpm = ["id:1001", "id:7003"]
        const degC = "\u00B0C"
        const { boost, battery, lambda, boostOptions, lambdaOptions } = watched()
        return [
            gaugeCell("shift-light", 12, 3, qsTr("Shift lights"), rpm.slice(), "RPM",
                      Object.assign({ count: 11 }, shiftBand)),
            gaugeCell("analog", 4, 18, qsTr("Engine speed"), rpm.slice(), "RPM",
                      Object.assign({ from: 0, to: 8000, majorStep: 1000, minorStep: 250,
                                     labelDivisor: 1000,
                                     caption: qsTr("\u00D71000 r/min"), peak: true,
                                     progress: true }, zonesFor("rpm"))),
            gaugeCell("digital", 2, 6, qsTr("Speed"), ["id:3001", "id:7004"], "km/h",
                      { from: 0, to: 260 }),
            gaugeCell("digital", 2, 6, qsTr("Coolant"), ["id:2001", "id:7002"], degC,
                      Object.assign({ from: 0, to: 130 }, zonesFor("coolant"))),
            gaugeCell("digital", 2, 6, qsTr("Oil temp"), ["id:9001", "id:7010"], degC,
                      Object.assign({ from: 0, to: 160 }, zonesFor("oil"))),
            gaugeCell("digital", 3, 9, qsTr("MAF"), ["id:8001", "id:7009"], "g/s",
                      { from: 0, to: 500, description: qsTr("Mass air flow") }),
            gaugeCell("digital", 3, 9, qsTr("Boost"), boost.slice(), "kPa", boostOptions),
            gaugeCell("digital", 2, 6, qsTr("IAT"), ["id:5001", "id:7005"], degC,
                      Object.assign({ from: 0, to: 120,
                                     description: qsTr("Intake air temperature") }, zonesFor("iat"))),
            gaugeCell("digital", 2, 6, qsTr("Battery"), battery.slice(), "V",
                      Object.assign({ from: 10, to: 16 }, zonesFor("battery"))),
            gaugeCell("digital", 2, 6, qsTr("Lambda"), lambda.slice(), "\u03BB",
                      lambdaOptions)
        ]
    }

    function watched() {
        return {
            boost: ["id:13001", "id:7011"],
            battery: ["id:14001", "id:7008"],
            lambda: ["id:10001", "id:11544"],
            boostOptions: { from: -100, to: 200 },
            lambdaOptions: { from: 0.5, to: 2, description: qsTr("Commanded equivalence ratio") }
        }
    }

    function desktopCells() {
        const rpm = ["id:1001", "id:7003"]
        const degC = "\u00B0C"
        const { boost, battery, lambda, boostOptions, lambdaOptions } = watched()
        return [
            gaugeCell("shift-light", 12, 1, qsTr("Shift lights"), rpm.slice(), "RPM",
                      Object.assign({ count: 15 }, shiftBand)),
            gaugeCell("analog", 2, 8, qsTr("Engine speed"), rpm.slice(), "RPM",
                      Object.assign({ from: 0, to: 8000, majorStep: 1000, minorStep: 250,
                                     labelDivisor: 1000,
                                     caption: qsTr("\u00D71000 r/min"), peak: true,
                                     progress: true }, zonesFor("rpm"))),
            gaugeCell("analog", 2, 8, qsTr("Vehicle speed"), ["id:3001", "id:7004"], "km/h",
                      { from: 0, to: 260, majorStep: 20, minorStep: 10, peak: true }),
            gaugeCell("ring", 1, 4, qsTr("Coolant"), ["id:2001", "id:7002"], degC,
                      Object.assign({ from: 0, to: 130 }, zonesFor("coolant"))),
            gaugeCell("ring", 1, 4, qsTr("Oil temp"), ["id:9001", "id:7010"], degC,
                      Object.assign({ from: 0, to: 160 }, zonesFor("oil"))),
            gaugeCell("analog", 1, 4, qsTr("Boost"), boost.slice(), "kPa",
                      Object.assign({ caption: qsTr("Boost") }, boostOptions)),
            gaugeCell("digital", 1, 4, qsTr("IAT"), ["id:5001", "id:7005"], degC,
                      Object.assign({ from: 0, to: 120,
                                     description: qsTr("Intake air temperature") }, zonesFor("iat"))),
            gaugeCell("digital", 1, 4, qsTr("MAF"), ["id:8001", "id:7009"], "g/s",
                      { from: 0, to: 500, description: qsTr("Mass air flow") }),
            gaugeCell("digital", 1, 4, qsTr("Lambda"), lambda.slice(), "\u03BB", lambdaOptions),
            gaugeCell("digital", 1, 4, qsTr("Battery"), battery.slice(), "V",
                      Object.assign({ from: 10, to: 16 }, zonesFor("battery")))
        ]
    }

    function reset(form) {
        return builtIn(form)
    }

    readonly property var presets: [
        { key: "standard", label: qsTr("Standard") },
        { key: "temperatures", label: qsTr("Temperatures") },
        { key: "showcase", label: qsTr("Showcase") }
    ]

    function presetText(key, form) {
        if (!presets.some(p => p.key === key))
            return ""
        return Bridge.presetLayoutText(key, form)
    }

    function presetPage(key, form) {
        const r = importProblem(presetText(key, form), form, [])
        return r.problem === "" && r.doc.pages.length === 1 ? r.doc.pages[0] : null
    }

    function canonical(v) {
        if (Array.isArray(v))
            return "[" + v.map(canonical).join(",") + "]"
        if (isObject(v))
            return "{" + Object.keys(v).sort().filter(k => v[k] !== undefined)
                       .map(k => JSON.stringify(k) + ":" + canonical(v[k])).join(",") + "}"
        return JSON.stringify(v)
    }

    function matchesPreset(page, form) {
        if (!isObject(page) || !Array.isArray(page.cells))
            return false
        const mine = canonical(page.cells)
        return presets.some(p => {
            const q = presetPage(p.key, form)
            return q !== null && canonical(q.cells) === mine
        })
    }

    function losesNothing(page, form) {
        return isObject(page) && Array.isArray(page.cells)
               && (page.cells.length === 0 || matchesPreset(page, form))
    }

    function insertPages(doc, after, pages) {
        return write(doc, d => {
            if (!Number.isInteger(after) || after < -1 || after >= d.pages.length
                    || !Array.isArray(pages) || pages.length === 0 || !plain(pages))
                return false
            d.pages.splice(after + 1, 0, ...copy(pages))
            return true
        })
    }

    function replacePage(doc, page, with_) {
        return write(doc, d => {
            if (!hasPage(d, page) || !isObject(with_) || !Array.isArray(with_.cells)
                    || !plain(with_.cells))
                return false
            d.pages[page].cells = copy(with_.cells)
            return true
        })
    }

    function place(cells, columns) {
        const cols = isFinite(columns) ? Math.max(1, Math.floor(columns)) : 1
        const taken = []   // taken[y][x]
        const free = (x, y, w, h) => {
            for (let r = y; r < y + h; ++r) {
                for (let c = x; c < x + w; ++c) {
                    if (taken[r] && taken[r][c])
                        return false
                }
            }
            return true
        }
        const out = []
        for (const cell of cells) {
            const w = Math.min(cell.w, cols)
            const h = cell.h
            let spot = null
            for (let y = 0; spot === null; ++y) {
                for (let x = 0; x + w <= cols; ++x) {
                    if (free(x, y, w, h)) {
                        spot = { x: x, y: y, w: w, h: h }
                        break
                    }
                }
            }
            for (let r = spot.y; r < spot.y + h; ++r) {
                taken[r] = taken[r] || []
                for (let c = spot.x; c < spot.x + w; ++c)
                    taken[r][c] = true
            }
            out.push(spot)
        }
        return out
    }

    function seams(placed, boxes, columns) {
        const cols = isFinite(columns) ? Math.max(1, Math.floor(columns)) : 1
        const owner = []   // owner[y][x], the box drawn there
        let rows = 0
        boxes.forEach((b, i) => {
            rows = Math.max(rows, b.y + b.h)
            if (placed[i].kind === "blank")
                return
            for (let y = b.y; y < b.y + b.h; ++y) {
                owner[y] = owner[y] || []
                for (let x = b.x; x < b.x + b.w; ++x)
                    owner[y][x] = i
            }
        })
        const at = (x, y) => owner[y] && owner[y][x] !== undefined ? owner[y][x] : -1
        const out = []
        const runs = (vertical, line, span, differs) => {
            let start = -1
            for (let i = 0; i <= span; ++i) {
                if (i < span && differs(i)) {
                    if (start < 0)
                        start = i
                } else if (start >= 0) {
                    out.push({ vertical: vertical, x: vertical ? line : start,
                               y: vertical ? start : line, length: i - start })
                    start = -1
                }
            }
        }
        for (let c = 1; c < cols; ++c)
            runs(true, c, rows, y => at(c - 1, y) !== at(c, y))
        for (let r = 1; r < rows; ++r)
            runs(false, r, cols, x => at(x, r - 1) !== at(x, r))
        return out
    }

    function stretched(placed, boxes, columns, keepSquare) {
        const square = i => keepSquare === true && squareKinds.indexOf(placed[i].kind) >= 0
        const taken = []   // taken[y][x]
        let rows = 0
        let cols = isFinite(columns) ? Math.max(1, Math.floor(columns)) : 0
        for (const b of boxes) {
            rows = Math.max(rows, b.y + b.h)
            if (!isFinite(columns))
                cols = Math.max(cols, b.x + b.w)
            for (let y = b.y; y < b.y + b.h; ++y) {
                taken[y] = taken[y] || []
                for (let x = b.x; x < b.x + b.w; ++x)
                    taken[y][x] = true
            }
        }
        const emptyRow = (b, y) => {
            for (let x = b.x; x < b.x + b.w; ++x) {
                if (taken[y] && taken[y][x])
                    return false
            }
            return true
        }
        const down = boxes.map((b, i) => {
            let h = b.h
            if (placed[i].kind !== "blank" && !square(i)) {
                while (b.y + h < rows && emptyRow(b, b.y + h))
                    ++h
            }
            return { x: b.x, y: b.y, w: b.w, h: h }
        })
        const drawn = []   // drawn[y][x]
        for (const b of down) {
            for (let y = b.y; y < b.y + b.h; ++y) {
                drawn[y] = drawn[y] || []
                for (let x = b.x; x < b.x + b.w; ++x)
                    drawn[y][x] = true
            }
        }
        if (keepSquare === true) {
            down.forEach((b, i) => {
                if (placed[i].kind === "blank" || square(i))
                    return
                for (let free = true; free && b.x + b.w < cols;) {
                    for (let y = b.y; y < b.y + b.h && free; ++y)
                        free = !(drawn[y] && drawn[y][b.x + b.w])
                    if (free) {
                        for (let y = b.y; y < b.y + b.h; ++y)
                            drawn[y][b.x + b.w] = true
                        ++b.w
                    }
                }
            })
        }
        const aloneInRows = (b) => {
            for (let y = b.y; y < b.y + b.h; ++y) {
                for (let x = 0; x < cols; ++x) {
                    if (drawn[y] && drawn[y][x] && (x < b.x || x >= b.x + b.w))
                        return false
                }
            }
            return true
        }
        return down.map((b, i) => {
            const w = placed[i].kind !== "blank" && !square(i) && aloneInRows(b)
                      ? cols - b.x : b.w
            return { x: b.x, y: b.y, w: w, h: b.h }
        })
    }

    function write(doc, change) {
        if (documentProblem(doc) !== "")
            return copy(doc)
        const d = copy(doc)
        if (!change(d))
            return copy(doc)
        const out = copy(d)
        return documentProblem(out) === "" ? out : copy(doc)
    }

    function plain(v) {
        if (v === null || typeof v === "boolean" || typeof v === "string")
            return true
        if (typeof v === "number")
            return isFinite(v)
        if (Array.isArray(v))
            return v.every(e => plain(e))
        if (isObject(v) && Object.getPrototypeOf(v) === Object.prototype)
            return Object.keys(v).every(k => v[k] === undefined || plain(v[k]))
        return false
    }

    function copy(v) {
        return v === undefined ? undefined : JSON.parse(JSON.stringify(v))
    }

    function hasPage(doc, page) {
        return Number.isInteger(page) && page >= 0 && page < doc.pages.length
    }

    function hasCell(doc, page, index) {
        return hasPage(doc, page) && Number.isInteger(index) && index >= 0
               && index < doc.pages[page].cells.length
    }

    function isObject(v) {
        return v !== null && typeof v === "object" && !Array.isArray(v)
    }

    function clamp(v, lo, hi) {
        return Math.min(hi, Math.max(lo, v))
    }

    function codePoints(s) {
        return s.replace(/[\uD800-\uDBFF][\uDC00-\uDFFF]/g, "_").length
    }

    function utf8Bytes(s) {
        let n = 0
        for (let i = 0; i < s.length; ++i) {
            const u = s.charCodeAt(i)
            if (u < 0x80) {
                n += 1
            } else if (u < 0x800) {
                n += 2
            } else if (u >= 0xD800 && u <= 0xDBFF && i + 1 < s.length
                       && s.charCodeAt(i + 1) >= 0xDC00 && s.charCodeAt(i + 1) <= 0xDFFF) {
                n += 4
                ++i
            } else {
                n += 3
            }
        }
        return n
    }
}
