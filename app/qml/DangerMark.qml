
import QtQuick
import QtQuick.Shapes

Item {
    id: mark
    objectName: "dangerMark"

    property real size: 16
    property color color: Theme.gaugeDanger
    property color cutout: Theme.surface

    implicitWidth: size
    implicitHeight: size
    width: size
    height: size

    Accessible.ignored: true

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: mark.color
            strokeWidth: Math.max(1, mark.size * 0.08)
            joinStyle: ShapePath.RoundJoin
            fillColor: mark.color
            startX: mark.width / 2; startY: mark.size * 0.06
            PathLine { x: mark.width - mark.size * 0.04; y: mark.height - mark.size * 0.08 }
            PathLine { x: mark.size * 0.04; y: mark.height - mark.size * 0.08 }
            PathLine { x: mark.width / 2; y: mark.size * 0.06 }
        }
    }
    Text {
        textFormat: Text.PlainText
        anchors.horizontalCenter: parent.horizontalCenter
        y: mark.size * 0.30
        text: "!"
        Accessible.ignored: true
        font.pixelSize: mark.size * 0.62
        font.weight: Font.Bold
        color: mark.cutout
    }
}
