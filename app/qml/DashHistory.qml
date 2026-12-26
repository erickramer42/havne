
import QtQuick

pragma ComponentBehavior: Bound

Item {
    id: part
    required property DashboardPage host
    visible: false

    property var undoStack: []       // [{ text, step }], the newest last
    property var redoStack: []
    property string lastKey: ""      // the last step's grouping key
    property double lastAt: 0        // when it was made (Date.now())
    readonly property int undoLimit: 50
    readonly property int groupMs: 1500
    property int undoLineMs: 5000    // the line's time; a test shortens it
    property string undoLine: ""     // the line's words; "" hides it
    readonly property bool canUndo: undoStack.length > 0
    readonly property bool canRedo: redoStack.length > 0
    readonly property string undoWords: canUndo ? undoStack[undoStack.length - 1].step.words : ""
    readonly property string redoWords: canRedo ? redoStack[redoStack.length - 1].step.words : ""
    readonly property var steppedOptions: ["decimals", "peak", "cells", "digits", "window",
                                           "count", "marks", "vertical"]
    readonly property var optionWords: ({
        "from": qsTr("range"), "to": qsTr("range"), "coldBelow": qsTr("zones"),
        "warnFrom": qsTr("zones"), "dangerFrom": qsTr("zones"), "warnBelow": qsTr("zones"),
        "dangerBelow": qsTr("zones"), "decimals": qsTr("decimals"),
        "peak": qsTr("peak hold"), "color": qsTr("color"), "majorStep": qsTr("major step"),
        "minorStep": qsTr("major step"), "labelDivisor": qsTr("major step"),
        "caption": qsTr("caption"), "description": qsTr("description"), "cells": qsTr("cells"),
        "rise": qsTr("curve"), "digits": qsTr("digits"), "window": qsTr("window"),
        "vertical": qsTr("standing up"), "marks": qsTr("scale marks"), "count": qsTr("lights")
    })

    function stepOf(key, words, cell, cellAfter, pageAfter) {
        return { key: key, words: words, page: part.host.pageIndex,
                 pageAfter: pageAfter ?? part.host.pageIndex, cell: cell, cellAfter: cellAfter }
    }

    function shownText() {
        return part.host.problem !== "" ? String(part.host.layoutStore[part.host.formKey] ?? "")
                                        : DashboardBook.serialize(part.host.doc)
    }
    function record(before, after, step) {
        const now = Date.now()
        const n = undoStack.length
        if (n > 0 && step.key !== "" && step.key === lastKey && now - lastAt <= groupMs) {
            const top = undoStack[n - 1]
            const rest = undoStack.slice(0, n - 1)
            if (after === top.text) {
                undoStack = rest
                lastKey = ""
            } else {
                undoStack = rest.concat([{ text: top.text, step: Object.assign({}, top.step,
                    { pageAfter: step.pageAfter, cellAfter: step.cellAfter }) }])
                lastKey = step.key
            }
        } else {
            undoStack = undoStack.concat([{ text: before, step: step }]).slice(-undoLimit)
            lastKey = step.key
        }
        lastAt = now
        redoStack = []
        if (part.host.editing)
            undoLine = ""
        else
            showLine(step.words.charAt(0).toUpperCase() + step.words.slice(1))
    }
    function restore(text) {
        part.host.layoutStore[part.host.formKey] = text
        if (part.host.problem !== "")
            showStoredLayout()
        else
            part.host.doc = DashboardBook.parse(text, part.host.form).doc
    }
    function showStoredLayout() {
        part.host.doc = Qt.binding(() => part.host.parsed.doc)
    }
    function travel(text, page, cell, toPage, toCell) {
        const shown = part.host.panel
        const follows = part.host.selected >= 0 && part.host.selected === cell && page === part.host.pageIndex
                        && (shown === "cell" || shown === "")
        restore(text)
        part.host.goTo(toPage)
        if (follows && toCell >= 0 && toCell < part.host.shownCells.length) {
            part.host.selected = toCell
            part.host.panel = shown
            return
        }
        part.host.panel = ""
        part.host.addKind = ""
        part.host.selected = -1
    }
    function undo() {
        part.host.commitTyping()
        if (!canUndo)
            return
        const top = undoStack[undoStack.length - 1]
        const s = top.step
        undoStack = undoStack.slice(0, -1)
        redoStack = redoStack.concat([{ text: shownText(), step: s }])
        travel(top.text, s.pageAfter, s.cellAfter, s.page, s.cell)
        lastKey = ""
        showLine(qsTr("Undid: %1").arg(s.words))
    }
    function redo() {
        part.host.commitTyping()
        if (!canRedo)
            return
        const top = redoStack[redoStack.length - 1]
        const s = top.step
        redoStack = redoStack.slice(0, -1)
        undoStack = undoStack.concat([{ text: shownText(), step: s }])
        travel(top.text, s.page, s.cell, s.pageAfter, s.cellAfter)
        lastKey = ""
        showLine(qsTr("Redid: %1").arg(s.words))
    }
    function clearHistory() {
        undoStack = []
        redoStack = []
        lastKey = ""
        undoLine = ""
    }
    function showLine(words) {
        undoLine = words
        undoLineTimer.restart()
    }
    Timer {
        id: undoLineTimer
        interval: part.undoLineMs
        onTriggered: part.undoLine = ""
    }
}
