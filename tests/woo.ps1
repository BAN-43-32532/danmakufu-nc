# Use -PackageOnly on checkouts without HSoB playtest assets.
param([string]$HSoBRoot = "$PSScriptRoot/../playtest/hsob", [switch]$PackageOnly, [switch]$HSoB1xOnly, [switch]$Integrated, [ValidateSet('auto','scalar','sse2','sse41','avx2','avx512')][string]$Simd = 'auto')
$ErrorActionPreference = 'Stop'
if ($PackageOnly -and $HSoB1xOnly) { throw 'Choose either -PackageOnly or -HSoB1xOnly.' }
$build = Join-Path (Split-Path $PSScriptRoot) build
$work = (New-Item -ItemType Directory -Path (Join-Path $build ('woo-' + [guid]::NewGuid()))).FullName
foreach ($exe in 'dnh_woo2.exe', 'config.exe') {
    $binary = Join-Path $build "bin/$exe"
    Copy-Item -LiteralPath $binary -Destination $work
    $hash = (Get-FileHash -LiteralPath $binary).Hash
    foreach ($game in 'hsob', 'dlw') {
        $dir = Join-Path (Split-Path $PSScriptRoot) "playtest/$game"
        if ((Test-Path -LiteralPath $dir) -and (Get-FileHash -LiteralPath "$dir/$exe").Hash -ne $hash) {
            throw "Release mismatch for $game/$exe"
        }
    }
    Write-Output "$exe SHA256=$hash"
}
Set-Content -LiteralPath "$work/th_dnh.def" -Encoding ascii -Value @(
    'package.script.main = test.dnh', 'window.title = WARP', 'screen.width=640', 'screen.height=480'
)
foreach ($entry in @{outer='0,1,0,1'; inner='1,0,0,1'}.GetEnumerator()) {
    Set-Content -LiteralPath "$work/$($entry.Key).fx" -Encoding ascii -Value @"
float4 shade(float2 uv:TEXCOORD0):COLOR0 {return float4($($entry.Value));}
technique main {pass p0 {PixelShader=compile ps_3_0 shade();}}
"@
}
Set-Content -LiteralPath "$work/test.dnh" -Encoding 932 -Value @'
#東方弾幕風[Package]
#Title["Woo regression"]
#Text["Nested effects and glyph cache"]
let item;
@Initialize {
  let fx = ObjShader_Create();
  ObjShader_SetShaderF(fx, GetCurrentScriptDirectory() ~ "outer.fx");
  ObjShader_SetTechnique(fx,"main");
  SetShaderI(fx,20,20);
  ascent(i in 0..2){
    let obj=ObjPrim_Create(OBJ_SPRITE_2D);
    Obj_SetRenderPriorityI(obj,20);
    ObjPrim_SetTexture(obj,GetReservedRenderTargetName(0));
    ObjSprite2D_SetSourceRect(obj,0,0,320,240);
    ObjSprite2D_SetDestRect(obj,320*i,0,320*i+320,240);
    if(i==0){
      item=obj;
      ObjShader_SetShaderF(obj,GetCurrentScriptDirectory() ~ "inner.fx");
      ObjShader_SetTechnique(obj,"main");
    }
  }
  ascent(i in 0..2){
    let t=ObjText_Create();
    Obj_SetRenderPriorityI(t,30);
    ObjText_SetFontType(t,"Segoe UI");
    ObjText_SetFontSize(t,96);
    ObjText_SetFontBorderWidth(t,6);
    ObjText_SetFontBorderColor(t,0,0,255);
    if(i==0){ObjText_SetFontBorderType(t,BORDER_FULL);}
    else{ObjText_SetFontBorderType(t,BORDER_SHADOW);}
    ObjRender_SetPosition(t,80+i*320,300,0);
    ObjText_SetText(t,"W");
  }
  if(CreateRenderTarget("probe_target")){
    WriteLog("created target");
  }
}
@MainLoop{
  RenderToTextureA1("missing_a",20,20,true);
  RenderToTextureB1("missing_b",item,true);
  RenderToTextureA1("probe_target",20,20,true);
}
'@

function Test-WooBackend([string]$label, [string]$choice, [string]$expected) {
    $arguments = "--headless --simd=$Simd --warp-render --frames 5 --dump-frame $label.bmp $choice"
    $run = Start-Process -FilePath "$work/dnh_woo2.exe" -ArgumentList $arguments -WorkingDirectory $work -NoNewWindow -Wait -PassThru -RedirectStandardOutput "$work/$label.out" -RedirectStandardError "$work/$label.err"
    $stdout = Get-Content -LiteralPath "$work/$label.out" -Raw
    $stderr = Get-Content -LiteralPath "$work/$label.err" -Raw
    Write-Output "$label exit=$($run.ExitCode) $stderr$stdout"
    if (!$expected) {
        if ($run.ExitCode -ne 1 -or $stderr -notmatch 'Unknown backend') { throw $label }
        return
    }
    if ($run.ExitCode -or $stdout -notmatch "warp backend=$expected " -or
        $stdout -notmatch 'debug_error_count=0 pending_retirements=0 device_removed=0' -or
        $stdout -notmatch 'frames=5 size=640x480' -or $stdout -notmatch 'targets=4 ') { throw $label }
    if ($label -eq 'corrupt' -and $stderr -notmatch 'falling back to auto') { throw $label }
    $log = [IO.File]::ReadAllText("$work/dnh_woo2.log", [Text.UTF8Encoding]::new($false, $true))
    if ($log -notmatch 'created target') { throw "WriteLog missing for $label" }
    # The engine emits bottom-up BGR24. Inner red must give way to outer green.
    $bmp = [IO.File]::ReadAllBytes("$work/$label.bmp")
    $left = 54 + (379 * 640 + 160) * 3
    $right = $left + 320 * 3
    if ($bmp.Length -ne 921654 -or ($bmp[$left..($left+2)] -join ',') -ne '0,0,255' -or
        ($bmp[$right..($right+2)] -join ',') -ne '0,255,0') { throw 'Nested shader restore' }
    $outline = $shadow = 0
    for ($y = 0; $y -lt 240; ++$y) {
        for ($x = 0; $x -lt 320; ++$x) {
            $i = 54 + 3 * ($y * 640 + $x)
            if ($bmp[$i] -gt $bmp[$i+2]) { ++$outline }
            if ($bmp[$i+960] -gt $bmp[$i+962]) { ++$shadow }
        }
    }
    if ($shadow -eq 0 -or $outline -le $shadow) { throw 'Border cache collision' }
    Write-Output "outline=$outline shadow=$shadow"
}

function Invoke-Config([string]$argument, [int]$exitCode = 0) {
    $run = Start-Process -FilePath "$work/config.exe" -ArgumentList $argument -WorkingDirectory $build -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput "$work/config.out" -RedirectStandardError "$work/config.err"
    if ($run.ExitCode -ne $exitCode) { throw "config $argument exited $($run.ExitCode), expected $exitCode" }
    return ([IO.File]::ReadAllText("$work/config.out")).Trim()
}

# Independent reader for Woo v1. Keep raw records to compare the legacy layout byte for byte.
function Read-Settings([string]$path) {
    $bytes = [IO.File]::ReadAllBytes($path)
    $reader = [IO.BinaryReader]::new([IO.MemoryStream]::new($bytes))
    try {
        if ([Text.Encoding]::ASCII.GetString($reader.ReadBytes(16)) -ne 'RecordBufferFile') { throw 'header' }
        $count = $reader.ReadInt32()
        $result = @{}
        for ($i = 0; $i -lt $count; ++$i) {
            $start = $reader.BaseStream.Position
            $type = $reader.ReadSByte()
            $key = [Text.Encoding]::ASCII.GetString($reader.ReadBytes($reader.ReadInt32()))
            $len = $reader.ReadInt32()
            $offset = $reader.BaseStream.Position
            $data = $reader.ReadBytes($len)
            if ($data.Length -ne $len -or $result.ContainsKey($key)) { throw "invalid field $key" }
            $result[$key] = @{
                type = $type
                offset = $offset
                raw = [byte[]]$bytes[$start..($offset + $len - 1)]
                value = if ($type -eq 5) { [Text.Encoding]::ASCII.GetString($data) }
                        elseif ($type -eq 1) { [int]$data[0] }
                        elseif ($type -eq 2) { [BitConverter]::ToInt32($data,0) }
            }
        }
        if ($reader.BaseStream.Position -ne $bytes.Length) { throw 'record length' }
        return $result
    } finally { $reader.Dispose() }
}

function Test-BackendSettings {
    $path = Join-Path $work 'config.dat'
    $available = ConvertFrom-StringData (Invoke-Config '--list-backends')
    if ($available.auto -ne '1' -or !$available.ContainsKey('d3d11') -or !$available.ContainsKey('d3d12') -or !$available.ContainsKey('vulkan')) {
        throw 'Incomplete backend list'
    }
    if ((Invoke-Config '--get-backend') -ne 'backend=auto' -or (Invoke-Config '--get-display') -ne 'vsync=0 gpu=auto' -or
        (Test-Path $path)) { throw 'Read created a configuration or changed defaults' }
    Invoke-Config '--backend=auto' | Out-Null
    $first = Read-Settings $path
    $legacy = 'bLogFile','bLogWindow','bMouseVisible','fpsType','mapKey','mapKey_size','modeScreen','padIndex','sizeWindow','version'
    if ($first.version.value -ne 1 -or $first.mapKey_size.value -ne 196) { throw 'Woo layout' }
    $old = [byte[]]([Text.Encoding]::ASCII.GetBytes('RecordBufferFile') + [BitConverter]::GetBytes([int]$legacy.Count))
    foreach ($key in $legacy) { $old += $first[$key].raw }
    [IO.File]::WriteAllBytes($path, $old)
    $fields = Read-Settings $path
    # Exercise non-default switches, keyboard, window size and per-key pad data.
    foreach ($key in 'bLogWindow','bLogFile','sizeWindow') { $old[$fields[$key].offset] = 1 }
    $old[$fields.mapKey.offset + 8] = 33
    $old[$fields.mapKey.offset + 12] = 2
    [IO.File]::WriteAllBytes($path, $old)
    $fields = Read-Settings $path
    if ((Invoke-Config '--get-backend') -ne 'backend=auto' -or (Invoke-Config '--get-display') -ne 'vsync=0 gpu=auto') { throw 'legacy defaults' }
    foreach ($offset in $fields.mapKey_size.offset,$fields.mapKey.offset,($fields.mapKey.offset + 4),16) {
        foreach ($n in -1,2147483647,0) {
            if ($n -eq 0 -and $offset -eq $fields.mapKey.offset + 4) { continue }
            $bad = $old.Clone()
            [BitConverter]::GetBytes([int]$n).CopyTo($bad,[int]$offset)
            [IO.File]::WriteAllBytes($path, $bad)
            $before = (Get-FileHash $path).Hash
            Invoke-Config '--vsync=1' 1 | Out-Null
            if ((Get-FileHash $path).Hash -ne $before) { throw 'Bad config overwritten' }
        }
    }
    [IO.File]::WriteAllBytes($path,$old)
    $lock = [IO.File]::Open($path,'Open','Read','Read')
    try { Invoke-Config '--vsync=1' 1 | Out-Null } finally { $lock.Dispose() }
    if ((Get-Item $path).Length -ne $old.Length -or (Get-ChildItem "$work/config.dat.*.tmp")) { throw 'atomic replace' }
    Invoke-Config '--backend=auto' | Out-Null
    $defaults = Read-Settings $path
    if ($defaults.cas.value -ne 0 -or $defaults.fxaa.value -ne 0 -or $defaults.gpu_boost.value -ne 1 -or
        $defaults.filter.value -ne 'sharp_bilinear') { throw 'filter defaults' }
    $bad = [IO.File]::ReadAllBytes($path)
    $bad[$defaults.backend.offset] = 120
    [IO.File]::WriteAllBytes($path,$bad)
    Test-WooBackend corrupt '' d3d12
    foreach ($name in 'auto','d3d11','d3d12','vulkan','unknown') {
        $before = (Get-FileHash $path).Hash
        if ($available[$name] -ne '1') {
            Invoke-Config "--backend=$name" 2 | Out-Null
            if ((Get-FileHash $path).Hash -ne $before) { throw "Rejected $name changed config" }
            continue
        }
        Invoke-Config "--backend=$name" | Out-Null
        if ((Invoke-Config '--get-backend') -ne "backend=$name") { throw "backend $name" }
        $expected = if ($name -eq 'auto') { 'd3d12' } else { $name }
        Test-WooBackend "config-$name" '' $expected
    }
    foreach ($gpu in 'integrated','high_performance','auto') {
        Invoke-Config "--gpu=$gpu" | Out-Null
        foreach ($sync in 1,0) {
            Invoke-Config "--vsync=$sync" | Out-Null
            if ((Invoke-Config '--get-display') -ne "vsync=$sync gpu=$gpu") { throw 'display round trip' }
        }
    }
    Invoke-Config '--vsync=2' 2 | Out-Null
    Invoke-Config '--gpu=unknown' 2 | Out-Null
    foreach ($arg in '--cas=1','--fxaa=1','--gpu_boost=0','--filter=integer_nearest','--backend=d3d12') {
        Invoke-Config $arg | Out-Null
    }
    $result = Read-Settings $path
    if ($result.cas.value -ne 1 -or $result.fxaa.value -ne 1 -or $result.gpu_boost.value -ne 0 -or
        $result.filter.value -ne 'integer_nearest') { throw 'graphics options' }
    foreach ($key in $legacy) {
        if ([Convert]::ToHexString($fields[$key].raw) -ne [Convert]::ToHexString($result[$key].raw)) { throw "changed $key" }
    }
    $hash = (Get-FileHash $path).Hash
    Test-WooBackend overrides '--backend=d3d11 --gpu=auto --vsync=0 --filter=sharp_bilinear --cas=0 --fxaa=0 --gpu_boost=1' d3d11
    if ((Get-FileHash $path).Hash -ne $hash) { throw 'persistent CLI override' }
    foreach ($arg in '--cas=0','--fxaa=0','--gpu_boost=1','--filter=sharp_bilinear') { Invoke-Config $arg | Out-Null }
    Write-Output "config.dat legacy keys, damaged records, atomic write and graphics round trips passed"
}

function Test-HSoB([string]$backend) {
    $scales = if ($HSoB1xOnly) { 1 } else { 1,2 }
    $device = if ($backend -eq 'vulkan') { 'is_warp=[01] debug_active=[01]' } else { 'is_warp=1 debug_active=1' }
    # The copied config may request hardware. Pin the reference adapter policy.
    $gpuArg = '--gpu=auto'
    if ($Integrated) {
        $device = 'is_warp=0 debug_active=[01]'
        $gpuArg = '--gpu=integrated'
    }
    $scenes = @{
        337 = 'cursor'; 436 = 'rank'; 474 = 'rank'
        583 = 'flip'; 587 = 'flip'; 591 = 'flip'
        705 = 'balls'; 733 = 'balls'; 754 = 'rotate'; 798 = 'mono'
        843 = 'transition'; 858 = 'transition'; 878 = 'mask'
    }
    $shots = ($scenes.Keys | ForEach-Object { "--capture-frame $_" }) -join ' '
    foreach ($scale in $scales) {
        $game = (New-Item -ItemType Directory -Path "$work/hsob-$backend-$scale").FullName
        Copy-Item -LiteralPath "$work/dnh_woo2.exe", "$HSoBRoot/th_dnh.def", "$HSoBRoot/config.dat", "$PSScriptRoot/../tools/hsob-scenes.keys" -Destination $game
        try {
            # Menu memory changes the selected character and equipment. Start each copy without saves.
            $package = (New-Item -ItemType Directory -Path "$game/script/th_hsob" -Force).FullName
            Get-ChildItem -LiteralPath "$HSoBRoot/script/th_hsob" | Where-Object Name -ne 'data' | Copy-Item -Recurse -Destination $package
            $arguments = "--headless --simd=$Simd --warp-render --backend=$backend $gpuArg --keys hsob-scenes.keys --live-stage --hold-shot --stage-seed 12345 --stage-frames 180 --frames 1800 --warp-scale $scale --dump-frame stage1.bmp $shots"
            if ($scale -eq 2) { $arguments += ' --sample-only' }
            $run = Start-Process -FilePath "$game/dnh_woo2.exe" -ArgumentList $arguments -WorkingDirectory $game -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput "$game/run.out" -RedirectStandardError "$game/run.err"
            $stdout = Get-Content -LiteralPath "$game/run.out" -Raw
            $stderr = Get-Content -LiteralPath "$game/run.err" -Raw
            Write-Output "HSoB $backend ${scale}x exit=$($run.ExitCode) $stderr$stdout"
            if ($run.ExitCode -or !$stdout -or $stdout -notmatch "warp backend=$backend " -or
                $stdout -notmatch "$device debug_error_count=0 pending_retirements=0 device_removed=0 recoveries=0 " -or
                $stdout -notmatch 'snapshots=[1-9]\d*\b' -or
                $stdout -notmatch 'state=running replay=0 stage=1 stage_frames=180 ' -or
                (Get-Item -LiteralPath "$game/stage1.bmp").Length -ne (54 + 921600 * $scale * $scale)) {
                throw "HSoB $backend failed in $game"
            }
            if ($stdout -notmatch 'rgba_baseline=[1-9]\d* rgba_retained=0 ' -or $stdout -notmatch 'epoch=(?:[2-9]|[1-9]\d+) retired=[1-9]\d*') {
                throw "Residency accounting failed in $game"
            }
            $log = Get-Content -LiteralPath "$game/dnh_woo2.log" -Raw
            if (!$log -or $log -notmatch '(?s)/title/title00a\.png.*?/title/rank_select00\.png.*?/title/plPic\d+\.png.*?/world/stg1img/stgmqo01\.mqo') {
                throw "Missing title, difficulty, player or stage 1 checkpoint in $game"
            }
        } finally {
            $copy = Join-Path $game 'script'
            if ((Test-Path -LiteralPath $copy) -and (Resolve-Path -LiteralPath $copy).Path -eq [IO.Path]::Combine($game,'script')) {
                Remove-Item -LiteralPath $copy -Recurse -Force
            }
        }
    }
    if (!$HSoB1xOnly) {
        foreach ($n in $scenes.Keys | Sort-Object) {
            $name = "stage1.bmp.f$n.bmp"
            & "$build/bin/dnh_graphics_test.exe" --compare-scene "$work/hsob-$backend-1/$name" "$work/hsob-$backend-2/$name" $scenes[$n]
            if ($LASTEXITCODE) { throw "$backend scene $n failed in $work" }
        }
        & "$build/bin/dnh_graphics_test.exe" --compare-scene "$work/hsob-$backend-1/stage1.bmp" "$work/hsob-$backend-2/stage1.bmp" stage
        if ($LASTEXITCODE) { throw "$backend stage failed in $work" }
    }
    if ($backend -eq 'vulkan') {
        foreach ($scale in $scales) {
            foreach ($name in @('stage1.bmp') + @($scenes.Keys | ForEach-Object { "stage1.bmp.f$_.bmp" })) {
                & "$build/bin/dnh_graphics_test.exe" --compare-pixels "$work/hsob-d3d12-$scale/$name" "$work/hsob-vulkan-$scale/$name"
                if ($LASTEXITCODE) { throw "Vulkan difference at $name in $work" }
            }
        }
    }
    if ($backend -eq 'd3d11') {
        $names = @('stage1.bmp') + @($scenes.Keys | ForEach-Object { "stage1.bmp.f$_.bmp" })
        foreach ($scale in $scales) {
            foreach ($name in $names) {
                # Hardware anisotropic sampling in the 3D scene is driver-dependent.
                # Preserve byte equality for WARP and every 2D capture.
                if ($Integrated -and $name -eq 'stage1.bmp') {
                    & "$build/bin/dnh_graphics_test.exe" --compare-pixels "$work/hsob-d3d12-$scale/$name" "$work/hsob-d3d11-$scale/$name"
                    if ($LASTEXITCODE) { throw "Integrated stage difference in $work" }
                    continue
                }
                $a = (Get-FileHash -LiteralPath "$work/hsob-d3d12-$scale/$name" -Algorithm SHA256).Hash
                $b = (Get-FileHash -LiteralPath "$work/hsob-d3d11-$scale/$name" -Algorithm SHA256).Hash
                if ($a -ne $b) { throw "HSoB backend mismatch at ${scale}x $name in $work" }
            }
            Write-Output "HSoB ${scale}x identical D3D captures=$($names.Count - [int]$Integrated.IsPresent)"
        }
    }
}

$saved = $env:DNH_BACKEND
try {
    $env:DNH_BACKEND = $null
    $hasVulkan = (ConvertFrom-StringData (Invoke-Config '--list-backends')).vulkan -eq '1'
    if (!$HSoB1xOnly) {
        Test-BackendSettings
        if ($hasVulkan) { Test-WooBackend vk '--backend=vulkan' vulkan }
        $env:DNH_BACKEND = 'd3d11'
        Test-WooBackend environment '' d3d11
        Test-WooBackend cli '--backend=d3d12' d3d12
        Test-WooBackend invalid '--backend=unknown' ''
        $env:DNH_BACKEND = 'unknown_env'
        Test-WooBackend invalid_env '' ''
    }
    if (!$PackageOnly) {
        $env:DNH_BACKEND = $null
        Test-HSoB d3d12
        Test-HSoB d3d11
        if ($hasVulkan) { Test-HSoB vulkan }
    }
} finally {
    $env:DNH_BACKEND = $saved
}
