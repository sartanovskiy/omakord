# Tasks: `m1-foundation-audio-to-midi`

- [ ] **M1-A (`feat/m1-app-shell`)**: Native Omarchy Qt6/QML shell, `Theme` (`colors.toml` + `hyprctl`), `Translator` (`en`/`ru`), minimalist space/glitch 3-zone UI, Piano Roll view, `WorkerClient` (`QProcess` JSON), universal export/drag-and-drop/DAW autodetect, headless CLI `--json`, `pkgbuild/`, Qt Test suite.
- [ ] **M1-B (`feat/m1-ai-worker`)**: `worker/` Python package (`uv`), JSON CLI (`status`, `setup`, `transcribe`, `ingest-url`), pluggable engine registry, `Basic Pitch` ONNX CPU backend, `yt-dlp` + `ffmpeg` URL ingest, XDG storage (`~/.local/share/omakord/`), `pytest` suite.
- [ ] **M1-C (`feat/m1-audio-midi-io`)**: PipeWire system audio capture, ALSA/PipeWire MIDI keyboard input + virtual MIDI output (`Omakord In` / `Omakord Out`), `fluidsynth` playback with SoundFont autodetect and explicit UI warning, integrated into `Backend` + Qt Tests.
- [ ] **M1 Verification**: Full `bin/build`, `bin/test`, `uv run pytest`, offscreen QML screenshot verification, and Wit milestone note.
