
import QtQuick

Instantiator {
    id: hub

    component Entry: QtObject {
        required property int id           // core's def ID
        required property string ref        // ADR-0057's ref, "" for none
        required property string name
        required property string label      // an enum value's label, "" none
        required property string signalLabel
        required property string unit       // as displayed, from core
        required property int unitSystem
        required property double value
        required property double windowHigh  // the last window's highest
        required property double windowLow   // and lowest
        required property int decimals      // core's decimal_places
        required property bool hasValue
        required property double ageMs   // -1 = never arrived
        required property bool hidden    // the ECU lacks it
        required property bool unasked   // the session's focus leaves it unasked
        required property string refusedCode // the ECU's refusal ("7F 22 31"), "" none
        required property bool isText
        required property bool isEnum
        required property double rangeLow
        required property double rangeHigh
    }

    property var byRef: ({})

    readonly property int fileIdBase: 30000

    function refsOf(entry) {
        if (entry.ref === "") return []
        if (entry.ref.startsWith("key:") && entry.id < fileIdBase)
            return [entry.ref, "id:" + entry.id]
        return [entry.ref]
    }

    model: Bridge.signalModel
    delegate: Entry {}

    onObjectAdded: (index, object) => {
        const entry = object as Entry
        const refs = hub.refsOf(entry)
        if (refs.length === 0) return
        const m = Object.assign({}, hub.byRef)
        for (const ref of refs) m[ref] = entry
        hub.byRef = m
    }
    onObjectRemoved: (index, object) => {
        const entry = object as Entry
        const m = Object.assign({}, hub.byRef)
        let changed = false
        for (const ref of hub.refsOf(entry)) {
            if (hub.byRef[ref] !== entry) continue
            delete m[ref]
            changed = true
        }
        if (changed) hub.byRef = m
    }

    function lookup(refs) {
        for (const ref of refs ?? []) {
            if (!Object.prototype.hasOwnProperty.call(byRef, ref)) continue
            const e = byRef[ref]
            if (e) return e
        }
        return null
    }
}
