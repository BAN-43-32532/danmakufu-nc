# Checked even with -ChangedOnly. No build products or compiler tools required.
param([string]$Root = (Split-Path $PSScriptRoot))
$ErrorActionPreference = 'Stop'

# Each legacy call has exactly one entry. Removing a call also requires removing
# its entry. Moving the allowance to a different call or path is not automatic.
$legacy = [Collections.Generic.List[string]]::new()
@'
engine/core/job.cppm|[[noreturn]] auto unhandled_exception() const noexcept -> void { std::abort(); }
engine/core/job.cppm|[[noreturn]] auto unhandled_exception() const noexcept -> void { std::abort(); }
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
engine/simd/simd.cppm|std::memcpy(lanes.data(), src, sizeof lanes);
engine/simd/simd.cppm|std::memcpy(dst, lanes.data(), sizeof lanes);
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
# Ignore comments and shader literals. Check declarations, including symbolic extents and array references.
$arrayDeclaration = [regex]'(?m)(?:^|[;{}(,])\s*(?!(?:return|co_return|throw|delete|case|else|if|while|for|switch)\b)(?:alignas\([^)]*\)\s*)?(?:[A-Za-z_]\w*(?:::\w+)*(?:<[^;{}()\r\n]*?>)?\s+)+(?:\(\s*[*&]\s*)?(?!(?:const|volatile)\b)\w+\)?\s*\[(?!\[)[^\]\r\n;]*\]\s*(?=[{=;,\[)])'
$osHeader = '(?:^|/)(?:windowsx?|win(?:base|user|nt|def|reg|http|inet|crypt|sock2?)|ws2tcpip|mmsystem|commctrl|commdlg|shellapi|shlobj|shlwapi|bcrypt|dwmapi|imm|processthreadsapi|fileapi|handleapi|objbase|ole2|direct|io|process|unistd|fcntl|dirent|pthread|spawn|pwd|termios|dlfcn|poll|signal|sys/[^/]+|arpa/[^/]+|netinet/[^/]+)\.h$'
foreach ($tree in 'app','engine','test') {
    $sources = @(Get-ChildItem -LiteralPath (Join-Path $Root $tree) -Recurse -File -Force |
        Where-Object { $_.Extension -in '.c','.cc','.cpp','.cxx','.cppm','.ccm','.cxxm','.ixx','.h','.hh','.hpp','.hxx','.inl','.ipp','.tpp','.inc','.rc','.in' })
    if (!$sources.Count) { throw "No sources under $tree" }
    foreach ($file in $sources) {
        $path = [IO.Path]::GetRelativePath($Root, $file.FullName).Replace('\','/')
        if ($tree -ne 'test' -and $file.Extension -in '.h','.hh','.hpp','.hxx') { throw "Unexpected business header $path" }
        $code = [IO.File]::ReadAllText($file.FullName)
        if ($tree -ne 'test' -and $code -cmatch $forbidden) { throw "$path forbidden construct $($Matches[0])" }

        # Normalize continued directives and comments before checking include paths.
        $directives = ($code -replace '\\\r?\n','') -replace '(?s)/\*.*?\*/',' '
        $source = $directives -creplace '(?s)R"(\w*)\(.*?\)\1"|//[^\r\n]*|"(?:\\.|[^"\\\r\n])*"',' '
        if ($source -cmatch '(?m)(?:^|[;{}])\s*(?!(?:return|throw|delete|case|else)\b)(?:[A-Za-z_]\w*(?:::\w+)*\s+)*[A-Za-z_]\w*(?:::\w+)*\s*(?:\*\s*(?:(?:const|volatile)\s+)*)+\w+\s*\[[^\]\r\n;]*\]\s*(?=[{=;,\[])') {
            throw "$path C-style pointer array declaration $($Matches[0])"
        }
        if ($arrayDeclaration.IsMatch($source)) {
            throw "$path C-style array declaration $($arrayDeclaration.Match($source).Value)"
        }
        if ($tree -eq 'test') { continue }
        if ($tree -eq 'app' -and $source -cmatch '(?m)^\s*#\s*(?:if|elif)\w*\b[^\r\n]*\b(?:_WIN32|_WIN64|__linux__|__APPLE__|__unix__)\b|\b(?:HWND|HANDLE|prop_window_win32_hwnd_pointer|native_window_handle|native_handle)\b') {
            throw "$path application platform dependency $($Matches[0])"
        }
        if ($directives -match '(?m)^[ \t]*(?:export\s+)?import\s*[<"]') {
            throw "$path header unit import outside vendor wrapper"
        }
        foreach ($header in $include.Matches($directives)) {
            if ($file.Extension -eq '.cppm') { throw "$path module interface must use imports" }
            $arg = $header.Groups['arg'].Value
            if ($arg -notmatch '^[<"]([^>"]+)[>"]') { throw "$path nonliteral include $arg" }
            $name = $Matches[1].Replace('\','/')
            if ($tree -eq 'app' -and $name -match $osHeader) { throw "$path application OS header $arg" }
            if ($name -match '(?:^|/)SDL3/|(?:^|/)SDL(?:_\w+)?\.h$') {
                throw "$path use dnc.vendor.sdl instead of $arg"
            }
            if (($name -replace '^(?:\./)+','') -match $cHeader) {
                throw "$path unexpected C header $arg"
            }
        }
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
$wrapper = [IO.File]::ReadAllText((Join-Path $Root 'third_party/wrapper/sdl_main.cpp'))
if ($wrapper -cnotmatch '\A#define SDL_MAIN_USE_CALLBACKS 1\r?\n#include <SDL3/SDL_main\.h>\s*\z') {
    throw "Unexpected SDL callback wrapper"
}
Write-Host "app/ OS headers=0, app/ native handles=0, app/ + engine/ + test/ C arrays=0"
Write-Host "Business headers=0, interface includes=0, SDL_main.h=0, C arrays=0, SDL elsewhere=0"
if ($legacy.Count) { throw "Remove obsolete C allowances: $legacy" }
Write-Host "Static policy: 0 violations, $count exact legacy engine calls"
