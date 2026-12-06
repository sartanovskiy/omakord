"""Transcription engine interfaces and built-in backends."""

from __future__ import annotations

from omakord_worker.engines.base import (
    AudioDecodeError,
    EngineInfo,
    EngineNotFoundError,
    EngineRegistry,
    ModelDownloadError,
    ModelNotInstalledError,
    TranscriptionEngine,
    TranscriptionResult,
    WorkerError,
)
from omakord_worker.engines.basic_pitch import BasicPitchOnnxEngine

__all__ = [
    "AudioDecodeError",
    "BasicPitchOnnxEngine",
    "EngineInfo",
    "EngineNotFoundError",
    "EngineRegistry",
    "ModelDownloadError",
    "ModelNotInstalledError",
    "TranscriptionEngine",
    "TranscriptionResult",
    "WorkerError",
]
