# Build 248a50a separately, preserve its EXE, then run after the new Release build.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Baseline, [string]$ProfileBaseline, [string]$Previous, [string]$PreviousEcs,
      [ValidateSet('dlw','hsob','both')][string]$Game='both',[switch]$CheckOnly,[switch]$Hardware)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$out=(New-Item -ItemType Directory -Path "$root/build/throughput-$([guid]::NewGuid())").FullName
Write-Output "output=$out"
$bins=@{old=(Resolve-Path $Baseline).Path; new="$root/build/bin/dnh_woo2.exe"}
if($Previous){$bins['a2']=(Resolve-Path $Previous).Path}
if($ProfileBaseline){$bins['probe']=(Resolve-Path $ProfileBaseline).Path}
$reference=@{}
function Measure-GameRun([string]$scene,[string]$version,[int]$trial,[string]$tier,[bool]$profile){
    if (Get-Process -Name ninja,lto1,lto-wrapper,cc1plus -ErrorAction SilentlyContinue){throw 'Build in progress'}
    $label="$scene-$version-$trial-$tier"
    $stem="$out/$label"
    $flags="--headless --simd=$tier"
    if($profile){$flags+=' --profile'}
    if($scene -eq 'hsob'){
        $dir=$fixture
        $flags+=' --warp-render --backend=d3d11 --keys hsob-scenes.keys --live-stage --hold-shot --stage-seed 12345 --stage-frames 180 --frames 1800 --warp-scale 1 --dump-frame stage1.bmp'
        if($Hardware){$flags+=' --gpu=high_performance'}
        foreach($frame in 337,436,474,583,587,591,705,733,754,798,843,858,878){$flags+=" --capture-frame $frame"}
    }else{
        $dir="$out/dlw"
        $flags+=" --keys $scene.keys --stage-frames 2000"
    }
    Copy-Item -LiteralPath $bins[$version] -Destination "$dir/dnh_woo2.exe" -Force
    $run=Start-Process -FilePath "$dir/dnh_woo2.exe" -WorkingDirectory $dir -WindowStyle Hidden -ArgumentList $flags -PassThru -Wait -RedirectStandardOutput "$stem.out" -RedirectStandardError "$stem.err"
    $line=(Get-Content "$stem.out" | Where-Object {$_ -match '^headless frames='}) -join ''
    if($run.ExitCode -or $line -notmatch 'state=running' -or $line -notmatch 'elapsed_ms=(\d+)'){throw "$label exit=$($run.ExitCode) $line"}
    $ms=[int]$Matches[1]
    $state=$line -replace 'elapsed_ms=\d+',''
    if($scene -eq 'hsob'){
        $warp=if($Hardware){0}else{1}
        $device=Select-String -LiteralPath "$stem.out" -Pattern "^warp backend=d3d11 adapter=(.+?) is_warp=$warp .*debug_error_count=0"
        if($line -notmatch 'frames=1069 .*stage=1 stage_frames=180 ' -or !$device){throw $label}
        $state+=$device.Matches[0].Groups[1].Value
        $files=@(Get-ChildItem $dir -Filter 'stage1*.bmp'|Sort-Object Name)
        if($files.Count -ne 14){throw 'Missing capture'}
        $state+=($files|Get-FileHash).Hash -join ''
        foreach($file in $files){Move-Item -LiteralPath $file.FullName -Destination "$stem-$($file.Name)"}
        if(Test-Path "$dir/script/th_hsob/data"){Move-Item -LiteralPath "$dir/script/th_hsob/data" -Destination "$stem-data"}
    }elseif($line -notmatch 'replay=1 .*stage_frames=2000 '){throw $label}
    if($reference.ContainsKey($scene) -and $reference[$scene] -ne $state){throw "state or image difference $label"}
    $reference[$scene]=$state
    Write-Output "$label ms=$ms"
    if($profile){Get-Content "$stem.err"|Select-String '^profile ' |ForEach-Object {$_.Line}}
}
$scenes=@()
if($Game -ne 'hsob'){
    $dlw=(New-Item -ItemType Directory "$out/dlw").FullName
    foreach($file in 'th_dnh.def','config.dat','script','data','resource','languages','replay','DLW.dat'){
        Copy-Item -LiteralPath "$root/playtest/dlw/$file" -Destination $dlw -Recurse
    }
    $scenes+='dlw-replay1','dlw-stage4'
    foreach($scene in $scenes){Copy-Item -LiteralPath "$root/tools/$scene.keys" -Destination $dlw}
}
if($Game -ne 'dlw'){
    $fixture=(New-Item -ItemType Directory "$out/hsob").FullName
    $src="$root/playtest/hsob"
    Copy-Item -LiteralPath "$src/th_dnh.def","$src/config.dat","$root/tools/hsob-scenes.keys" -Destination $fixture
    $package=(New-Item -ItemType Directory "$fixture/script/th_hsob" -Force).FullName
    Get-ChildItem -LiteralPath "$src/script/th_hsob" | Where-Object Name -ne 'data' | Copy-Item -Recurse -Destination $package
    $scenes+='hsob'
}
foreach($scene in $scenes){
    if(!$CheckOnly -and ($scene -ne 'hsob' -or $Hardware)){
        foreach($round in 1..5){
            # Rotate first place. Keep all samples, including cold starts and slow tails.
            $order=if($Previous){
                switch($round){
                    1 {'old','a2','new'}
                    2 {'a2','new','old'}
                    3 {'new','old','a2'}
                    4 {'old','new','a2'}
                    5 {'a2','old','new'}
                }
            }elseif($round%2){'old','new'}else{'new','old'}
            foreach($version in $order){Measure-GameRun $scene $version $round avx2 $false}
        }
    }
    if($CheckOnly -or ($scene -eq 'hsob' -and !$Hardware)){
        Measure-GameRun $scene old 0 avx2 $false
    }
    if($ProfileBaseline){Measure-GameRun $scene probe 0 avx2 $true}
    Measure-GameRun $scene new 0 avx2 $true
    if($scene -ne 'hsob'){
        foreach($tier in 'scalar','sse2'){Measure-GameRun $scene new 0 $tier $false}
    }
}

if($PreviousEcs -and !$CheckOnly){
    # The archived ECS test already runs the independent 248a50a scalar reference.
    $bench=@{a2=(Resolve-Path $PreviousEcs).Path;new="$root/build/bin/dnh_ecs_test.exe"}
    foreach($trial in 1..5){
        $order=if($trial%2){'a2','new'}else{'new','a2'}
        foreach($version in $order){
            if(Get-Process -Name ninja,lto1,lto-wrapper,cc1plus -ErrorAction SilentlyContinue){throw 'Build in progress'}
            $file="$out/density-$version-$trial.txt"
            & $bench[$version] --bench > $file
            if($LASTEXITCODE){throw "failed $file"}
            Get-Content $file | Where-Object {$_ -match '^(density|motion|parallel) '} |
                ForEach-Object { Write-Output "$version-$trial $_" }
        }
    }
}
