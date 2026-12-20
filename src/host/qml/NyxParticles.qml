import QtQuick

// particles primitive: a field of drifting motes (embers, spores, stars).
// Positions are deterministic from the seed, so the same theme always looks
// the same; speed is bindable (e.g. scaled by volume.level) and twinkle keeps
// the field alive even when speed is zero.
Item {
    id: root

    property int count: 36
    property var particleColors: ["#ffffff"]
    property real sizeMin: 1.4
    property real sizeMax: 3.6
    property real speed: 24                 // pixels per second
    property string direction: "up"         // up, down, left, right
    property bool twinkle: true
    property bool halo: true
    property int seed: 1
    property int smoothMs: 0

    property real clock: 0
    property var particles: []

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

    function __build() {
        var out = [];
        var state = (root.seed >>> 0) || 1;
        var next = function() {
            state = (state * 1664525 + 1013904223) >>> 0;
            return state / 4294967296;
        };
        var n = Math.max(1, root.count);
        var palette = root.particleColors && root.particleColors.length > 0 ? root.particleColors.length : 1;
        for (var i = 0; i < n; ++i) {
            out.push({
                bx: next(),
                by: next(),
                factor: 0.35 + next() * 1.15,
                size: next(),
                colorIndex: Math.floor(next() * palette),
                phase: next() * Math.PI * 2,
                flicker: next()
            });
        }
        root.particles = out;
        canvas.requestPaint();
    }

    onCountChanged: __build()
    onSeedChanged: __build()
    onParticleColorsChanged: __build()
    onSpeedChanged: canvas.requestPaint()
    onDirectionChanged: canvas.requestPaint()
    onTwinkleChanged: canvas.requestPaint()
    onHaloChanged: canvas.requestPaint()
    onSizeMinChanged: canvas.requestPaint()
    onSizeMaxChanged: canvas.requestPaint()
    Component.onCompleted: { __build(); canvas.requestPaint() }

    Behavior on speed { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on x { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on y { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on width { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on height { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on rotation { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on scale { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }

    Timer {
        id: ticker
        interval: 33
        repeat: true
        running: root.visible && (root.speed > 0 || root.twinkle)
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
            var list = root.particles;
            if (w <= 0 || h <= 0 || !list || list.length === 0) return;
            var pad = Math.max(root.sizeMax * 1.6, 2);
            var spanX = w + pad * 2;
            var spanY = h + pad * 2;
            var colors = root.particleColors && root.particleColors.length > 0 ? root.particleColors : ["#ffffff"];
            var t = root.clock;
            var dir = root.direction;
            var horizontal = dir === "left" || dir === "right";
            for (var i = 0; i < list.length; ++i) {
                var p = list[i];
                var travel = t * root.speed * p.factor;
                var x, y;
                if (horizontal) {
                    var bx = p.bx * spanX;
                    var moved = dir === "right" ? bx + travel : bx - travel;
                    x = ((moved % spanX) + spanX) % spanX - pad;
                    y = p.by * h;
                } else {
                    var by = p.by * spanY;
                    var movedY = dir === "down" ? by + travel : by - travel;
                    y = ((movedY % spanY) + spanY) % spanY - pad;
                    x = p.bx * w;
                }
                var radius = root.sizeMin + (root.sizeMax - root.sizeMin) * p.size;
                var alpha = 0.92;
                if (root.twinkle)
                    alpha *= 0.30 + 0.70 * (0.5 + 0.5 * Math.sin(t * (0.7 + p.flicker * 2.4) + p.phase));
                var hex = colors[p.colorIndex % colors.length];
                if (root.halo) {
                    ctx.fillStyle = root.__rgba(hex, alpha * 0.16);
                    ctx.beginPath();
                    ctx.arc(x, y, radius * 3.1, 0, Math.PI * 2, false);
                    ctx.fill();
                }
                ctx.fillStyle = root.__rgba(hex, alpha);
                ctx.beginPath();
                ctx.arc(x, y, radius, 0, Math.PI * 2, false);
                ctx.fill();
            }
        }
    }
}
