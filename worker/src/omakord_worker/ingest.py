"""Audio URL ingestion via yt-dlp + ffmpeg normalization."""

from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import wave
from pathlib import Path
from typing import Any
from urllib.parse import urlparse

from omakord_worker.engines.base import WorkerError


class IngestError(WorkerError):
    """Raised when URL validation, download, or WAV normalization fails."""


def _validate_url(url: str) -> str:
    cleaned = url.strip()
    parsed = urlparse(cleaned)
    if parsed.scheme not in {"http", "https"} or not parsed.netloc:
        raise IngestError(
            f"Unsupported or invalid URL '{url}'. Expected http:// or https://.",
            code="INVALID_URL",
        )
    return cleaned


def _require_binary(name: str) -> str:
    resolved = shutil.which(name)
    if resolved is None:
        raise IngestError(
            f"Required tool '{name}' was not found in PATH.",
            code="MISSING_DEPENDENCY",
        )
    return resolved


def _read_wav_duration(wav_path: Path, fallback_sr: int) -> float:
    try:
        with wave.open(str(wav_path), "rb") as wf:
            sr = wf.getframerate() or fallback_sr
            return round(wf.getnframes() / float(sr), 4)
    except wave.Error:
        return 0.0


def ingest_url(
    url: str,
    output_wav: Path,
    *,
    sample_rate: int = 44100,
    channels: int = 2,
) -> dict[str, Any]:
    """Download audio from ``url`` using ``yt-dlp`` and normalize atomically to WAV."""
    valid_url = _validate_url(url)
    yt_dlp_bin = _require_binary("yt-dlp")
    ffmpeg_bin = _require_binary("ffmpeg")

    output_wav.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".omakord-ingest-", dir=output_wav.parent) as tmp_str:
        tmp_dir = Path(tmp_str)
        template = str(tmp_dir / "source.%(ext)s")

        dl_cmd = [
            yt_dlp_bin,
            "--no-playlist",
            "--no-warnings",
            "-f",
            "bestaudio/best",
            "-o",
            template,
            valid_url,
        ]
        dl_proc = subprocess.run(dl_cmd, capture_output=True, text=True, check=False)
        if dl_proc.returncode != 0:
            detail = dl_proc.stderr.strip() or dl_proc.stdout.strip() or "unknown yt-dlp error"
            raise IngestError(f"yt-dlp failed: {detail}", code="INGEST_DOWNLOAD_FAILED")

        candidates = sorted(p for p in tmp_dir.iterdir() if p.is_file() and p.name.startswith("source."))
        if not candidates or candidates[0].stat().st_size == 0:
            raise IngestError(
                "yt-dlp finished without producing an audio file.",
                code="INGEST_DOWNLOAD_FAILED",
            )
        source_file = candidates[0]

        tmp_wav = tmp_dir / "normalized.wav"
        ff_cmd = [
            ffmpeg_bin,
            "-y",
            "-v",
            "error",
            "-i",
            str(source_file),
            "-vn",
            "-acodec",
            "pcm_s16le",
            "-ar",
            str(sample_rate),
            "-ac",
            str(channels),
            str(tmp_wav),
        ]
        ff_proc = subprocess.run(ff_cmd, capture_output=True, text=True, check=False)
        if ff_proc.returncode != 0 or not tmp_wav.is_file() or tmp_wav.stat().st_size == 0:
            detail = ff_proc.stderr.strip() or "ffmpeg failed to produce WAV output"
            raise IngestError(f"ffmpeg normalization failed: {detail}", code="INGEST_TRANSCODE_FAILED")

        duration_sec = _read_wav_duration(tmp_wav, sample_rate)
        os.replace(tmp_wav, output_wav)

    return {
        "ok": True,
        "url": valid_url,
        "output_wav": str(output_wav),
        "sample_rate": sample_rate,
        "channels": channels,
        "duration_sec": duration_sec,
    }
