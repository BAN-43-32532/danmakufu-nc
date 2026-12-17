# NumericBaseline is the independent binary64 probe. Preserve historical
# x87 traces separately and verify each family before comparing times.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Baseline, [string]$ProfileBaseline, [string]$Previous, [string]$PreviousEcs,[string]$NumericBaseline,
      [ValidateSet('dlw','hsob','both')][string]$Game='both',[switch]$CheckOnly,[switch]$Hardware,[switch]$ProfileLoading,[switch]$Native)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$out=(New-Item -ItemType Directory -Path "$root/build/throughput-$([guid]::NewGuid())").FullName
Write-Output "output=$out"
$bins=@{old=(Resolve-Path $Baseline).Path; new="$root/build/bin/dnh_woo2.exe"}
if($Native){
    if(!$Previous -or !$NumericBaseline){throw 'Native matrix requires -Previous (5B-1) and -NumericBaseline.'}
    $bins['prepared']=$bins['new']
    $bins['fresh']=$bins['new']
}
if($Previous){$bins['a2']=(Resolve-Path $Previous).Path}
if($ProfileBaseline){$bins['probe']=(Resolve-Path $ProfileBaseline).Path}
if($NumericBaseline){
    $bins['reference']=(Resolve-Path $NumericBaseline).Path
    $bins['cold']=$bins['new']
}
$reference=@{}
# Link immutable input files only within this run's isolated copy.
# Game saves, binaries, mutable data and caches remain private to each run.
function Copy-HSoBFixture([string]$source,[string]$target){
    foreach($name in 'th_dnh.def','config.dat','hsob-scenes.keys','dnh_woo2.exe'){
        Copy-Item -LiteralPath "$source/$name" -Destination $target
    }
    $scripts=New-Item -ItemType Directory -Path "$target/script"
    $base=(Get-Item -LiteralPath "$source/script").FullName
    foreach($item in Get-ChildItem -LiteralPath $base -Recurse){
        $dest=Join-Path $scripts.FullName ([IO.Path]::GetRelativePath($base,$item.FullName))
        if($item.Attributes -band [IO.FileAttributes]::ReparsePoint){throw "Unexpected link in $base"}
        if($item.PSIsContainer){[IO.Directory]::CreateDirectory($dest) | Out-Null}
        elseif($item.Extension -in '.png','.jpg','.bmp','.ogg','.wav','.mp3','.ttf','.otf','.dnh','.fx','.dat'){
            try {New-Item -ItemType HardLink -Path $dest -Target $item.FullName -ErrorAction Stop|Out-Null}
            catch {Copy-Item -LiteralPath $item.FullName -Destination $dest}
        } else {Copy-Item -LiteralPath $item.FullName -Destination $dest}
    }
}
$capturesByHash=@{}
function Measure-GameRun([string]$scene,[string]$version,[int]$trial,[string]$tier,[bool]$profile){
    if (Get-Process -Name ninja,lto1,lto-wrapper,cc1plus -ErrorAction SilentlyContinue){throw 'Build in progress'}
    $label="$scene-$version-$trial-$tier"
    $stem="$out/$label"
    $flags="--headless --simd=$tier"
    if($version -in 'fresh','cold'){$flags+=' --no-script-cache'}
    if($Native -and $version -in 'fresh','cold','prepared','new'){$flags+=' --jit=async'}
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
    if($version -eq 'fresh'){
        # New target directory and empty local caches for each offline build.
        $dir=(New-Item -ItemType Directory "$out/$version-$trial").FullName
        Copy-HSoBFixture $fixture $dir
    }
    if($version -eq 'prepared'){
        $dir=Join-Path $out 'prepared'
        if(!(Test-Path $dir)){
        $dir=(New-Item -ItemType Directory $dir).FullName
        Copy-HSoBFixture $fixture $dir
        $prepare=Start-Process -FilePath "$dir/dnh_woo2.exe" -WorkingDirectory $dir -WindowStyle Hidden -ArgumentList '--precompile . --simd=avx2' -PassThru -Wait -RedirectStandardOutput "$stem.prepare" -RedirectStandardError "$stem.diagnostics"
        if($prepare.ExitCode){throw "Precompile failed: $stem"}
        }
        $cacheDir=Join-Path $dir 'dnh_script_cache'
        $manifest=@(Get-ChildItem -LiteralPath $cacheDir -File | ForEach-Object { "$($_.Name) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" })
    }
    # 5B-1 and 5B-2 share filenames for include expansions but use
    # incompatible cache revisions. Keep the same canonical game paths
    # and swap only the fixture's script cache outside the timed process.
    $swap = $Native -and $version -eq 'a2'
    if ($swap) {
        if ([IO.Path]::GetFullPath($dir) -notin @("$out\dlw", "$out\hsob")) {throw 'Unexpected fixture'}
        $active = Join-Path $dir 'dnh_script_cache'
        $previousCache = Join-Path $dir 'previous-script-cache'
        $currentCache = Join-Path $dir 'current-script-cache'
        if (Test-Path -LiteralPath $active) {Rename-Item -LiteralPath $active -NewName 'current-script-cache'}
        if (Test-Path -LiteralPath $previousCache) {Rename-Item -LiteralPath $previousCache -NewName 'dnh_script_cache'}
    }
    $priorDetail=$env:DNH_PROFILE_BINDINGS
    try {
        if ($profile -and $scene -eq 'hsob' -and $version -in 'fresh','prepared') {
            $env:DNH_PROFILE_BINDINGS='1'
        }
        # Synchronous redirection can charge console I/O to the next QPC
        # interval. Drain both streams in memory and persist only after exit.
        $start=[Diagnostics.ProcessStartInfo]::new("$dir/dnh_woo2.exe",$flags)
        $start.WorkingDirectory=$dir
        $start.UseShellExecute=$false
        $start.CreateNoWindow=$true
        $start.WindowStyle='Hidden'
        $start.RedirectStandardOutput=$start.RedirectStandardError=$true
        $start.StandardOutputEncoding=$start.StandardErrorEncoding=[Text.Encoding]::UTF8
        $child=[Diagnostics.Process]::Start($start)
        try {
            $stdout=$child.StandardOutput.ReadToEndAsync()
            $stderr=$child.StandardError.ReadToEndAsync()
            $child.WaitForExit()
            [IO.File]::WriteAllText("$stem.out",$stdout.GetAwaiter().GetResult())
            [IO.File]::WriteAllText("$stem.err",$stderr.GetAwaiter().GetResult())
            $run=[pscustomobject]@{ExitCode=$child.ExitCode}
        } finally { $child.Dispose() }
    } finally {
        $env:DNH_PROFILE_BINDINGS=$priorDetail
        if ($swap) {
            if (Test-Path -LiteralPath $active) {Rename-Item -LiteralPath $active -NewName 'previous-script-cache'}
            if (Test-Path -LiteralPath $currentCache) {Rename-Item -LiteralPath $currentCache -NewName 'dnh_script_cache'}
        }
    }
    $line=(Get-Content "$stem.out" | Where-Object {$_ -match '^headless frames='}) -join ''
    if($run.ExitCode -or $line -notmatch 'state=running' -or $line -notmatch 'elapsed_ms=(\d+)'){throw "$label exit=$($run.ExitCode) $line"}
    $ms=[int]$Matches[1]
    $state=$line -replace 'elapsed_ms=\d+',''
    if($scene -eq 'hsob'){
        if ($version -eq 'prepared') {
            $seen=@(Get-ChildItem -LiteralPath $cacheDir -File | ForEach-Object { "$($_.Name) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" })
            if (!$manifest.Count -or (Compare-Object $manifest $seen)) { throw "Cache changed on initial launch in $cacheDir" }
        }
        $warp=if($Hardware){0}else{1}
        $device=Select-String -LiteralPath "$stem.out" -Pattern "^warp backend=d3d11 adapter=(.+?) is_warp=$warp .*debug_error_count=0"
        if($line -notmatch 'frames=1069 .*stage=1 stage_frames=180 ' -or !$device){throw $label}
        $state+=$device.Matches[0].Groups[1].Value
        $files=@(Get-ChildItem $dir -Filter 'stage1*.bmp'|Sort-Object Name)
        if($files.Count -ne 14){throw 'Missing capture'}
        # Preserve every output name, share storage only after hashing the actual capture.
        foreach($file in $files){
            $sum=(Get-FileHash -LiteralPath $file.FullName).Hash
            $state+=$sum
            $dest="$stem-$($file.Name)"
            if($capturesByHash.ContainsKey($sum)){
                try {New-Item -ItemType HardLink -Path $dest -Target $capturesByHash[$sum] -ErrorAction Stop|Out-Null}
                catch {Move-Item -LiteralPath $file.FullName -Destination $dest;continue}
                Remove-Item -LiteralPath $file.FullName
            }else{
                Move-Item -LiteralPath $file.FullName -Destination $dest
                $capturesByHash[$sum]=$dest
            }
        }
        if(Test-Path "$dir/script/th_hsob/data"){Move-Item -LiteralPath "$dir/script/th_hsob/data" -Destination "$stem-data"}
    }elseif($line -notmatch 'replay=1 .*stage_frames=2000 '){throw $label}
    $family=if($NumericBaseline -and ($version -in 'old','probe' -or (!$Native -and $version -eq 'a2'))){"$scene-x87"}else{$scene}
    if($reference.ContainsKey($family) -and $reference[$family] -ne $state){throw "state or image difference $label"}
    # The full image set, stdout, manifest checks and game state have
    # already been saved outside this one-use copy. Bound cleanup to this run.
    if($version -eq 'fresh'){
        $expected=[IO.Path]::Combine($out,"$version-$trial")
        $copy=Get-Item -LiteralPath $dir
        if($copy.FullName -ne $expected -or ($copy.Attributes -band [IO.FileAttributes]::ReparsePoint)){throw 'Unexpected fixture path'}
        Remove-Item -LiteralPath $copy.FullName -Recurse -Force
    }
    if($version -eq 'prepared'){
        $save=Join-Path $dir 'script/th_hsob/data'
        if(Test-Path -LiteralPath $save){Move-Item -LiteralPath $save -Destination "$stem.data"}
    }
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
        if($Native){Measure-GameRun $scene a2 -1 avx2 $false}
        Measure-GameRun $scene new -1 avx2 $false
    }
    if(!$CheckOnly -and ($scene -ne 'hsob' -or $Hardware)){
        foreach($round in 1..5){
            # Rotate first place. Keep all samples, including cold starts and slow tails.
            $order=if($Native){
                $set=@('old','a2','cold','new')
                if($scene -eq 'hsob'){$set+=@('prepared','fresh')}
                for($slot=0;$slot -lt $set.Count;$slot++){$set[($slot+$round-1)%$set.Count]}
            }elseif($NumericBaseline){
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
    if($Native){
        Measure-GameRun $scene a2 0 avx2 $true
        if($scene -eq 'hsob'){Measure-GameRun $scene prepared 0 avx2 $true;Measure-GameRun $scene fresh 0 avx2 $true}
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
