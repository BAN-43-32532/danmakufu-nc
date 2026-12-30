param([Parameter(Mandatory)][string]$Exe)
$ErrorActionPreference = 'Stop'
[Text.Encoding]::RegisterProvider([Text.CodePagesEncodingProvider]::Instance)
$encodings = @(
    [Text.Encoding]::GetEncoding(932),
    [Text.UTF8Encoding]::new($false, $true),
    [Text.Encoding]::Unicode,
    [Text.Encoding]::BigEndianUnicode,
    [Text.UTF8Encoding]::new($true, $true),
    [Text.UnicodeEncoding]::new($false, $false, $true)
)
$work = (New-Item -ItemType Directory -Path ("unicode-" + [guid]::NewGuid())).FullName
Copy-Item -LiteralPath $Exe -Destination "$work/dnc.exe"

function Test-Package([string]$Expected, [bool]$Failure = $false, [string]$Page = '') {
    Remove-Item -LiteralPath "$work/dnc.log" -ErrorAction SilentlyContinue
    $process = Start-Process -FilePath "$work/dnc.exe" -WorkingDirectory $work -ArgumentList "--headless --mute=1 --frames 3 $Page" -NoNewWindow -PassThru -Wait -RedirectStandardOutput "$work/out" -RedirectStandardError "$work/err"
    $bytes = [IO.File]::ReadAllBytes("$work/dnc.log")
    $log = [Text.UTF8Encoding]::new($false,$true).GetString($bytes)
    if (($process.ExitCode -ne 0) -ne $Failure -or $log -notmatch $Expected) {
        throw "$work exit=$($process.ExitCode) expected=$Expected $log"
    }
}

$main = @'
#東方弾幕風[Package]
#Title["日本語"]
#Text["ｶ漢字"]
#include "./part.txt"
@Initialize {
    CheckPart();
    WriteLog("本文ｶ");
}
@MainLoop {}
'@
# The in-process IncludeExpander test covers all 36 pairs. Exercise both roles for every encoding here.
foreach ($pair in @(@(0, 0), @(1, 2), @(2, 1), @(3, 4), @(4, 3), @(5, 5))) {
    $a = $encodings[$pair[0]]
    $b = $encodings[$pair[1]]
    [IO.File]::WriteAllText("$work/th_dnh.def", "package.script.main=test.dnh`r`nwindow.title=日本語`r`n", $a)
    [IO.File]::WriteAllText("$work/test.dnh", $main, $a)
    [IO.File]::WriteAllText("$work/part.txt", 'function CheckPart() { WriteLog("確認ｶ"); }', $b)
    Test-Package '(?s)確認ｶ.*本文ｶ'
}
$checks = @'
function CheckPart() {
    let s = "A𠀋🌟日";
    assert(length(s) == 4, "length");
    assert(s[1] == '𠀋', "index");
    assert(s[1..3] == "𠀋🌟", "slice");
    assert(erase(s,1) == "A🌟日", "erase");
    assert(append("A",'🌟') == "A🌟", "append");
    assert(concatenate("𠀋","🌟") == "𠀋🌟", "join");
    let path = GetCurrentScriptDirectory() ~ "roundtrip.dat";
    CreateCommonDataArea("unicode");
    SetAreaCommonData("unicode","string",s);
    SetAreaCommonData("unicode","single",s[1]);
    assert(SaveCommonDataAreaA2("unicode",path),"save");
    assert(LoadCommonDataAreaA2("reloaded",path),"load");
    assert(GetAreaCommonData("reloaded","string","") == s,"stored string");
    assert(GetAreaCommonData("reloaded","single",'?') == '𠀋',"stored character");
    WriteLog(s);
}
'@
[IO.File]::WriteAllText("$work/part.txt", $checks, $encodings[3])
Test-Package 'A𠀋🌟日'
[IO.File]::WriteAllText("$work/part.txt", $checks.Replace('== 4','== 5'), $encodings[3])
Test-Package 'part\.txt[^\r\n]*line\(行\)=3\b' $true
[IO.File]::WriteAllText("$work/part.txt", $checks, $encodings[3])
[IO.File]::WriteAllText("$work/test.dnh", $main.Replace('CheckPart();','assert(false,"main");'), $encodings[0])
Test-Package 'test\.dnh[^\r\n]*line\(行\)=6\b' $true
[IO.File]::WriteAllText("$work/part.txt", "#include `"./nested.txt`"`r`n", $encodings[1])
[IO.File]::WriteAllText("$work/nested.txt", $checks.Replace('== 4','== 5'), $encodings[2])
[IO.File]::WriteAllText("$work/test.dnh", $main, $encodings[0])
Test-Package 'nested\.txt[^\r\n]*line\(行\)=3\b' $true
# Revisit only the line containing the directive. The scanner must keep skipped
# comments, strings, nested includes and duplicate paths out of the token stream.
$part = @'
/*
#include "./absent.txt"
*/
#include "./nested.txt"
#include "./nested.txt"
function CheckPart() { CheckNested(); }
'@
[IO.File]::WriteAllText("$work/part.txt", $part, $encodings[1])
[IO.File]::WriteAllText("$work/nested.txt", 'function CheckNested() { WriteLog("#include in string"); }', $encodings[2])
Test-Package '(?s)#include in string.*本文ｶ'
Write-Output "6 end-to-end encoding pairs, Unicode operations, save/load, nested and duplicate includes and parent diagnostics passed"

# A dependency-only change must invalidate the entry even when the file
# size and timestamp do not change. The line map must survive a cache hit.
function Test-CacheRun([string]$Text, [bool]$Hit, [switch]$Bypass) {
    $arguments='--headless --mute=1 --frames 3 --profile'
    if ($Bypass) { $arguments+=' --no-script-cache' }
    $run=Start-Process -FilePath "$work/dnc.exe" -WorkingDirectory $work -ArgumentList $arguments -NoNewWindow -PassThru -Wait -RedirectStandardOutput "$work/out" -RedirectStandardError "$work/err"
    $profile=Get-Content "$work/err" -Raw
    $log=Get-Content "$work/dnc.log" -Encoding utf8 -Raw
    if ($run.ExitCode -or $profile -notmatch 'cache_hits=(\d+) programs=(\d+)' -or $Matches[2] -eq '0' -or
        (($Matches[1] -eq $Matches[2]) -ne $Hit) -or !$log.Contains($Text)) { throw "$work $profile $Text" }
}
Test-CacheRun '#include in string' $true
$stamp=(Get-Item "$work/nested.txt").LastWriteTimeUtc
[IO.File]::WriteAllText("$work/nested.txt",'function CheckNested() { WriteLog("revision in string"); }',$encodings[2])
[IO.File]::SetLastWriteTimeUtc("$work/nested.txt",$stamp)
Test-CacheRun 'revision in string' $false
Test-CacheRun 'revision in string' $true
Test-CacheRun 'revision in string' $false -Bypass
Test-CacheRun 'revision in string' $true

# Verify UTF-8 stderr separately from the file logger.
[IO.File]::WriteAllText("$work/test.dnh", "#TouhouDanmakufu[Package]`n@MainLoop {`n    RaiseError(`"停止🌟`");`n}", $encodings[4])
Test-Package '停止🌟' $true
$diagnostic = [IO.File]::ReadAllText("$work/err", $encodings[1])
if (!$diagnostic.Contains('停止🌟') -or !$diagnostic.Contains('line(行)=3') -or !$diagnostic.Contains('RaiseError(')) {
    throw "Runtime diagnostic lost its message, line or source text. $diagnostic"
}
[IO.File]::WriteAllBytes("$work/test.dnh", [byte[]](255,254,97))
Test-Package 'Invalid text encoding' $true
[IO.File]::WriteAllText("$work/test.dnh", "#TouhouDanmakufu[Package]`n@Initialize {`n    WriteLog(`"unfinished`n}", $encodings[4])
Test-Package 'test\.dnh.*line\[3\]' $true

# GBK-only definition path, source and include. Test an ambiguous include again with a warm cache.
$gbk = [Text.Encoding]::GetEncoding(936)
[IO.File]::WriteAllText("$work/th_dnh.def", "package.script.main=国.dnh", $gbk)
[IO.File]::WriteAllText("$work/国.dnh", "#TouhouDanmakufu[Package]`n#include `"./part.txt`"`n@Initialize { CheckPart(); WriteLog(`"国`"); }`n@MainLoop {}", $gbk)
[IO.File]::WriteAllText("$work/part.txt", 'function CheckPart() { WriteLog("中"); }', $gbk)
Test-Package '(?s)中.*国' $false '--codepage=cp936'
[IO.File]::WriteAllText("$work/th_dnh.def", "package.script.main=test.dnh", $gbk)
[IO.File]::WriteAllText("$work/test.dnh", "#TouhouDanmakufu[Package]`n#include `"./part.txt`"`n@Initialize { CheckPart(); }`n@MainLoop {}", $gbk)
# A GBK-only sibling fixes the ANSI page even when both active files are ambiguous.
Test-CacheRun '中' $false
Test-CacheRun '中' $true
Move-Item -LiteralPath "$work/国.dnh" -Destination "$work/国.fixture"
Test-CacheRun 'ﾖﾐ' $false
Test-CacheRun 'ﾖﾐ' $true
[IO.File]::WriteAllText("$work/notice.dnh", '// 汉化', $gbk)
Test-CacheRun '中' $true
Move-Item -LiteralPath "$work/notice.dnh" -Destination "$work/notice.fixture"
Test-Package '中' $false '--codepage=cp936'
Test-Package 'ﾖﾐ' $false '--codepage=cp932'
Copy-Item (Join-Path (Split-Path $Exe) 'dnc_config.exe') -Destination $work
$p = Start-Process "$work/dnc_config.exe" -WorkingDirectory $work -ArgumentList '--script_codepage=cp936' -NoNewWindow -PassThru -Wait
if ($p.ExitCode -or (Test-Path "$work/config.dat")) { throw 'Codepage persistence' }
Test-Package '中'
Test-Package 'ﾖﾐ' $false '--codepage=auto'
Test-Package '中'
$p = Start-Process "$work/dnc.exe" -WorkingDirectory $work -ArgumentList '--headless --mute=1 --frames 1 --codepage=bad' -NoNewWindow -PassThru -Wait
if ($p.ExitCode -ne 1) { throw 'Accepted invalid codepage' }

Move-Item -LiteralPath "$work/国.fixture" -Destination "$work/国.dnh"
foreach ($case in @(@('--precompile 国.dnh',0), @('--precompile 国.dnh --codepage=cp932',1), @('--codepage=auto --precompile 国.dnh',0))) {
    $p = Start-Process "$work/dnc.exe" -WorkingDirectory $work -ArgumentList $case[0] -NoNewWindow -PassThru -Wait -RedirectStandardOutput "$work/out" -RedirectStandardError "$work/err"
    if ($p.ExitCode -ne $case[1] -or (Get-Content "$work/out" -Raw) -notmatch "failures=$($case[1])\s*$") {
        throw "GBK precompile $case $(Get-Content "$work/err" -Raw)"
    }
}
$effect = "// 国`nfloat4 ps(float2 uv:TEXCOORD0):COLOR0{return float4(uv,0,1);}`ntechnique Render { pass P0 { PixelShader=compile ps_3_0 ps(); } }"
[IO.File]::WriteAllText("$work/gbk.fx", $effect, $gbk)
foreach ($page in 'auto','cp936','cp932') {
    $p = Start-Process "$work/dnc.exe" -WorkingDirectory $work -ArgumentList "--precompile gbk.fx --codepage=$page" -NoNewWindow -PassThru -Wait -RedirectStandardOutput "$work/out" -RedirectStandardError "$work/err"
    if ($page -eq 'cp932') {
        if ($p.ExitCode -ne 1 -or (Get-Content "$work/err" -Raw) -notmatch 'invalid text encoding') { throw 'CP932 accepted GBK shader' }
    } elseif ($p.ExitCode -or (Get-Content "$work/out" -Raw) -notmatch 'shaders=1') { throw 'GBK shader compile failed' }
}
'CP936 definition path, package, include, warm cache, CLI precedence and offline script and shader compile passed'
# The same Shift-JIS bytes must address one key, even across a GBK comment.
$entry = '#TouhouDanmakufu[Package]' + "`n" + '#include "./part.txt"' + "`n" +
    '@Initialize { CreateCommonDataArea("System"); SetAreaCommonData("System","難易度",42); CheckPart(); } @MainLoop {}'
[IO.File]::WriteAllText("$work/test.dnh", $entry, $encodings[0])
$helper = 'function CheckPart(){ assert(GetAreaCommonData("System","難易度",0)==42,"key split"); WriteLog("難易度"); }'
[IO.File]::WriteAllBytes("$work/part.txt", $encodings[0].GetBytes($helper) + $gbk.GetBytes('// 国'))
$gbkKey = $gbk.GetString($encodings[0].GetBytes('難易度'))
Test-Package $gbkKey $false '--codepage=auto'
Test-Package '難易度' $false '--codepage=cp932'
Test-Package $gbkKey $false '--codepage=auto'
& "$PSScriptRoot/finish-fixture.ps1" -Root (Get-Location).Path -Directory $work
