import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: bar
    height: 44
    color: theme.surface

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: theme.border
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

        Item { Layout.fillWidth: true }

        // Status readout + worker LED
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
