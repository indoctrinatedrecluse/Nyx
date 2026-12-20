import QtQuick

// Built-in fallback for a functional slot the active theme did not fill and
// did not mark "absent". The loader places one FallbackSlot per uncovered slot
// in a dock along the bottom of the window (project brief, section 3.3).
Item {
    id: root

    property string slot: ""

    function fmt(ms) {
        if (!ms || ms < 0) ms = 0;
        var total = Math.floor(ms / 1000);
        var s = total % 60;
        var m = Math.floor(total / 60) % 60;
        var h = Math.floor(total / 3600);
        var p2 = function(n) { return (n < 10 ? "0" : "") + n; };
        return h > 0 ? h + ":" + p2(m) + ":" + p2(s) : m + ":" + p2(s);
    }

    Rectangle {
        anchors.fill: parent
        radius: 8
        color: "#161d26"
        border.color: "#2a3644"
        border.width: 1
    }

    component SlotButton: Rectangle {
        id: sb
        property string label: ""
        property bool primary: false
        signal clicked()
        width: primary ? 70 : 54
        height: 28
        radius: 6
        color: ma.containsMouse ? (sb.primary ? "#6fe3d7" : "#263544")
                                : (sb.primary ? "#4fd1c5" : "#1b2531")
        Text {
            anchors.centerIn: parent
            text: sb.label
            color: sb.primary ? "#07120f" : "#e8eef5"
            font.pixelSize: 11
            font.bold: sb.primary
        }
        MouseArea {
            id: ma
            anchors.fill: parent
            hoverEnabled: true
            onClicked: sb.clicked()
        }
    }

    // transport
    Row {
        anchors.centerIn: parent
        spacing: 6
        visible: root.slot === "transport"
        SlotButton {
            label: "Prev"
            onClicked: nyx.invoke("transport.previous", {})
        }
        SlotButton {
            label: player.playbackState === "playing" ? "Pause" : "Play"
            primary: true
            onClicked: nyx.invoke("transport.toggle", {})
        }
        SlotButton {
            label: "Next"
            onClicked: nyx.invoke("transport.next", {})
        }
    }

    // volume
    Row {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        spacing: 8
        visible: root.slot === "volume"
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: player.muted ? "Muted" : "Vol"
            color: "#8ea0b3"
            font.pixelSize: 11
            width: 34
        }
        Item {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 120
            height: 24
            NyxSlider {
                anchors.fill: parent
                boundValue: player.volume
                min: 0
                max: 1
                trackThickness: 5
                barRadius: 3
                trackColor: "#2a3644"
                fillColor: "#4fd1c5"
                thumbColor: "#e8eef5"
                thumbSize: 10
                onCommitted: function(v) { nyx.invoke("volume.setLevel", { "level": v }) }
            }
        }
        SlotButton {
            anchors.verticalCenter: parent.verticalCenter
            width: 60
            label: player.muted ? "Unmute" : "Mute"
            onClicked: nyx.invoke("volume.setMuted", { "muted": !player.muted })
        }
    }

    // seek
    Item {
        anchors.fill: parent
        visible: root.slot === "seek"
        Text {
            id: seekPos
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            width: 36
            text: root.fmt(player.positionMs)
            color: "#8ea0b3"
            font.pixelSize: 11
        }
        Item {
            anchors.left: seekPos.right
            anchors.right: seekDur.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.topMargin: 8
            anchors.bottomMargin: 8
            NyxSlider {
                anchors.fill: parent
                boundValue: player.positionMs
                min: 0
                max: Math.max(1, player.durationMs)
                trackThickness: 5
                barRadius: 3
                trackColor: "#2a3644"
                fillColor: "#4fd1c5"
                thumbColor: "#e8eef5"
                thumbSize: 10
                onCommitted: function(v) { nyx.invoke("seek.seekTo", { "positionMs": v }) }
            }
        }
        Text {
            id: seekDur
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            width: 36
            horizontalAlignment: Text.AlignRight
            text: root.fmt(player.durationMs)
            color: "#8ea0b3"
            font.pixelSize: 11
        }
    }

    // queue
    Item {
        anchors.fill: parent
        visible: root.slot === "queue"
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.right: queueNext.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: player.hasTrack
                  ? player.title + (player.artist.length > 0 ? " - " + player.artist : "")
                  : "No track selected"
            color: "#e8eef5"
            font.pixelSize: 12
        }
        SlotButton {
            id: queueNext
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            label: "Next"
            onClicked: nyx.invoke("transport.next", {})
        }
    }

    // library
    Item {
        anchors.fill: parent
        visible: root.slot === "library"
        Text {
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.right: libRescan.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideMiddle
            text: "Library: " + player.library.length + " tracks"
            color: "#8ea0b3"
            font.pixelSize: 12
        }
        SlotButton {
            id: libRescan
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 62
            label: "Rescan"
            onClicked: nyx.invoke("library.refresh", {})
        }
    }

    // window
    Row {
        anchors.centerIn: parent
        spacing: 6
        visible: root.slot === "window"
        SlotButton {
            width: 46
            label: "Min"
            onClicked: nyx.invoke("window.minimize", {})
        }
        SlotButton {
            width: 60
            label: nyx.windowAlwaysOnTop ? "Pinned" : "Pin"
            onClicked: nyx.invoke("window.toggleAlwaysOnTop", {})
        }
        SlotButton {
            width: 52
            label: "Close"
            onClicked: nyx.invoke("window.close", {})
        }
    }
}
