# Select using only the staged input bytes, before inspecting any runtime output.
function Get-PlaytestReference {
    param([ValidateSet('dlw','hsob')][string]$Game, [string]$Folder, [switch]$Second)
    $archive = Get-Content -LiteralPath "$PSScriptRoot/reference.json" -Raw | ConvertFrom-Json -AsHashtable
    $digest = python -B "$PSScriptRoot/reference.py" $Game $Folder
    if ($LASTEXITCODE) { throw "Unable to identify $Game inputs" }
    if ($digest -cne $archive.inputs[$Game]) { return }
    if ($Second -and (Get-FileHash -LiteralPath "$Folder/replay/DLW_replay2.dat").Hash -ne $archive.inputs.replay2) {
        return
    }
    Write-Host "Using $Game regression inputs $digest"
    return $archive
}
