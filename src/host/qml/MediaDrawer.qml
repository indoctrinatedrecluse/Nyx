import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Interactive companion drawer (--drawer) providing full access to playlists,
// audio output switching, library search/play/enqueue, embedded album art, and
// quick access to the Theme Pack Picker for any themed window.
Window {
    id: root
    required property var player
    required property var nyxBridge

    width: 440
    height: 620
    minimumWidth: 360
    minimumHeight: 460
    color: "#0c0f15"
    title: qsTr("Nyx — Media Drawer")
    visible: false

    property int tab: 0   // 0 Playlists, 1 Audio, 2 Library

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        // Now Playing + Embedded Album Art strip
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 68
            radius: 10
            color: "#141b26"
            border.color: "#253140"
            border.width: 1

            RowLayout {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 10

                Rectangle {
                    Layout.preferredWidth: 52
                    Layout.preferredHeight: 52
                    radius: 6
                    color: "#090c11"
                    border.color: "#2b384a"
                    border.width: 1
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
                        color: "#4fd1c5"
                        font.pixelSize: 22
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        Layout.fillWidth: true
                        text: root.player.title || qsTr("Nothing playing")
                        color: "#f0f5fb"
                        font.pixelSize: 13
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Text {
                        Layout.fillWidth: true
                        text: root.player.artist || root.player.audioOutput || ""
                        color: "#8ea0b3"
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                }
            }
        }

        // Tab Bar
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: [qsTr("Playlists"), qsTr("Audio Out"), qsTr("Library")]
                delegate: Button {
                    Layout.fillWidth: true
                    text: modelData
                    highlighted: root.tab === index
                    onClicked: root.tab = index
                }
            }
        }

        // Tab 0: Playlists
        ColumnLayout {
            visible: root.tab === 0
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                TextField {
                    id: plNameField
                    Layout.fillWidth: true
                    placeholderText: qsTr("New playlist name…")
                }
                Button {
                    text: qsTr("Create")
                    onClicked: {
                        var n = plNameField.text.trim()
                        if (n.length > 0) {
                            root.player.createPlaylist(n)
                            plNameField.clear()
                        }
                    }
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 4
                model: root.player.playlists
                delegate: Rectangle {
                    width: ListView.view.width
                    height: 36
                    radius: 6
                    color: index === root.player.activePlaylistIndex ? "#173238" : "#141b26"
                    border.color: index === root.player.activePlaylistIndex ? "#4fd1c5" : "#243040"
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 6
                        spacing: 6
                        Text {
                            Layout.fillWidth: true
                            text: (modelData.name || "") + " (" + ((modelData.trackIds || []).length) + ")"
                            color: "#eef3f9"
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                        Button {
                            text: qsTr("Play")
                            implicitHeight: 26
                            onClicked: {
                                root.player.activatePlaylist(index)
                                root.player.playPlaylist(0)
                            }
                        }
                        Button {
                            text: "×"
                            implicitWidth: 28
                            implicitHeight: 26
                            onClicked: root.player.deletePlaylist(index)
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        z: -1
                        onClicked: root.player.activatePlaylist(index)
                    }
                }
            }
        }

        // Tab 1: Audio Output Devices
        ListView {
            visible: root.tab === 1
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 5
            model: root.player.audioDevices
            delegate: Rectangle {
                width: ListView.view.width
                height: 40
                radius: 6
                readonly property bool isCurrent: modelData === root.player.audioOutput
                color: isCurrent ? "#173238" : "#141b26"
                border.color: isCurrent ? "#4fd1c5" : "#243040"
                border.width: 1

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    Text {
                        Layout.fillWidth: true
                        text: modelData
                        color: isCurrent ? "#8ff7ff" : "#e8eef5"
                        font.pixelSize: 12
                        font.bold: isCurrent
                        elide: Text.ElideRight
                    }
                    Text {
                        visible: isCurrent
                        text: qsTr("ACTIVE")
                        color: "#4fd1c5"
                        font.pixelSize: 10
                        font.bold: true
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    onClicked: root.player.selectAudioDevice(modelData)
                }
            }
        }

        // Tab 2: Library Search & Enqueue
        ColumnLayout {
            visible: root.tab === 2
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 8

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                TextField {
                    id: libSearch
                    Layout.fillWidth: true
                    placeholderText: qsTr("Filter library…")
                    onTextChanged: root.nyxBridge.invoke("library.search", { query: text })
                }
                Button {
                    text: qsTr("Scan")
                    onClicked: root.nyxBridge.invoke("library.refresh", {})
                }
            }

            ListView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 4
                model: root.player.library
                delegate: Rectangle {
                    width: ListView.view.width
                    height: 36
                    radius: 6
                    color: "#141b26"
                    border.color: "#243040"
                    border.width: 1

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 6
                        spacing: 6
                        Text {
                            Layout.fillWidth: true
                            text: modelData.title || ""
                            color: "#eef3f9"
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                        Button {
                            text: "+"
                            implicitWidth: 28
                            implicitHeight: 26
                            onClicked: root.nyxBridge.invoke("queue.enqueue", { trackId: modelData.id })
                        }
                    }
                }
            }
        }
    }
}
