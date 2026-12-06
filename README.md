# Omakord

Open-source Linux/Omarchy desktop music workbench — an open-model alternative to [OrbKord](https://orbkord.net/), built to native `omarchy-app` standards (C++ / Qt 6 Quick, live `colors.toml` theme, Hyprland rounding, Wayland-native) with a minimalist space/glitch aesthetic.

## Architecture

- **GUI & Core (`src/`):** C++17 + Qt 6 Quick (QML), compiled with `qmake6` into a single binary (`build/omakord`), installed via `pkgbuild/PKGBUILD`.
- **AI Worker (`worker/`):** Isolated Python worker managed by `uv` (`QProcess` + JSON protocol). Default CPU/ONNX engine: `Basic Pitch` ONNX (~20 MB), with pluggable profiles for `Transkun V2` / `MuScriptor`. Models and venv live in `~/.local/share/omakord/`.
- **Audio / MIDI I/O:** PipeWire system audio capture (`pw-record`), ALSA/PipeWire MIDI In & virtual MIDI Out (`Omakord In` / `Omakord Out`), `fluidsynth` playback with SoundFont autodetect, and universal DAW/notation export (drag-and-drop `.mid` / `.musicxml`, configurable external targets, headless CLI `--json`).

## Milestones (`openspec/project.md`)

- **M1 — Foundation, Audio-to-MIDI & Universal I/O:** `omarchy-app` shell, space/glitch UI, Piano Roll, PipeWire capture, `yt-dlp` URL ingest, `Basic Pitch` ONNX worker, FluidSynth playback, MIDI In/Out, universal DAW export & CLI `--json`.
- **M2 — Live & Offline Chord Analysis, Notation & Fretboard:** chord recognition (inversions, 7/9/11/13, slash chords, degrees `I–VII`), 2D Staff (`QQuickPaintedItem`) + MusicXML export, Guitar Fretboard.
- **M3 — Harmoniser & Progression Sequencer:** melody harmoniser with voice-leading and chord progression editor.
- **M4 — Microtonality & Extended AI Profiles:** EDO / `.scl` (Scala), MPE MIDI export, optional `Transkun V2` / `MuScriptor` worker profiles.

## Keyboard Shortcuts

| Key | Action |
|---|---|
| `Space` | Play / Pause |
| `1` / `2` / `3` / `4` | Switch view: Piano Roll / Staff / Fretboard / Harmoniser |
| `S` | Toggle split view (Piano Roll + Staff) |
| `R` | Start / Stop PipeWire system audio capture |
| `O` | Open audio or MIDI file |
| `E` | Export MIDI / MusicXML |
| `Ctrl+Z` / `Ctrl+Shift+Z` | Undo / Redo |
| `?` | Toggle shortcuts overlay |
| `Q` | Quit |

## Development

Contract and orchestration live in [openspec/project.md](openspec/project.md) and [docs/orchestration.md](docs/orchestration.md).
