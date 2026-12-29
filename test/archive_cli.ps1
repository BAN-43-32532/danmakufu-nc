param([string]$Exe)
$ErrorActionPreference = 'Stop'
$root = [IO.Directory]::CreateTempSubdirectory('dnc-cli-').FullName
function Invoke-Archive([string[]]$Command,[int]$Expected = 0) {
    $start = [Diagnostics.ProcessStartInfo]::new($Exe)
    foreach ($arg in $Command) { $start.ArgumentList.Add($arg) }
    $start.UseShellExecute=$false
    $start.CreateNoWindow=$true
    $start.RedirectStandardOutput=$true
    $start.RedirectStandardError=$true
    $start.StandardOutputEncoding=[Text.Encoding]::UTF8
    $start.StandardErrorEncoding=[Text.Encoding]::UTF8
    $start.WorkingDirectory=$root
    $p=[Diagnostics.Process]::Start($start)
    $stdout=$p.StandardOutput.ReadToEndAsync()
    $stderr=$p.StandardError.ReadToEndAsync()
    if (!$p.WaitForExit(15000)) { $p.Kill($true); throw 'CLI timeout' }
    $script:diagnostic=$stderr.Result
    if ($p.ExitCode -ne $Expected) { throw "$Command exit $($p.ExitCode) $diagnostic" }
    $stdout.Result
    $p.Dispose()
}
# Fixed reference records use stored per-entry parameters independent of the writer.
$fixtures = @{
    valid = 'aq/cBqjuYBPHeSzbkkQojV8RxHdo3ZBDxalcD10cNvIg4Uei+VgDbSTy3oUktir7e02uaRtluAh0r7lWeeCrleNVuul7vO4hFMU6bfitFerZoLOble04jVnqDCl2n9AFuqkhl4Q3hK1YC4hhLN8s6OxXzw3+'
    blank = 'aq/cBqjuYBPHeSzbkkQojV8RxHc23ZBD1alcD7rpu77uIZTCOm2IEe64xFs6xpBt3hWk1ZM79qWDYbxfaddA'
    escape = 'aq/cBqjuYBPHeSzbkkQojV8RxHdo3ZBD2qlcD10cNvIg4Uei+VgDbSTy3oUktir7e02uaRtluAh0r7lWeeCrleNVuuktGq9P9LdaDQBgc4CpzdJsFLxH0YNuobWYOTiyKob6F8NvijWlBuZUJBM='
    drive = 'aq/cBqjuYBPHeSzbkkQojV8RxHdo3ZBDxqlcD10cNvIg4Uei+VgDbSTy3oUktir7e02uaRtluAh0r7lWeeCrleNVuuktGq9PNIdKDXA9RAg/CHliqgeqUFzFtIVXclAbJsV6W+HjeEabe8J83dHmW+h+'
    early = 'aq/cBqjuYBPHeSzbkkQojV8RxHdo3ZBD06lcD10cNvIg4Uei+VgDbSTy3oUktir7e02uaRtluAh0r7lWeeCrleNVuum7v+4hlME6bYgRbr3EXpKZeM9+0eIXSh09Y5appmIi8tI5Ng=='
    far = 'aq/cBqjuYBPHeSzbkkQojV8RxHdo3ZBD06lcD10cNvIg4Uei+VgDbSTy3oUktir7e02uaRtluAh0r7lWeeCrleNVuum7v+4hlME6bYgRbr3EXpKZeM9+0eIXSs0PXKn2Fr4i7S49Vw=='
    delta = 'aq/cBqjuYBPHeSzbkkQojV8RxHdo3ZBD06lcD10cNvIg4Uei+VgDbSTy3oUktir7e02uaRtluAh0r7lWeeCrleNVuum7v+4hlME6bYgRbr3EXpKZcM9+0eIXSh0zY5appmIi8uY5NA=='
    broken = 'aq/cBqjuYBPHeSzbkkQojV8RxHdo3ZBD06lcD10cNvIg4Uei+VgDbSTy3oUktir7e02uaRtluAh0r7lWeeCrleNUuum7v+4hlME6bYgRbr3EXpKZeM9+0eIXSh0zY5appmIi8ug5Nw=='
}
try {
    $help=Invoke-Archive @('--help')
    if (!$help.Contains('dnc_archiver pack') -or (Invoke-Archive @('--allow-multiple','--help')) -cne $help) { throw 'Help' }
    Invoke-Archive @('--invalid-option','--allow-multiple') 2
    foreach ($item in @{utf8='弾幕龙🌟';cp932='弾幕風';cp936='简体龙'}.GetEnumerator()) {
        $name=$item.Value+'.txt'
        $encoding=$item.Key
        $format="--format=$encoding"
        [IO.File]::WriteAllText("$root/$name",'archive')
        Invoke-Archive @('pack','index.dat',$name,$format)
        foreach ($mode in $format,'--format=auto') {
            if (!(Invoke-Archive @('list','index.dat',$mode)).StartsWith($name+[char]9)) { throw $encoding }
        }
        Invoke-Archive @('verify','index.dat',$format)
        Invoke-Archive @('unpack','index.dat',$encoding,$format)
        if ([IO.File]::ReadAllText("$root/$encoding/$name") -cne 'archive') { throw 'Content' }
        if ($encoding -ne 'utf8') { Invoke-Archive @('list','index.dat','--format=utf8') 1; continue }
        $data=[IO.File]::ReadAllBytes("$root/index.dat")
        $pos=[Convert]::ToHexString($data).IndexOf([Convert]::ToHexString([Text.Encoding]::UTF8.GetBytes($name)))/2
        foreach ($bad in 'C080','EDA080','F4908080') {
            [Convert]::FromHexString($bad).CopyTo($data,[int]$pos)
            [IO.File]::WriteAllBytes("$root/index.dat",$data)
            Invoke-Archive @('verify','index.dat',$format) 1
        }
    }
    [void][IO.Directory]::CreateDirectory("$root/ph3sx")
    [IO.File]::WriteAllBytes("$root/ph3sx/empty",[byte[]]@())
    [IO.File]::WriteAllBytes("$root/ph3sx/small",[byte[]](0..126))
    [IO.File]::WriteAllText("$root/ph3sx/script.dnh",('z'*8192))
    foreach ($kind in 'ph3sx','ph3sx-sp') {
        $key='--key=cli fixture'
        $format="--format=$kind"
        $dat="$kind.dat"
        Invoke-Archive @('pack',$dat,'ph3sx',$format,$key)
        Invoke-Archive @('list',$dat,$format,$key)
        Invoke-Archive @('verify',$dat,$format,$key)
        Invoke-Archive @('unpack',$dat,"$kind-out",$format,$key)
        if ($kind -eq 'ph3sx-sp') { Invoke-Archive @('pack',$dat,'ph3sx',$format) }
        Invoke-Archive @('list',$dat)
        Invoke-Archive @('verify',$dat)
        Invoke-Archive @('unpack',$dat,"$kind-auto-out")
        Invoke-Archive @('list',$dat,$format,'--key=wrong') 1
        Invoke-Archive @('verify',$dat,'--key=wrong') 1
        Invoke-Archive @('unpack',$dat,'wrong','--key=wrong') 1
        Invoke-Archive @('list',$dat,'--key=') 2
        Invoke-Archive @('list',$dat,'--format=utf16',$key) 1
        foreach ($file in 'empty','small','script.dnh') {
            $hash=(Get-FileHash -LiteralPath "$root/ph3sx/$file").Hash
            foreach ($folder in "$kind-out","$kind-auto-out") {
                if ((Get-FileHash -LiteralPath "$root/$folder/ph3sx/$file").Hash -ne $hash) { throw $file }
            }
        }
    }
    $ref="$root/reference.dat"
    foreach ($case in 'blank','valid','truncated','short','damaged','private','drive','early','far','delta','broken','escape') {
        $bytes=[Convert]::FromBase64String(($fixtures[$case] ?? $fixtures.valid))
        switch ($case) {
            truncated { $bytes=$bytes[0..26] }
            short { $bytes=$bytes[0..($bytes.Length-2)] }
            damaged { $bytes[-1]=$bytes[-1] -bxor 1 }
            private { $bytes=[Text.Encoding]::ASCII.GetBytes(('private'*20)) }
        }
        [IO.File]::WriteAllBytes($ref,$bytes)
        if ($case -in 'blank','valid') {
            Invoke-Archive @('verify',$ref)
            Invoke-Archive @('unpack',$ref,$case,'--key=Mima for Touhou 18')
        } else { Invoke-Archive @('verify',$ref) 1 }
    }
    if ((Get-Item "$root/blank/blank").Length -or [IO.File]::ReadAllText("$root/valid/資料/星🌟.dnh") -cne ('script'*800)) { throw 'Record parameters' }
    Invoke-Archive @('unpack',$ref,'unsafe') 1
    if (Test-Path "$root/escape") { throw 'Escaped' }
    Invoke-Archive @('pack',$ref,'ph3sx','--format=ph3sx')
    if (![Convert]::ToHexString([IO.File]::ReadAllBytes($ref)).StartsWith('6AAFDC06A8EE6013C7792CDB9244288D5D11C477')) { throw 'Header' }
    Invoke-Archive @('verify',$ref)
    [void][IO.Directory]::CreateDirectory("$root/scripts")
    [IO.File]::WriteAllText("$root/scripts/stage..01.dnh",('z'*8192))
    Invoke-Archive @('pack',$ref,'scripts')
    Invoke-Archive @('list',$ref,'--format=ph3sx') 1
    $listing=Invoke-Archive @('list',$ref)
    if (!$listing.StartsWith("scripts/stage..01.dnh"+[char]9+"8192"+[char]9) -or !$listing.EndsWith([string][char]9+"zlib"+[char]10)) { throw $listing }
    $bytes=[IO.File]::ReadAllBytes($ref)
    $bytes[-1]=$bytes[-1] -bxor 1
    [IO.File]::WriteAllBytes($ref,$bytes)
    if ((Invoke-Archive @('verify',$ref) 1) -or !$diagnostic.Contains('scripts/stage..01.dnh')) { throw 'Diagnostic' }
} finally {
    if ((Split-Path $root -Leaf).StartsWith('dnc-cli-') -and (Split-Path $root) -eq [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetTempPath())) {
        Remove-Item -LiteralPath $root -Recurse -Force
    }
}
