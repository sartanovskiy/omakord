import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1160
    height: 740
    minimumWidth: 720
    minimumHeight: 500
    visible: true
    title: "Omakord"
    color: theme.background

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    property bool helpVisible: false
    property bool quitDialogVisible: false

    // Keyboard-first shortcuts (ApplicationShortcut)
    Shortcut { sequence: "Space"; context: Qt.ApplicationShortcut; onActivated: backend.togglePlay() }
    Shortcut { sequence: "1"; context: Qt.ApplicationShortcut; onActivated: backend.setActiveView(0) }
    Shortcut { sequence: "2"; context: Qt.ApplicationShortcut; onActivated: backend.setActiveView(1) }
    Shortcut { sequence: "3"; context: Qt.ApplicationShortcut; onActivated: backend.setActiveView(2) }
    Shortcut { sequence: "4"; context: Qt.ApplicationShortcut; onActivated: backend.setActiveView(3) }
    Shortcut { sequence: "S"; context: Qt.ApplicationShortcut; onActivated: backend.toggleSplitView() }
    Shortcut { sequence: "R"; context: Qt.ApplicationShortcut; onActivated: backend.toggleRecord() }
    Shortcut { sequence: "O"; context: Qt.ApplicationShortcut; onActivated: backend.openFileDialog() }
    Shortcut { sequence: "E"; context: Qt.ApplicationShortcut; onActivated: backend.exportMidiDialog() }
    Shortcut { sequences: [StandardKey.Undo]; context: Qt.ApplicationShortcut; onActivated: backend.noteModel.undo() }
    Shortcut { sequences: [StandardKey.Redo, "Ctrl+Shift+Z"]; context: Qt.ApplicationShortcut; onActivated: backend.noteModel.redo() }
    Shortcut { sequence: "?"; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequence: "Q"; context: Qt.ApplicationShortcut; onActivated: backend.requestQuit() }
    Shortcut {
        sequence: "Escape"
        context: Qt.ApplicationShortcut
        onActivated: {
            if (win.helpVisible)
                win.helpVisible = false
            else if (win.quitDialogVisible)
                win.quitDialogVisible = false
        }
    }

    Connections {
        target: backend
        function onGlitchPulse() {
            if (!backend.reducedMotion)
                glitchAnim.restart()
        }
        function onQuitConfirmationRequested() {
            win.quitDialogVisible = true
        }
    }

    // Inline view placeholder component for M2/M3 workspaces.
    component FutureWorkspace: Rectangle {
        property string badge: ""
        property string heading: ""
        property string detail: ""
        color: theme.background

        // Subtle 1px telemetry cross-grid background
        Canvas {
            anchors.fill: parent
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                ctx.strokeStyle = Qt.rgba(1, 1, 1, 0.04)
                ctx.lineWidth = 1
                const step = 32
                for (let x = 0; x < width; x += step) {
                    ctx.beginPath(); ctx.moveTo(x + 0.5, 0); ctx.lineTo(x + 0.5, height); ctx.stroke()
                }
                for (let y = 0; y < height; y += step) {
                    ctx.beginPath(); ctx.moveTo(0, y + 0.5); ctx.lineTo(width, y + 0.5); ctx.stroke()
                }
            }
        }

        ColumnLayout {
            anchors.centerIn: parent
            spacing: 10
            width: Math.min(460, parent.width - 48)

            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                height: 22
                width: badgeLabel.implicitWidth + 16
                radius: Math.min(4, theme.radius)
                color: theme.surface
                border.width: 1
                border.color: theme.accent
                Label {
                    id: badgeLabel
                    anchors.centerIn: parent
                    text: badge
                    font.family: "Monospace"
                    font.pixelSize: 10
                    font.letterSpacing: 1.4
                    color: theme.accent
                }
            }

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: heading
                font.family: "Monospace"
                font.pixelSize: 18
                font.bold: true
                font.letterSpacing: 1.6
                color: theme.foreground
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: detail
                font.family: "Monospace"
                font.pixelSize: 12
                color: theme.foreground
                opacity: 0.65
            }
        }
    }

    // Mirrored root container for RTL language support.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        DropArea {
            anchors.fill: parent
            onDropped: function(drop) {
                if (drop.hasUrls && drop.urls.length > 0)
                    backend.openFile(drop.urls[0].toString())
            }
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // ZONE 1: Top transport, view switcher, and export bar.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                color: theme.surface

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 8

                    // Brand mark
                    Label {
                        text: "OMAKORD"
                        font.family: "Monospace"
                        font.pixelSize: 13
                        font.bold: true
                        font.letterSpacing: 2.4
                        color: theme.accent
                    }

                    // Active source pill
                    Rectangle {
                        height: 24
                        Layout.preferredWidth: Math.min(160, sourceLabel.implicitWidth + 16)
                        radius: Math.min(4, theme.radius)
                        color: theme.background
                        border.width: 1
                        border.color: theme.border
                        Label {
                            id: sourceLabel
                            anchors.centerIn: parent
                            width: parent.width - 12
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideMiddle
                            text: backend.sourceName + (backend.hasUnsavedChanges ? " *" : "")
                            font.family: "Monospace"
                            font.pixelSize: 11
                            color: theme.foreground
                            opacity: 0.85
                        }
                    }

                    Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 10; Layout.bottomMargin: 10; color: theme.border }

                    // Play / Pause (Space)
                    Rectangle {
                        height: 26
                        width: playText.implicitWidth + 18
                        radius: Math.min(4, theme.radius)
                        color: backend.playing ? theme.accent : "transparent"
                        border.width: 1
                        border.color: theme.accent
                        Label {
                            id: playText
                            anchors.centerIn: parent
                            text: backend.playing ? qsTr("Pause") : qsTr("Play")
                            font.family: "Monospace"
                            font.pixelSize: 11
                            font.bold: true
                            color: backend.playing ? theme.accentForeground : theme.accent
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.togglePlay()
                        }
                    }

                    // PipeWire capture (R)
                    Rectangle {
                        height: 26
                        width: recRow.implicitWidth + 16
                        radius: Math.min(4, theme.radius)
                        color: backend.recording ? Qt.rgba(1, 0.25, 0.25, 0.18) : "transparent"
                        border.width: 1
                        border.color: backend.recording ? theme.color(1) : theme.border
                        RowLayout {
                            id: recRow
                            anchors.centerIn: parent
                            spacing: 6
                            Rectangle {
                                width: 7; height: 7; radius: 4
                                color: backend.recording ? theme.color(1) : theme.foreground
                                opacity: backend.recording ? 1.0 : 0.45
                            }
                            Label {
                                text: {
                                    const _lang = translator.language
                                    return backend.recording
                                        ? qsTr("Stop") + " " + backend.captureElapsed.toLocaleString(Qt.locale(), 'f', 1) + "s"
                                        : qsTr("Capture")
                                }
                                font.family: "Monospace"
                                font.pixelSize: 11
                                color: backend.recording ? theme.color(1) : theme.foreground
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.toggleRecord()
                        }
                    }

                    Rectangle { width: 1; Layout.fillHeight: true; Layout.topMargin: 10; Layout.bottomMargin: 10; color: theme.border }

                    // Central view switcher (1-4)
                    Repeater {
                        model: [
                            { idx: 0, key: "1", label: qsTr("Piano Roll") },
                            { idx: 1, key: "2", label: qsTr("Staff") },
                            { idx: 2, key: "3", label: qsTr("Fretboard") },
                            { idx: 3, key: "4", label: qsTr("Harmoniser") }
                        ]
                        delegate: Rectangle {
                            readonly property bool active: backend.activeView === modelData.idx
                            height: 26
                            width: tabLabel.implicitWidth + 16
                            radius: Math.min(4, theme.radius)
                            color: active ? theme.accent : "transparent"
                            border.width: 1
                            border.color: active ? theme.accent : theme.border
                            Label {
                                id: tabLabel
                                anchors.centerIn: parent
                                text: modelData.key + " " + modelData.label
                                font.family: "Monospace"
                                font.pixelSize: 11
                                font.bold: active
                                color: active ? theme.accentForeground : theme.foreground
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.setActiveView(modelData.idx)
                            }
                        }
                    }

                    // Split toggle (S)
                    Rectangle {
                        height: 26
                        width: splitLabel.implicitWidth + 16
                        radius: Math.min(4, theme.radius)
                        color: backend.splitView ? theme.background : "transparent"
                        border.width: 1
                        border.color: backend.splitView ? theme.accent : theme.border
                        Label {
                            id: splitLabel
                            anchors.centerIn: parent
                            text: "S " + qsTr("Split")
                            font.family: "Monospace"
                            font.pixelSize: 11
                            color: backend.splitView ? theme.accent : theme.foreground
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.toggleSplitView()
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Open (O)
                    Rectangle {
                        height: 26
                        width: openLabel.implicitWidth + 14
                        radius: Math.min(4, theme.radius)
                        color: "transparent"
                        border.width: 1
                        border.color: theme.border
                        Label {
                            id: openLabel
                            anchors.centerIn: parent
                            text: qsTr("Open")
                            font.family: "Monospace"
                            font.pixelSize: 11
                            color: theme.foreground
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.openFileDialog()
                        }
                    }

                    // Export (E)
                    Rectangle {
                        height: 26
                        width: exportLabel.implicitWidth + 14
                        radius: Math.min(4, theme.radius)
                        color: "transparent"
                        border.width: 1
                        border.color: theme.border
                        Label {
                            id: exportLabel
                            anchors.centerIn: parent
                            text: qsTr("Export")
                            font.family: "Monospace"
                            font.pixelSize: 11
                            color: theme.foreground
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.exportMidiDialog()
                        }
                    }

                    // Launch default DAW target
                    Rectangle {
                        visible: backend.defaultExportTarget.length > 0
                        height: 26
                        width: dawLabel.implicitWidth + 14
                        radius: Math.min(4, theme.radius)
                        color: "transparent"
                        border.width: 1
                        border.color: theme.border
                        Label {
                            id: dawLabel
                            anchors.centerIn: parent
                            text: qsTr("Open in") + " " + backend.defaultExportTarget
                            font.family: "Monospace"
                            font.pixelSize: 11
                            color: theme.accent
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.exportAndOpenInTarget("")
                        }
                    }

                    // Reduced motion indicator toggle
                    Rectangle {
                        height: 26
                        width: 28
                        radius: Math.min(4, theme.radius)
                        color: backend.reducedMotion ? theme.background : "transparent"
                        border.width: 1
                        border.color: backend.reducedMotion ? theme.accent : theme.border
                        Label {
                            anchors.centerIn: parent
                            text: "RM"
                            font.family: "Monospace"
                            font.pixelSize: 10
                            color: backend.reducedMotion ? theme.accent : theme.foreground
                            opacity: backend.reducedMotion ? 1.0 : 0.6
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.toggleReducedMotion()
                        }
                    }

                    // Shortcuts (?)
                    Rectangle {
                        height: 26
                        width: 26
                        radius: Math.min(4, theme.radius)
                        color: win.helpVisible ? theme.accent : "transparent"
                        border.width: 1
                        border.color: win.helpVisible ? theme.accent : theme.border
                        Label {
                            anchors.centerIn: parent
                            text: "?"
                            font.family: "Monospace"
                            font.pixelSize: 12
                            font.bold: true
                            color: win.helpVisible ? theme.accentForeground : theme.foreground
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: win.helpVisible = !win.helpVisible
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: theme.border
                }
            }

            // Explicit actionable error banner (never silently degrades).
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                visible: backend.errorMessage.length > 0
                color: Qt.rgba(0.95, 0.25, 0.25, 0.16)

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    Label {
                        Layout.fillWidth: true
                        text: backend.errorMessage
                        font.family: "Monospace"
                        font.pixelSize: 11
                        color: theme.foreground
                        elide: Text.ElideRight
                    }

                    Rectangle {
                        visible: !backend.workerReady
                        height: 22
                        width: setupBtnLabel.implicitWidth + 14
                        radius: Math.min(4, theme.radius)
                        color: theme.accent
                        Label {
                            id: setupBtnLabel
                            anchors.centerIn: parent
                            text: qsTr("Setup")
                            font.family: "Monospace"
                            font.pixelSize: 10
                            font.bold: true
                            color: theme.accentForeground
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.runWorkerSetup()
                        }
                    }

                    Label {
                        text: "×"
                        font.family: "Monospace"
                        font.pixelSize: 16
                        color: theme.foreground
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.clearError()
                        }
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: theme.color(1)
                }
            }

            // ZONE 2: Central workspace (single view or Piano Roll + Staff split).
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0
                    visible: backend.splitView

                    PianoRollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: parent.height * 0.62
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 1
                        color: theme.accent
                    }

                    FutureWorkspace {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: parent.height * 0.38
                        badge: "M2 · NOTATION"
                        heading: qsTr("Staff")
                        detail: qsTr("Staff notation renderer scheduled for Milestone M2 (treble/bass clef + MusicXML).")
                    }
                }

                Item {
                    anchors.fill: parent
                    visible: !backend.splitView

                    PianoRollView {
                        anchors.fill: parent
                        visible: backend.activeView === 0
                    }

                    FutureWorkspace {
                        anchors.fill: parent
                        visible: backend.activeView === 1
                        badge: "M2 · NOTATION"
                        heading: qsTr("Staff")
                        detail: qsTr("Staff notation renderer scheduled for Milestone M2 (treble/bass clef + MusicXML).")
                    }

                    FutureWorkspace {
                        anchors.fill: parent
                        visible: backend.activeView === 2
                        badge: "M2 · FRETBOARD"
                        heading: qsTr("Fretboard")
                        detail: qsTr("Interactive guitar fretboard scheduled for Milestone M2 (synchronized live chords & MIDI).")
                    }

                    FutureWorkspace {
                        anchors.fill: parent
                        visible: backend.activeView === 3
                        badge: "M3 · HARMONISER"
                        heading: qsTr("Harmoniser")
                        detail: qsTr("Melody harmoniser & chord progression sequencer scheduled for Milestone M3.")
                    }
                }

                // Functional chromatic/scanline glitch pulse on state transitions.
                Item {
                    id: glitchLayer
                    anchors.fill: parent
                    opacity: 0.0
                    visible: opacity > 0.001 && !backend.reducedMotion
                    z: 40

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        y: parent.height * 0.24
                        height: 2
                        color: theme.accent
                        opacity: 0.75
                    }
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        y: parent.height * 0.24 + 2
                        height: 1
                        color: theme.color(6)
                        opacity: 0.65
                    }
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        y: parent.height * 0.72
                        height: 1
                        color: theme.accent
                        opacity: 0.45
                    }

                    SequentialAnimation {
                        id: glitchAnim
                        NumberAnimation { target: glitchLayer; property: "opacity"; from: 0.0; to: 0.9; duration: 40 }
                        NumberAnimation { target: glitchLayer; property: "opacity"; to: 0.25; duration: 35 }
                        NumberAnimation { target: glitchLayer; property: "opacity"; to: 0.65; duration: 30 }
                        NumberAnimation { target: glitchLayer; property: "opacity"; to: 0.0; duration: 75 }
                    }
                }
            }

            // ZONE 3: Bottom live chord telemetry strip & status bar.
            TelemetryBar {
                Layout.fillWidth: true
            }
        }

        ShortcutsOverlay {
            visible: win.helpVisible
            onCloseRequested: win.helpVisible = false
        }

        // Unsaved changes quit confirmation dialog.
        Rectangle {
            anchors.fill: parent
            visible: win.quitDialogVisible
            color: Qt.rgba(0, 0, 0, 0.72)
            z: 95

            Rectangle {
                width: 400
                height: quitCol.implicitHeight + 36
                anchors.centerIn: parent
                color: theme.background
                border.width: 1
                border.color: theme.accent
                radius: theme.radius

                ColumnLayout {
                    id: quitCol
                    anchors.fill: parent
                    anchors.margins: 18
                    spacing: 12

                    Label {
                        text: qsTr("Unsaved MIDI Changes")
                        font.family: "Monospace"
                        font.pixelSize: 14
                        font.bold: true
                        color: theme.accent
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: qsTr("You have unsaved edits. Quit without exporting?")
                        font.family: "Monospace"
                        font.pixelSize: 12
                        color: theme.foreground
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        Rectangle {
                            height: 28; width: cancelLbl.implicitWidth + 20
                            radius: Math.min(4, theme.radius)
                            color: "transparent"
                            border.width: 1
                            border.color: theme.border
                            Label {
                                id: cancelLbl
                                anchors.centerIn: parent
                                text: qsTr("Cancel")
                                font.family: "Monospace"
                                font.pixelSize: 11
                                color: theme.foreground
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: win.quitDialogVisible = false
                            }
                        }
                        Rectangle {
                            height: 28; width: quitLbl.implicitWidth + 20
                            radius: Math.min(4, theme.radius)
                            color: theme.accent
                            Label {
                                id: quitLbl
                                anchors.centerIn: parent
                                text: qsTr("Quit anyway")
                                font.family: "Monospace"
                                font.pixelSize: 11
                                font.bold: true
                                color: theme.accentForeground
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.forceQuit()
                            }
                        }
                    }
                }
            }
        }
    }
}
