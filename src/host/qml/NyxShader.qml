import QtQuick

// shader primitive: curated, sandboxed animated visual effect overlay
// (scanlines, hologram, plasma, pulse) with bindable intensity, speed, and
// dual colors — zero untrusted shader source required from theme packs.
Item {
    id: root

    property string preset: "scanlines"     // scanlines, hologram, plasma, pulse
    property color tint: "#ff2442"
    property color secondaryColor: "#00f0ff"
    property real intensity: 0.45
    property real speed: 1.0
    property int smoothMs: 0
    property real clock: 0

    Behavior on intensity { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on speed { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on tint { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }
    Behavior on secondaryColor { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }

    Timer {
        interval: 33
        repeat: true
        running: root.visible && root.speed > 0.01 && root.intensity > 0.01
        onTriggered: {
            root.clock = (root.clock + 0.033 * root.speed) % 1000.0
            canvas.requestPaint()
        }
    }

    onPresetChanged: canvas.requestPaint()
    onTintChanged: canvas.requestPaint()
    onSecondaryColorChanged: canvas.requestPaint()
    onIntensityChanged: canvas.requestPaint()

    Canvas {
        id: canvas
        anchors.fill: parent
        renderTarget: Canvas.Image
        onPaint: {
            var ctx = getContext("2d")
            var w = width, h = height
            ctx.clearRect(0, 0, w, h)
            var a = Math.max(0, Math.min(1, root.intensity))
            if (w <= 1 || h <= 1 || a <= 0.005) return

            if (root.preset === "scanlines" || root.preset === "hologram") {
                ctx.fillStyle = Qt.rgba(root.tint.r, root.tint.g, root.tint.b, a * 0.28)
                var step = root.preset === "hologram" ? 5 : 4
                var offset = (root.clock * 28) % step
                for (var y = offset; y < h; y += step) {
                    ctx.fillRect(0, y, w, 1)
                }
                if (root.preset === "hologram") {
                    var bandY = ((root.clock * 65) % (h + 60)) - 30
                    var grad = ctx.createLinearGradient(0, bandY - 24, 0, bandY + 24)
                    grad.addColorStop(0, "rgba(0,0,0,0)")
                    grad.addColorStop(0.5, Qt.rgba(root.secondaryColor.r, root.secondaryColor.g, root.secondaryColor.b, a * 0.36))
                    grad.addColorStop(1, "rgba(0,0,0,0)")
                    ctx.fillStyle = grad
                    ctx.fillRect(0, bandY - 24, w, 48)
                }
            } else if (root.preset === "plasma") {
                var cx = w * 0.5 + Math.sin(root.clock * 1.1) * w * 0.22
                var cy = h * 0.5 + Math.cos(root.clock * 0.85) * h * 0.22
                var rg = ctx.createRadialGradient(cx, cy, 4, cx, cy, Math.max(w, h) * 0.6)
                rg.addColorStop(0, Qt.rgba(root.tint.r, root.tint.g, root.tint.b, a * 0.55))
                rg.addColorStop(0.55, Qt.rgba(root.secondaryColor.r, root.secondaryColor.g, root.secondaryColor.b, a * 0.25))
                rg.addColorStop(1, "rgba(0,0,0,0)")
                ctx.fillStyle = rg
                ctx.fillRect(0, 0, w, h)
            } else {
                // pulse
                var p = 0.5 + 0.5 * Math.sin(root.clock * 3.1)
                var rg2 = ctx.createRadialGradient(w * 0.5, h * 0.5, 2, w * 0.5, h * 0.5, Math.max(w, h) * 0.55)
                rg2.addColorStop(0, Qt.rgba(root.tint.r, root.tint.g, root.tint.b, a * (0.2 + 0.4 * p)))
                rg2.addColorStop(1, "rgba(0,0,0,0)")
                ctx.fillStyle = rg2
                ctx.fillRect(0, 0, w, h)
            }
        }
    }
}
