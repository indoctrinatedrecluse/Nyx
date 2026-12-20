import QtQuick

// glow primitive: a soft radial light that fades to transparent at the box
// edge. tint and intensity are bindable; the builder's animation and geometry
// properties (opacity, scale, ...) apply as usual.
Item {
    id: root

    property color tint: "#ffffff"
    property real intensity: 0.8
    property int smoothMs: 0

    onTintChanged: canvas.requestPaint()
    onIntensityChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()

    Behavior on tint { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }
    Behavior on intensity { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on x { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on y { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on width { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on height { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on rotation { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on scale { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }

    function __rgba(hex, alpha) {
        var s = ("" + hex).trim();
        if (s.charAt(0) === "#") s = s.substring(1);
        if (s.length === 3) s = s.charAt(0) + s.charAt(0) + s.charAt(1) + s.charAt(1) + s.charAt(2) + s.charAt(2);
        if (s.length === 8) s = s.substring(2);
        if (s.length !== 6) return "rgba(255,255,255," + alpha + ")";
        var r = parseInt(s.substring(0, 2), 16);
        var g = parseInt(s.substring(2, 4), 16);
        var b = parseInt(s.substring(4, 6), 16);
        return "rgba(" + r + "," + g + "," + b + "," + Math.max(0, Math.min(1, alpha)) + ")";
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
            if (width <= 0 || height <= 0 || root.intensity <= 0) return;
            var a = Math.max(0, Math.min(1, root.intensity));
            ctx.save();
            ctx.translate(width / 2, height / 2);
            ctx.scale(width / 2, height / 2);
            var g = ctx.createRadialGradient(0, 0, 0, 0, 0, 1);
            g.addColorStop(0.0, root.__rgba(root.tint, a));
            g.addColorStop(0.28, root.__rgba(root.tint, a * 0.62));
            g.addColorStop(0.58, root.__rgba(root.tint, a * 0.24));
            g.addColorStop(0.82, root.__rgba(root.tint, a * 0.06));
            g.addColorStop(1.0, root.__rgba(root.tint, 0));
            ctx.fillStyle = g;
            ctx.beginPath();
            ctx.arc(0, 0, 1, 0, Math.PI * 2, false);
            ctx.fill();
            ctx.restore();
        }
    }
}
