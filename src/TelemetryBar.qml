import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: bar
    height: 28
    color: theme.surface

    Connections {
        target: backend
        function onGlitchPulse() {
            if (!backend.reducedMotion)
                telemetryPulse.restart()
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: theme.border
    }

    Rectangle {
        id: pulseLine
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 2
        color: theme.accent
        opacity: 0.0
        visible: opacity > 0.001 && !backend.reducedMotion

        SequentialAnimation {
            id: telemetryPulse
            NumberAnimation { target: pulseLine; property: "opacity"; from: 0.0; to: 1.0; duration: 40 }
            NumberAnimation { target: pulseLine; property: "opacity"; to: 0.3; duration: 45 }
            NumberAnimation { target: pulseLine; property: "opacity"; to: 0.0; duration: 90 }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        spacing: 10

        Rectangle {
            width: 6
            height: 6
            radius: 3
            color: backend.recording ? theme.color(1)
                 : (backend.playing ? theme.accent : (backend.workerReady ? theme.color(2) : theme.accent))
        }

        Label {
            text: backend.statusText
            font.family: "Monospace"
            font.pixelSize: 10
            color: theme.foreground
            opacity: 0.8
            elide: Text.ElideRight
            Layout.maximumWidth: 280
        }

        Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 6; Layout.bottomMargin: 6; color: theme.border }

        Label {
            text: {
                const _lang = translator.language
                return backend.playhead.toLocaleString(Qt.locale(), 'f', 2) + "s"
            }
            font.family: "Monospace"
            font.pixelSize: 10
            color: theme.foreground
            opacity: 0.65
        }

        Label {
            visible: backend.liveNotes.length > 0
            text: "· " + backend.liveNotesText
            font.family: "Monospace"
            font.pixelSize: 10
            font.bold: true
            color: theme.accent
            elide: Text.ElideRight
            Layout.maximumWidth: 160
        }

        Item { Layout.fillWidth: true }

        // Slim monospace shortcut hints
        Label {
            text: {
                const _lang = translator.language
                return "Space " + qsTr("Play")
                     + " · R " + qsTr("Live Capture")
                     + " · 1-4 " + qsTr("Views")
                     + " · I " + qsTr("Inspector")
                     + " · ? " + qsTr("Keys")
            }
            font.family: "Monospace"
            font.pixelSize: 10
            color: theme.foreground
            opacity: 0.52
            elide: Text.ElideLeft
            Layout.maximumWidth: 520
        }
    }
}
