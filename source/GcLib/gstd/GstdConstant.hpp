#ifndef __GSTD_GAMESTDCONSTANT__
#define __GSTD_GAMESTDCONSTANT__

//Unicode
#ifdef _MBCS
#undef _MBCS
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

//標準関数対応表
//http://www1.kokusaika.jp/advisory/org/ja/win32_unicode.html

//Win2000以降
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0500
#endif

//lib
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "pdh.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "psapi.lib")

//pragma
#pragma warning(disable : 4786) //STL Warning抑止
#pragma warning(disable : 4018) //signed と unsigned の数値を比較
#pragma warning(disable : 4244) //double' から 'float' に変換
#pragma warning(disable : 4503) //

#pragma warning(disable : 4302) // 切り詰めます。
#pragma warning(disable : 4305) // 'double' から 'FLOAT' へ切り詰めます。
#pragma warning(disable : 4819) //ファイルは、現在のコード ページ (932) で表示できない文字を含んでいます。データの損失を防ぐために、ファイルを Unicode 形式で保存してください。
#pragma warning(disable : 4996) //This function or variable may be unsafe.

//define
#ifndef STRICT
#define STRICT 1
#endif

//std
#include <cstdlib>
#include <cwchar>
#include <cstdint>
#include <type_traits>
using _int64 = std::int64_t;

// Preserve Win32 comparisons and conversions for mixed arithmetic types.
template <typename T>
concept WooArithmetic = std::is_arithmetic_v<T>;

constexpr auto min(WooArithmetic auto a, WooArithmetic auto b) { return a < b ? a : b; }
constexpr auto max(WooArithmetic auto a, WooArithmetic auto b) { return a > b ? a : b; }

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

//Windows
#include <windows.h>
#include <windowsx.h>

#include <commctrl.h>
#include <mmsystem.h>
#include <pdh.h>
#include <process.h>
#include <shlwapi.h>
#include <wingdi.h>

#include <mlang.h>
#include <psapi.h>

#ifdef _DEBUG
#include <crtdbg.h>
#define _CRTDBG_MAP_ALLOC
#define new ::new (_NORMAL_BLOCK, __FILE__, __LINE__)
#endif

#endif
