# Omakord — Project Contract (`OpenSpec`)

Open-source Linux/Omarchy desktop music workbench — an open-model alternative to OrbKord built to `omarchy-app` native standards with a minimalist space/glitch aesthetic.

## 1. Product Scope & Milestones

All four core OrbKord domains are in scope, delivered vertically in four shippable milestones:

- **M1 — Foundation, Audio-to-MIDI & Universal I/O**
  - Native C++ / Qt 6 Quick (`qmake6`) single-binary shell following `omarchy-app` (`colors.toml` live theme, Hyprland `decoration:rounding`, `xdg-desktop-portal` file picker, keyboard-first `?` / `Q` / `Space` / `Ctrl+Z`, `PKGBUILD` + `.desktop` + `.svg`).
  - Minimalist space/glitch visual language: deep dark canvas (`background` from `colors.toml`, fallback `#08090D`), 1px telemetry grids, monospace readouts (notes, timecodes, BPM, degrees), functional glitch pulses (chord change, PipeWire capture, AI inference) with reduced-motion toggle, all accents bound to `theme.accent`.
  - Three-zone single window: top transport/source/export bar, central view switcher (`1` Piano Roll, `2` Staff, `3` Fretboard, `4` Harmoniser, split-view `Piano Roll + Staff`), bottom live chord telemetry strip + status bar.
  - Pluggable AI worker (`worker/`, Python managed by `uv`, invoked from C++ via `QProcess` with JSON protocol). Default CPU/ONNX engine: `Basic Pitch` ONNX (~20 MB). Models and venv stored in `~/.local/share/omakord/` (never committed to git).
  - Inputs: local audio files (`WAV/MP3/FLAC/OGG`), PipeWire system audio capture, `yt-dlp` URL ingestion, ALSA/PipeWire MIDI keyboard input.
  - Playback: `fluidsynth` with SoundFont autodetect (`/usr/share/soundfonts` → MuseScore 4 bundled SoundFont → explicit UI warning if missing).
  - Universal integration: drag-and-drop `.mid` / `.musicxml`, virtual MIDI port (`Omakord In` / `Omakord Out`), configurable "Open in…" targets (`~/.config/omakord/config.json`) with autodetect (`reaper`, `mscore`, `ardour`, `bitwig-studio`, `xdg-open`), and headless CLI (`omakord transcribe|chords|export|setup --json`).
  - Live i18n (`Translator` watching `~/.config/omarchy/language`) with `en.json` and `ru.json`; musical symbols (`Cmaj7`, `F#m9`, `BPM`, `EDO`) stay universal.

- **M2 — Live & Offline Chord Analysis, Notation & Fretboard**
  - Real-time (MIDI In + audio chroma) and offline chord recognizer: triads, inversions, 7/9/11/13 extensions, slash chords, key detection, and Roman numeral degrees (`I–VII`).
  - 2D Staff renderer (`QQuickPaintedItem`, treble & bass clef, shared C++ layout/paint logic) + MusicXML (`.musicxml`) export with clefs, measures, and chord symbols.
  - Interactive Guitar Fretboard view synchronized with Piano Roll, Staff, and live MIDI/chords.

- **M3 — Harmoniser & Progression Sequencer**
  - Melody harmonisation engine with voice-leading constraints and style presets.
  - Chord progression sequencer/editor with playback via FluidSynth / virtual MIDI out and export to `.mid` / `.musicxml`.

- **M4 — Microtonality & Extended AI Profiles**
  - Arbitrary EDO (`12/19/24/31/...`) and Scala `.scl` import, tuning-aware playback and MPE MIDI export.
  - Optional downloadable AI profiles in the pluggable worker (`Transkun V2` ONNX for piano, `MuScriptor` / NeuralNote v2 GGUF).

## 2. Target Hardware & Constraints

- Host target: ASUS ZenBook UX363EA — Intel Core i7-1165G7 (4C/8T), Intel Iris Xe iGPU (no discrete NVIDIA GPU), 15 GiB RAM (~3–4 GiB available headroom under desktop load).
- Default AI inference MUST run on CPU/ONNX within ≤ 1 GB RAM peak and return within a few seconds for typical clips.
- Never silently degrade when a dependency (SoundFont, `pw-record`, `yt-dlp`, worker venv/models) is missing: surface an explicit actionable message in the window and in CLI stderr/JSON.

## 3. Worker JSON Protocol Contract (Language-Agnostic)

C++ invokes the worker via `QProcess`:
- `omakord-worker status --json` → `{ "ok": true, "ready": bool, "data_dir": str, "engines": [...], "missing": [...] }`
- `omakord-worker setup --engine basic-pitch --json` → installs/verifies model weights into `~/.local/share/omakord/models/`
- `omakord-worker transcribe --input <audio> --engine basic-pitch --output-mid <path> --json` → `{ "ok": true, "engine": str, "duration_sec": float, "bpm": float, "midi_path": str, "notes": [ { "pitch": int, "start": float, "end": float, "velocity": int } ] }`
- `omakord-worker ingest-url --url <url> --output-wav <path> --json` → downloads and normalizes audio via `yt-dlp` + `ffmpeg`

All commands exit `0` on success (JSON on stdout) or non-zero on failure (JSON error payload `{ "ok": false, "error": str, "code": str }` on stdout and human message on stderr). Any engine can later be swapped to a native C++/Rust binary keeping the same CLI contract.
