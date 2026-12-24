"""Interleaved VM measurements. Run from a checkout containing playtest/dlw and playtest/hsob."""
import argparse
import csv
import hashlib
import os
from pathlib import Path
import random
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


def execute(cpu, tag, folder, executable, scene, mode, isa, jit, steps):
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
    env = dict(os.environ, DNC_NO_UPDATE="1", DNC_ORDER_SEED="12345")
    for name in ("DNC_PROFILE_OPS", "DNC_PROFILE_BINDINGS", "DNC_ORDER_TRACE", "DNC_ORDER_IDENTITIES"):
        env.pop(name, None)
    if mode != "run":
        args.append("--profile")
    if mode == "detail":
        env.update(DNC_PROFILE_BINDINGS="1", DNC_PROFILE_OPS="1")
    import vm_cpu
    return vm_cpu.run(cpu, tag, args, folder, env)


def measure(cpu, options, temp, writer, group, reference):
    prepare = runpy.run_path(str(ROOT/"tests/world-bench.py"))["prepare"]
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
        cache = folder/"dnc_cache/script"
        cache.parent.mkdir(parents=True, exist_ok=True)
        saved = folder/("cache-"+version)
        if saved.exists():
            saved.rename(cache)
        image = folder/(version+".exe")
        if not image.exists():
            shutil.copyfile(binaries[version], image)
        tag = f"g{group}-{scene}-{version}-{jit}-{isa}-{mode}-{iteration}"
        result = execute(cpu, tag, folder, image, scene, mode, isa, jit, options.task_steps)
        if cache.exists():
            cache.rename(saved)
        data = folder/"script/th_hsob/data"
        if game == "hsob" and data.exists():
            shutil.rmtree(data)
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
        writer.writerow([group, scene, version, jit, isa, mode, iteration, *[fields.get(k,"") for k in METRICS],
                         hashlib.sha256(state).hexdigest()])
        print(tag, fields["elapsed_ms"], flush=True)

    scenes = options.scenes
    for version in binaries:
        for scene in scenes:
            sample(scene, version, "warm")
            sample(scene, version, "detail")
            sample(scene, version, "detail", jit="off")
    for i in range(options.rounds):
        start = (i + group) % len(scenes)
        for scene in scenes[start:]+scenes[:start]:
            versions = list(binaries)
            if (i + group + scenes.index(scene)) % 2:
                versions.reverse()
            for version in versions:
                sample(scene, version, "run", i)
                sample(scene, version, "profile", i)
    for version in binaries:
        for scene in scenes:
            sample(scene, version, "check", isa="sse2")
        subprocess.run([sys.executable, "tools/check-native.py",
                        *sorted(temp.glob("*/cache-"+version))], check=True)


def paired_summary(rows, scene, mode):
    # Resample entire AB or BA pairs within each independently warmed group.
    pairs = {}
    for row in rows:
        if row["scene"] == scene and row["mode"] == ("profile" if mode == "vm_sum" else mode):
            key = int(row["group"]), int(row["round"])
            pair = pairs.setdefault(key, {})
            if row["version"] in pair:
                raise ValueError(f"duplicate measurement {key}")
            pair[row["version"]] = (float(row["vm_bytecode"]) + float(row["vm_runtime_binding"])
                                    if mode == "vm_sum" else int(row["elapsed_ms"]))
    strata = {}
    groups = {}
    for (group, _), pair in pairs.items():
        if set(pair) != {"base", "candidate"} or min(pair.values()) <= 0:
            raise ValueError(f"incomplete or invalid pair {pair}")
        a, b = pair["base"], pair["candidate"]
        strata.setdefault((group, next(iter(pair))), []).append(100 * (b / a - 1))
        groups.setdefault(group, []).append((a, b))
    if len(strata) != 2 * len(groups) or len({len(v) for v in strata.values()}) != 1:
        raise ValueError("unbalanced AB/BA groups")
    median = statistics.median
    rng = random.Random(12345)
    samples = sorted(median(x for v in strata.values() for x in rng.choices(v, k=len(v)))
                     for _ in range(20000))
    deltas = [x for v in strata.values() for x in v]
    changes = []
    for group, observations in sorted(groups.items()):
        a, b = map(median, zip(*observations))
        changes.append(100 * (b / a - 1))
        yield [scene, mode, group, len(observations), a, b, round(changes[-1], 4), "", "", "", ""]
    a, b = map(median, zip(*(pair for v in groups.values() for pair in v)))
    complete = len(groups) == 2 and all(len(v) == 12 for v in groups.values())
    passed = ""
    if mode == "run":
        passed = complete and (samples[500] <= 0 if scene == "hsob-scenes"
                               else max(changes) < 0 and samples[19499] < 0)
    elif mode == "vm_sum" and scene == "hsob-scenes":
        passed = complete and samples[19499] < 0
    yield [scene, mode, "all", len(pairs), a, b, round(100 * (b / a - 1), 4), round(median(deltas), 4),
           round(samples[500], 4), round(samples[19499], 4), passed]


def verify_samples(out, rows):
    # The performance counter reflects effective frequency relative to nominal MHz.
    # Only weight active samples. A parked core can report an invalid denominator.
    samples = {}
    with (out/"cpu.csv").open(newline="") as file:
        for row in csv.DictReader(file):
            samples.setdefault(row["tag"], []).append(row)
    with (out/"control.csv").open("w", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["tag", "mask", "samples", "valid", "active_mhz", "mean_busy_pct"])
        for run in rows:
            tag = "g" + "-".join(run[k] for k in ("group", "scene", "version", "jit", "isa", "mode", "round"))
            group = samples.pop(tag)
            mask = group[0]["mask"]
            if any(r["mask"] != mask or int(r["state"]) & 1 or not int(r["control"]) & 1 for r in group):
                raise ValueError(f"inconsistent scheduling for {tag}")
            usable = [r for r in group if r["frequency_mhz"] and r["performance_pct"] and r["busy_pct"]]
            busy = sum(float(r["busy_pct"]) for r in usable)
            if not busy:
                raise ValueError(f"missing active samples for {tag}")
            mhz = sum(float(r["frequency_mhz"]) * float(r["performance_pct"]) * float(r["busy_pct"])
                      for r in usable) / (100 * busy)
            writer.writerow([tag, mask, len(group), len(usable), round(mhz, 2), round(busy / len(usable), 2)])
    if samples:
        raise ValueError("orphaned CPU samples")


def summarize(out):
    with (out/"rounds.csv").open(newline="") as file:
        rows = list(csv.DictReader(file))
    verify_samples(out, rows)
    with (out/"dispatch.csv").open("w", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["group", "scene", "version", "off", "sync", "native", "dispatch_reduction_pct", "native_share_pct"])
        for row in rows:
            if row["mode"] != "detail" or row["jit"] != "sync":
                continue
            scene, version = row["scene"], row["version"]
            counts = []
            for jit in ("off", "sync"):
                details = (out/f"g{row['group']}-{scene}-{version}-{jit}-avx2-detail-0.log").read_bytes()
                counts.append(sum(map(int, re.findall(rb"^op \d+ count=(\d+)", details, re.MULTILINE))))
            off, sync = counts
            entries = int(row["entries"])
            if not off or not sync:
                raise ValueError(f"Missing dispatch counts for {scene} ({version})")
            writer.writerow([row["group"], scene, version, off, sync, entries,
                             round(100*(1-sync/off), 3), round(100*entries/sync, 3)])
    with (out/"paired.csv").open("w", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["scene", "mode", "group", "pairs", "before", "after", "change_pct",
                         "paired_median_pct", "lower_pct", "upper_pct", "gate"])
        for scene in dict.fromkeys(row["scene"] for row in rows):
            for mode in ("run", "profile", "vm_sum"):
                writer.writerows(paired_summary(rows, scene, mode))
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
    parser.add_argument("--groups", type=int, default=1, help="independently warmed groups with alternating first image")
    parser.add_argument("--rounds", type=int, default=6)
    parser.add_argument("--scenes", nargs="+", choices=SCENES, default=list(SCENES))
    parser.add_argument("--affinity", type=lambda value: int(value, 0),
                        help="subset of the default Windows performance CPU mask")
    parser.add_argument("--worker", action="store_true", help=argparse.SUPPRESS)
    options = parser.parse_args()
    if options.groups < 1:
        parser.error("groups must be positive")
    if options.rounds <= 0 or options.rounds % 2:
        parser.error("choose an even number of rounds to balance AB and BA")
    if not 1 <= options.task_steps <= 100000:
        parser.error("task steps must be in 1..100000")
    if not options.worker:
        subprocess.run([sys.executable, str(ROOT/"tools/check-space.py"), str(ROOT)], check=True)
        sys.path.insert(0, str(ROOT/"tools"))
        from private_window import run_private
        options.out.mkdir(parents=True, exist_ok=False)
        with (options.out/"images.csv").open("w", newline="") as log:
            writer = csv.writer(log)
            writer.writerow(["version", "sha256"])
            for version, path in (("base", options.before), ("candidate", options.after)):
                with path.open("rb") as binary:
                    digest = hashlib.file_digest(binary, "sha256").hexdigest()
                writer.writerow([version, digest])
                print(path, digest)
        run_private([sys.executable, "-B", str(Path(__file__).resolve()), *sys.argv[1:], "--worker"],
                    Path.cwd(), options.out/"run.log", 1800)
        return
    import vm_cpu
    from string import Template
    steps = options.task_steps
    PROGRAMS["tasks"] = Template(PROGRAMS["tasks"]).substitute(steps=steps, check=steps+2, total=1000*steps)
    options.before = options.before.resolve(strict=True)
    options.after = options.after.resolve(strict=True)
    options.out = options.out.resolve(strict=True)
    os.chdir(ROOT)
    reference = {}
    with vm_cpu.monitor(options) as cpu, (options.out/"rounds.csv").open("w",newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["group","scene","version","jit","isa","mode","round", *METRICS, "state_sha256"])
        for group in range(options.groups):
            with tempfile.TemporaryDirectory(dir=ROOT/"build") as temp:
                measure(cpu, options, Path(temp), writer, group, reference)
            file.flush()
    summarize(options.out)


if __name__ == "__main__":
    main()
