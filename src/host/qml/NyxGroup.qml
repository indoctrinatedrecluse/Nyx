import QtQuick

// group primitive: a transparent container with an optional background box,
// border and clipping. Children declared inside are added on top of the
// background.
Item {
    id: root

    property color fill: "transparent"
    property var gradientStops: []
    property bool gradientHorizontal: false
    property real radius: 0
    property color stroke: "transparent"
    property real borderWidth: 0
    property bool clipChildren: false
    property int smoothMs: 0
    property bool interactive: false

    signal clicked()
    signal pressed()
    signal released()

    clip: clipChildren

    Rectangle {
        id: bg
        anchors.fill: parent
        z: -1
        radius: root.radius
        color: "transparent"
        border.color: root.stroke
        border.width: root.borderWidth
        gradient: Gradient {
            orientation: root.gradientHorizontal ? Gradient.Horizontal : Gradient.Vertical
            GradientStop { position: root.__stops()[0][0]; color: root.__stops()[0][1] }
            GradientStop { position: root.__stops()[1][0]; color: root.__stops()[1][1] }
            GradientStop { position: root.__stops()[2][0]; color: root.__stops()[2][1] }
            GradientStop { position: root.__stops()[3][0]; color: root.__stops()[3][1] }
        }
    }

    function __stops() {
        var s = root.gradientStops;
        if (!s || s.length < 2)
            return [[0, root.fill], [1, root.fill], [1, root.fill], [1, root.fill]];
        var out = [];
        for (var i = 0; i < 4; ++i) {
            var e = s[Math.min(i, s.length - 1)];
            out.push([e[0], e[1]]);
        }
        return out;
    }

    Behavior on fill { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }
    Behavior on x { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on y { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on width { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on height { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on opacity { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on rotation { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }
    Behavior on scale { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs } }

    MouseArea {
        anchors.fill: parent
        enabled: root.interactive
        hoverEnabled: root.interactive
        onClicked: root.clicked()
        onPressed: root.pressed()
        onReleased: root.released()
    }
}
