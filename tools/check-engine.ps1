$ErrorActionPreference = 'Stop'
$engine = Join-Path (Split-Path $PSScriptRoot) 'engine'
$files = @(
    if (Test-Path -LiteralPath $engine -PathType Container) {
        Get-ChildItem -LiteralPath $engine -File -Recurse | Where-Object {
            $_.Extension -in '.c', '.cc', '.cpp', '.cxx', '.cppm', '.ccm', '.cxxm', '.ixx', '.h', '.hh', '.hpp', '.hxx', '.inl', '.ipp', '.tpp'
        }
    }
)
if (!$files.Count) {
    Write-Host 'No engine sources found. Skipping checks.'
    exit 0
}

$llvm = 'C:\Program Files\LLVM\bin'
$winlibs = 'C:/Project/tools/mingw64-x86_64'
$triple = 'x86_64-w64-mingw32'
$sysroot = "$winlibs/$triple"
$cpp = "$winlibs/include/c++/16.2.0"
$gcc = "$winlibs/lib/gcc/$triple/16.2.0"
$flags = @(
    '--target=x86_64-w64-windows-gnu', "--sysroot=$sysroot"
    '-nostdlibinc', "-I$engine", '-D_UCRT'
    "-isystem$sysroot/include", "-isystem$winlibs/include"
    "-idirafter$gcc/include", "-idirafter$gcc/include-fixed"
)

foreach ($file in $files) {
    & "$llvm\clang-format.exe" --dry-run --Werror $file.FullName
    if ($LASTEXITCODE) { exit $LASTEXITCODE }

    # Use an explicit command line, independent of any ambient compilation database.
    $lang = @(
        '-x', 'c++', '-std=c++26', '-Wno-pragma-once-outside-header', '-nostdinc++'
        "-isystem$cpp", "-isystem$cpp/$triple", "-isystem$cpp/backward"
    )
    if ($file.Extension -eq '.c') { $lang = @('-x', 'c', '-std=c23') }
    & "$winlibs/bin/cmake.exe" -E env --unset=CPATH --unset=CPLUS_INCLUDE_PATH --unset=C_INCLUDE_PATH --unset=INCLUDE `
        "$llvm\clang-tidy.exe" $file.FullName --quiet '--warnings-as-errors=*' `
        --extra-arg=--target=x86_64-w64-windows-gnu "--extra-arg=--sysroot=$sysroot" '--' @lang @flags
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
