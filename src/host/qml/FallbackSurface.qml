import QtQuick

// The built-in fallback surface the host shows before any theme is loaded, and
// the last line of defence if a theme fails to load (brief section 3.3).
// It is deliberately plain: everything expressive belongs to themes.
Window {
    id: root

    required property string contractVersion

    width: 520
    height: 180
    visible: true
    color: "#0f1418"
    title: qsTr("Nyx theme host (contract %1)").arg(root.contractVersion)

    Text {
        anchors.centerIn: parent
        color: "#dfe8f0"
        font.pixelSize: 15
        text: qsTr("nyx-host scaffolding - no theme loaded")
    }
}
