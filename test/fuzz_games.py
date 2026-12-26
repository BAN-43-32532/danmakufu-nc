"""Repeatable, isolated live-stage input tests for games without a reference replay."""
import argparse
import os
from pathlib import Path
import random
import re
import shutil
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
GAMES = ("thrss", "bsm", "gml", "ibp", "th_ad", "iefh")


def setup(game, root, exe):
    src = ROOT / "playtest" / game
    if game == "th_ad":
        src /= "th_ad_v.1.10a"
    for folder in ("script", "resource", "languages", "data"):
        if (src / folder).is_dir():
            shutil.copytree(src / folder, root / folder, copy_function=os.link)
    for name in ("th_dnh.def", "config.dat"):
        if (src / name).is_file():
            os.link(src / name, root / name)
    if game == "bsm" and (src / "dnc_config.dat").exists():
        os.link(src / "dnc_config.dat", root / "dnc_config.dat")
    os.link(exe, root / "dnc.exe")


def route(game):
    if game == "gml":
        return [(n, "SHOT" if n % 2 == 0 else "OK") for n in range(200, 3001, 35)]
    if game == "iefh":
        return [(n, "SHOT") for n in range(500, 3001, 45)]
    return [(420, "DOWN"), (450, "UP")] + [(n, "OK") for n in range(500, 3001, 45)]


def run(game, root, seed, frames):
    rng = random.Random(seed)
    menu = route(game)
    keys = [(i, rng.choice(("UP", "DOWN", "LEFT", "RIGHT", "SHOT", "BOMB", "OK"))) for i in range(2, frames, 3)]
    for name, entries in (("menu", menu), ("stage", keys)):
        (root / (name + ".keys")).write_text("".join(f"{n} {k}\n" for n, k in entries), encoding="ascii", newline="\n")
    args = [root / "dnc.exe", "--headless", "--mute=1", "--live-stage", "--invincible",
            "--keys", "menu.keys", "--stage-keys", "stage.keys", "--stage-seed", str(seed),
            "--stage-frames", str(frames), "--frames", "3600"]
    env = {k: v for k, v in os.environ.items() if not k.startswith("DNC_")}
    env.update(DNC_NO_UPDATE="1", DNC_AUDIO_LIFETIME="1", DNC_ORDER_SEED=str(seed))
    if game == "bsm":
        env["DNC_AUDIO_TRACE"] = "1"
    start = time.perf_counter()
    r = subprocess.run(args, cwd=root, env=env, timeout=120, capture_output=True, creationflags=subprocess.CREATE_NO_WINDOW)
    ms = round((time.perf_counter() - start) * 1000)
    text = (r.stdout + r.stderr).decode("utf8", "replace")
    log = (root / "dnc.log").read_text(encoding="utf8", errors="replace")
    roots = log.count("[/]")
    errors = len(re.findall(r"\[ERROR\]|script (?:error|failure)|runtime error:|スクリプトエラー|エラーが発生", text + log, re.I))
    line = re.search(r"^headless frames=.*", text, re.M)
    fields = dict(re.findall(r"(\w+)=(\S+)", line[0])) if line else {}
    live = re.findall(r"^audio_shutdown live=(\d+)", text, re.M)
    actual = int(fields.get("stage_frames", 0))
    ok = (r.returncode == roots == errors == 0 and live == ["0"] and fields.get("replay") == "0"
          and fields.get("seed") == str(seed) and fields.get("paused") == "0"
          and actual == frames and fields.get("state") == "running" and "Application finalized." in log)
    if game == "bsm":
        for n, event in ((421, "select"), (451, "select"), (501, "decide")):
            if not re.search(rf"^audio_event frame={n} .*started=1 file=menu{event}\.wav\s*$", text, re.M):
                print(f"Missing menu response at frame {n}")
                ok = False
    print(game, "PASS" if ok else "FAIL", seed, fields.get("frames"), actual, roots, errors,
          ",".join(live), ms, fields.get("input_hash"), flush=True)
    if not ok:
        print(text[-700:], log[-800:], flush=True)
    return ok


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", type=Path, default=ROOT / "build/bin/dnc.exe")
    parser.add_argument("--frames", type=int, default=1200)
    parser.add_argument("--seed", type=int, default=314159)
    parser.add_argument("--game", choices=GAMES)
    args = parser.parse_args()
    print("game status seed frames stage_frames root_errors script_errors live elapsed_ms input_hash")
    failed = False
    for i, game in enumerate(GAMES):
        if args.game and args.game != game:
            continue
        try:
            with tempfile.TemporaryDirectory(dir=ROOT / "build") as tmp:
                root = Path(tmp)
                setup(game, root, args.exe.resolve())
                if not run(game, root, args.seed + i, args.frames):
                    failed = True
        except (OSError, subprocess.TimeoutExpired) as error:
            print(game, "FAIL", error)
            failed = True
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
