"""Stage writable game state separately from immutable playtest resources."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]
LIBRARY = ROOT / "playtest"
ASSETS = {".bmp", ".png", ".jpg", ".jpeg", ".mp3", ".ogg", ".wav", ".ttf", ".otf", ".mqo"}
FOLDERS = ("script", "resource", "languages", "chara_image", "info", "data")


def discover() -> dict[str, Path]:
    games = {}
    for definition in sorted(LIBRARY.rglob("th_dnh.def")):
        if not definition.is_file():
            continue
        name = definition.relative_to(LIBRARY).parts[0]
        if name in games or not definition.resolve().is_relative_to(LIBRARY.resolve()):
            raise ValueError(f"Ambiguous or external playtest definition at {definition}")
        games[name] = definition.parent
    if not games:
        raise FileNotFoundError(f"No th_dnh.def under {LIBRARY}")
    return games


def stage_file(source: Path, target: Path) -> None:
    if source.is_symlink() or getattr(source, "is_junction", lambda: False)():
        raise ValueError(f"Unexpected link at {source}")
    suffix = source.suffix.lower()
    if suffix in ASSETS or (suffix == ".dat" and source.stat().st_size >= 1024 * 1024):
        if suffix == ".dat" and any(part.lower() in {"data", "replay"} for part in source.parts):
            raise ValueError(f"Large writable game state requires separate storage at {source}")
        os.link(source, target)
    else:
        # Includes scripts, configuration, replays and saves. Never write through a hard link.
        with source.open("rb") as incoming, target.open("xb") as outgoing:
            shutil.copyfileobj(incoming, outgoing)


def stage_tree(source: Path, target: Path, excluded: set[str]) -> None:
    if source.is_symlink() or getattr(source, "is_junction", lambda: False)():
        raise ValueError(f"Unexpected link at {source}")
    target.mkdir(parents=True)
    for item in source.iterdir():
        if item.is_dir():
            if item.name.lower() not in excluded:
                stage_tree(item, target / item.name, excluded)
        elif item.suffix.lower() not in {".exe", ".dll", ".log", ".bat", ".cmd"}:
            stage_file(item, target / item.name)


def prepare(source: Path, target: Path, *, clean: bool = False, replay: bool = False,
            settings: bool = False) -> None:
    target = target.resolve(strict=True)
    if (ROOT / "build").resolve() not in target.parents:
        raise ValueError(f"Expected a private directory under build, got {target}")
    source = source.resolve(strict=True)
    stage_file(source / "th_dnh.def", target / "th_dnh.def")
    for name in ("config.dat", "DLW.dat", "game.dat", "dnc_config.dat"):
        if name == "dnc_config.dat" and not settings:
            continue
        if (source / name).is_file():
            stage_file(source / name, target / name)
    for item in source.iterdir():
        if item.is_file() and item.suffix.lower() == ".exe" and not item.name.lower().startswith("dnc"):
            if item.is_symlink() or getattr(item, "is_junction", lambda: False)():
                raise ValueError(f"Unexpected link at {item}")
            os.link(item, target / item.name)
    launcher = source.parent / "launcher.ini"
    if launcher.is_file():
        stage_file(launcher, target.parent / launcher.name)
    exclude = {"data"} if clean else set()
    if not replay:
        exclude.add("replay")
    for name in FOLDERS:
        if name not in exclude and (source / name).is_dir():
            stage_tree(source / name, target / name, exclude)
    if replay and (source / "replay").is_dir():
        stage_tree(source / "replay", target / "replay", set())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("--clean", action="store_true")
    parser.add_argument("--replay", action="store_true")
    options = parser.parse_args()
    prepare(options.source, options.target, clean=options.clean, replay=options.replay)
