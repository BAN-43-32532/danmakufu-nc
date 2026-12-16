#Requires -Version 7.2
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$engine = Join-Path $root 'engine'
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
$gnu = @('--target=x86_64-w64-windows-gnu', "--sysroot=$sysroot")
$clean = @('-E', 'env', '--unset=CPATH', '--unset=CPLUS_INCLUDE_PATH', '--unset=C_INCLUDE_PATH', '--unset=INCLUDE')
$flags = @(
    '-nostdlibinc', "-I$engine", '-D_UCRT', '-DDR_MP3_NO_STDIO', '-DOV_EXCLUDE_STATIC_CALLBACKS'
    "-isystem$root/third_party/xsimd/include", "-isystem$root/third_party/ogg/include", "-isystem$root/third_party/vorbis/include", "-isystem$root/third_party/dr_mp3"
    "-isystem$root/third_party/sdl3/include", "-isystem$root/third_party/sdl3/src/video/khronos", "-isystem$root/third_party/zlib", "-isystem$root/third_party/libdeflate"
    "-isystem$sysroot/include", "-isystem$winlibs/include"
    "-idirafter$gcc/include", "-idirafter$gcc/include-fixed"
)
$cxx = @(
    '-std=c++26', '-nostdinc++', '-Wno-pragma-once-outside-header'
    "-isystem$cpp", "-isystem$cpp/$triple", "-isystem$cpp/backward"
)

foreach ($file in $files) {
    & "$llvm\clang-format.exe" --dry-run --Werror $file.FullName
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}

# Clang and GCC use different BMI formats. Build a fresh Clang graph in dependency order.
$bmi = [IO.Directory]::CreateDirectory((Join-Path $root ('build/bmi-' + [guid]::NewGuid()))).FullName
try {
    $modules = @{}
    foreach ($file in $files) {
        $text = Get-Content -LiteralPath $file.FullName -Raw
        if ($text -match '(?m)^export module ([\w.]+);') { $modules.Add($Matches[1], $file) }
    }
    $pcm = "-fprebuilt-module-path=$bmi"
    while ($modules.Count) {
        $before = $modules.Count
        foreach ($name in @($modules.Keys)) {
            $file = $modules[$name]
            $imports = Select-String -LiteralPath $file.FullName -Pattern '^(?:export )?import ([\w.]+);'
            if ($imports | Where-Object { $modules.ContainsKey($_.Matches[0].Groups[1].Value) }) { continue }
            Write-Host "Precompile $name"
            & "$winlibs/bin/cmake.exe" @clean "$llvm\clang++.exe" @gnu @cxx @flags $pcm -x c++-module --precompile $file.FullName -o "$bmi/$name.pcm"
            if ($LASTEXITCODE) { throw "BMI failed: $name" }
            $modules.Remove($name)
        }
        if ($before -eq $modules.Count) { throw 'Circular module dependency' }
    }

    # The PCM graph is immutable here. Keep LLVM's per-process working sets bounded.
    $throttle = [Math]::Clamp([Environment]::ProcessorCount, 1, 6)
    Write-Host "clang-tidy parallelism=$throttle"
    $failed = @($files | ForEach-Object -Parallel {
        $ErrorActionPreference = 'Stop'
        $file = $_
        $winlibs = $using:winlibs
        $llvm = $using:llvm
        $sysroot = $using:sysroot
        $root = $using:root
        $clean = $using:clean
        $gnu = $using:gnu
        $cxx = $using:cxx
        $pcm = $using:pcm
        $flags = $using:flags
        try {
            Write-Host "Check $($file.Name)"
            $lang = @('-x', 'c++') + $cxx + $pcm
            if ($file.Name -in 'com.hpp','image.cpp','probe.cpp','d3d12.cpp','d3d11.cpp','vulkan.cpp','text.cpp','shader.cpp') { $lang += '-DWIDL_C_INLINE_WRAPPERS' }
            if ($file.Name -in 'system.cpp','com.hpp','image.cpp','probe.cpp','d3d12.cpp','d3d11.cpp','vulkan.cpp','text.cpp','shader.cpp') { $lang += '-DCINTERFACE', '-DCOBJMACROS' }
            if ($file.Directory.Name -eq 'simd') {
                $lang += '-ffp-contract=off'
                $lang += switch -Wildcard ($file.Name) {
                    'avx512_logic.cpp' { '-mno-fma'; '-mavx512f' }
                    'avx512_media.cpp' { '-mavx512f'; '-mfma' }
                    'avx2_logic.cpp' { '-mavx2'; '-mno-fma' }
                    'avx2_media.cpp' { '-mavx2'; '-mfma' }
                    'sse41_*.cpp' { '-msse4.1' }
                    'sse2_*.cpp' { '-msse2' }
                    default { '-mno-fma' }
                }
            }
            if ($file.Name -eq 'jobs.cpp') { $lang += '-D_WIN32_WINNT=0x0A00' }
            if ($file.Name -eq 'log.cpp') {
                $lang += "-isystem$root/third_party/spdlog/include", '-DSPDLOG_COMPILED_LIB', '-DSPDLOG_USE_STD_FORMAT', '-DSPDLOG_DISABLE_DEFAULT_LOGGER', '-DSPDLOG_NO_EXCEPTIONS'
            }
            if ($file.Extension -eq '.c') { $lang = @('-x', 'c', '-std=c23') }
            $diagnostics = & "$winlibs/bin/cmake.exe" @clean "$llvm\clang-tidy.exe" $file.FullName --quiet '--warnings-as-errors=*' `
                --extra-arg=--target=x86_64-w64-windows-gnu "--extra-arg=--sysroot=$sysroot" '--' @gnu @lang @flags 2>&1
            $code = $LASTEXITCODE
            if ($diagnostics) { Write-Host ($diagnostics -join [Environment]::NewLine) }
            if ($code) { $file.FullName }
        } catch {
            Write-Host ($_ | Out-String)
            $file.FullName
        }
    } -ThrottleLimit $throttle)
    if ($failed.Count) { throw "clang-tidy failed: $($failed -join ', ')" }
} finally {
    Get-ChildItem -LiteralPath $bmi -File | Remove-Item
    Remove-Item -LiteralPath $bmi
}
