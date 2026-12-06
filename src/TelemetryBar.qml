import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: bar
    height: 44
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
        spacing: 12

        // Live chord telemetry readout
        RowLayout {
            spacing: 8
            Label {
                text: qsTr("CHORD")
                font.family: "Monospace"
                font.pixelSize: 10
                font.letterSpacing: 1.2
                color: theme.foreground
                opacity: 0.5
            }
            Label {
                text: backend.currentChord
                font.family: "Monospace"
                font.pixelSize: 18
                font.bold: true
                color: theme.accent
                Layout.minimumWidth: 68
            }
        }

        Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 8; Layout.bottomMargin: 8; color: theme.border }

        // Harmonic degree
        ColumnLayout {
            spacing: 0
            Label {
                text: qsTr("DEGREE")
                font.family: "Monospace"
                font.pixelSize: 9
                color: theme.foreground
                opacity: 0.5
            }
            Label {
                text: backend.currentDegree
                font.family: "Monospace"
                font.pixelSize: 13
                font.bold: true
                color: theme.foreground
            }
        }

        Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 8; Layout.bottomMargin: 8; color: theme.border }

        // BPM
        ColumnLayout {
            spacing: 0
            Label {
                text: "BPM"
                font.family: "Monospace"
                font.pixelSize: 9
                color: theme.foreground
                opacity: 0.5
            }
            Label {
                text: {
                    const _lang = translator.language
                    return backend.bpm.toLocaleString(Qt.locale(), 'f', 1)
                }
                font.family: "Monospace"
                font.pixelSize: 13
                color: theme.foreground
            }
        }

        Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 8; Layout.bottomMargin: 8; color: theme.border }

        // Key Signature
        ColumnLayout {
            spacing: 0
            Label {
                text: qsTr("KEY")
                font.family: "Monospace"
                font.pixelSize: 9
                color: theme.foreground
                opacity: 0.5
            }
            Label {
                text: backend.keySignature
                font.family: "Monospace"
                font.pixelSize: 13
                color: theme.foreground
            }
        }

        Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 8; Layout.bottomMargin: 8; color: theme.border }

        // Tuning
        ColumnLayout {
            spacing: 0
            Label {
                text: qsTr("TUNING")
                font.family: "Monospace"
                font.pixelSize: 9
                color: theme.foreground
                opacity: 0.5
            }
            Label {
                text: backend.tuning
                font.family: "Monospace"
                font.pixelSize: 13
                color: theme.foreground
            }
        }

        Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 8; Layout.bottomMargin: 8; color: theme.border }

        // Playhead timecode
        ColumnLayout {
            spacing: 0
            Label {
                text: qsTr("TIME")
                font.family: "Monospace"
                font.pixelSize: 9
                color: theme.foreground
                opacity: 0.5
            }
            Label {
                text: {
                    const _lang = translator.language
                    return backend.playhead.toLocaleString(Qt.locale(), 'f', 2) + "s"
                }
                font.family: "Monospace"
                font.pixelSize: 13
                color: theme.foreground
            }
        }

        Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 8; Layout.bottomMargin: 8; color: theme.border }

        // Note count
        ColumnLayout {
            spacing: 0
            Label {
                text: qsTr("NOTES")
                font.family: "Monospace"
                font.pixelSize: 9
                color: theme.foreground
                opacity: 0.5
            }
            Label {
                text: qsTr("%n notes", "", backend.noteModel ? backend.noteModel.count : 0)
                font.family: "Monospace"
                font.pixelSize: 12
                color: theme.foreground
            }
        }

        // Live MIDI held pitches indicator
        Rectangle {
            visible: backend.liveNotes.length > 0
            width: 1
            Layout.fillHeight: true
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            color: theme.border
        }

        ColumnLayout {
            visible: backend.liveNotes.length > 0
            spacing: 0
            Label {
                text: qsTr("LIVE MIDI")
                font.family: "Monospace"
                font.pixelSize: 9
                font.letterSpacing: 1.0
                color: theme.accent
            }
            Label {
                text: backend.liveNotesText
                font.family: "Monospace"
                font.pixelSize: 12
                font.bold: true
                color: theme.accent
                elide: Text.ElideRight
                Layout.maximumWidth: 160
            }
        }

        Item { Layout.fillWidth: true }

        // Status readout + MIDI & worker LEDs
        RowLayout {
            spacing: 8
            Label {
                text: backend.statusText
                font.family: "Monospace"
                font.pixelSize: 11
                color: theme.foreground
                opacity: 0.72
                elide: Text.ElideRight
                Layout.maximumWidth: 260
            }

            Rectangle {
                width: 6
                height: 6
                radius: 3
                color: backend.liveNotes.length > 0 ? theme.accent : (backend.midiAvailable ? theme.color(2) : theme.border)
            }

            Label {
                text: "MIDI"
                font.family: "Monospace"
                font.pixelSize: 10
                color: backend.liveNotes.length > 0 ? theme.accent : theme.foreground
                opacity: backend.midiAvailable || backend.liveNotes.length > 0 ? 0.85 : 0.4
            }

            Rectangle {
                width: 8
                height: 8
                radius: 4
                color: backend.workerReady ? theme.color(2) : theme.accent
            }

            Label {
                text: backend.workerReady ? qsTr("READY") : qsTr("SETUP")
                font.family: "Monospace"
                font.pixelSize: 10
                font.bold: true
                font.letterSpacing: 1.0
                color: backend.workerReady ? theme.color(2) : theme.accent
            }
        }
    }
}
