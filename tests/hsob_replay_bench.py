"""Benchmark the original HSoB Stage 5 replay in a fresh directory under build/."""

import argparse
import math
import shutil
import statistics
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REPLAY = "Main_replay01.dat"
ROUTE = "330 DOWN\n380 OK\n450 OK\n520 OK\n"
COLUMNS = ("stage", "shots", "work", "vm", "bindings", "objects", "collision", "render")


def prepare(folder: Path, exe: Path) -> Path:
    build = (ROOT / "build").resolve()
    if build not in folder.parents:
        raise ValueError("Use a fresh subdirectory of build/")
    source = ROOT / "playtest/hsob"
    scripts = Path("script/th_hsob")
    recording = scripts / "replay" / REPLAY
    if not (source / recording).is_file():
        raise FileNotFoundError(source / recording)
    folder.mkdir(parents=True, exist_ok=False)
    for name in ("config.dat", "th_dnh.def"):
        shutil.copyfile(source / name, folder / name)
    shutil.copytree(source / scripts, folder / scripts, ignore=shutil.ignore_patterns("data"))
    (folder / "route.keys").write_text(ROUTE, encoding="ascii", newline="\n")
    return shutil.copyfile(exe, folder / "dnc.exe")


def run(folder: Path, game: Path, windowed: bool) -> Path:
    output = folder / "samples.txt"
    args = [
        str(game),
        "--frame-samples",
        "--keys",
        "route.keys",
        "--simd=avx2",
        "--frames",
        "30000",
        "--stage-frames",
        "30000",
    ]
    if windowed:
        sys.dont_write_bytecode = True
        sys.path.insert(0, str(ROOT / "tools"))
        from private_window import run_private

        args.extend(["--backend=d3d12", "--gpu=high_performance", "--vsync=0", "--mute=1"])
        run_private(args, folder, output, timeout=900)
    else:
        with output.open("wb") as log:
            subprocess.run(
                [*args, "--headless"],
                cwd=folder,
                stdout=log,
                stderr=subprocess.STDOUT,
                timeout=900,
                check=True,
            )
    return output


def report(output: Path) -> None:
    frames: list[dict[str, float]] = []
    summary: dict[str, str] = {}
    with output.open(encoding="utf-8", errors="replace") as log:
        for line in log:
            if line.startswith("frame "):
                _, stage, *fields = line.split()
                values = dict(field.split("=", 1) for field in fields)
                frame = {key: float(values[key]) for key in COLUMNS[1:]}
                frame["stage"] = int(stage)
                frames.append(frame)
            elif line.startswith(("headless frames=", "window frames=")):
                summary = dict(field.split("=", 1) for field in line.split()[1:] if "=" in field)
    if (
        summary.get("replay") != "1"
        or summary.get("replay_file") != REPLAY
        or int(summary.get("stage_frames", "0")) <= 1000
        or not frames
    ):
        raise RuntimeError(f"Expected Stage 5 replay samples in {output}, got {summary}")

    # Keep repeated stage ticks during freezes. Each sample represents actual frame work.
    times = sorted(frame["work"] for frame in frames)
    count = len(times)
    print(
        f"replay=1 replay_file={REPLAY} stage={summary['stage']} "
        f"stage_frames={summary['stage_frames']} samples={count} state={summary['state']}"
    )
    print(
        f"work (ms) P50={statistics.median(times):.5f} "
        f"P95={times[math.ceil(count * 0.95) - 1]:.5f} "
        f"P99={times[math.ceil(count * 0.99) - 1]:.5f} Max={times[-1]:.5f} "
        f">16.667ms={sum(t > 16.667 for t in times)}"
    )
    print("Top 10 by work (ms)")
    print(" ".join(COLUMNS))
    for frame in sorted(frames, key=lambda f: f["work"], reverse=True)[:10]:
        print(f"{frame['stage']:.0f} {frame['shots']:.0f}", *(f"{frame[k]:.5f}" for k in COLUMNS[2:]))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="New directory under build/")
    parser.add_argument("exe", type=Path)
    parser.add_argument("--windowed", action="store_true", help="Use a private D3D12 desktop")
    args = parser.parse_args()
    folder = args.folder.resolve()
    game = prepare(folder, args.exe.resolve(strict=True))
    report(run(folder, game, args.windowed))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
