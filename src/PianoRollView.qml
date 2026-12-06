import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: root

    property real pixelsPerSecond: 140
    property int rowHeight: 16
    property int minPitch: 36   // C2
    property int maxPitch: 84   // C6
    property int keyGutterWidth: 52
    property int hoveredPitch: -1
    property real hoveredTime: 0.0
    property int revision: 0

    readonly property int pitchCount: maxPitch - minPitch + 1
    readonly property real timelineSeconds: Math.max(12.0, (backend.noteModel ? backend.noteModel.duration : 0) + 4.0)
    readonly property real contentWidthPx: Math.max(viewport.width, timelineSeconds * pixelsPerSecond)
    readonly property real contentHeightPx: pitchCount * rowHeight

    function isBlackKey(pitch) {
        const pc = ((pitch % 12) + 12) % 12
        return pc === 1 || pc === 3 || pc === 6 || pc === 8 || pc === 10
    }

    function pitchName(pitch) {
        const names = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
        const p = Math.max(0, Math.min(127, pitch))
        return names[p % 12] + (Math.floor(p / 12) - 1)
    }

    function isLivePitch(pitch) {
        const live = backend.liveNotes
        if (!live || live.length === 0)
            return false
        for (let i = 0; i < live.length; ++i) {
            if (live[i] === pitch)
                return true
        }
        return false
    }

    function requestRepaint() {
        revision += 1
        gridCanvas.requestPaint()
        keysCanvas.requestPaint()
    }

    Connections {
        target: backend.noteModel
        function onChanged() { root.requestRepaint() }
        function onBpmChanged() { root.requestRepaint() }
    }

    Connections {
        target: backend
        function onPlayheadChanged() { gridCanvas.requestPaint() }
        function onLiveNotesChanged() { root.requestRepaint() }
    }

    Connections {
        target: theme
        function onChanged() { root.requestRepaint() }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Sub-header strip: zoom controls, pointer telemetry, drag-to-DAW handle.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            color: theme.surface
            border.width: 0

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 8

                Label {
                    text: "PIANO ROLL"
                    font.family: "Monospace"
                    font.pixelSize: 11
                    font.letterSpacing: 1.6
                    font.bold: true
                    color: theme.accent
                }

                Label {
                    visible: root.hoveredPitch >= 0
                    text: {
                        const _lang = translator.language
                        return root.pitchName(root.hoveredPitch)
                               + "  @" + root.hoveredTime.toLocaleString(Qt.locale(), 'f', 2) + "s"
                    }
                    font.family: "Monospace"
                    font.pixelSize: 11
                    color: theme.foreground
                    opacity: 0.78
                }

                Item { Layout.fillWidth: true }

                Label {
                    text: qsTr("Click grid to add notes · Right-click note to delete · Drop audio/MIDI anywhere")
                    font.family: "Monospace"
                    font.pixelSize: 10
                    color: theme.foreground
                    opacity: 0.5
                    elide: Text.ElideRight
                    Layout.maximumWidth: 460
                    visible: root.width > 760
                }

                // Zoom out / in
                Rectangle {
                    width: 22; height: 20
                    radius: Math.min(4, theme.radius)
                    color: "transparent"
                    border.width: 1
                    border.color: theme.border
                    Label {
                        anchors.centerIn: parent
                        text: "-"
                        font.family: "Monospace"
                        font.pixelSize: 12
                        color: theme.foreground
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.pixelsPerSecond = Math.max(60, root.pixelsPerSecond - 30)
                            root.requestRepaint()
                        }
                    }
                }

                Rectangle {
                    width: 22; height: 20
                    radius: Math.min(4, theme.radius)
                    color: "transparent"
                    border.width: 1
                    border.color: theme.border
                    Label {
                        anchors.centerIn: parent
                        text: "+"
                        font.family: "Monospace"
                        font.pixelSize: 12
                        color: theme.foreground
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.pixelsPerSecond = Math.min(360, root.pixelsPerSecond + 30)
                            root.requestRepaint()
                        }
                    }
                }

                // Universal drag-and-drop .mid handle for DAWs (REAPER, Ardour, Bitwig, MuseScore).
                Rectangle {
                    id: dragChip
                    height: 20
                    width: dragLabel.implicitWidth + 14
                    radius: Math.min(4, theme.radius)
                    color: "transparent"
                    border.width: 1
                    border.color: theme.accent

                    Drag.dragType: Drag.Automatic
                    Drag.supportedActions: Qt.CopyAction

                    Label {
                        id: dragLabel
                        anchors.centerIn: parent
                        text: qsTr("DRAG .MID")
                        font.family: "Monospace"
                        font.pixelSize: 10
                        font.letterSpacing: 1.0
                        color: theme.accent
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.OpenHandCursor
                        drag.target: dragChip
                        onPressed: {
                            const uri = backend.prepareDragMidiPath()
                            if (uri.length > 0) {
                                dragChip.Drag.mimeData = { "text/uri-list": uri + "\r\n" }
                                dragChip.Drag.active = true
                            }
                        }
                        onReleased: {
                            dragChip.Drag.active = false
                            dragChip.x = 0
                            dragChip.y = 0
                        }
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

        // Main Piano Roll canvas area
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            // Left piano key strip synced vertically with Flickable.
            Canvas {
                id: keysCanvas
                x: 0
                y: -viewport.contentY
                width: root.keyGutterWidth
                height: root.contentHeightPx
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    ctx.font = "10px Monospace"
                    for (let p = root.maxPitch; p >= root.minPitch; --p) {
                        const row = root.maxPitch - p
                        const ry = row * root.rowHeight
                        const black = root.isBlackKey(p)
                        const live = root.isLivePitch(p)
                        ctx.fillStyle = live ? theme.accent : (black ? theme.background : theme.surface)
                        ctx.fillRect(0, ry, width, root.rowHeight)

                        ctx.strokeStyle = theme.border
                        ctx.lineWidth = 1
                        ctx.beginPath()
                        ctx.moveTo(0, ry + root.rowHeight - 0.5)
                        ctx.lineTo(width, ry + root.rowHeight - 0.5)
                        ctx.stroke()

                        if (live || p % 12 === 0 || p === root.hoveredPitch) {
                            ctx.fillStyle = live ? theme.accentForeground
                                                 : (p === root.hoveredPitch ? theme.accent : theme.foreground)
                            ctx.fillText(root.pitchName(p), 6, ry + root.rowHeight - 4)
                        }
                    }
                    ctx.fillStyle = theme.border
                    ctx.fillRect(width - 1, 0, 1, height)
                }
            }

            Flickable {
                id: viewport
                anchors.left: parent.left
                anchors.leftMargin: root.keyGutterWidth
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                contentWidth: root.contentWidthPx
                contentHeight: root.contentHeightPx
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Component.onCompleted: {
                    // Center around middle C (C4 = 60).
                    const middleRow = root.maxPitch - 60
                    contentY = Math.max(0, middleRow * root.rowHeight - height / 2)
                }

                Canvas {
                    id: gridCanvas
                    width: root.contentWidthPx
                    height: root.contentHeightPx

                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.fillStyle = theme.background
                        ctx.fillRect(0, 0, width, height)

                        // Horizontal pitch lanes (1px telemetry grid + live MIDI highlight)
                        for (let p = root.maxPitch; p >= root.minPitch; --p) {
                            const row = root.maxPitch - p
                            const ry = row * root.rowHeight
                            const live = root.isLivePitch(p)
                            if (live) {
                                ctx.save()
                                ctx.fillStyle = theme.accent
                                ctx.globalAlpha = 0.16
                                ctx.fillRect(0, ry, width, root.rowHeight)
                                ctx.globalAlpha = 0.9
                                ctx.fillRect(0, ry, 3, root.rowHeight)
                                ctx.restore()
                            } else if (root.isBlackKey(p)) {
                                ctx.fillStyle = Qt.rgba(1, 1, 1, 0.025)
                                ctx.fillRect(0, ry, width, root.rowHeight)
                            }
                            ctx.strokeStyle = (p % 12 === 0) ? theme.border : Qt.rgba(1, 1, 1, 0.05)
                            ctx.lineWidth = 1
                            ctx.beginPath()
                            ctx.moveTo(0, ry + 0.5)
                            ctx.lineTo(width, ry + 0.5)
                            ctx.stroke()
                        }

                        // Vertical beat & bar telemetry grid
                        const bpm = Math.max(20.0, backend.bpm)
                        const secPerBeat = 60.0 / bpm
                        const totalBeats = Math.ceil(root.timelineSeconds / secPerBeat)
                        for (let b = 0; b <= totalBeats; ++b) {
                            const bx = Math.round(b * secPerBeat * root.pixelsPerSecond) + 0.5
                            const isBar = (b % 4 === 0)
                            ctx.strokeStyle = isBar ? theme.border : Qt.rgba(1, 1, 1, 0.045)
                            ctx.lineWidth = 1
                            ctx.beginPath()
                            ctx.moveTo(bx, 0)
                            ctx.lineTo(bx, height)
                            ctx.stroke()
                        }

                        // MIDI Notes
                        const notes = backend.noteModel ? backend.noteModel.notesList() : []
                        const noteRadius = Math.min(3, theme.radius)
                        for (let i = 0; i < notes.length; ++i) {
                            const n = notes[i]
                            if (n.pitch < root.minPitch || n.pitch > root.maxPitch)
                                continue
                            const row = root.maxPitch - n.pitch
                            const nx = n.start * root.pixelsPerSecond
                            const nw = Math.max(8, (n.end - n.start) * root.pixelsPerSecond)
                            const ny = row * root.rowHeight + 2
                            const nh = root.rowHeight - 4
                            const alpha = 0.45 + 0.55 * (n.velocity / 127.0)

                            ctx.save()
                            ctx.globalAlpha = alpha
                            ctx.fillStyle = theme.accent
                            ctx.beginPath()
                            ctx.roundedRect(nx, ny, nw, nh, noteRadius, noteRadius)
                            ctx.fill()
                            ctx.restore()

                            ctx.strokeStyle = theme.foreground
                            ctx.globalAlpha = 0.25
                            ctx.lineWidth = 1
                            ctx.strokeRect(nx + 0.5, ny + 0.5, nw - 1, nh - 1)
                            ctx.globalAlpha = 1.0

                            if (nw >= 26) {
                                ctx.fillStyle = theme.accentForeground
                                ctx.font = "9px Monospace"
                                ctx.fillText(n.noteName, nx + 4, ny + nh - 3)
                            }
                        }

                        // Playhead telemetry beam
                        const px = Math.round(backend.playhead * root.pixelsPerSecond) + 0.5
                        ctx.strokeStyle = theme.accent
                        ctx.lineWidth = 1.5
                        ctx.beginPath()
                        ctx.moveTo(px, 0)
                        ctx.lineTo(px, height)
                        ctx.stroke()
                    }
                }

                HoverHandler {
                    onPointChanged: {
                        const row = Math.floor(point.position.y / root.rowHeight)
                        const p = root.maxPitch - row
                        root.hoveredPitch = Math.max(root.minPitch, Math.min(root.maxPitch, p))
                        root.hoveredTime = Math.max(0.0, point.position.x / root.pixelsPerSecond)
                        keysCanvas.requestPaint()
                    }
                    onHoveredChanged: {
                        if (!hovered) {
                            root.hoveredPitch = -1
                            keysCanvas.requestPaint()
                        }
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    preventStealing: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: function(mouse) {
                        const timeSec = Math.max(0.0, mouse.x / root.pixelsPerSecond)
                        const row = Math.floor(mouse.y / root.rowHeight)
                        const pitch = Math.max(root.minPitch, Math.min(root.maxPitch, root.maxPitch - row))
                        const notes = backend.noteModel ? backend.noteModel.notesList() : []

                        // Hit-test existing notes
                        let hitIndex = -1
                        for (let i = notes.length - 1; i >= 0; --i) {
                            const n = notes[i]
                            if (n.pitch === pitch && timeSec >= n.start && timeSec <= n.end) {
                                hitIndex = i
                                break
                            }
                        }

                        if (mouse.button === Qt.RightButton) {
                            if (hitIndex >= 0)
                                backend.noteModel.removeNote(hitIndex)
                            return
                        }

                        if (hitIndex >= 0) {
                            backend.setPlayhead(notes[hitIndex].start)
                            backend.previewNote(notes[hitIndex].pitch, notes[hitIndex].velocity)
                        } else {
                            // Insert note snapped to eighth-beat grid at pointer location.
                            const step = (60.0 / Math.max(20.0, backend.bpm)) / 2.0
                            const snapped = Math.floor(timeSec / step) * step
                            backend.noteModel.addNote(pitch, snapped, snapped + step, 100, 0)
                            backend.setPlayhead(snapped)
                            backend.previewNote(pitch, 100)
                        }
                    }
                    onWheel: function(wheel) {
                        if (wheel.modifiers & Qt.ControlModifier) {
                            const delta = wheel.angleDelta.y > 0 ? 20 : -20
                            root.pixelsPerSecond = Math.max(60, Math.min(360, root.pixelsPerSecond + delta))
                            root.requestRepaint()
                            wheel.accepted = true
                        } else {
                            wheel.accepted = false
                        }
                    }
                }
            }
        }
    }
}
