import QtQuick

// rect primitive: a filled box with optional vertical/horizontal gradient,
// rounded corners and a border. Bindable properties are fill, stroke, radius,
// opacity, visible, x, y, w, h, rotation and scale.
Rectangle {
    id: root

    property color fill: "#ffffff"
    property var gradientStops: []          // [[position 0..1, "#aarrggbb"], ...] 2..4 stops
    property bool gradientHorizontal: false
    property int smoothMs: 0
    property color strokeColor: "transparent"
    property real strokeWidth: 0
    property bool interactive: false

    signal clicked()
    signal pressed()
    signal released()

    color: "transparent"
    border.color: strokeColor
    border.width: strokeWidth

    gradient: Gradient {
        orientation: root.gradientHorizontal ? Gradient.Horizontal : Gradient.Vertical
        GradientStop { position: root.__stops()[0][0]; color: root.__stops()[0][1] }
        GradientStop { position: root.__stops()[1][0]; color: root.__stops()[1][1] }
        GradientStop { position: root.__stops()[2][0]; color: root.__stops()[2][1] }
        GradientStop { position: root.__stops()[3][0]; color: root.__stops()[3][1] }
    }

    // Returns exactly four stops. Without a gradient the fill colour is
    // repeated so the rectangle renders as a solid colour.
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
