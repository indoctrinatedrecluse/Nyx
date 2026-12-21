import QtQuick
import QtQuick3D
import QtQuick3D.AssetUtils
import QtQuick3D.Helpers

// model3d primitive: loads a real glTF 2.0 binary (.glb) or .gltf asset at
// runtime via Qt Quick 3D's RuntimeLoader inside a transparent View3D.
// Uses a procedural studio sky IBL lightProbe so metallic PBR materials
// (brass, steel, chrome) gleam naturally without external HDR assets.
Item {
    id: root

    property url source: ""
    property real fov: 40
    property real distance: 3.6
    property real modelScale: 1.0
    property real tiltX: 14
    property real spinY: 0
    property real tiltZ: 0
    property real spinSpeed: 24          // degrees per second around Y
    property real bobAmplitude: 0.06
    property real bobSpeed: 1.2
    property color lightColor: "#ffffff"
    property color rimColor: "#66ccff"
    property real ambient: 0.45
    property bool autoFit: true
    property bool interactive: false
    property int smoothMs: 0

    property real orbitX: 0
    property real orbitY: 0
    property real phase: 0
    property real spinAccum: 0
    readonly property bool loaded: loader.status === RuntimeLoader.Success
    readonly property string statusText: loader.errorString

    // Auto-normalize arbitrary GLB bounding boxes to fit a ~1.9-unit sphere
    property real fitScale: 1.0
    property vector3d fitOffset: Qt.vector3d(0, 0, 0)

    function __recomputeFit() {
        if (!root.autoFit || loader.status !== RuntimeLoader.Success) {
            root.fitScale = 1.0
            root.fitOffset = Qt.vector3d(0, 0, 0)
            return
        }
        var mn = loader.bounds.minimum
        var mx = loader.bounds.maximum
        var sx = mx.x - mn.x
        var sy = mx.y - mn.y
        var sz = mx.z - mn.z
        var maxDim = Math.max(sx, Math.max(sy, sz))
        if (maxDim > 0.0001) {
            var s = 1.9 / maxDim
            root.fitScale = s
            var cx = (mn.x + mx.x) * 0.5
            var cy = (mn.y + mx.y) * 0.5
            var cz = (mn.z + mx.z) * 0.5
            root.fitOffset = Qt.vector3d(-cx * s, -cy * s, -cz * s)
        } else {
            root.fitScale = 1.0
            root.fitOffset = Qt.vector3d(0, 0, 0)
        }
    }

    Behavior on spinSpeed { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on tiltX { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on spinY { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on tiltZ { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on lightColor { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }
    Behavior on rimColor { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }
    Behavior on x { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on y { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on width { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on height { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on rotation { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on scale { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }

    Timer {
        interval: 16
        repeat: true
        running: root.visible && (Math.abs(root.spinSpeed) > 0.01 || root.bobAmplitude > 0.001)
        onTriggered: {
            root.spinAccum = (root.spinAccum + root.spinSpeed * 0.016) % 360.0
            root.phase = (root.phase + root.bobSpeed * 0.016) % (Math.PI * 2)
        }
    }

    View3D {
        id: view3d
        anchors.fill: parent
        camera: cam

        environment: SceneEnvironment {
            backgroundMode: SceneEnvironment.Transparent
            antialiasingMode: SceneEnvironment.MSAA
            antialiasingQuality: SceneEnvironment.High
            tonemapMode: SceneEnvironment.TonemapModeFilmic
            probeExposure: Math.max(0.35, root.ambient * 1.15)
            lightProbe: Texture {
                textureData: ProceduralSkyTextureData {
                    sunEnergy: 2.0
                    sunAngleMin: 3
                    sunAngleMax: 24
                    skyTopColor: Qt.tint(Qt.rgba(0.75, 0.82, 0.95, 1.0), Qt.rgba(root.lightColor.r, root.lightColor.g, root.lightColor.b, 0.35))
                    skyHorizonColor: Qt.rgba(root.rimColor.r * 0.85, root.rimColor.g * 0.85, root.rimColor.b * 0.85, 1.0)
                    groundBottomColor: Qt.rgba(0.18, 0.19, 0.24, 1.0)
                    groundHorizonColor: Qt.rgba(0.45, 0.48, 0.56, 1.0)
                }
            }
        }

        PerspectiveCamera {
            id: cam
            position: Qt.vector3d(0, 0, root.distance)
            fieldOfView: root.fov
            clipNear: 0.05
            clipFar: 100.0
        }

        DirectionalLight {
            eulerRotation.x: -26
            eulerRotation.y: -28
            color: root.lightColor
            brightness: 1.55
            ambientColor: Qt.rgba(root.ambient * 0.48, root.ambient * 0.50, root.ambient * 0.56, 1.0)
        }

        DirectionalLight {
            eulerRotation.x: 20
            eulerRotation.y: 145
            color: root.rimColor
            brightness: 1.25
        }

        PointLight {
            position: Qt.vector3d(0.8, 1.4, 2.8)
            color: root.lightColor
            brightness: 2.2
        }

        PointLight {
            position: Qt.vector3d(-2.2, 1.4, 1.8)
            color: root.rimColor
            brightness: 1.7
        }

        Node {
            id: turntable
            position: Qt.vector3d(0, Math.sin(root.phase) * root.bobAmplitude, 0)
            eulerRotation: Qt.vector3d(
                root.tiltX + root.orbitX,
                root.spinY + root.spinAccum + root.orbitY,
                root.tiltZ
            )
            scale: Qt.vector3d(root.modelScale, root.modelScale, root.modelScale)

            Node {
                position: root.fitOffset
                scale: Qt.vector3d(root.fitScale, root.fitScale, root.fitScale)

                RuntimeLoader {
                    id: loader
                    source: root.source
                    onStatusChanged: root.__recomputeFit()
                    onBoundsChanged: root.__recomputeFit()
                }
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.interactive
        property real lastX: 0
        property real lastY: 0
        onPressed: (mouse) => { lastX = mouse.x; lastY = mouse.y }
        onPositionChanged: (mouse) => {
            if (!pressed) return
            root.orbitY += (mouse.x - lastX) * 0.6
            root.orbitX = Math.max(-75, Math.min(75, root.orbitX + (mouse.y - lastY) * 0.5))
            lastX = mouse.x
            lastY = mouse.y
        }
    }
}
