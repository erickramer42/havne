
import QtQuick
import QtQuick.Shapes
import App

Canvas {
    id: chart

    property var fetch: function(widthPx, endMs) { return [] }
    property var windowEnd: null
    property var layoutOpts: ({})
    property string emptyText: ""
    property real bandAlpha: 0.3
    property var drawn: null
    property bool holds: false
    property var held: null
    property var decorate: null
    property var decorateBelow: null
    property int paints: 0
    property real paintMs: 0
    property real paintMaxMs: 0
    property bool moving: false
    signal paintTook(real tookMs)
    antialiasing: !moving
    onMovingChanged: if (!moving) requestPaint()

    readonly property real zoom: Theme.zoom
    property real shownW: 0
    property real shownH: 0
    width: shownW * zoom
    height: shownH * zoom
    scale: 1 / zoom
    transformOrigin: Item.TopLeft
    renderStrategy: Canvas.Immediate

    property var tracePaths: []
    Shape {
        id: traceShape
        objectName: "chartTraces"
        width: chart.shownW
        height: chart.shownH
        scale: chart.zoom
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer
    }
    Canvas {
        id: marks
        objectName: "chartMarks"
        visible: chart.decorate !== null
        width: chart.width
        height: chart.height
        antialiasing: chart.antialiasing
        renderStrategy: Canvas.Immediate
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            ctx.scale(chart.zoom, chart.zoom)
            ctx.font = ChartLayout.labelPx + "px " + (Theme.fontFamily || "sans-serif")
            if (chart.drawn && chart.decorate)
                chart.decorate(ctx, chart.drawn)
        }
    }
    Component {
        id: tracePath
        ShapePath {
            fillColor: "transparent"
            strokeColor: "transparent"
            strokeWidth: 0
            capStyle: ShapePath.FlatCap
            joinStyle: ShapePath.MiterJoin
            PathMultiline { paths: [] }
        }
    }

    function repaintMarks() {
        marks.requestPaint()
    }

    function pathsFor(i) {
        while (tracePaths.length <= i) {
            const set = { line: tracePath.createObject(traceShape),
                          fill: tracePath.createObject(traceShape),
                          edge: tracePath.createObject(traceShape) }
            traceShape.data.push(set.fill)
            traceShape.data.push(set.line)
            traceShape.data.push(set.edge)
            tracePaths.push(set)
        }
        return tracePaths[i]
    }

    function stroke(path, color, width, dash, lines) {
        path.strokeColor = lines.length > 0 ? color : "transparent"
        path.strokeWidth = width
        path.strokeStyle = dash.length > 0 ? ShapePath.DashLine : ShapePath.SolidLine
        if (dash.length > 0)
            path.dashPattern = dash.map(d => d / width)
        path.pathElements[0].paths = lines
    }

    function setTraces(traces) {
        const pts = list => list.map(p => Qt.point(p.x, p.y))
        for (let i = 0; i < traces.length; ++i) {
            const tr = traces[i]
            const set = pathsFor(i)
            const color = Theme.seriesColor(tr.slot)
            const dash = tr.dash !== undefined ? tr.dash : Theme.seriesDash(tr.slot)
            const lines = [], fills = [], edges = []
            for (const piece of tr.pieces) {
                if (!piece.band) {
                    lines.push(pts(piece.points))
                    continue
                }
                fills.push(pts(piece.top.concat(piece.bottom.slice().reverse())))
                edges.push(pts(piece.top))
                edges.push(pts(piece.bottom))
            }
            stroke(set.line, color, ChartLayout.lineW, dash, lines)
            stroke(set.edge, color, ChartLayout.bandEdgeW, dash, edges)
            const c = Qt.color(color)
            set.fill.fillColor = fills.length > 0 ? Qt.rgba(c.r, c.g, c.b, chart.bandAlpha)
                                                  : "transparent"
            set.fill.pathElements[0].paths = fills
        }
        for (let i = traces.length; i < tracePaths.length; ++i) {
            for (const path of [tracePaths[i].line, tracePaths[i].fill, tracePaths[i].edge]) {
                path.strokeColor = "transparent"
                path.fillColor = "transparent"
                path.pathElements[0].paths = []
            }
        }
    }

    onPaint: {
        const begun = Date.now()
        draw()
        if (marks.visible)
            marks.requestPaint()
        const took = Date.now() - begun
        paints += 1
        paintMs += took
        paintMaxMs = Math.max(paintMaxMs, took)
        paintTook(took)
    }

    property real digitW: 0
    property var digitWs: []
    readonly property var runPattern: /[0-9]+|[^0-9]+/g

    function setDigitW(ctx) {
        const ws = []
        for (let d = 0; d < 10; ++d)
            ws.push(ctx.measureText(String(d)).width)
        digitWs = ws
        digitW = Math.max.apply(null, ws)
    }

    function runsOf(text) {
        return text.match(runPattern) || []
    }

    function isDigits(run) {
        return run.charCodeAt(0) >= 48 && run.charCodeAt(0) <= 57
    }

    function tabularWidth(ctx, text) {
        let w = 0
        for (const run of runsOf(text))
            w += isDigits(run) ? run.length * digitW : ctx.measureText(run).width
        return w
    }

    function tabularText(ctx, text, x, y) {
        const align = ctx.textAlign
        let at = x
        if (align === "right")
            at -= tabularWidth(ctx, text)
        else if (align === "center")
            at -= tabularWidth(ctx, text) / 2
        ctx.textAlign = "left"
        for (const run of runsOf(text)) {
            if (!isDigits(run)) {
                ctx.fillText(run, at, y)
                at += ctx.measureText(run).width
                continue
            }
            for (const c of run) {
                ctx.fillText(c, at + (digitW - digitWs[c.charCodeAt(0) - 48]) / 2, y)
                at += digitW
            }
        }
        ctx.textAlign = align
    }

    function draw() {
        const ctx = getContext("2d")
        ctx.reset()
        ctx.scale(zoom, zoom)
        ctx.fillStyle = Theme.surface
        ctx.fillRect(0, 0, shownW, shownH)

        const end = chart.windowEnd ? chart.windowEnd() : -1
        const series = chart.fetch(Math.ceil(shownW), end)
        if (!series || series.length === 0) {
            chart.drawn = null
            setTraces([])
            ctx.fillStyle = Theme.textDim
            ctx.font = Theme.fontCaption + "px " + (Theme.fontFamily || "sans-serif")
            ctx.textAlign = "center"
            ctx.fillText(chart.emptyText, shownW / 2, shownH / 2)
            return
        }

        ctx.font = ChartLayout.labelPx + "px " + (Theme.fontFamily || "sans-serif")   // measured and drawn in
        setDigitW(ctx)
        const opts = { measure: text => tabularWidth(ctx, text) }
        for (const k in chart.layoutOpts)
            opts[k] = chart.layoutOpts[k]
        if (end >= 0)
            opts.windowEndMs = end
        if (chart.holds)
            opts.held = chart.held
        const l = ChartLayout.layout(series, shownW, shownH, opts)
        chart.drawn = l
        if (l && chart.holds)
            chart.held = l.held
        if (!l) {
            setTraces([])
            return
        }

        ctx.strokeStyle = Theme.bg
        ctx.lineWidth = 1
        ctx.beginPath()
        for (const gy of l.hGrid) {
            ctx.moveTo(l.left, gy)
            ctx.lineTo(l.left + l.plotW, gy)
        }
        for (const tick of l.ticks) {
            ctx.moveTo(tick.x, l.top)
            ctx.lineTo(tick.x, l.top + l.plotH)
        }
        ctx.stroke()

        if (l.seams.length > 0) {
            ctx.strokeStyle = Theme.outline
            ctx.beginPath()
            for (const sy of l.seams) {
                ctx.moveTo(0, Math.round(sy) + 0.5)
                ctx.lineTo(l.left + l.plotW, Math.round(sy) + 0.5)
            }
            ctx.stroke()
        }

        if (chart.decorateBelow)
            chart.decorateBelow(ctx, l)

        ctx.fillStyle = Theme.textDim
        ctx.textBaseline = "top"
        for (const tick of l.ticks) {
            if (!tick.captioned) continue
            ctx.textAlign = tick.align
            tabularText(ctx, tick.caption, tick.x, l.top + l.plotH + 3)
        }
        for (const pane of l.panes) {
            if (pane.label !== "") {
                ctx.textAlign = "left"
                ctx.textBaseline = "top"
                tabularText(ctx, pane.label, 0, pane.top)
            }
            ctx.textAlign = "right"
            ctx.textBaseline = "middle"
            for (const tick of pane.ticks) {
                if (tick.captioned)
                    tabularText(ctx, tick.caption, l.left - ChartLayout.axisGap, tick.y)
            }
        }

        setTraces(l.traces)

        ctx.lineWidth = 1
        ctx.textAlign = "left"
        ctx.textBaseline = "middle"
        for (const tr of l.traces) {
            if (!tr.labeled) continue   // no room: its row shows the value
            const c = Theme.seriesColor(tr.slot)
            ctx.strokeStyle = c
            ctx.setLineDash(tr.dash !== undefined ? tr.dash : Theme.seriesDash(tr.slot))
            ctx.beginPath()
            ctx.moveTo(l.labelX, tr.labelY)
            ctx.lineTo(l.labelX + ChartLayout.swatchW, tr.labelY)
            ctx.stroke()
            ctx.fillStyle = c
            tabularText(ctx, tr.label, l.labelX + ChartLayout.swatchW + 4, tr.labelY)
        }
        ctx.setLineDash([])
    }

    Connections {
        target: Theme
        function onActiveChanged() { chart.requestPaint() }
    }
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    Component.onCompleted: requestPaint()
}
