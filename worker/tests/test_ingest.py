from __future__ import annotations

import subprocess
import wave
from pathlib import Path
from typing import Any

import pytest

from omakord_worker.ingest import IngestError, ingest_url


def _write_dummy_wav(path: Path, sample_rate: int = 44100, channels: int = 2, duration_sec: float = 0.5) -> None:
    n_frames = int(sample_rate * duration_sec)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(channels)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        wf.writeframes(b"\x00\x00" * n_frames * channels)


def test_ingest_rejects_invalid_url(tmp_path: Path) -> None:
    with pytest.raises(IngestError) as exc_info:
        ingest_url("file:///etc/passwd", tmp_path / "out.wav")
    assert exc_info.value.code == "INVALID_URL"


def test_ingest_reports_missing_yt_dlp(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setattr(
        "omakord_worker.ingest.shutil.which",
        lambda name: None if name == "yt-dlp" else f"/usr/bin/{name}",
    )
    with pytest.raises(IngestError) as exc_info:
        ingest_url("https://example.com/track", tmp_path / "out.wav")
    assert exc_info.value.code == "MISSING_DEPENDENCY"
    assert "yt-dlp" in str(exc_info.value)


def test_ingest_reports_missing_ffmpeg(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setattr(
        "omakord_worker.ingest.shutil.which",
        lambda name: None if name == "ffmpeg" else f"/usr/bin/{name}",
    )
    with pytest.raises(IngestError) as exc_info:
        ingest_url("https://example.com/track", tmp_path / "out.wav")
    assert exc_info.value.code == "MISSING_DEPENDENCY"
    assert "ffmpeg" in str(exc_info.value)


def test_ingest_handles_yt_dlp_failure(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setattr("omakord_worker.ingest.shutil.which", lambda name: f"/usr/bin/{name}")

    def _fake_run(cmd: list[str], **kwargs: Any) -> subprocess.CompletedProcess[str]:
        return subprocess.CompletedProcess(cmd, returncode=1, stdout="", stderr="ERROR: video unavailable")

    monkeypatch.setattr("omakord_worker.ingest.subprocess.run", _fake_run)

    with pytest.raises(IngestError) as exc_info:
        ingest_url("https://example.com/bad", tmp_path / "out.wav")
    assert exc_info.value.code == "INGEST_DOWNLOAD_FAILED"
    assert "video unavailable" in str(exc_info.value)


def test_ingest_url_success_writes_atomic_wav(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setattr("omakord_worker.ingest.shutil.which", lambda name: f"/usr/bin/{name}")
    commands: list[list[str]] = []

    def _fake_run(cmd: list[str], **kwargs: Any) -> subprocess.CompletedProcess[str]:
        commands.append(cmd)
        prog = Path(cmd[0]).name
        if prog == "yt-dlp":
            out_idx = cmd.index("-o") + 1
            template = cmd[out_idx]
            downloaded = Path(template.replace("%(ext)s", "webm"))
            downloaded.write_bytes(b"fake-webm-audio")
            return subprocess.CompletedProcess(cmd, returncode=0, stdout="", stderr="")
        if prog == "ffmpeg":
            out_wav = Path(cmd[-1])
            _write_dummy_wav(out_wav, sample_rate=44100, channels=2, duration_sec=0.5)
            return subprocess.CompletedProcess(cmd, returncode=0, stdout="", stderr="")
        raise AssertionError(f"Unexpected command: {cmd}")

    monkeypatch.setattr("omakord_worker.ingest.subprocess.run", _fake_run)

    target_wav = tmp_path / "audio" / "ingested.wav"
    result = ingest_url("https://example.com/watch?v=123", target_wav)

    assert result["ok"] is True
    assert result["output_wav"] == str(target_wav)
    assert result["sample_rate"] == 44100
    assert result["channels"] == 2
    assert result["duration_sec"] == pytest.approx(0.5, abs=0.01)
    assert target_wav.is_file()
    assert len(commands) == 2
    # Ensure temp directory was cleaned up
    assert [p.name for p in target_wav.parent.iterdir()] == ["ingested.wav"]


def test_ingest_handles_ffmpeg_failure(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.setattr("omakord_worker.ingest.shutil.which", lambda name: f"/usr/bin/{name}")

    def _fake_run(cmd: list[str], **kwargs: Any) -> subprocess.CompletedProcess[str]:
        prog = Path(cmd[0]).name
        if prog == "yt-dlp":
            out_idx = cmd.index("-o") + 1
            downloaded = Path(cmd[out_idx].replace("%(ext)s", "webm"))
            downloaded.write_bytes(b"fake-webm-audio")
            return subprocess.CompletedProcess(cmd, returncode=0, stdout="", stderr="")
        return subprocess.CompletedProcess(cmd, returncode=1, stdout="", stderr="Invalid data found")

    monkeypatch.setattr("omakord_worker.ingest.subprocess.run", _fake_run)

    with pytest.raises(IngestError) as exc_info:
        ingest_url("https://example.com/corrupt", tmp_path / "out.wav")
    assert exc_info.value.code == "INGEST_TRANSCODE_FAILED"
    assert not (tmp_path / "out.wav").exists()
