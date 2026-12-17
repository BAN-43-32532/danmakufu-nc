#Requires -Version 7.2
param([Parameter(Mandatory)][string]$Exe)
$ErrorActionPreference='Stop'
$dir=(New-Item -ItemType Directory "jit-package-$([guid]::NewGuid())").FullName
Copy-Item -LiteralPath $Exe -Destination "$dir/dnh_woo2.exe"
function Invoke-Engine([string]$Label,[string]$Flags,[int]$Expected=0){
    $run=Start-Process -FilePath "$dir/dnh_woo2.exe" -ArgumentList $Flags -WindowStyle Hidden -WorkingDirectory $dir -PassThru -Wait -RedirectStandardOutput "$dir/$Label.out" -RedirectStandardError "$dir/$Label.err"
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
$basic=Invoke-Engine portable '--precompile main.dnh'
if($basic -notmatch 'compiled=1 loaded=0 failures=0'){throw $basic}
$first=Invoke-Engine auto '--headless --frames 6 --profile --jit=async'
if($first -notmatch 'loaded=1 compiled=0'){throw $first}
$build=Invoke-Engine prepare '--precompile . --simd=avx2'
if($build -notmatch 'scripts=1 shaders=1 .*compiled=1 loaded=1 failures=0'){throw $build}
if(!(Test-Path "$dir/dnh_shader_cache/spv-*.bin")){throw 'SPIR-V cache absent'}
foreach($mode in 'sync','async','off'){
    $out=Invoke-Engine $mode "--headless --frames 6 --profile --simd=sse2 --jit=$mode"
    if($out -notmatch 'cache_hits=1 programs=1' -or $out -notmatch 'state=running'){throw $out}
    if($mode -ne 'off' -and $out -notmatch 'native entries=[1-9]\d* turns=\d+ loaded=1 compiled=0'){throw $out}
    if($mode -eq 'off' -and $out -notmatch 'native entries=0 turns=0 loaded=0 compiled=0'){throw $out}
}
# Valid dependency manifest with a damaged IR must re-expand the original
# UTF-16 include rather than parsing the root alone or accepting stale code.
$ir=@(Get-ChildItem "$dir/dnh_script_cache" -File -Filter '*.ir')
if(!$ir.Count){throw 'IR not found'}
foreach($file in $ir){ [IO.File]::WriteAllBytes($file.FullName,[byte[]](1,2,3)) }
$recovered=Invoke-Engine recover '--headless --frames 6 --profile --jit=async'
if($recovered -notmatch 'cache_hits=0 programs=1' -or $recovered -notmatch 'state=running'){throw $recovered}
$warm=Invoke-Engine repeat '--precompile main.dnh --simd=avx2'
if($warm -notmatch 'compiled=0 loaded=2'){throw $warm}
Add-Content "$dir/helper.dnh" '// changes dependency digest' -Encoding unicode
$changed=Invoke-Engine invalidated '--precompile main.dnh --simd=avx2'
if($changed -notmatch 'compiled=2 loaded=0'){throw $changed}
"offline cache, cold process, restart, task turns and include invalidation passed in $dir"

# Exercise the same background worker as both config.exe buttons, from a different cwd.
Copy-Item (Join-Path (Split-Path $Exe) 'config.exe') -Destination $dir
function Invoke-Cache([string]$flag) {
    $p=Start-Process "$dir/config.exe" -ArgumentList $flag -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput "$dir/config.out" -RedirectStandardError "$dir/config.err"
    if ($p.ExitCode -or (Get-Content "$dir/config.out" -Raw).Trim() -ne 'cache ok=1') { throw "$flag failed" }
}
foreach($name in 'config.dat','save.dat','test_replay1.dat'){Set-Content "$dir/$name" $name -Encoding ascii}
$original=@(Get-FileHash "$dir/*.dnh","$dir/*.dat","$dir/*.fx","$dir/th_dnh.def")
Invoke-Cache '--clear-cache'
if((Test-Path "$dir/dnh_script_cache") -or (Test-Path "$dir/dnh_shader_cache")){throw 'caches left behind'}
Invoke-Cache '--precompile-cache'
if(!(Test-Path "$dir/dnh_script_cache/*.sse2") -or !(Test-Path "$dir/dnh_shader_cache/dxbc-*.bin")){throw 'missing cache'}
$first=Invoke-Engine 'config-first' '--headless --frames 6 --profile'
if($first -notmatch 'loaded=1 compiled=0'){throw $first}
$helper=Get-Content "$dir/helper.dnh" -Raw -Encoding unicode
$stamp=(Get-Item "$dir/helper.dnh").LastWriteTimeUtc
Set-Content "$dir/helper.dnh" ($helper.Replace('changes dependency digest','changed dependency digest')) -Encoding unicode -NoNewline
(Get-Item "$dir/helper.dnh").LastWriteTimeUtc=$stamp
$miss=Invoke-Engine 'same-size-change' '--headless --frames 6 --profile --jit=sync'
if($miss -notmatch 'cache_hits=0 programs=1' -or $miss -notmatch 'loaded=0 compiled=[1-9]'){throw $miss}
Set-Content "$dir/helper.dnh" $helper -Encoding unicode -NoNewline
Set-Content "$dir/dnh_script_cache/keep.dat" 'unrelated'
Invoke-Cache '--clear-cache'
if(!(Test-Path "$dir/dnh_script_cache/keep.dat") -or (Test-Path "$dir/dnh_script_cache/*.ir")){throw 'clear filter'}
foreach($f in $original){if((Get-FileHash $f.Path).Hash -ne $f.Hash){throw "changed $($f.Path)"}}
'config cache actions preserved assets and saves'
