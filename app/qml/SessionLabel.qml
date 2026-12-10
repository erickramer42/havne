
pragma Singleton
import QtQuick

QtObject {
    function address(label) {
        const at = label.indexOf("?")
        if (at < 0)
            return label
        const kept = label.slice(at + 1).split("&")
                          .filter(p => p !== "" && !p.startsWith("profile="))
        return kept.length > 0 ? label.slice(0, at + 1) + kept.join("&")
                               : label.slice(0, at)
    }

    function nameIn(names, key) {
        return Object.prototype.hasOwnProperty.call(names, key) ? names[key] : undefined
    }
    function decoded(text) {
        try {
            return decodeURIComponent(text)
        } catch (e) {
            return text
        }
    }

    function reads(profile, profileNames, vehicleLabel) {
        const plugin = nameIn(profileNames, profile)
        if (plugin === undefined)
            return ""
        return vehicleLabel !== "" && vehicleLabel !== plugin ? vehicleLabel + " · " + plugin : plugin
    }
}
