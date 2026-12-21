import QtQuick
import QtQuick.Layouts

// Polished Floating Picture-in-Picture mini-widget (--widget / Ctrl+W):
// frameless, translucent, always-on-top and draggable to any corner.
// Packs full everyday playback controls, seekable progress bar, volume slider,
// opacity cycle, album art, reactive spectrum, and one-click expansion back
// to the last loaded full foreground theme.
Window {
    id: root
    required property var player
    required property var nyxBridge

    width: 356
    height: 126
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    color: "transparent"
    visible: false
    title: qsTr("Nyx Mini")

    readonly property var opacitySteps: [0.94, 0.78, 0.58]
    property int opacityIndex: 0
    opacity: root.opacitySteps[root.opacityIndex]

    function fmt(ms) {
        if (!ms || ms < 0) return "0:00"
        var s = Math.floor(ms / 1000)
        var m = Math.floor(s / 60)
        var r = s % 60
        return m + ":" + (r < 10 ? "0" : "") + r
    }

    component IconBtn: Rectangle {
        id: ib
        property string label: ""
        property bool active: false
        property bool danger: false
        property int btnWidth: 24
        property int btnHeight: 22
        property int fontSize: 10
        property string tip: ""
        signal clicked()

        Layout.preferredWidth: ib.btnWidth
        Layout.preferredHeight: ib.btnHeight
        radius: 6
        color: ibMouse.containsMouse
               ? (ib.danger ? "#521f2b" : (ib.active ? "#68e6d8" : "#263447"))
               : (ib.active ? "#4fd1c5" : Qt.rgba(0.11, 0.15, 0.21, 0.85))
        border.width: 1
        border.color: ib.active ? "#8ff7ff" : Qt.rgba(1, 1, 1, 0.08)

        Text {
            anchors.centerIn: parent
            text: ib.label
            color: ib.active ? "#061412" : (ib.danger && ibMouse.containsMouse ? "#ff9aa6" : "#dce6f2")
            font.pixelSize: ib.fontSize
            font.bold: ib.active
        }
        MouseArea {
            id: ibMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: ib.clicked()
        }
    }

    Rectangle {
        id: shell
        anchors.fill: parent
        radius: 14
        gradient: Gradient {
            GradientStop { position: 0.0; color: Qt.rgba(0.08, 0.11, 0.16, 0.96) }
            GradientStop { position: 1.0; color: Qt.rgba(0.04, 0.06, 0.09, 0.96) }
        }
        border.width: 1
        border.color: root.player.beat
                      ? Qt.rgba(0.56, 0.97, 1.0, 0.72)
                      : Qt.rgba(0.31, 0.82, 0.77, 0.36)

        // Drag anywhere on background to park widget in any screen corner
        MouseArea {
            anchors.fill: parent
            onPressed: root.startSystemMove()
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            anchors.topMargin: 7
            anchors.bottomMargin: 8
            spacing: 6

            // Top chrome bar: drag pill, timestamp, tool buttons, expand, close
            RowLayout {
                Layout.fillWidth: true
                spacing: 4

                Rectangle {
                    Layout.preferredWidth: 26
                    Layout.preferredHeight: 4
                    radius: 2
                    color: Qt.rgba(1, 1, 1, 0.22)
                }

                Text {
                    text: root.fmt(root.player.positionMs) + " / " + root.fmt(root.player.durationMs)
                    color: "#7f92a8"
                    font.pixelSize: 9
                    font.family: "Consolas"
                    Layout.leftMargin: 4
                }

                Item { Layout.fillWidth: true }

                IconBtn {
                    label: "◐"
                    fontSize: 11
                    btnWidth: 22
                    btnHeight: 19
                    onClicked: root.opacityIndex = (root.opacityIndex + 1) % root.opacitySteps.length
                }
                IconBtn {
                    label: "◈"
                    fontSize: 10
                    btnWidth: 22
                    btnHeight: 19
                    onClicked: root.nyxBridge.togglePicker()
                }
                IconBtn {
                    label: "≡"
                    fontSize: 11
                    btnWidth: 22
                    btnHeight: 19
                    onClicked: root.nyxBridge.toggleDrawer()
                }
                // Switch back to full foreground (last loaded) theme
                IconBtn {
                    label: "⤢"
                    fontSize: 11
                    btnWidth: 24
                    btnHeight: 19
                    active: true
                    onClicked: root.nyxBridge.showMainWindow()
                }
                IconBtn {
                    label: "×"
                    fontSize: 12
                    btnWidth: 22
                    btnHeight: 19
                    danger: true
                    onClicked: root.hide()
                }
            }

            // Middle row: album art, track meta, spectrum, transport & modes
            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                // Album art / reactive emblem
                Rectangle {
                    Layout.preferredWidth: 58
                    Layout.preferredHeight: 58
                    radius: 9
                    color: "#090c11"
                    border.width: root.player.beat ? 2 : 1
                    border.color: root.player.beat ? "#8ff7ff" : "#253344"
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
                        font.pixelSize: 24
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 5

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Text {
                                Layout.fillWidth: true
                                text: root.player.title || qsTr("Nothing playing")
                                color: "#f2f6fb"
                                font.pixelSize: 12
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: {
                                    var a = root.player.artist || ""
                                    var al = root.player.album || ""
                                    if (a && al) return a + " · " + al
                                    return a || al || (root.player.connected ? root.player.state : qsTr("core offline"))
                                }
                                color: "#8ba0b8"
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                        }

                        // Compact 8-bar reactive spectrum
                        Row {
                            spacing: 2
                            Layout.alignment: Qt.AlignVCenter
                            Repeater {
                                model: 8
                                delegate: Rectangle {
                                    width: 3
                                    radius: 1.5
                                    anchors.bottom: parent ? parent.bottom : undefined
                                    readonly property real band: {
                                        var s = root.player.spectrum
                                        if (!s || s.length === 0) return 0.14
                                        var idx = Math.min(s.length - 1, Math.floor(index * s.length / 8))
                                        return Math.max(0.14, Math.min(1.0, s[idx]))
                                    }
                                    height: Math.round(band * 22)
                                    color: root.player.beat ? "#8ff7ff" : "#4fd1c5"
                                }
                            }
                        }
                    }

                    // Compact transport + mode pills + volume
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        IconBtn { label: "◀"; btnWidth: 24; btnHeight: 22; fontSize: 9; onClicked: root.player.previous() }
                        IconBtn {
                            label: root.player.state === "playing" ? "❚❚" : "▶"
                            btnWidth: 32; btnHeight: 22; fontSize: 10; active: true
                            onClicked: root.player.toggle()
                        }
                        IconBtn { label: "■"; btnWidth: 22; btnHeight: 22; fontSize: 9; onClicked: root.player.stop() }
                        IconBtn { label: "▶"; btnWidth: 24; btnHeight: 22; fontSize: 9; onClicked: root.player.next() }
                        IconBtn {
                            label: root.player.repeatMode === "one" ? "①" : "↻"
                            btnWidth: 22; btnHeight: 22; fontSize: 10
                            active: root.player.repeatMode !== "off"
                            onClicked: root.player.cycleRepeat()
                        }
                        IconBtn {
                            label: "⇄"
                            btnWidth: 22; btnHeight: 22; fontSize: 10
                            active: root.player.shuffle
                            onClicked: root.player.toggleShuffle()
                        }
                        IconBtn {
                            label: "RG"
                            btnWidth: 26; btnHeight: 22; fontSize: 8
                            active: root.player.replayGain
                            onClicked: root.player.toggleReplayGain()
                        }
                        IconBtn {
                            label: root.player.muted ? "✕" : "♪"
                            btnWidth: 22; btnHeight: 22; fontSize: 10
                            active: root.player.muted
                            onClicked: root.player.setMuted(!root.player.muted)
                        }

                        // Compact interactive volume bar
                        Item {
                            id: volBar
                            Layout.fillWidth: true
                            Layout.minimumWidth: 36
                            Layout.preferredHeight: 16

                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width
                                height: 4
                                radius: 2
                                color: "#1d2734"
                                Rectangle {
                                    height: parent.height
                                    radius: parent.radius
                                    color: root.player.muted ? "#5c6c80" : "#4fd1c5"
                                    width: Math.max(0, Math.min(parent.width, parent.width * root.player.volume))
                                }
                            }
                            MouseArea {
                                anchors.fill: parent
                                function applyVol(mx) {
                                    var v = Math.max(0, Math.min(1, mx / Math.max(1, width)))
                                    root.player.setVolume(v)
                                }
                                onPressed: (m) => applyVol(m.x)
                                onPositionChanged: (m) => { if (pressed) applyVol(m.x) }
                            }
                        }
                    }
                }
            }

            // Interactive seekable progress bar
            Item {
                id: seekBar
                Layout.fillWidth: true
                Layout.preferredHeight: 10

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 4
                    radius: 2
                    color: "#1b2532"
                    Rectangle {
                        height: parent.height
                        radius: parent.radius
                        color: "#4fd1c5"
                        width: root.player.durationMs > 0
                               ? Math.max(0, Math.min(parent.width, parent.width * (root.player.positionMs / root.player.durationMs)))
                               : 0
                    }
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    function applySeek(mx) {
                        if (root.player.durationMs <= 0) return
                        var ratio = Math.max(0, Math.min(1, mx / Math.max(1, width)))
                        root.player.seekTo(Math.round(ratio * root.player.durationMs))
                    }
                    onPressed: (m) => applySeek(m.x)
                    onPositionChanged: (m) => { if (pressed) applySeek(m.x) }
                }
            }
        }
    }
}
