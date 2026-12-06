# Change: `m1-foundation-audio-to-midi`

## Goal

Deliver a working, buildable, tested **Milestone 1** of Omakord:
1. Native `omarchy-app` C++ / Qt 6 Quick GUI with minimalist space/glitch aesthetic, live `colors.toml` theme & Hyprland rounding, live `en`/`ru` i18n, interactive Piano Roll, universal export/DAW autodetect, and headless CLI `--json`.
2. Isolated `uv`-managed Python AI worker (`worker/`) implementing the JSON CLI protocol with `Basic Pitch` ONNX transcription and `yt-dlp` + `ffmpeg` URL audio ingestion, storing models in `~/.local/share/omakord/`.
3. Live audio/MIDI I/O layer: PipeWire system audio capture (`pw-record`), ALSA/PipeWire MIDI keyboard input + virtual MIDI output (`Omakord In` / `Omakord Out`), and `fluidsynth` MIDI playback with SoundFont autodetect.

## Worktree Split (Zero Hot-File Overlap)

- **M1-A (`feat/m1-app-shell`)**: `omakord.pro`, `bin/*`, `src/*`, `tests/*`, `pkgbuild/*`, `LICENSE`.
- **M1-B (`feat/m1-ai-worker`)**: `worker/*` (completely independent of `src/`). Runs in parallel with M1-A.
- **M1-C (`feat/m1-audio-midi-io`)**: Starts after M1-A merges to `main`. Adds PipeWire capture, ALSA MIDI In/Out, and FluidSynth playback into `src/` and `tests/`.

## Acceptance Criteria

- `bin/build` succeeds cleanly with `qmake6` + `make` producing `build/omakord`.
- `bin/test` passes offscreen (`QT_QPA_PLATFORM=offscreen`) covering `Theme`, `Translator`, `PianoRoll` note model, `WorkerClient` JSON parsing, `ExportManager` DAW detection/config, and CLI `--json`.
- `cd worker && uv run pytest` passes covering worker CLI JSON contract, MIDI generation, and mocked/real transcription pipeline.
- `omakord --help` and `omakord status --json` work headless (`QT_QPA_PLATFORM=offscreen`).
- Visual offscreen capture of `Main.qml` verifies the minimalist space/glitch layout, 3-zone structure, view switcher (`1–4`), and `colors.toml` accent binding.
