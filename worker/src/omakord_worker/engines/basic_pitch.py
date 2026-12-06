"""Basic Pitch ONNX transcription engine (CPU inference via onnxruntime)."""

from __future__ import annotations

import os
import shutil
import subprocess
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

import numpy as np
import onnxruntime as ort
from scipy.signal import argrelmax

from omakord_worker.engines.base import (
    AudioDecodeError,
    ModelDownloadError,
    ModelNotInstalledError,
    TranscriptionEngine,
    TranscriptionResult,
)
from omakord_worker.midi_io import NoteEvent, estimate_bpm
from omakord_worker.storage import atomic_write_with, get_engine_model_dir

AUDIO_SAMPLE_RATE = 22050
FFT_HOP = 256
AUDIO_WINDOW_LENGTH = 2
ANNOTATIONS_FPS = AUDIO_SAMPLE_RATE // FFT_HOP
ANNOT_N_FRAMES = ANNOTATIONS_FPS * AUDIO_WINDOW_LENGTH
AUDIO_N_SAMPLES = AUDIO_SAMPLE_RATE * AUDIO_WINDOW_LENGTH - FFT_HOP
DEFAULT_OVERLAPPING_FRAMES = 30
MIDI_OFFSET = 21
N_PIANO_KEYS = 88
MAX_FREQ_IDX = N_PIANO_KEYS - 1
MAGIC_ALIGNMENT_OFFSET = 0.0018

DEFAULT_ONSET_THRESHOLD = 0.5
DEFAULT_FRAME_THRESHOLD = 0.3
DEFAULT_MIN_NOTE_DURATION_SEC = 0.1277
DEFAULT_ENERGY_TOLERANCE = 11

MODEL_FILENAME = "nmp.onnx"
DEFAULT_MODEL_URL = (
    "https://raw.githubusercontent.com/spotify/basic-pitch/main/"
    "basic_pitch/saved_models/icassp_2022/nmp.onnx"
)


def _decode_audio_ffmpeg(audio_path: Path) -> tuple[np.ndarray, float]:
    """Decode an audio file into 22050 Hz mono float32 PCM samples via ``ffmpeg``."""
    if not audio_path.is_file():
        raise AudioDecodeError(f"Audio file not found: {audio_path}")

    ffmpeg_bin = shutil.which("ffmpeg")
    if ffmpeg_bin is None:
        raise AudioDecodeError(
            "ffmpeg not found in PATH. Install ffmpeg to decode audio files.",
            code="MISSING_DEPENDENCY",
        )

    cmd = [
        ffmpeg_bin,
        "-v",
        "error",
        "-i",
        str(audio_path),
        "-f",
        "f32le",
        "-acodec",
        "pcm_f32le",
        "-ac",
        "1",
        "-ar",
        str(AUDIO_SAMPLE_RATE),
        "pipe:1",
    ]
    proc = subprocess.run(cmd, capture_output=True, check=False)
    if proc.returncode != 0:
        err = proc.stderr.decode("utf-8", errors="replace").strip()
        raise AudioDecodeError(f"ffmpeg failed to decode '{audio_path}': {err or 'unknown error'}")

    samples = np.frombuffer(proc.stdout, dtype=np.float32).copy()
    if samples.size == 0:
        raise AudioDecodeError(f"Decoded audio is empty: {audio_path}")

    duration_sec = float(samples.shape[0]) / float(AUDIO_SAMPLE_RATE)
    return samples, duration_sec


def _window_audio(samples: np.ndarray) -> tuple[list[np.ndarray], int, int, int]:
    """Pad and slice mono audio into overlapping ``AUDIO_N_SAMPLES`` windows."""
    n_overlapping_frames = DEFAULT_OVERLAPPING_FRAMES
    overlap_len = n_overlapping_frames * FFT_HOP
    hop_size = AUDIO_N_SAMPLES - overlap_len
    original_length = int(samples.shape[0])

    padded = np.concatenate(
        [np.zeros((overlap_len // 2,), dtype=np.float32), samples.astype(np.float32, copy=False)]
    )
    windows: list[np.ndarray] = []
    for start in range(0, padded.shape[0], hop_size):
        chunk = padded[start : start + AUDIO_N_SAMPLES]
        if chunk.shape[0] < AUDIO_N_SAMPLES:
            chunk = np.pad(chunk, (0, AUDIO_N_SAMPLES - chunk.shape[0]))
        windows.append(chunk.reshape(1, AUDIO_N_SAMPLES, 1))
    return windows, original_length, n_overlapping_frames, hop_size


def _unwrap_output(
    batched: np.ndarray,
    audio_original_length: int,
    n_overlapping_frames: int,
    hop_size: int,
) -> np.ndarray:
    """Stitch windowed ONNX frame predictions back into a single ``(n_frames, n_bins)`` matrix."""
    n_olap = n_overlapping_frames // 2
    if n_olap > 0 and batched.shape[1] > 2 * n_olap:
        batched = batched[:, n_olap:-n_olap, :]
    unwrapped = batched.reshape(-1, batched.shape[-1])
    n_expected_windows = audio_original_length / float(hop_size)
    n_frames_per_window = (AUDIO_WINDOW_LENGTH * ANNOTATIONS_FPS) - n_overlapping_frames
    max_frames = max(0, int(n_expected_windows * n_frames_per_window))
    return unwrapped[:max_frames, :]


def _infer_onsets_from_frames(onsets: np.ndarray, frames: np.ndarray, n_diff: int = 2) -> np.ndarray:
    """Boost onset predictions using positive amplitude jumps across ``n_diff`` frames."""
    diffs = []
    for n in range(1, n_diff + 1):
        padded = np.concatenate([np.zeros((n, frames.shape[1]), dtype=frames.dtype), frames], axis=0)
        diffs.append(padded[n:, :] - padded[:-n, :])
    frame_diff = np.min(diffs, axis=0)
    frame_diff[frame_diff < 0] = 0
    frame_diff[:n_diff, :] = 0

    max_diff = float(np.max(frame_diff))
    max_onset = float(np.max(onsets))
    if max_diff > 0.0 and max_onset > 0.0:
        frame_diff = max_onset * frame_diff / max_diff
        return np.maximum(onsets, frame_diff)
    return onsets


def _clear_pitch_neighborhood(energy: np.ndarray, start: int, end: int, freq_idx: int) -> None:
    """Suppress energy on a detected note and adjacent semitone bleed bins."""
    lo = max(0, freq_idx - 1)
    hi = min(MAX_FREQ_IDX, freq_idx + 1) + 1
    energy[start:end, lo:hi] = 0.0


def _frames_to_times(n_frames: int) -> np.ndarray:
    """Convert Basic Pitch frame indices into seconds aligned to the original audio."""
    original_times = np.arange(n_frames, dtype=np.float64) * (FFT_HOP / float(AUDIO_SAMPLE_RATE))
    window_numbers = np.floor(np.arange(n_frames, dtype=np.float64) / float(ANNOT_N_FRAMES))
    window_offset = (FFT_HOP / float(AUDIO_SAMPLE_RATE)) * (
        ANNOT_N_FRAMES - (AUDIO_N_SAMPLES / float(FFT_HOP))
    ) + MAGIC_ALIGNMENT_OFFSET
    return original_times - (window_offset * window_numbers)


def _postprocess_outputs(
    frames: np.ndarray,
    onsets: np.ndarray,
    duration_sec: float,
    onset_threshold: float,
    frame_threshold: float,
    min_note_duration_sec: float,
    melodia_trick: bool = True,
    energy_tol: int = DEFAULT_ENERGY_TOLERANCE,
) -> list[NoteEvent]:
    """Decode frame/onset posteriorgrams into sorted ``NoteEvent`` objects."""
    n_frames = frames.shape[0]
    if n_frames < 2:
        return []

    min_note_len = max(1, int(round(min_note_duration_sec * ANNOTATIONS_FPS)))
    combined_onsets = _infer_onsets_from_frames(onsets.copy(), frames)

    peak_thresh_mat = np.zeros_like(combined_onsets)
    peaks = argrelmax(combined_onsets, axis=0)
    peak_thresh_mat[peaks] = combined_onsets[peaks]

    onset_time_idx, onset_freq_idx = np.where(peak_thresh_mat >= onset_threshold)
    remaining_energy = frames.copy()
    raw_notes: list[tuple[int, int, int, float]] = []

    for note_start_idx, freq_idx in zip(onset_time_idx[::-1], onset_freq_idx[::-1]):
        if note_start_idx >= n_frames - 1:
            continue
        i = int(note_start_idx) + 1
        below = 0
        while i < n_frames - 1 and below < energy_tol:
            if remaining_energy[i, freq_idx] < frame_threshold:
                below += 1
            else:
                below = 0
            i += 1
        note_end_idx = i - below
        if note_end_idx - note_start_idx <= min_note_len:
            continue

        _clear_pitch_neighborhood(remaining_energy, int(note_start_idx), note_end_idx, int(freq_idx))
        amplitude = float(np.mean(frames[note_start_idx:note_end_idx, freq_idx]))
        raw_notes.append((int(note_start_idx), note_end_idx, int(freq_idx) + MIDI_OFFSET, amplitude))

    if melodia_trick:
        while float(np.max(remaining_energy)) > frame_threshold:
            i_mid, freq_idx = np.unravel_index(int(np.argmax(remaining_energy)), remaining_energy.shape)
            remaining_energy[i_mid, freq_idx] = 0.0

            # Forward scan
            i = int(i_mid) + 1
            below = 0
            while i < n_frames - 1 and below < energy_tol:
                if remaining_energy[i, freq_idx] < frame_threshold:
                    below += 1
                else:
                    below = 0
                _clear_pitch_neighborhood(remaining_energy, i, i + 1, int(freq_idx))
                i += 1
            i_end = max(int(i_mid) + 1, i - 1 - below)

            # Backward scan
            i = int(i_mid) - 1
            below = 0
            while i > 0 and below < energy_tol:
                if remaining_energy[i, freq_idx] < frame_threshold:
                    below += 1
                else:
                    below = 0
                _clear_pitch_neighborhood(remaining_energy, i, i + 1, int(freq_idx))
                i -= 1
            i_start = max(0, i + 1 + below)

            if i_end - i_start <= min_note_len:
                continue
            amplitude = float(np.mean(frames[i_start:i_end, freq_idx]))
            raw_notes.append((i_start, i_end, int(freq_idx) + MIDI_OFFSET, amplitude))

    times_s = _frames_to_times(n_frames)
    events: list[NoteEvent] = []
    for start_idx, end_idx, pitch, amplitude in raw_notes:
        start_s = max(0.0, float(times_s[min(start_idx, n_frames - 1)]))
        end_s = float(times_s[min(end_idx, n_frames - 1)])
        if duration_sec > 0.0:
            end_s = min(duration_sec, end_s)
        if end_s - start_s < min_note_duration_sec * 0.5 or end_s <= start_s:
            continue
        velocity = max(1, min(127, int(round(amplitude * 127.0))))
        events.append(
            NoteEvent(
                pitch=pitch,
                start=round(start_s, 4),
                end=round(end_s, 4),
                velocity=velocity,
            )
        )

    events.sort(key=lambda n: (n.start, n.pitch, n.end))
    return events


def _resolve_onnx_outputs(
    session: ort.InferenceSession,
    input_feed: dict[str, np.ndarray],
) -> tuple[np.ndarray, np.ndarray]:
    """Run ONNX session and return ``(note, onset)`` tensors regardless of port naming."""
    output_ports = [port.name for port in session.get_outputs()]
    if "StatefulPartitionedCall:1" in output_ports and "StatefulPartitionedCall:2" in output_ports:
        note_arr, onset_arr = session.run(
            ["StatefulPartitionedCall:1", "StatefulPartitionedCall:2"],
            input_feed,
        )
        return np.asarray(note_arr), np.asarray(onset_arr)

    if "note" in output_ports and "onset" in output_ports:
        note_arr, onset_arr = session.run(["note", "onset"], input_feed)
        return np.asarray(note_arr), np.asarray(onset_arr)

    outputs = session.run(output_ports, input_feed)
    if len(outputs) >= 3:
        # Official Basic Pitch ONNX export order: contour (0), note (1), onset (2)
        return np.asarray(outputs[1]), np.asarray(outputs[2])
    if len(outputs) == 2:
        return np.asarray(outputs[0]), np.asarray(outputs[1])
    raise AudioDecodeError("Unexpected ONNX model output count for Basic Pitch.")


class BasicPitchOnnxEngine(TranscriptionEngine):
    """CPU/ONNX transcription backend using Spotify Basic Pitch ``nmp.onnx``."""

    engine_id = "basic-pitch"
    name = "Basic Pitch (ONNX)"
    size_mb = 20.0
    description = "Lightweight polyphonic audio-to-MIDI ONNX model (CPU)"

    def model_path(self, data_dir: Path | None = None) -> Path:
        """Return the expected local path to ``nmp.onnx``."""
        return get_engine_model_dir(self.engine_id, data_dir=data_dir) / MODEL_FILENAME

    def is_installed(self, data_dir: Path | None = None) -> bool:
        """Return ``True`` when a non-empty ``nmp.onnx`` file exists locally."""
        path = self.model_path(data_dir=data_dir)
        return path.is_file() and path.stat().st_size > 0

    def setup(
        self,
        data_dir: Path | None = None,
        *,
        url: str | None = None,
        force: bool = False,
        timeout: int = 60,
    ) -> dict[str, Any]:
        """Download the Basic Pitch ONNX model atomically into the models directory."""
        dest = self.model_path(data_dir=data_dir)
        if self.is_installed(data_dir=data_dir) and not force:
            return {
                "engine": self.engine_id,
                "model_path": str(dest),
                "already_installed": True,
                "size_bytes": dest.stat().st_size,
            }

        source_url = url or os.environ.get("OMAKORD_BASIC_PITCH_URL", "").strip() or DEFAULT_MODEL_URL
        req = urllib.request.Request(source_url, headers={"User-Agent": "omakord-worker/0.1"})

        def _download(tmp_path: Path) -> None:
            try:
                with urllib.request.urlopen(req, timeout=timeout) as resp:
                    total = 0
                    with tmp_path.open("wb") as fp:
                        while True:
                            chunk = resp.read(65536)
                            if not chunk:
                                break
                            fp.write(chunk)
                            total += len(chunk)
                        fp.flush()
                        os.fsync(fp.fileno())
            except (urllib.error.URLError, TimeoutError, OSError) as exc:
                raise ModelDownloadError(
                    f"Failed to download Basic Pitch ONNX model from {source_url}: {exc}"
                ) from exc

            if total == 0:
                raise ModelDownloadError("Downloaded Basic Pitch ONNX model file is empty.")

        atomic_write_with(dest, _download)
        return {
            "engine": self.engine_id,
            "model_path": str(dest),
            "already_installed": False,
            "size_bytes": dest.stat().st_size,
        }

    def transcribe(
        self,
        audio_path: Path,
        data_dir: Path | None = None,
        *,
        onset_threshold: float = DEFAULT_ONSET_THRESHOLD,
        frame_threshold: float = DEFAULT_FRAME_THRESHOLD,
        min_note_duration_sec: float = DEFAULT_MIN_NOTE_DURATION_SEC,
    ) -> TranscriptionResult:
        """Transcribe ``audio_path`` using ``nmp.onnx`` on ``CPUExecutionProvider``."""
        weights = self.model_path(data_dir=data_dir)
        if not weights.is_file() or weights.stat().st_size == 0:
            raise ModelNotInstalledError(
                f"Basic Pitch ONNX model is missing at {weights}. "
                "Run 'omakord setup' (or 'omakord-worker setup --engine basic-pitch') first."
            )

        samples, duration_sec = _decode_audio_ffmpeg(audio_path)
        windows, original_length, n_overlapping_frames, hop_size = _window_audio(samples)

        session = ort.InferenceSession(str(weights), providers=["CPUExecutionProvider"])
        input_name = session.get_inputs()[0].name

        note_chunks: list[np.ndarray] = []
        onset_chunks: list[np.ndarray] = []
        for window in windows:
            note_out, onset_out = _resolve_onnx_outputs(session, {input_name: window})
            note_chunks.append(note_out)
            onset_chunks.append(onset_out)

        unwrapped_notes = _unwrap_output(
            np.concatenate(note_chunks, axis=0),
            original_length,
            n_overlapping_frames,
            hop_size,
        )
        unwrapped_onsets = _unwrap_output(
            np.concatenate(onset_chunks, axis=0),
            original_length,
            n_overlapping_frames,
            hop_size,
        )

        notes = _postprocess_outputs(
            unwrapped_notes,
            unwrapped_onsets,
            duration_sec=duration_sec,
            onset_threshold=onset_threshold,
            frame_threshold=frame_threshold,
            min_note_duration_sec=min_note_duration_sec,
        )
        bpm = estimate_bpm(notes)
        return TranscriptionResult(
            engine=self.engine_id,
            duration_sec=round(duration_sec, 4),
            bpm=bpm,
            notes=notes,
        )
