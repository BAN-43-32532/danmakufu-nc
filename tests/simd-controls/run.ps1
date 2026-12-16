# Standalone AVX2 comparison. Compile the common driver once at the baseline ISA.
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot)
$out = (New-Item -ItemType Directory -Force "$root/build/simd-controls").FullName
$flags = @('-std=c++26','-O3','-mno-fma','-ffp-contract=off','-fno-lto','-ffunction-sections','-fdata-sections')
g++ @flags -c "$PSScriptRoot/main.cpp" -o "$out/main.o"
if ($LASTEXITCODE) { throw 'driver' }
$hash = $null
foreach ($name in 'auto','intrinsics','xsimd') {
    $watch = [Diagnostics.Stopwatch]::StartNew()
    g++ @flags -mavx2 "-isystem$root/third_party/xsimd/include" -c "$PSScriptRoot/$name.cpp" -o "$out/$name.o"
    if ($LASTEXITCODE) { throw $name }
    $ms = $watch.ElapsedMilliseconds
    g++ -s '-Wl,--gc-sections' "$out/main.o" "$out/$name.o" -o "$out/$name.exe"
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
