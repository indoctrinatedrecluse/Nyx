import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Visual Theme Pack Picker & Loader: browse installed packs (including .nyx
// archives) with preview thumbnails, one-click switch, reload, and drag & drop
// for .nyx themes or local audio files.
Window {
    id: root
    required property var nyxBridge

    width: 820
    height: 540
    minimumWidth: 640
    minimumHeight: 420
    color: "#0c0f15"
    title: qsTr("Nyx — Theme Packs")
    visible: false

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 12

        RowLayout {
            Layout.fillWidth: true
            spacing: 10

            Text {
                text: "THEME PACKS"
                color: "#f4f7fb"
                font.pixelSize: 18
                font.bold: true
                font.letterSpacing: 3
            }

            Item { Layout.fillWidth: true }

            Button {
                text: qsTr("Reload Active")
                onClicked: root.nyxBridge.reloadTheme()
            }
            Button {
                text: qsTr("Refresh")
                onClicked: root.nyxBridge.refreshThemes()
            }
        }

        // Drag & drop zone for .nyx theme packs or audio files
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 54
            radius: 8
            color: dropArea.containsDrag ? "#173238" : "#121822"
            border.width: 1
            border.color: dropArea.containsDrag ? "#4fd1c5" : "#263242"

            Text {
                anchors.centerIn: parent
                text: dropArea.containsDrag
                      ? qsTr("Release to load theme or play audio")
                      : qsTr("Drop a .nyx theme pack, theme folder, or audio file here")
                color: dropArea.containsDrag ? "#8ff7ff" : "#8ea0b3"
                font.pixelSize: 12
            }

            DropArea {
                id: dropArea
                anchors.fill: parent
                onDropped: (drop) => {
                    if (drop.hasUrls && drop.urls.length > 0) {
                        for (var i = 0; i < drop.urls.length; ++i)
                            root.nyxBridge.openDroppedUrl(drop.urls[i]);
                    }
                    drop.acceptProposedAction();
                }
            }
        }

        Text {
            visible: root.nyxBridge.themeNotice.length > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: "#ff8c9a"
            font.pixelSize: 11
            text: root.nyxBridge.themeNotice
        }

        GridView {
            id: grid
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            cellWidth: Math.max(240, Math.floor(width / Math.max(1, Math.floor(width / 250))))
            cellHeight: 196
            model: root.nyxBridge.themes

            delegate: Item {
                width: grid.cellWidth
                height: grid.cellHeight

                readonly property bool isActive: modelData.id === root.nyxBridge.activeThemeId

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 6
                    radius: 10
                    color: cardMouse.containsMouse ? "#1a2330" : "#141b26"
                    border.width: isActive ? 2 : 1
                    border.color: !modelData.valid ? "#d45565" : (isActive ? "#4fd1c5" : "#253140")

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 6

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 6
                            color: "#090c11"
                            clip: true

                            Image {
                                anchors.fill: parent
                                anchors.margins: 4
                                fillMode: Image.PreserveAspectFit
                                source: modelData.previewUrl || ""
                                asynchronous: true
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: modelData.name || modelData.id
                                color: "#eef3f9"
                                font.pixelSize: 12
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Text {
                                text: modelData.valid ? ("v" + (modelData.version || "")) : "INVALID"
                                color: modelData.valid ? (isActive ? "#4fd1c5" : "#7e90a4") : "#ff6c7c"
                                font.pixelSize: 10
                                font.bold: !modelData.valid || isActive
                            }
                        }
                    }

                    MouseArea {
                        id: cardMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: modelData.valid
                        onClicked: root.nyxBridge.selectTheme(modelData.id)
                    }
                }
            }
        }
    }
}
