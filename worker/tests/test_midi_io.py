from __future__ import annotations

from pathlib import Path

import mido
import pytest

from omakord_worker.midi_io import NoteEvent, estimate_bpm, write_midi


def test_note_event_to_dict() -> None:
    note = NoteEvent(pitch=60, start=0.25, end=0.75, velocity=96)
    assert note.to_dict() == {
        "pitch": 60,
        "start": 0.25,
        "end": 0.75,
        "velocity": 96,
    }


def test_estimate_bpm_defaults_when_insufficient_notes() -> None:
    assert estimate_bpm([]) == 120.0
    assert estimate_bpm([NoteEvent(pitch=60, start=0.0, end=0.5, velocity=90)]) == 120.0


def test_estimate_bpm_detects_steady_pulse() -> None:
    # Quarter notes every 0.6s => 100 BPM
    notes = [
        NoteEvent(pitch=60 + i, start=i * 0.6, end=i * 0.6 + 0.3, velocity=100)
        for i in range(6)
    ]
    bpm = estimate_bpm(notes)
    assert bpm == pytest.approx(100.0, abs=0.5)


def test_write_midi_creates_valid_type0_and_is_deterministic(tmp_path: Path) -> None:
    notes_a = [
        NoteEvent(pitch=64, start=0.5, end=1.0, velocity=88),
        NoteEvent(pitch=60, start=0.0, end=0.5, velocity=100),
    ]
    notes_b = list(reversed(notes_a))

    mid_a = tmp_path / "a.mid"
    mid_b = tmp_path / "b.mid"

    write_midi(notes_a, mid_a, bpm=120.0)
    write_midi(notes_b, mid_b, bpm=120.0)

    assert mid_a.is_file()
    assert mid_a.read_bytes() == mid_b.read_bytes()

    parsed = mido.MidiFile(mid_a)
    assert parsed.type == 0
    assert len(parsed.tracks) == 1

    note_ons = [msg for msg in parsed.tracks[0] if msg.type == "note_on" and msg.velocity > 0]
    note_offs = [
        msg
        for msg in parsed.tracks[0]
        if msg.type == "note_off" or (msg.type == "note_on" and msg.velocity == 0)
    ]
    assert [m.note for m in note_ons] == [60, 64]
    assert len(note_offs) == 2
    # Ensure no leftover temp files in directory
    assert sorted(p.name for p in tmp_path.iterdir()) == ["a.mid", "b.mid"]


def test_write_midi_orders_note_off_before_note_on_at_same_tick(tmp_path: Path) -> None:
    notes = [
        NoteEvent(pitch=60, start=0.0, end=0.5, velocity=90),
        NoteEvent(pitch=60, start=0.5, end=1.0, velocity=100),
    ]
    out = tmp_path / "rearticulated.mid"
    write_midi(notes, out, bpm=120.0)

    parsed = mido.MidiFile(out)
    pitch_60_msgs = [
        msg
        for msg in parsed.tracks[0]
        if msg.type in ("note_on", "note_off") and msg.note == 60
    ]
    # Expected sequence: on (0.0), off (0.5), on (0.5), off (1.0)
    assert [
        (m.type, m.velocity) for m in pitch_60_msgs
    ] == [
        ("note_on", 90),
        ("note_off", 0),
        ("note_on", 100),
        ("note_off", 0),
    ]
