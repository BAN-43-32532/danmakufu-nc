"""Isolate the stage fixture under build. Use a fresh directory for each survey."""
import sys
import re
import shutil
import subprocess
import statistics
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(root / 'tools'))
from private_window import run_private


def prepare(folder):
    src = root / 'playtest/hsob'
    folder.mkdir(parents=True, exist_ok=False)
    for name in ('config.dat', 'th_dnh.def'):
        shutil.copyfile(src/name, folder/name)
    shutil.copyfile(root/'tools/hsob-scenes.keys', folder/'route.keys')
    scripts = folder/'script/th_hsob'
    shutil.copytree(src/'script/th_hsob', scripts, ignore=shutil.ignore_patterns('data'))
    def patch(name, old, new):
        path = scripts/name
        raw = path.read_bytes()
        assert old.encode() in raw
        path.write_bytes(raw.replace(old.encode(), new.encode(), 1))

    for key, value, target in [('PlayerType','0','201'), ('GameRank','D_EASY','D_LUNA'), ('StageIndex','1','5')]:
        patch('title/scene/SceneStage.dnh',f'GetAreaCommonData(CAREA_TITLE, "{key}", {value} )',target)
    patch('player/hsob/HSOB_Pl03.dnh','PlayerInitialize( PlayerNumber );',
          'PlayerInitialize( PlayerNumber ); Protect();')
    patch('player/hsob/HSOB_Pl03.dnh','@MainLoop', """task Protect(){
        loop { SetPlayerInvincibilityFrame(2); SetZSpellItem(GetZSpellItemMax()); yield; }
    }
    @MainLoop""")
    patch('player/hsob/lib/lib_ZBomb_Player03.dnh', 'task Player03ZBomb(){',
          'task Player03ZBomb(){ WriteLog("BURST_ACTION");')
    path = 'stg/stage5/Road05.dnh'
    patch(path, '@MainLoop','let roadTimer=0; @MainLoop')
    patch(path, '@MainLoop\r\n{\r\n\tyield;', '@MainLoop\r\n{\r\n\troadTimer++; yield;')
    patch(path, 'CHAPTER_3();','CHAPTER_3(); WriteLog("BURST_CUTOFF " ~ ToString(roadTimer));')


def run(folder, exe, label, n, pulse=0):
    game = folder/'dnh_woo2.exe'
    shutil.copyfile(exe, game)
    output = folder/(label+'.txt')
    data = folder/'script/th_hsob/data'
    if data.exists():
        data.rename(folder/(label+'.previous-data'))
    log = folder/'dnh_woo2.log'
    if log.exists():
        log.rename(folder/(label+'.previous-log'))
    args = [str(game),'--frame-samples','--keys','route.keys','--live-stage',
            '--stage-seed','12345','--stage-frames',str(n),'--frames','1800','--simd=avx2',
            '--backend=d3d12','--gpu=high_performance','--vsync=0']
    if pulse:
        if b'xaudio2 master=muted verified' not in game.read_bytes():
            raise RuntimeError('This executor lacks verified master mute')
        run_private(args+['--mute=1','--pulse-frame',str(pulse)], folder, output)
    else:
        with output.open('wb') as f:
            subprocess.run(args+['--headless'],cwd=folder,stdout=f,stderr=f,timeout=90,check=True)
    frames = []
    for line in output.read_text(errors='replace').splitlines():
        if line.startswith('frame '):
            frames.append(dict(stage=int(line.split()[1]),**{k:float(v) for k,v in re.findall(r'(\w+)=([\d.]+)',line)}))
    text = log.read_text('utf-8-sig',errors='replace') if log.exists() else ''
    if not pulse:
        end = int(re.search(r'BURST_CUTOFF (\d+)',text)[1])
        sample=max((v for v in frames if 120 < v['stage'] < end),key=lambda v:v['shots'])
        peak=sample['stage']
        print('before midboss',end,'peak',peak,sample)
        (folder/'pulse.txt').write_text(str(peak))
        return
    assert b'xaudio2 master=muted verified' in output.read_bytes()
    assert 'BURST_ACTION' in text
    # Script time can freeze during a bomb. Preserve every presented frame.
    center=next(i for i,v in enumerate(frames) if v['stage']==pulse)
    window = range(center-120,center+121)
    assert len(frames)>window.stop-1
    print('peak shots',frames[center]['shots'],'presented',sum(frames[i]['present'] for i in window))
    for key in ['work','interval']:
        times = sorted(frames[i][key] for i in window)
        print(key, statistics.median(times),times[228],times[238],times[-1],
              'over budget',sum(t > 1000/60 for t in times))
    for i in sorted(window,key=lambda i:-frames[i]['work'])[:5]:
        print(i,frames[i])


if __name__ == '__main__':
    folder = Path(sys.argv[1]).resolve()
    assert folder.is_relative_to(root/'build') and folder!=root/'build'
    exe = Path(sys.argv[2]).resolve()
    label = sys.argv[3]
    if label == 'prepare':
        prepare(folder)
    if label in ('prepare','survey'):
        run(folder, exe, label, 4800)
    else:
        pulse = int((folder/'pulse.txt').read_text())
        run(folder, exe, label, pulse+120,pulse)
