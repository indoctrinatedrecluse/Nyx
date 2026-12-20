import QtQuick

// image primitive: an inert asset from the pack's assets/ folder.
Item {
    id: root

    property url source
    property int fillMode: Image.PreserveAspectFit
    property int smoothMs: 0
    property bool interactive: false

    signal clicked()
    signal pressed()
    signal released()

    Image {
        anchors.fill: parent
        source: root.source
        fillMode: root.fillMode
        smooth: true
        mipmap: true
        cache: true
    }

    Behavior on x { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
    Behavior on y { enabled: root.smoothMs > 0; NumberAnimation { duration: root.smoothMs; easing.type: Easing.OutCubic } }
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
