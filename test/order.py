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


def dlw_fixture(root):
    digest = hashlib.sha256()
    scripts = sorted(p.relative_to(root).as_posix() for p in (root / 'script').rglob('*.txt'))
    for name in ['DLW.dat', 'replay/DLW_replay1.dat', *scripts]:
        digest.update(name.encode('utf-8') + b'\0')
        digest.update(hashlib.sha256((root / name).read_bytes()).digest())
    return digest.hexdigest()


# Both digests were measured with the retained v0.1.3 release (exe SHA256
# fe151415d886183a74828c3bccffecb7e0db6c143179fe864f6a2a597713dc49).
# Select by inputs only. Never retry a failed comparison against a different baseline.
def select_fixture():
    if dlw_fixture(ROOT / 'playtest/dlw') == '7ec160dc67aae976cde2a21edf94b88114ec009769e00b84dfa7a77069949d03':
        print('DLW 1.02a fixture 7ec160dc, v0.1.3 reference')
        GOLD['dlw-replay1'] = '968d0cb414275fd809d9eb97b18c07208ddcd36d165fae6d92b474d77b9d2dc8'
        IDENTITIES['dlw-replay1'] = '83fb90f7e46a532dbb1f9618e327d2a0e1af7db4672653521f1a0835da6b7790'
        GOLD['dlw-stage4'] = 'ecc9f61a133daaf0cdcf6873c1e091694d20dcf605cd7eec289158f293c5f1c2'
        IDENTITIES['dlw-stage4'] = 'fb7e5de5cdad42edf3bdb6abca3d69dd9578499979a0d405a86a9b269235eadd'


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


def main():
    select_fixture()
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


if __name__ == '__main__':
    if len(sys.argv) == 1:
        with tempfile.TemporaryDirectory(dir=ROOT / 'build') as tmp:
            sys.argv.extend([str(ROOT / 'build/bin/dnc.exe'), str(Path(tmp) / 'trace')])
            main()
    else:
        main()
