from __future__ import annotations

import io
import math
import struct
import wave
from pathlib import Path
from typing import Any
from urllib.error import URLError

import numpy as np
import pytest

from omakord_worker import storage
from omakord_worker.engines.base import (
    EngineNotFoundError,
    EngineRegistry,
    ModelDownloadError,
    ModelNotInstalledError,
    AudioDecodeError,
)
from omakord_worker.engines.basic_pitch import (
    ANNOT_N_FRAMES,
    AUDIO_N_SAMPLES,
    BasicPitchOnnxEngine,
    MIDI_OFFSET,
)


def _write_sine_wav(path: Path, freq_hz: float = 440.0, duration_sec: float = 1.2, sample_rate: int = 22050) -> None:
    n_samples = int(duration_sec * sample_rate)
    frames = bytearray()
    for i in range(n_samples):
        val = int(16000 * math.sin(2.0 * math.pi * freq_hz * (i / sample_rate)))
        frames.extend(struct.pack("<h", val))
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        wf.writeframes(bytes(frames))


def test_storage_xdg_and_override_resolution(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    custom = tmp_path / "custom_omakord"
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(custom))
    monkeypatch.setenv("XDG_DATA_HOME", str(tmp_path / "xdg"))
    assert storage.get_data_dir() == custom
    assert storage.get_models_dir() == custom / "models"

    monkeypatch.delenv("OMAKORD_DATA_DIR")
    assert storage.get_data_dir() == tmp_path / "xdg" / "omakord"

    monkeypatch.delenv("XDG_DATA_HOME")
    assert storage.get_data_dir() == Path.home() / ".local" / "share" / "omakord"


def test_storage_atomic_write_cleans_up_on_error(tmp_path: Path) -> None:
    target = tmp_path / "sub" / "model.onnx"
    storage.atomic_write_bytes(target, b"initial")
    assert target.read_bytes() == b"initial"

    def failing_writer(fp: Path) -> None:
        fp.write_bytes(b"corrupt")
        raise RuntimeError("boom")

    with pytest.raises(RuntimeError, match="boom"):
        storage.atomic_write_with(target, failing_writer)

    assert target.read_bytes() == b"initial"
    assert [p.name for p in target.parent.iterdir()] == ["model.onnx"]


def test_registry_lists_and_resolves_engines(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path))
    registry = EngineRegistry.default()

    infos = registry.list_engines()
    assert len(infos) >= 1
    bp = next(i for i in infos if i.id == "basic-pitch")
    assert bp.installed is False

    model_path = tmp_path / "models" / "basic-pitch" / "nmp.onnx"
    storage.atomic_write_bytes(model_path, b"onnx-bytes")
    infos_after = registry.list_engines()
    bp_after = next(i for i in infos_after if i.id == "basic-pitch")
    assert bp_after.installed is True

    with pytest.raises(EngineNotFoundError):
        registry.get("nonexistent-engine")


def test_basic_pitch_transcribe_raises_when_model_missing(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path / "data"))
    wav = tmp_path / "clip.wav"
    _write_sine_wav(wav)

    engine = BasicPitchOnnxEngine()
    with pytest.raises(ModelNotInstalledError) as exc_info:
        engine.transcribe(wav)
    assert exc_info.value.code == "MODEL_NOT_INSTALLED"
    assert "omakord setup" in str(exc_info.value)


def test_basic_pitch_setup_downloads_atomically(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path / "data"))

    class _FakeResponse(io.BytesIO):
        def __enter__(self) -> "_FakeResponse":
            return self

        def __exit__(self, *args: Any) -> None:
            self.close()

    monkeypatch.setattr(
        "omakord_worker.engines.basic_pitch.urllib.request.urlopen",
        lambda req, timeout=60: _FakeResponse(b"FAKE_ONNX_MODEL_DATA"),
    )

    engine = BasicPitchOnnxEngine()
    first = engine.setup()
    expected_path = tmp_path / "data" / "models" / "basic-pitch" / "nmp.onnx"
    assert expected_path.is_file()
    assert expected_path.read_bytes() == b"FAKE_ONNX_MODEL_DATA"
    assert first["already_installed"] is False
    assert first["size_bytes"] == len(b"FAKE_ONNX_MODEL_DATA")

    second = engine.setup()
    assert second["already_installed"] is True


def test_basic_pitch_setup_download_failure_leaves_no_file(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path / "data"))

    def _fail(*args: Any, **kwargs: Any) -> Any:
        raise URLError("offline")

    monkeypatch.setattr("omakord_worker.engines.basic_pitch.urllib.request.urlopen", _fail)

    engine = BasicPitchOnnxEngine()
    with pytest.raises(ModelDownloadError) as exc_info:
        engine.setup()
    assert exc_info.value.code == "MODEL_DOWNLOAD_ERROR"
    assert not (tmp_path / "data" / "models" / "basic-pitch" / "nmp.onnx").exists()


def test_basic_pitch_transcribe_with_mocked_onnxruntime(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path / "data"))
    model_path = tmp_path / "data" / "models" / "basic-pitch" / "nmp.onnx"
    storage.atomic_write_bytes(model_path, b"dummy-onnx")

    wav = tmp_path / "test.wav"
    _write_sine_wav(wav, freq_hz=261.63, duration_sec=1.2)

    captured: dict[str, Any] = {}

    class _Port:
        def __init__(self, name: str) -> None:
            self.name = name

    class _FakeSession:
        def __init__(self, path: str, providers: list[str] | None = None) -> None:
            captured["model_path"] = path
            captured["providers"] = providers

        def get_inputs(self) -> list[_Port]:
            return [_Port("serving_default_input_2:0")]

        def get_outputs(self) -> list[_Port]:
            return [
                _Port("StatefulPartitionedCall:0"),
                _Port("StatefulPartitionedCall:1"),
                _Port("StatefulPartitionedCall:2"),
            ]

        def run(self, output_names: list[str], inputs: dict[str, np.ndarray]) -> list[np.ndarray]:
            x = inputs["serving_default_input_2:0"]
            captured["input_shape"] = x.shape
            captured["input_dtype"] = x.dtype

            n_frames = ANNOT_N_FRAMES
            note = np.zeros((1, n_frames, 88), dtype=np.float32)
            onset = np.zeros((1, n_frames, 88), dtype=np.float32)
            contour = np.zeros((1, n_frames, 88 * 3), dtype=np.float32)

            # Inject MIDI 60 (index 39) from frame 20..50 and MIDI 64 (index 43) from frame 60..95
            idx_c4 = 60 - MIDI_OFFSET
            idx_e4 = 64 - MIDI_OFFSET

            onset[0, 20, idx_c4] = 0.92
            note[0, 20:52, idx_c4] = 0.85

            onset[0, 60, idx_e4] = 0.88
            note[0, 60:95, idx_e4] = 0.80

            mapping = {
                "StatefulPartitionedCall:0": contour,
                "StatefulPartitionedCall:1": note,
                "StatefulPartitionedCall:2": onset,
            }
            return [mapping[name] for name in output_names]

    monkeypatch.setattr("omakord_worker.engines.basic_pitch.ort.InferenceSession", _FakeSession)

    engine = BasicPitchOnnxEngine()
    result = engine.transcribe(wav)

    assert captured["providers"] == ["CPUExecutionProvider"]
    assert captured["input_shape"] == (1, AUDIO_N_SAMPLES, 1)
    assert captured["input_dtype"] == np.float32
    assert result.engine == "basic-pitch"
    assert result.duration_sec == pytest.approx(1.2, abs=0.05)

    pitches = [n.pitch for n in result.notes]
    assert 60 in pitches
    assert 64 in pitches
    assert result.notes == sorted(result.notes, key=lambda n: (n.start, n.pitch, n.end))
    for note in result.notes:
        assert 1 <= note.velocity <= 127
        assert note.end > note.start


def test_basic_pitch_transcribe_missing_input_file_raises(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path / "data"))
    model_path = tmp_path / "data" / "models" / "basic-pitch" / "nmp.onnx"
    storage.atomic_write_bytes(model_path, b"dummy-onnx")

    engine = BasicPitchOnnxEngine()
    with pytest.raises(AudioDecodeError) as exc_info:
        engine.transcribe(tmp_path / "missing.wav")
    assert exc_info.value.code == "AUDIO_DECODE_ERROR"
