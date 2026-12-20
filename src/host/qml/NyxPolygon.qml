import QtQuick

// polygon primitive: a free-form filled path drawn from points in element
// pixels, with an optional gradient and stroke. Clickable like a rect.
Item {
    id: root

    property var points: []                 // [[x, y], ...] in element pixels, at least three
    property color fillColor: "#ffffff"
    property var gradientStops: []          // [[position 0..1, "#aarrggbb"], ...] 2..4 stops
    property bool gradientHorizontal: false
    property color strokeColor: "transparent"
    property real strokeWidth: 0
    property int smoothMs: 0
    property bool interactive: false

    signal clicked()
    signal pressed()
    signal released()

    onPointsChanged: canvas.requestPaint()
    onFillColorChanged: canvas.requestPaint()
    onGradientStopsChanged: canvas.requestPaint()
    onGradientHorizontalChanged: canvas.requestPaint()
    onStrokeColorChanged: canvas.requestPaint()
    onStrokeWidthChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()

    Behavior on fillColor { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }
    Behavior on strokeColor { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }
    Behavior on x { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on y { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on width { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on height { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on rotation { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on scale { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }

    Canvas {
        id: canvas
        anchors.fill: parent
        antialiasing: true
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            var pts = root.points;
            if (!pts || pts.length < 3) return;
            ctx.beginPath();
            ctx.moveTo(pts[0][0], pts[0][1]);
            for (var i = 1; i < pts.length; ++i)
                ctx.lineTo(pts[i][0], pts[i][1]);
            ctx.closePath();
            var stops = root.gradientStops;
            if (stops && stops.length >= 2) {
                var g = root.gradientHorizontal
                        ? ctx.createLinearGradient(0, 0, width, 0)
                        : ctx.createLinearGradient(0, 0, 0, height);
                for (var k = 0; k < stops.length; ++k)
                    g.addColorStop(Math.max(0, Math.min(1, stops[k][0])), stops[k][1]);
                ctx.fillStyle = g;
            } else {
                ctx.fillStyle = root.fillColor;
            }
            ctx.fill();
            if (root.strokeWidth > 0 && root.strokeColor.a > 0) {
                ctx.lineWidth = root.strokeWidth;
                ctx.lineJoin = "round";
                ctx.lineCap = "round";
                ctx.strokeStyle = root.strokeColor;
                ctx.stroke();
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.interactive
        hoverEnabled: root.interactive
        onClicked: root.clicked()
        onPressed: root.pressed()
        onReleased: root.released()
    }
}
