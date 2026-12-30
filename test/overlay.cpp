#include <SDL3/SDL_events.h>
import std;
import dnc.vendor.imgui;
import dnc.engine.graphics.imgui_host;
import dnc.engine.platform.config_ui;
import dnc.engine.graphics.overlay;
import dnc.engine.session.presentation;
import dnc.engine.core.log;
import dnc.engine.core.type;

namespace ranges = std::ranges;

namespace {
using namespace engine;
using namespace engine::graphics;

void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::println(std::cerr, "Overlay check failed on line {}", loc.line());
    std::terminate();
  }
}

void overlay_themes(engine::presentation::Output& output, engine::graphics::RenderTargetHandle target) {
  check(engine::overlay::backend_name(engine::presentation::Backend::opengl) == "OpenGL");
  using namespace engine;
  using enum config_ui::ThemeMode;
  auto colors_of = [](auto mode) {
    auto p = config_ui::palette_for(mode);
    return std::array{
      p.window_bg,
      p.panel_bg,
      p.control_bg,
      p.control_hover,
      p.control_active,
      p.border,
      p.text,
      p.muted_text,
      p.accent,
      p.accent_text
    };
  };
  check(
    colors_of(dark)
    == std::array{
      0x111214u, 0x191a1du, 0x24262au, 0x303338u, 0x3c4047u, 0x32353bu, 0xf2f3f5u, 0x9a9ea6u, 0xeaecefu, 0x111214u
    }
  );
  check(
    colors_of(light)
    == std::array{
      0xf2f3f4u, 0xffffffu, 0xe9ebeeu, 0xdcdfe4u, 0xced2d9u, 0xd2d5dbu, 0x141517u, 0x5f636bu, 0x18191cu, 0xffffffu
    }
  );
  log::FileLog     file;
  overlay::Overlay overlay;
  overlay.attach(file, "Theme test", true, false);
  for (auto mode: {light, dark, high_contrast, light}) {
    overlay.set_theme(mode);
    check(
      static_cast<bool>(overlay.render(output, 920, 688, 1.f, target))
      && overlay.stats().draws > 0
      && overlay.stats().passes == 1
    );
    auto const  palette = config_ui::palette_for(mode);
    auto const& colors  = gui::GetStyle().Colors;
    auto        matches = [&](int index, std::uint32_t rgb) {
      auto a = colors[index], b = imgui::color(rgb);
      check(a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w);
    };
    matches(ImGuiCol_WindowBg, palette.window_bg);
    matches(ImGuiCol_Text, palette.text);
    matches(ImGuiCol_CheckMark, palette.accent);
    matches(ImGuiCol_TitleBgActive, palette.control_bg);
    matches(ImGuiCol_ScrollbarGrab, mode == dark ? palette.control_bg : mode == light ? 0xaeb5bf : 0x888888);
    matches(ImGuiCol_ResizeGripHovered, palette.control_hover);
    matches(ImGuiCol_TabSelectedOverline, palette.accent);
    matches(ImGuiCol_TabDimmed, palette.panel_bg);
    matches(ImGuiCol_SeparatorActive, palette.accent);
    check(colors[ImGuiCol_TextSelectedBg].w == .22f);
    check(colors[ImGuiCol_ModalWindowDimBg].w == (mode == light ? .28f : .55f));
  }
  // Focus the filter in the offscreen ImGui context, then hide the overlay with the editor still active.
  auto& io = gui::GetIO();
  io.AddMousePosEvent(300, 110);
  for (bool down: {true, false}) {
    io.AddMouseButtonEvent(0, down);
    check(static_cast<bool>(overlay.render(output, 920, 688, 1.f, target)));
  }
  check(overlay.wants_text_input());
  overlay.show(false);
  check(!overlay.wants_text_input());
}

template<class Backend>
void exercise() {
  log::FileLog         file;
  presentation::Output output;
  {
    log::FileLog other;
    overlay::Overlay bound;
    bound.attach(other,"old",false,false);
    bound.attach(file,"new",false,false);
    check(!other.sink_count() && file.sink_count()==1);
  }
  check(!file.sink_count());
  overlay::Overlay     ui;
  SDL_Event            toggle{};
  toggle.type         = SDL_EVENT_KEY_DOWN;
  toggle.key.scancode = SDL_SCANCODE_F3;
  ui.attach(file, "Test version", false, false);
  file.write("Debug only\nnext",log::Level::debug);
  file.write("Info ABCDEFGHIJK");
  // Solid glyphs provide opaque pixels independent of timestamp digits and font antialiasing.
  file.write("Warning WWWW ████", log::Level::warn);
  file.write("Failure WWWW ████", log::Level::error);
  file.write("Script 中文 日本語 あいう WWWWWW", log::Level::info, "script");
  for (int cycle = 0; cycle < (std::same_as<Backend, D3d12Backend> ? 2 : 1); ++cycle) {
    auto  renderer = std::make_unique<Renderer<Backend>>();
    auto& gpu      = *renderer;
    check(
      static_cast<bool>(gpu.initialize(
        {.prefer_warp = !std::same_as<Backend, VulkanBackend>, .enable_debug_layer = true, .prewarm = false}
      ))
    );
    auto info = gpu.telemetry();
    check(std::same_as<Backend, VulkanBackend> || info.is_warp);
    output.install(std::move(renderer));
    if constexpr (std::same_as<Backend, D3d12Backend>) {
      if (cycle == 0) {
        auto theme_target = gpu.create_render_target(920, 688);
        check(static_cast<bool>(theme_target));
        overlay_themes(output, *theme_target);
        check(static_cast<bool>(gpu.destroy_render_target(*theme_target)));
      }
    }
    auto target = gpu.create_render_target(800, 540);
    check(static_cast<bool>(target));
    auto draw = [&] {
      RenderPass pass;
      pass.target = *target;
      check(static_cast<bool>(gpu.submit({{pass}})));
      check(static_cast<bool>(ui.render(output, 800, 540, 1, *target)));
    };
    auto pixels = [&] {
      unsigned                  w{}, h{};
      std::vector<std::uint8_t> bytes;
      check(static_cast<bool>(gpu.readback_rgba(*target, w, h, bytes)) && w == 800 && h == 540);
      return bytes;
    };
    auto before = ui.stats();
    draw();
    check(
      ui.stats().frames == before.frames
      && !ui.stats().draws
      && !ui.stats().passes
      && ui.stats().uploads == before.uploads
    );
    check(ui.event(toggle) && ui.visible());
    toggle.key.repeat = true;
    check(ui.event(toggle) && ui.visible());
    toggle.key.repeat = false;
    ui.select(overlay::Panel::events);
    for (int i = 0; i < 3; ++i) draw();
    check(!ui.wants_text_input());
    check(ui.stats().uploads > before.uploads && ui.stats().draws && ui.stats().filtered == 4);
    ui.show_debug(true);
    draw();
    auto text=ui.copy_text();
    check(ui.stats().filtered==6 && text[2]==':' && text[5]==':' && text[8]=='.'
          && text.substr(12).starts_with(" Debug only\n             next\n"));
    ui.show_debug(false);
    draw();
    auto log_image = pixels();
    auto count     = [&](auto const& bytes) {
      std::array<int, 4> counts{};
      for (std::size_t i = 0; i < bytes.size(); i += 4) {
        auto r = bytes[i], g = bytes[i + 1], b = bytes[i + 2];
        auto const rgb = (static_cast<unsigned>(r) << 16) | (static_cast<unsigned>(g) << 8) | b;
        if (rgb == 0x9a5b00) ++counts[0];
        if (rgb == 0xb3261e) ++counts[1];
        if (rgb == 0x18191c) ++counts[2];
        if (rgb == 0x141517) ++counts[3];
      }
      return counts;
    };
    auto counts = count(log_image);
    std::println(
      "{} cycle={} adapter={} debug={} warn={} error={} script={} info={}",
      Backend::backend_name,
      cycle,
      info.adapter_name,
      info.debug_layer_active,
      counts[0],
      counts[1],
      counts[2],
      counts[3]
    );
    std::cout.flush();
    check(ranges::all_of(counts, [](int n) { return n > 0; }));
    ui.select(overlay::Panel::events, "Failure");
    draw();
    auto filtered = count(pixels());
    check(ui.stats().filtered == 1 && !filtered[0] && filtered[1] && filtered[2] < counts[2]);
    ui.select(overlay::Panel::info);
    for (int i = 0; i < 3; ++i) draw();
    check(ui.wants_info() && ui.stats().draws && pixels() != log_image);
    ui.snapshot.seed = 7654321 + cycle;
    auto first       = pixels();
    draw();
    check(pixels() != first);
    check(ui.event(toggle) && !ui.visible());
    check(!ui.wants_info() && !ui.wants_text_input());
    check(static_cast<bool>(gpu.destroy_render_target(*target)) && !gpu.telemetry().debug_error_count);
    output.reset();
  }
}
}  // namespace

int main() {
  exercise<D3d11Backend>();
  exercise<D3d12Backend>();
  exercise<VulkanBackend>();
}
