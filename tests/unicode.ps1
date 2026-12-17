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
Copy-Item -LiteralPath $Exe -Destination "$work/dnh_woo2.exe"

function Test-Package([string]$Expected, [bool]$Failure = $false) {
    $process = Start-Process -FilePath "$work/dnh_woo2.exe" -WorkingDirectory $work -ArgumentList '--headless --frames 3' -NoNewWindow -PassThru -Wait -RedirectStandardOutput "$work/out" -RedirectStandardError "$work/err"
    $bytes = [IO.File]::ReadAllBytes("$work/dnh_woo2.log")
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
foreach ($a in $encodings) {
    [IO.File]::WriteAllText("$work/th_dnh.def", "package.script.main=test.dnh`r`nwindow.title=日本語`r`n", $a)
    [IO.File]::WriteAllText("$work/test.dnh", $main, $a)
    foreach ($b in $encodings) {
        [IO.File]::WriteAllText("$work/part.txt", 'function CheckPart() { WriteLog("確認ｶ"); }', $b)
        Test-Package '(?s)確認ｶ.*本文ｶ'
    }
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
Write-Output "36 encoding pairs, Unicode operations, save/load, nested and duplicate includes and parent diagnostics passed"

# A dependency-only change must invalidate the entry even when the file
# size and timestamp do not change. The line map must survive a cache hit.
function Test-CacheRun([string]$Text, [bool]$Hit, [switch]$Bypass) {
    $arguments='--headless --frames 3 --profile'
    if ($Bypass) { $arguments+=' --no-script-cache' }
    $run=Start-Process -FilePath "$work/dnh_woo2.exe" -WorkingDirectory $work -ArgumentList $arguments -NoNewWindow -PassThru -Wait -RedirectStandardOutput "$work/out" -RedirectStandardError "$work/err"
    $profile=Get-Content "$work/err" -Raw
    $log=Get-Content "$work/dnh_woo2.log" -Encoding utf8 -Raw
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
