#Requires -Version 7.2
param([Parameter(Mandatory)][string]$Exe)
$ErrorActionPreference='Stop'
$dir=(New-Item -ItemType Directory "jit-package-$([guid]::NewGuid())").FullName
$null=New-Item -ItemType HardLink -Path "$dir/dnc.exe" -Target $Exe
function Invoke-Engine([string]$Label,[string]$Flags,[int]$Expected=0){
    $run=Start-Process -FilePath "$dir/dnc.exe" -ArgumentList $Flags -WindowStyle Hidden -WorkingDirectory $dir -PassThru -Wait -RedirectStandardOutput "$dir/$Label.out" -RedirectStandardError "$dir/$Label.err"
    $log=(Get-Content "$dir/$Label.out" -Raw)+(Get-Content "$dir/$Label.err" -Raw)
    if($run.ExitCode -ne $Expected){throw "$Label exited $($run.ExitCode) $log"}
    $log
}
Set-Content "$dir/th_dnh.def" 'package.script.main=MAIN.dnh' -Encoding ascii
Set-Content "$dir/helper.dnh" 'function Half(n){return n*0.5;}' -Encoding unicode
Set-Content "$dir/main.dnh" @'
#TouhouDanmakufu[Package]
#include "helper.dnh"
// @Initialize in a comment is not an entry point.
let value=0;
task Update(){loop(3){value++;yield;}}
@Initialize{
  let n=0;loop(300.5){n=n+2;}
  assert(Half(n)==301,"counter");
  let original="ab";let converted=ToString(original);converted[0]=original[1];
  assert(original=="ab" && converted=="bb" && ToString("")=="","string copy");
  let a=[1,2];let b=a;loop(512){a[0]=a[0]+1;}assert(a[0]==513 && b[0]==1,"cow");
  Update();Update();
}
let frames=0;
@MainLoop{
  frames++;
  if(frames==1){assert(value==2,"initial turn");}
  if(frames==2){assert(value==4,"second turn");}
  if(frames==3){assert(value==6,"third turn");}
  yield;
}
'@ -Encoding utf8
Set-Content "$dir/effect.fx" @'
float4 ps(float2 uv:TEXCOORD0):COLOR0{return float4(uv,0,1);}
technique Render { pass P0 { PixelShader=compile ps_3_0 ps(); } }
'@ -Encoding ascii
$env:LOCALAPPDATA = "$dir/profile"
$key = "$dir/dnc_cache/script/native.key"
$null = Invoke-Engine uncached '--headless --mute=1 --frames 6 --no-script-cache --jit=sync'
if (Test-Path $key) { throw 'Cache disabled but a signing key was created' }
foreach ($invalid in '--window-size=1x0','--sprite-filter=bad','--hdr-mode=bad','--bad-setting=1','--bad-flag') {
    $null=Invoke-Engine invalid-option "--headless --mute=1 --frames 1 --no-script-cache $invalid" 1
}
$null=Invoke-Engine aliases '--headless --mute=1 --frames 2 --no-script-cache --sprite-filter=sharp --window-size=1280x960 --hdr-mode=off --no-update'
$basic=Invoke-Engine portable '--precompile main.dnh'
if($basic -notmatch 'compiled=1 loaded=0 failures=0'){throw $basic}
if ((Get-Item -LiteralPath $key).Length -le 32) { throw 'Missing protected native key' }
$first=Invoke-Engine auto '--headless --mute=1 --frames 6 --profile --jit=async'
if($first -notmatch 'loaded=1 compiled=0'){throw $first}
$build=Invoke-Engine prepare '--precompile . --simd=avx2'
if($build -notmatch 'scripts=1 shaders=1 .*compiled=1 loaded=1 failures=0'){throw $build}
$progress=Invoke-Engine progress '--precompile main.dnh --progress --simd=auto'
$updates=@([regex]::Matches($progress,'(?m)^precompile progress done=(\d+) total=(\d+) scripts=(\d+) shaders=(\d+) fragments=(\d+) failures=(\d+) file=.*$'))
if(!$updates.Count){throw "missing precompile progress $progress"}
if($progress -notmatch '(?m) file=main\.dnh\r?$' -or $progress -match ' file=([A-Za-z]:|/|.*\\)'){
    throw "expected relative precompile path $progress"
}
$lastDone=0
foreach($item in $updates){$done=[int]$item.Groups[1].Value;if($done -lt $lastDone){throw "non-monotonic progress $progress"};$lastDone=$done}
if([int]$updates[-1].Groups[1].Value -ne [int]$updates[-1].Groups[2].Value){throw "incomplete progress $progress"}
foreach($cache in @(Get-ChildItem "$dir/dnc_cache/script" -File -Filter '*.ir') + @(Get-ChildItem "$dir/dnc_cache/script" -File -Filter '*.sse2')){
    $bytes=[IO.File]::ReadAllBytes($cache.FullName)
    [BitConverter]::GetBytes([UInt64]24).CopyTo($bytes,8)
    [IO.File]::WriteAllBytes($cache.FullName,$bytes)
}
$stale=Invoke-Engine stale-generation '--precompile main.dnh --simd=avx2'
foreach($cache in @(Get-ChildItem "$dir/dnc_cache/script" -File -Filter '*.ir') + @(Get-ChildItem "$dir/dnc_cache/script" -File -Filter '*.sse2')){
    if([BitConverter]::ToUInt64([IO.File]::ReadAllBytes($cache.FullName),8) -ne 25){throw "stale script cache remained $($cache.Name) $stale"}
}
# Cache header revision in shader_cache.cpp, independent of the effect wrapper.
$shaderGeneration=[UInt64]7
if(!(Test-Path "$dir/dnc_cache/shader/spv-*.bin")){throw 'SPIR-V cache absent'}
foreach($cache in Get-ChildItem "$dir/dnc_cache/shader" -File -Filter '*.bin'){
    $bytes=[IO.File]::ReadAllBytes($cache.FullName)
    [BitConverter]::GetBytes([UInt64]($shaderGeneration-1)).CopyTo($bytes,8)
    [IO.File]::WriteAllBytes($cache.FullName,$bytes)
}
$shaderStale=Invoke-Engine stale-shader '--precompile . --simd=avx2'
foreach($cache in Get-ChildItem "$dir/dnc_cache/shader" -File -Filter '*.bin'){
    if([BitConverter]::ToUInt64([IO.File]::ReadAllBytes($cache.FullName),8) -ne $shaderGeneration){throw "stale shader cache remained $($cache.Name) $shaderStale"}
}
foreach($mode in 'sync','async','off'){
    $out=Invoke-Engine $mode "--headless --mute=1 --frames 6 --profile --simd=sse2 --jit=$mode"
    if($out -notmatch 'cache_hits=1 programs=1' -or $out -notmatch 'state=running'){throw $out}
    if($mode -ne 'off' -and $out -notmatch 'native entries=[1-9]\d* turns=\d+ loaded=1 compiled=0'){throw $out}
    if($mode -eq 'off' -and $out -notmatch 'native entries=0 turns=0 loaded=0 compiled=0'){throw $out}
}
# Valid dependency manifest with a damaged IR must re-expand the original
# UTF-16 include rather than parsing the root alone or accepting stale code.
$ir=@(Get-ChildItem "$dir/dnc_cache/script" -File -Filter '*.ir')
if(!$ir.Count){throw 'IR not found'}
foreach($file in $ir){ [IO.File]::WriteAllBytes($file.FullName,[byte[]](1,2,3)) }
$recovered=Invoke-Engine recover '--headless --mute=1 --frames 6 --profile --jit=async'
if($recovered -notmatch 'cache_hits=0 programs=1' -or $recovered -notmatch 'state=running'){throw $recovered}
$warm=Invoke-Engine repeat '--precompile main.dnh --simd=avx2'
if($warm -notmatch 'compiled=0 loaded=2'){throw $warm}
foreach ($case in 'damaged','missing') {
    $hash = (Get-FileHash -LiteralPath $key).Hash
    if ($case -eq 'damaged') {
        $blob = [IO.File]::ReadAllBytes($key)
        $blob[-1] = $blob[-1] -bxor 1
        [IO.File]::WriteAllBytes($key, $blob)
    } else {
        Remove-Item -LiteralPath $key
    }
    $rebuild = Invoke-Engine "$case-rebuild" '--precompile main.dnh --simd=avx2'
    if ($rebuild -notmatch 'compiled=2 loaded=0 failures=0' -or (Get-FileHash $key).Hash -eq $hash) { throw $rebuild }
    $again = Invoke-Engine "$case-reuse" '--precompile main.dnh --simd=avx2'
    if ($again -notmatch 'compiled=0 loaded=2 failures=0') { throw $again }
}
if (Test-Path "$env:LOCALAPPDATA/*/native-v1.key") { throw 'Unexpected user profile key' }
Add-Content "$dir/helper.dnh" '// changes dependency digest' -Encoding unicode
$changed=Invoke-Engine invalidated '--precompile main.dnh --simd=avx2'
if($changed -notmatch 'compiled=2 loaded=0'){throw $changed}
"offline cache, cold process, restart, task turns and include invalidation passed in $dir"

# Exercise the same background worker as both dnc_config.exe buttons, from a different cwd.
Copy-Item (Join-Path (Split-Path $Exe) 'dnc_config.exe') -Destination $dir
# Pin the isolated fixture's language before checking localized status strings.
$language = Start-Process -FilePath "$dir/dnc_config.exe" -ArgumentList '--ui_language=en' -WorkingDirectory $dir -WindowStyle Hidden -Wait -PassThru
if ($language.ExitCode) { throw 'Could not set the fixture language' }
function Invoke-Cache([string]$flag) {
    $p=Start-Process "$dir/dnc_config.exe" -ArgumentList $flag -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput "$dir/config.out" -RedirectStandardError "$dir/config.err"
    $status=Get-Content "$dir/config.out" -Raw -Encoding utf8
    if ($p.ExitCode -or $status -notmatch '^cache ok=1\r?\n') { throw "$flag failed $status" }
    if ($flag -eq '--precompile-cache' -and $status -notmatch 'Precompile complete.*Scripts 1  Shaders 1  Native images \d+  Skipped fragments \d+') { throw $status }
    $status.Trim()
}
Set-Content "$dir/invalid.DaT" 'not an archive' -Encoding ascii
$mixed = Invoke-Engine mixed '--precompile invalid.DaT' 1
if ($mixed -notmatch 'cannot open archive') { throw $mixed }
Remove-Item -LiteralPath "$dir/invalid.DaT"
foreach($name in 'config.dat','save.dat','test_replay1.dat'){Set-Content "$dir/$name" $name -Encoding ascii}
$original=@(Get-FileHash "$dir/*.dnh","$dir/*.dat","$dir/*.fx","$dir/th_dnh.def")
$null = New-Item -ItemType Directory -Path "$dir/dnc_script_cache","$dir/dnc_shader_cache"
Set-Content "$dir/dnc_script_cache/123.ir" 'old'
Set-Content "$dir/dnc_script_cache/keep.ir" 'keep'
Set-Content "$dir/dnc_shader_cache/dxbc-0123456789abcdef.bin" 'old'
Invoke-Cache '--clear-cache'
if ((Test-Path "$dir/dnc_cache") -or (Test-Path "$dir/dnc_shader_cache") -or
    (Test-Path "$dir/dnc_script_cache/123.ir") -or !(Test-Path "$dir/dnc_script_cache/keep.ir")) {
    throw 'Cache cleanup did not respect the whitelist'
}
Invoke-Cache '--clear-cache'
$outside = (New-Item -ItemType Directory -Path "$dir/other/script" -Force).FullName
Set-Content "$outside/native.key" 'keep'
$link = New-Item -ItemType Junction -Path "$dir/dnc_cache" -Target (Split-Path $outside)
try {
    $proc = Start-Process "$dir/dnc_config.exe" -ArgumentList '--clear-cache' -WindowStyle Hidden -Wait -PassThru
    if (!$proc.ExitCode -or !(Test-Path "$outside/native.key")) { throw 'Unsafe cache root' }
} finally {
    $link.Delete()
}
Invoke-Cache '--precompile-cache'
if(!(Test-Path "$dir/dnc_cache/script/*.sse2") -or !(Test-Path "$dir/dnc_cache/shader/dxbc-*.bin")){throw 'missing cache'}
$first=Invoke-Engine 'config-first' '--headless --mute=1 --frames 6 --profile'
if($first -notmatch 'loaded=1 compiled=0'){throw $first}
$helper=Get-Content "$dir/helper.dnh" -Raw -Encoding unicode
$stamp=(Get-Item "$dir/helper.dnh").LastWriteTimeUtc
Set-Content "$dir/helper.dnh" ($helper.Replace('changes dependency digest','changed dependency digest')) -Encoding unicode -NoNewline
(Get-Item "$dir/helper.dnh").LastWriteTimeUtc=$stamp
$miss=Invoke-Engine 'same-size-change' '--headless --mute=1 --frames 6 --profile --jit=sync'
if($miss -notmatch 'cache_hits=0 programs=1' -or $miss -notmatch 'loaded=0 compiled=[1-9]'){throw $miss}
Set-Content "$dir/helper.dnh" $helper -Encoding unicode -NoNewline
Set-Content "$dir/dnc_cache/script/keep.dat" 'unrelated'
Invoke-Cache '--clear-cache'
if((Test-Path $key) -or !(Test-Path "$dir/dnc_cache/script/keep.dat") -or (Test-Path "$dir/dnc_cache/script/*.ir")){throw 'clear filter'}
foreach($f in $original){if((Get-FileHash $f.Path).Hash -ne $f.Hash){throw "changed $($f.Path)"}}
'config cache actions preserved assets and saves'

Set-Content "$dir/draft.dnh" -Encoding utf8 -Value @'
//#東方弾幕風[Package]
@Initialize { MissingDraftFunction(); }
@MainLoop { yield; }
'@
$batch=Invoke-Engine draft_batch '--precompile . --simd=auto'
if($batch -notmatch 'scripts=1 shaders=1 fragments=2 warnings=1 .*failures=0' -or
   (Get-Content "$dir/draft_batch.err" -Raw) -notmatch 'precompile warning: .*draft\.dnh \| fragment \| .+'){throw $batch}
Rename-Item -LiteralPath "$dir/dnc.exe" -NewName 'th_dnh.exe'
try { Invoke-Cache '--precompile-cache' }
finally { Rename-Item -LiteralPath "$dir/th_dnh.exe" -NewName 'dnc.exe' }
if((Get-Content "$dir/config.out" -Raw) -notmatch 'Precompile complete \(warnings: 1\)'){throw 'missing warning count'}
$single=Invoke-Engine draft_single '--precompile draft.dnh' 1
if($single -notmatch 'failures=1' -or $single -notmatch 'precompile error: .*draft\.dnh \| script \| .*MissingDraftFunction'){throw $single}
Remove-Item -LiteralPath "$dir/draft.dnh"
Invoke-Cache '--clear-cache'
Set-Content "$dir/broken.dnh" -Encoding utf8 -Value @'
#TouhouDanmakufu[Package]
@Initialize { MissingDeclaredFunction(); }
'@
$failure=Invoke-Engine broken_batch '--precompile . --simd=auto' 1
if($failure -notmatch 'scripts=1 shaders=1 fragments=1 warnings=0 .*compiled=[1-9]\d* loaded=0 failures=1' -or
   $failure -notmatch 'precompile error: .*broken\.dnh \| script \| MissingDeclaredFunction is not defined' -or
   $failure -notmatch 'MissingDeclaredFunctionは未定義の識別子です' -or
   !(Test-Path "$dir/dnc_cache/script/*.sse2")){throw $failure}
$p=Start-Process "$dir/dnc_config.exe" -ArgumentList '--precompile-cache' -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput "$dir/failure.out" -RedirectStandardError "$dir/failure.err"
$reason=Get-Content "$dir/failure.err" -Raw -Encoding utf8
$status=Get-Content "$dir/failure.out" -Raw -Encoding utf8
if($p.ExitCode -ne 1 -or $status -notmatch '^cache ok=0\r?\nPrecompile partially failed  Scripts 1  Shaders 1  Native images \d+  Failures 1  First: broken\.dnh \(MissingDeclaredFunction is not defined' -or
   $reason -notmatch 'precompile error: .*broken\.dnh \| script \| MissingDeclaredFunction is not defined'){throw "cache failure details missing $status $reason"}
$status.Trim()
Set-Content "$dir/bad.fx" 'technique T { pass P { PixelShader=compile ps_3_0 missing(); } }' -Encoding ascii
$multiple=Invoke-Engine multiple '--precompile .' 1
if($multiple -notmatch 'scripts=1 shaders=1 .*failures=2' -or $multiple -notmatch 'precompile error: .*bad\.fx \| shader \|'){throw $multiple}
$empty=(New-Item -ItemType Directory "$dir/empty").FullName
Copy-Item "$dir/helper.dnh" $empty
$none=Invoke-Engine empty '--precompile empty' 1
if($none -notmatch 'scripts=0 shaders=0 fragments=1 warnings=0 .*failures=0'){throw $none}
'directory drafts, single errors, partial cache, invalid shader and empty scan passed'

# Only the first deletion stops a shared voice. Surviving aliases can replay it.
Copy-Item -LiteralPath "$PSScriptRoot/sustain.ogg" -Destination $dir
Set-Content "$dir/th_dnh.def" 'package.script.main=sound_lifetime.dnh' -Encoding ascii
Set-Content "$dir/sound_lifetime.dnh" -Encoding ascii -Value @'
#TouhouDanmakufu[Package]
let path=GetCurrentScriptDirectory() ~ "sustain.ogg";
let n=0;
let current;
let other;
let temporary;
@Initialize {
  assert(LoadSound(path),"preload");
  let old=ObjSound_Create();
  assert(ObjSound_Load(old,path),"first load");
  ObjSound_Play(old);
  Obj_Delete(old);
  current=ObjSound_Create();
  assert(ObjSound_Load(current,path),"same frame load");
  ObjSound_Play(current);
}
@MainLoop {
  n++;
  if(n==3){
    assert(ObjSound_IsPlaying(current),"same frame replacement stopped");
    other=ObjSound_Create();
    assert(ObjSound_Load(other,path),"overlapping load");
    temporary=ObjSound_Create();
    assert(ObjSound_Load(temporary,path),"temporary shared load");
    ObjSound_Play(other);
  }
  if(n==5){
    assert(ObjSound_IsPlaying(current) && ObjSound_IsPlaying(other),"both must play");
    Obj_Delete(current);
    assert(!ObjSound_IsPlaying(other),"shared voice not stopped immediately");
    ObjSound_Play(other);
  }
  if(n==7){
    assert(ObjSound_IsPlaying(other),"surviving binding could not replay");
    Obj_Delete(temporary);
    assert(ObjSound_IsPlaying(other),"repeated deletion interrupted playback");
    Obj_Delete(other);
  }
  if(n==9){PlayBGM(path,0,0);}
  if(n==11){
    RemoveSound(path);
    assert(LoadSound(path),"fresh preload");
    PlayBGM(path,0,0);
  }
  yield;
}
'@
$sound=Invoke-Engine sound_lifetime '--headless --mute=1 --frames 14'
if($sound -notmatch 'state=running' -or $sound -notmatch 'audio_voices_created=3 audio_voices_played=4\b'){throw $sound}
'same-frame replacement, shared replay, repeated deletion and fresh preload passed'
# Startup and offline compilation must select the same profile, including its line mapping.
Set-Content "$dir/th_dnh.def" "package.script.main=main.dnh`nstandard.fps=60" -Encoding ascii
Set-Content "$dir/main.dnh" @'
#TouhouDanmakufu[Package]
#Title["Profile cache fixture"]
int ticks = 0;
let text = "one
two";
@MainLoop { ticks++; yield; }
'@ -Encoding utf8
$null=Invoke-Engine classic-reject '--precompile main.dnh --game-mode=woo' 1
$null=Invoke-Engine bad-profile '--precompile main.dnh --game-mode=bad' 1
$null=Invoke-Engine bad-offset '--headless --mute=1 --legacy-multiline-string-line-offset=bad' 1
$null=Invoke-Engine detected '--precompile main.dnh --simd=avx2'
$detected=Invoke-Engine sx-hit '--headless --mute=1 --frames 4 --profile --game-mode=ph3sx'
if($detected -notmatch 'cache_hits=1 programs=1' -or $detected -notmatch 'state=running'){throw $detected}
$override=Invoke-Engine override-miss '--headless --mute=1 --frames 4 --profile --legacy-multiline-string-line-offset=on'
if($override -notmatch 'cache_hits=0 programs=1' -or $override -notmatch 'state=running'){throw $override}
$null=Invoke-Engine zlabel '--precompile main.dnh --game-mode=zlabel --legacy-multiline-string-line-offset=on --simd=avx2'
$label=Invoke-Engine label-hit '--headless --mute=1 --frames 4 --profile --legacy-multiline-string-line-offset=on --game-mode=zlabel'
if($label -notmatch 'cache_hits=1 programs=1' -or $label -notmatch 'state=running'){throw $label}
'detected and explicit profiles share matching caches and isolate multiline overrides'
$null = New-Item -ItemType Directory "$dir/script"
Copy-Item -LiteralPath "$dir/main.dnh" -Destination "$dir/script/main.dnh"
Set-Content "$dir/th_dnh.def" "standard.fps=60" -Encoding ascii
Set-Content "$dir/menu.keys" @('4 OK','8 OK','12 OK') -Encoding ascii
$menu=Invoke-Engine menu '--headless --mute=1 --game-mode=ph3sx --menu-only --keys menu.keys --frames 24 --profile'
if($menu -notmatch 'headless frames=24 scene=[0-9]+ .*state=running' -or $menu -notmatch 'programs=1\b'){throw $menu}
'package selected through the built-in script browser'
& "$PSScriptRoot/finish-fixture.ps1" -Root (Get-Location).Path -Directory $dir
