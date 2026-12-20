import QtQuick

// aurora primitive: slow flowing ribbons of light. Colors alternate across the
// bands, speed and amplitude are bindable, and the bands are drawn additively
// so overlapping ribbons brighten each other.
Item {
    id: root

    property var ribbonColors: ["#5ce1e6", "#b18cff"]
    property int bands: 3
    property real speed: 0.35
    property real amplitude: 0.28
    property int smoothMs: 0

    property real clock: 0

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

    onRibbonColorsChanged: canvas.requestPaint()
    onBandsChanged: canvas.requestPaint()
    onSpeedChanged: canvas.requestPaint()
    onAmplitudeChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()

    Behavior on speed { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on amplitude { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on x { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on y { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on width { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on height { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on rotation { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on scale { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }

    Timer {
        interval: 33
        repeat: true
        running: root.visible && root.speed > 0
        onTriggered: {
            root.clock += 0.033;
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
            var w = width, h = height;
            if (w <= 0 || h <= 0) return;
            var colors = root.ribbonColors && root.ribbonColors.length >= 2 ? root.ribbonColors : ["#5ce1e6", "#b18cff"];
            var bandCount = Math.max(1, root.bands);
            var amp = root.amplitude * h * 0.42;
            var t = root.clock;
            var sp = root.speed;
            var steps = 30;
            var passes = [[1.0, 0.10], [0.55, 0.17], [0.24, 0.27]];
            ctx.globalCompositeOperation = "lighter";
            for (var b = 0; b < bandCount; ++b) {
                var base = h * (0.14 + 0.72 * (b + 0.5) / bandCount);
                var phase = b * 1.9;
                var c0 = colors[b % colors.length];
                var c1 = colors[(b + 1) % colors.length];
                var c2 = colors[(b + 2) % colors.length];
                var pts = [];
                for (var s = 0; s <= steps; ++s) {
                    var u = s / steps;
                    var wave = 0.62 * Math.sin(u * Math.PI * 2.2 + t * sp * (0.55 + 0.1 * b) + phase)
                             + 0.38 * Math.sin(u * Math.PI * 5.1 - t * sp * (0.38 + 0.07 * b) + phase * 1.3);
                    pts.push([u * w, base + wave * amp]);
                }
                for (var pi = 0; pi < passes.length; ++pi) {
                    var thick = h * 0.16 * passes[pi][0];
                    var a = passes[pi][1];
                    ctx.beginPath();
                    ctx.moveTo(pts[0][0], pts[0][1] - thick);
                    for (var i = 1; i <= steps; ++i)
                        ctx.lineTo(pts[i][0], pts[i][1] - thick);
                    for (var i = steps; i >= 0; --i)
                        ctx.lineTo(pts[i][0], pts[i][1] + thick);
                    ctx.closePath();
                    var g = ctx.createLinearGradient(0, 0, w, 0);
                    g.addColorStop(0, root.__rgba(c0, 0));
                    g.addColorStop(0.22, root.__rgba(c0, a));
                    g.addColorStop(0.55, root.__rgba(c1, a));
                    g.addColorStop(0.82, root.__rgba(c2, a));
                    g.addColorStop(1, root.__rgba(c2, 0));
                    ctx.fillStyle = g;
                    ctx.fill();
                }
            }
            ctx.globalCompositeOperation = "source-over";
        }
    }
}
