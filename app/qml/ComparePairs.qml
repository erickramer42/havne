
pragma Singleton
import QtQml
import App

QtObject {
    function idOf(s) {
        return s.key !== undefined && s.key !== "" ? s.key : s.name
    }
    function made(here, there) {
        return there.state === RecordingView.Open ? Array.from(here.pairsWith(there)) : []
    }
    function pairOf(pairs, index) {
        const j = pairs[index]
        return j === undefined || j < 0 ? undefined : j
    }
    function numbers(list) {
        return list.filter(s => !s.isText)
    }
    function alignId(list, id, name) {
        if (id === "" || list.some(s => idOf(s) === id))
            return id
        const named = list.filter(s => s.name === name)
        return named.length === 1 ? idOf(named[0]) : id
    }
}
