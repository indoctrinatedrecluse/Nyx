import QtQuick

// wave primitive: a perspective wireframe terrain. Rows recede toward a
// horizon and ripple with layered sines; vertical wires connect the rows.
// waveColor (bindable), speed and amplitude (bindable) react to player state.
Item {
    id: root

    property color waveColor: "#8ff7ff"
    property color topColor: "#8ff7ff"
    property int rows: 7
    property real amplitude: 0.32
    property real speed: 0.55
    property real frequency: 3.0
    property bool wire: true
    property int smoothMs: 0

    property real clock: 0

    function __rgb(hex) {
        var s = ("" + hex).trim();
        if (s.charAt(0) === "#") s = s.substring(1);
        if (s.length === 3) s = s.charAt(0) + s.charAt(0) + s.charAt(1) + s.charAt(1) + s.charAt(2) + s.charAt(2);
        if (s.length === 8) s = s.substring(2);
        if (s.length !== 6) return [255, 255, 255];
        return [parseInt(s.substring(0, 2), 16), parseInt(s.substring(2, 4), 16), parseInt(s.substring(4, 6), 16)];
    }

    function __mix(a, b, f, alpha) {
        var r = Math.round(a[0] + (b[0] - a[0]) * f);
        var g = Math.round(a[1] + (b[1] - a[1]) * f);
        var bl = Math.round(a[2] + (b[2] - a[2]) * f);
        return "rgba(" + r + "," + g + "," + bl + "," + Math.max(0, Math.min(1, alpha)) + ")";
    }

    onWaveColorChanged: canvas.requestPaint()
    onTopColorChanged: canvas.requestPaint()
    onRowsChanged: canvas.requestPaint()
    onAmplitudeChanged: canvas.requestPaint()
    onSpeedChanged: canvas.requestPaint()
    onFrequencyChanged: canvas.requestPaint()
    onWireChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()

    Behavior on waveColor { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }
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
            var rowCount = Math.max(2, root.rows);
            var cols = 24;
            var horizon = h * 0.16;
            var t = root.clock;
            var cTop = root.__rgb(root.topColor);
            var cWave = root.__rgb(root.waveColor);
            var mesh = [];
            for (var i = 0; i < rowCount; ++i) {
                var p = i / (rowCount - 1);
                var yRow = horizon + (h - horizon) * Math.pow(p, 1.65);
                var half = (w / 2) * (0.10 + 0.90 * Math.pow(p, 1.25));
                var x0 = w / 2 - half;
                var row = [];
                for (var j = 0; j < cols; ++j) {
                    var u = j / (cols - 1);
                    var x = x0 + u * half * 2;
                    var wave = 0.62 * Math.sin(u * Math.PI * 2 * root.frequency + t * root.speed * 1.8 + i * 0.9 + p * 3.0)
                             + 0.38 * Math.sin(u * Math.PI * 2 * root.frequency * 0.53 - t * root.speed * 1.1 + i * 1.7);
                    var y = yRow + wave * root.amplitude * h * 0.34 * (0.30 + 0.70 * p);
                    row.push([x, y]);
                }
                mesh.push(row);
            }
            ctx.lineCap = "round";
            ctx.lineJoin = "round";

            // Columns first so the horizontal contours sit on top.
            if (root.wire) {
                for (var j = 0; j < cols; ++j) {
                    ctx.beginPath();
                    ctx.moveTo(mesh[0][j][0], mesh[0][j][1]);
                    for (var i = 1; i < rowCount; ++i)
                        ctx.lineTo(mesh[i][j][0], mesh[i][j][1]);
                    ctx.lineWidth = 0.8;
                    ctx.strokeStyle = root.__mix(cTop, cWave, 0.55, 0.24);
                    ctx.stroke();
                }
            }
            for (var i = 0; i < rowCount; ++i) {
                var p = i / (rowCount - 1);
                ctx.beginPath();
                ctx.moveTo(mesh[i][0][0], mesh[i][0][1]);
                for (var j = 1; j < cols; ++j)
                    ctx.lineTo(mesh[i][j][0], mesh[i][j][1]);
                ctx.lineWidth = 1.0 + p * 1.8;
                ctx.strokeStyle = root.__mix(cTop, cWave, p, 0.34 + 0.56 * p);
                ctx.stroke();
                if (p > 0.45) {
                    ctx.lineWidth = 4.0 + p * 4.0;
                    ctx.strokeStyle = root.__mix(cTop, cWave, p, 0.07);
                    ctx.stroke();
                }
            }
        }
    }
}
