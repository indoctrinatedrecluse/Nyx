import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The built-in surface. For the POC it is the functional player: it renders
// PlayerClient (the host-side mirror of nyx-core) and forwards every control as
// a command to the core. Once the theme manager lands it becomes the fallback
// used when no theme is loaded or a theme fails to load (brief section 3.3).
Window {
    id: root

    required property string contractVersion
    required property var player

    width: 980
    height: 660
    minimumWidth: 760
    minimumHeight: 520
    visible: true
    color: "#0d1116"
    title: qsTr("Nyx (contract %1)").arg(root.contractVersion)

    readonly property color fg: "#e8eef5"
    readonly property color dim: "#8ea0b3"
    readonly property color accent: "#4fd1c5"
    readonly property color panel: "#131a22"
    readonly property color line: "#1f2a36"
    readonly property color button: "#1b2531"
    readonly property color buttonHover: "#263544"

    function fmt(ms) {
        if (!ms || ms < 0)
            ms = 0;
        var total = Math.floor(ms / 1000);
        var m = Math.floor(total / 60);
        var s = total % 60;
        return m + ":" + (s < 10 ? "0" : "") + s;
    }

    component TransportButton: Rectangle {
        id: btn
        property string label: ""
        property bool primary: false
        signal clicked()
        Layout.preferredWidth: btn.primary ? 104 : 72
        Layout.preferredHeight: 38
        radius: 7
        color: mouse.containsMouse ? (btn.primary ? "#6fe3d7" : "#263544")
                                   : (btn.primary ? "#4fd1c5" : "#1b2531")
        Text {
            anchors.centerIn: parent
            text: btn.label
            color: btn.primary ? "#07120f" : "#e8eef5"
            font.pixelSize: 13
            font.bold: btn.primary
        }
        MouseArea {
            id: mouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: btn.clicked()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 22
        spacing: 14

        // Header: wordmark, core status, contract version.
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Text {
                text: "NYX"
                color: root.fg
                font.pixelSize: 22
                font.bold: true
                font.letterSpacing: 4
            }
            Rectangle {
                width: statusRow.width + 18
                height: 24
                radius: 12
                color: root.player.connected ? "#15332f" : "#3a1f24"
                Row {
                    id: statusRow
                    anchors.centerIn: parent
                    spacing: 6
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8
                        height: 8
                        radius: 4
                        color: root.player.connected ? root.accent : "#e06c75"
                    }
                    Text {
                        text: root.player.connected ? qsTr("core online") : qsTr("core offline")
                        color: root.player.connected ? root.accent : "#e06c75"
                        font.pixelSize: 12
                    }
                }
            }
            Text {
                visible: root.player.coreVersion.length > 0
                text: "nyx-core " + root.player.coreVersion
                color: root.dim
                font.pixelSize: 12
            }
            Item {
                Layout.fillWidth: true
            }
            Text {
                text: qsTr("contract %1").arg(root.contractVersion)
                color: root.dim
                font.pixelSize: 12
            }
        }

        // Now playing.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 208
            color: root.panel
            radius: 10
            border.color: root.line

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 18
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: root.player.hasTrack
                          ? root.player.title
                          : (root.player.connected ? qsTr("Nothing playing") : qsTr("No player core"))
                    color: root.fg
                    font.pixelSize: 24
                    font.bold: true
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: root.player.hasTrack
                          ? (root.player.artist.length > 0 ? root.player.artist : qsTr("Unknown artist"))
                            + (root.player.album.length > 0 ? "  -  " + root.player.album : "")
                          : (root.player.connected
                             ? qsTr("Pick a track from the queue below.")
                             : qsTr("Start nyx-core; the host reconnects automatically."))
                    color: root.dim
                    font.pixelSize: 14
                    elide: Text.ElideRight
                }
                Item {
                    Layout.fillHeight: true
                }

                // Position.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        Layout.preferredWidth: 40
                        horizontalAlignment: Text.AlignRight
                        text: root.fmt(progress.value)
                        color: root.dim
                        font.pixelSize: 12
                    }
                    Slider {
                        id: progress
                        Layout.fillWidth: true
                        from: 0
                        to: Math.max(1, root.player.durationMs)
                        onPressedChanged: if (!progress.pressed)
                            root.player.seekTo(Math.round(progress.value))
                    }
                    Binding {
                        target: progress
                        property: "value"
                        when: !progress.pressed
                        value: root.player.positionMs
                    }
                    Text {
                        Layout.preferredWidth: 40
                        text: root.fmt(root.player.durationMs)
                        color: root.dim
                        font.pixelSize: 12
                    }
                }

                // Transport, volume, mute.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    TransportButton {
                        label: qsTr("Prev")
                        onClicked: root.player.previous()
                    }
                    TransportButton {
                        label: root.player.playbackState === "playing" ? qsTr("Pause") : qsTr("Play")
                        primary: true
                        onClicked: root.player.toggle()
                    }
                    TransportButton {
                        label: qsTr("Next")
                        onClicked: root.player.next()
                    }
                    TransportButton {
                        label: qsTr("Stop")
                        onClicked: root.player.stop()
                    }

                    Item {
                        Layout.fillWidth: true
                    }

                    Text {
                        text: qsTr("Volume")
                        color: root.dim
                        font.pixelSize: 12
                    }
                    Slider {
                        id: volumeSlider
                        Layout.preferredWidth: 130
                        from: 0
                        to: 1
                        stepSize: 0.01
                        onMoved: root.player.setVolume(volumeSlider.value)
                    }
                    Binding {
                        target: volumeSlider
                        property: "value"
                        when: !volumeSlider.pressed
                        value: root.player.volume
                    }
                    Rectangle {
                        width: 58
                        height: 30
                        radius: 6
                        color: root.player.muted ? root.accent : root.button
                        Text {
                            anchors.centerIn: parent
                            text: qsTr("Mute")
                            color: root.player.muted ? "#07120f" : root.fg
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: root.player.setMuted(!root.player.muted)
                        }
                    }
                }
            }
        }

        // Queue header.
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text {
                text: qsTr("Queue")
                color: root.fg
                font.pixelSize: 15
                font.bold: true
            }
            Text {
                Layout.fillWidth: true
                text: root.player.queue.length + (root.player.queue.length === 1 ? qsTr(" track") : qsTr(" tracks"))
                      + (root.player.libraryFolder.length > 0 ? " " + qsTr("from") + " " + root.player.libraryFolder : "")
                color: root.dim
                font.pixelSize: 12
                elide: Text.ElideMiddle
            }
            Rectangle {
                width: 72
                height: 28
                radius: 6
                color: rescanMouse.containsMouse ? root.buttonHover : root.button
                Text {
                    anchors.centerIn: parent
                    text: qsTr("Rescan")
                    color: root.fg
                    font.pixelSize: 12
                }
                MouseArea {
                    id: rescanMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: root.player.rescan()
                }
            }
        }

        // Queue list.
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "#10161d"
            radius: 10
            border.color: root.line

            ListView {
                id: queueView
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                spacing: 2
                model: root.player.queue
                ScrollBar.vertical: ScrollBar {}

                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    width: queueView.width - 16
                    height: 40
                    radius: 5
                    color: row.index === root.player.queueIndex ? "#1d3240"
                           : (rowMouse.containsMouse ? "#16202a" : "transparent")

                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26
                        text: row.index + 1
                        color: row.index === root.player.queueIndex ? root.accent : root.dim
                        font.pixelSize: 12
                    }
                    Text {
                        anchors.left: parent.left
                        anchors.leftMargin: 44
                        anchors.right: durationLabel.left
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.title
                              + (row.modelData.artist && row.modelData.artist.length > 0
                                 ? "  -  " + row.modelData.artist : "")
                        color: root.fg
                        font.pixelSize: 14
                        elide: Text.ElideRight
                    }
                    Text {
                        id: durationLabel
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.fmt(row.modelData.durationMs)
                        color: root.dim
                        font.pixelSize: 12
                    }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: root.player.playIndex(row.index)
                    }
                }

                Text {
                    anchors.centerIn: parent
                    visible: root.player.queue.length === 0
                    horizontalAlignment: Text.AlignHCenter
                    lineHeight: 1.4
                    text: root.player.connected
                          ? qsTr("No playable audio found in\n%1\n\nAdd .mp3, .flac or .wav files and press Rescan.")
                                .arg(root.player.libraryFolder || "the music folder")
                          : qsTr("Waiting for nyx-core on \\\\.\\pipe\\nyx-core")
                    color: root.dim
                    font.pixelSize: 13
                }
            }
        }
    }
}
