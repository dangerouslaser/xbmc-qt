import QtQuick
import QtQuick.Shapes

// A five-pointed star, drawn as a vector shape.
Shape {
    id: star

    property real size: 24
    property color color: Style.accent

    width: size
    height: size
    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        strokeWidth: -1
        fillColor: star.color

        PathPolyline {
            path: {
                const points = []
                const r = star.size / 2, inner = r * 0.45
                for (let i = 0; i <= 10; ++i) {
                    const radius = i % 2 === 0 ? r : inner
                    const angle = -Math.PI / 2 + i * Math.PI / 5
                    points.push(Qt.point(r + radius * Math.cos(angle), r + radius * Math.sin(angle)))
                }
                return points
            }
        }
    }
}
