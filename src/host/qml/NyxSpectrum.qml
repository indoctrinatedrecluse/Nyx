import QtQuick

// spectrum primitive: a row of vertical bars. With real values (0..1) from an
// analysis stream it renders those; otherwise, with idle = true, it shows a
// calm animated idle pattern so the element is never an empty hole.
Item {
    id: root

    property var values: null
    property int bars: 24
    property real gap: 3
    property color color: "#4fd1c5"
    property real barRadius: 1
    property bool idle: true

    property real phase: 0

    onValuesChanged: canvas.requestPaint()
    onBarsChanged: canvas.requestPaint()
    onGapChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()
    onBarRadiusChanged: canvas.requestPaint()
    onIdleChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()

    Timer {
        interval: 50
        repeat: true
        running: root.idle && root.visible
        onTriggered: {
            root.phase = (root.phase + 0.04) % 1;
            canvas.requestPaint();
        }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        antialiasing: true
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            if (width <= 0 || height <= 0) return;
            var n = Math.max(2, root.bars);
            var gap = Math.max(0, root.gap);
            var bw = (width - gap * (n - 1)) / n;
            if (bw <= 0) return;
            ctx.fillStyle = root.color;
            var vals = root.values;
            var have = vals && vals.length > 0;
            for (var i = 0; i < n; ++i) {
                var v = 0;
                if (have) {
                    v = Number(vals[i % vals.length]);
                } else if (root.idle) {
                    var t = root.phase * Math.PI * 2;
                    v = 0.5
                        + 0.3 * Math.sin(i * 0.6 + t)
                        + 0.2 * Math.cos(i * 0.23 - t * 0.7)
                        + 0.1 * Math.sin(i * 1.7 + t * 2.0);
                }
                if (!isFinite(v)) v = 0;
                v = Math.max(0.02, Math.min(1, v));
                var h = Math.max(2, height * v);
                var x = i * (bw + gap);
                var y = height - h;
                var r = Math.min(root.barRadius, bw / 2, h / 2);
                ctx.beginPath();
                ctx.moveTo(x + r, y);
                ctx.lineTo(x + bw - r, y);
                ctx.quadraticCurveTo(x + bw, y, x + bw, y + r);
                ctx.lineTo(x + bw, y + h - r);
                ctx.quadraticCurveTo(x + bw, y + h, x + bw - r, y + h);
                ctx.lineTo(x + r, y + h);
                ctx.quadraticCurveTo(x, y + h, x, y + h - r);
                ctx.lineTo(x, y + r);
                ctx.quadraticCurveTo(x, y, x + r, y);
                ctx.closePath();
                ctx.fill();
            }
        }
    }
}
