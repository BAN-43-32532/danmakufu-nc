param([Parameter(Mandatory)][string]$Database)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if ((Get-Item "$root/tool/legacy.tsv").Length) { throw "Nonempty legacy inventory" }
foreach ($item in (Get-Content -Raw -LiteralPath $Database | ConvertFrom-Json)) {
    $name = [IO.Path]::GetFullPath($item.file, $item.directory)
    if ($name -match '[\\/]source[\\/](GcLib|TouhouDanmakufu)[\\/]') { throw $name }
}
$buildFiles = @("$root/CMakeLists.txt","$root/test/CMakeLists.txt") + (Get-ChildItem "$root/cmake" -Filter '*.cmake' -File -Recurse).FullName
foreach ($file in $buildFiles) {
    $source = [IO.File]::ReadAllText($file)
    if ($source -match '(?s)target_(?:link_libraries|sources|include_directories)\s*\(\s*dnc_engine\b[^)]*(?:woo_(?:common|base)|(?:GcLib|TouhouDanmakufu)/|\$\{(?:common|executor|gstd|config)\})') { throw $file }
}
foreach ($folder in 'engine','app','test','tool','source/GcLib','source/TouhouDanmakufu') {
    if (!(Test-Path "$root/$folder")) { continue }
    foreach ($file in (Get-ChildItem "$root/$folder" -File -Recurse)) {
        if ($file.Extension -notmatch '^\.(cppm?|hpp|h|c|cc|cxx|inc|rc|ipp|inl|tpp|hxx|hh)$') { continue }
        $code = [IO.File]::ReadAllText($file.FullName)
        if ($folder.StartsWith('source/') -or $code -match '(?m)^\s*#\s*include\s*[<"](?:[^>"]*[/\\])?(?:GcLib|TouhouDanmakufu|gstd|directx)[/\\]' -or
            $code -cmatch '\b\w+::(?:CreateInstance|GetInstance|GetBase|DeleteInstance)\s*\(' -or
            ($folder -eq 'engine' -and $code -cmatch '(?m)\b(?:gstd|directx|woo)::|^\s*(?:export\s+)?import\s+(?:woo|gstd)\b')) { throw $file.FullName }
    }
}
