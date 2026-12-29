#Requires -Version 7.2
# Read existing headless outputs. The HSoB hashes are device-specific
# (D3D WARP and the captured NVIDIA Vulkan driver), so this is opt-in.
[CmdletBinding()]
param([string[]]$HSoB = @(), [string[]]$Dlw = @(), [string]$DlwRoot, [string]$HSoBRoot)
$ErrorActionPreference = 'Stop'
if (!$HSoB.Count -and !$Dlw.Count) { throw 'Supply HSoB capture directories or DLW stdout files.' }
$gold = Get-Content -LiteralPath "$PSScriptRoot/binary64.json" -Raw | ConvertFrom-Json -AsHashtable
. "$PSScriptRoot/reference.ps1"
if ($DlwRoot) {
    $reference = Get-PlaytestReference dlw $DlwRoot -Second
    if ($reference) { $gold.dlw = $reference.dlw }
}
if ($HSoBRoot) {
    $reference = Get-PlaytestReference hsob $HSoBRoot
    if ($reference) { $gold.hsob = $reference.hsob }
}
$images = 0
foreach ($folder in $HSoB) {
    foreach ($backend in $gold.hsob.Keys) {
        $dir = Join-Path $folder "hsob-$backend-1"
        $files = @(Get-ChildItem -LiteralPath $dir -Filter 'stage1*.bmp' -File)
        $expected = $gold.hsob[$backend]
        if ($files.Count -ne $expected.Count) { throw "Incomplete capture set in $dir" }
        foreach ($file in $files) {
            if ((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -ne $expected[$file.Name]) {
                throw "Image mismatch $($file.FullName)"
            }
            ++$images
        }
    }
}
foreach ($file in $Dlw) {
    $line = @(Get-Content -LiteralPath $file | Where-Object { $_ -match '^headless frames=' })
    if ($line.Count -ne 1) { throw "Expected one state line in $file" }
    $state = $line[0] -replace ' elapsed_ms=\d+', ''
    if ($gold.dlw -cnotcontains $state) { throw "Unexpected DLW state in $file -- $state" }
}
"binary64 verified images=$images states=$($Dlw.Count)"
