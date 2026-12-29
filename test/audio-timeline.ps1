# Run after a Release build. -Hardware also needs the dnc_asset_audit target and an XAudio2 endpoint.
param([switch]$Hardware)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$build = Join-Path $root 'build'
$work = (New-Item -ItemType Directory -Path (Join-Path $build ('audio-' + [guid]::NewGuid()))).FullName
$exe = Join-Path $build 'bin/dnc.exe'
$previous = $env:DNC_AUDIO_TRACE
. "$PSScriptRoot/reference.ps1"
$references = @{}
function Test-GameAudio([string]$name, [string]$keys, [string]$options, [string]$state, [int]$played, [int]$shots) {
    $game = if ($name -eq 'hsob') { 'hsob' } else { 'dlw' }
    $entry = $references[$game]
    if ($entry) {
        $fixture = $entry.audio[$name]
        $state = $fixture.state
        $played = $fixture.events
        $shots = $fixture.shots
    }
    $dir = Join-Path $work $game
    $sound = if ($game -eq 'hsob') { 'se_plst00.ogg' } else { 'se_plst00.wav' }
    $log = Join-Path $work "$name.log"
    Copy-Item -LiteralPath "$root/tool/$keys.keys" -Destination "$dir/input.keys" -Force
    $run = Start-Process -FilePath "$dir/dnc.exe" -WorkingDirectory $dir -WindowStyle Hidden -Wait -PassThru -ArgumentList "--headless --mute=1 --keys input.keys $options" -RedirectStandardOutput $log -RedirectStandardError "$work/$name.err"
    $lines = Get-Content -LiteralPath $log
    $summary = $lines | Where-Object { $_.StartsWith('headless frames=') }
    if ($run.ExitCode -or !$summary -or ($summary -replace ' elapsed_ms=\d+', '') -ne $state) {
        throw "$name unexpected exit or state in $log ($summary)"
    }
    $calls = @($lines | Where-Object { $_.StartsWith('audio_event ') })
    # Complete event streams captured from the unmodified f9e5b83 Release binary.
    $hashes = @{
        hsob = '3085b52e266aa171a6205c377cfbd8c85698907c49ed09a4f95a01f8a9bfe5b4'
        dlw = '2a3d6bab42b81bfb9ca43bc34affd62786a1b507e4748f1ee28d4b88ce27add0'
        stage4 = 'f21fd32ab6f131c18b8735c9b073a6d1458009b8bdca13bed9a5dcbbfaf507db'
    }
    if ($entry) { $hashes[$name] = $fixture.digest }
    $bytes = [Text.Encoding]::UTF8.GetBytes(($calls -join "`n"))
    if ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)) -ne $hashes[$name]) {
        throw "Audio event digest mismatch in $log"
    }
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
    $env:DNC_AUDIO_TRACE = '1'
    foreach ($game in 'hsob','dlw') {
        $dir = (New-Item -ItemType Directory -Path "$work/$game").FullName
        Copy-Item -LiteralPath $exe -Destination $dir
        $options = if ($game -eq 'hsob') { '--clean' } else { '--replay' }
        python -B "$PSScriptRoot/playtest.py" "$root/playtest/$game" $dir $options
        if ($LASTEXITCODE) { throw "Cannot stage $game resources" }
        $references[$game] = Get-PlaytestReference $game $dir
    }
    Test-GameAudio hsob hsob-scene '--hold-shot --live-stage --stage-seed 82280055 --stage-frames 630 --frames 1800' 'headless frames=1519 scene=2 package_objects=13 script_threads=335 state=running replay=0 stage=1 stage_frames=630 score=68200 graze=0 life=2 max_shots=32 audio_voices_created=71 audio_voices_played=129 seed=82280055 input_hash=b0c0acee58299456 paused=0' 129 85
    Test-GameAudio dlw dlw-replay1 '--stage-frames 2000' 'headless frames=2882 scene=2 package_objects=17 script_threads=127 state=running replay=1 stage=4 stage_frames=2000 score=339040 graze=276 life=3 max_shots=973 audio_voices_created=282 audio_voices_played=1244 replay_file=DLW_replay1.dat seed=1318066699 input_hash=624f383f32ec0d87 paused=0' 1244 663
    Test-GameAudio stage4 dlw-stage4 '--stage-frames 2000' 'headless frames=2882 scene=2 package_objects=17 script_threads=379 state=running replay=1 stage=19 stage_frames=2000 score=1673451540 graze=10086 life=8 max_shots=465 audio_voices_created=282 audio_voices_played=1655 replay_file=DLW_replay1.dat seed=188340420 input_hash=a8431d322a568063 paused=0' 1655 514
    if ($Hardware) {
        $stageCount = if ($references.dlw) { $references.dlw.audio.stage4.shots } else { 514 }
        & "$build/bin/dnc_asset_audit.exe" "$work/translated.hlsl" --shot-traces $work --stage-shots $stageCount "$root/playtest/hsob" "$root/playtest/dlw" *> "$work/audit.log"
        if ($LASTEXITCODE) { throw "Audio hardware or asset failure in $work/audit.log" }
        Get-Content "$work/audit.log" | Where-Object { $_ -match '^XAudio2 |cumulative_errors=' }
    }
    Write-Output "Audio timelines passed in $work"
} finally {
    $env:DNC_AUDIO_TRACE = $previous
    foreach ($game in 'hsob','dlw') {
        $copy = Join-Path $work $game
        if ((Test-Path -LiteralPath $copy) -and (Resolve-Path -LiteralPath $copy).Path -eq [IO.Path]::Combine($work,$game) -and
            (Split-Path $work -Parent) -eq $build -and (Split-Path $work -Leaf) -match '^audio-[0-9a-f-]{36}$') {
            Remove-Item -LiteralPath $copy -Recurse -Force
        }
    }
}
