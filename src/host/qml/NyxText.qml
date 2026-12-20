import QtQuick

// text primitive: a single-line label. Bindable properties are text and
// textColor. The root is an Item so the element can carry the common geometry,
// rotation, scale, opacity and click handling properties.
Item {
    id: root

    property string text: ""
    property color textColor: "#ffffff"
    property real size: 14
    property int weight: 400
    property bool italic: false
    property string family: ""
    property real letterSpacing: 0
    property int align: Text.AlignLeft
    property int valign: Text.AlignVCenter
    property bool elide: false
    property int smoothMs: 0
    property bool interactive: false

    signal clicked()
    signal pressed()
    signal released()

    Text {
        id: label
        anchors.fill: parent
        text: root.text
        color: root.textColor
        font.pixelSize: Math.max(1, Math.round(root.size))
        font.weight: root.weight
        font.italic: root.italic
        font.family: root.family.length > 0 ? root.family : Qt.application.font.family
        font.letterSpacing: root.letterSpacing
        horizontalAlignment: root.align
        verticalAlignment: root.valign
        elide: root.elide ? Text.ElideRight : Text.ElideNone
        wrapMode: Text.NoWrap
    }

    Behavior on textColor { enabled: root.smoothMs > 0; ColorAnimation { duration: root.smoothMs } }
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
