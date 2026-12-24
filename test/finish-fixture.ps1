# Run only after the last assertion. A failed test leaves its inputs and diagnostics intact.
param(
    [Parameter(Mandatory)][string]$Root,
    [Parameter(Mandatory)][string]$Directory
)
$ErrorActionPreference = 'Stop'
$parent = Get-Item -LiteralPath $Root
$item = Get-Item -LiteralPath $Directory -Force
if (!$item.PSIsContainer -or !$parent.PSIsContainer -or $item.Parent.FullName -ne $parent.FullName -or
    $item.Name -notmatch '^(?:jit-package|unicode|replay-flow)-[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}$' -or
    ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
    !(Test-Path -LiteralPath (Join-Path $item.FullName 'dnc.exe') -PathType Leaf) -or
    (Get-ChildItem -LiteralPath $item.FullName -Force -Recurse -Attributes ReparsePoint)) {
    throw "Unexpected test directory $Directory"
}
Remove-Item -LiteralPath $item.FullName -Recurse -Force
