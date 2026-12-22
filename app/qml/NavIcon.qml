import QtQuick
import QtQuick.Shapes

Shape {
    id: icon
    property string name: ""
    property color color: Theme.text
    readonly property var paths: ({
        home: "M3 11 L12 4 L21 11 M5.5 9.5 L5.5 20 L18.5 20 L18.5 9.5 M10 20 L10 14 L14 14 L14 20",
        dashboard: "M4.5 17 A8.5 8.5 0 1 1 19.5 17 M12 15 L16 9 M3 20 L21 20",
        live: "M2 12 L6 12 L9 5 L14 19 L17 12 L22 12",
        diagnostics: "M12 3 L22 20 L2 20 Z M12 9 L12 14 M12 16.5 L12 17.5",
        activity: "M4 6 L20 6 M4 12 L20 12 M4 18 L14 18",
        recordings: "M12 4 A8 8 0 1 0 12 20 A8 8 0 1 0 12 4 M12 9 A3 3 0 1 0 12 15 A3 3 0 1 0 12 9",
        settings: "M4 7 L20 7 M4 17 L20 17 M9 4 L9 10 M15 14 L15 20",
        menu: "M4 6 L20 6 M4 12 L20 12 M4 18 L20 18",
        collapse: "M14 6 L8 12 L14 18 M19 6 L19 18",
        expand: "M10 6 L16 12 L10 18 M5 6 L5 18"
    })

    implicitWidth: 24
    implicitHeight: 24
    preferredRendererType: Shape.CurveRenderer
    Accessible.ignored: true

    ShapePath {
        strokeColor: icon.color
        strokeWidth: 1.8
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        scale: Qt.size(icon.width / 24, icon.height / 24)
        PathSvg { path: icon.paths[icon.name] ?? "" }
    }
}
