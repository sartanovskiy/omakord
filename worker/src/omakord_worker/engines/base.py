"""Abstract base classes, metadata, errors, and registry for transcription engines."""

from __future__ import annotations

from abc import ABC, abstractmethod
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from omakord_worker.midi_io import NoteEvent


class WorkerError(Exception):
    """Structured error carrying a machine-readable error code."""

    def __init__(self, message: str, code: str = "WORKER_ERROR") -> None:
        super().__init__(message)
        self.message = message
        self.code = code


class ModelNotInstalledError(WorkerError):
    """Raised when an engine's required model weights are not present locally."""

    def __init__(self, message: str, code: str = "MODEL_NOT_INSTALLED") -> None:
        super().__init__(message, code=code)


class ModelDownloadError(WorkerError):
    """Raised when downloading or installing model weights fails."""

    def __init__(self, message: str, code: str = "MODEL_DOWNLOAD_ERROR") -> None:
        super().__init__(message, code=code)


class AudioDecodeError(WorkerError):
    """Raised when input audio cannot be decoded or read."""

    def __init__(self, message: str, code: str = "AUDIO_DECODE_ERROR") -> None:
        super().__init__(message, code=code)


class EngineNotFoundError(WorkerError):
    """Raised when a requested engine ID is not registered."""

    def __init__(self, engine_id: str) -> None:
        super().__init__(
            f"Unknown transcription engine '{engine_id}'.",
            code="ENGINE_NOT_FOUND",
        )


@dataclass(frozen=True, slots=True)
class EngineInfo:
    """Public metadata describing a pluggable transcription engine."""

    id: str
    name: str
    installed: bool
    size_mb: float
    description: str

    def to_dict(self) -> dict[str, Any]:
        """Serialize engine metadata for JSON status output."""
        return {
            "id": self.id,
            "name": self.name,
            "installed": bool(self.installed),
            "size_mb": float(self.size_mb),
            "description": self.description,
        }


@dataclass(frozen=True, slots=True)
class TranscriptionResult:
    """Structured output returned by ``TranscriptionEngine.transcribe``."""

    engine: str
    duration_sec: float
    bpm: float
    notes: list[NoteEvent]


class TranscriptionEngine(ABC):
    """Abstract base class for pluggable audio-to-MIDI backends."""

    engine_id: str
    name: str
    size_mb: float
    description: str

    @abstractmethod
    def is_installed(self, data_dir: Path | None = None) -> bool:
        """Return ``True`` if this engine's local weights are installed."""

    def info(self, data_dir: Path | None = None) -> EngineInfo:
        """Build an ``EngineInfo`` snapshot for this engine."""
        return EngineInfo(
            id=self.engine_id,
            name=self.name,
            installed=self.is_installed(data_dir=data_dir),
            size_mb=self.size_mb,
            description=self.description,
        )

    @abstractmethod
    def setup(self, data_dir: Path | None = None, **kwargs: Any) -> dict[str, Any]:
        """Download or verify required model assets for this engine."""

    @abstractmethod
    def transcribe(
        self,
        audio_path: Path,
        data_dir: Path | None = None,
        **kwargs: Any,
    ) -> TranscriptionResult:
        """Transcribe ``audio_path`` into note events."""


class EngineRegistry:
    """Registry mapping engine IDs to ``TranscriptionEngine`` instances."""

    def __init__(self) -> None:
        self._engines: dict[str, TranscriptionEngine] = {}

    def register(self, engine: TranscriptionEngine) -> None:
        """Register an engine instance by its ``engine_id``."""
        self._engines[engine.engine_id] = engine

    def get(self, engine_id: str) -> TranscriptionEngine:
        """Return a registered engine or raise ``EngineNotFoundError``."""
        try:
            return self._engines[engine_id]
        except KeyError as exc:
            raise EngineNotFoundError(engine_id) from exc

    def list_engines(self, data_dir: Path | None = None) -> list[EngineInfo]:
        """Return ``EngineInfo`` metadata for all registered engines."""
        return [engine.info(data_dir=data_dir) for engine in self._engines.values()]

    @classmethod
    def default(cls) -> EngineRegistry:
        """Construct the default registry with built-in engines."""
        from omakord_worker.engines.basic_pitch import BasicPitchOnnxEngine

        registry = cls()
        registry.register(BasicPitchOnnxEngine())
        return registry
