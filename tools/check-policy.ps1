# Checked even with -ChangedOnly. No build products or compiler tools required.
param([string]$Root = (Split-Path $PSScriptRoot))
$ErrorActionPreference = 'Stop'

# Each legacy call has exactly one entry. Removing a call also requires removing
# its entry. Moving the allowance to a different call or path is not automatic.
$legacy = [Collections.Generic.List[string]]::new()
@'
engine/core/jobs.cppm|[[noreturn]] auto unhandled_exception() const noexcept -> void { std::abort(); }
engine/core/jobs.cppm|[[noreturn]] auto unhandled_exception() const noexcept -> void { std::abort(); }
engine/core/record.cpp|if (size) std::memcpy(target, rest.data(), size);
engine/core/record.cpp|if (!owned_.empty() && n) std::memcpy(local_.data(), owned_.data(), std::min(size_, n));
engine/core/record.cpp|std::memmove(get_pointer() + cursor_, data, length);
engine/core/record.cpp|if (n) std::memmove(data, get_pointer() + cursor_, n);
engine/core/record.cpp|if (size) std::memmove(output, e->buffer.bytes().data(), size);
engine/platform/input_map.cpp|std::memcpy(&e, bytes.data(), sizeof(e));
engine/script/bind.cppm|std::abort();
engine/script/client.cpp|if (!text.empty()) std::memcpy(text.data(), bytes.data() + 2, text.size() * sizeof(wchar_t));
engine/script/file.cpp|std::memcpy(&unit, &input[i], sizeof unit);
engine/script/file.cppm|std::memcpy(&n, input.data(), sizeof n);
engine/script/host.cpp|if (!text.empty()) std::memcpy(bytes.data() + 2, text.data(), text.size() * 2);
engine/script/host.cpp|if (!result.empty()) std::memcpy(result.data(), bytes.data() + 2, result.size() * 2);
engine/script/host.cpp|std::memcpy(&value, bytes.data(), sizeof(T));
engine/script/native.cppm|std::memcpy(&bits, bytes + (n - 1) * sizeof(bits), sizeof(bits));
engine/script/value.cpp|if (address > payload) std::abort();
engine/session/render_session.cpp|std::memmove(data.data() + 4uz * y * w, data.data() + 4uz * ((r.top + y) * stride + r.left), 4uz * w);
engine/simd/simd.cppm|std::memcpy(tmp.data(), a.data() + i, count * sizeof(double));
engine/simd/simd.cppm|std::memcpy(lanes, src, sizeof lanes);
engine/simd/simd.cppm|std::memcpy(dst, lanes, sizeof lanes);
engine/stg/replay.cpp|std::memcpy(&value, rest.data(), sizeof(value));
engine/stg/replay.cpp|std::memcpy(&value, data->data(), sizeof(T));
engine/stg/replay.cpp|if (!data->empty()) std::memcpy(value.data(), data->data(), data->size());
engine/stg/replay.cpp|if (count) std::memcpy(target.data(), data->data(), data->size());
'@ -split '\r?\n' | ForEach-Object { $legacy.Add($_) }
$count = $legacy.Count
$calls = [regex]'\b(memcpy|memmove|memset|memcmp|strlen|strcmp|strncmp|strcpy|strncpy|wcslen|wcscmp|wcsncmp|wcscpy|wcsncpy|sprintf|snprintf|swprintf|printf|fprintf|sscanf|malloc|calloc|realloc|free|atoi|atof|atol|strtol|strtod|wcstol|wcstod|qsort|bsearch|exit|abort|getenv|fopen|fclose|fread|fwrite|puts|fputs|vprintf|vfprintf|vsprintf|vsnprintf|strcat|strncat|strchr|strstr|strtoul|strtof|strtoll|strtoull|wcstoul|wcstof|wmemcpy|wmemmove|wmemset|wmemcmp)\s*\('
$forbidden = '\b(?:offsetof|assert)\s*\(|#\s*include\s*[<"](?:c?assert(?:\.h)?|(?:[^>"]*/)?imgui\.h)[>"]'
$headers = 'assert|complex|ctype|errno|fenv|float|inttypes|iso646|limits|locale|math|setjmp|signal|stdalign|stdarg|stdatomic|stdbit|stdbool|stdckdint|stddef|stdint|stdio|stdlib|stdnoreturn|string|tgmath|threads|time|uchar|wchar|wctype'
$cHeader = "^(?:c(?:$headers)|(?:$headers)\.h)$"
$include = [regex]'(?m)^[ \t]*#[ \t]*include(?:_next)?\b[ \t]*(?<arg>[^\r\n]*)'
$sdk = '(?m)^[ \t]*#[ \t]*include[ \t]*[<"](?:windows|d3dcompiler)\.h[>"]'
$entries = 'app/archive/main.cpp','app/config/main.cpp','app/dnc/main.cpp'
$precursors = 0
$callbacks = 0
foreach ($tree in 'app','engine') {
    $sources = @(Get-ChildItem -LiteralPath (Join-Path $Root $tree) -Recurse -File -Force |
        Where-Object { $_.Extension -in '.c','.cc','.cpp','.cxx','.cppm','.ccm','.cxxm','.ixx','.h','.hh','.hpp','.hxx','.inl','.ipp','.tpp','.inc','.rc','.in' })
    if (!$sources.Count) { throw "No sources under $tree" }
    foreach ($file in $sources) {
        $path = [IO.Path]::GetRelativePath($Root, $file.FullName).Replace('\','/')
        if ($file.Extension -in '.h','.hh','.hpp','.hxx') { throw "Unexpected business header $path" }
        $code = [IO.File]::ReadAllText($file.FullName)
        if ($code -cmatch $forbidden) { throw "$path forbidden construct $($Matches[0])" }

        # Normalize continued directives and comments before checking include paths.
        $directives = ($code -replace '\\\r?\n','') -replace '(?s)/\*.*?\*/',' '
        if ($directives -match '(?m)^[ \t]*(?:export\s+)?import\s*[<"]') {
            throw "$path header unit import outside vendor wrapper"
        }
        $entry = $path -cin $entries
        $main = $false
        $precursor = $false
        foreach ($header in $include.Matches($directives)) {
            if ($file.Extension -eq '.cppm') { throw "$path module interface must use imports" }
            $arg = $header.Groups['arg'].Value
            if ($arg -notmatch '^[<"]([^>"]+)[>"]') { throw "$path nonliteral include $arg" }
            $name = $Matches[1].Replace('\','/')
            if ($name -match '(?:^|/)SDL3/|(?:^|/)SDL(?:_\w+)?\.h$') {
                $prefix = $directives.Substring(0, $header.Index)
                if (!$entry -or $main -or $header.Value.Trim() -cne '#include <SDL3/SDL_main.h>' -or
                    $prefix -cnotmatch '(?m)^[ \t]*#\s*define\s+SDL_MAIN_USE_CALLBACKS\s+1\s*\z') {
                    throw "$path use dnc.vendor.sdl instead of $arg"
                }
                $main = $true
                ++$callbacks
            }
            if (($name -replace '^(?:\./)+','') -notmatch $cHeader) { continue }
            $boundary = [regex]::Match($directives, '(?m)^[ \t]*(?:(?:export\s+)?module\s+\w|import\s+)')
            $end = if ($boundary.Success) { $boundary.Index } else { $directives.Length }
            if ($file.Extension -ne '.cpp' -or $precursor -or
                $arg -cne '<cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;' -or
                $header.Index -ge $end -or $directives.Substring($header.Index, $end - $header.Index) -cnotmatch $sdk -or
                $directives.Substring(0, $header.Index) -cmatch $sdk) {
                throw "$path unexpected C header or undocumented GCC 16 precursor $arg"
            }
            $precursor = $true
            ++$precursors
        }
        if ($entry -and !$main) { throw "$path missing SDL callback entry" }
        foreach ($match in $calls.Matches($code)) {
            $start = $code.LastIndexOf("`n", $match.Index) + 1
            $end = $code.IndexOf("`n", $match.Index)
            if ($end -lt 0) { $end = $code.Length }
            $line = $code.Substring($start, $end - $start).Trim()
            if (!$legacy.Remove("$path|$line")) { throw "$path forbidden C call $line" }
        }
    }
    Write-Host "Static policy $tree ($($sources.Count) files) passed"
}
if ($callbacks -ne $entries.Count) { throw "Missing SDL callback entry" }
Write-Host "Business headers=0, interface includes=0, SDL_main.h=$callbacks, SDL elsewhere=0, GCC SDK precursors=$precursors"
if ($legacy.Count) { throw "Remove obsolete C allowances: $legacy" }
Write-Host "Static policy: 0 violations, $count exact legacy engine calls"
