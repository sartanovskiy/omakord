"""MIDI note representation, BPM estimation, and deterministic SMF Type-0 output."""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path
from statistics import median
from typing import Any

import mido

from omakord_worker.storage import atomic_write_with


@dataclass(frozen=True, slots=True)
class NoteEvent:
    """A single transcribed MIDI note event in seconds."""

    pitch: int
    start: float
    end: float
    velocity: int

    def to_dict(self) -> dict[str, Any]:
        """Serialize note event into the worker JSON contract shape."""
        return {
            "pitch": int(self.pitch),
            "start": float(self.start),
            "end": float(self.end),
            "velocity": int(self.velocity),
        }


def estimate_bpm(notes: Sequence[NoteEvent], default_bpm: float = 120.0) -> float:
    """Estimate musical tempo (BPM) from note onset intervals."""
    if len(notes) < 2:
        return float(default_bpm)

    # Deduplicate near-simultaneous chord onsets (< 60 ms apart)
    sorted_starts = sorted(max(0.0, float(n.start)) for n in notes)
    onsets: list[float] = [sorted_starts[0]]
    for t in sorted_starts[1:]:
        if t - onsets[-1] >= 0.06:
            onsets.append(t)

    if len(onsets) < 2:
        return float(default_bpm)

    candidate_bpms: list[float] = []
    for prev, curr in zip(onsets, onsets[1:]):
        ioi = curr - prev
        if ioi < 0.08 or ioi > 2.5:
            continue
        bpm = 60.0 / ioi
        while bpm < 70.0:
            bpm *= 2.0
        while bpm > 175.0:
            bpm *= 0.5
        candidate_bpms.append(bpm)

    if not candidate_bpms:
        return float(default_bpm)

    return round(float(median(candidate_bpms)), 1)


def write_midi(
    notes: Sequence[NoteEvent],
    output_path: Path,
    bpm: float | None = None,
    ticks_per_beat: int = 480,
) -> Path:
    """Write ``notes`` deterministically and atomically as an SMF Type-0 ``.mid`` file."""
    effective_bpm = float(bpm) if bpm is not None and bpm > 0 else estimate_bpm(notes)
    tempo_us = mido.bpm2tempo(effective_bpm)

    mid = mido.MidiFile(type=0, ticks_per_beat=ticks_per_beat)
    track = mido.MidiTrack()
    mid.tracks.append(track)
    track.append(mido.MetaMessage("set_tempo", tempo=tempo_us, time=0))

    # Build absolute tick events: (tick, kind_order, pitch, velocity)
    # kind_order=0 for note_off so boundary re-articulations never cancel the next note_on.
    events: list[tuple[int, int, int, int]] = []
    for note in notes:
        pitch = max(0, min(127, int(note.pitch)))
        velocity = max(1, min(127, int(note.velocity)))
        start_sec = max(0.0, float(note.start))
        end_sec = max(start_sec, float(note.end))

        start_tick = int(round(mido.second2tick(start_sec, ticks_per_beat, tempo_us)))
        end_tick = int(round(mido.second2tick(end_sec, ticks_per_beat, tempo_us)))
        if end_tick <= start_tick:
            end_tick = start_tick + 1

        events.append((start_tick, 1, pitch, velocity))
        events.append((end_tick, 0, pitch, 0))

    events.sort()

    prev_tick = 0
    for tick, kind_order, pitch, velocity in events:
        delta = tick - prev_tick
        prev_tick = tick
        if kind_order == 1:
            track.append(mido.Message("note_on", note=pitch, velocity=velocity, time=delta))
        else:
            track.append(mido.Message("note_off", note=pitch, velocity=0, time=delta))

    track.append(mido.MetaMessage("end_of_track", time=0))

    def _save(tmp_path: Path) -> None:
        mid.save(filename=str(tmp_path))

    return atomic_write_with(output_path, _save)
