"""Run the loading measurements on a private Windows desktop with muted output."""
import argparse
import math
import os
from pathlib import Path
import re
import statistics
import tempfile
import time

from private_window import run_private

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
BIN = BUILD / "bin"


def stage(folder):
    source = ROOT / "playtest/hsob"
    for path in [source / "th_dnh.def", *(source / "script").rglob("*")]:
        relative = path.relative_to(source)
        if not path.is_file() or {"replay", "data"} & {p.lower() for p in relative.parts}:
            continue
        if path.is_symlink() or not path.resolve().is_relative_to(source.resolve()):
            raise ValueError(path)
        dest = folder / relative
        dest.parent.mkdir(exist_ok=True, parents=True)
        os.link(path, dest)
    os.link(BIN / "dnc.exe", folder / "dnc.exe")
    # The first four confirmations enter the loading scene. The rest are in-stage input.
    keys = (ROOT / "tool/hsob-start.keys").read_text().splitlines()
    (folder / "route.keys").write_text("\n".join(keys[:4]) + "\n")


def run(folder, log, args, mute=False):
    try:
        run_private(args, folder, log, 35)
    except (RuntimeError, TimeoutError):
        print(log.read_text(errors="replace")[-1200:], flush=True)
        raise
    output = log.read_text(errors="replace")
    if mute and "xaudio2 master=muted verified" not in output:
        raise RuntimeError(f"Muted device unavailable, see {log}")
    return output


def metrics(output):
    rows = [(int(x), float(y), float(z), flag == "true") for x, y, z, flag in
            re.findall(r"loading (\d+) interval=(\S+) work=(\S+) stage=(true|false)", output)]
    last = next(x for x, _, _, active in rows if active)
    start = int(re.search(r"loading (\d+)", output.split("stage_start_ms=", 1)[1])[1])
    intervals = sorted(y for x, y, _, _ in rows if start - 45 < x <= last)
    values = {k: float(v) for k, v in re.findall(
        r"(stage_start_ms|stage_commit_ms|wait_ms|sidecar_hits|pso_hits|pso_bytes|preload hits)=([\d.]+(?:[eE][+-]?\d+)?)", output)}
    return dict(values, work=next(z for x, _, z, _ in rows if x == start),
                commit_work=next(z for x, _, z, _ in rows if x == last),
                frames=len(intervals), p99=intervals[math.ceil(.99 * len(intervals)) - 1],
                maximum=max(intervals), over=sum(t > 16.67 for t in intervals))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cases", nargs="*", metavar="CASE", help="script, audio, shader, scene or smoke")
    parser.add_argument("--rounds", type=int, default=3)
    options = parser.parse_args()
    cases = options.cases or ["script", "audio", "shader", "scene"]
    if set(cases) - {"script", "audio", "shader", "scene", "smoke"} or options.rounds < 1:
        parser.error("Unknown case or invalid round count")
    os.environ["DNC_NO_UPDATE"] = "1"
    start = time.perf_counter()
    logs = Path(tempfile.mkdtemp(dir=BUILD, prefix="loading-log-"))
    print(logs, flush=True)
    with tempfile.TemporaryDirectory(dir=BUILD) as temp:
        folder = Path(temp)
        os.environ["TEMP"] = os.environ["TMP"] = str(folder)
        for name in cases:
            if name in ("scene", "smoke"):
                continue
            result = run(folder, logs / f"{name}.txt", [str(BIN / f"dnc_{name}_test.exe"), "--loading-bench"],
                         mute=name == "audio")
            print(result[-1200:], flush=True)
        samples = {"cold": [], "warm": []}
        if "scene" in cases or "smoke" in cases:
            # Reuse the absolute paths within each cold/warm pair for path-sensitive caches.
            for index in range(options.rounds if "scene" in cases else 1):
                with tempfile.TemporaryDirectory(dir=folder) as temp_game:
                    game = Path(temp_game)
                    stage(game)
                    base = [str(game / "dnc.exe"), "--mute=1", "--live-stage", "--stage-frames", "5",
                            "--frames", "1600", "--keys", str(game / "route.keys")]
                    if "scene" in cases:
                        for kind, group in samples.items():
                            output = run(game, logs / f"{index}-{kind}.txt", base + [
                                "--loading-bench", "--backend=d3d12", "--gpu=high_performance", "--vsync=0"], True)
                            group.append(metrics(output))
                            print(index, kind, group[-1], flush=True)
                    if "smoke" in cases and index == 0:
                        print(run(game, logs / "smoke.txt", base + ["--headless", "--profile"])[-800:], flush=True)
        for kind, group in samples.items():
            if group:
                print(kind, "median", {k: statistics.median(row[k] for row in group) for k in group[0]})
    print("elapsed", time.perf_counter() - start)


if __name__ == "__main__":
    main()
