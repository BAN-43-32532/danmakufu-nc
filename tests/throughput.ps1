# NumericBaseline is the independent binary64 probe. Preserve historical
# x87 traces separately and verify each family before comparing times.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Baseline, [string]$ProfileBaseline, [string]$Previous, [string]$PreviousEcs,[string]$NumericBaseline,
      [ValidateSet('dlw','hsob','both')][string]$Game='both',[switch]$CheckOnly,[switch]$Hardware,[switch]$ProfileLoading)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$out=(New-Item -ItemType Directory -Path "$root/build/throughput-$([guid]::NewGuid())").FullName
Write-Output "output=$out"
$bins=@{old=(Resolve-Path $Baseline).Path; new="$root/build/bin/dnh_woo2.exe"}
if($Previous){$bins['a2']=(Resolve-Path $Previous).Path}
if($ProfileBaseline){$bins['probe']=(Resolve-Path $ProfileBaseline).Path}
if($NumericBaseline){
    $bins['reference']=(Resolve-Path $NumericBaseline).Path
    $bins['cold']=$bins['new']
}
$reference=@{}
function Measure-GameRun([string]$scene,[string]$version,[int]$trial,[string]$tier,[bool]$profile){
    if (Get-Process -Name ninja,lto1,lto-wrapper,cc1plus -ErrorAction SilentlyContinue){throw 'Build in progress'}
    $label="$scene-$version-$trial-$tier"
    $stem="$out/$label"
    $flags="--headless --simd=$tier"
    if($version -eq 'cold'){$flags+=' --no-script-cache'}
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
    $family=if($NumericBaseline -and $version -in 'old','probe','a2'){"$scene-x87"}else{$scene}
    if($reference.ContainsKey($family) -and $reference[$family] -ne $state){throw "state or image difference $label"}
    $reference[$family]=$state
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
    if($NumericBaseline){
        Measure-GameRun $scene reference 0 avx2 $false
        Measure-GameRun $scene new -1 avx2 $false
    }
    if(!$CheckOnly -and ($scene -ne 'hsob' -or $Hardware)){
        foreach($round in 1..5){
            # Rotate first place. Keep all samples, including cold starts and slow tails.
            $order=if($NumericBaseline){
                switch($round){
                    1 {'old','cold','new'}
                    2 {'cold','new','old'}
                    3 {'new','old','cold'}
                    4 {'old','new','cold'}
                    5 {'cold','old','new'}
                }
            }elseif($Previous){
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
    if(!$NumericBaseline -and ($CheckOnly -or ($scene -eq 'hsob' -and !$Hardware))){
        Measure-GameRun $scene old 0 avx2 $false
    }
    if($ProfileBaseline){Measure-GameRun $scene probe 0 avx2 $true}
    if($NumericBaseline){
        Measure-GameRun $scene old 0 avx2 $true
        Measure-GameRun $scene cold 0 avx2 $true
    }
    Measure-GameRun $scene new 0 avx2 $true
    if($ProfileLoading -and $NumericBaseline){
        $samples=@{cold=@();new=@()}
        foreach($i in 1..5){
            $versions=if($i % 2){'cold','new'}else{'new','cold'}
            foreach($version in $versions){
                $runId="load$i"
                # Negative indices keep these probes separate from uninstrumented timings.
                $trial=-1-$i
                Measure-GameRun $scene $version $trial avx2 $true
                $data=Get-Content -LiteralPath "$out/$scene-$version-$trial-avx2.err" -Raw
                if($data -notmatch 'script_preprocess=([0-9.]+) script_compile=([0-9.]+) script_cache=([0-9.]+)'){
                    throw "Missing script counters in $scene $version $runId"
                }
                $cost=[double]$Matches[1]+[double]$Matches[2]+[double]$Matches[3]
                $samples[$version]+=$cost
            }
        }
        $cold=($samples.cold|Sort-Object)[2]
        $hot=($samples.new|Sort-Object)[2]
        Write-Output "load $scene cold=$cold hot=$hot ratio=$($cold/$hot)"
    }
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
