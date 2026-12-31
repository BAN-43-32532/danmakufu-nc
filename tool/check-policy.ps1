# Checked even with -ChangedOnly. No build products or compiler tools required.
param([string]$Root = (Split-Path $PSScriptRoot))
$ErrorActionPreference = 'Stop'

# Each legacy call has exactly one entry. Removing a call also requires removing
# its entry. Moving the allowance to a different call or path is not automatic.
$legacy = [Collections.Generic.List[string]]::new()
@'
test/algorithm.cpp|if (auto* p = std::malloc(n ? n : 1)) return p;
test/algorithm.cpp|[[gnu::noipa]] void operator delete(void* p) noexcept { std::free(p); }
test/algorithm.cpp|[[gnu::noipa]] void operator delete(void* p, std::size_t) noexcept { std::free(p); }
engine/core/job.cppm|[[noreturn]] auto unhandled_exception() const noexcept -> void { std::abort(); }
engine/core/job.cppm|[[noreturn]] auto unhandled_exception() const noexcept -> void { std::abort(); }
engine/core/record.cpp|std::memmove(get_pointer() + cursor_, data, length);
engine/core/record.cpp|if (n) std::memmove(data, get_pointer() + cursor_, n);
engine/core/record.cpp|if (size) std::memmove(output, e->buffer.bytes().data(), size);
engine/script/bind.cppm|std::abort();
engine/script/native.cppm|std::memcpy(&bits, bytes + (n - 1) * sizeof(bits), sizeof(bits));
engine/script/value.cpp|if (address > payload) std::abort();
engine/simd/simd.cppm|std::memcpy(tmp.data(), a.data() + i, count * sizeof(double));
engine/simd/simd.cppm|std::memcpy(lanes.data(), src, sizeof lanes);
engine/simd/simd.cppm|std::memcpy(dst, lanes.data(), sizeof lanes);
'@ -split '\r?\n' | ForEach-Object { $legacy.Add($_) }
$count = $legacy.Count

$cmakeFiles = @(
    Get-Item -LiteralPath (Join-Path $Root 'CMakeLists.txt')
    Get-ChildItem -LiteralPath (Join-Path $Root 'cmake') -Recurse -File -Filter '*.cmake'
    Get-ChildItem -LiteralPath (Join-Path $Root 'test') -Recurse -File -Filter 'CMakeLists.txt'
)
foreach ($file in $cmakeFiles) {
    $code = [IO.File]::ReadAllText($file.FullName) -replace '(?m)^\s*#[^\n]*', ''
    foreach ($call in [regex]::Matches($code, '(?is)\b(?:execute_process|add_custom_(?:command|target)|add_test)\s*\((?:"[^"]*"|[^()"]|\([^()]*\))*\)')) {
        if ($call.Value -match '(?i)(?<![a-z0-9])(?:python(?:[0-9.]+)?(?:_executable|::python)?|py)(?:\.exe)?(?![a-z0-9_])') {
            throw "Python dependency in $($file.FullName) $($call.Value)"
        }
    }
}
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
        if ($source -cmatch '\b(?:virtual|union|const_cast|dynamic_cast|typeid|try|catch|throw)\b|\bstd\s*::\s*(?:tuple|tie|make_tuple|apply|function|move_only_function|make_shared|variant|any|regex|basic_regex)\b') {
            throw "$path prohibited C++ construct $($Matches[0])"
        }
        # Embedded Danmakufu scripts exercise script functions such as atoi.
        $checked = if ($tree -eq 'test') { $source } else { $code }
        foreach ($match in $calls.Matches($checked)) {
            $start = $checked.LastIndexOf("`n", $match.Index) + 1
            $end = $checked.IndexOf("`n", $match.Index)
            if ($end -lt 0) { $end = $checked.Length }
            $line = $checked.Substring($start, $end - $start).Trim()
            if (!$legacy.Remove("$path|$line")) { throw "$path forbidden C call $line" }
        }
        if ($source -cmatch '(?<!operator )(?<![:<\w])(?:bool|char|wchar_t|int|unsigned|long|float|double|std::(?:u?int\d+_t|size_t))\s*\((?!\s*\*)') {
            throw "$path function-style scalar cast $($Matches[0])"
        }
        $noAliases = $source -creplace '\bnamespace\s+(?:chrono|fs|meta|ranges|views)\s*=\s*std\s*::\s*(?:chrono|filesystem|meta|ranges|views)\s*;', ''
        if ($noAliases -cmatch '\bstd\s*::\s*(?:chrono|ranges|views|filesystem|meta)\s*::') {
            throw "$path use short namespace alias instead of $($Matches[0])"
        }
        if ($tree -eq 'test') { continue }
        if ($source -cmatch '\busing\s+(?:namespace\s+)?(?:::\s*)?std\s*::\s*(?!\s*(?:literals|chrono_literals|string_literals|string_view_literals)\b)\w+') {
            throw "$path unrestricted std declaration $($Matches[0])"
        }
        if ($source -cmatch '\bstd\s*::\s*(?:stable_sort|sort|min_element|max_element|minmax_element|swap_ranges|copy_if|copy_n|copy|fill|fill_n|move_backward|partition|lower_bound|upper_bound|find_if|find|transform|rotate|reverse|mismatch|equal|iota|remove_if|remove|count_if|count|clamp|min|max|minmax|binary_search|all_of|any_of|none_of|for_each|generate|copy_backward|nth_element|search|is_sorted|equal_range|unique|unique_copy)\s*(?:<[^<>;]*>)?\s*\(') {
            throw "$path use the ranges algorithm $($Matches[0])"
        }
        if ($source -cmatch '\bstd\s*::\s*optional\s*<\s*(?:(?:std\s*::\s*)?(?:string|wstring|u8string|u16string|u32string|vector|array|deque|span|list|set|map|unordered_set|unordered_map|function_ref|shared_ptr|unique_ptr|weak_ptr|bool)\b|[^<>;{}]+\*\s*>)') {
            throw "$path unsupported optional type $($Matches[0])"
        }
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
Write-Host "Static policy: 0 violations, $count exact legacy calls (including test allocation probes)"
