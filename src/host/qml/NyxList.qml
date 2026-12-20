import QtQuick
import QtQuick.Controls

// list primitive: repeating rows driven by "items". The theme supplies a
// Component as "delegate"; its rows see modelData (item) and index, plus the
// generated "active" and "playing" helpers for the queue.
Item {
    id: root

    property var items: []
    property real rowHeight: 44
    property real gap: 4
    property bool showScrollbar: true
    property Component delegate: null

    ListView {
        id: view
        anchors.fill: parent
        clip: true
        spacing: root.gap
        model: root.items ? root.items : []
        delegate: root.delegate
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        ScrollBar.vertical: ScrollBar {
            policy: root.showScrollbar ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            width: 6
        }
    }
}
