"""XDG data directory resolution and atomic file write utilities."""

from __future__ import annotations

import os
import tempfile
from collections.abc import Callable
from pathlib import Path


def get_data_dir() -> Path:
    """Resolve the Omakord data directory from env overrides or XDG defaults."""
    override = os.environ.get("OMAKORD_DATA_DIR", "").strip()
    if override:
        return Path(override).expanduser()

    xdg_data_home = os.environ.get("XDG_DATA_HOME", "").strip()
    if xdg_data_home:
        return Path(xdg_data_home).expanduser() / "omakord"

    return Path.home() / ".local" / "share" / "omakord"


def get_models_dir(data_dir: Path | None = None) -> Path:
    """Return the models root directory inside the Omakord data directory."""
    base = data_dir if data_dir is not None else get_data_dir()
    return base / "models"


def get_engine_model_dir(engine_id: str, data_dir: Path | None = None) -> Path:
    """Return the model directory for a specific transcription engine."""
    return get_models_dir(data_dir) / engine_id


def ensure_data_dirs(data_dir: Path | None = None) -> Path:
    """Create the Omakord data and models directories if missing."""
    base = data_dir if data_dir is not None else get_data_dir()
    (base / "models").mkdir(parents=True, exist_ok=True)
    return base


def atomic_write_with(dest: Path, writer: Callable[[Path], None]) -> Path:
    """Write a file via a same-directory temp file and atomic ``os.replace``."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    fd, raw_tmp = tempfile.mkstemp(
        prefix=f".{dest.name}.",
        suffix=".tmp",
        dir=dest.parent,
    )
    os.close(fd)
    tmp_path = Path(raw_tmp)
    try:
        writer(tmp_path)
        os.replace(tmp_path, dest)
    except BaseException:
        tmp_path.unlink(missing_ok=True)
        raise
    return dest


def atomic_write_bytes(dest: Path, data: bytes) -> Path:
    """Atomically write ``data`` bytes to ``dest``."""

    def _write(tmp_path: Path) -> None:
        with tmp_path.open("wb") as fp:
            fp.write(data)
            fp.flush()
            os.fsync(fp.fileno())

    return atomic_write_with(dest, _write)


def atomic_write_text(dest: Path, text: str, encoding: str = "utf-8") -> Path:
    """Atomically write UTF-8 text to ``dest``."""
    return atomic_write_bytes(dest, text.encode(encoding))
