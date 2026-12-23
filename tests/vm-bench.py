"""Interleaved VM measurements. Run from a checkout containing playtest/dlw and playtest/hsob."""
import argparse
import csv
import hashlib
import os
from pathlib import Path
import re
import runpy
import shutil
import statistics
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SCENES = ("dlw-replay1", "dlw-stage4", "hsob-scenes", "vertices", "tasks")
METRICS = ("elapsed_ms", "script_threads", "vm_bytecode", "vm_runtime_binding", "vm_startup_binding",
           "script_compile", "objects", "collision", "entries", "traces", "loaded", "compiled")
PROGRAMS = {
    "vertices": """
@Initialize {
    let p=ObjPrim_Create(OBJ_PRIMITIVE_2D);
    ObjPrim_SetVertexCount(p,4);
    ascent(i in 0..500000) {
        ObjPrim_SetVertexPosition(p,0,i,0,0);
        ObjPrim_SetVertexPosition(p,1,i,20,0);
        ObjPrim_SetVertexPosition(p,2,i,40,0);
        ObjPrim_SetVertexPosition(p,3,i,60,0);
    }
    assert(ObjPrim_GetVertexPosition(p,3)[0]==499999,"vertex batch");
}
@MainLoop {yield;}
""",
    "tasks": """
let total=0; let ticks=0;
task Step(n){let x=n; loop($steps){ x=x+1; total++; yield; } assert(x==n+$steps,"counter");}
@Initialize {ascent(i in 0..1000){ Step(i); }}
@MainLoop {ticks++; if(ticks==$check){assert(total==$total,"tasks");} yield;}
""",
}


def execute(folder, executable, scene, mode, isa, jit, steps):
    game = scene.split("-")[0]
    # Keep each image at a stable pathname. Windows may retain a mapped
    # executable briefly after the process has signalled completion.
    args = [executable, "--headless", "--mute=1", "--simd="+isa, "--jit="+jit]
    if game in PROGRAMS:
        args.extend(["--frames", str(steps+10) if game == "tasks" else "3"])
    else:
        key = scene+".keys"
        shutil.copyfile(ROOT/"tools"/key, folder/key)
        args.extend(["--keys", key])
        if game == "dlw":
            args.extend(["--stage-frames", "2000"])
        else:
            args.extend("--live-stage --hold-shot --stage-seed 12345 --stage-frames 180 --frames 1800".split())
    env = dict(os.environ, DNC_NO_UPDATE="1", DNH_ORDER_SEED="12345")
    for name in ("DNH_PROFILE_OPS", "DNH_PROFILE_BINDINGS", "DNH_ORDER_TRACE", "DNH_ORDER_IDENTITIES"):
        env.pop(name, None)
    if mode != "run":
        args.append("--profile")
    if mode == "detail":
        env.update(DNH_PROFILE_BINDINGS="1", DNH_PROFILE_OPS="1")
    return subprocess.run(args, cwd=folder, capture_output=True, env=env, timeout=150)


def measure(options, temp, writer):
    prepare = runpy.run_path(str(ROOT/"tests/world-bench.py"))["prepare"]
    reference = {}
    binaries = {"base": options.before, "candidate": options.after}

    def sample(scene, version, mode, iteration=0, isa="avx2", jit="sync"):
        subprocess.run([sys.executable, "tools/check-space.py", "."], check=True)
        game = scene.split("-")[0]
        folder = temp/game
        if not folder.exists():
            folder.mkdir()
            if game in PROGRAMS:
                (folder/"th_dnh.def").write_text("package.script.main=test.dnh\n", encoding="ascii")
                (folder/"test.dnh").write_text("#TouhouDanmakufu[Package]\n"+PROGRAMS[game], encoding="ascii")
            else:
                prepare(folder, game)
        cache = folder/"dnc_script_cache"
        saved = folder/("cache-"+version)
        if saved.exists():
            saved.rename(cache)
        image = folder/(version+".exe")
        if not image.exists():
            shutil.copyfile(binaries[version], image)
        result = execute(folder, image, scene, mode, isa, jit, options.task_steps)
        if cache.exists():
            cache.rename(saved)
        data = folder/"script/th_hsob/data"
        if game == "hsob" and data.exists():
            shutil.rmtree(data)
        tag = f"{scene}-{version}-{jit}-{isa}-{mode}-{iteration}"
        raw = result.stdout+result.stderr
        (options.out/(tag+".log")).write_bytes(raw)
        result.check_returncode()
        state = next(line for line in raw.splitlines() if line.startswith(b"headless frames="))
        state = re.sub(rb"elapsed_ms=\d+", b"", state)
        if b"state=running" not in state or state != reference.setdefault(scene, state):
            raise ValueError((tag, state, reference.get(scene)))
        frames = {"dlw": 2000, "hsob": 180}.get(game)
        if frames and f"stage_frames={frames} ".encode() not in state:
            raise ValueError((tag, state))
        fields = dict(re.findall(r"\b(\w+)=([\d.]+)", raw.decode("utf8", "replace")))
        writer.writerow([scene, version, jit, isa, mode, iteration, *[fields.get(k,"") for k in METRICS]])
        print(tag, fields["elapsed_ms"], flush=True)

    scenes = options.scenes
    for version in binaries:
        for scene in scenes:
            sample(scene, version, "warm")
            sample(scene, version, "detail")
            sample(scene, version, "detail", jit="off")
    for i in range(options.rounds):
        start = i % len(scenes)
        for scene in scenes[start:]+scenes[:start]:
            versions = list(binaries)
            if (i+scenes.index(scene)) % 2:
                versions.reverse()
            for version in versions:
                sample(scene, version, "run", i)
                sample(scene, version, "profile", i)
    for version in binaries:
        for scene in scenes:
            sample(scene, version, "check", isa="sse2")
        subprocess.run([sys.executable, "tools/check-native.py",
                        *sorted(temp.glob("*/cache-"+version))], check=True)


def summarize(out):
    with (out/"rounds.csv").open(newline="") as file:
        rows = list(csv.DictReader(file))
    with (out/"dispatch.csv").open("w", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["scene", "version", "off", "sync", "native", "dispatch_reduction_pct", "native_share_pct"])
        for row in rows:
            if row["mode"] != "detail" or row["jit"] != "sync":
                continue
            scene, version = row["scene"], row["version"]
            counts = []
            for jit in ("off", "sync"):
                details = (out/f"{scene}-{version}-{jit}-avx2-detail-0.log").read_bytes()
                counts.append(sum(map(int, re.findall(rb"^op \d+ count=(\d+)", details, re.MULTILINE))))
            off, sync = counts
            entries = int(row["entries"])
            if not off or not sync:
                raise ValueError(f"Missing dispatch counts for {scene} ({version})")
            writer.writerow([scene, version, off, sync, entries,
                             round(100*(1-sync/off), 3), round(100*entries/sync, 3)])
    with (out/"medians.csv").open("w", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["scene", "mode", "metric", "before", "after", "change_pct"])
        for scene in dict.fromkeys(row["scene"] for row in rows):
            for mode in ("run", "profile"):
                for metric in (("elapsed_ms",) if mode == "run" else METRICS):
                    pair = []
                    for version in ("base", "candidate"):
                        values = [float(row[metric]) for row in rows if row["scene"] == scene
                                  and row["mode"] == mode and row["version"] == version and row[metric]]
                        if values:
                            pair.append(statistics.median(values))
                    if len(pair) == 2:
                        change = round((pair[1]/pair[0]-1)*100, 3) if pair[0] else ""
                        writer.writerow([scene, mode, metric, *pair, change])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--task-steps", type=int, default=1000)
    parser.add_argument("--rounds", type=int, default=6)
    parser.add_argument("--scenes", nargs="+", choices=SCENES, default=list(SCENES))
    parser.add_argument("--worker", action="store_true", help=argparse.SUPPRESS)
    options = parser.parse_args()
    if options.rounds <= 0 or options.rounds % 2:
        parser.error("choose an even number of rounds to balance AB and BA")
    if not 1 <= options.task_steps <= 100000:
        parser.error("task steps must be in 1..100000")
    if not options.worker:
        subprocess.run([sys.executable, str(ROOT/"tools/check-space.py"), str(ROOT)], check=True)
        sys.path.insert(0, str(ROOT/"tools"))
        from private_window import run_private
        options.out.mkdir(parents=True, exist_ok=False)
        for path in (options.before, options.after):
            with path.open("rb") as binary:
                print(path, hashlib.file_digest(binary,"sha256").hexdigest())
        run_private([sys.executable, "-B", str(Path(__file__).resolve()), *sys.argv[1:], "--worker"],
                    Path.cwd(), options.out/"run.log", 1800)
        return
    from string import Template
    steps = options.task_steps
    PROGRAMS["tasks"] = Template(PROGRAMS["tasks"]).substitute(steps=steps, check=steps+2, total=1000*steps)
    options.before = options.before.resolve(strict=True)
    options.after = options.after.resolve(strict=True)
    options.out = options.out.resolve(strict=True)
    os.chdir(ROOT)
    with tempfile.TemporaryDirectory(dir=ROOT/"build") as temp, (options.out/"rounds.csv").open("w",newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["scene","version","jit","isa","mode","round", *METRICS])
        measure(options, Path(temp), writer)
    summarize(options.out)


if __name__ == "__main__":
    main()
