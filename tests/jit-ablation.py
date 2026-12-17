"""Replay the same DLW fixture from throughput.ps1 with three JIT settings."""

import argparse
import re
import shutil
import statistics
import subprocess
from pathlib import Path

MODES = ("off", "sync", "async")
ROOT = Path(__file__).resolve().parents[1]


def state(raw: bytes) -> bytes:
    return re.sub(rb"elapsed_ms=\d+", b"", raw.strip())


def measure(out: Path, scene: str, expected: bytes, mode: str, trial: int, profile: bool) -> float:
    game = out / "dlw"
    args = [
        str(game / "dnh_woo2.exe"),
        "--headless",
        "--simd=avx2",
        "--keys",
        scene + ".keys",
        "--stage-frames",
        "2000",
        "--jit=" + mode,
    ]
    if profile:
        args.append("--profile")
    proc = subprocess.run(args, cwd=game, capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW, timeout=150)
    stem = out / f"{scene}-same-{mode}-{trial}-{profile}"
    stem.with_suffix(".out").write_bytes(proc.stdout)
    stem.with_suffix(".err").write_bytes(proc.stderr)
    proc.check_returncode()
    if state(proc.stdout) != expected:
        raise ValueError(f"Replay diverged at {stem}")
    if profile:
        info = re.search(rb"entries=(\d+) turns=(\d+) loaded=(\d+) compiled=(\d+)", proc.stderr)
        if not info or int(info[4]) or (int(info[1]) > 0) != (mode != "off"):
            raise ValueError(f"Unexpected JIT activity at {stem}")
        match = re.search(rb"vm_bytecode=([0-9.]+)", proc.stderr)
    else:
        match = re.search(rb"elapsed_ms=(\d+)", proc.stdout)
    if not match:
        raise ValueError(f"No timing at {stem}")
    return float(match[1])


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="build/throughput-... directory printed by throughput.ps1 -Native")
    out = parser.parse_args().output.resolve(strict=True)
    game = (out / "dlw").resolve(strict=True)
    if out.parent != (ROOT / "build").resolve() or not out.name.startswith("throughput-") or game.parent != out:
        parser.error("Expected an isolated throughput fixture")
    exe = game / "dnh_woo2.exe"
    if exe.resolve().parent != game:
        parser.error("Executable must be inside the fixture")
    shutil.copy2(ROOT / "build/bin/dnh_woo2.exe", exe)
    for scene in ("dlw-replay1", "dlw-stage4"):
        expected = state((out / f"{scene}-new-0-avx2.out").read_bytes())
        values: dict[tuple[str, bool], list[float]] = {}
        for trial in range(6):
            first = trial % len(MODES)
            for mode in MODES[first:] + MODES[:first]:
                for profile in ((False, True) if trial in (0, 1, 3, 5) else (False,)):
                    elapsed = measure(out, scene, expected, mode, trial, profile)
                    if trial:  # trial zero warms the cache
                        values.setdefault((mode, profile), []).append(elapsed)
            print(scene, trial, flush=True)
        for key, samples in values.items():
            print(scene, key, samples, "median", statistics.median(samples), flush=True)


if __name__ == "__main__":
    main()
