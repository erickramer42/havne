pragma Singleton
import QtQuick

QtObject {
    function valueText(v, decimals, unit) {
        const n = Number(v).toLocaleString(Qt.locale(), 'f', decimals)
        return unit !== "" ? n + " " + unit : n
    }

    function numberOf(text) {
        const t = String(text).trim()
        if (t === "")
            return NaN
        try {
            return Number.fromLocaleString(Qt.locale(), t)
        } catch (e) {
            const v = Number(t)
            return isFinite(v) ? v : NaN
        }
    }
}
