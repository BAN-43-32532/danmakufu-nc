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

ROOT = Path(__file__).resolve().parents[1]


def run(out, name, game, flags):
    with tempfile.TemporaryDirectory(dir=ROOT/'build') as tmp:
        base = Path(tmp)
        inputs = ROOT/'playtest'/game
        for file in ['th_dnh.def','config.dat']:
            shutil.copyfile(inputs/file, base/file)
        shutil.copytree(inputs/'script', base/'script', ignore=shutil.ignore_patterns('data') if game=='hsob' else None)
        if game=='dlw':
            for folder in ['data','resource','languages']:
                shutil.copytree(inputs/folder,base/folder)
            shutil.copyfile(inputs/'DLW.dat', base/'DLW.dat')
            (base/'replay').mkdir()
            shutil.copyfile(inputs/'replay/DLW_replay1.dat',base/'replay/DLW_replay1.dat')
        shutil.copyfile(ROOT/'tools'/f'{name}.keys',base/'route.keys')
        exe=base/'dnh_woo2.exe'
        shutil.copyfile(Path(sys.argv[1]),exe)
        trace=out/(name+'.trace')
        args=[exe,'--headless','--mute=1','--keys','route.keys','--simd=avx2',*flags.split()]
        result=subprocess.run(args,cwd=base,env=dict(os.environ,DNH_ORDER_TRACE=str(trace),DNH_ORDER_SEED="12345"),
                              capture_output=True,timeout=150)
        (out/(name+'.log')).write_bytes(result.stdout+result.stderr)
        result.check_returncode()
        return compare(trace)

def compare(trace):
    name=trace.stem
    lines=trace.read_bytes().splitlines()
    assert lines[-1].endswith(b' 1') and len(lines)>2
    print(name,len(lines)-2,flush=True)
    if len(sys.argv)>3:
        old=(Path(sys.argv[3])/trace.name).read_bytes().splitlines()
        if old!=lines:
            diff=next((i for i,(a,b) in enumerate(zip(old,lines)) if a!=b),min(len(old),len(lines)))
            print('first difference',diff,old[diff:diff+1],lines[diff:diff+1])
            return False
    return hashlib.sha256(trace.read_bytes()).hexdigest()==GOLD[name]


if __name__=='__main__':
    folder=Path(sys.argv[2]).resolve()
    assert folder.is_relative_to(ROOT/'build')
    folder.mkdir(parents=True,exist_ok=False)
    passed=[run(folder,k,'dlw','--stage-frames 2000') for k in ['dlw-replay1','dlw-stage4']]
    passed.append(run(folder,'hsob-scenes','hsob','--warp-render --backend=d3d11 --gpu=high_performance '
                      '--live-stage --hold-shot --stage-seed 12345 --stage-frames 180 --frames 1800 '
                      '--warp-scale 1 --dump-frame stage1.bmp'))
    with tempfile.TemporaryDirectory(dir=ROOT/'build') as temp:
        # replay-flow creates a child fixture one level above the binary.
        exe=Path(temp)/'bin/dnh_woo2.exe'
        exe.parent.mkdir()
        shutil.copyfile(Path(sys.argv[1]),exe)
        trace=folder/'flow.trace'
        subprocess.run(['pwsh','-NoProfile','-File',ROOT/'tests/replay-flow.ps1','-Exe',exe],
                       env=dict(os.environ,DNH_ORDER_TRACE=str(trace),DNH_ORDER_SEED='12345'),check=True)
        passed.append(compare(trace))
    if not all(passed):
        raise SystemExit('Ordered frame digest mismatch')
    print('All four order traces agree with pre-transfer baseline')
