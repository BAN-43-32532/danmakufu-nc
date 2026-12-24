"""Serial, rotating same-core comparison. Historical executors live under build/."""
from pathlib import Path
import argparse
import ctypes as ct
import hashlib
import re
import shutil
import statistics
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
build = root/'build'
bins = {'91503f2': build/'phase-5b1/baseline', '75d1712': build/'6a/original',
        '6A': build/'6b/a', 'prior':build/'6br/prior', '6B': build/'bin'}


def pin():
    k = ct.WinDLL('kernel32', use_last_error=True)
    k.GetCurrentProcess.restype = ct.c_void_p
    proc = ct.c_void_p(k.GetCurrentProcess())
    size = ct.c_ulong()
    k.GetSystemCpuSetInformation(None, 0, ct.byref(size), proc, 0)
    block = ct.create_string_buffer(size.value)
    assert k.GetSystemCpuSetInformation(block, size, ct.byref(size), proc, 0)
    data = block.raw
    candidates = []
    i = 0
    while i < len(data):
        if not int.from_bytes(data[i+4:i+8], 'little') and not any(data[i+12:i+14]):
            candidates.append((data[i+18], data[i+14]))
        i += int.from_bytes(data[i:i+4], 'little')
    efficiency, cpu = max(candidates)
    assert k.SetProcessAffinityMask(proc, ct.c_size_t(1 << cpu))
    print('logical CPU',cpu,'efficiency',efficiency,flush=True)


def prepare(folder, game):
    src = root/'playtest'/game
    for name in ['config.dat', 'th_dnh.def']:
        shutil.copyfile(src/name,folder/name)
    if game=='dlw':
        for name in ['script','data','languages','resource']:
            shutil.copytree(src/name,folder/name)
        shutil.copyfile(src/'DLW.dat',folder/'DLW.dat')
        (folder/'replay').mkdir()
        shutil.copyfile(src/'replay/DLW_replay1.dat',folder/'replay/DLW_replay1.dat')
    else:
        shutil.copytree(src/'script/th_hsob',folder/'script/th_hsob',ignore=shutil.ignore_patterns('data'))


def execute(scene, version, folder, iteration, profile, log):
    exe = folder/'dnc.exe'
    base = bins[version]
    if profile and version=='91503f2':
        base = build/'phase-5b1/b1/qpc-reference/build/bin'
    shutil.copyfile(base/exe.name,exe)
    keys = scene+'.keys'
    shutil.copyfile(root/'tools'/keys,folder/keys)
    args = [str(exe),'--headless','--simd=avx2','--keys',keys]
    if scene.startswith('dlw'):
        args += ['--stage-frames','2000']
    else:
        args += ('--warp-render --backend=d3d11 --gpu=high_performance --live-stage --hold-shot '
                 '--stage-seed 12345 --stage-frames 180 --frames 1800 --warp-scale 1 --dump-frame stage1.bmp').split()
        for f in (337,436,474,583,587,591,705,733,754,798,843,858,878):
            args += ['--capture-frame',str(f)]
    if profile:
        args.append('--profile')
    cache = folder/'dnc_cache/script'
    cache.parent.mkdir(parents=True, exist_ok=True)
    private = folder/('cache-'+version)
    if private.exists():
        private.rename(cache)
    result = subprocess.run(args,cwd=folder,capture_output=True,timeout=180,creationflags=subprocess.CREATE_NO_WINDOW)
    # The title persists menu choices even in headless mode. Preserve the same
    # canonical script path and give each process its own fresh save state.
    saved = folder/'script/th_hsob/data'
    if scene.startswith('hsob') and saved.exists():
        saved.rename(folder/f'save-{version}-{iteration}')
    if cache.exists():
        cache.rename(private)
    stem = log/f'{scene}-{version}-{iteration}-{int(profile)}'
    stem.with_suffix('.log').write_bytes(result.stdout+result.stderr)
    result.check_returncode()
    state = next(x for x in result.stdout.splitlines() if x.startswith(b'headless frames='))
    assert b'state=running' in state
    if scene.startswith('dlw'):
        assert b'stage_frames=2000 ' in state
    if profile:
        assert b'profile vm_bytecode=' in result.stdout+result.stderr
    ms = int(re.search(rb'elapsed_ms=(\d+)',state)[1])
    digest = re.sub(rb'elapsed_ms=\d+',b'',state)
    if scene.startswith('hsob'):
        assert b'is_warp=0' in result.stdout and b'frames=1069 ' in state
        files=sorted(folder.glob('stage1*.bmp'))
        assert len(files)==14
        for bmp in files:
            hashed = hashlib.sha256(bmp.read_bytes()).digest()
            with stem.with_suffix('.log').open('ab') as record:
                record.write(f'{bmp.name} {hashed.hex()}\n'.encode())
            digest+=hashed
            bmp.unlink()
    print(scene,version,iteration,profile,ms,flush=True)
    return ms,digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pilot', action='store_true', help='Run one unpinned DLW profile for the new build')
    parser.add_argument('--scene', choices=['dlw-stage4', 'dlw-replay1', 'hsob-scenes'])
    options = parser.parse_args()
    pilot = options.pilot
    if not (bins['prior']/'dnc.exe').exists():
        del bins['prior']
    out=build/'6br'/('pilot' if pilot else 'comparison')
    out.mkdir(parents=True,exist_ok=True)
    if not pilot:
        pin()
    for game in (['dlw'] if pilot else ['dlw','hsob']):
        if options.scene and not options.scene.startswith(game):
            continue
        with tempfile.TemporaryDirectory(dir=build) as tmp:
            folder=Path(tmp)
            prepare(folder,game)
            for scene in (['dlw-stage4','dlw-replay1'] if game=='dlw' else ['hsob-scenes']):
                if options.scene and options.scene != scene:
                    continue
                versions=['6B'] if pilot else list(bins)
                refs={}
                samples={v:[] for v in versions}
                for i in range(1 if pilot else 7):
                    # Rotate launch order, with a separate warmup and one independent profile.
                    k=i%len(versions)
                    for v in versions[k:]+versions[:k]:
                        ms,state=execute(scene,v,folder,i,pilot or i==6,out)
                        # 91503f2 predates the approved binary64 correction.
                        family=v if v=='91503f2' else 'binary64'
                        if refs.setdefault(family,state)!=state:
                            raise RuntimeError(f'Changed state or output {scene} {v} {i}')
                        if 1<=i<=5:
                            samples[v].append(ms)
                if not pilot:
                    for v,rows in samples.items():
                        print(scene,v,'median',statistics.median(rows),'P95',max(rows),rows,flush=True)


if __name__=='__main__':
    main()
