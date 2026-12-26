"""Compare independent executor starts against an archived, instrumented writer."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

GOLD = json.loads(Path(__file__).with_suffix('.json').read_text())

IDENTITIES = json.loads(Path(__file__).with_name("order-identity.json").read_text())
ROOT = Path(__file__).resolve().parents[1]


def run(out, name, game, flags):
    with tempfile.TemporaryDirectory(dir=ROOT/'build') as tmp:
        base = Path(tmp)
        inputs = ROOT/'playtest'/game
        for file in ['th_dnh.def', 'config.dat']:
            if (inputs/file).is_file():
                shutil.copyfile(inputs/file, base/file)
        # Local saves and replays change which HSoB menu entries can be selected.
        ignore = shutil.ignore_patterns('data', 'replay') if game == 'hsob' else None
        shutil.copytree(inputs/'script', base/'script', ignore=ignore, copy_function=os.link)
        if game=='dlw':
            for folder in ['data','resource','languages']:
                shutil.copytree(inputs/folder,base/folder,copy_function=os.link)
            os.link(inputs/'DLW.dat', base/'DLW.dat')
            (base/'replay').mkdir()
            shutil.copyfile(inputs/'replay/DLW_replay1.dat',base/'replay/DLW_replay1.dat')
        shutil.copyfile(ROOT/'tool'/f'{name}.keys',base/'route.keys')
        exe=base/'dnc.exe'
        shutil.copyfile(Path(sys.argv[1]),exe)
        trace=out/(name+'.trace')
        args=[exe,'--headless','--mute=1','--keys','route.keys','--simd=avx2',*flags.split()]
        result=subprocess.run(args,cwd=base,env=dict(os.environ,DNC_NO_UPDATE="1",DNC_ORDER_TRACE=str(trace),DNC_ORDER_IDENTITIES=str(trace.with_suffix(".ids")),DNC_ORDER_SEED="12345"),
                              capture_output=True,timeout=150)
        (out/(name+'.log')).write_bytes(result.stdout+result.stderr)
        result.check_returncode()
        return compare(trace)

def compare(trace):
    name = trace.stem
    payload = trace.read_bytes()
    lines = payload.splitlines()
    if len(lines) <= 2 or not lines[-1].endswith(b' 1'):
        raise SystemExit(f"Incomplete frame trace: {name}")
    print(name, len(lines) - 2, flush=True)
    if len(sys.argv) > 3:
        old = (Path(sys.argv[3]) / trace.name).read_bytes().splitlines()
        if old != lines:
            diff = next((i for i, (a, b) in enumerate(zip(old, lines)) if a != b),
                        min(len(old), len(lines)))
            print('first difference', diff, old[diff:diff+1], lines[diff:diff+1])
            return False
    ids = trace.with_suffix('.ids')
    identities = ids.read_bytes()
    current = identities.splitlines()
    if len(current) != len(lines) - 1:
        raise SystemExit(f"Incomplete identity trace: {name}")
    if hashlib.sha256(identities).hexdigest() != IDENTITIES[name]:
        raise SystemExit(f"Identity digest mismatch: {name}")
    if reference := os.environ.get("DNC_ORDER_COMPARE"):
        previous = (Path(reference) / ids.name).read_bytes().splitlines()
        if previous != current:
            diff = next((i for i, (x, y) in enumerate(zip(previous, current)) if x != y),
                        min(len(previous), len(current)))
            raise SystemExit(f"Identity difference in {name} at line {diff + 1}")
    return hashlib.sha256(payload).hexdigest() == GOLD[name]


if __name__=='__main__':
    folder=Path(sys.argv[2]).resolve()
    if not folder.is_relative_to(ROOT / 'build'):
        raise SystemExit('Trace output must be inside build')
    folder.mkdir(parents=True,exist_ok=False)
    passed=[run(folder,k,'dlw','--stage-frames 2000') for k in ['dlw-replay1','dlw-stage4']]
    passed.append(run(folder,'hsob-scene','hsob','--warp-render --backend=d3d11 --gpu=high_performance '
                      '--live-stage --hold-shot --stage-seed 12345 --stage-frames 180 --frames 1800 '
                      '--warp-scale 1 --dump-frame stage1.bmp'))
    with tempfile.TemporaryDirectory(dir=ROOT/'build') as temp:
        # replay-flow creates a child fixture one level above the binary.
        exe=Path(temp)/'bin/dnc.exe'
        exe.parent.mkdir()
        shutil.copyfile(Path(sys.argv[1]),exe)
        trace=folder/'flow.trace'
        subprocess.run(['pwsh','-NoProfile','-File',ROOT/'test/replay-flow.ps1','-Exe',exe],
                       env=dict(os.environ,DNC_NO_UPDATE="1",DNC_ORDER_TRACE=str(trace),DNC_ORDER_IDENTITIES=str(trace.with_suffix(".ids")),DNC_ORDER_SEED='12345'),check=True,timeout=300)
        passed.append(compare(trace))
    if not all(passed):
        raise SystemExit('Ordered frame digest mismatch')
    if os.environ.get("DNC_ORDER_COMPARE"):
        print("All four identity traces agree across execution paths")
    else:
        print("All four historical traces and identity digests match")
