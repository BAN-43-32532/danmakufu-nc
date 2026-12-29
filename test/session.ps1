param([Parameter(Mandatory)][string]$Exe)
$ErrorActionPreference='Stop'
$root=Join-Path (Split-Path (Split-Path $Exe)) '.tmp'
$dir=New-Item -ItemType Directory -Path (Join-Path $root ('session-'+[guid]::NewGuid()))
try {
    [void](New-Item -ItemType HardLink -Path "$dir/session.exe" -Target $Exe)
    Set-Content "$dir/th_dnh.def" 'package.script.main = session.dnh' -Encoding ascii
    Set-Content "$dir/session.dnh" -Encoding ascii -Value @"
#TouhouDanmakufu[Package]
#Title["Restart"]
#Text["Session test"]
let n=0;
@Initialize { WriteLog("fresh session"); }
@MainLoop { n=n+1; yield; }
"@
    Push-Location -LiteralPath $dir.FullName
    try {
        & "$dir/session.exe" --empty-output
        if($LASTEXITCODE -ne 42){throw "Empty output guard failed ($LASTEXITCODE)"}
        & "$dir/session.exe"
        if($LASTEXITCODE){throw "Session failed in $dir ($LASTEXITCODE)"}
        Add-Content -LiteralPath "$dir/session.dnh" -Encoding ascii -Value 'task Broken( {'
        & "$dir/session.exe" --startup-error
        if($LASTEXITCODE){throw "Startup error exit failed in $dir ($LASTEXITCODE)"}
    } finally {Pop-Location}
} finally {
    if ($dir.Parent.FullName -cne (Resolve-Path $root).Path -or $dir.Name -notmatch '^session-[0-9a-f-]{36}$' -or
        ($dir.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        (Get-ChildItem -LiteralPath $dir.FullName -Force -Recurse -Attributes ReparsePoint)){throw 'Unexpected fixture'}
    Remove-Item -LiteralPath $dir.FullName -Recurse -Force
}
