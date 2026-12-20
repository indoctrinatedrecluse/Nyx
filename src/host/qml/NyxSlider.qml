import QtQuick

// slider primitive: a horizontal or vertical linear control. "boundValue" is
// driven by the theme's binding; dragging keeps a local value so the bind does
// not fight the pointer. "committed(value)" fires on release, and on every
// move while live = true.
Item {
    id: root

    property real boundValue: 0
    property real min: 0
    property real max: 1
    property bool vertical: false
    property real trackThickness: 6
    property real barRadius: 3
    property color trackColor: "#26ffffff"
    property color fillColor: "#ffffff"
    property var gradientStops: []
    property bool gradientHorizontal: true
    property bool thumbVisible: true
    property color thumbColor: "#ffffff"
    property real thumbSize: 8
    property bool live: false

    signal committed(real value)

    property bool isDragging: false
    property real dragValue: 0
    readonly property real shownValue: isDragging ? dragValue : boundValue
    readonly property real fraction: (max > min)
        ? Math.max(0, Math.min(1, (shownValue - min) / (max - min)))
        : 0

    function __stops() {
        var s = root.gradientStops;
        if (!s || s.length < 2)
            return [[0, root.fillColor], [1, root.fillColor], [1, root.fillColor], [1, root.fillColor]];
        var out = [];
        for (var i = 0; i < 4; ++i) {
            var e = s[Math.min(i, s.length - 1)];
            out.push([e[0], e[1]]);
        }
        return out;
    }

    Rectangle {
        id: track
        radius: root.barRadius
        color: root.trackColor
        x: root.vertical ? (root.width - root.trackThickness) / 2 : 0
        y: root.vertical ? 0 : (root.height - root.trackThickness) / 2
        width: root.vertical ? root.trackThickness : root.width
        height: root.vertical ? root.height : root.trackThickness
    }

    Rectangle {
        id: fillBar
        radius: root.barRadius
        color: "transparent"
        x: root.vertical ? (root.width - root.trackThickness) / 2 : 0
        y: root.vertical ? root.height * (1 - root.fraction) : (root.height - root.trackThickness) / 2
        width: root.vertical ? root.trackThickness : root.width * root.fraction
        height: root.vertical ? root.height * root.fraction : root.trackThickness
        gradient: Gradient {
            orientation: root.gradientHorizontal ? Gradient.Horizontal : Gradient.Vertical
            GradientStop { position: root.__stops()[0][0]; color: root.__stops()[0][1] }
            GradientStop { position: root.__stops()[1][0]; color: root.__stops()[1][1] }
            GradientStop { position: root.__stops()[2][0]; color: root.__stops()[2][1] }
            GradientStop { position: root.__stops()[3][0]; color: root.__stops()[3][1] }
        }
    }

    Rectangle {
        id: thumb
        visible: root.thumbVisible
        width: root.thumbSize
        height: root.thumbSize
        radius: root.thumbSize / 2
        color: root.thumbColor
        x: root.vertical ? (root.width - root.thumbSize) / 2 : root.width * root.fraction - root.thumbSize / 2
        y: root.vertical ? root.height * (1 - root.fraction) - root.thumbSize / 2 : (root.height - root.thumbSize) / 2
    }

    MouseArea {
        anchors.fill: parent
        preventStealing: true
        function valueAt(mx, my) {
            var f = root.vertical ? (1 - my / Math.max(1, root.height)) : (mx / Math.max(1, root.width));
            f = Math.max(0, Math.min(1, f));
            return root.min + f * (root.max - root.min);
        }
        onPressed: function(mouse) {
            root.isDragging = true;
            root.dragValue = valueAt(mouse.x, mouse.y);
            if (root.live) root.committed(root.dragValue);
        }
        onPositionChanged: function(mouse) {
            if (!root.isDragging) return;
            root.dragValue = valueAt(mouse.x, mouse.y);
            if (root.live) root.committed(root.dragValue);
        }
        onReleased: function(mouse) {
            if (!root.isDragging) return;
            var v = valueAt(mouse.x, mouse.y);
            root.isDragging = false;
            root.committed(v);
        }
        onCanceled: root.isDragging = false
    }
}
