"""Choose archived regression data by input bytes before running the executable."""
from __future__ import annotations

import argparse
import hashlib
from pathlib import Path


def fingerprint(root: Path, names: list[str]) -> str:
    digest = hashlib.sha256()
    for name in names:
        digest.update(name.encode("utf-8") + b"\0")
        with (root / name).open("rb") as stream:
            digest.update(hashlib.file_digest(stream, "sha256").digest())
    return digest.hexdigest()


def dlw_fixture(root: Path) -> str:
    scripts = sorted(p.relative_to(root).as_posix() for p in (root / "script").rglob("*.txt"))
    return fingerprint(root, ["DLW.dat", "replay/DLW_replay1.dat", *scripts])


def hsob_fixture(root: Path) -> str:
    # The clean harness excludes persistent state and replays.
    paths = (p.relative_to(root) for p in (root / "script").rglob("*") if p.is_file())
    inputs = sorted(p.as_posix() for p in paths
                    if not {"data", "replay"}.intersection(part.lower() for part in p.parts)
                    and p.suffix.lower() not in {".exe", ".dll", ".log", ".bat", ".cmd"})
    return fingerprint(root, ["th_dnh.def", *inputs])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scene", choices=["dlw", "hsob"])
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    print((dlw_fixture if args.scene == "dlw" else hsob_fixture)(args.root))
