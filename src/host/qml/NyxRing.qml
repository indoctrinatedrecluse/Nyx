import QtQuick

// ring primitive: a circular gauge drawn as an arc. Angles are degrees measured
// clockwise from 12 o'clock (startAngle 0, sweep 360 is a full circle). The
// "value" property is the only bindable one.
Item {
    id: root

    property real value: 0
    property real min: 0
    property real max: 1
    property real startAngle: 0
    property real sweep: 360
    property real thickness: 8
    property color color: "#4fd1c5"
    property color track: "transparent"
    property bool roundCap: true
    property int smoothMs: 0

    Behavior on value { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }

    onValueChanged: canvas.requestPaint()
    onMinChanged: canvas.requestPaint()
    onMaxChanged: canvas.requestPaint()
    onStartAngleChanged: canvas.requestPaint()
    onSweepChanged: canvas.requestPaint()
    onThicknessChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()
    onTrackChanged: canvas.requestPaint()
    onRoundCapChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        antialiasing: true
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            if (width <= 0 || height <= 0 || root.thickness <= 0) return;
            var cx = width / 2;
            var cy = height / 2;
            var r = Math.min(width, height) / 2 - root.thickness / 2;
            if (r <= 0) return;
            var toRad = Math.PI / 180;
            // 0 degrees is 12 o'clock, positive angles run clockwise.
            var a0 = (root.startAngle - 90) * toRad;
            var total = (root.startAngle + root.sweep - 90) * toRad;
            ctx.lineWidth = root.thickness;
            ctx.lineCap = root.roundCap ? "round" : "butt";
            ctx.strokeStyle = root.track;
            ctx.beginPath();
            if (root.sweep >= 359.99) ctx.arc(cx, cy, r, 0, Math.PI * 2, false);
            else ctx.arc(cx, cy, r, a0, total, false);
            ctx.stroke();

            var frac = 0;
            if (root.max > root.min)
                frac = (root.value - root.min) / (root.max - root.min);
            frac = Math.max(0, Math.min(1, frac));
            if (frac > 0) {
                ctx.strokeStyle = root.color;
                ctx.beginPath();
                if (root.sweep * frac >= 359.99) {
                    ctx.arc(cx, cy, r, 0, Math.PI * 2, false);
                } else {
                    ctx.arc(cx, cy, r, a0, a0 + (total - a0) * frac, false);
                }
                ctx.stroke();
            }
        }
    }
}
