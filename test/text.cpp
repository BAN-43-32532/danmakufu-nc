import std;
import dnc.engine.core.directory;
import dnc.engine.asset.text;
import dnc.engine.graphics;
import dnc.engine.platform.desktop;
import dnc.engine.session.render_session;
import dnc.engine.core.callback;
import dnc.engine.core.type;
import dnc.engine.core.math;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
namespace desktop = engine::platform::desktop;
namespace text    = engine::text;
using engine::graphics::sprite_mode;

auto check(bool ok, std::source_location at = std::source_location::current()) -> void {
  if (ok) return;
  std::println("text failure at line {}", at.line());
  std::terminate();
}

auto measure(text::FontStyle const& style) -> int {
  int width{};
  desktop::with_metrics(style, [&](text::Measure run, desktop::MeasureGlyph glyph) {
    auto const extent = run(L"Version 1.12", style);
    auto const v      = glyph({U'V', style});
    check(v && v->height > 0 && v->advance > 0);
    check(extent.width > 0 && extent.height >= v->height);
    if (style.height < 0) check(v->height == -style.height);
    if (style.height > 0) check(std::abs(extent.height - style.height) <= 1);
    width = extent.width;
    std::println("request={} cell={} em={} width={}", style.height, extent.height, v->height, width);
  });
  return width;
}

auto installed_font() -> void {
  auto const path = desktop::environment("DNC_TEST_MONO_FONT");
  if (path.empty()) return;
  // Optional private monospace fixture, absent from the host font set.
  text::FontStyle const style{.family = L"Dnc Test Mono", .height = 24};
  auto const            fonts    = desktop::layout_fonts();
  auto const            previous = desktop::resolve_font_face(style, fonts);
  check(previous != style.family);
  std::ifstream file{path, std::ios::binary};
  std::string   bytes{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
  auto          handle = desktop::install_font(std::as_writable_bytes(std::span{bytes}), fonts);
  check(handle && desktop::resolve_font_face(style, fonts) == style.family);
  desktop::with_metrics(style, [&](text::Measure run, desktop::MeasureGlyph glyph) {
    auto const m = glyph({U'M', style});
    check(m && run(L"Mi", style).width == 2 * m->advance);
  }, fonts);
  handle.reset();
  check(desktop::resolve_font_face(style, fonts) == previous);
}

auto script_run() -> void {
  engine::runtime::GraphicsHost graphics{engine::session::RenderHooks{}};
  engine::runtime::TextHost     host;
  text::LayoutOptions           options{
    .font = {.family = L"Meiryo", .height = 20, .border = text::Border::outline, .thickness = 2}
  };
  desktop::with_metrics(options.font, [&](text::Measure run, desktop::MeasureGlyph glyph) {
    auto const  info    = text::layout_text(L"ABC", options, run, [](auto) { return 0; });
    auto const  batch   = host.build(graphics, info, options, glyph, [](auto, auto&) { check(false); });
    auto const& sprites = batch.sprites;
    check(sprites.size() == 6);
    for (auto const& s: sprites) check(s.page == sprites.front().page);
    for (std::size_t i{}; i < 3; ++i) {
      check(sprites[i].destination.left + 2 == sprites[i + 3].destination.left);
      check(sprites[i].destination.top + 2 == sprites[i + 3].destination.top);
    }
  });
}

auto atlas_coverage() -> void {
  text::GlyphAtlas atlas{256};
  text::TextStyle  style{
    .family = "Meiryo", .font_size_px = 16, .max_width = 120, .align = text::alignment::trailing, .outline_width_px = 3
  };
  style.outline_color.a = .25f;
  auto const pair       = atlas.layout("HH", style);
  check(pair && pair->instances.size() == 4 && pair->pages.size() == 4);
  auto const& q = pair->instances;
  check(q[0].mode == sprite_mode::glyph && q[1].mode == sprite_mode::glyph);
  check(q[2].mode == sprite_mode::gradient_glyph && q[3].mode == sprite_mode::gradient_glyph);
  check((q[0].color >> 24) == 255 && q[0].w == q[2].w + 6 && q[0].x == q[2].x - 3 && q[0].y == q[2].y - 3);
  check(pair->shadows == 0 && pair->bodies == 2);
  style.shadow_offset_x = 1;
  auto const layered    = atlas.layout("HH", style);
  check(layered && layered->shadows == 2 && layered->bodies == 4 && layered->instances.size() == 6);
  style.shadow_offset_x = 0;
  auto const count = atlas.rasterizations();
  auto const lines = atlas.layout("H\nH", style);
  check(lines && lines->instances.size() == 4 && atlas.rasterizations() == count);
  check(lines->instances[2].x > q[2].x && lines->instances[3].y > lines->instances[2].y);
  style.shadow_border = true;
  style.underline     = true;
  auto const shadow   = atlas.layout("H", style);
  check(shadow && shadow->instances.size() == 3 && shadow->shadows == 1 && shadow->bodies == 1);
  auto const& s = shadow->instances;
  check(s[0].w == s[2].w + 4 && s[0].x == s[2].x - 1 && s[0].y == s[2].y - 1);
  check(
    s[1].mode == sprite_mode::glyph && s[1].u0 == s[1].u1 && s[1].u0 == .5f / 256 && shadow->pages[1]->front() == 255
  );
  auto const page     = atlas.page();
  auto const snapshot = *page;
  atlas.reset();
  check(atlas.page() != page && *page == snapshot);
  text::GlyphAtlas small{40};
  auto const       spill = small.layout("ABCDEFGH", style);
  check(spill && spill->pages.size() == 24 && spill->pages.front() != spill->pages.back());
  for (auto const& p: spill->pages) check(p && ranges::any_of(std::span{*p}.subspan(1), [](auto a) { return a != 0; }));
}
}  // namespace

auto directory_case() -> void {
  namespace fs = std::filesystem;
  namespace io = engine::io;
  auto const root =
    fs::temp_directory_path() / std::format("dnc-case-{}", chrono::steady_clock::now().time_since_epoch().count());
  check(fs::create_directories(root / "Script" / "Folder"));
  check(io::atomic_write(root / "Script" / "Leaf", {}).has_value());
  auto const dir = root / "script" / "FOLDER" / "";
  check(fs::is_directory(io::resolved(dir.native(), true)));
  check(io::list_directory(io::utf8_path(dir.native())).has_value());
  check(!io::list_directory(io::utf8_path((root / "script" / "Leaf" / "").native())));
  check(desktop::exists(io::utf8_path((root / "script" / "LEAF").native())));
  fs::remove_all(root);
}

auto main() -> int {
  directory_case();
  check(measure({.family = L"Meiryo", .height = 20}) < measure({.family = L"Meiryo", .height = -20}));
  installed_font();
  script_run();
  atlas_coverage();
}
