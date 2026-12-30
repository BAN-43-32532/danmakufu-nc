module;
#include <version>
#include <windows.h>
#if defined(__x86_64__) || defined(__i386__)
#  include <cpuid.h>
#  include <x86intrin.h>
#endif

// WinMM declarations require the Win32 types above.
#include <mmsystem.h>
#include <shellapi.h>
module dnc.engine.platform.desktop;
import std;
import dnc.engine.core.callback;
import dnc.engine.platform.console;
import dnc.engine.platform.order;
import dnc.vendor.sdl;
import dnc.engine.platform;
import dnc.engine.core.directory;
import dnc.engine.asset.unicode;
import dnc.engine.core.type;
import dnc.engine.stg.replay;
import dnc.engine.session.render_session;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;
namespace ranges = std::ranges;
namespace views  = std::views;

namespace engine::platform::desktop {
namespace rt = engine::runtime;
static_assert(bold == FW_BOLD && default_charset == DEFAULT_CHARSET);

auto open_folder(std::string_view path) -> bool {
  std::error_code ec;
  auto            folder = fs::absolute(io::native_path(path), ec);
  if (ec || !fs::is_directory(folder, ec)) return false;
  return reinterpret_cast<std::intptr_t>(
           ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)
         )
       > 32;
}

auto output(std::string_view text) -> void { console::emit(text); }

auto exists(std::string_view path) -> bool {
  return GetFileAttributesW(engine::io::extended_path(engine::io::native_path(path)).c_str())
      != INVALID_FILE_ATTRIBUTES;
}

auto environment(std::string_view name) -> std::string {
  auto const key = engine::io::native_path(name);
  auto       n   = GetEnvironmentVariableW(key.c_str(), nullptr, 0);
  if (!n) return {};
  std::wstring value(n, L'\0');
  auto         size = GetEnvironmentVariableW(key.c_str(), value.data(), n);
  if (!size || size >= n) return {};
  value.resize(size);
  return engine::io::utf8_path(value);
}

auto ticks() noexcept -> std::uint32_t { return timeGetTime(); }

auto cycles() noexcept -> std::int64_t {
#if defined(__x86_64__) || defined(__i386__)
  return static_cast<std::int64_t>(__rdtsc());
#else
  return 0;
#endif
}

auto cycle_ms() noexcept -> double {
#if defined(__x86_64__) || defined(__i386__)
  unsigned a{}, b{}, c{}, d{};
  if (!__get_cpuid(0x80000007u, &a, &b, &c, &d) || !(d & (1u << 8u))) return 0.;
  auto const hz{frequency()};
  if (hz <= 0) return 0.;
  auto const first{counter()};
  auto const start{cycles()};
  std::this_thread::sleep_for(chrono::milliseconds{4});
  auto const ticks{cycles() - start};
  auto const delta{counter() - first};
  if (ticks > 0 && delta > 0)
    return 1000. * static_cast<double>(delta) / static_cast<double>(hz) / static_cast<double>(ticks);
#endif
  return 0.;
}

auto counter() noexcept -> std::int64_t {
  LARGE_INTEGER value{};
  QueryPerformanceCounter(&value);
  return value.QuadPart;
}

auto frequency() noexcept -> std::int64_t {
  LARGE_INTEGER value{};
  QueryPerformanceFrequency(&value);
  return value.QuadPart;
}

auto local_time() noexcept -> engine::stg::ReplayDate {
  SYSTEMTIME n{};
  GetLocalTime(&n);
  return engine::stg::ReplayDate{
    n.wYear, n.wMonth, n.wDayOfWeek, n.wDay, n.wHour, n.wMinute, n.wSecond, n.wMilliseconds
  };
}

auto foreground(SDL_Window* window) noexcept -> bool {
  return window && GetForegroundWindow() == native_window_handle(window);
}

auto hide(SDL_Window* window) noexcept -> void { ShowWindow(static_cast<HWND>(native_window_handle(window)), SW_HIDE); }

auto client_size(SDL_Window* window, engine::session::Extent& size) noexcept -> bool {
  RECT client{};
  if (!GetClientRect(static_cast<HWND>(native_window_handle(window)), &client)) return false;
  size = {static_cast<int>(client.right), static_cast<int>(client.bottom)};
  return true;
}

auto cursor(SDL_Window* window) noexcept -> engine::math::Vec2 {
  POINT pt{};
  if (window && GetCursorPos(&pt) && ScreenToClient(static_cast<HWND>(native_window_handle(window)), &pt))
    return engine::math::Vec2{static_cast<float>(pt.x), static_cast<float>(pt.y)};
  return engine::math::Vec2{};
}

auto path_less(std::string_view left, std::string_view right) -> bool { return path_before(left, right); }

namespace {
std::mutex    font_resolve_mutex;
FontFaceCache resolved_faces;
}  // namespace

auto RemoveFont::operator()(void* handle) const noexcept -> void {
  std::scoped_lock lock{font_resolve_mutex};
  if (RemoveFontMemResourceEx(handle)) resolved_faces.clear();
}

auto layout_fonts() -> Fonts { return {}; }

auto install_font(std::span<std::byte> bytes, Fonts const&) noexcept -> Font {
  DWORD            count{};
  std::scoped_lock lock{font_resolve_mutex};
  Font             handle{AddFontMemResourceEx(bytes.data(), static_cast<DWORD>(bytes.size()), nullptr, &count)};
  if (handle) resolved_faces.clear();
  return handle;
}

auto units(std::string_view input) -> int {
  auto const decoded = engine::text::from_utf8(input);
  if (!decoded) return 0;
  auto const& text = *decoded;
  if (text.empty() || text.size() > INT_MAX / 2) return 0;
  std::vector<WORD> flags(text.size());
  if (!GetStringTypeExW(0, CT_CTYPE3, text.data(), static_cast<int>(text.size()), flags.data())) return 0;
  return static_cast<int>(text.size() * 2)
       - static_cast<int>(ranges::count_if(flags, [](WORD w) { return (w & C3_HALFWIDTH) != 0; }));
}

namespace {
struct ReleaseFace {
  auto operator()(HFONT h) const noexcept -> void { DeleteObject(h); }
};

struct ReleaseDCHandle {
  auto operator()(HDC dc) const noexcept -> void { ReleaseDC(nullptr, dc); }
};

auto zero_width(char32_t code) noexcept -> bool {
  return (code >= 0x200b && code <= 0x200f)
      || (code >= 0x202a && code <= 0x202e)
      || (code >= 0x2060 && code <= 0x206f)
      || (code >= 0xfe00 && code <= 0xfe0f)
      || code == 0xfeff
      || (code >= 0xe0100 && code <= 0xe01ef);
}

struct Metrics {
  LOGFONTW                                                     spec{};
  std::unique_ptr<std::remove_pointer_t<HDC>, ReleaseDCHandle> dc{GetDC(nullptr)};
  std::unique_ptr<std::remove_pointer_t<HFONT>, ReleaseFace>   face;

  explicit Metrics(engine::text::FontStyle const& font): spec{description(font)} {}

  static auto description(engine::text::FontStyle const& f) -> LOGFONTW {
    LOGFONTW result{
      f.height,
      f.width,
      f.escapement,
      f.orientation,
      f.weight,
      f.italic,
      f.underline,
      f.strike,
      f.charset,
      f.output,
      f.clip,
      f.quality,
      f.pitch,
      {}
    };
    ranges::copy(f.family | views::take(LF_FACESIZE - 1), result.lfFaceName);
    return result;
  }

  auto select(engine::text::FontStyle const& font) -> HGDIOBJ {
    if (!dc) return nullptr;
    if (
      !face
      || font.height != spec.lfHeight
      || font.weight != spec.lfWeight
      || font.italic != spec.lfItalic
      || font.charset != spec.lfCharSet
      || std::wstring_view{font.family}.substr(0, LF_FACESIZE - 1) != spec.lfFaceName
      || font.width != spec.lfWidth
      || font.escapement != spec.lfEscapement
      || font.orientation != spec.lfOrientation
      || font.underline != spec.lfUnderline
      || font.strike != spec.lfStrikeOut
      || font.output != spec.lfOutPrecision
      || font.clip != spec.lfClipPrecision
      || font.quality != spec.lfQuality
      || font.pitch != spec.lfPitchAndFamily
    ) {
      spec = description(font);
      face.reset(CreateFontIndirectW(&spec));
    }
    return face ? SelectObject(dc.get(), face.get()) : nullptr;
  }

  auto run(std::wstring_view s, engine::text::FontStyle const& font) -> engine::text::Extent {
    SIZE extent{};
    if (auto old = select(font)) {
      if (
        s.size() <= INT_MAX
        && !s.empty()
        && !GetTextExtentPoint32W(dc.get(), s.data(), static_cast<int>(s.size()), &extent)
      )
        extent = {};
      SelectObject(dc.get(), old);
    }
    return {static_cast<int>(extent.cx), static_cast<int>(extent.cy)};
  }

  auto glyph(engine::text::GlyphCacheKey const& k) -> std::optional<rt::GlyphMetrics> {
    auto old = select(k.font);
    if (!old) return {};
    TEXTMETRICW  tm{};
    GLYPHMETRICS gm{};
    MAT2         mat{
      {0, 1},
      {0, 0},
      {0, 0},
      {0, 1}
    };
    auto const ok = GetTextMetricsW(dc.get(), &tm);
    auto const n = k.code > 0xffff ? GDI_ERROR : GetGlyphOutlineW(dc.get(), k.code, GGO_METRICS, &gm, 0, nullptr, &mat);
    int        advance = gm.gmCellIncX;
    if (zero_width(k.code)) advance = 0;
    else if (n == GDI_ERROR || !advance) {
      std::wstring point;
      engine::text::append_point(point, k.code);
      SIZE extent{};
      if (GetTextExtentPoint32W(dc.get(), point.data(), static_cast<int>(point.size()), &extent))
        advance = static_cast<int>(extent.cx);
      if (advance <= 0) advance = ranges::max(1, static_cast<int>(tm.tmAveCharWidth));
    }
    SelectObject(dc.get(), old);
    if (!ok) return {};
    return rt::GlyphMetrics{
      engine::text::clamp_pixel(static_cast<std::int64_t>(tm.tmHeight) - tm.tmInternalLeading), advance
    };
  }
};
}  // namespace

auto resolve_font_face(engine::text::FontStyle const& font, Fonts const&) -> std::wstring {
  std::scoped_lock lock{font_resolve_mutex};
  if (auto const it = resolved_faces.find(font); it != resolved_faces.end()) return it->second;
  Metrics metrics{font};
  auto    old = metrics.select(font);
  if (!old) return {};
  auto const   count = GetTextFaceW(metrics.dc.get(), 0, nullptr);
  std::wstring name;
  if (count > 0) {
    name.resize(static_cast<std::size_t>(count));
    if (!GetTextFaceW(metrics.dc.get(), count, name.data())) name.clear();
    else name.resize(std::char_traits<wchar_t>::length(name.c_str()));
  }
  SelectObject(metrics.dc.get(), old);
  if (!name.empty()) {
    if (resolved_faces.size() >= limit::max_font_resolve_cache_entries) resolved_faces.clear();
    resolved_faces.emplace(font, name);
  }
  return name;
}

auto with_metrics(
  engine::text::FontStyle const&                                 font,
  engine::FunctionRef<void(engine::text::Measure, MeasureGlyph)> layout,
  Fonts const&
) -> void {
  Metrics metrics(font);
  layout([&](auto run, auto const& style) { return metrics.run(run, style); }, [&](auto const& key) {
    return metrics.glyph(key);
  });
}
}  // namespace engine::platform::desktop
