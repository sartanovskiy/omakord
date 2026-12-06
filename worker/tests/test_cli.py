from __future__ import annotations

import json
from pathlib import Path
from typing import Any

import mido
import pytest

from omakord_worker import cli, storage
from omakord_worker.engines.base import TranscriptionResult
from omakord_worker.midi_io import NoteEvent


def test_cli_status_json_reports_missing_model(
    monkeypatch: pytest.MonkeyPatch,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path))
    monkeypatch.setattr("omakord_worker.cli.shutil.which", lambda name: f"/usr/bin/{name}")

    exit_code = cli.main(["status", "--json"])
    captured = capsys.readouterr()

    assert exit_code == 0
    payload = json.loads(captured.out)
    assert payload["ok"] is True
    assert payload["ready"] is False
    assert payload["data_dir"] == str(tmp_path)
    assert "basic-pitch" in payload["missing"]
    bp = next(e for e in payload["engines"] if e["id"] == "basic-pitch")
    assert bp["installed"] is False


def test_cli_status_json_ready_when_model_and_ffmpeg_present(
    monkeypatch: pytest.MonkeyPatch,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path))
    monkeypatch.setattr("omakord_worker.cli.shutil.which", lambda name: f"/usr/bin/{name}")
    storage.atomic_write_bytes(tmp_path / "models" / "basic-pitch" / "nmp.onnx", b"onnx")

    exit_code = cli.main(["status", "--json"])
    captured = capsys.readouterr()

    assert exit_code == 0
    payload = json.loads(captured.out)
    assert payload["ok"] is True
    assert payload["ready"] is True
    assert payload["missing"] == []
    bp = next(e for e in payload["engines"] if e["id"] == "basic-pitch")
    assert bp["installed"] is True


def test_cli_setup_json_installs_model(
    monkeypatch: pytest.MonkeyPatch,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path))

    def _fake_setup(self: Any, data_dir: Path | None = None, **kwargs: Any) -> dict[str, Any]:
        target = storage.get_models_dir(data_dir) / "basic-pitch" / "nmp.onnx"
        storage.atomic_write_bytes(target, b"onnx-weights")
        return {
            "engine": "basic-pitch",
            "model_path": str(target),
            "already_installed": False,
            "size_bytes": 12,
        }

    monkeypatch.setattr("omakord_worker.engines.basic_pitch.BasicPitchOnnxEngine.setup", _fake_setup)

    exit_code = cli.main(["setup", "--engine", "basic-pitch", "--json"])
    captured = capsys.readouterr()

    assert exit_code == 0
    payload = json.loads(captured.out)
    assert payload["ok"] is True
    assert payload["engine"] == "basic-pitch"
    assert (tmp_path / "models" / "basic-pitch" / "nmp.onnx").is_file()


def test_cli_setup_unknown_engine_outputs_json_error(
    monkeypatch: pytest.MonkeyPatch,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path))

    exit_code = cli.main(["setup", "--engine", "does-not-exist", "--json"])
    captured = capsys.readouterr()

    assert exit_code != 0
    payload = json.loads(captured.out)
    assert payload["ok"] is False
    assert payload["code"] == "ENGINE_NOT_FOUND"
    assert payload["error"]
    assert captured.err.strip()


def test_cli_transcribe_outputs_contract_json_and_midi(
    monkeypatch: pytest.MonkeyPatch,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
) -> None:
    monkeypatch.setenv("OMAKORD_DATA_DIR", str(tmp_path))
    audio = tmp_path / "input.wav"
    audio.write_bytes(b"RIFF")
    out_mid = tmp_path / "out.mid"

    fake_result = TranscriptionResult(
        engine="basic-pitch",
        duration_sec=2.0,
        bpm=120.0,
        notes=[
            NoteEvent(pitch=60, start=0.0, end=0.5, velocity=100),
            NoteEvent(pitch=64, start=0.5, end=1.0, velocity=92),
        ],
    )
    monkeypatch.setattr(
        "omakord_worker.engines.basic_pitch.BasicPitchOnnxEngine.transcribe",
        lambda self, audio_path, data_dir=None, **kwargs: fake_result,
    )

    exit_code = cli.main(
        [
            "transcribe",
            "--input",
            str(audio),
            "--engine",
            "basic-pitch",
            "--output-mid",
            str(out_mid),
            "--json",
        ]
    )
    captured = capsys.readouterr()

    assert exit_code == 0
    payload = json.loads(captured.out)
    assert payload == {
        "ok": True,
        "engine": "basic-pitch",
        "duration_sec": 2.0,
        "bpm": 120.0,
        "midi_path": str(out_mid),
        "notes": [
            {"pitch": 60, "start": 0.0, "end": 0.5, "velocity": 100},
            {"pitch": 64, "start": 0.5, "end": 1.0, "velocity": 92},
        ],
    }
    assert out_mid.is_file()
    parsed = mido.MidiFile(out_mid)
    assert parsed.type == 0


def test_cli_ingest_url_delegates_and_outputs_json(
    monkeypatch: pytest.MonkeyPatch,
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
) -> None:
    out_wav = tmp_path / "out.wav"
    monkeypatch.setattr(
        "omakord_worker.cli.ingest_url",
        lambda url, output_wav, **kwargs: {
            "ok": True,
            "url": url,
            "output_wav": str(output_wav),
            "sample_rate": 44100,
            "channels": 2,
            "duration_sec": 3.5,
        },
    )

    exit_code = cli.main(
        [
            "ingest-url",
            "--url",
            "https://example.com/audio",
            "--output-wav",
            str(out_wav),
            "--json",
        ]
    )
    captured = capsys.readouterr()

    assert exit_code == 0
    payload = json.loads(captured.out)
    assert payload["ok"] is True
    assert payload["output_wav"] == str(out_wav)
    assert payload["duration_sec"] == 3.5


def test_cli_invalid_args_still_emit_valid_json_error(capsys: pytest.CaptureFixture[str]) -> None:
    exit_code = cli.main(["transcribe", "--json"])
    captured = capsys.readouterr()

    assert exit_code != 0
    payload = json.loads(captured.out)
    assert payload["ok"] is False
    assert payload["code"] == "INVALID_ARGUMENTS"
    assert captured.err.strip()
