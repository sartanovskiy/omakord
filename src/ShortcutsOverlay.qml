import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: overlay
    anchors.fill: parent
    color: Qt.rgba(0, 0, 0, 0.72)
    visible: false
    z: 90

    signal closeRequested()

    MouseArea {
        anchors.fill: parent
        onClicked: overlay.closeRequested()
    }

    Rectangle {
        width: Math.min(540, parent.width - 48)
        height: contentCol.implicitHeight + 36
        anchors.centerIn: parent
        color: theme.background
        border.width: 1
        border.color: theme.accent
        radius: theme.radius

        MouseArea {
            anchors.fill: parent
        }

        ColumnLayout {
            id: contentCol
            anchors.fill: parent
            anchors.margins: 18
            spacing: 12

            RowLayout {
                Layout.fillWidth: true
                Label {
                    text: qsTr("Keyboard Shortcuts")
                    font.family: "Monospace"
                    font.pixelSize: 15
                    font.bold: true
                    font.letterSpacing: 1.2
                    color: theme.accent
                }
                Item { Layout.fillWidth: true }
                Label {
                    text: qsTr("Press ? or Esc to close")
                    font.family: "Monospace"
                    font.pixelSize: 11
                    color: theme.foreground
                    opacity: 0.6
                }
            }

            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: theme.border
            }

            Repeater {
                model: [
                    { key: "Space", desc: qsTr("Play / Pause") },
                    { key: "1 / 2 / 3 / 4", desc: qsTr("Switch workspace view") },
                    { key: "S", desc: qsTr("Toggle split view (Piano Roll + Staff)") },
                    { key: "I", desc: qsTr("Toggle system & engine inspector rail") },
                    { key: "R", desc: qsTr("Start / Stop PipeWire audio capture") },
                    { key: "O", desc: qsTr("Open audio or MIDI file") },
                    { key: "E", desc: qsTr("Export MIDI file") },
                    { key: "Ctrl+Z / Ctrl+Shift+Z", desc: qsTr("Undo / Redo") },
                    { key: "?", desc: qsTr("Toggle shortcuts overlay") },
                    { key: "Q", desc: qsTr("Quit") }
                ]

                delegate: RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    Rectangle {
                        Layout.preferredWidth: 168
                        Layout.preferredHeight: 24
                        radius: Math.min(4, theme.radius)
                        color: theme.surface
                        border.width: 1
                        border.color: theme.border

                        Label {
                            anchors.centerIn: parent
                            text: modelData.key
                            font.family: "Monospace"
                            font.pixelSize: 11
                            font.bold: true
                            color: theme.accent
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: modelData.desc
                        font.family: "Monospace"
                        font.pixelSize: 12
                        color: theme.foreground
                    }
                }
            }
        }
    }
}
