#Requires -Version 7.2
# Run from the repo with the second, independently archived replay supplied by the caller.
# Every game write goes to a new build/ fixture. The archived inputs are read-only.
[CmdletBinding(DefaultParameterSetName='Run')]
param(
    [Parameter(Mandatory,ParameterSetName='Run')][string]$Replay2,
    [Parameter(Mandatory,ParameterSetName='Verify')][string]$Results
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$run=$PSCmdlet.ParameterSetName -eq 'Run'
$gold=(Get-Content "$PSScriptRoot/binary64.json" -Raw | ConvertFrom-Json).dlw
if ($run) {
    $Results=(New-Item -ItemType Directory "$root/build/replays-$([guid]::NewGuid())").FullName
    "output=$Results"
    $game=New-Item -ItemType Directory "$Results/game"
    foreach ($name in 'th_dnh.def','config.dat','script','data','resource','languages','DLW.dat') {
        Copy-Item -LiteralPath "$root/playtest/dlw/$name" -Destination $game.FullName -Recurse
    }
    $replay=New-Item -ItemType Directory "$game/replay"
    Copy-Item -LiteralPath "$root/playtest/dlw/replay/DLW_replay1.dat" -Destination $replay.FullName
    Copy-Item -LiteralPath $Replay2 -Destination "$game/replay/DLW_replay2.dat"
    Copy-Item -LiteralPath "$root/build/bin/dnh_woo2.exe","$root/tools/dlw-stage4.keys" -Destination $game.FullName
    Copy-Item -LiteralPath "$root/tools/dlw-replay1.keys" -Destination "$game/first.keys"
    # Select the second slot before entering the same stage selection menu.
    (Get-Content "$game/dlw-stage4.keys") -replace '^730 SHOT$',"680 DOWN`n730 SHOT" |
        Set-Content "$game/second.keys" -Encoding ascii
}
$jobs=foreach ($mode in 'off','sync','async','warm'){
    foreach ($tier in 'avx2','scalar','sse2'){
        foreach($ref in $gold){
            $second=$ref -match 'replay_file=DLW_replay2.dat '
            $first=$ref -match 'stage=4 '
            $exit=[int]($ref -match 'paused=1$')
            $limit=if ($exit) { if ($second) {17195} else {18846} } else { [int]([regex]::Match($ref,'stage_frames=(\d+)').Groups[1].Value) }
            $slot=if ($second) {'r2-d64'} else {'orig64'}
            $key=if ($first) {'first.keys'} else {'dlw-stage4.keys'}
            $path="$Results/$mode/$tier-$slot-$key-$limit"
            if($second){$key='second.keys'}
            [pscustomobject]@{tier=$tier;mode=$mode;path=$path;key=$key;limit=$limit;expected=$exit;ref=$ref}
        }
    }
}
if ($run) {
    foreach($mode in 'off','sync','async','warm'){New-Item -ItemType Directory "$Results/$mode" | Out-Null}
    # One private pathname per input/ISA pair. Run the longest cold async case
    # first, then reuse its native image for all warm checkpoints of this pair.
    $groups=@($jobs | Group-Object tier,key | Sort-Object Count -Descending)
    $parallelism=[Math]::Min($groups.Count,[Math]::Max(1,[Environment]::ProcessorCount-1))
    $groups | ForEach-Object -Parallel {
        $ErrorActionPreference='Stop'
        $tasks=$_.Group
        $base=$using:game
        $id="$($tasks[0].tier)-$($tasks[0].key)"
        $game=New-Item -ItemType Directory "$using:Results/worker-$id"
        foreach($item in Get-ChildItem -LiteralPath $base.FullName -Recurse){
            $target=Join-Path $game.FullName ([IO.Path]::GetRelativePath($base.FullName,$item.FullName))
            if($item.Attributes -band [IO.FileAttributes]::ReparsePoint){throw 'Unexpected fixture link'}
            if($item.PSIsContainer){[IO.Directory]::CreateDirectory($target)|Out-Null}
            elseif($item.Name -eq 'DLW.dat' -or $item.Extension -in '.png','.ogg','.wav','.otf','.bmp','.jpg','.zip'){
                try {New-Item -ItemType HardLink -Path $target -Target $item.FullName -ErrorAction Stop|Out-Null}
                catch {Copy-Item -LiteralPath $item.FullName -Destination $target}
            } else {Copy-Item -LiteralPath $item.FullName -Destination $target}
        }
        # Checkpoints observe a prefix of the same deterministic trajectory.
        # Run one process per (mode, ISA, input), keeping warm after async.
        foreach($kind in 'async','warm','off','sync'){
            $cases=@($tasks|Where-Object mode -eq $kind|Sort-Object limit)
            $last=$cases[-1]
            $mode=if($kind -eq 'warm'){'async'}else{$kind}
            $flags="--headless --profile --simd=$($last.tier) --keys $($last.key) --stage-frames $($last.limit) --jit=$mode"
            if($kind -in 'sync','off'){$flags+=' --no-script-cache'}
            foreach($checkpoint in ($cases | Select-Object -SkipLast 1)){$flags+=" --checkpoint $($checkpoint.limit)"}
            $proc=Start-Process "$game/dnh_woo2.exe" -WorkingDirectory $game.FullName -WindowStyle Hidden -Wait -PassThru -ArgumentList $flags -RedirectStandardOutput "$game/$kind.out" -RedirectStandardError "$game/$kind.err"
            $lines=@(Get-Content "$game/$kind.out" | Where-Object {$_ -match '^headless frames='})
            if($proc.ExitCode -ne $last.expected -or $lines.Count -ne $cases.Count){throw "Unexpected exit or checkpoints $game/$kind"}
            for($i=0;$i -lt $cases.Count;++$i){
                $lines[$i] | Set-Content -LiteralPath "$($cases[$i].path).out"
                Copy-Item "$game/$kind.err" "$($cases[$i].path).err"
            }
        }
    } -ThrottleLimit $parallelism
    # Keep the original disassembly entry point. Only gather after all readers exit.
    $dir=New-Item -ItemType Directory "$game/dnh_script_cache"
    foreach($w in Get-ChildItem -LiteralPath $Results -Directory -Filter 'worker-*'){
        Move-Item -LiteralPath "$($w.FullName)/dnh_script_cache" -Destination (Join-Path $dir.FullName $w.Name)
    }
}
foreach ($mode in 'off','sync','async','warm') {

    foreach ($tier in 'avx2','scalar','sse2') {
        $states=foreach ($ref in $gold) {
            $second=$ref -match 'replay_file=DLW_replay2.dat '
            $first=$ref -match 'stage=4 '
            $exit=[int]($ref -match 'paused=1$')
            $limit=if ($exit) { if ($second) {17195} else {18846} } else { [int]([regex]::Match($ref,'stage_frames=(\d+)').Groups[1].Value) }
            $slot=if ($second) {'r2-d64'} else {'orig64'}
            $key=if ($first) {'first.keys'} else {'dlw-stage4.keys'}
            $path="$Results/$mode/$tier-$slot-$key-$limit"
            if (((Get-Content "$path.out" -Raw).Trim() -replace ' elapsed_ms=\d+','') -cne $ref) { throw "$path state" }
            $log=Get-Content "$path.err" -Raw
            $pattern=switch ($mode) {
                off  { 'native entries=0 turns=0 loaded=0 compiled=0 ' }
                warm { 'native entries=[1-9]\d* turns=\d+ loaded=[1-9]\d* compiled=0 ' }
                default { 'native entries=[1-9]\d* turns=\d+ loaded=0 compiled=[1-9]\d* ' }
            }
            if ($log -notmatch $pattern) { throw "$path unexpected native counters" }
            "$path.out"
        }
        Write-Output "$mode $tier $(& "$PSScriptRoot/binary64.ps1" -Dlw $states)"
    }
}

if ($run) {
    foreach ($isa in 'avx2','sse2') {
        if (!(Get-ChildItem -LiteralPath "$game/dnh_script_cache" -Recurse -File -Filter "*.$isa")) {
            throw "Missing native cache slice for $isa"
        }
    }
}

if ($run) {
    python "$root/tools/check-native.py" "$game/dnh_script_cache"
    if ($LASTEXITCODE) { throw 'Native disassembly failed' }
    $parent=(Get-Item -LiteralPath "$root/build").FullName
    $target=Get-Item -LiteralPath $Results
    if($target.Parent.FullName -cne $parent -or $target.Name -notmatch '^replays-[0-9a-f-]{36}$' -or
       ($target.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
       (Get-ChildItem -LiteralPath $target.FullName -Recurse -Force -Attributes ReparsePoint)){
        throw 'Unexpected replay cleanup path'
    }
    Remove-Item -LiteralPath $target.FullName -Recurse -Force
    '36 processes, 72 state checkpoints and both native ISA audits passed'
}
