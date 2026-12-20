import QtQuick

// dial primitive: a ring gauge that doubles as a rotary control. Vertical drag
// changes the value; "committed(value)" carries the new value to the theme's
// command binding. With live = true the signal is emitted on every move,
// otherwise once on release.
Item {
    id: root

    property real value: 0
    property real min: 0
    property real max: 1
    property real startAngle: -135
    property real sweep: 270
    property real thickness: 10
    property color color: "#ffb347"
    property color track: "transparent"
    property bool roundCap: true
    property real sensitivity: 160
    property bool live: true
    property int smoothMs: 0

    signal committed(real value)

    property bool isDragging: false
    property real dragStartY: 0
    property real dragStartValue: 0
    property real dragValue: 0
    readonly property real shownValue: isDragging ? dragValue : value

    Behavior on value { enabled: root.smoothMs > 0 && !root.isDragging; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }

    onShownValueChanged: canvas.requestPaint()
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
                frac = (root.shownValue - root.min) / (root.max - root.min);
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

    MouseArea {
        anchors.fill: parent
        preventStealing: true
        onPressed: function(mouse) {
            root.isDragging = true;
            root.dragStartY = mouse.y;
            root.dragStartValue = root.value;
            root.dragValue = root.value;
            canvas.requestPaint();
        }
        onPositionChanged: function(mouse) {
            if (!root.isDragging) return;
            var span = root.max - root.min;
            var delta = (root.dragStartY - mouse.y) / Math.max(1, root.sensitivity) * span;
            var v = root.dragStartValue + delta;
            v = Math.max(root.min, Math.min(root.max, v));
            root.dragValue = v;
            canvas.requestPaint();
            if (root.live) root.committed(v);
        }
        onReleased: {
            if (!root.isDragging) return;
            root.isDragging = false;
            root.committed(root.dragValue);
        }
        onCanceled: root.isDragging = false
    }
}
