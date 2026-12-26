#!/usr/bin/env python3
"""Resolve optional third-party ZX Spectrum corpus assets for VM tests."""

from __future__ import annotations

import os
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


class MissingCorpus(RuntimeError):
    """Raised when a test needs an optional external asset."""


def corpus_root() -> Path:
    value = os.environ.get("ZXFUSION_CORPUS_DIR", "").strip()
    if not value:
        return ROOT / "external"
    path = Path(value)
    return path if path.is_absolute() else ROOT / path


def vdisk(name: str) -> Path:
    return corpus_root() / "vdisk" / name


def golden(name: str) -> Path:
    return corpus_root() / "golden" / name


def golden_dir() -> Path:
    return corpus_root() / "golden"


def plus3(name: str) -> Path:
    return corpus_root() / "plus3" / name


def require(path, label=None) -> Path:
    path = Path(path)
    if not path.is_file():
        raise MissingCorpus(f"{label or path.name} is missing: {path}")
    return path


def run_main(main):
    """Run a test entry point, turning a missing corpus into a clean SKIP."""
    try:
        return main()
    except MissingCorpus as exc:
        print(f"SKIP: {exc}", flush=True)
        return 0
