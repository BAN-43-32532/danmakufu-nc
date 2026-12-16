# Use -PackageOnly on checkouts without HSoB playtest assets.
param([string]$HSoBRoot = "$PSScriptRoot/../playtest/hsob", [switch]$PackageOnly, [switch]$HSoB1xOnly, [switch]$Integrated)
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
    $arguments = "--headless --warp-render --frames 5 --dump-frame $label.bmp $choice"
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
    if ($label -eq 'ini' -and $stderr -notmatch 'falling back to auto') { throw $label }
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

function Test-BackendSettings {
    $ini = Join-Path $work 'dnh_woo2.ini'
    $available = ConvertFrom-StringData (Invoke-Config '--list-backends')
    if ($available.auto -ne '1' -or !$available.ContainsKey('d3d11') -or !$available.ContainsKey('d3d12') -or !$available.ContainsKey('vulkan')) {
        throw 'Incomplete backend list'
    }
    if ((Invoke-Config '--get-backend') -ne 'backend=auto' -or (Test-Path -LiteralPath $ini)) {
        throw 'Missing INI should default to auto without creating a file'
    }
    if ((Invoke-Config '--get-display') -ne 'vsync=0 gpu=auto') { throw 'display defaults' }
    Invoke-Config '--backend=auto' | Out-Null
    if ((Get-Content -LiteralPath $ini -Raw) -notmatch '(?m)^\[graphics\]\r?\nbackend=auto\r?$') {
        throw 'Missing INI was not created in the executable directory'
    }
    Set-Content -LiteralPath $ini -Encoding ascii -Value 'backend=unknown_from_ini'
    Test-WooBackend ini '' d3d12
    Set-Content -LiteralPath $ini -Encoding ascii -Value @('backend=d3d11', 'cas=0', '[other]', 'backend=d3d12')
    if ((Invoke-Config '--get-backend') -ne 'backend=d3d11') { throw 'Legacy backend ignored' }
    Test-WooBackend flat '' d3d11

    # A section overrides the legacy key. Unknown and unsupported choices must leave the file alone.
    foreach ($name in @('auto', 'd3d11', 'd3d12', 'vulkan', 'unknown')) {
        $before = (Get-FileHash -LiteralPath $ini).Hash
        if ($available[$name] -ne '1') {
            Invoke-Config "--backend=$name" 2 | Out-Null
            if ((Get-FileHash -LiteralPath $ini).Hash -ne $before) { throw "Rejected $name changed the ini" }
            continue
        }
        Invoke-Config "--backend=$name" | Out-Null
        $content = Get-Content -LiteralPath $ini -Raw
        if ($content -notmatch "(?m)^\[graphics\]\r?\nbackend=$name\r?$" -or
            $content -notmatch '(?m)^cas=0\r?$' -or $content -notmatch '(?m)^\[other\]\r?\nbackend=d3d12\r?$' -or
            (Invoke-Config '--get-backend') -ne "backend=$name") { throw "INI round trip failed for $name" }
        $expected = if ($name -eq 'auto') { 'd3d12' } else { $name }
        Test-WooBackend "config-$name" '' $expected
    }
    Add-Content -LiteralPath $ini -Encoding ascii -Value @('vsync=true','gpu=integrated')
    if ((Invoke-Config '--get-display') -ne 'vsync=1 gpu=integrated') { throw 'display config' }
    foreach ($gpu in 'integrated','high_performance','auto') {
        Invoke-Config "--gpu=$gpu" | Out-Null
        foreach ($sync in 1,0) {
            Invoke-Config "--vsync=$sync" | Out-Null
            Invoke-Config '--backend=auto' | Out-Null
            if ((Invoke-Config '--get-display') -ne "vsync=$sync gpu=$gpu") { throw 'display round trip' }
        }
    }
    Invoke-Config '--vsync=2' 2 | Out-Null
    Invoke-Config '--gpu=unknown' 2 | Out-Null
    if (Test-Path -LiteralPath "$work/config.dat") { throw 'CLI created config.dat' }
    Write-Output "config backends=$($available.Keys -join ',') round trips passed"
}

function Test-HSoB([string]$backend) {
    $scales = if ($HSoB1xOnly) { 1 } else { 1,2 }
    $device = if ($backend -eq 'vulkan') { 'is_warp=[01] debug_active=[01]' } else { 'is_warp=1 debug_active=1' }
    $gpuArg = ''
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
            $arguments = "--headless --warp-render --backend=$backend $gpuArg --keys hsob-scenes.keys --live-stage --hold-shot --stage-seed 12345 --stage-frames 180 --frames 1800 --warp-scale $scale --dump-frame stage1.bmp $shots"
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
