import QtQuick
import QtQuick.Layouts

// Floating Picture-in-Picture mini-widget (--widget / Ctrl+W):
// frameless, translucent, always-on-top and draggable to any corner of the screen.
Window {
    id: root
    required property var player

    width: 316
    height: 92
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    color: "transparent"
    visible: false
    title: qsTr("Nyx Mini")

    Rectangle {
        anchors.fill: parent
        radius: 14
        color: Qt.rgba(0.06, 0.08, 0.12, 0.90)
        border.color: Qt.rgba(0.31, 0.82, 0.77, 0.45)
        border.width: 1

        // Drag anywhere on the card background to reposition into a corner
        MouseArea {
            anchors.fill: parent
            onPressed: root.startSystemMove()
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 6

            RowLayout {
                Layout.fillWidth: true
                spacing: 9

                // Album art thumbnail (or beat-reactive fallback glyph)
                Rectangle {
                    Layout.preferredWidth: 54
                    Layout.preferredHeight: 54
                    radius: 8
                    color: "#090c11"
                    border.color: root.player.beat ? "#8ff7ff" : "#243040"
                    border.width: root.player.beat ? 2 : 1
                    clip: true

                    Image {
                        anchors.fill: parent
                        fillMode: Image.PreserveAspectCrop
                        visible: root.player.trackArt && root.player.trackArt.length > 0
                        source: (root.player.trackArt && root.player.trackArt.length > 0)
                                ? ("file:///" + root.player.trackArt.replace(/\\/g, "/"))
                                : ""
                    }
                    Text {
                        anchors.centerIn: parent
                        visible: !(root.player.trackArt && root.player.trackArt.length > 0)
                        text: "♫"
                        color: root.player.beat ? "#8ff7ff" : "#4fd1c5"
                        font.pixelSize: 22
                    }
                }

                // Track info + compact transport controls
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Text {
                                Layout.fillWidth: true
                                text: root.player.title || qsTr("Nothing playing")
                                color: "#f0f5fb"
                                font.pixelSize: 12
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: root.player.artist || root.player.state || ""
                                color: "#8ea0b3"
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }

                        // Hide widget button
                        Rectangle {
                            Layout.preferredWidth: 20
                            Layout.preferredHeight: 20
                            radius: 10
                            color: closeMouse.containsMouse ? "#45202a" : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: "×"
                                color: closeMouse.containsMouse ? "#ff8c9a" : "#7b8c9f"
                                font.pixelSize: 13
                            }
                            MouseArea {
                                id: closeMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                onClicked: root.hide()
                            }
                        }
                    }

                    RowLayout {
                        spacing: 6

                        Rectangle {
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 24
                            radius: 6
                            color: prevMouse.containsMouse ? "#253344" : "#18212d"
                            Text { anchors.centerIn: parent; text: "◀"; color: "#e0e8f2"; font.pixelSize: 9 }
                            MouseArea { id: prevMouse; anchors.fill: parent; hoverEnabled: true; onClicked: root.player.previous() }
                        }
                        Rectangle {
                            Layout.preferredWidth: 36
                            Layout.preferredHeight: 24
                            radius: 6
                            color: playMouse.containsMouse ? "#6fe3d7" : "#4fd1c5"
                            Text {
                                anchors.centerIn: parent
                                text: root.player.state === "playing" ? "❚❚" : "▶"
                                color: "#07120f"
                                font.pixelSize: 10
                                font.bold: true
                            }
                            MouseArea { id: playMouse; anchors.fill: parent; hoverEnabled: true; onClicked: root.player.toggle() }
                        }
                        Rectangle {
                            Layout.preferredWidth: 28
                            Layout.preferredHeight: 24
                            radius: 6
                            color: nextMouse.containsMouse ? "#253344" : "#18212d"
                            Text { anchors.centerIn: parent; text: "▶"; color: "#e0e8f2"; font.pixelSize: 9 }
                            MouseArea { id: nextMouse; anchors.fill: parent; hoverEnabled: true; onClicked: root.player.next() }
                        }

                        Item { Layout.fillWidth: true }

                        // Mini 6-bar reactive spectrum
                        Row {
                            spacing: 2
                            Layout.alignment: Qt.AlignVCenter
                            Repeater {
                                model: 6
                                delegate: Rectangle {
                                    width: 3
                                    radius: 1.5
                                    anchors.bottom: parent ? parent.bottom : undefined
                                    readonly property real band: {
                                        var s = root.player.spectrum
                                        if (!s || s.length === 0) return 0.15
                                        var idx = Math.min(s.length - 1, Math.floor(index * s.length / 6))
                                        return Math.max(0.15, Math.min(1.0, s[idx]))
                                    }
                                    height: Math.round(band * 18)
                                    color: root.player.beat ? "#8ff7ff" : "#4fd1c5"
                                }
                            }
                        }
                    }
                }
            }

            // Thin progress bar along bottom edge
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 3
                radius: 1.5
                color: "#1b2531"
                Rectangle {
                    height: parent.height
                    radius: parent.radius
                    color: "#4fd1c5"
                    width: root.player.durationMs > 0
                           ? Math.max(0, Math.min(parent.width, parent.width * (root.player.positionMs / root.player.durationMs)))
                           : 0
                }
            }
        }
    }
}
