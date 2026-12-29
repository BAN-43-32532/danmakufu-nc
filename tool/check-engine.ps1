#Requires -Version 7.2
param([switch]$ChangedOnly, [string[]]$Source, [ValidateRange(1, 6)][int]$Jobs = 6)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
& "$PSScriptRoot/check-policy.ps1"
$selected = @{}
foreach ($unit in $Source) { $selected[[IO.Path]::GetFullPath($unit, $root)] = $true }
if ($selected.Count) { $ChangedOnly = $true }
$engine = Join-Path $root 'engine'
$app = Join-Path $root 'app'
$files = @(
    if (Test-Path -LiteralPath $engine -PathType Container) {
        Get-ChildItem -LiteralPath $engine -File -Recurse | Where-Object {
            $_.Extension -in '.c', '.cc', '.cpp', '.cxx', '.cppm', '.ccm', '.cxxm', '.ixx', '.h', '.hh', '.hpp', '.hxx', '.inl', '.ipp', '.tpp'
        }
    }
)
$appFormatFiles = @(
    if (Test-Path -LiteralPath $app -PathType Container) {
        Get-ChildItem -LiteralPath $app -File -Recurse | Where-Object {
            $_.Extension -in '.cpp', '.cppm', '.hpp'
        }
    }
)
if (!$files.Count) {
    Write-Host 'No engine sources found. Skipping checks.'
    exit 0
}

# import std makes these names available without a textual include.
$banned = '(?m)^\s*#\s*include\s*[<"](?:sstream|fstream|iostream|regex)[>"]|\bstd\s*::\s*(?:w?[io]?(?:stringstream|fstream)|w?c(?:in|out|err|log)|w?regex)\b'
$banned += '|\bconst_cast\b|\bstd\s*::\s*(?:wcstol|wcstod|strtod|strtol|iswalnum|iswdigit|iswalpha)\b'
$banned += '|\bdynamic_(?:pointer_)?cast\b|\bstd\s*::\s*make_shared\b'
$banned += '|\bstd\s*::\s*(?:sort|stable_sort|find|find_if|find_if_not|count|count_if|copy|copy_if|copy_n|fill|fill_n|transform|remove|remove_if|replace|replace_if|reverse|rotate|unique|lower_bound|upper_bound|equal_range|binary_search|all_of|any_of|none_of|for_each|min_element|max_element|minmax_element|equal|mismatch|is_sorted|partial_sort|nth_element|shuffle|partition|stable_partition|merge|inplace_merge)\s*\('
foreach ($file in $files) {
    if ([IO.File]::ReadAllText($file.FullName) -cmatch $banned) {
        throw "Forbidden engine construct in $($file.FullName) - $($Matches[0])"
    }
}

$llvmCmd = Get-Command clang++.exe -ErrorAction SilentlyContinue
$llvm = if ($env:DNC_LLVM_BIN) { $env:DNC_LLVM_BIN } elseif ($llvmCmd) { Split-Path $llvmCmd.Source } elseif (Test-Path 'C:\Program Files\LLVM\bin\clang++.exe') { 'C:\Program Files\LLVM\bin' } else { throw 'clang++.exe not found on PATH or DNC_LLVM_BIN' }
$gxxCmd = Get-Command g++.exe -ErrorAction SilentlyContinue
$winlibs = if ($env:DNC_WINLIBS_BIN) { Split-Path $env:DNC_WINLIBS_BIN } elseif ($gxxCmd) { Split-Path (Split-Path $gxxCmd.Source) } else { throw 'g++.exe not found on PATH or DNC_WINLIBS_BIN' }
$triple = 'x86_64-w64-mingw32'
$sysroot = "$winlibs/$triple"
$version = (& "$winlibs/bin/g++.exe" -dumpfullversion).Trim()
$cpp = "$winlibs/include/c++/$version"
$gcc = "$winlibs/lib/gcc/$triple/$version"
$gnu = @('--target=x86_64-w64-windows-gnu', "--sysroot=$sysroot")
$cmake = (Get-Command cmake.exe -CommandType Application | Select-Object -First 1).Source
$clean = @('-E', 'env', '--unset=CPATH', '--unset=CPLUS_INCLUDE_PATH', '--unset=C_INCLUDE_PATH', '--unset=INCLUDE')
$deps = Get-Content -Raw -LiteralPath "$root/build/dependency-paths.txt" | ConvertFrom-StringData
$flags = @(
    '-D_WIN32_WINNT=0x0A00', '-nostdlibinc', "-I$engine", '-D_UCRT', '-DDR_MP3_NO_STDIO', '-DOV_EXCLUDE_STATIC_CALLBACKS'
    "-isystem$($deps.imgui)", "-isystem$($deps.xsimd)/include", "-isystem$($deps.ogg)/include", "-isystem$($deps.vorbis)/include", "-isystem$($deps.dr_libs)"
    "-isystem$($deps.sdl3)/include", "-isystem$($deps.sdl3)/src/video/khronos", "-isystem$($deps.libdeflate)"
    "-isystem$sysroot/include", "-isystem$winlibs/include"
)
$cxx = @(
    # Match dnc_configure_compiler for both the standard library PCM and importing units.
    '-std=c++26', '-fno-exceptions', '-nostdinc++', '-Wno-pragma-once-outside-header'
    "-isystem$cpp", "-isystem$cpp/$triple", "-isystem$cpp/backward"
)

function Get-Key([string]$content) {
    [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($content)))
}
$ver=(& "$llvm\clang++.exe" --version) -join ' '
$cache = Get-Content -LiteralPath "$root/build/CMakeCache.txt"
$engineVersion = ($cache -match '^CMAKE_PROJECT_VERSION:STATIC=') -replace '^.*=', ''
$key = ($cache -match '^DNC_UPDATE_PUBLIC_KEY:STRING=') -replace '^.*=', ''
if (!$engineVersion -or $null -eq $key) { throw 'Missing update definitions in the Release CMake cache' }
$updateFlags = @(('-DDNC_ENGINE_VERSION="' + $engineVersion + '"'), ('-DDNC_UPDATE_PUBLIC_KEY="' + $key + '"'))
$config=Get-Key "$ver $version $updateFlags $gnu $cxx $flags $((Get-FileHash $PSCommandPath).Hash) $((Get-FileHash "$cpp/bits/std.cc").Hash)"
$bmi=[IO.Directory]::CreateDirectory("$root/build/llvm-bmi").FullName
$lock=[IO.File]::Open("$bmi/lock",'OpenOrCreate','ReadWrite','None')
try {
    $ready=@{}
    $wrappers = @(Get-ChildItem "$root/third_party/wrapper", "$root/build/wrapper" -File -Filter *.cppm)
    $filesWithModules = @($files) + $wrappers
    $hash=@{}
    foreach ($file in $filesWithModules) { $hash[$file.FullName]=(Get-FileHash -LiteralPath $file.FullName).Hash }
    $headers=Get-Key ((Get-ChildItem $engine -Recurse -File -Include *.hpp,*.h,*.inc,*.in,*.inl |
        Sort-Object FullName | ForEach-Object { $_.FullName + (Get-FileHash $_.FullName).Hash }) -join ';')
    $previous=@{}
    if(Test-Path "$bmi/passed.json"){$previous=Get-Content "$bmi/passed.json" -Raw|ConvertFrom-Json -AsHashtable}
    function Test-Pcm([string]$module,[string]$key) {
        $ready[$module]=$key
        if ((Test-Path "$bmi/$module.pcm") -and (Test-Path "$bmi/$module.key") -and
            ((Get-Content "$bmi/$module.key" -Raw).Trim() -eq $key)) { return $true }
        # An interrupted rebuild must never retain the previous validity stamp.
        [IO.File]::Delete("$bmi/$module.key")
        return $false
    }
    # The WinLibs standard library exposes std::meta only with compiler reflection.
    # Analyze reflection units with the production GCC and its real
    # imports. Keep analyzer output isolated from Ninja's BMI and object files.
    $gccChecked = @{}
    $modules = @{}
    $importsByFile = @{}
    $gccRoots = @{}
    foreach ($file in $filesWithModules) {
        $text = Get-Content -LiteralPath $file.FullName -Raw
        $isModule = $text -match '(?m)^export module ([\w.]+);'
        $module = if ($isModule) { $Matches[1] } else { $null }
        # Implementation units implicitly import their own primary interface.
        $importsByFile[$file.FullName] = @(
            foreach ($match in [regex]::Matches($text, '(?m)^(?:(?:export )?import|module) ([\w.]+);')) {
                $match.Groups[1].Value
            }
        )
        if ($text -notmatch '\bstd::meta::' -and $text -notmatch '\bcollect_prefixed_bindings\b|\bcollect_enum_constants\b') {
            if ($isModule) { $modules.Add($module, $file) }
            continue
        }
        if ($module) { $gccRoots[$module] = @($module) }
        if ($selected.Count -and !$selected.ContainsKey($file.FullName)) {
            $gccChecked[$file.FullName] = $true
            continue
        }
        $label = if ($module) { $module } else { [IO.Path]::GetRelativePath($root, $file.FullName) }
        $rel = [IO.Path]::GetRelativePath($root, $file.FullName)
        $mapFile = "$root/build/CMakeFiles/dnc_engine.dir/$rel.obj.modmap"
        $map = [IO.File]::ReadAllText($mapFile).Replace("`r","")
        $stem = if ($module) { $module } else { $file.BaseName }
        # Cache a successful analyzer pass only for identical compiler flags,
        # source, headers and production module inputs.
        $inputs = foreach ($line in $map.Split("`n")) {
            if ($line -match '^([\w.]+) (.+)$') {
                (Get-FileHash -LiteralPath "$root/build/$($Matches[2])").Hash
            }
        }
        $stamp = "$bmi/$stem.analysis.key"
        $fingerprint = Get-Key "$config $headers $map $inputs $($hash[$file.FullName])"
        if ($ChangedOnly -and (Test-Path $stamp) -and (Get-Content -Raw $stamp).Trim() -eq $fingerprint) {
            $gccChecked[$file.FullName] = $true
            continue
        }
        Write-Host "GCC -fanalyzer $label (C++26 reflection)"
        if ($module) {
            $rule = '(?m)^' + [regex]::Escape($module) + ' .+$'
            if ($map -notmatch $rule) { throw "Missing module mapping for $module" }
            $map = $map -replace $rule, "$module llvm-bmi/$module.analysis.gcm"
        }
        [IO.File]::WriteAllText("$bmi/$stem.modmap", $map)
        Push-Location "$root/build"
        try {
            $defines = @('-D_WIN32_WINNT=0x0A00')
            if ($file.Name -in 'native.cpp','cache.cpp') { $defines += '-DDNC_NATIVE_BUILD=1ULL' }
            if ($file.Name -eq 'system.cpp') { $defines += '-DCINTERFACE', '-DCOBJMACROS' }
            & "$winlibs/bin/g++.exe" @defines -std=c++26 -freflection -fno-exceptions -fmodules-ts "-fmodule-mapper=llvm-bmi/$stem.modmap" `
                -march=x86-64 -mno-fma -ffp-contract=off -Wall -Wextra -Wshadow -Wconversion -Werror -fanalyzer `
                -x c++ -c $file.FullName -o "$bmi/$stem.analysis.obj"
            if ($LASTEXITCODE) { throw "GCC analysis failed: $label" }
        } finally { Pop-Location }
        $fingerprint | Set-Content $stamp
        $gccChecked[$file.FullName] = $true
    }
    # Propagate all reflection roots through interface imports to a fixed point.
    # Private imports of an implementation do not affect the primary interface.
    $gccTransitive = @{}
    function Get-ReflectionRoots([IO.FileInfo]$unit) {
        foreach ($dependency in $importsByFile[$unit.FullName]) {
            if ($gccRoots.ContainsKey($dependency)) { $gccRoots[$dependency] }
            elseif ($gccTransitive.ContainsKey($dependency)) { $gccTransitive[$dependency] }
        }
    }
    do {
        $changed = $false
        foreach ($name in $modules.Keys) {
            $roots = @(Get-ReflectionRoots $modules[$name] | Sort-Object -Unique)
            if ($roots.Count -gt $gccTransitive[$name].Count) {
                $gccTransitive[$name] = $roots
                $changed = $true
            }
        }
    } while ($changed)
    $skipClang = $gccChecked.Clone()
    foreach ($name in ($gccTransitive.Keys | Sort-Object)) {
        $skipClang[$modules[$name].FullName] = $true
        $modules.Remove($name)
        Write-Host "Skip Clang BMI/tidy $name (GCC build covers std::meta dependencies: $($gccTransitive[$name] -join ', '))"
    }
    foreach ($file in $files) {
        if ($skipClang.ContainsKey($file.FullName)) { continue }
        $roots = @(Get-ReflectionRoots $file | Sort-Object -Unique)
        if (!$roots.Count) { continue }
        $skipClang[$file.FullName] = $true
        $rel = [IO.Path]::GetRelativePath($root, $file.FullName)
        Write-Host "Skip clang-tidy $rel (GCC build covers std::meta dependencies: $($roots -join ', '))"
    }

    # A fresh worktree has no previous hashes. Include committed branch
    # changes as well as staged, unstaged and new sources.
    $ranges = @{}
    if ($ChangedOnly) {
        $base = git -C $root merge-base main HEAD
        if ($LASTEXITCODE) { throw 'Cannot determine the incremental check base' }
        $patch = git -C $root diff --no-color --no-renames --unified=0 $base -- engine app
        if ($LASTEXITCODE) { throw 'Cannot read the incremental check ranges' }
        foreach ($line in $patch) {
            if ($line -match '^\+\+\+ b/(.+)$') {
                $id = [IO.Path]::GetFullPath($Matches[1], $root)
                $ranges[$id] = @()
            } elseif ($line -match '^@@ .* \+(\d+)(?:,(\d+))? @@') {
                $start = [int]$Matches[1]
                $count = $Matches[2] ? [int]$Matches[2] : 1
                if ($count) { $ranges[$id] += ,@($start, ($start + $count - 1)) }
            }
        }
        foreach ($path in (git -C $root ls-files --others --exclude-standard -- engine app)) {
            $ranges[[IO.Path]::GetFullPath($path, $root)] = @()
        }
        if ($selected.Count) {
            foreach ($unit in $selected.Keys) {
                if (!$hash.ContainsKey($unit) -or !$unit.StartsWith($engine, [StringComparison]::OrdinalIgnoreCase)) { throw "Not an engine source: $unit" }
                $ranges[$unit] = @()
            }
            $files = @($files | Where-Object { $selected.ContainsKey($_.FullName) })
            $appFormatFiles = @()
        } else {
            $files = @($files | Where-Object { $ranges.ContainsKey($_.FullName) })
        }
        $appFormatFiles = @($appFormatFiles | Where-Object { $ranges.ContainsKey($_.FullName) })

        # Only build the Clang imports used by the changed units. GCC-only
        # reflection units above use the production compiler's own BMIs.
        $needed = @{}
        function Add-Imports([IO.FileInfo]$unit) {
            foreach ($name in $importsByFile[$unit.FullName]) {
                if (!$modules.ContainsKey($name) -or $needed.ContainsKey($name)) { continue }
                $needed[$name] = $modules[$name]
                Add-Imports $modules[$name]
            }
        }
        foreach ($file in $files) {
            if (!$skipClang.ContainsKey($file.FullName)) { Add-Imports $file }
        }
        $modules = $needed
    }
    $pcm = "-fprebuilt-module-path=$bmi"
    # The standard library is the root of the project module graph.
    foreach ($name in 'std','std.compat') {
        if ($name -eq 'std.compat' -and (!$files.Count -or !(Select-String -Path $files.FullName -Pattern '^import std\.compat;'))) { continue }
        if (Test-Pcm $name (Get-Key "$config $name $((Get-FileHash "$cpp/bits/$name.cc").Hash)")) { continue }
        Write-Host "Precompile $name"
        & $cmake @clean "$llvm\clang++.exe" @gnu @cxx @flags $pcm -Wno-reserved-module-identifier -x c++-module --precompile "$cpp/bits/$name.cc" -o "$bmi/$name.pcm"
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
        $ready[$name] | Set-Content "$bmi/$name.key"
    }
    while ($modules.Count) {
        $before = $modules.Count
        foreach ($name in @($modules.Keys)) {
            $file = $modules[$name]
            $imports = $importsByFile[$file.FullName]
            if ($imports | Where-Object { $modules.ContainsKey($_) }) { continue }
            $deps = ($imports | ForEach-Object { $ready[$_] }) -join ','
            if (!(Test-Pcm $name (Get-Key "$config $headers $deps $($hash[$file.FullName])"))) {
                Write-Host "Precompile $name"
                $isa = @(switch -Wildcard ($name) {
                    'dnc.vendor.xsimd_avx512_logic' { '-mno-fma'; '-mavx512f' }
                    'dnc.vendor.xsimd_avx512_media' { '-mavx512f'; '-mfma' }
                    'dnc.vendor.xsimd_avx2_logic' { '-mavx2'; '-mno-fma' }
                    'dnc.vendor.xsimd_avx2_media' { '-mavx2'; '-mfma' }
                    'dnc.vendor.xsimd_sse41_*' { '-msse4.1' }
                    'dnc.vendor.xsimd_sse2_*' { '-msse2' }
                    default { }
                })
                & $cmake @clean "$llvm\clang++.exe" @gnu @cxx @flags @isa $pcm -x c++-module --precompile $file.FullName -o "$bmi/$name.pcm"
                if ($LASTEXITCODE) { throw "BMI failed: $name" }
                $ready[$name] | Set-Content "$bmi/$name.key"
            }
            $modules.Remove($name)
        }
        if ($before -eq $modules.Count) { throw 'Circular module dependency' }
    }

    $passed=@{}
    $files=@(foreach($file in $files) {
        $deps = ($importsByFile[$file.FullName] | ForEach-Object { $ready[$_] }) -join ','
        $id=$file.FullName
        $passed[$id]=Get-Key "$config $headers $deps $($hash[$id])"
        if($selected.Count -or !$ChangedOnly -or $previous[$id] -ne $passed[$id]) { $file }
    })
    Write-Host "clang-format engine=$($files.Count) app=$($appFormatFiles.Count)"
    foreach($file in ($files + $appFormatFiles)) {
        $lines = @(foreach ($span in $ranges[$file.FullName]) { "--lines=$($span[0]):$($span[1])" })
        & "$llvm\clang-format.exe" --dry-run --Werror @lines $file.FullName
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    # The PCM graph is immutable here. Keep LLVM's per-process working sets bounded.
    $throttle = [Math]::Clamp([Environment]::ProcessorCount, 1, $Jobs)
    Write-Host "clang-tidy parallelism=$throttle"
    $failed = @($files | Where-Object { !$skipClang.ContainsKey($_.FullName) } | ForEach-Object -Parallel {
        $ErrorActionPreference = 'Stop'
        $file = $_
        $cmake = $using:cmake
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
            if ($file.Name -in 'image.cpp','probe.cpp','d3d12.cpp','d3d11.cpp','vulkan.cpp','text.cpp','shader.cpp') { $lang += '-DWIDL_C_INLINE_WRAPPERS' }
            if ($file.Name -in 'system.cpp','image.cpp','probe.cpp','d3d12.cpp','d3d11.cpp','vulkan.cpp','text.cpp','shader.cpp') { $lang += '-DCINTERFACE', '-DCOBJMACROS' }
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
            if ($file.Name -in 'native.cpp','cache.cpp') { $lang += '-DDNC_NATIVE_BUILD=1ULL' }
            if ($file.Name -eq 'shader_cache.cpp') { $lang += '-DDNC_SHADER_BUILD=1ULL' }
            if ($file.Name -eq 'update.cpp') { $lang += $using:updateFlags }
            if ($file.Extension -eq '.c') { $lang = @('-x', 'c', '-std=c23') }
            $ranges = $using:ranges
            $filter = @()
            if ($ranges[$file.FullName]) {
                $changed = @{ name = $file.Name; lines = $ranges[$file.FullName] }
                $filter = @('--line-filter=' + (ConvertTo-Json -InputObject @($changed) -Compress -Depth 4))
            }
            $diagnostics = & $cmake @clean "$llvm\clang-tidy.exe" $file.FullName @filter --quiet '--warnings-as-errors=*' `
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
    if ($selected.Count) {
        foreach ($entry in $previous.GetEnumerator()) {
            if (!$passed.ContainsKey($entry.Key)) { $passed[$entry.Key] = $entry.Value }
        }
    }
    $passed|ConvertTo-Json|Set-Content "$bmi/passed.json"
    Write-Host "Passed $($files.Count) files"
} finally {
    $lock.Dispose()
}
