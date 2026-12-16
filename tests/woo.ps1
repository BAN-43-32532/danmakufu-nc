# Run the Release executor against an isolated Woo package. No game assets are required.
$ErrorActionPreference = 'Stop'
$build = Join-Path (Split-Path $PSScriptRoot) build
$work = (New-Item -ItemType Directory -Path (Join-Path $build ('woo-' + [guid]::NewGuid()))).FullName
Copy-Item -LiteralPath (Join-Path $build 'bin/dnh_woo2.exe') -Destination $work
Set-Content -LiteralPath "$work/th_dnh.def" -Encoding ascii -Value @(
    'package.script.main = test.dnh', 'window.title = WARP', 'screen.width=640', 'screen.height=480'
)
Set-Content -LiteralPath "$work/dnh_woo2.ini" -Encoding ascii -Value 'backend=unknown_from_ini'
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

$saved = $env:DNH_BACKEND
try {
    $env:DNH_BACKEND = $null
    Test-WooBackend ini '' d3d12
    $env:DNH_BACKEND = 'd3d11'
    Test-WooBackend environment '' d3d11
    Test-WooBackend cli '--backend=d3d12' d3d12
    Test-WooBackend invalid '--backend=unknown' ''
    $env:DNH_BACKEND = 'unknown_env'
    Test-WooBackend invalid_env '' ''
} finally {
    $env:DNH_BACKEND = $saved
}
