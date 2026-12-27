module;
#include <version>
#include <windows.h>

// WinMM declarations require the Win32 types above.
#include <shellapi.h>
#include <mmsystem.h>
module dnc.engine.platform.desktop;
import std;
import dnc.engine.platform.order;
import dnc.vendor.sdl;
import dnc.engine.platform;
import dnc.engine.core.directory;
import dnc.engine.asset.unicode;
import dnc.engine.core.type;
import dnc.engine.stg.replay;
import dnc.engine.session.render_session;

namespace engine::platform::desktop {
namespace rt = engine::runtime;
static_assert(bold == FW_BOLD && default_charset == DEFAULT_CHARSET);

auto open_folder(std::string_view path) -> bool {
  std::error_code ec;
  auto folder = std::filesystem::absolute(io::native_path(path), ec);
  if (ec || !std::filesystem::is_directory(folder, ec)) return false;
  return reinterpret_cast<std::intptr_t>(ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

auto output(std::string_view text) -> void {
  auto handle = GetStdHandle(STD_OUTPUT_HANDLE);
  while (!text.empty()) {
    DWORD n{};
    if (
      !WriteFile(handle, text.data(), static_cast<DWORD>(std::min<std::size_t>(text.size(), MAXDWORD)), &n, nullptr)
      || !n
    )
      break;
    text.remove_prefix(n);
  }
}

auto exists(std::string_view path) -> bool {
  return GetFileAttributesW(engine::io::extended_path(engine::io::native_path(path)).c_str()) != INVALID_FILE_ATTRIBUTES;
}

auto environment(std::string_view name) -> std::string {
  auto const key = engine::io::native_path(name);
  auto n = GetEnvironmentVariableW(key.c_str(), nullptr, 0);
  if (!n) return {};
  std::wstring value(n, L'\0');
  auto         size = GetEnvironmentVariableW(key.c_str(), value.data(), n);
  if (!size || size >= n) return {};
  value.resize(size);
  return engine::io::utf8_path(value);
}

auto ticks() noexcept -> std::uint32_t { return timeGetTime(); }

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

auto foreground(SDL_Window* window) noexcept -> bool { return window && GetForegroundWindow() == native_window_handle(window); }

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

auto path_less(std::string_view left, std::string_view right) -> bool {
  return path_before(left, right);
}

auto RemoveFont::operator()(void* handle) const noexcept -> void { RemoveFontMemResourceEx(handle); }

auto install_font(std::span<std::byte> bytes) noexcept -> Font {
  DWORD count{};
  return Font{AddFontMemResourceEx(bytes.data(), static_cast<DWORD>(bytes.size()), nullptr, &count)};
}

auto units(std::string_view input) -> int {
  auto const decoded = engine::text::from_utf8(input);
  if (!decoded) return 0;
  auto const& text = *decoded;
  if (text.empty() || text.size() > INT_MAX / 2) return 0;
  std::vector<WORD> flags(text.size());
  if (!GetStringTypeExW(0, CT_CTYPE3, text.data(), static_cast<int>(text.size()), flags.data())) return 0;
  return static_cast<int>(text.size() * 2)
       - static_cast<int>(std::ranges::count_if(flags, [](WORD w) { return (w & C3_HALFWIDTH) != 0; }));
}

namespace {
struct ReleaseFace {
  void operator()(HFONT h) const noexcept { DeleteObject(h); }
};

struct ReleaseDCHandle {
  void operator()(HDC dc) const noexcept { ReleaseDC(nullptr, dc); }
};

struct Metrics {
  LOGFONTW                                                     spec{};
  std::unique_ptr<std::remove_pointer_t<HDC>, ReleaseDCHandle> dc{GetDC(nullptr)};
  std::unique_ptr<std::remove_pointer_t<HFONT>, ReleaseFace>   face;

  explicit Metrics(engine::text::FontStyle const& f):
    spec{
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
    } {
    std::ranges::copy(f.family | std::views::take(LF_FACESIZE - 1), spec.lfFaceName);
  }

  auto select(engine::text::FontStyle const& font) -> HGDIOBJ {
    if (!dc) return nullptr;
    if (!face || font.height != spec.lfHeight || font.weight != spec.lfWeight || font.italic != spec.lfItalic) {
      spec.lfHeight = font.height;
      spec.lfWeight = font.weight;
      spec.lfItalic = font.italic;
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

  std::optional<rt::GlyphMetrics> glyph(engine::text::GlyphCacheKey const& k) {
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
    auto ok = GetTextMetricsW(dc.get(), &tm);
    auto n  = k.code > 0xffff ? GDI_ERROR : GetGlyphOutlineW(dc.get(), k.code, GGO_METRICS, &gm, 0, nullptr, &mat);
    if (n == GDI_ERROR) n = GetGlyphOutlineW(dc.get(), 0, GGO_METRICS | GGO_GLYPH_INDEX, &gm, 0, nullptr, &mat);
    SelectObject(dc.get(), old);
    if (!ok || n == GDI_ERROR) return {};
    return rt::GlyphMetrics{
      engine::text::clamp_pixel(static_cast<std::int64_t>(tm.tmHeight) - tm.tmInternalLeading), gm.gmCellIncX
    };
  }
};
}  // namespace

auto with_metrics(
  engine::text::FontStyle const&                               font,
  std::function_ref<void(engine::text::Measure, MeasureGlyph)> layout
) -> void {
  Metrics metrics(font);
  layout([&](auto run, auto const& style) { return metrics.run(run, style); }, [&](auto const& key) {
    return metrics.glyph(key);
  });
}
}  // namespace engine::platform::desktop
