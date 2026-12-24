# Standalone AVX2 comparison. Compile the common driver once at the baseline ISA.
param([string]$OutputDirectory)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
if (!$OutputDirectory) { $OutputDirectory = "$root/build/simd-controls" }
$out = (New-Item -ItemType Directory -Force $OutputDirectory).FullName
$deps = Get-Content -Raw -LiteralPath "$root/build/dependency-paths.txt" | ConvertFrom-StringData
$flags = @('-std=c++26','-freflection','-fno-exceptions','-fmodules','-O3','-mno-fma','-ffp-contract=off','-fno-lto','-ffunction-sections','-fdata-sections')

# Build the baseline standard library module once for all three implementations.
$manifest = g++ '-print-file-name=libstdc++.modules.json'
$std = (Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json).modules | Where-Object { $_.'logical-name' -eq 'std' }
$source = Join-Path (Split-Path $manifest) $std.'source-path'
$map = "$out/std.map"
[IO.File]::WriteAllText($map, "std $out/std.gcm`ndnc.tests.control $out/control.gcm`ndnc.vendor.xsimd_avx2_logic $out/xsimd.gcm`n")
$flags += "-fmodule-mapper=$map"
g++ @flags -x c++ -c $source -o "$out/std.o"
if ($LASTEXITCODE) { throw 'std module' }
g++ @flags -x c++ -c "$PSScriptRoot/control.cppm" -o "$out/control.o"
if ($LASTEXITCODE) { throw 'control module' }
$wrapper = Get-Content -Raw -LiteralPath "$root/third_party/wrappers/xsimd_logic.cppm.in"
[IO.File]::WriteAllText("$out/avx2.cppm", $wrapper.Replace('@isa@','avx2').Replace('@arch@','xsimd::avx2'))
g++ @flags -mavx2 "-isystem$($deps.xsimd)/include" -x c++ -c "$out/avx2.cppm" -o "$out/vendor.o"
if ($LASTEXITCODE) { throw 'xsimd module' }
g++ @flags -c "$PSScriptRoot/main.cpp" -o "$out/main.o"
if ($LASTEXITCODE) { throw 'driver' }
$hash = $null
foreach ($name in 'auto','intrinsics','xsimd') {
    $watch = [Diagnostics.Stopwatch]::StartNew()
    g++ @flags -mavx2 "-isystem$($deps.xsimd)/include" -c "$PSScriptRoot/$name.cpp" -o "$out/$name.o"
    if ($LASTEXITCODE) { throw $name }
    $ms = $watch.ElapsedMilliseconds
    $objects = @("$out/control.o")
    if ($name -eq 'xsimd') { $objects += "$out/vendor.o" }
    g++ @objects -s '-Wl,--gc-sections' "$out/main.o" "$out/$name.o" "$out/std.o" -lstdc++exp -o "$out/$name.exe"
    if ($LASTEXITCODE) { throw $name }
    Write-Output "$name compile_ms=$ms exe=$((Get-Item "$out/$name.exe").Length)"
}
foreach ($name in 'auto','intrinsics','xsimd') {
    $line = & "$out/$name.exe"
    if ($LASTEXITCODE -or $line -notmatch 'checksum=(\d+)') { throw $name }
    if ($hash -and $hash -ne $Matches[1]) { throw 'Result mismatch' }
    $hash = $Matches[1]
    Write-Output "$name $line"
}
