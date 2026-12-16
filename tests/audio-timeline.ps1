# Run after a Release build. -Hardware also needs the dnh_asset_audit target and an XAudio2 endpoint.
param([switch]$Hardware)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$build = Join-Path $root 'build'
$work = (New-Item -ItemType Directory -Path (Join-Path $build ('audio-' + [guid]::NewGuid()))).FullName
$exe = Join-Path $build 'bin/dnh_woo2.exe'
$previous = $env:DNH_AUDIO_TRACE
function Test-GameAudio([string]$name, [string]$keys, [string]$options, [string]$state, [int]$played, [int]$shots) {
    $game = if ($name -eq 'hsob') { 'hsob' } else { 'dlw' }
    $dir = Join-Path $work $game
    $sound = if ($game -eq 'hsob') { 'se_plst00.ogg' } else { 'se_plst00.wav' }
    $log = Join-Path $work "$name.log"
    Copy-Item -LiteralPath "$root/tools/$keys.keys" -Destination "$dir/input.keys" -Force
    $run = Start-Process -FilePath "$dir/dnh_woo2.exe" -WorkingDirectory $dir -WindowStyle Hidden -Wait -PassThru -ArgumentList "--headless --keys input.keys $options" -RedirectStandardOutput $log -RedirectStandardError "$work/$name.err"
    $lines = Get-Content -LiteralPath $log
    $summary = $lines | Where-Object { $_.StartsWith('headless frames=') }
    if ($run.ExitCode -or !$summary -or ($summary -replace ' elapsed_ms=\d+', '') -ne $state) {
        throw "$name unexpected exit or state in $log ($summary)"
    }
    $calls = @($lines | Where-Object { $_.StartsWith('audio_event ') })
    $main = @($calls | Where-Object { $_.EndsWith(" file=$sound") })
    if ($calls.Count -ne $played -or $main.Count -ne $shots -or ($calls -match ' started=0 ') -or
        ($main -notmatch ' local=1 started=1 ')) { throw "Unexpected audio events in $log" }
    if ($game -eq 'hsob') {
        # Main shot fires once every six frames while firing is allowed. The first stage frame is app frame 890.
        for ($i = 0; $i -lt $main.Count; ++$i) {
            $frame = 1011 + 6 * $i
            if (!$main[$i].StartsWith("audio_event frame=$frame ")) { throw "Missing shot at $frame in $log" }
        }
    }
    Write-Output "$name $sound starts=$shots $summary"
}

try {
    $env:DNH_AUDIO_TRACE = '1'
    foreach ($game in 'hsob','dlw') {
        $dir = (New-Item -ItemType Directory -Path "$work/$game").FullName
        Copy-Item -LiteralPath $exe, "$root/playtest/$game/th_dnh.def", "$root/playtest/$game/config.dat" -Destination $dir
    }
    $package = (New-Item -ItemType Directory -Path "$work/hsob/script/th_hsob" -Force).FullName
    Get-ChildItem -LiteralPath "$root/playtest/hsob/script/th_hsob" | Where-Object Name -ne 'data' | Copy-Item -Recurse -Destination $package
    foreach ($item in 'script','resource','languages','replay','data','DLW.dat') {
        Copy-Item -LiteralPath "$root/playtest/dlw/$item" -Recurse -Destination "$work/dlw"
    }
    Test-GameAudio hsob hsob-scenes '--hold-shot --live-stage --stage-seed 82280055 --stage-frames 630 --frames 1800' 'headless frames=1519 scene=2 package_objects=13 script_threads=350 state=running replay=0 stage=1 stage_frames=630 score=68650 graze=0 life=2 max_shots=32 audio_voices_created=71 audio_voices_played=131 seed=82280055 input_hash=b0c0acee58299456 paused=0' 131 85
    Test-GameAudio dlw dlw-replay1 '--stage-frames 2000' 'headless frames=2882 scene=2 package_objects=17 script_threads=127 state=running replay=1 stage=4 stage_frames=2000 score=339040 graze=276 life=3 max_shots=973 audio_voices_created=282 audio_voices_played=1244 replay_file=DLW_replay1.dat seed=1318066699 input_hash=624f383f32ec0d87 paused=0' 1244 663
    Test-GameAudio stage4 dlw-stage4 '--stage-frames 2000' 'headless frames=2882 scene=2 package_objects=17 script_threads=379 state=running replay=1 stage=19 stage_frames=2000 score=1673451550 graze=10086 life=8 max_shots=465 audio_voices_created=282 audio_voices_played=1656 replay_file=DLW_replay1.dat seed=188340420 input_hash=a8431d322a568063 paused=0' 1656 514
    if ($Hardware) {
        & "$build/bin/dnh_asset_audit.exe" "$work/translated.hlsl" --shot-traces $work "$root/playtest/hsob" "$root/playtest/dlw" *> "$work/audit.log"
        if ($LASTEXITCODE) { throw "Audio hardware or asset failure in $work/audit.log" }
        Get-Content "$work/audit.log" | Where-Object { $_ -match '^XAudio2 |cumulative_errors=' }
    }
    Write-Output "Audio timelines passed in $work"
} finally {
    $env:DNH_AUDIO_TRACE = $previous
    foreach ($game in 'hsob','dlw') {
        $copy = Join-Path $work $game
        if ((Test-Path -LiteralPath $copy) -and (Resolve-Path -LiteralPath $copy).Path -eq [IO.Path]::Combine($work,$game) -and
            (Split-Path $work -Parent) -eq $build -and (Split-Path $work -Leaf) -match '^audio-[0-9a-f-]{36}$') {
            Remove-Item -LiteralPath $copy -Recurse -Force
        }
    }
}
