import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: panel
    color: theme.background

    property real glitchOpacity: 0.0

    readonly property bool isActive: backend.recording || backend.playing || backend.liveLevel > 0.01
    readonly property string modeBadge: {
        const _lang = translator.language
        if (backend.recording)
            return qsTr("LIVE CAPTURE")
        if (backend.playing)
            return qsTr("PLAYBACK")
        if (backend.liveNotes.length > 0)
            return qsTr("LIVE MIDI")
        return qsTr("STANDBY")
    }
    readonly property string sourceTag: {
        const _lang = translator.language
        if (backend.recording)
            return qsTr("AUDIO")
        if (backend.liveNotes.length > 0)
            return qsTr("MIDI")
        return qsTr("TRACK")
    }

    function repaintCanvases() {
        if (waveCanvas.width > 0 && waveCanvas.height > 0)
            waveCanvas.requestPaint()
        if (chromaCanvas.width > 0 && chromaCanvas.height > 0)
            chromaCanvas.requestPaint()
    }

    Connections {
        target: backend
        function onLiveTelemetryChanged() { panel.repaintCanvases() }
        function onRecordingChanged() { panel.repaintCanvases() }
        function onPlayingChanged() { panel.repaintCanvases() }
        function onGlitchPulse() {
            if (!backend.reducedMotion)
                scanlineAnim.restart()
        }
        function onChordHistoryChanged() {
            historyScrollTimer.restart()
        }
    }

    Connections {
        target: theme
        function onChanged() { panel.repaintCanvases() }
    }

    Timer {
        id: historyScrollTimer
        interval: 20
        repeat: false
        onTriggered: {
            if (historyFlick.contentWidth > historyFlick.width)
                historyFlick.contentX = historyFlick.contentWidth - historyFlick.width
        }
    }

    SequentialAnimation {
        id: scanlineAnim
        NumberAnimation { target: panel; property: "glitchOpacity"; from: 0.0; to: 0.85; duration: 38 }
        NumberAnimation { target: panel; property: "glitchOpacity"; to: 0.25; duration: 35 }
        NumberAnimation { target: panel; property: "glitchOpacity"; to: 0.65; duration: 30 }
        NumberAnimation { target: panel; property: "glitchOpacity"; to: 0.0; duration: 85 }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // LEFT PANE: Real-Time Waveform Oscilloscope & 12-Bin Chromagram Spectrum
        Item {
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredWidth: Math.round(panel.width * 0.58)

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 6

                // Telemetry sub-header
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        width: 7
                        height: 7
                        radius: 4
                        color: backend.recording ? theme.color(1) : (panel.isActive ? theme.accent : theme.border)
                    }

                    Label {
                        text: qsTr("SIGNAL MONITOR")
                        font.family: "Monospace"
                        font.pixelSize: 10
                        font.bold: true
                        font.letterSpacing: 1.4
                        color: theme.foreground
                        opacity: 0.72
                    }

                    Rectangle {
                        height: 18
                        width: badgeLbl.implicitWidth + 12
                        radius: Math.min(3, theme.radius)
                        color: backend.recording
                            ? Qt.rgba(1, 0.25, 0.25, 0.16)
                            : (panel.isActive ? Qt.rgba(1, 1, 1, 0.05) : "transparent")
                        border.width: 1
                        border.color: backend.recording ? theme.color(1) : (panel.isActive ? theme.accent : theme.border)

                        Label {
                            id: badgeLbl
                            anchors.centerIn: parent
                            text: panel.modeBadge
                            font.family: "Monospace"
                            font.pixelSize: 9
                            font.bold: true
                            font.letterSpacing: 1.0
                            color: backend.recording ? theme.color(1) : (panel.isActive ? theme.accent : theme.foreground)
                            opacity: panel.isActive ? 1.0 : 0.55
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Compact RMS level bar
                    Label {
                        text: qsTr("RMS")
                        font.family: "Monospace"
                        font.pixelSize: 9
                        color: theme.foreground
                        opacity: 0.5
                    }

                    Rectangle {
                        Layout.preferredWidth: 72
                        Layout.preferredHeight: 6
                        radius: Math.min(3, theme.radius)
                        color: theme.surface
                        border.width: 1
                        border.color: theme.border
                        clip: true

                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: Math.max(0, Math.min(parent.width, parent.width * backend.liveLevel))
                            color: backend.liveLevel > 0.85 ? theme.color(1) : theme.accent
                        }
                    }

                    Label {
                        text: Math.round(backend.liveLevel * 100) + "%"
                        font.family: "Monospace"
                        font.pixelSize: 10
                        color: theme.foreground
                        opacity: 0.7
                        Layout.preferredWidth: 32
                        horizontalAlignment: Text.AlignRight
                    }
                }

                // Waveform Oscilloscope Canvas (48 peak bars)
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 62
                    radius: Math.min(4, theme.radius)
                    color: theme.surface
                    border.width: 1
                    border.color: theme.border
                    clip: true

                    Canvas {
                        id: waveCanvas
                        anchors.fill: parent
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()

                        onPaint: {
                            if (width <= 0 || height <= 0)
                                return
                            const ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)

                            // Subtle 1px cosmic telemetry grid
                            ctx.strokeStyle = Qt.rgba(1, 1, 1, 0.04)
                            ctx.lineWidth = 1
                            const stepX = Math.max(24, Math.floor(width / 12))
                            for (let gx = stepX; gx < width; gx += stepX) {
                                ctx.beginPath(); ctx.moveTo(gx + 0.5, 0); ctx.lineTo(gx + 0.5, height); ctx.stroke()
                            }
                            const midY = Math.round(height / 2) + 0.5
                            ctx.strokeStyle = Qt.rgba(1, 1, 1, 0.08)
                            ctx.beginPath(); ctx.moveTo(0, midY); ctx.lineTo(width, midY); ctx.stroke()

                            const bars = backend.liveWaveform || []
                            const count = bars.length > 0 ? bars.length : 48
                            const padX = 8
                            const usableW = Math.max(1, width - padX * 2)
                            const slotW = usableW / count
                            const barW = Math.max(2, Math.floor(slotW * 0.62))
                            const maxHalfH = Math.max(4, (height - 12) / 2)

                            for (let i = 0; i < count; ++i) {
                                const val = (i < bars.length) ? Math.max(0.0, Math.min(1.0, Number(bars[i]))) : 0.0
                                const halfH = Math.max(1.5, val * maxHalfH)
                                const bx = Math.round(padX + i * slotW + (slotW - barW) * 0.5)
                                ctx.save()
                                ctx.fillStyle = theme.accent
                                ctx.globalAlpha = val > 0.02 ? (0.35 + 0.65 * val) : 0.16
                                ctx.fillRect(bx, midY - halfH, barW, halfH * 2)
                                ctx.restore()
                            }
                        }
                    }

                    // Scanline glitch pulse overlay
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        y: parent.height * 0.35
                        height: 2
                        color: theme.accent
                        opacity: panel.glitchOpacity * 0.85
                        visible: panel.glitchOpacity > 0.01 && !backend.reducedMotion
                    }
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        y: parent.height * 0.35 + 2
                        height: 1
                        color: theme.color(6)
                        opacity: panel.glitchOpacity * 0.65
                        visible: panel.glitchOpacity > 0.01 && !backend.reducedMotion
                    }
                }

                // 12-Bin Harmonic Chromagram Spectrum Canvas
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 68
                    radius: Math.min(4, theme.radius)
                    color: theme.surface
                    border.width: 1
                    border.color: theme.border
                    clip: true

                    Canvas {
                        id: chromaCanvas
                        anchors.fill: parent
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()

                        onPaint: {
                            if (width <= 0 || height <= 0)
                                return
                            const ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)

                            const labels = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
                            const chroma = backend.liveChroma || []
                            const labelBand = 16
                            const topPad = 6
                            const chartH = Math.max(8, height - labelBand - topPad)

                            // Horizontal 1px cosmic grid guides
                            ctx.strokeStyle = Qt.rgba(1, 1, 1, 0.04)
                            ctx.lineWidth = 1
                            for (let g = 1; g <= 2; ++g) {
                                const gy = Math.round(topPad + (chartH * g) / 3) + 0.5
                                ctx.beginPath(); ctx.moveTo(0, gy); ctx.lineTo(width, gy); ctx.stroke()
                            }

                            const padX = 8
                            const usableW = Math.max(1, width - padX * 2)
                            const slotW = usableW / 12
                            const barW = Math.max(6, Math.floor(slotW * 0.62))

                            ctx.font = "10px Monospace"
                            ctx.textAlign = "center"

                            for (let i = 0; i < 12; ++i) {
                                const energy = (i < chroma.length) ? Math.max(0.0, Math.min(1.0, Number(chroma[i]))) : 0.0
                                const cx = padX + i * slotW + slotW * 0.5
                                const bx = Math.round(cx - barW * 0.5)
                                const bh = Math.max(2, Math.round(energy * chartH))
                                const by = topPad + chartH - bh

                                // Background track column
                                ctx.fillStyle = Qt.rgba(1, 1, 1, 0.03)
                                ctx.fillRect(bx, topPad, barW, chartH)

                                // Active chroma energy bar
                                ctx.save()
                                ctx.fillStyle = theme.accent
                                ctx.globalAlpha = energy > 0.04 ? (0.28 + 0.72 * energy) : 0.14
                                ctx.fillRect(bx, by, barW, bh)
                                if (energy >= 0.45) {
                                    ctx.globalAlpha = 1.0
                                    ctx.fillRect(bx, by, barW, 2)
                                }
                                ctx.restore()

                                // Pitch-class label
                                ctx.save()
                                ctx.fillStyle = energy >= 0.55 ? theme.accent : theme.foreground
                                ctx.globalAlpha = energy >= 0.55 ? 1.0 : 0.55
                                ctx.fillText(labels[i], cx, height - 4)
                                ctx.restore()
                            }
                        }
                    }
                }
            }
        }

        // 1px vertical divider
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: theme.border
        }

        // RIGHT PANE: Live Chord HUD & Scrolling Progression History
        Item {
            Layout.fillHeight: true
            Layout.fillWidth: true
            Layout.preferredWidth: Math.round(panel.width * 0.42)

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 8

                // HUD header row
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8

                    Label {
                        text: qsTr("LIVE CHORD HUD")
                        font.family: "Monospace"
                        font.pixelSize: 10
                        font.bold: true
                        font.letterSpacing: 1.4
                        color: theme.foreground
                        opacity: 0.72
                    }

                    Rectangle {
                        height: 18
                        width: srcTagLbl.implicitWidth + 10
                        radius: Math.min(3, theme.radius)
                        color: theme.surface
                        border.width: 1
                        border.color: theme.border

                        Label {
                            id: srcTagLbl
                            anchors.centerIn: parent
                            text: panel.sourceTag
                            font.family: "Monospace"
                            font.pixelSize: 9
                            color: theme.accent
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Rectangle {
                        visible: backend.chordHistory.length > 0
                        height: 18
                        width: clearHistLbl.implicitWidth + 10
                        radius: Math.min(3, theme.radius)
                        color: "transparent"
                        border.width: 1
                        border.color: theme.border

                        Label {
                            id: clearHistLbl
                            anchors.centerIn: parent
                            text: qsTr("Clear")
                            font.family: "Monospace"
                            font.pixelSize: 9
                            color: theme.foreground
                            opacity: 0.75
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: backend.clearChordHistory()
                        }
                    }
                }

                // Hero chord display card
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 84
                    radius: Math.min(4, theme.radius)
                    color: theme.surface
                    border.width: 1
                    border.color: panel.glitchOpacity > 0.05 ? theme.accent : theme.border
                    clip: true

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 14

                        // Large monospace chord name
                        Label {
                            text: backend.currentChord
                            font.family: "Monospace"
                            font.pixelSize: 38
                            font.bold: true
                            color: backend.currentChord === "---" ? theme.foreground : theme.accent
                            opacity: backend.currentChord === "---" ? 0.35 : 1.0
                            Layout.minimumWidth: 96
                        }

                        Rectangle {
                            width: 1
                            Layout.fillHeight: true
                            Layout.topMargin: 14
                            Layout.bottomMargin: 14
                            color: theme.border
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            RowLayout {
                                spacing: 8
                                Label {
                                    text: qsTr("DEGREE")
                                    font.family: "Monospace"
                                    font.pixelSize: 9
                                    font.letterSpacing: 1.0
                                    color: theme.foreground
                                    opacity: 0.5
                                }
                                Rectangle {
                                    height: 20
                                    width: Math.max(30, degLbl.implicitWidth + 12)
                                    radius: Math.min(3, theme.radius)
                                    color: theme.background
                                    border.width: 1
                                    border.color: backend.currentDegree === "--" ? theme.border : theme.accent

                                    Label {
                                        id: degLbl
                                        anchors.centerIn: parent
                                        text: backend.currentDegree
                                        font.family: "Monospace"
                                        font.pixelSize: 12
                                        font.bold: true
                                        color: backend.currentDegree === "--" ? theme.foreground : theme.accent
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                Label {
                                    text: qsTr("NOTES")
                                    font.family: "Monospace"
                                    font.pixelSize: 9
                                    font.letterSpacing: 1.0
                                    color: theme.foreground
                                    opacity: 0.5
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: backend.activeNotesText.length > 0 ? backend.activeNotesText : "--"
                                    font.family: "Monospace"
                                    font.pixelSize: 12
                                    font.bold: true
                                    color: theme.foreground
                                    opacity: backend.activeNotesText.length > 0 ? 0.9 : 0.4
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }

                    // Bottom glitch scanline accent
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 2
                        color: theme.accent
                        opacity: panel.glitchOpacity
                        visible: panel.glitchOpacity > 0.01 && !backend.reducedMotion
                    }
                }

                // Live scrolling chord progression history
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            text: qsTr("PROGRESSION")
                            font.family: "Monospace"
                            font.pixelSize: 9
                            font.letterSpacing: 1.2
                            color: theme.foreground
                            opacity: 0.52
                        }
                        Item { Layout.fillWidth: true }
                        Label {
                            visible: backend.chordHistory.length > 0
                            text: backend.chordHistory.length + ""
                            font.family: "Monospace"
                            font.pixelSize: 9
                            color: theme.accent
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.minimumHeight: 40
                        radius: Math.min(4, theme.radius)
                        color: theme.surface
                        border.width: 1
                        border.color: theme.border
                        clip: true

                        Label {
                            anchors.centerIn: parent
                            width: parent.width - 16
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            visible: backend.chordHistory.length === 0
                            text: qsTr("Press R for live PipeWire capture or Space to play")
                            font.family: "Monospace"
                            font.pixelSize: 10
                            color: theme.foreground
                            opacity: 0.45
                        }

                        Flickable {
                            id: historyFlick
                            anchors.fill: parent
                            anchors.margins: 6
                            visible: backend.chordHistory.length > 0
                            contentWidth: historyRow.implicitWidth
                            contentHeight: height
                            flickableDirection: Flickable.HorizontalFlick
                            boundsBehavior: Flickable.StopAtBounds
                            clip: true

                            Row {
                                id: historyRow
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 6

                                Repeater {
                                    model: backend.chordHistory
                                    delegate: Rectangle {
                                        readonly property bool isLatest: index === backend.chordHistory.length - 1
                                        height: 30
                                        width: chipCol.implicitWidth + 16
                                        radius: Math.min(4, theme.radius)
                                        color: isLatest ? theme.background : Qt.rgba(1, 1, 1, 0.03)
                                        border.width: 1
                                        border.color: isLatest ? theme.accent : theme.border

                                        Row {
                                            id: chipCol
                                            anchors.centerIn: parent
                                            spacing: 5

                                            Label {
                                                text: modelData.chord || "---"
                                                font.family: "Monospace"
                                                font.pixelSize: 12
                                                font.bold: true
                                                color: isLatest ? theme.accent : theme.foreground
                                            }
                                            Label {
                                                anchors.verticalCenter: parent.verticalCenter
                                                text: modelData.degree || ""
                                                font.family: "Monospace"
                                                font.pixelSize: 9
                                                color: theme.foreground
                                                opacity: 0.6
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Bottom 1px border separating Live Monitor Studio from lower workspace
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: theme.border
    }
}
