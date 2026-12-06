"""JSON-first CLI entrypoint for ``omakord-worker``."""

from __future__ import annotations

import argparse
import json
import shutil
import sys
from collections.abc import Sequence
from pathlib import Path
from typing import Any, NoReturn

from omakord_worker import storage
from omakord_worker.engines.base import EngineRegistry, WorkerError
from omakord_worker.ingest import ingest_url
from omakord_worker.midi_io import write_midi


class _CliArgumentError(WorkerError):
    """Raised when CLI argument parsing fails so JSON errors are still emitted."""

    def __init__(self, message: str) -> None:
        super().__init__(message, code="INVALID_ARGUMENTS")


class _JsonArgumentParser(argparse.ArgumentParser):
    """ArgumentParser that raises ``_CliArgumentError`` instead of printing plain text."""

    def error(self, message: str) -> NoReturn:
        raise _CliArgumentError(message)


def _emit_json(payload: dict[str, Any]) -> None:
    sys.stdout.write(json.dumps(payload) + "\n")
    sys.stdout.flush()


def _emit_error(code: str, message: str, exit_code: int = 1) -> int:
    _emit_json({"ok": False, "error": message, "code": code})
    sys.stderr.write(f"Error [{code}]: {message}\n")
    sys.stderr.flush()
    return exit_code


def _build_parser() -> _JsonArgumentParser:
    common_json = _JsonArgumentParser(add_help=False)
    common_json.add_argument(
        "--json",
        action="store_true",
        help="Emit machine-readable JSON on stdout (default behavior).",
    )

    parser = _JsonArgumentParser(
        prog="omakord-worker",
        description="Omakord AI audio-to-MIDI and URL ingestion worker",
        parents=[common_json],
    )
    subparsers = parser.add_subparsers(dest="command", required=True)

    subparsers.add_parser("status", parents=[common_json], help="Report worker and model readiness.")

    setup_p = subparsers.add_parser("setup", parents=[common_json], help="Install model weights.")
    setup_p.add_argument("--engine", default="basic-pitch", help="Engine ID (default: basic-pitch).")
    setup_p.add_argument("--url", default=None, help="Optional override download URL.")
    setup_p.add_argument("--force", action="store_true", help="Re-download even if installed.")

    tr_p = subparsers.add_parser("transcribe", parents=[common_json], help="Transcribe audio to MIDI.")
    tr_p.add_argument("--input", required=True, dest="input_path", help="Input audio file path.")
    tr_p.add_argument("--engine", default="basic-pitch", help="Engine ID (default: basic-pitch).")
    tr_p.add_argument("--output-mid", required=True, help="Destination MIDI file path.")
    tr_p.add_argument("--onset-threshold", type=float, default=None)
    tr_p.add_argument("--frame-threshold", type=float, default=None)
    tr_p.add_argument("--min-note-duration", type=float, default=None)

    ing_p = subparsers.add_parser("ingest-url", parents=[common_json], help="Fetch URL audio as WAV.")
    ing_p.add_argument("--url", required=True, help="Media URL to fetch via yt-dlp.")
    ing_p.add_argument("--output-wav", required=True, help="Destination normalized WAV path.")
    ing_p.add_argument("--sample-rate", type=int, default=44100)
    ing_p.add_argument("--channels", type=int, default=2)

    return parser


def _cmd_status(registry: EngineRegistry) -> dict[str, Any]:
    data_dir = storage.get_data_dir()
    engines = registry.list_engines(data_dir=data_dir)
    missing: list[str] = []

    for engine in engines:
        if not engine.installed:
            missing.append(engine.id)
    for binary in ("ffmpeg", "yt-dlp"):
        if shutil.which(binary) is None:
            missing.append(binary)

    default_installed = any(e.id == "basic-pitch" and e.installed for e in engines)
    ffmpeg_present = shutil.which("ffmpeg") is not None
    return {
        "ok": True,
        "ready": bool(default_installed and ffmpeg_present),
        "data_dir": str(data_dir),
        "engines": [e.to_dict() for e in engines],
        "missing": missing,
    }


def _cmd_setup(args: argparse.Namespace, registry: EngineRegistry) -> dict[str, Any]:
    engine = registry.get(args.engine)
    data_dir = storage.ensure_data_dirs()
    kwargs: dict[str, Any] = {}
    if getattr(args, "url", None):
        kwargs["url"] = args.url
    if getattr(args, "force", False):
        kwargs["force"] = True
    details = engine.setup(data_dir=data_dir, **kwargs)
    return {"ok": True, **details}


def _cmd_transcribe(args: argparse.Namespace, registry: EngineRegistry) -> dict[str, Any]:
    engine = registry.get(args.engine)
    data_dir = storage.get_data_dir()
    kwargs: dict[str, Any] = {}
    if args.onset_threshold is not None:
        kwargs["onset_threshold"] = args.onset_threshold
    if args.frame_threshold is not None:
        kwargs["frame_threshold"] = args.frame_threshold
    if args.min_note_duration is not None:
        kwargs["min_note_duration_sec"] = args.min_note_duration

    result = engine.transcribe(Path(args.input_path), data_dir=data_dir, **kwargs)
    output_mid = Path(args.output_mid)
    write_midi(result.notes, output_mid, bpm=result.bpm)

    return {
        "ok": True,
        "engine": result.engine,
        "duration_sec": result.duration_sec,
        "bpm": result.bpm,
        "midi_path": str(output_mid),
        "notes": [n.to_dict() for n in result.notes],
    }


def main(argv: Sequence[str] | None = None) -> int:
    """CLI entrypoint returning process exit code."""
    parser = _build_parser()
    try:
        args = parser.parse_args(list(argv) if argv is not None else None)
    except _CliArgumentError as exc:
        return _emit_error(exc.code, exc.message, exit_code=2)
    except SystemExit as exc:
        # Handle --help clean exit (code 0)
        return int(exc.code) if isinstance(exc.code, int) else 0

    registry = EngineRegistry.default()
    try:
        if args.command == "status":
            payload = _cmd_status(registry)
        elif args.command == "setup":
            payload = _cmd_setup(args, registry)
        elif args.command == "transcribe":
            payload = _cmd_transcribe(args, registry)
        elif args.command == "ingest-url":
            payload = ingest_url(
                args.url,
                Path(args.output_wav),
                sample_rate=args.sample_rate,
                channels=args.channels,
            )
        else:
            return _emit_error("INVALID_ARGUMENTS", f"Unknown command: {args.command}", exit_code=2)
    except WorkerError as exc:
        return _emit_error(exc.code, exc.message, exit_code=1)
    except Exception as exc:  # pragma: no cover - defensive fallback
        return _emit_error("INTERNAL_ERROR", str(exc), exit_code=1)

    _emit_json(payload)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
