# Use -PackageOnly on checkouts without HSoB playtest assets.
param([string]$HSoBRoot = "$PSScriptRoot/../playtest/hsob", [switch]$PackageOnly, [switch]$HSoB1xOnly, [switch]$Integrated, [ValidateSet('auto','scalar','sse2','sse41','avx2','avx512')][string]$Simd = 'auto', [ValidateSet('off','sync','async')][string]$Jit='async',[switch]$Precompile,[switch]$CaptureSet,[switch]$Matrix)
$ErrorActionPreference = 'Stop'
$env:DNC_NO_UPDATE = '1'
if ($PackageOnly -and $HSoB1xOnly) { throw 'Choose either -PackageOnly or -HSoB1xOnly.' }
$build = Join-Path (Split-Path $PSScriptRoot) build
$prefix=if($CaptureSet){'captures-'}else{'woo-'}
$work = (New-Item -ItemType Directory -Path (Join-Path $build ($prefix + [guid]::NewGuid()))).FullName
foreach ($exe in 'dnc.exe', 'dnc_config.exe') {
    $binary = Join-Path $build "bin/$exe"
    Copy-Item -LiteralPath $binary -Destination $work
    $hash = (Get-FileHash -LiteralPath $binary).Hash
    foreach ($game in 'hsob', 'dlw', 'thrss') {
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
    $arguments = "--headless --mute=1 --jit=$Jit --simd=$Simd --warp-render --frames 5 --dump-frame $label.bmp $choice"
    $run = Start-Process -FilePath "$work/dnc.exe" -ArgumentList $arguments -WorkingDirectory $work -NoNewWindow -Wait -PassThru -RedirectStandardOutput "$work/$label.out" -RedirectStandardError "$work/$label.err"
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
    $log = [IO.File]::ReadAllText("$work/dnc.log", [Text.UTF8Encoding]::new($false, $true))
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
    $run = Start-Process -FilePath "$work/dnc_config.exe" -ArgumentList $argument -WorkingDirectory $build -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput "$work/config.out" -RedirectStandardError "$work/config.err"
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
    # Match default_ui_language for a fresh profile and invalid persisted values.
    $defaultLanguage = switch ((Get-UICulture).TwoLetterISOLanguageName) {
        'zh' { 'zh-CN' }
        'ja' { 'ja' }
        default { 'en' }
    }
    $native = Join-Path $work 'config.dat'
    $path = Join-Path $work 'dnc_config.dat'
    $available = ConvertFrom-StringData (Invoke-Config '--list-backends')
    if ($available.auto -ne '1' -or !$available.ContainsKey('d3d11') -or !$available.ContainsKey('d3d12') -or !$available.ContainsKey('vulkan')) {
        throw 'Incomplete backend list'
    }
    if ((Invoke-Config '--get-backend') -ne 'backend=auto' -or (Invoke-Config '--get-display') -ne 'vsync=1 gpu=auto' -or
        (Invoke-Config '--get-graphics') -ne 'sprite_filter=bicubic filter=sharp_bilinear subpixel=1 separate_text=1 cas=1 cas_sharpness=35 fxaa=0 fxaa_strength=100' -or
        (Test-Path $path) -or (Test-Path $native)) { throw 'Read created a configuration or changed defaults' }
    Copy-Item -LiteralPath "$build/bin/dnc_replay_test.exe" -Destination $work
    $fixture = Start-Process -FilePath "$work/dnc_replay_test.exe" -ArgumentList '--config-fixture' -WorkingDirectory $work -WindowStyle Hidden -Wait -PassThru
    if ($fixture.ExitCode) { throw 'Failed to save full configuration' }
    $first = Read-Settings $path
    $legacy = 'bLogFile','bLogWindow','bMouseVisible','fpsType','mapKey','mapKey_size','modeScreen','padIndex','sizeWindow','version'
    if ($first.version.value -ne 1 -or $first.mapKey_size.value -ne 196) { throw 'Woo layout' }
    $fields = Read-Settings $native
    if ($fields.Count -ne 10 -or (Compare-Object $legacy @($fields.Keys))) {
        throw 'Native configuration must contain exactly the ten original keys'
    }
    if ($first.Count -ne 48 -or $first.legacy_multiline_string_line_offset.value -cne 'auto' -or $first.separate_text.value -ne 1 -or $first.subpixel.value -ne 1 -or $first.game_mode.value -cne 'auto' -or $first.window_size.value -cne '' -or $first.hdr_mode.value -cne 'off' -or $first.hdr_black_nits.value -cne 'auto' -or $first.hdr_display_id.value -cne '' -or $first.ui_theme.value -cne 'auto' -or
        $first.disable_ime.value -ne 1 -or $first.skip_key.value -ne 1 -or
        $first.auto_update.value -ne 1 -or $first.ignored_update_version.value -ne '' -or
        $first.ui_language.value -cne $defaultLanguage -or $first.script_codepage.value -cne 'auto' -or
        $first.sprite_filter.value -ne 'bicubic' -or $first.bLogFile.value -ne 1 -or $first.ContainsKey('gpu_boost') -or $first.ContainsKey('preset')) {
        throw 'Unexpected dnc_config.dat fields or defaults'
    }
    $nativeHash = (Get-FileHash $native).Hash
    if ((Invoke-Config '--get-ime') -cne 'disable_ime=1' -or (Invoke-Config '--get-skip-key') -cne 'skip_key=1') { throw 'Option defaults' }
    Invoke-Config '--disable-ime=0' | Out-Null
    if ((Invoke-Config '--get-ime') -cne 'disable_ime=0') { throw 'IME opt-out' }
    foreach ($bad in '--disable-ime=2','--disable_ime=true','--disable-ime=') {
        Invoke-Config $bad 2 | Out-Null
    }
    Invoke-Config '--disable_ime=1' | Out-Null
    if ((Invoke-Config '--get-ime') -cne 'disable_ime=1' -or
        (Invoke-Config '--get-options') -cne "ui_language=$defaultLanguage script_codepage=auto" -or
        (Get-FileHash $native).Hash -ne $nativeHash) { throw 'IME config isolation' }
    Invoke-Config '--auto_update=0 --ignored_update_version=1.2.3' | Out-Null
    $changed = Read-Settings $path
    if ($changed.auto_update.value -ne 0 -or $changed.ignored_update_version.value -cne '1.2.3' -or
        (Get-FileHash $native).Hash -ne $nativeHash) { throw 'Update options isolation' }
    foreach ($bad in '--auto_update=2','--ignored_update_version=1.2','--ignored_update_version=01.2.3') {
        Invoke-Config $bad 2 | Out-Null
    }
    Invoke-Config '--auto_update=1 --ignored_update_version=' | Out-Null
    foreach ($lang in 'ja','zh-CN','en') {
        foreach ($page in 'cp932','cp936','auto') {
            Invoke-Config "--ui_language=$lang --script_codepage=$page" | Out-Null
            if ((Invoke-Config '--get-options') -cne "ui_language=$lang script_codepage=$page") { throw 'Options round trip' }
        }
    }
    $raw = [IO.File]::ReadAllBytes($path)
    $saved = Read-Settings $path
    $raw[$saved.ui_language.offset] = [byte][char]'x'
    [IO.File]::WriteAllBytes($path, $raw)
    if ((Invoke-Config '--get-options') -cne "ui_language=$defaultLanguage script_codepage=auto" -or
        (Get-Item "$work/config.err").Length) { throw 'Invalid UI language did not silently fall back to the system default' }
    foreach ($bad in '--ui_language=de','--ui_language=zh-cn','--script_codepage=gbk','--script_codepage=') {
        Invoke-Config $bad 2 | Out-Null
    }
    if ((Get-FileHash $native).Hash -ne $nativeHash) { throw 'Language or codepage changed config.dat' }
    $old = [IO.File]::ReadAllBytes($native)
    Remove-Item -LiteralPath $path
    # Exercise non-default switches, keyboard, window size and per-key pad data.
    foreach ($key in 'bLogWindow','bLogFile','sizeWindow') { $old[$fields[$key].offset] = 1 }
    $old[$fields.mapKey.offset + 8] = 33
    $old[$fields.mapKey.offset + 12] = 2
    [IO.File]::WriteAllBytes($native, $old)
    $fields = Read-Settings $native
    if ((Invoke-Config '--get-backend') -ne 'backend=auto' -or (Invoke-Config '--get-display') -ne 'vsync=1 gpu=auto') { throw 'legacy defaults' }
    foreach ($offset in $fields.mapKey_size.offset,$fields.mapKey.offset,($fields.mapKey.offset + 4),16) {
        foreach ($n in -1,2147483647,0) {
            if ($n -eq 0 -and $offset -eq $fields.mapKey.offset + 4) { continue }
            $bad = $old.Clone()
            [BitConverter]::GetBytes([int]$n).CopyTo($bad,[int]$offset)
            [IO.File]::WriteAllBytes($native, $bad)
            $before = (Get-FileHash $native).Hash
            Invoke-Config '--vsync=1' 1 | Out-Null
            if ((Test-Path $path) -or (Get-FileHash $native).Hash -ne $before) { throw 'Bad config overwritten' }
        }
    }
    [IO.File]::WriteAllBytes($native,$old)
    if (Test-Path $path) { throw 'Migration happened during a read' }
    $nativeHash = (Get-FileHash $native).Hash
    $nativeTime = (Get-Item $native).LastWriteTimeUtc
    $lock = [IO.File]::Open($native,'Open','Read','Read')
    try { Invoke-Config '--backend=auto' | Out-Null } finally { $lock.Dispose() }
    $before = (Get-FileHash $path).Hash
    $lock = [IO.File]::Open($path,'Open','Read','Read')
    try { Invoke-Config '--vsync=1' 1 | Out-Null } finally { $lock.Dispose() }
    if ((Get-FileHash $path).Hash -ne $before -or (Get-ChildItem "$work/*.dat.*.tmp")) { throw 'atomic replace' }
    foreach ($key in 'cas_sharpness','fxaa_strength') {
        foreach ($value in '','-1','+1','101','1.5','a','99999999999999999999','" 1"','"1 "') {
            Invoke-Config "--$key=$value" 2 | Out-Null
            $badRun = Start-Process -FilePath "$work/dnc.exe" -ArgumentList "--headless --frames 1 --$key=$value" -WorkingDirectory $work -WindowStyle Hidden -Wait -PassThru
            if ($badRun.ExitCode -ne 1) { throw "executor accepted $key=$value" }
        }
    }
    foreach ($arg in '--sprite_filter=bad','--sprite_filter=','--filter=bad','--filter=EASU') {
        Invoke-Config $arg 2 | Out-Null
        $badRun = Start-Process -FilePath "$work/dnc.exe" -ArgumentList "--headless --frames 1 $arg" -WorkingDirectory $work -WindowStyle Hidden -Wait -PassThru
        if ($badRun.ExitCode -ne 1) { throw "executor accepted $arg" }
    }
    if ((Get-FileHash $path).Hash -ne $before) { throw 'invalid graphics value changed settings' }
    Invoke-Config '--cas=0' | Out-Null
    foreach ($percent in 0,1,50,99,100) {
        $other = 100 - $percent
        Invoke-Config "--cas_sharpness=$percent --fxaa_strength=$other" | Out-Null
        if ((Invoke-Config '--get-graphics') -ne "sprite_filter=bicubic filter=sharp_bilinear subpixel=1 separate_text=1 cas=0 cas_sharpness=$percent fxaa=0 fxaa_strength=$other") {
            throw "graphics round trip at $percent"
        }
    }
    Invoke-Config '--cas_sharpness=50 --fxaa_strength=100' | Out-Null
    foreach ($mode in 'sharp','point','linear') {
        Invoke-Config "--sprite_filter=$mode --filter=easu" | Out-Null
        if ((Invoke-Config '--get-graphics') -ne "sprite_filter=$mode filter=easu subpixel=1 separate_text=1 cas=0 cas_sharpness=50 fxaa=0 fxaa_strength=100") {
            throw "sprite sampling round trip for $mode"
        }
    }
    Invoke-Config '--filter=sharp_bilinear' | Out-Null
    $defaults = Read-Settings $path
    if ($defaults.mute.value -ne 0 -or (Invoke-Config '--get-mute') -ne 'mute=0') { throw 'mute default' }
    Invoke-Config '--mute=2' 2 | Out-Null
    foreach ($flag in 1,0) {
        Invoke-Config "--mute=$flag" | Out-Null
        if ((Invoke-Config '--get-mute') -ne "mute=$flag" -or (Read-Settings $path).mute.value -ne $flag) { throw 'mute round trip' }
    }
    if ($defaults.cas.value -ne 0 -or $defaults.fxaa.value -ne 0 -or $defaults.pause_on_blur.value -ne 1 -or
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
    foreach ($arg in '--cas=1','--fxaa=1','--pause-on-blur=0','--filter=integer_nearest','--backend=d3d12') {
        Invoke-Config $arg | Out-Null
    }
    $result = Read-Settings $path
    if ($result.cas.value -ne 1 -or $result.fxaa.value -ne 1 -or $result.pause_on_blur.value -ne 0 -or
        $result.filter.value -ne 'integer_nearest') { throw 'graphics options' }
    # The editor uses a single pad index for all bindings, even for an inconsistent legacy map.
    $map = $fields.mapKey.raw
    for ($i = $map.Length - $fields.mapKey_size.value + 12; $i -lt $map.Length; $i += 16) {
        [BitConverter]::GetBytes([int]$fields.padIndex.value).CopyTo($map, [int]$i)
    }
    foreach ($key in $legacy) {
        if ([Convert]::ToHexString($fields[$key].raw) -ne [Convert]::ToHexString($result[$key].raw)) { throw "changed $key" }
    }
    $hash = (Get-FileHash $path).Hash
    Test-WooBackend overrides '--backend=d3d11 --gpu=auto --vsync=0 --sprite_filter=sharp --filter=easu --cas=0 --fxaa=0 --cas_sharpness=0 --fxaa_strength=100 --pause-on-blur=1' d3d11
    if ((Get-FileHash $path).Hash -ne $hash) { throw 'persistent CLI override' }
    foreach ($arg in '--cas=0','--fxaa=0','--pause-on-blur=1','--filter=sharp_bilinear') { Invoke-Config $arg | Out-Null }
    if ((Get-FileHash $native).Hash -ne $nativeHash -or (Get-Item $native).LastWriteTimeUtc -ne $nativeTime) {
        throw 'Graphics-only save modified config.dat'
    }
    Write-Output "dnc_config.dat isolation, 10 native keys, damaged records, atomic write and graphics round trips passed"
}

function Test-TextTransform {
    # Use relative ink bounds, independent of the installed font version.
    Set-Content -LiteralPath "$work/test.dnh" -Encoding utf8 -Value @'
#TouhouDanmakufu[Package]
#Title["Glyph transform"]
@Initialize {
  ascent(i in 0..3) {
    let t=ObjText_Create();
    Obj_SetRenderPriorityI(t,30);
    ObjText_SetFontType(t,"Segoe UI");
    ObjText_SetFontSize(t,48);
    ObjText_SetText(t,"MMMMMM");
    ObjRender_SetColor(t,128,240,255);
    ObjText_SetAutoTransCenter(t,false);
    ObjText_SetTransCenter(t,0,0);
    ObjRender_SetPosition(t,40,40+i*120,0);
    if(i>0){ObjRender_SetScaleXYZ(t,0.5,0.5,1);}
    if(i==2){ObjRender_SetScaleX(t,0.25);}
  }
}
@MainLoop{yield;}
'@
    foreach ($mode in 'off','async') {
        $tag="glyph-$mode"
        $flags="--headless --mute=1 --jit=$mode --warp-render --backend=d3d11 --frames 5 --dump-frame $tag.bmp"
        $run=Start-Process "$work/dnc.exe" -WorkingDirectory $work -ArgumentList $flags -Wait -PassThru -WindowStyle Hidden -RedirectStandardOutput "$work/$tag.out" -RedirectStandardError "$work/$tag.err"
        if($run.ExitCode){throw "$tag failed"}
    }
    if((Get-FileHash "$work/glyph-off.bmp").Hash -ne (Get-FileHash "$work/glyph-async.bmp").Hash){throw 'JIT text transform mismatch'}
    $bmp=[IO.File]::ReadAllBytes("$work/glyph-async.bmp")
    $bounds=foreach($row in 0..2){
        $left=640; $right=-1; $top=120; $bottom=-1
        for($y=0;$y -lt 120;++$y){
            $start=54+(479-$row*120-$y)*640*3
            for($x=0;$x -lt 640;++$x){
                if($bmp[$start+3*$x] -lt 32){continue}
                $left=[Math]::Min($left,$x); $right=[Math]::Max($right,$x)
                $top=[Math]::Min($top,$y); $bottom=[Math]::Max($bottom,$y)
            }
        }
        if($right -lt $left){throw "Empty glyph strip $row"}
        @{w=$right-$left+1;h=$bottom-$top+1}
    }
    # Permit two edge pixels on each end for coverage and bilinear filtering.
    foreach($row in 1,2){
        if([Math]::Abs($bounds[$row].w-$bounds[0].w/(2*$row)) -gt 4 -or
           [Math]::Abs($bounds[$row].h-$bounds[0].h/2) -gt 4){throw "Unscaled text in strip $row"}
    }
    "text scale verified " + (($bounds|ForEach-Object {"$($_.w)x$($_.h)"}) -join ', ')
}

function Copy-MatrixGame([string]$game) {
    if (!(Test-Path "$game/script")) {
        Copy-Item -LiteralPath "$base/dnc.exe", "$PSScriptRoot/../tool/hsob-scene.keys" -Destination $game
        python -B "$PSScriptRoot/playtest.py" $HSoBRoot $game --clean
        if ($LASTEXITCODE) { throw 'Cannot stage HSoB resources' }
    }
}

function Start-Capture([string]$game, [string]$arguments) {
    # Wait for just the headless child. Drain both pipes concurrently.
    $start=[Diagnostics.ProcessStartInfo]::new("$game/dnc.exe",$arguments)
    $start.WorkingDirectory=$game
    $start.UseShellExecute=$false
    $start.CreateNoWindow=$true
    $start.WindowStyle='Hidden'
    $start.RedirectStandardOutput=$start.RedirectStandardError=$true
    $start.StandardOutputEncoding=$start.StandardErrorEncoding=[Text.Encoding]::UTF8
    $process=[Diagnostics.Process]::Start($start)
    [pscustomobject]@{
        Process=$process
        Output=$process.StandardOutput.ReadToEndAsync()
        Errors=$process.StandardError.ReadToEndAsync()
    }
}

function Test-HSoB([string]$backend,[switch]$LaunchReference) {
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
        if (!$LaunchReference) {
            $result = (New-Item -ItemType Directory -Path "$work/hsob-$backend-$scale").FullName
        }
        $game = if ($Matrix -and $backend -eq 'd3d12') { $softwareRoot } else { $shared }
        if ($Matrix -and $backend -eq 'vulkan') { $device='is_warp=0 debug_active=[01]' }
        Copy-MatrixGame $game
            if($Precompile -and !$script:manifest){
                if($Matrix){
                    $prepare=$script:offline
                    $prepare.WaitForExit()
                } else {
                    $prepare=Start-Process -FilePath "$game/dnc.exe" -ArgumentList '--precompile . --simd=avx2' -WorkingDirectory $game -WindowStyle Hidden -Wait -PassThru -RedirectStandardOutput "$game/prepare.out" -RedirectStandardError "$game/prepare.err"
                }
                if($prepare.ExitCode){throw (Get-Content "$game/prepare.err" -Raw)}
                $cacheDir=Join-Path $game 'dnc_cache/script'
                $script:manifest=@(Get-ChildItem -LiteralPath $cacheDir -File | ForEach-Object { "$($_.Name) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" })
            }
        $cacheDir=Join-Path $game 'dnc_cache/script'
        if ($LaunchReference) {
            $Simd='avx2'
            $Jit='async'
        }
        try {
            $arguments = "--headless --mute=1 --profile --jit=$Jit --simd=$Simd --warp-render --backend=$backend $gpuArg --keys hsob-scene.keys --live-stage --hold-shot --stage-seed 12345 --stage-frames 180 --frames 1800 --warp-scale $scale --dump-frame stage1.bmp $shots"
            if ($scale -eq 2) { $arguments += ' --sample-only' }
            if ($LaunchReference) {
                $script:software=Start-Capture $game $arguments
                return
            }
            if ($Matrix -and $backend -eq 'd3d12') {
                $active=$script:software
                $script:software=$null
            } else {
                $active=Start-Capture $game $arguments
            }
            $process=$active.Process
            try {
                $outText=$active.Output
                $errText=$active.Errors
                $process.WaitForExit()
                [IO.File]::WriteAllText("$game/run.out",$outText.GetAwaiter().GetResult())
                [IO.File]::WriteAllText("$game/run.err",$errText.GetAwaiter().GetResult())
                $run=[pscustomobject]@{ExitCode=$process.ExitCode}
            } finally {
                $process.Dispose()
            }
            $stdout = Get-Content -LiteralPath "$game/run.out" -Raw
            $stderr = Get-Content -LiteralPath "$game/run.err" -Raw
            if ($Precompile -and $Jit -ne 'off') {
                if ($stderr -notmatch 'native entries=[1-9]\d* turns=\d+ loaded=[1-9]\d* compiled=0 ') { throw "Unexpected native warmup $stderr" }
            $seen=@(Get-ChildItem -LiteralPath $cacheDir -File | ForEach-Object { "$($_.Name) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" })
            if (!$manifest.Count -or (Compare-Object $manifest $seen)) { throw "Cache changed on initial launch in $cacheDir" }
            }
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
            $log = Get-Content -LiteralPath "$game/dnc.log" -Raw
            if (!$log -or $log -notmatch '(?s)/title/title00a\.png.*?/title/rank_select00\.png.*?/title/plPic\d+\.png.*?/world/stg1img/stgmqo01\.mqo') {
                throw "Missing title, difficulty, player or stage 1 checkpoint in $game"
            }
            if($Matrix){
                $line=@(($stdout -split '\r?\n') -match '^headless frames=')
                if($line.Count -ne 1){throw 'Expected one state line'}
                $state=$line[0] -replace ' elapsed_ms=\d+',''
                if(!$script:referenceState){$script:referenceState=$state}
                if($state -cne $script:referenceState){throw "State mismatch at $work/$backend"}
            }
        } finally {
            if (!$LaunchReference) {
            # Keep the same canonical dependency paths and verified cache.
            # Move all writes and profile captures out between processes.
            foreach ($item in Get-ChildItem -LiteralPath $game -File) {
                if ($item.Extension -in '.bmp','.out','.err','.log') {
                    Move-Item -LiteralPath $item.FullName -Destination $result
                }
            }
            $save = Join-Path $game 'script/th_hsob/data'
            if (Test-Path -LiteralPath $save) { Move-Item -LiteralPath $save -Destination $result }
            }
        }
    }
    if (!$HSoB1xOnly) {
        foreach ($n in $scenes.Keys | Sort-Object) {
            $name = "stage1.bmp.f$n.bmp"
            & "$build/bin/dnc_graphics_test.exe" --compare-scene "$work/hsob-$backend-1/$name" "$work/hsob-$backend-2/$name" $scenes[$n]
            if ($LASTEXITCODE) { throw "$backend scene $n failed in $work" }
        }
        & "$build/bin/dnc_graphics_test.exe" --compare-scene "$work/hsob-$backend-1/stage1.bmp" "$work/hsob-$backend-2/stage1.bmp" stage
        if ($LASTEXITCODE) { throw "$backend stage failed in $work" }
    }
    if ($backend -eq 'vulkan' -and (!$Matrix -or $softwareReference)) {
        foreach ($scale in $scales) {
            foreach ($name in @('stage1.bmp') + @($scenes.Keys | ForEach-Object { "stage1.bmp.f$_.bmp" })) {
                & "$build/bin/dnc_graphics_test.exe" --compare-pixels "$work/hsob-d3d12-$scale/$name" "$work/hsob-vulkan-$scale/$name"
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
                    & "$build/bin/dnc_graphics_test.exe" --compare-pixels "$work/hsob-d3d12-$scale/$name" "$work/hsob-d3d11-$scale/$name"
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

$saved = $env:DNC_BACKEND
try {
    $env:DNC_BACKEND = $null
    $hasVulkan = (ConvertFrom-StringData (Invoke-Config '--list-backends')).vulkan -eq '1'
    if (!$HSoB1xOnly) {
        Test-BackendSettings
        if ($hasVulkan) { Test-WooBackend vk '--backend=vulkan' vulkan }
        $env:DNC_BACKEND = 'd3d11'
        Test-WooBackend environment '' d3d11
        Test-WooBackend cli '--backend=d3d12' d3d12
        Test-WooBackend invalid '--backend=unknown' ''
        $env:DNC_BACKEND = 'unknown_env'
        Test-WooBackend invalid_env '' ''
        $env:DNC_BACKEND = $null
        Test-TextTransform
        python "$PSScriptRoot/geometry.py" $work
        if($LASTEXITCODE){throw "geometry failed in $work"}
    }
    if (!$PackageOnly) {
        $env:DNC_BACKEND = $null
        $base=$work
        $shared=(New-Item -ItemType Directory "$base/fixture").FullName
        $modes=@($Jit)
        $tiers=@($Simd)
        if($Matrix){
            if(!$HSoB1xOnly -or !$hasVulkan){throw 'Matrix requires 1x and all backends'}
            if($Integrated){throw 'Matrix uses WARP and the baseline hardware Vulkan adapter'}
            # Correctness only. Prepare one independent directory during the
            # other modes. No writable assets or cache files are shared.
            $game=(New-Item -ItemType Directory "$base/offline").FullName
            Copy-MatrixGame $game
            $script:offline=Start-Process -FilePath "$game/dnc.exe" -ArgumentList '--precompile . --simd=avx2' -WorkingDirectory $game -WindowStyle Hidden -PassThru -RedirectStandardOutput "$game/prepare.out" -RedirectStandardError "$game/prepare.err"
            # Overlap the longest software run with the hardware-only cases.
            # It owns a separate game tree and is joined at the cross-backend check.
            $softwareRoot=(New-Item -ItemType Directory "$base/software").FullName
            $Precompile=$false
            Test-HSoB d3d12 -LaunchReference
            $script:referenceState=$null
            . "$PSScriptRoot/reference.ps1"
            Copy-MatrixGame $shared
            $reference = Get-PlaytestReference hsob $shared
            $gold = if ($reference) { $reference.hsob } else {
                (Get-Content "$PSScriptRoot/binary64.json" -Raw | ConvertFrom-Json -AsHashtable).hsob
            }
            $tiers='scalar','sse2','avx2'
            $modes='off','sync','async','prepared'
        }
        foreach($mode in $modes){
            if($Matrix){
                $Precompile=$mode -eq 'prepared'
                $Jit=if($Precompile){'async'}else{$mode}
                if($Precompile){
                    $shared=Join-Path $base 'offline'
                }
            }
            foreach($tier in $tiers){
                $Simd=$tier
                if($Matrix){$work=(New-Item -ItemType Directory "$base/$mode-$tier").FullName}
                $softwareReference=$Matrix -and $mode -eq 'async' -and $tier -eq 'avx2'
                if(!$Matrix -or $softwareReference){
                    Test-HSoB d3d12
                    Test-HSoB d3d11
                }
                if ($hasVulkan) { Test-HSoB vulkan }
                if($Matrix){
                    $backends=if($softwareReference){'d3d12','d3d11','vulkan'}else{'vulkan'}
                    $verified=foreach($api in $backends){
                        $folder=Join-Path $work "hsob-$api-1"
                        $shots=@(Get-ChildItem -LiteralPath $folder -File -Filter 'stage1*.bmp')
                        if($shots.Count -ne $gold[$api].Count){throw "Incomplete captures at $folder"}
                        foreach($file in $shots){
                            $hash=(Get-FileHash -LiteralPath $file.FullName).Hash
                            if($hash -cne $gold[$api][$file.Name].ToUpperInvariant()){throw "Mismatch $($file.FullName)"}
                            [pscustomobject]@{backend=$api;name=$file.Name;hash=$hash;path=$file.FullName}
                        }
                    }
                    $verified|Select-Object backend,name,hash|Export-Csv -LiteralPath "$work/images.csv"
                    # All hashes and state are verified before discarding successful captures.
                    foreach($image in $verified){
                        $expected=[IO.Path]::Combine($work,"hsob-$($image.backend)-1",$image.name)
                        if([IO.Path]::GetFullPath($image.path) -cne $expected){throw 'Unexpected capture path'}
                        Remove-Item -LiteralPath $image.path
                    }
                    "binary64 verified $mode $tier images=$($verified.Count) state identical"
                }
            }
        }
    }
} finally {
    if ($Matrix -and $script:software) {
        $script:software.Process.WaitForExit()
        $script:software.Process.Dispose()
    }
    if ($Matrix -and $script:offline) {
        $script:offline.WaitForExit()
        $script:offline.Dispose()
    }
    $env:DNC_BACKEND = $saved
}

if ($Matrix -and $HSoB1xOnly) {
    # Reached only after every backend, capture, restart and state assertion.
    foreach ($name in 'fixture','offline','software') {
        $target=Get-Item -LiteralPath (Join-Path $base $name)
        if ($target.Parent.FullName -cne $base -or $target.Parent.Parent.FullName -cne (Get-Item $build).FullName -or
            $target.Parent.Name -notmatch '^(woo|captures)-[0-9a-f-]{36}$' -or
            ($target.Parent.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            ($target.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            (Get-ChildItem -LiteralPath $target.FullName -Recurse -Force -Attributes ReparsePoint)) {
            throw "Unexpected fixture path $target"
        }
        Remove-Item -LiteralPath $target.FullName -Recurse -Force
    }
}
