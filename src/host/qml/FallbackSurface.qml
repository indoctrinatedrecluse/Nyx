import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The built-in surface. It is the functional player used whenever no theme is
// loaded or a theme fails to load: it renders PlayerClient (the host-side
// mirror of nyx-core) and forwards every control as a command to the core,
// covering transport, queue behaviour, sleep timer, equalizer and the live
// analysis stream.
Window {
    id: root

    required property string contractVersion
    required property var player

    width: 1000
    height: 680
    minimumWidth: 780
    minimumHeight: 540
    visible: true
    color: "#0d1116"
    title: qsTr("Nyx (contract %1)").arg(root.contractVersion)

    readonly property color fg: "#e8eef5"
    readonly property color dim: "#8ea0b3"
    readonly property color accent: "#4fd1c5"
    readonly property color accentBright: "#8ff7ff"
    readonly property color panel: "#131a22"
    readonly property color line: "#1f2a36"
    readonly property color button: "#1b2531"
    readonly property color buttonHover: "#263544"

    readonly property var bandLabels: ["31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k"]
    // Lower panel tab: 0 queue, 1 library, 2 playlists.
    property int panelTab: 0

    function fmt(ms) {
        if (!ms || ms < 0)
            ms = 0;
        var total = Math.floor(ms / 1000);
        var m = Math.floor(total / 60);
        var s = total % 60;
        return m + ":" + (s < 10 ? "0" : "") + s;
    }

    function repeatLabel() {
        if (root.player.repeatMode === "all")
            return qsTr("Repeat All");
        if (root.player.repeatMode === "one")
            return qsTr("Repeat One");
        return qsTr("Repeat Off");
    }

    function sleepLabel() {
        if (root.player.sleepMinutes <= 0)
            return qsTr("Sleep Off");
        var text = qsTr("Sleep %1m").arg(root.player.sleepMinutes);
        if (root.player.sleepRemainingMs > 0)
            text += " " + root.fmt(root.player.sleepRemainingMs);
        return text;
    }

    component TransportButton: Rectangle {
        id: btn
        property string label: ""
        property bool primary: false
        signal clicked()
        Layout.preferredWidth: btn.primary ? 92 : 64
        Layout.preferredHeight: 36
        radius: 7
        color: mouse.containsMouse ? (btn.primary ? "#6fe3d7" : root.buttonHover)
                                   : (btn.primary ? root.accent : root.button)
        Text {
            anchors.centerIn: parent
            text: btn.label
            color: btn.primary ? "#07120f" : root.fg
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

    component PillButton: Rectangle {
        id: pill
        property string label: ""
        property bool active: false
        signal clicked()
        Layout.preferredWidth: labelText.implicitWidth + 20
        Layout.preferredHeight: 30
        radius: 6
        color: pillMouse.containsMouse ? (pill.active ? "#6fe3d7" : root.buttonHover)
                                       : (pill.active ? root.accent : root.button)
        Text {
            id: labelText
            anchors.centerIn: parent
            text: pill.label
            color: pill.active ? "#07120f" : root.fg
            font.pixelSize: 12
        }
        MouseArea {
            id: pillMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: pill.clicked()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 18
        spacing: 10

        // Header: wordmark, core status, contract version.
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Text {
                text: "NYX"
                color: root.fg
                font.pixelSize: 20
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
                text: qsTr("Out")
                color: root.dim
                font.pixelSize: 11
            }
            ComboBox {
                id: outputBox
                Layout.preferredWidth: 140
                Layout.preferredHeight: 26
                font.pixelSize: 11
                enabled: root.player.audioDevices.length > 0
                model: root.player.audioDevices
                currentIndex: Math.max(0, root.player.audioDevices.indexOf(root.player.audioOutput))
                onActivated: function(index) {
                    if (index >= 0 && index < root.player.audioDevices.length)
                        root.player.selectAudioDevice(root.player.audioDevices[index]);
                }
            }
            Text {
                text: qsTr("Opacity")
                color: root.dim
                font.pixelSize: 11
            }
            Slider {
                id: opacitySlider
                Layout.preferredWidth: 84
                from: 0.2
                to: 1.0
                stepSize: 0.05
                onMoved: nyx.invoke("window.setOpacity", { "value": opacitySlider.value })
            }
            Binding {
                target: opacitySlider
                property: "value"
                when: !opacitySlider.pressed
                value: nyx.windowOpacity
            }
            Text {
                text: qsTr("contract %1").arg(root.contractVersion)
                color: root.dim
                font.pixelSize: 12
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 12

            // ---- Left column: now playing + queue --------------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 420
                spacing: 10

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 220
                    color: root.panel
                    radius: 10
                    border.color: root.line

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 16
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            text: root.player.hasTrack
                                  ? root.player.title
                                  : (root.player.connected ? qsTr("Nothing playing") : qsTr("No player core"))
                            color: root.fg
                            font.pixelSize: 22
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
                            font.pixelSize: 13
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

                        // Transport + sleep timer.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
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
                            PillButton {
                                label: root.sleepLabel()
                                active: root.player.sleepMinutes > 0
                                onClicked: root.player.cycleSleep()
                            }
                        }

                        // Volume, mute, repeat, shuffle.
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: qsTr("Vol")
                                color: root.dim
                                font.pixelSize: 12
                            }
                            Slider {
                                id: volumeSlider
                                Layout.fillWidth: true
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
                            PillButton {
                                label: qsTr("Mute")
                                active: root.player.muted
                                onClicked: root.player.setMuted(!root.player.muted)
                            }
                            PillButton {
                                label: root.repeatLabel()
                                active: root.player.repeatMode !== "off"
                                onClicked: root.player.cycleRepeat()
                            }
                            PillButton {
                                label: qsTr("Shuffle")
                                active: root.player.shuffle
                                onClicked: root.player.toggleShuffle()
                            }
                            PillButton {
                                label: qsTr("ReplayGain")
                                active: root.player.replayGain
                                onClicked: root.player.toggleReplayGain()
                            }
                        }
                    }
                }

                // Lower panel: queue, library and playlists share the space.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    PillButton {
                        label: qsTr("Queue")
                        active: root.panelTab === 0
                        onClicked: root.panelTab = 0
                    }
                    PillButton {
                        label: qsTr("Library")
                        active: root.panelTab === 1
                        onClicked: root.panelTab = 1
                    }
                    PillButton {
                        label: qsTr("Playlists")
                        active: root.panelTab === 2
                        onClicked: root.panelTab = 2
                    }
                    Text {
                        Layout.fillWidth: true
                        text: root.panelTab === 0
                              ? root.player.queue.length + (root.player.queue.length === 1 ? qsTr(" track") : qsTr(" tracks"))
                                + (root.player.libraryFolder.length > 0 ? " " + qsTr("from") + " " + root.player.libraryFolder : "")
                              : root.panelTab === 1
                                ? root.player.library.length + (root.player.library.length === 1 ? qsTr(" match") : qsTr(" matches"))
                                : (root.player.playlists.length + (root.player.playlists.length === 1 ? qsTr(" playlist") : qsTr(" playlists"))
                                   + (root.player.activePlaylist.index >= 0 ? "  -  " + root.player.activePlaylist.name : ""))
                        color: root.dim
                        font.pixelSize: 12
                        elide: Text.ElideMiddle
                    }
                    PillButton {
                        label: qsTr("Rescan")
                        onClicked: root.player.rescan()
                    }
                }

                // Queue list.
                Rectangle {
                    visible: root.panelTab === 0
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
                            height: 38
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
                                anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: row.modelData.title
                                      + (row.modelData.artist && row.modelData.artist.length > 0
                                         ? "  -  " + row.modelData.artist : "")
                                color: root.fg
                                font.pixelSize: 13
                                elide: Text.ElideRight
                            }
                            Text {
                                id: durationLabel
                                anchors.right: upButton.left
                                anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.fmt(row.modelData.durationMs)
                                color: root.dim
                                font.pixelSize: 12
                            }
                            Rectangle {
                                id: upButton
                                anchors.right: downButton.left
                                anchors.rightMargin: 2
                                anchors.verticalCenter: parent.verticalCenter
                                width: 22
                                height: 22
                                radius: 4
                                opacity: row.index > 0 ? 1.0 : 0.3
                                color: upMouse.containsMouse ? root.buttonHover : "transparent"
                                Text {
                                    anchors.centerIn: parent
                                    text: "\u25b4"
                                    color: root.dim
                                    font.pixelSize: 12
                                }
                                MouseArea {
                                    id: upMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: if (row.index > 0) root.player.reorderQueue(row.index, row.index - 1)
                                }
                            }
                            Rectangle {
                                id: downButton
                                anchors.right: removeButton.left
                                anchors.rightMargin: 2
                                anchors.verticalCenter: parent.verticalCenter
                                width: 22
                                height: 22
                                radius: 4
                                opacity: row.index + 1 < root.player.queue.length ? 1.0 : 0.3
                                color: downMouse.containsMouse ? root.buttonHover : "transparent"
                                Text {
                                    anchors.centerIn: parent
                                    text: "\u25be"
                                    color: root.dim
                                    font.pixelSize: 12
                                }
                                MouseArea {
                                    id: downMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: if (row.index + 1 < root.player.queue.length)
                                                   root.player.reorderQueue(row.index, row.index + 1)
                                }
                            }
                            Rectangle {
                                id: removeButton
                                anchors.right: parent.right
                                anchors.rightMargin: 6
                                anchors.verticalCenter: parent.verticalCenter
                                width: 24
                                height: 24
                                radius: 5
                                color: removeMouse.containsMouse ? "#3a1f24" : "transparent"
                                Text {
                                    anchors.centerIn: parent
                                    text: "\u00d7"
                                    color: removeMouse.containsMouse ? "#ff9aa0" : root.dim
                                    font.pixelSize: 16
                                }
                                MouseArea {
                                    id: removeMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: root.player.dequeue(row.index)
                                }
                            }
                            MouseArea {
                                id: rowMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                z: -1
                                onClicked: root.player.playIndex(row.index)
                            }
                        }

                        Text {
                            anchors.centerIn: parent
                            visible: root.player.queue.length === 0
                            horizontalAlignment: Text.AlignHCenter
                            lineHeight: 1.4
                            text: root.player.connected
                                  ? qsTr("No playable audio found in\n%1\n\nAdd .mp3, .flac, .wav, .ogg, .opus, .m4a or .aac files and press Rescan.")
                                        .arg(root.player.libraryFolder || "the music folder")
                                  : qsTr("Waiting for nyx-core on \\\\.\\pipe\\nyx-core")
                            color: root.dim
                            font.pixelSize: 13
                        }
                    }
                }

                // Library list; the search field filters the host-side mirror.
                Rectangle {
                    visible: root.panelTab === 1
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: "#10161d"
                    radius: 10
                    border.color: root.line

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            TextField {
                                id: searchField
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                placeholderText: qsTr("Search title, artist, album or path")
                                text: root.player.libraryQuery
                                color: root.fg
                                font.pixelSize: 12
                                background: Rectangle {
                                    color: "#0d1319"
                                    radius: 5
                                    border.color: root.line
                                }
                                onTextChanged: root.player.searchLibrary(searchField.text)
                            }
                            PillButton {
                                label: qsTr("Add to queue")
                                active: root.player.librarySelection >= 0
                                onClicked: {
                                    if (root.player.librarySelection >= 0)
                                        root.player.enqueue(root.player.library[root.player.librarySelection].id);
                                }
                            }
                            PillButton {
                                label: qsTr("Add to playlist")
                                active: root.player.librarySelection >= 0
                                onClicked: {
                                    if (root.player.librarySelection >= 0)
                                        root.player.addToPlaylist(root.player.library[root.player.librarySelection].id);
                                }
                            }
                        }
                        ListView {
                            id: libraryView
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 2
                            model: root.player.library
                            ScrollBar.vertical: ScrollBar {}
                            delegate: Rectangle {
                                id: libRow
                                required property var modelData
                                required property int index
                                width: libraryView.width - 16
                                height: 34
                                radius: 5
                                color: libRow.index === root.player.librarySelection ? "#1d3240"
                                       : (libMouse.containsMouse ? "#16202a" : "transparent")
                                Text {
                                    anchors.left: parent.left
                                    anchors.leftMargin: 10
                                    anchors.right: parent.right
                                    anchors.rightMargin: 10
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: libRow.modelData.title
                                          + (libRow.modelData.artist && libRow.modelData.artist.length > 0
                                             ? "  -  " + libRow.modelData.artist : "")
                                    color: root.fg
                                    font.pixelSize: 12
                                    elide: Text.ElideRight
                                }
                                MouseArea {
                                    id: libMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: root.player.selectLibrary(libRow.index)
                                }
                            }
                            Text {
                                anchors.centerIn: parent
                                visible: root.player.library.length === 0
                                text: root.player.libraryQuery.length > 0 ? qsTr("No matching tracks") : qsTr("No tracks in the library")
                                color: root.dim
                                font.pixelSize: 12
                            }
                        }
                    }
                }

                // Playlists: create, activate and delete lists, edit the active one.
                Rectangle {
                    visible: root.panelTab === 2
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: "#10161d"
                    radius: 10
                    border.color: root.line

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            TextField {
                                id: playlistName
                                Layout.fillWidth: true
                                Layout.preferredHeight: 28
                                placeholderText: qsTr("New playlist name")
                                color: root.fg
                                font.pixelSize: 12
                                background: Rectangle {
                                    color: "#0d1319"
                                    radius: 5
                                    border.color: root.line
                                }
                                onAccepted: {
                                    if (playlistName.text.trim().length > 0) {
                                        root.player.createPlaylist(playlistName.text.trim());
                                        playlistName.text = "";
                                    }
                                }
                            }
                            PillButton {
                                label: qsTr("Create")
                                onClicked: {
                                    if (playlistName.text.trim().length > 0) {
                                        root.player.createPlaylist(playlistName.text.trim());
                                        playlistName.text = "";
                                    }
                                }
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 8
                            ListView {
                                id: playlistView
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.preferredWidth: 140
                                clip: true
                                spacing: 2
                                model: root.player.playlists
                                delegate: Rectangle {
                                    id: plRow
                                    required property var modelData
                                    required property int index
                                    width: playlistView.width - 8
                                    height: 32
                                    radius: 5
                                    color: plRow.index === root.player.activePlaylist.index ? "#1d3240"
                                           : (plMouse.containsMouse ? "#16202a" : "transparent")
                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 8
                                        anchors.right: plDelete.left
                                        anchors.rightMargin: 6
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: plRow.modelData.name + " (" + plRow.modelData.count + ")"
                                        color: root.fg
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }
                                    Rectangle {
                                        id: plDelete
                                        anchors.right: parent.right
                                        anchors.rightMargin: 4
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 20
                                        height: 20
                                        radius: 4
                                        color: plDeleteMouse.containsMouse ? "#3a1f24" : "transparent"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "\u00d7"
                                            color: root.dim
                                            font.pixelSize: 13
                                        }
                                        MouseArea {
                                            id: plDeleteMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            onClicked: root.player.deletePlaylist(plRow.index)
                                        }
                                    }
                                    MouseArea {
                                        id: plMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        z: -1
                                        onClicked: root.player.activatePlaylist(plRow.index)
                                    }
                                }
                                Text {
                                    anchors.centerIn: parent
                                    visible: root.player.playlists.length === 0
                                    text: qsTr("No playlists yet")
                                    color: root.dim
                                    font.pixelSize: 12
                                }
                            }
                            ListView {
                                id: playlistTracksView
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                Layout.preferredWidth: 200
                                clip: true
                                spacing: 2
                                model: root.player.activePlaylist.trackIds
                                delegate: Rectangle {
                                    id: plTrack
                                    required property var modelData
                                    required property int index
                                    width: playlistTracksView.width - 8
                                    height: 30
                                    radius: 5
                                    color: plTrackMouse.containsMouse ? "#16202a" : "transparent"
                                    Text {
                                        anchors.left: parent.left
                                        anchors.leftMargin: 8
                                        anchors.right: plTrackRemove.left
                                        anchors.rightMargin: 6
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "#" + (plTrack.index + 1) + "   track " + plTrack.modelData
                                        color: root.fg
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                    Rectangle {
                                        id: plTrackRemove
                                        anchors.right: parent.right
                                        anchors.rightMargin: 4
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 20
                                        height: 20
                                        radius: 4
                                        color: plTrackRemoveMouse.containsMouse ? "#3a1f24" : "transparent"
                                        Text {
                                            anchors.centerIn: parent
                                            text: "\u00d7"
                                            color: root.dim
                                            font.pixelSize: 13
                                        }
                                        MouseArea {
                                            id: plTrackRemoveMouse
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            onClicked: root.player.removeFromPlaylist(plTrack.index)
                                        }
                                    }
                                    MouseArea {
                                        id: plTrackMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        z: -1
                                        onClicked: root.player.playPlaylist(plTrack.index)
                                    }
                                }
                                Text {
                                    anchors.centerIn: parent
                                    visible: root.player.activePlaylist.index < 0
                                    text: qsTr("Create or select a playlist")
                                    color: root.dim
                                    font.pixelSize: 12
                                }
                            }
                        }
                    }
                }
            }

            // ---- Right column: visualizer + equalizer ----------------------
            ColumnLayout {
                Layout.preferredWidth: 360
                Layout.minimumWidth: 330
                Layout.fillHeight: true
                spacing: 10

                // Live analysis: spectrum bars, level, beat dot, waveform.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 158
                    color: root.panel
                    radius: 10
                    border.color: root.line

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: qsTr("Analysis")
                                color: root.fg
                                font.pixelSize: 12
                                font.bold: true
                            }
                            Item { Layout.fillWidth: true }
                            Rectangle {
                                width: 10
                                height: 10
                                radius: 5
                                color: root.player.beat ? root.accentBright : root.line
                                scale: root.player.beat ? 1.3 : 1.0
                            }
                            Rectangle {
                                width: 72
                                height: 6
                                radius: 3
                                color: root.line
                                Rectangle {
                                    width: parent.width * Math.max(0, Math.min(1, root.player.audioLevel))
                                    height: parent.height
                                    radius: 3
                                    color: root.accent
                                }
                            }
                        }

                        Item {
                            id: spectrumArea
                            Layout.fillWidth: true
                            Layout.preferredHeight: 58
                            Repeater {
                                model: 16
                                Rectangle {
                                    property int bandIndex: index
                                    property real value: root.player.spectrum.length > bandIndex
                                                         ? root.player.spectrum[bandIndex] : 0
                                    x: bandIndex * (spectrumArea.width / 16) + 1
                                    width: Math.max(1, (spectrumArea.width / 16) - 2)
                                    height: 4 + value * (spectrumArea.height - 4)
                                    y: spectrumArea.height - height
                                    radius: 2
                                    color: root.player.beat ? root.accentBright : root.accent
                                    opacity: 0.35 + 0.65 * value
                                }
                            }
                        }

                        Canvas {
                            id: waveCanvas
                            Layout.fillWidth: true
                            Layout.preferredHeight: 38
                            onWidthChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d");
                                ctx.clearRect(0, 0, width, height);
                                ctx.strokeStyle = root.accent;
                                ctx.lineWidth = 1.5;
                                var pts = root.player.waveform;
                                var count = pts ? pts.length : 0;
                                var mid = height / 2;
                                ctx.beginPath();
                                if (count < 2) {
                                    ctx.moveTo(0, mid);
                                    ctx.lineTo(width, mid);
                                } else {
                                    for (var i = 0; i < count; ++i) {
                                        var x = i * width / (count - 1);
                                        var v = Math.max(-1, Math.min(1, pts[i]));
                                        var y = mid - v * (height / 2 - 2);
                                        if (i === 0) ctx.moveTo(x, y);
                                        else ctx.lineTo(x, y);
                                    }
                                }
                                ctx.stroke();
                            }
                            Connections {
                                target: root.player
                                function onAnalysisChanged() { waveCanvas.requestPaint(); }
                            }
                        }
                    }
                }

                // Equalizer: preset strip, 10 vertical band sliders, preamp, balance.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: root.panel
                    radius: 10
                    border.color: root.line

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            PillButton {
                                label: root.player.eqEnabled ? qsTr("EQ On") : qsTr("EQ Off")
                                active: root.player.eqEnabled
                                onClicked: root.player.toggleEqualizer()
                            }
                            PillButton {
                                label: "<"
                                onClicked: root.player.previousEqualizerPreset()
                            }
                            Text {
                                Layout.fillWidth: true
                                horizontalAlignment: Text.AlignHCenter
                                text: root.player.eqPreset
                                color: root.fg
                                font.pixelSize: 13
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            PillButton {
                                label: ">"
                                onClicked: root.player.nextEqualizerPreset()
                            }
                            PillButton {
                                label: qsTr("Reset")
                                onClicked: root.player.resetEqualizer()
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 0
                            Repeater {
                                model: root.bandLabels.length
                                Item {
                                    id: bandCell
                                    property int bandIndex: index
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Text {
                                        id: gainLabel
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        anchors.top: parent.top
                                        text: {
                                            var v = root.player.eqBands.length > bandCell.bandIndex
                                                    ? root.player.eqBands[bandCell.bandIndex] : 0;
                                            return (v > 0 ? "+" : "") + Number(v).toFixed(1);
                                        }
                                        color: root.dim
                                        font.pixelSize: 9
                                    }
                                    Slider {
                                        id: bandSlider
                                        anchors.fill: parent
                                        anchors.topMargin: 16
                                        anchors.bottomMargin: 18
                                        orientation: Qt.Vertical
                                        from: -12
                                        to: 12
                                        stepSize: 0.5
                                        onPressedChanged: if (!bandSlider.pressed)
                                            root.player.setEqualizerBand(bandCell.bandIndex, bandSlider.value)
                                    }
                                    Binding {
                                        target: bandSlider
                                        property: "value"
                                        when: !bandSlider.pressed
                                        value: root.player.eqBands.length > bandCell.bandIndex
                                               ? root.player.eqBands[bandCell.bandIndex] : 0
                                    }
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        anchors.bottom: parent.bottom
                                        text: root.bandLabels[bandCell.bandIndex]
                                        color: root.dim
                                        font.pixelSize: 9
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: qsTr("Preamp")
                                color: root.dim
                                font.pixelSize: 11
                            }
                            Slider {
                                id: preampSlider
                                Layout.fillWidth: true
                                from: -12
                                to: 12
                                stepSize: 0.5
                                onPressedChanged: if (!preampSlider.pressed)
                                    root.player.setEqualizerPreamp(preampSlider.value)
                            }
                            Binding {
                                target: preampSlider
                                property: "value"
                                when: !preampSlider.pressed
                                value: root.player.eqPreamp
                            }
                            Text {
                                Layout.preferredWidth: 44
                                horizontalAlignment: Text.AlignRight
                                text: (root.player.eqPreamp > 0 ? "+" : "") + root.player.eqPreamp.toFixed(1) + " dB"
                                color: root.dim
                                font.pixelSize: 11
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: "L"
                                color: root.dim
                                font.pixelSize: 11
                            }
                            Slider {
                                id: balanceSlider
                                Layout.fillWidth: true
                                from: -1
                                to: 1
                                stepSize: 0.05
                                onPressedChanged: if (!balanceSlider.pressed)
                                    root.player.setEqualizerBalance(balanceSlider.value)
                            }
                            Binding {
                                target: balanceSlider
                                property: "value"
                                when: !balanceSlider.pressed
                                value: root.player.eqBalance
                            }
                            Text {
                                text: "R"
                                color: root.dim
                                font.pixelSize: 11
                            }
                        }
                    }
                }
            }
        }
    }

    // Core notices (rejected commands, unplayable files).
    Timer {
        id: noticeTimer
        interval: 4000
        onTriggered: root.player.clearNotice()
    }

    Connections {
        target: root.player
        function onNoticeChanged() {
            if (root.player.noticeText.length > 0)
                noticeTimer.restart();
        }
    }

    Rectangle {
        id: noticeToast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 18
        visible: root.player.noticeText.length > 0
        width: Math.min(parent.width - 40, noticeText.implicitWidth + 48)
        height: 36
        radius: 8
        color: root.player.noticeError ? "#4a1f26" : "#15332f"
        border.color: root.player.noticeError ? "#e06c75" : root.accent
        z: 10
        Text {
            id: noticeText
            anchors.centerIn: parent
            width: Math.min(implicitWidth, noticeToast.width - 48)
            text: root.player.noticeText
            color: root.fg
            font.pixelSize: 12
            elide: Text.ElideRight
        }
        MouseArea {
            anchors.fill: parent
            onClicked: root.player.clearNotice()
        }
    }
}
