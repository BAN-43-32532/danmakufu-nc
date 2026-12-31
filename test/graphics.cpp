#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <libdeflate.h>

import std;
import dnc.test.texture;
import dnc.engine.core.directory;
import dnc.test.fixture;
import dnc.test.pixel;
import dnc.engine.core.type;
import dnc.engine.core.config;
import dnc.engine.core.record;
import dnc.engine.core.math;
import dnc.engine.asset.image;
import dnc.engine.graphics;
import dnc.engine.graphics.builtin;
import dnc.engine.session.presentation;
import dnc.engine.session.render_session;
import dnc.engine.platform;
import dnc.engine.platform.desktop;
import dnc.engine.asset.unicode;
import dnc.engine.graphics.shader;
import dnc.engine.asset.text;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;
namespace ranges = std::ranges;
namespace meta   = std::meta;

namespace {
using namespace engine;
using namespace engine::graphics;
using namespace engine::math;
using SceneConstants = engine::graphics::detail::Constants;
static_assert(sizeof(SceneConstants) == 240 && alignof(SceneConstants) == 16);
static_assert(meta::offset_of(^^SceneConstants::inv_tex_size).bytes == 224);
static_assert(render_backend<D3d12Backend>);
static_assert(target_extent(1024, false) == 1024 && target_extent(1024) == 2048);
static_assert(target_extent(640) == 1024 && target_extent(480) == 512 && target_extent(512) == 1024);
static_assert(pixel_edge(-0.5f) == 0 && pixel_edge(639.5f) == 640);
static_assert(pixel_edge(223.5f, 32) == 192 && pixel_edge(239.5f, 16) == 224);
static_assert(perspective_from_scale_lh(2, 1, 0, 768).m[2][3] == 1);
static_assert(blend_spec(blend_mode::alpha).color_src == blend_factor::src_alpha);
static_assert(blend_spec(blend_mode::subtract).color_op == blend_operation::reverse_subtract);
constexpr auto transform = mul(translation(2, 3, 4), scale(3, 2, 1));
static_assert(mul(identity(), transform) == transform && mul(transform, identity()) == transform);
static_assert(mul(Vec4{1, 1, 1, 1}, transform) == Vec4{9, 8, 5, 1});
constexpr auto projection = ortho_off_center_lh(0, 640, 480, 0, 0, 1);
static_assert(mul(Vec4{0, 0, 0, 1}, projection) == Vec4{-1, 1, 0, 1});
static_assert(mul(Vec4{640, 480, 1, 1}, projection) == Vec4{1, -1, 1, 1});
static_assert(Color::from_argb_u32(0x80402010).to_rgba8() == rgba8{64, 32, 16, 128});
static_assert(Color::from_rgba8({64, 32, 16, 128}).to_argb_u32() == 0x80402010);
static_assert(rotation_x(1e18).m[1][1] == static_cast<float>(std::cos(1e18)));
static_assert(normalize(Vec3{}) == Vec3{} && normalize(Vec2{0, 2}) == Vec2{0, 1});
static_assert(look_at_lh({}, {0, 0, 1}, {0, 1, 0}) == identity());
static_assert(rotation_y(0) == identity() && rotation_z(to_radians(90)).m[0][1] == 1);
using byte_buffer = std::vector<std::uint8_t>;

auto check(bool ok, std::source_location loc = std::source_location::current()) -> void {
  if (!ok) {
    std::print(std::cerr, "FAILED line {:d}\n", loc.line());
    std::terminate();
  }
}

auto rectangle(
  float         left,
  float         top,
  float         right,
  float         bottom,
  std::uint32_t color,
  TextureHandle texture = {},
  blend_mode    blend   = {}
) -> Draw2d {
  Vertex2d const a{left, top, 0, 0, 0, color}, b{right, top, 0, 1, 0, color}, c{left, bottom, 0, 0, 1, color},
    d{right, bottom, 0, 1, 1, color};
  return {
    {a, b, c, c, b, d},
    texture, blend
  };
}

using backend_list = BackendList<D3d12Backend, D3d11Backend, VulkanBackend>;
static_assert(backend_list::window_flags("vulkan") == 0x10000000ULL && !backend_list::window_flags("missing"));
static_assert(render_backend<D3d11Backend> && valid_blends() && blend_count == 19);
static_assert(sizeof(MeshHandle) == 8 && sizeof(Vertex3d) == 36 && sizeof(SpriteInstance) == 60);
static_assert(D3d12Backend::sdl_window_flags == 0 && D3d11Backend::sdl_window_flags == 0);

auto ime_settings() -> void {
  auto const id  = chrono::steady_clock::now().time_since_epoch().count();
  auto const dir = fs::current_path() / std::format("ime-{}", id);
  check(fs::create_directory(dir));
  auto const            native = (dir / "config.dat").wstring();
  auto const            custom = (dir / "dnc_config.dat").wstring();
  config::Configuration settings(engine::io::utf8_path(dir.wstring()));
  check(settings.graphics.at("disable_ime") == "1");
  auto const language = engine::platform::default_ui_language();
  check(settings.graphics.at("ui_language") == language);
  settings.graphics.at("ui_language") = language == "ja" ? "en" : "ja";
  settings.graphics.at("disable_ime") = "0";
  settings.graphics.at("ui_theme")    = "dark";
  check(settings.save_config_file());
  record::RecordBuffer legacy, dnc;
  check(
    legacy.read_from_file(engine::io::utf8_path(native))
    && !legacy.is_exists("disable_ime")
    && !legacy.is_exists("ui_theme")
  );
  check(
    dnc.read_from_file(engine::io::utf8_path(custom))
    && dnc.is_exists("disable_ime")
    && !dnc.get_record_as_boolean("disable_ime")
  );
  config::Configuration restored(engine::io::utf8_path(dir.wstring()));
  check(restored.graphics.at("ui_language") == settings.graphics.at("ui_language"));
  check(restored.graphics.at("disable_ime") == "0" && restored.graphics.at("ui_theme") == "dark");
  restored.graphics.at("disable_ime") = "1";
  check(restored.save_config_file(true));
  check(settings.load_config_file() && settings.graphics.at("disable_ime") == "1");
  check(
    legacy.read_from_file(engine::io::utf8_path(native))
    && !legacy.is_exists("disable_ime")
    && !legacy.is_exists("ui_theme")
  );
  check(fs::remove(custom));
  check(settings.load_config_file() && settings.graphics.at("ui_language") == language);
  check(fs::remove(native) && fs::remove(dir));
}

auto visual_presets() -> void {
  using namespace engine::presentation;
  using enum VisualPreset;
  static_assert(
    uses_logical_canvas(present_filter::easu)
    && uses_logical_canvas(present_filter::compat_bilinear)
    && uses_logical_canvas(present_filter::integer_nearest)
    && !uses_logical_canvas(present_filter::sharp_bilinear)
    && uses_logical_canvas(present_filter::bicubic_lanczos)
  );
  static_assert(
    resolve_sprite_sampler(sprite_filter::linear, true) == sampler_mode::linear_wrap
    && resolve_sprite_sampler(sprite_filter::linear, false) == sampler_mode::point_wrap
    && resolve_sprite_sampler(sprite_filter::sharp, false) == sampler_mode::sharp_wrap
    && resolve_sprite_sampler(sprite_filter::point, true) == sampler_mode::point_wrap
    && resolve_sprite_sampler(sprite_filter::bicubic, true) == sampler_mode::bicubic_wrap
  );
  auto           options              = default_options();
  // The original 38 settings plus input delay and prediction mode.
  constexpr auto default_option_count = 38uz + 2;
  check(match_visual_preset(options) == hd_smooth && options.size() == default_option_count);
  check(options.at("dynamic_frame_delay") == "1" && is_flag("dynamic_frame_delay"));
  check(options.at("high_refresh_mode") == "strict" && valid_option("high_refresh_mode", "experience"));
  check(valid_option("high_refresh_mode", "strict") && !valid_option("high_refresh_mode", "unknown"));
  check(options.at("separate_text") == "1" && is_flag("separate_text") && make_present_config({}).separate_text);
  check(
    valid_option("separate_text", "0") && valid_option("separate_text", "1") && !valid_option("separate_text", "2")
  );
  check(options.at("subpixel") == "1" && is_flag("subpixel") && make_present_config({}).subpixel);
  check(valid_option("subpixel", "0") && valid_option("subpixel", "1") && !valid_option("subpixel", "bogus"));
  check(options.at("vsync") == "1" && is_flag("skip_key") && options.at("skip_key") == "1");
  check(options.at("disable_ime") == "1" && is_flag("disable_ime"));
  check(valid_option("disable_ime", "0") && valid_option("disable_ime", "1"));
  check(!valid_option("disable_ime", "true") && !valid_option("disable_ime", "2"));
  check(options.at("auto_update") == "1" && options.at("ignored_update_version").empty());
  options["auto_update"]            = "0";
  options["ignored_update_version"] = "1.2.3";
  check(options.at("ui_language") == "en" && options.at("script_codepage") == "auto");
  options["game_mode"]       = "ph3";
  options["ui_language"]     = "ja";
  options["script_codepage"] = "cp936";
  options["backend"]         = "d3d11";
  options["gpu"]             = "integrated";
  options["pause_on_blur"]   = "0";
  options["mute"] = options["vsync"] = "1";
  auto const initial                 = options;

  struct Expected {
    VisualPreset   preset;
    sprite_filter  sprite;
    present_filter scaling;
    bool           fxaa, cas;
    int            aa_strength, sharpness;
  };

  constexpr auto cases = std::to_array<Expected>({
    {    crisp,   sprite_filter::sharp,  present_filter::sharp_bilinear, false,  true, 100, 45},
    {hd_smooth, sprite_filter::bicubic,  present_filter::sharp_bilinear, false,  true, 100, 35},
    {pixel_art,   sprite_filter::point, present_filter::integer_nearest, false, false, 100, 50},
    {  classic,  sprite_filter::linear, present_filter::compat_bilinear, false, false, 100, 50},
    { balanced, sprite_filter::bicubic,  present_filter::sharp_bilinear, false, false, 100, 50}
  });
  for (auto const& expected: cases) {
    apply_visual_preset(options, expected.preset);
    auto const cfg = make_present_config(options);
    check(cfg.separate_text == cfg.subpixel);
    check(cfg.subpixel == (expected.preset != classic && expected.preset != pixel_art));
    check(match_visual_preset(options) == expected.preset && make_sprite_filter(options) == expected.sprite);
    check(
      cfg.filter == expected.scaling
      && (cfg.aa == present_aa::fxaa) == expected.fxaa
      && cfg.enable_cas == expected.cas
      && cfg.fxaa_strength == static_cast<float>(expected.aa_strength) / 100.f
      && cfg.cas_sharpness == static_cast<float>(expected.sharpness) / 100.f
    );
    check(options.at("auto_update") == "0" && options.at("ignored_update_version") == "1.2.3");
    check(options.at("ui_language") == "ja" && options.at("script_codepage") == "cp936");
    check(options.size() == initial.size() && !options.contains("preset"));
    for (auto key: {"backend", "gpu", "vsync", "pause_on_blur", "mute", "game_mode"})
      check(options.at(key) == initial.at(key));
    auto changed             = options;
    changed["separate_text"] = cfg.separate_text ? "0" : "1";
    check(match_visual_preset(changed) == custom);
    changed             = options;
    changed["subpixel"] = cfg.subpixel ? "0" : "1";
    check(match_visual_preset(changed) == custom);
    changed                  = options;
    changed["fxaa_strength"] = "7";
    check(match_visual_preset(changed) == (expected.fxaa ? custom : expected.preset));
    changed                  = options;
    changed["cas_sharpness"] = "7";
    check(match_visual_preset(changed) == (expected.cas ? custom : expected.preset));
  }
  options["filter"] = "bicubic_lanczos";
  check(match_visual_preset(options) == custom);
  auto const saved = options;
  apply_visual_preset(options, custom);
  check(saved == options);
}

auto selection() -> void {
  using enum gpu_preference;
  auto exercise = [](gpu_preference preference, bool high, bool low, gpu_preference expected) {
    std::vector<gpu_preference> attempts;
    auto start = [&]<class Backend>(std::type_identity<Backend>, DeviceConfig const& choice) -> status {
      attempts.push_back(choice.gpu);
      if (choice.prefer_warp) {
        check(!choice.require_gpu && !high && !low);
        return {};
      }
      check(choice.require_gpu && choice.accepts(true) != choice.accepts(false));
      // Only D3D11 has a discrete adapter, while D3D12 has the integrated one.
      if (choice.accepts(false) && high && Backend::backend_name == "d3d11") return {};
      if (choice.accepts(true) && low && Backend::backend_name == "d3d12") return {};
      return std::unexpected(error::platform_unavailable);
    };
    check(static_cast<bool>(backend_list::start("auto", {.gpu = preference}, start)));
    check(attempts.front() == (preference == integrated ? integrated : high_performance));
    check(attempts.back() == expected);
    if (!high && !low) check(attempts.size() == 7 && attempts[3] == integrated);
  };
  exercise(automatic, true, true, high_performance);
  exercise(automatic, false, true, integrated);
  exercise(automatic, true, false, high_performance);
  exercise(automatic, false, false, automatic);
  exercise(integrated, true, true, integrated);
  exercise(integrated, true, false, high_performance);
  DeviceConfig config{.prefer_warp = true, .prewarm = false};
  auto         list = backend_list::enumerate(config);
  check(
    list.size() == 3
    && list[2].name == "vulkan"
    && list[0].name == "d3d12"
    && list[1].name == "d3d11"
    && list[0].available
    && list[1].available
  );
  std::vector<std::string_view> hits;
  bool                          fail_first = false;
  auto                          action     = [&]<class backend_type>(std::type_identity<backend_type>) -> status {
    hits.push_back(backend_type::backend_name);
    if (fail_first && hits.back() == "d3d12") return std::unexpected(error::platform_unavailable);
    return {};
  };
  for (auto request: {"d3d12", "d3d11", "auto", ""}) {
    hits.clear();
    check(
      backend_list::select_and_run(request, config, action)
      && hits.size() == 1
      && hits.front() == (std::string_view(request) == "d3d11" ? "d3d11" : "d3d12")
    );
  }
  hits.clear();
  auto unknown = backend_list::select_and_run("unknown", config, action);
  check(!unknown && unknown.error() == error::platform_unavailable && hits.empty());
  fail_first = true;
  check(!backend_list::select_and_run("d3d12", config, action) && hits.size() == 1);
  hits.clear();
  check(
    backend_list::select_and_run("auto", config, action) && hits == std::vector<std::string_view>{"d3d12", "d3d11"}
  );
  if (list[2].available) {
    hits.clear();
    auto last = [&]<class T>(std::type_identity<T>) -> status {
      hits.push_back(T::backend_name);
      if constexpr (std::same_as<T, VulkanBackend>) return {};
      return std::unexpected(error::platform_unavailable);
    };
    check(
      backend_list::select_and_run("auto", config, last)
      && hits == std::vector<std::string_view>{"d3d12", "d3d11", "vulkan"}
    );
    hits.clear();
    check(backend_list::select_and_run("vulkan", config, last) && hits == std::vector<std::string_view>{"vulkan"});
  }
  std::println("enumerate=3 explicit and auto selection passed");
}

struct Readback {
  unsigned    width{}, height{};
  byte_buffer pixels;

  auto at(unsigned x, unsigned y) const -> rgba8 {
    check(x < width && y < height);
    rgba8 pixel;
    ranges::copy_n(pixels.data() + 4uz * (y * width + x), 4, pixel.begin());
    return pixel;
  }
};

auto read(auto& r, PixelComparison& comparison_log, RenderTargetHandle target) -> Readback {
  Readback image;
  check(r.readback_rgba(target, image.width, image.height, image.pixels).has_value());
  comparison_log.record(image.pixels);
  return image;
}

auto render(auto& r, PixelComparison& comparison_log, RenderPass const& pass) -> Readback {
  RenderFrame frame;
  frame.passes.emplace_back(pass);
  check(r.submit(frame).has_value());
  return read(r, comparison_log, pass.target);
}

// Independent reference equations in normalized channel space.
auto reference(blend_mode mode, double src, double dst, double sa, double da, bool is_alpha) -> double {
  using enum blend_mode;
  switch (mode) {
  case opaque             : return src;
  case alpha_inv          :
  case blend_mode::alpha  : return (is_alpha ? sa : src * sa) + dst * (1 - sa);
  case add_rgb            : return src + dst;
  case add_argb           : return (is_alpha ? sa : src * sa) + dst;
  case multiply           : return src * dst;
  case subtract           : return dst - (is_alpha ? sa : src * sa);
  case shadow             : return dst * (1 - src);
  case inv_destrgb        : return src * (1 - dst) + dst * (1 - src);
  case premultiplied_alpha: return src + dst * (1 - sa);
  case screen             : return src + dst * (1 - src);
  case darken             : return ranges::min(src, dst);
  case lighten            : return ranges::max(src, dst);
  case subtract_rgb       : return dst - src;
  case source_minus_dest  : return src - dst;
  case dest_over          : return dst + src * (1 - da);
  case source_in          : return src * da;
  case dest_in            : return dst * sa;
  case exclusive_or       : return src * (1 - da) + dst * (1 - sa);
  }
  std::terminate();
}

auto blending(auto& r, PixelComparison& comparison_log) -> void {
  constexpr auto names = std::to_array<char const*>(
    {"opaque",
     "alpha",
     "add_rgb",
     "add_argb",
     "multiply",
     "subtract",
     "shadow",
     "inv_destrgb",
     "alpha_inv",
     "premultiplied_alpha",
     "screen",
     "darken",
     "lighten",
     "subtract_rgb",
     "source_minus_dest",
     "dest_over",
     "source_in",
     "dest_in",
     "exclusive_or"}
  );
  static_assert(std::size(names) == blend_count);
  auto target = r.create_render_target(8, 8);
  check(target.has_value());
  constexpr rgba8 dst{135, 39, 202, 173};
  unsigned        worst{};
  for (unsigned i = 0; i < blend_count; ++i) {
    comparison_log.label = names[i];
    auto const      mode = static_cast<blend_mode>(i);
    constexpr rgba8 src{66, 198, 132, 99};
    RenderPass      pass{
      *target, {Color::from_rgba8(dst)}, {rectangle(0, 0, 8, 8, Color::from_rgba8(src).to_argb_u32(), {}, mode)}
    };
    auto out = render(r, comparison_log, pass);
    for (unsigned y = 0; y < 8; ++y)
      for (unsigned x = 0; x < 8; ++x)
        for (unsigned c = 0; c < 4; ++c) {
          auto const channel =
            mode == blend_mode::premultiplied_alpha && c < 3 ? (src[c] / 255.) * (src[3] / 255.) : src[c] / 255.;
          auto const expected = reference(mode, channel, dst[c] / 255., src[3] / 255., dst[3] / 255., c == 3);
          auto const error    = std::abs(std::lround(ranges::clamp(expected, 0., 1.) * 255) - out.at(x, y)[c]);
          if (error > 1) std::print(std::cerr, "blend {:d} channel {:d} delta={:d}\n", i, c, error);
          check(error <= 1);
          worst = ranges::max(worst, static_cast<unsigned>(error));
        }
  }
  for (auto mode:
       {blend_mode::alpha,
        blend_mode::add_rgb,
        blend_mode::add_argb,
        blend_mode::multiply,
        blend_mode::subtract,
        blend_mode::shadow,
        blend_mode::inv_destrgb,
        blend_mode::alpha_inv}) {
    RenderPass pass{*target, {Color::from_rgba8(dst)}, {rectangle(0, 0, 8, 8, 0x6342c684u, {}, mode)}};
    pass.draws.front().profile = blend_profile::ph3sx_separate;
    auto       pixel           = render(r, comparison_log, pass).at(4, 4);
    auto const alpha           = mode == blend_mode::add_rgb ? 255 : 99 + std::lround(173 * (1 - 99 / 255.));
    check(std::abs(pixel[3] - alpha) <= 1);
  }
  check(r.destroy_render_target(*target).has_value());
  std::print("blend=19/19 channels=4864 max_error={:d} LSB\n", worst);
}

auto instancing(auto& r, PixelComparison& comparison_log) -> void {
  comparison_log.label = "instancing";
  auto target          = r.create_render_target(64, 32);
  check(target.has_value());
  for (auto mode: {blend_mode::alpha, blend_mode::add_argb, blend_mode::subtract}) {
    constexpr auto tint = 0x69c65732u;
    RenderPass     plain{*target, {Color::from_argb_u32(0x7f8294a6u)}, {rectangle(0, 0, 64, 32, tint, {}, mode)}};
    plain.draws.front().profile = engine::graphics::blend_profile::ph3_legacy;
    auto expected               = render(r, comparison_log, plain);
    plain.draws.clear();
    auto& inst     = plain.sprites.emplace_back();
    inst.profile   = engine::graphics::blend_profile::ph3_legacy;
    inst.blend     = mode;
    inst.instances = {
      {.w = 32, .h = 32, .color = tint},
      {.x = 32, .w = 32, .h = 32, .color = tint}
    };
    auto actual = render(r, comparison_log, plain);
    for (unsigned y = 0; y < 32; ++y)
      for (unsigned x = 0; x < 64; ++x) check(expected.at(x, y) == actual.at(x, y));
    plain.sprites.clear();
    auto& run           = plain.draws.emplace_back();
    run.profile         = engine::graphics::blend_profile::ph3_legacy;
    run.blend           = mode;
    run.alpha_threshold = 0;
    std::vector<SpriteInstance> sequence;
    for (float x: {0.f, 32.f})
      sequence.push_back({x, 0, x + 32, 0, x, 32, x + 32, 32, 0, 0, 1, 1, tint, sprite_mode::transformed_quad});
    run.instances = sequence;
    auto ordered  = render(r, comparison_log, plain);
    for (unsigned y = 0; y < 32; ++y)
      for (unsigned x = 0; x < 64; ++x) check(expected.at(x, y) == ordered.at(x, y));
  }
  DrawSprites2d draw;
  for (unsigned i = 0; i < 512; ++i) {
    SpriteInstance item;
    item.x = static_cast<float>((i % 32) * 2);
    item.y = static_cast<float>((i / 32) * 2);
    item.w = item.h = 2;
    item.color      = 0xff000001u + i * 7919;
    draw.instances.push_back(item);
  }
  RenderPass pass{*target};
  pass.sprites.push_back(draw);
  auto const before = r.telemetry();
  auto       out    = render(r, comparison_log, pass);
  for (unsigned y = 0; y < 32; ++y)
    for (unsigned x = 0; x < 64; ++x)
      check(out.at(x, y) == Color::from_argb_u32(draw.instances[(y / 2) * 32 + x / 2].color).to_rgba8());
  check(
    r.telemetry().sprite_draws == before.sprite_draws + 1
    && r.telemetry().sprite_instances == before.sprite_instances + 512
  );
  rgba8 source{64, 0, 0, 128};
  auto  texture = r.create_texture(1, 1, pixel_format::rgba8_unorm, std::as_bytes(std::span(source)));
  check(texture.has_value());
  auto& batch     = pass.sprites.front();
  batch.texture   = *texture;
  batch.scope     = alpha_scope::premultiplied;
  batch.instances = {
    {.x         = 10,
     .y         = 10,
     .w         = 8,
     .h         = 4,
     .origin_x  = 4,
     .origin_y  = 2,
     .angle_rad = static_cast<float>(to_radians(90)),
     .mode      = sprite_mode::texture}
  };
  for (auto mode: {blend_mode::alpha, blend_mode::premultiplied_alpha}) {
    batch.blend = mode;
    auto pixels = render(r, comparison_log, pass);
    check(pixels.at(10, 7) == source && pixels.at(7, 10) == rgba8{});
  }
  check(r.destroy_texture(*texture) && r.destroy_render_target(*target));
  std::println("sprites=512 draws=1 pixels=2048 rotation and alpha scopes passed");
}

auto batched_draws(auto& r, PixelComparison& comparison_log) -> void {
  comparison_log.label = "batched_draws";
  auto target          = r.create_render_target({40, 32, true});
  check(target.has_value());
  RenderPass pass{*target};
  pass.draws.resize(1280);
  for (unsigned i = 0; i < 1280; ++i) {
    auto& draw             = pass.draws.at(i);
    draw                   = rectangle(0, 0, 1, 1, 0xffff0000);
    draw.projected         = true;
    draw.camera.view       = translation(static_cast<float>(i % 40), static_cast<float>(i / 40), 0.5f);
    draw.camera.projection = mul(draw.camera.view, ortho_off_center_lh(0, 40, 32, 0, 0, 1));
    if (i % 2)
      draw.fog = {
        true, 0, i % 4 == 1 ? 0.f : 0.5f, {0, 1, 0, 1}
      };
    draw.depth_test = i % 3 == 0;
  }
  auto image = render(r, comparison_log, pass);
  for (unsigned i = 0; i < 1280; ++i)
    check(image.at(i % 40, i / 40) == (i % 2 ? rgba8{0, 255, 0, 255} : rgba8{255, 0, 0, 255}));
  auto texture = r.render_target_texture(*target);
  check(texture.has_value());
  pass.draws.front().texture = *texture;
  check(!r.submit({{pass}}));
  pass.draws.resize(24);
  // Each column is a different comparison, rows are below, equal, above.
  constexpr std::array<unsigned, 8> accepts{0, 1, 2, 3, 4, 5, 6, 7};
  for (unsigned y = 0; y < 3; ++y) {
    for (unsigned x = 0; x < 8; ++x) {
      float left = static_cast<float>(x), top = static_cast<float>(y);
      auto& draw           = pass.draws.at(8 * y + x);
      draw                 = rectangle(left, top, left + 1, top + 1, 0x7fffffff + (y << 24));
      draw.alpha_threshold = 128.f / 255;
      draw.comparison      = static_cast<alpha_compare>(x + 1);
    }
  }
  image = render(r, comparison_log, pass);
  for (unsigned y = 0; y < 3; ++y)
    for (unsigned x = 0; x < 8; ++x) check(image.at(x, y)[0] == ((accepts[x] & (1u << y)) ? 255 : 0));
  check(r.destroy_render_target(*target).has_value());
  std::println("single pass draws=1280 camera+fog pixels=1280 alpha comparisons=24/24 self-sampling rejected");
}

auto equal_depth(auto& r, PixelComparison& comparison_log) -> void {
  comparison_log.label = "equal_depth";
  auto target          = r.create_render_target({96, 112, true});
  check(target.has_value());
  RenderPass pass{*target};
  pass.viewport        = {0, 0, 96, 112};
  auto const zero_near = perspective_from_scale_lh(1, 1, 0, 768);
  // Cross the clip planes with many differently sloped overlapping polygons.
  pass.draws.resize(32);
  for (unsigned i = 1; i <= 32; ++i) {
    auto& draw             = pass.draws.at(i - 1);
    draw.camera.projection = zero_near;
    draw.depth_test = draw.depth_write = draw.projected = true;
    float z                                             = 17.19f * static_cast<float>(i);
    auto  vertex                                        = [&](float x, float y, float depth) {
      return Vertex2d{x * depth, y * depth, depth, 0, 0, 0xff000000u | i};
    };
    draw.vertices = {vertex(-2, -2, z), vertex(7, -2, 591.73f - z), vertex(-2, 8, z + 17.3f)};
  }
  auto image = render(r, comparison_log, pass);
  for (unsigned y = 0; y < image.height; ++y)
    for (unsigned x = 0; x < image.width; ++x) check(image.at(x, y)[2] == 32);
  pass.clear_depth.depth = 0.5f;
  pass.clear.color       = Color::from_argb_u32(0xff000000);
  check(render(r, comparison_log, pass).at(48, 56)[2] == 0);
  check(r.destroy_render_target(*target).has_value());
  std::println("near=0 clipped layers=32 exact far-depth ties=10752 nearer depth preserved");
}

auto geometry(auto& r, PixelComparison& comparison_log) -> void {
  comparison_log.label = "MSAA geometry";
  check(!r.create_render_target({32, 32, true, 2}));
  auto target = r.create_render_target({32, 32, true, 4});
  check(target.has_value());
  std::vector<Vertex3d> vertices;
  for (unsigned layer = 0; layer < 2; ++layer) {
    float const z     = layer ? 4.f : 2.f;
    auto const  color = layer ? 0xff00ff00u : 0xffff0000u;
    vertices.push_back({-0.86f * z, -0.84f * z, z, 0, 0, -1, 0, 64, color});
    vertices.push_back({0, 0.9f * z, z, 0, 0, -1, 32, 0, color});
    vertices.push_back({0.86f * z, -0.84f * z, z, 0, 0, -1, 64, 64, color});
  }
  constexpr std::array indices{0u, 1u, 2u, 3u, 4u, 5u};
  auto const           before = r.telemetry();
  auto                 mesh   = r.create_mesh(vertices, indices);
  check(mesh.has_value());
  RenderPass pass{*target};
  pass.camera.projection = perspective_fov_lh(to_radians(90), 1, 1, 8);
  pass.meshes.push_back({*mesh});
  auto first = render(r, comparison_log, pass);
  check(first.at(16, 16) == rgba8{255, 0, 0, 255});
  unsigned partial{};
  for (unsigned y = 0; y < 32; ++y)
    for (unsigned x = 0; x < 32; ++x) {
      auto a = first.at(x, y)[3];
      if (a && a < 255) ++partial;
    }
  check(partial > 0);
  auto& draw      = pass.meshes.front();
  draw.depth_test = draw.depth_write = false;
  check(render(r, comparison_log, pass).at(16, 16) == rgba8{0, 255, 0, 255});
  draw.depth_test = draw.depth_write = true;
  draw.fog_enable                    = true;
  pass.fog                           = {
    true, 1, 3, {0, 0, 1, 1}
  };
  auto const fog = render(r, comparison_log, pass).at(16, 16);
  check(std::abs(fog[0] - 128) <= 1 && fog[1] == 0 && std::abs(fog[2] - 128) <= 1);
  for (auto start: {0.f, 1.f}) {
    pass.fog = {
      true, start, 0, {0, 0, 1, 1}
    };
    check(render(r, comparison_log, pass).at(16, 16) == rgba8{0, 0, 255, 255});
  }
  {
    // A single tilted quad spanning eye.z across fog start must stay unfogged in front of start.
    std::array<Vertex3d, 4> quad{
      {
       {-40.f, -10.f, 10.f, 0, 0, -1, 0, 0, 0xff0000ff},
       {40.f, -10.f, 10.f, 0, 0, -1, 1, 0, 0xff0000ff},
       {-40.f, 30.f, 30.f, 0, 0, -1, 0, 1, 0xff0000ff},
       {40.f, 30.f, 30.f, 0, 0, -1, 1, 1, 0xff0000ff},
       }
    };
    constexpr std::array<unsigned, 6> quad_indices{0u, 2u, 1u, 1u, 2u, 3u};
    auto                              span_mesh = r.create_mesh(quad, quad_indices);
    check(span_mesh.has_value());
    RenderPass span_pass{*target};
    span_pass.camera.projection = perspective_fov_lh(to_radians(90), 1, 1, 50);
    span_pass.fog               = {
      true, 18.f, 28.f, {1, 0, 0, 1}
    };
    span_pass.meshes.push_back({.mesh = *span_mesh, .depth_test = false, .depth_write = false, .fog_enable = true});
    auto const span_image = render(r, comparison_log, span_pass);
    auto const near_px    = span_image.at(16, 16);
    auto const far_px     = span_image.at(16, 4);
    check(
      near_px[0] == 0
      && near_px[2] == 255
      && far_px[0] >= 130
      && far_px[0] <= 145
      && far_px[2] >= 110
      && far_px[2] <= 125
    );
    check(r.destroy_mesh(*span_mesh).has_value());
  }
  draw.fog_enable = false;
  std::array<rgba8, 64> checker{};
  for (unsigned i = 0; i < 64; ++i) checker[i] = ((i / 8 + i) % 2) ? rgba8{255, 255, 255, 255} : rgba8{0, 0, 0, 255};
  auto texture = r.create_texture(8, 8, pixel_format::rgba8_unorm, std::as_bytes(std::span(checker)), {true});
  check(texture.has_value());
  draw.texture   = *texture;
  auto const mip = render(r, comparison_log, pass).at(16, 16);
  check(std::abs(mip[0] - 128) <= 1 && mip[1] == 0 && mip[2] == 0);
  auto single = r.create_render_target({32, 32, true});
  auto view   = r.render_target_texture(*target);
  check(single && view);
  RenderPass sampled{*single, {}, {rectangle(0, 0, 32, 32, 0xffffffff, *view)}};
  check(render(r, comparison_log, sampled).at(16, 16) == mip);
  // Point sampling separates minification through the mip chain from base-level interpolation.
  draw.sampler = sampler_mode::point_clamp;
  check(render(r, comparison_log, pass).at(16, 16) == mip);
  auto base = r.create_texture(8, 8, pixel_format::rgba8_unorm, std::as_bytes(std::span(checker)));
  check(base.has_value());
  draw.texture        = *base;
  auto const base_red = render(r, comparison_log, pass).at(16, 16)[0];
  check((base_red == 0 || base_red == 255) && r.destroy_texture(*base));
  pass.target  = *single;
  draw.texture = {};
  check(render(r, comparison_log, pass).at(16, 16) == rgba8{255, 0, 0, 255});
  check(r.telemetry().mesh_uploads == before.mesh_uploads + 2 && r.telemetry().mesh_draws == before.mesh_draws + 10);
  check(r.destroy_mesh(*mesh) && !r.destroy_mesh(*mesh) && !r.submit({{pass}}));
  check(r.destroy_texture(*texture) && r.destroy_render_target(*target) && r.destroy_render_target(*single));
  std::print(
    "mesh uploads=1 draws=9 depth=near fog={:d},{:d},{:d} mip={:d} base={:d} MSAA4x partial={:d} "
    "resolve=readback+sample\n",
    fog[0],
    fog[1],
    fog[2],
    mip[0],
    base_red,
    partial
  );
}

auto gdi_font_selection() -> void {
  namespace desktop = engine::platform::desktop;
  text::GlyphAtlas atlas;
  text::FontStyle  initial{.family = L"Courier New", .height = 24, .charset = 1};
  desktop::with_metrics(initial, [&](auto measure, auto glyph) {
    for (auto charset: std::to_array<std::uint8_t>({128, 1})) {
      text::FontStyle font{.family = {}, .height = 24, .charset = charset};
      auto const      mapped = text::to_utf8(desktop::resolve_font_face(font)).value_or("");
      check(!mapped.empty() && atlas.has_family(mapped));
      text::TextStyle style{.family = "", .font_size_px = 24, .charset = charset};
      auto const      direct = atlas.layout("lSe", style);
      style.family           = mapped;
      auto const named       = atlas.layout("lSe", style);
      check(
        direct
        && named
        && direct->width == named->width
        && direct->instances.size() == 3
        && named->instances.size() == direct->instances.size()
      );
      for (auto i: {0uz, 1uz, 2uz}) {
        auto const& a = direct->instances[i];
        auto const& b = named->instances[i];
        check(a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h);
      }
      auto const raster    = text::rasterize(atlas, {U'l', font}, {.pixels = 24, .scale = 1});
      auto const reference = atlas.layout("l", style);
      check(raster && reference && raster->width == reference->width);
      auto const joiner = glyph({U'\u200d', font});
      check(joiner && joiner->advance == 0);
      desktop::with_metrics(font, [&](auto fresh, auto) {
        check(measure(L"lllS", font).width == fresh(L"lllS", font).width);
      });
      for (auto cp: {U'l', U'S', U'🌟'}) {
        auto const metrics = glyph({cp, font});
        check(metrics && metrics->advance > 0);
        if (cp > 0xffff) check(metrics->advance == measure(L"🌟", font).width);
      }
    }
    for (auto name: {L"Small Fonts", L"System", L"Arial", L"Courier New"}) {
      text::FontStyle font{.family = name, .height = 12, .charset = 1};
      auto const      metrics = glyph({U'l', font});
      desktop::with_metrics(font, [&](auto fresh, auto) {
        check(metrics && metrics->advance > 0 && metrics->advance == fresh(L"l", font).width);
      });
    }
  });
}

auto memory_cff() -> void {
  auto const directory = io::native_path(platform::desktop::environment("DNC_TEST_CFF_DIR"));
  if (directory.empty()) return;
  text::GlyphAtlas atlas;
  for (auto name: {"AdobeClean-Regular.otf", "AdobeClean-Bold.otf"}) {
    auto const bytes = test_files::read(fs::path{directory} / name);
    check(!bytes.empty() && atlas.install_font(std::as_bytes(std::span{bytes})));
  }
  auto ink = [&](std::string const& name, int weight, float size, float scale) {
    check(atlas.has_family(name));
    auto const run = atlas.layout(
      "H", {.family = name, .font_size_px = size, .raster_scale = scale, .weight = weight, .charset = 128}
    );
    check(run && run->instances.size() == 1);
    auto const& q = run->instances[0];
    auto     px   = [&](float uv) { return static_cast<unsigned>(std::lround(uv * static_cast<float>(atlas.side()))); };
    unsigned sum{};
    for (auto y = px(q.v0); y < px(q.v1); ++y)
      for (auto x = px(q.u0); x < px(q.u1); ++x) sum += atlas.pixels()[y * atlas.side() + x];
    return sum;
  };
  auto const regular = ink("Adobe Clean", 400, 24, 2.25f);
  auto const bold    = ink("Adobe Clean", 700, 24, 2.25f);
  check(regular > 0 && bold > regular);
  check(ink("AdobeClean-Regular", 400, 24, 2.25f) == regular);
  check(ink("AdobeClean-Bold", 400, 24, 2.25f) == bold);
  // Equal physical em sizes use distinct cache entries for the two raster modes.
  auto const before = atlas.rasterizations();
  check(ink("Adobe Clean", 400, 54, 1) > 0 && atlas.rasterizations() == before + 1);
  check(ink("Adobe Clean", 400, 24.5f, 1) > 0);
}

void named_weight(fs::path const& directory) {
  text::GlyphAtlas atlas;
  check(atlas.has_family("Segoe UI Bold"));
  // Light and Semibold have different Win32 names within the same typographic family.
  // Bold shares the regular Win32 name and exercises the full-name lookup.
  for (auto name: {"segoeuib.ttf", "segoeui.ttf", "seguisb.ttf", "segoeuil.ttf"}) {
    auto const file = test_files::read(directory / "Fonts" / name);
    check(!file.empty() && atlas.install_font(std::as_bytes(std::span(file))));
  }
  auto ink = [&](std::string const& name) {
    check(atlas.has_family(name));
    auto run = atlas.layout("H", {.family = name, .font_size_px = 56, .weight = 400});
    check(run && run->instances.size() == 1);
    auto const& q = run->instances.front();
    auto     px   = [&](float uv) { return static_cast<unsigned>(std::lround(uv * static_cast<float>(atlas.side()))); };
    unsigned sum{};
    for (auto y = px(q.v0); y < px(q.v1); ++y)
      for (auto x = px(q.u0); x < px(q.u1); ++x) sum += atlas.pixels()[y * atlas.side() + x];
    return sum;
  };
  auto const light    = ink("Segoe UI Light");
  auto const semibold = ink("Segoe UI Semibold");
  check(light > 0 && semibold * 10 > light * 11);
  auto const regular = ink("Segoe UI");
  auto const before  = atlas.rasterizations();
  auto const bold    = ink("Segoe UI Bold");
  check(regular > 0 && bold * 10 > regular * 11 && atlas.rasterizations() == before + 1);
  check(ink("Segoe UI Bold") == bold && ink("Segoe UI") == regular && atlas.rasterizations() == before + 1);
}

auto japanese_weight_and_outline() -> void {
  text::GlyphAtlas atlas;
  auto const       directory = io::native_path(platform::desktop::environment("DNC_TEST_FONT_DIR"));
  if (!directory.empty()) {
    for (auto file: {"GenShinGothic-P-Medium.ttf", "GenShinGothic-P-Bold.ttf"}) {
      auto font = test_files::read(fs::path{directory} / file);
      check(!font.empty() && atlas.install_font(std::as_bytes(std::span{font})));
    }
    check(atlas.has_family("Gen Shin Gothic P Medium") && atlas.has_family("Gen Shin Gothic P Bold"));
  }
  text::TextStyle style{
    .family           = directory.empty() ? "Segoe UI" : "Gen Shin Gothic P",
    .font_size_px     = 36,
    .weight           = 500,
    .outline_width_px = 2
  };
  check(atlas.has_family(style.family));
  auto ink = [&] {
    auto run = atlas.layout(directory.empty() ? "H" : "堂", style);
    check(run && run->instances.size() == 2);
    auto const& stroke = run->instances.front();
    auto const& body   = run->instances.back();
    auto        at     = [&](auto const& q, unsigned x, unsigned y) {
      auto px = [&](float v) { return static_cast<unsigned>(std::lround(v * static_cast<float>(atlas.side()))); };
      return atlas.pixels()[(px(q.v0) + y) * atlas.side() + px(q.u0) + x];
    };
    unsigned sum{};
    for (unsigned y{}; y < static_cast<unsigned>(body.h); ++y)
      for (unsigned x{}; x < static_cast<unsigned>(body.w); ++x) {
        if (auto a = at(body, x, y)) {
          check(at(stroke, x + 2, y + 2) == 255 && (stroke.color >> 24) == 255);
          sum += a;
        }
      }
    return sum;
  };
  auto medium  = ink();
  style.weight = 700;
  auto bold    = ink();
  check(medium && bold > medium);
  if (!directory.empty()) {
    style.weight = 400;
    style.family = "Gen Shin Gothic P Medium";
    check(ink() == medium);
    style.family = "Gen Shin Gothic P Bold";
    check(ink() == bold);
  }
  style.underline = true;
  auto rule       = atlas.layout(" ", style);
  check(rule && rule->instances.size() == 1 && rule->instances[0].w > 0 && rule->instances[0].h >= 1);
}

void shadow_border() {
  text::GlyphAtlas atlas;
  auto             verify = [&](auto const& run, int scale) {
    check(run && run->instances.size() == 2);
    auto const& stroke = run->instances.front();
    auto const& body   = run->instances.back();
    check(stroke.x == body.x - 1 && stroke.y == body.y - 1);
    check(stroke.w == body.w + 3 && stroke.h == body.h + 3);
    auto extent = [scale](float logical) { return static_cast<int>(std::lround(logical * static_cast<float>(scale))); };
    auto alpha  = [&](SpriteInstance const& q, int x, int y) -> std::uint8_t {
      if (x < 0 || y < 0 || x >= extent(q.w) || y >= extent(q.h)) return 0;
      auto px = [&](float uv) { return static_cast<int>(std::lround(uv * static_cast<float>(atlas.side()))); };
      return atlas.pixels()[static_cast<unsigned>(px(q.v0) + y) * atlas.side() + static_cast<unsigned>(px(q.u0) + x)];
    };
    // Check the entire mask, including the clipped top-left and the transparent corners.
    for (int y{}; y < extent(stroke.h); ++y)
      for (int x{}; x < extent(stroke.w); ++x) {
        int expected{};
        for (int dy = -scale; dy <= 2 * scale; ++dy)
          for (int dx = -scale; dx <= 2 * scale; ++dx) {
            auto const distance = std::abs(dx) + std::abs(dy);
            auto const a        = alpha(body, x - scale - dx, y - scale - dy);
            if (!a || distance > 2 * scale) continue;
            if (distance < 2 * scale) expected = 255;
            else expected += (2 * a / distance) / (dx <= 0 || dy <= 0 ? 2 : 1);
          }
        check(alpha(stroke, x, y) == ranges::min(255, expected));
      }
  };
  for (int scale: {1, 2}) {
    text::TextStyle style{
      .family = "Segoe UI", .font_size_px = 40, .raster_scale = static_cast<float>(scale), .outline_width_px = 2
    };
    auto full = atlas.layout("H", style);
    check(full && full->instances.size() == 2 && full->instances[0].w == full->instances[1].w + 4);
    auto const before   = atlas.rasterizations();
    style.shadow_border = true;
    verify(atlas.layout("H", style), scale);
    check(atlas.rasterizations() == before + 1);
    text::GlyphCacheKey key{
      .code = U'H', .font = {.family = L"Segoe UI", .border = text::Border::shadow, .thickness = 2}
    };
    text::RasterMetrics metrics{.pixels = 40, .scale = static_cast<float>(scale)};
    verify(text::rasterize(atlas, key, metrics), scale);
    check(atlas.rasterizations() == before + 1);
    for (int thickness: {0, -1}) {
      key.font.thickness = thickness;
      auto plain         = text::rasterize(atlas, key, metrics);
      check(plain && plain->instances.size() == 1);
    }
  }
}

auto scaled_borders() -> void {
  text::GlyphAtlas atlas;
  constexpr float  scale = 2.25f;
  auto pixel = [&](float uv) { return static_cast<int>(std::lround(uv * static_cast<float>(atlas.side()))); };
  for (bool shadow: {false, true}) {
    auto const run = atlas.layout(
      "S",
      {.family = "Segoe UI", .font_size_px = 27, .raster_scale = scale, .outline_width_px = 2, .shadow_border = shadow}
    );
    check(run && run->instances.size() == 2);
    auto const& stroke = run->instances.front();
    auto const& body   = run->instances.back();
    auto        alpha  = [&](SpriteInstance const& q, int x, int y) -> int {
      x += pixel(q.u0);
      y += pixel(q.v0);
      if (x < pixel(q.u0) || y < pixel(q.v0) || x >= pixel(q.u1) || y >= pixel(q.v1)) return 0;
      return atlas.pixels()[static_cast<std::size_t>(y) * atlas.side() + static_cast<unsigned>(x)];
    };
    constexpr int radius  = 5;
    int const     leading = shadow ? 3 : radius;
    int           fringe{}, core{};
    for (int y{}; y < pixel(stroke.v1) - pixel(stroke.v0); ++y) {
      for (int x{}; x < pixel(stroke.u1) - pixel(stroke.u0); ++x) {
        int peak{}, edge{};
        for (int dy = -leading; dy <= radius; ++dy)
          for (int dx = -leading; dx <= radius; ++dx) {
            auto const distance = std::abs(dx) + std::abs(dy);
            if (distance > radius) continue;
            auto const a = alpha(body, x - leading - dx, y - leading - dy);
            if (distance < radius) peak = ranges::max(peak, a);
            else edge += (2 * a / radius) / (shadow && (dx <= 0 || dy <= 0) ? 2 : 1);
          }
        if (peak == 255) {
          check(alpha(stroke, x, y) == 255);
          ++core;
        } else if (peak > 0 && peak < 64 && peak + edge < 255) {
          check(alpha(stroke, x, y) >= peak && alpha(stroke, x, y) <= peak + edge);
          ++fringe;
        }
      }
    }
    check(fringe > 0 && core > 0);
  }
}

auto lettering(auto& r, PixelComparison& comparison_log) -> void {
  comparison_log.label = "lettering";
  text::GlyphAtlas atlas;
  auto const       directory = io::native_path(platform::desktop::environment("WINDIR"));
  check(!directory.empty());
  gdi_font_selection();
  memory_cff();
  named_weight(directory);
  japanese_weight_and_outline();
  scaled_borders();
  shadow_border();
  auto const font = test_files::read(fs::path(directory) / "Fonts/segoeui.ttf");
  check(!font.empty() && atlas.install_font(std::as_bytes(std::span(font))) && atlas.has_family("Segoe UI"));
  check(!atlas.install_font({}));
  text::TextStyle style;
  style.family                     = "Segoe UI";
  style.font_size_px               = 24;
  style.top_color                  = {1, 1, 1, 1};
  style.bottom_color               = {0.2f, 0.6f, 1, 1};
  style.outline_width_px           = 1;
  style.outline_color              = {0.1f, 0.1f, 0.5f, 1};
  style.shadow_offset_x            = 2;
  style.shadow_offset_y            = 2;
  constexpr std::string_view label = "Score 12345 \xe5\xbc\xbe\xe5\xb9\x95";
  text::GlyphAtlas           unicode;
  auto                       supplementary = unicode.layout("𠀋🌟", style);
  check(supplementary && supplementary->instances.size() == 6);
  text::GlyphAtlas small(128);
  check(small.epoch() == 1);
  auto run = small.layout("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789", style);
  check(run && small.epoch() > 1 && run->pages.size() == 186 && run->pages.size() == run->instances.size());
  auto first_page = run->pages.front();
  check(first_page != small.page());
  auto const has_ink = [](std::span<std::uint8_t const> p) { return ranges::any_of(p, [](auto x) { return x != 0; }); };
  check(has_ink(*first_page));
  auto epoch = small.epoch();
  small.mark_uploaded();
  check(!small.install_font({}) && small.epoch() == epoch && !small.dirty());
  check(small.install_font(std::as_bytes(std::span(font))) && small.epoch() == epoch + 1 && small.dirty());
  check(!has_ink(small.pixels()) && has_ink(*first_page));
  auto missing = small.layout("\xf4\x8f\xbf\xbf", style);
  check(missing.has_value());
  small.reset();
  check(small.epoch() == epoch + 2 && !has_ink(small.pixels()));
  auto one = small.layout("A", style);
  check(
    one && !one->instances.empty() && one->instances.front().u0 == 2.f / 128 && one->instances.front().v0 == 2.f / 128
  );
  std::print(
    "DirectWrite 128x128 epochs={:d} retained page, install, missing U+10FFFF, reset passed\n",
    static_cast<unsigned long long>(small.epoch())
  );
  text::GlyphAtlas hot;
  check(hot.install_font(std::as_bytes(std::span(font))) && hot.prewarm(label, style));
  auto const count = hot.rasterizations();
  hot.mark_uploaded();
  auto warm = hot.layout(label, style);
  check(count && warm && !hot.dirty() && count == hot.rasterizations());
  auto low = atlas.layout(label, style);
  check(low && low->instances.size() == warm->instances.size() && ranges::equal(hot.pixels(), atlas.pixels()));
  check(!hot.prewarm("\xff", style));
  check(low && low->instances.size() == 36 && atlas.dirty());
  atlas.mark_uploaded();
  style.raster_scale = 2;
  auto high          = atlas.layout(label, style);
  check(
    high && high->instances.size() == 36 && low->width == high->width && low->height == high->height && atlas.dirty()
  );
  auto const size     = atlas.side();
  auto const coverage = atlas.pixels();
  auto const px       = [size](float coord) { return static_cast<int>(std::lround(coord * static_cast<float>(size))); };
  auto const height   = [&](SpriteInstance const& q) { return px(q.v1) - px(q.v0); };
  auto const h1 = height(low->instances.back()), h2 = height(high->instances.back());
  check(h1 > 10 && std::abs(h1 * 2 - h2) <= 3);
  for (auto const& item: high->instances) {
    int const x0 = px(item.u0), x1 = px(item.u1), y0 = px(item.v0), y1 = px(item.v1);
    check(x0 >= 2 && y0 >= 2 && x1 + 2 <= static_cast<int>(size) && y1 + 2 <= static_cast<int>(size));
    unsigned ink{};
    for (int y = y0 - 2; y < y1 + 2; ++y)
      for (int x = x0 - 2; x < x1 + 2; ++x) {
        auto a = coverage[static_cast<unsigned>(y) * size + static_cast<unsigned>(x)];
        if (x < x0 || x >= x1 || y < y0 || y >= y1) check(a == 0);
        else if (a) ++ink;
      }
    check(ink > 0);
  }
  auto wrapped         = style;
  wrapped.family       = "missing-family-for-test";
  wrapped.align        = text::alignment::trailing;
  wrapped.max_width    = 120;
  wrapped.raster_scale = 1.5f;
  wrapped.weight       = 700;
  wrapped.italic       = true;
  auto lines           = atlas.layout("A\nB", wrapped);
  check(
    lines
    && lines->height > high->height
    && lines->instances.front().x > 60
    && lines->instances[1].y > lines->instances[0].y
  );
  check(!atlas.layout("\xff", style));
  auto texture = r.create_texture(size, size, pixel_format::r8_unorm, std::as_bytes(coverage));
  check(texture.has_value());
  atlas.mark_uploaded();
  check(atlas.layout(label, style) && !atlas.dirty());
  auto target = r.create_render_target(512, 96);
  check(target.has_value());
  auto draw = high->sprites(*texture);
  for (auto& q: draw.instances) {
    q.x  = 12 + q.x * 2;
    q.y  = 8 + q.y * 2;
    q.w *= 2;
    q.h *= 2;
  }
  RenderPass pass{*target};
  pass.sprites.push_back(draw);
  auto     output = render(r, comparison_log, pass);
  unsigned ink{}, gray{}, gradient{};
  for (unsigned y = 0; y < 96; ++y)
    for (unsigned x = 0; x < 512; ++x) {
      auto p = output.at(x, y);
      if (p[3]) ++ink;
      if (p[3] > 0 && p[3] < 255) ++gray;
      if (p[2] > p[0] && p[2] > 200) ++gradient;
    }
  check(ink > 1500 && ink < 20000 && gray > 100 && gradient > 100);
  check(r.destroy_texture(*texture) && r.destroy_render_target(*target));
  std::print(
    "DirectWrite glyphs=12 quads=36 scale=1x/2x height={:d}/{:d} gutter=2 ink={:d} partial={:d} gradient={:d} "
    "cache=hit\n",
    h1,
    h2,
    ink,
    gray,
    gradient
  );
}

auto pixel_delta(auto const& a, auto const& b) -> int {
  check(a.size() == b.size() && !a.empty());
  int worst{};
  for (std::size_t i{}; i < a.size(); ++i)
    worst = ranges::max(worst, std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i])));
  return worst;
}

auto optimized_samples(auto& r) -> void {
  auto const& code{builtin::optimized()};
  for (auto bytes: code.specialized) check(!bytes.empty() && bytes.data() != code.pixel.data());
  auto target{r.create_render_target({32, 32, true, 1})};
  check(target.has_value());
  RenderPass pass{*target};
  pass.draws.reserve(2);
  pass.clear.color = Color::from_argb_u32(0x48301355u);
  auto&        draw{pass.draws.emplace_back()};
  auto const   render_pixels{[&](bool generic) {
    draw.generic_sampling = generic;
    Readback output;
    check(r.submit({{pass}}) && r.readback_rgba(*target, output.width, output.height, output.pixels));
    return output;
  }};
  auto const   compare{[&] {
    auto ref{render_pixels(true)};
    auto actual{render_pixels(false)};
    return pixel_delta(ref.pixels, actual.pixels);
  }};
  auto const   upload{[&](image::Image const& img) {
    auto tex{r.create_texture(img.width, img.height, pixel_format::rgba8_unorm, std::as_bytes(std::span(img.rgba)))};
    check(tex.has_value());
    return *tex;
  }};
  image::Image src{8, 8, std::vector<std::uint8_t>(256)};
  for (unsigned i{}; i < 64; ++i) {
    src.rgba[4 * i]     = static_cast<std::uint8_t>(i * 17);
    src.rgba[4 * i + 1] = static_cast<std::uint8_t>(i * 31);
    src.rgba[4 * i + 2] = static_cast<std::uint8_t>(255 - i * 3);
  }
  std::array<int, 4> cubic{};
  int                sampling_error{}, discard_error{};
  std::array<int, 6> filter_errors{};
  std::array<int, 2> premult{};
  for (unsigned test{}; test < cubic.size(); ++test) {
    for (unsigned i{}; i < 64; ++i)
      src.rgba[4 * i + 3] = test == 0 ? 0
                          : test == 1 ? 255
                          : test == 2 ? static_cast<std::uint8_t>(
                                          i % 8 < 3    ? 0
                                          : i % 8 == 3 ? 128
                                                       : 255
                                        )
                                      : static_cast<std::uint8_t>(i % 8 < 4 ? 255 : 0);
    auto const texture{upload(src)};
    draw         = rectangle(0, 0, 32, 32, 0xffffffffu, texture, blend_mode::opaque);
    draw.sampler = sampler_mode::bicubic_wrap;
    if (test == 3)
      for (auto& vertex: draw.vertices) vertex.u *= .5f;
    cubic[test] = compare();
    if (!test) {
      draw.sampler = sampler_mode::point_wrap;
      for (auto mode:
           {blend_mode::alpha,
            blend_mode::add_argb,
            blend_mode::subtract,
            blend_mode::premultiplied_alpha,
            blend_mode::opaque,
            blend_mode::add_rgb,
            blend_mode::multiply,
            blend_mode::shadow,
            blend_mode::alpha_inv}) {
        draw.blend    = mode;
        discard_error = ranges::max(discard_error, compare());
        if (zero_alpha_identity(mode)) check(render_pixels(false).at(2, 2) == rgba8{48, 19, 85, 72});
      }
    }
    if (!test) {
      // Transparent foreground still owns depth. An opaque draw behind it must fail.
      draw.blend      = blend_mode::alpha;
      draw.depth_test = draw.depth_write = true;
      auto& behind{pass.draws.emplace_back(rectangle(0, 0, 32, 32, 0xffffffffu))};
      behind.depth_test = true;
      for (auto& vertex: behind.vertices) vertex.z = .5f;
      check(render_pixels(false).at(3, 3) == rgba8{48, 19, 85, 72});
      draw.depth_write = false;
      check(render_pixels(false).at(3, 3) == rgba8{255, 255, 255, 255});
      pass.draws.pop_back();
    }
    if (test == 2) {
      unsigned index{};
      for (auto filter:
           {sampler_mode::point_wrap,
            sampler_mode::linear_wrap,
            sampler_mode::bicubic_wrap,
            sampler_mode::sharp_wrap,
            sampler_mode::object_first,
            sampler_mode::anisotropic_wrap}) {
        draw.sampler           = filter;
        filter_errors[index++] = compare();
        sampling_error         = ranges::max(filter_errors);
      }
      auto const copy{image::premultiply_rgba(src)};
      check(copy.has_value());
      auto const pma{upload(*copy)};
      draw.sampler = sampler_mode::bicubic_wrap;
      for (unsigned i{}; i < premult.size(); ++i) {
        draw.blend   = i ? blend_mode::add_argb : blend_mode::alpha;
        draw.texture = texture;
        draw.scope   = alpha_scope::straight;
        auto ref{render_pixels(true)};
        draw.texture = pma;
        draw.scope   = alpha_scope::premultiplied;
        premult[i]   = pixel_delta(ref.pixels, render_pixels(false).pixels);
      }
      check(r.destroy_texture(pma).has_value());
    }
    check(r.destroy_texture(texture).has_value());
  }
  std::println(
    "GPU max_abs_diff /255 transparent={} opaque={} mixed={} tile={} discard={} sampler={} premult_alpha={} "
    "premult_add={}",
    cubic[0],
    cubic[1],
    cubic[2],
    cubic[3],
    discard_error,
    sampling_error,
    premult[0],
    premult[1]
  );
  std::println(
    "Filter max_abs_diff /255 point={} linear={} bicubic={} sharp={} object={} aniso={}",
    filter_errors[0],
    filter_errors[1],
    filter_errors[2],
    filter_errors[3],
    filter_errors[4],
    filter_errors[5]
  );
  check(ranges::max(cubic) <= 1 && !discard_error && sampling_error <= 1 && ranges::max(premult) <= 1);
  check(r.destroy_render_target(*target).has_value());
}

auto bicubic_samples(auto& r) -> void {
  check(resolve_sprite_sampler(sprite_filter::bicubic, false) == sampler_mode::bicubic_wrap);
  constexpr rgba8 red{255, 0, 0, 255}, green{0, 255, 0, 255}, white{255, 255, 255, 255}, clear{255, 255, 255, 0},
    black{0, 0, 0, 0};
  constexpr std::array data{
    red, red, green, green, red, red, green, green, clear, white, black, white, clear, white, black, white
  };
  auto tex = r.create_texture(4, 4, pixel_format::rgba8_unorm, std::as_bytes(std::span(data)));
  check(static_cast<bool>(tex));
  for (unsigned side: {8u, 1u}) {
    auto target = r.create_render_target(side, side);
    check(static_cast<bool>(target));
    RenderPass pass{*target};
    auto&      draw = pass.sprites.emplace_back();
    draw.texture    = *tex;
    draw.sampler    = sampler_mode::bicubic_wrap;
    draw.blend      = blend_mode::opaque;
    auto& item      = draw.instances.emplace_back();
    item.w = item.h = static_cast<float>(side);
    item.u1 = item.v1 = 0.5f;
    item.mode         = sprite_mode::texture;
    Readback pixels;
    auto     run = [&] {
      check(r.submit({{pass}}) && r.readback_rgba(*target, pixels.width, pixels.height, pixels.pixels));
    };
    for (int flip = 0; flip < 2; ++flip) {
      run();
      for (unsigned y = 0; y < side; ++y)
        for (unsigned x = 0; x < side; ++x) check(pixels.at(x, y) == red);
      std::swap(item.u0, item.u1);
    }
    if (side == 8) {
      for (auto scope: {alpha_scope::straight, alpha_scope::premultiplied}) {
        draw.scope = scope;
        item.u0    = scope == alpha_scope::straight ? 0.f : 0.5f;
        item.u1    = item.u0 + 0.5f;
        item.v0    = 0.5f;
        item.v1    = 1;
        run();
        int last = -1;
        for (unsigned x = 0; x < side; ++x) {
          auto p = pixels.at(x, 4);
          check(p[3] >= last && (!p[3] || (p[0] >= 254 && p[1] >= 254 && p[2] >= 254)));
          last = p[3];
        }
        check(pixels.at(0, 4)[3] == 0 && last == 255 && pixels.at(4, 4)[3] > 0 && pixels.at(4, 4)[3] < 255);
      }
    }
    check(static_cast<bool>(r.destroy_render_target(*target)));
  }
  check(static_cast<bool>(r.destroy_texture(*tex)));
}

auto aligned_present(auto& r, PixelComparison& diff) -> void {
  diff.label  = "1:1 centered present";
  auto source = r.create_render_target(13, 9);
  check(static_cast<bool>(source));
  RenderPass pattern{*source};
  for (unsigned i = 0; i < 117; ++i) {
    float const x = static_cast<float>(i % 13), y = static_cast<float>(i / 13);
    pattern.draws.push_back(rectangle(x, y, x + 1, y + 1, 0xff000000u | ((i * 0x615317u) & 0xffffffu)));
  }
  auto raw = render(r, diff, pattern);
  for (unsigned width: {13u, 19u}) {
    auto target = r.create_render_target(width, 9);
    check(static_cast<bool>(target));
    auto const offset = (width - 13) / 2;
    for (auto mode: {present_filter::easu, present_filter::bicubic_lanczos, present_filter::sharp_bilinear}) {
      RenderFrame frame;
      frame.presents.push_back({*source, *target, {mode}});
      check(static_cast<bool>(r.submit(frame)));
      auto out = read(r, diff, *target);
      for (unsigned y = 0; y < 9; ++y)
        for (unsigned x = 0; x < width; ++x)
          check(out.at(x, y) == (x >= offset && x < offset + 13 ? raw.at(x - offset, y) : rgba8{0, 0, 0, 255}));
    }
    check(static_cast<bool>(r.destroy_render_target(*target)));
  }
  check(static_cast<bool>(r.destroy_render_target(*source)));
}

auto indexed_clips(auto& r, PixelComparison& diff) -> void {
  diff.label  = "indexed UI scissors";
  auto target = r.create_render_target(16, 8);
  check(static_cast<bool>(target));
  std::vector<Vertex2d> vertices;
  for (auto color: {0xffff0000u, 0xff00ff00u}) {
    auto quad = rectangle(0, 0, 12, 6, color);
    for (unsigned i: {0u, 1u, 2u, 5u}) vertices.push_back(quad.vertices[i]);
  }
  constexpr std::array<std::uint16_t, 6> first{0, 1, 2, 2, 1, 3}, second{4, 5, 6, 6, 5, 7};
  RenderPass                             pass{*target};
  pass.viewport       = {2, 1, 14, 7};
  pass.logical_width  = 12;
  pass.logical_height = 6;
  auto add            = [&](Region clip, std::span<std::uint16_t const> indices, int base) {
    auto& draw       = pass.draws.emplace_back();
    draw.scratch     = vertices;
    draw.indices     = indices;
    draw.base_vertex = base;
    draw.scissor     = clip;
  };
  // Split the first rectangle so that the next index range needs two bytes of padding.
  add({-4, -3, 6, 8}, std::span(second).first(3), -4);
  add({-4, -3, 6, 8}, std::span(second).last(3), -4);
  add({15, 0, 20, 8}, second, 0);
  add({6, 1, 10, 9}, first, 4);
  add({10, 2, 30, 5}, first, 0);
  pass.sprites.emplace_back().instances.push_back({.x = 0, .y = 5, .w = 12, .h = 1, .color = 0xff0000ff});
  auto indexed    = render(r, diff, pass);
  auto reference  = pass;
  reference.draws = {
    rectangle(0, 0, 4, 6, 0xffff0000), rectangle(4, 0, 8, 6, 0xff00ff00), rectangle(8, 1, 12, 4, 0xffff0000)
  };
  check(indexed.pixels == render(r, diff, reference).pixels);
  check(
    indexed.at(2, 1) == rgba8{255, 0, 0, 255}
    && indexed.at(9, 1) == rgba8{0, 255, 0, 255}
    && indexed.at(2, 6) == rgba8{0, 0, 255, 255}
  );
  auto& invalid       = pass.draws.front();
  invalid.base_vertex = -5;
  check(!r.submit({{pass}}));
  invalid.base_vertex = 4;
  check(!r.submit({{pass}}));
  invalid.base_vertex = 0;
  invalid.indices     = std::span(first).first(5);
  check(!r.submit({{pass}}));
  invalid.indices = first;
  invalid.scratch = {};
  check(!r.submit({{pass}}));

  // Exercise a new 16-bit index page and grow the dynamic index buffer past 64 KiB.
  pass.draws.clear();
  auto const page = vertices;
  vertices.resize(65536);
  vertices.append_range(page);
  std::vector<std::uint16_t> many(36000);
  ranges::copy(first, many.end() - first.size());
  add({2, 1, 6, 7}, many, 65536);
  add({6, 1, 10, 7}, first, 65540);
  add({10, 2, 14, 5}, first, 65536);
  check(indexed.pixels == render(r, diff, pass).pixels);
  check(static_cast<bool>(r.destroy_render_target(*target)));

  auto hdr = r.create_render_target({12, 6, false, 1, pixel_format::rgba16_float});
  check(static_cast<bool>(hdr));
  pass         = RenderPass{*hdr};
  pass.ui_nits = 160;
  add({0, 0, 4, 6}, first, 0);
  add({4, 0, 8, 6}, first, 0);
  pass.draws.back().pre_encoded = true;
  add({8, 0, 12, 6}, first, 0);
  unsigned           w{}, h{};
  std::vector<float> pixels;
  check(r.submit({{pass}}) && r.readback_rgba16f(*hdr, w, h, pixels) && w == 12 && h == 6);
  for (unsigned i = 0; i < w * h; ++i) check(pixels[4 * i] == (i % w / 4 == 1 ? 1.f : 2.f));
  check(r.destroy_render_target(*hdr) && r.wait_idle() && !r.telemetry().debug_error_count);
}

auto growing_uploads(auto& r, PixelComparison& diff) -> void {
  diff.label  = "incremental sprite uploads";
  auto target = r.create_render_target(4, 4);
  check(static_cast<bool>(target));
  RenderFrame frame;
  auto&       instances = frame.passes.emplace_back(*target).sprites.emplace_back().instances;
  for (unsigned n = 1024; n <= 16384; n += 512) {
    instances.resize(n, {.x = -2, .y = -2, .w = 1, .h = 1});
    instances.back() = {.w = 4, .h = 4, .color = 0xff00ff00};
    check(static_cast<bool>(r.submit(frame)));
    instances.back().x = -8;
  }
  check(read(r, diff, *target).at(3, 3) == rgba8{0, 255, 0, 255});
  check(
    r.destroy_render_target(*target)
    && r.wait_idle()
    && !r.telemetry().debug_error_count
    && !r.telemetry().device_removed
  );
}

auto transformed_edges(auto& r, PixelComparison& diff) -> void {
  constexpr rgba8       dirty{255, 0, 255, 0}, green{0, 255, 0, 255}, red{255, 0, 0, 255}, blue{0, 0, 255, 255};
  std::array<rgba8, 64> data{};
  for (unsigned i = 0; i < data.size(); ++i)
    data[i] = i % 8 >= 2 && i % 8 < 6 && i / 8 >= 2 && i / 8 < 6 ? green : dirty;
  auto cutout = r.create_texture(8, 8, pixel_format::rgba8_unorm, std::as_bytes(std::span(data)));
  for (unsigned i = 0; i < data.size(); ++i) data[i] = i % 8 == 7 ? red : blue;
  auto edge   = r.create_texture(8, 8, pixel_format::rgba8_unorm, std::as_bytes(std::span(data)));
  auto target = r.create_render_target(64, 64);
  check(cutout && edge && target);
  auto const angle = static_cast<float>(to_radians(25));
  auto const c = std::cos(angle), s = std::sin(angle);
  RenderPass pass{*target};
  auto&      batch = pass.sprites.emplace_back();
  auto&      item  = batch.instances.emplace_back();
  for (auto mode:
       {sampler_mode::linear_clamp, sampler_mode::linear_wrap, sampler_mode::sharp_wrap, sampler_mode::bicubic_wrap}) {
    batch.sampler = mode;
    batch.texture = *cutout;
    item          = {
      .x         = 32,
      .y         = 32,
      .w         = 40,
      .h         = 40,
      .origin_x  = 20,
      .origin_y  = 20,
      .angle_rad = angle,
      .mode      = sprite_mode::texture
    };
    diff.label  = "rotated straight alpha";
    auto pixels = render(r, diff, pass);
    check(pixels.at(32, 32) == green);
    unsigned mixed{};
    for (unsigned y = 0; y < 64; ++y)
      for (unsigned x = 0; x < 64; ++x) {
        float const u = static_cast<float>(x) - 31.5f, v = static_cast<float>(y) - 31.5f;
        auto const  p = pixels.at(x, y);
        check(!p[0] && !p[2]);
        if (ranges::max(std::abs(c * u + s * v), std::abs(c * v - s * u)) > 13) check(p == rgba8{});
        mixed += p[3] > 0 && p[3] < 255;
      }
    check(mixed > 0);
    if (mode == sampler_mode::linear_clamp) continue;

    diff.label    = "opposite texture edge";
    batch.texture = *edge;
    pixels        = render(r, diff, pass);
    check(pixels.at(14, 24) == blue && pixels.at(49, 39) == red);
    // The packed transformed-quad path and triangle fallback must agree at atlas edges.
    RenderPass quad{*target};
    auto&      draw = quad.draws.emplace_back(rectangle(0, 0, 56, 56, 0xffffffff, *edge, blend_mode::alpha));
    draw.sampler    = mode;
    for (auto& v: draw.vertices) v.u *= .875f;
    diff.label = "atlas rectangle";
    pixels     = render(r, diff, quad);
    check(pixels.at(0, 28) == blue && pixels.at(55, 28) == blue);
    {
      ScratchArena arena;
      auto         borrow = [&](Draw2d source) {
        auto target_vertices = arena.allocate<Vertex2d>(source.vertices.size());
        ranges::copy(source.vertices, target_vertices.begin());
        source.vertices.clear();
        source.scratch = target_vertices;
        return source;
      };
      auto left  = borrow(draw);
      auto right = draw;
      for (auto& v: right.vertices) {
        v.x += 56;
        v.u  = .875f + v.u / 7.f;
      }
      auto other = borrow(right);
      check(!merge_triangles(arena, left, other));
      RenderPass tiles{
        *target, {},
         {left, other}
      };
      auto const adjacent = render(r, diff, tiles);
      check(adjacent.at(55, 28) == blue && adjacent.at(56, 28) == red);
      auto one = borrow(draw);
      auto two = borrow(draw);
      check(merge_triangles(arena, one, two) && vertex_bounds(one) == vertex_bounds(draw));
      check(render(r, diff, RenderPass{*target, {}, {one}}).pixels == pixels.pixels);
    }
    std::array packed{
      SpriteInstance{0, 0, 56, 0, 0, 56, 56, 56, 0, 0, .875f, 1, 0xffffffff, sprite_mode::transformed_quad}
    };
    draw.vertices  = {draw.vertices[0], draw.vertices[1], draw.vertices[2], draw.vertices[5]};
    draw.primitive = topology::triangle_strip;
    check(vertex_bounds(draw) == std::array{0.f, 0.f, .875f, 1.f});
    check(render(r, diff, quad).pixels == pixels.pixels);
    draw.primitive = topology::triangles;
    draw.vertices.clear();
    draw.instances = packed;
    check(render(r, diff, quad).pixels == pixels.pixels);

    diff.label = "repeat three tiles";
    item       = {.w = 48, .h = 16, .u1 = 3, .mode = sprite_mode::texture};
    pixels     = render(r, diff, pass);
    for (unsigned x = 0; x < 16; ++x)
      check(pixels.at(x, 8) == pixels.at(x + 16, 8) && pixels.at(x, 8) == pixels.at(x + 32, 8));
    check(pixels.at(14, 8)[0] > 128 && pixels.at(8, 8) == blue);
    draw         = rectangle(0, 0, 48, 16, 0xffffffff, *edge, blend_mode::alpha);
    draw.sampler = mode;
    for (auto& v: draw.vertices) v.u *= 3;
    check(render(r, diff, quad).pixels == pixels.pixels);
  }
  // Straddle all four half-texel limits with a fractional-coverage atlas tile.
  for (unsigned i = 0; i < data.size(); ++i)
    data[i] = i % 8 >= 2 && i % 8 < 6 && i / 8 >= 2 && i / 8 < 6 ? rgba8{0, 255, 0, 128} : red;
  auto tile = r.create_texture(8, 8, pixel_format::rgba8_unorm, std::as_bytes(std::span(data)));
  check(static_cast<bool>(tile));
  diff.label    = "partial alpha tile";
  batch.texture = *tile;
  for (auto mode: {sampler_mode::linear_wrap, sampler_mode::sharp_wrap, sampler_mode::bicubic_wrap}) {
    batch.sampler       = mode;
    unsigned const side = mode == sampler_mode::bicubic_wrap ? 4u : 32u;
    item                = {
      .w    = static_cast<float>(side),
      .h    = static_cast<float>(side),
      .u0   = 1.95f / 8,
      .v0   = 1.95f / 8,
      .u1   = 6.05f / 8,
      .v1   = 6.05f / 8,
      .mode = sprite_mode::texture
    };
    auto mixed = render(r, diff, pass);
    for (unsigned y = 0; y < side; ++y)
      for (unsigned x = 0; x < side; ++x) {
        auto const p = mixed.at(x, y);
        check(!p[0] && p[1] == 128 && !p[2]);
      }
  }
  check(static_cast<bool>(r.destroy_texture(*tile)));
  // Straight RGB additions fog hidden color without raising coverage.
  RenderPass fog{*target};
  auto&      plane        = fog.draws.emplace_back(rectangle(0, 0, 64, 64, 0xffffffff, *cutout, blend_mode::add_rgb));
  plane.projected         = true;
  plane.sampler           = sampler_mode::linear_wrap;
  plane.camera.view       = translation(0, 0, .5f);
  plane.camera.projection = mul(plane.camera.view, ortho_off_center_lh(0, 64, 64, 0, 0, 1));
  plane.fog               = {
    true, 0, .5f, {0, 1, 0, 1}
  };
  diff.label  = "transparent fog";
  auto pixels = render(r, diff, fog);
  check(pixels.at(4, 4) == rgba8{0, 255, 0, 0} && pixels.at(32, 32) == green);

  auto scene = r.create_render_target({64, 64, false, 1, pixel_format::rgba16_float});
  auto out   = r.create_render_target({128, 128, false, 1, pixel_format::rgba16_float});
  check(scene && out);
  pass.target      = *scene;
  pass.clear.color = {.00005f, 0, .00005f, 0};
  batch.texture    = *cutout;
  item             = {
    .x = 32, .y = 32, .w = 40, .h = 40, .origin_x = 20, .origin_y = 20, .angle_rad = angle, .mode = sprite_mode::texture
  };
  RenderFrame frame{{pass}};
  auto&       cfg    = frame.presents.emplace_back(*scene, *out).config;
  cfg.hdr.black_nits = 0;
  cfg.enable_cas     = true;
  cfg.aa             = present_aa::fxaa;
  for (auto filter: {present_filter::bicubic_lanczos, present_filter::easu}) {
    cfg.filter = filter;
    unsigned           w{}, h{};
    std::vector<float> fp16;
    check(r.submit(frame) && r.readback_rgba16f(*out, w, h, fp16) && w == 128 && h == 128);
    check(fp16[4 * (64 * w + 64) + 1] > 1);
    for (unsigned y = 0; y < h; ++y)
      for (unsigned x = 0; x < w; ++x) {
        float const u = (static_cast<float>(x) - 63.5f) * .5f, v = (static_cast<float>(y) - 63.5f) * .5f;
        bool const  outside = ranges::max(std::abs(c * u + s * v), std::abs(c * v - s * u)) > 17;
        for (unsigned channel = 0; channel < 3; ++channel) {
          auto const value = fp16[4 * (y * w + x) + channel];
          check(std::isfinite(value) && value >= 0 && (!outside || value == 0));
        }
      }
  }
  check(r.destroy_render_target(*out) && r.destroy_render_target(*scene));
  check(r.destroy_texture(*cutout) && r.destroy_texture(*edge) && r.destroy_render_target(*target));
}

auto hdr_headroom() -> void {
  auto gain = [](float peak, hdr_style style = hdr_style::danmaku_glow) {
    return emissive_gain(resolve_hdr({.style = style}, {.max_nits = peak, .sdr_white_nits = 200}));
  };
  check(emissive_gain(resolve_hdr({.paper_white_nits = 400, .peak_nits = 400}, {})) == 1);
  check(emissive_gain(resolve_hdr({.paper_white_nits = 500, .peak_nits = 400}, {})) == 1);
  check(gain(400, hdr_style::accurate) == 1 && gain(1000, hdr_style::cinema_soft) == 1);
  auto const low = gain(400), high = gain(1000), vivid = gain(1000, hdr_style::vivid_arcade);
  check(std::abs(low - 1.26749f) < .0001f && std::abs(high - 1.47882f) < .0001f);
  check(std::abs(vivid - 1.64516f) < .0001f && low < high && high < vivid);
  std::println("HDR gain paper=200 glow400={} glow1000={} vivid1000={}", low, high, vivid);
}

auto hdr_composite(auto& r, RenderTargetHandle offscreen, RenderTargetHandle canvas) -> void {
  auto const texture = r.render_target_texture(offscreen);
  check(texture.has_value());
  RenderFrame frame;
  auto        display = [] { return DisplayHdrInfo{.max_nits = 400, .sdr_white_nits = 200}; };
  auto&       layer   = frame.passes.emplace_back(offscreen);
  layer.set_canvas_light(canvas, pixel_format::rgba16_float, {}, display);
  check(layer.emissive_gain == 1.f);
  auto& sprite = layer.sprites.emplace_back();
  sprite.blend = blend_mode::add_rgb;
  sprite.instances.push_back({.w = 96, .h = 8});
  auto& main = frame.passes.emplace_back(canvas);
  main.set_canvas_light(canvas, pixel_format::rgba16_float, {}, display);
  main.draws = {
    rectangle(0, 0, 48, 8, 0xffffffff, *texture, blend_mode::add_rgb),
    rectangle(48, 0, 96, 8, 0xffffffff, {}, blend_mode::add_rgb)
  };
  check(r.submit(frame).has_value());
  unsigned           w{}, h{};
  std::vector<float> pixels;
  for (auto target: {offscreen, canvas}) {
    check(r.readback_rgba16f(target, w, h, pixels) && w == 96 && h == 8);
    for (std::size_t i = 0; i < pixels.size(); i += 4)
      for (unsigned c = 0; c < 3; ++c) check(std::abs(pixels[i + c] - (target == offscreen ? 1.f : 1.26749f)) < .001f);
    check(pixels[0] == pixels[4 * 48]);
    std::println("HDR canvas={} via RT={} direct={}", target == canvas, pixels[0], pixels[4 * 48]);
  }
}

auto hdr_layers(auto& r) -> void {
  auto source = r.create_render_target({96, 8, false, 1, pixel_format::rgba16_float});
  auto dest   = r.create_render_target({96, 8, false, 1, pixel_format::rgba16_float});
  check(source && dest);
  RenderFrame frame;
  hdr_composite(r, *source, *dest);
  auto&      pass    = frame.passes.emplace_back(*source);
  auto&      cfg     = frame.presents.emplace_back(*source, *dest).config;
  auto const display = r.telemetry().display_hdr;
  auto const monitor = display.max_nits > 0;
  if (!monitor) cfg.hdr = resolve_hdr({}, {.max_nits = 410, .sdr_white_nits = 240});
  auto               resolved = resolve_hdr(cfg.hdr, display);
  float              paper = resolved.paper_white_nits, cap = ranges::max(paper, resolved.peak_nits);
  std::vector<float> pixels;
  unsigned           w{}, h{};
  auto               run = [&] {
    pass.emissive_gain = emissive_gain(resolve_hdr(cfg.hdr, display));
    check(r.submit(frame) && r.readback_rgba16f(*dest, w, h, pixels));
    check(ranges::all_of(pixels, [](float v) { return std::isfinite(v) && v >= 0; }));
    check(ranges::max(pixels) * 80 <= cap + .05f);
  };
  auto nit   = [&](unsigned i, unsigned channel = 0) { return pixels[4 * (4 * 96 + i * 16 + 8) + channel] * 80; };
  pass.draws = {
    rectangle(0, 0, 16, 8, 0xff050505),
    rectangle(16, 0, 32, 8, 0xffffffff, {}, blend_mode::alpha),
    rectangle(32, 0, 48, 8, 0xffcccccc, {}, blend_mode::add_rgb),
    rectangle(48, 0, 64, 8, 0xffcc0000, {}, blend_mode::add_rgb),
    rectangle(64, 0, 80, 8, 0xff00cc00, {}, blend_mode::add_rgb)
  };
  auto& sprite = pass.sprites.emplace_back();
  sprite.blend = blend_mode::add_argb;
  sprite.instances.push_back({.x = 80, .y = 0, .w = 16, .h = 8, .color = 0xff0000cc});
  for (auto style: {hdr_style::danmaku_glow, hdr_style::vivid_arcade}) {
    cfg.hdr.style  = style;
    float previous = 0;
    for (float boost: {0.f, 1.f, 2.f}) {
      cfg.hdr.boost = boost;
      run();
      if (style == hdr_style::danmaku_glow) {
        check(
          std::abs(nit(0) - resolved.black_nits - paper * std::pow(5.f / 255, 2.2f) * (cap - resolved.black_nits) / cap)
          < .003f
        );
        check(std::abs(nit(1) - paper) < .3f);
      }
      // A low-headroom display may keep a partially lit core below paper white.
      check(nit(2) >= previous);
      if (pass.emissive_gain > 1.f && cap > paper * 1.01f) check(nit(2) > previous);
      previous = nit(2);
      for (unsigned i = 0; i < 3; ++i) check(std::abs(nit(3 + i, i) - nit(2)) < .4f);
      std::println(
        "HDR monitor={} style={} boost={} dark={} alpha={} add={} RGB={}/{}/{} cap={}",
        monitor,
        static_cast<int>(style),
        boost,
        nit(0),
        nit(1),
        nit(2),
        nit(3),
        nit(4, 1),
        nit(5, 2),
        cap
      );
    }
  }
  cfg.hdr.style = hdr_style::danmaku_glow;
  pass.draws[2] = rectangle(32, 0, 48, 8, 0xffffffff, {}, blend_mode::add_rgb);
  pass.draws.push_back(rectangle(0, 0, 16, 8, 0xff666666));
  pass.draws.push_back(rectangle(8, 0, 9, 8, 0xff808080));
  run();
  float edge = nit(0), light = nit(2);
  if (cap > paper * 1.01f) check(light > paper);
  cfg.aa         = present_aa::fxaa;
  cfg.enable_cas = true;
  run();
  check(nit(0) > edge && nit(2) == light);
  std::println("HDR edge {} -> {} nit, additive {} nit", edge, nit(0), light);
  check(r.destroy_render_target(*dest) && r.destroy_render_target(*source));
}

auto hdr_effects(auto& r) -> void {
  using enum blend_mode;
  auto rt = r.create_render_target({64, 8, true, 1, pixel_format::rgba16_float});
  check(static_cast<bool>(rt));
  RenderPass p{*rt};
  p.emissive_gain = 2;
  unsigned           w{}, h{};
  std::vector<float> data;
  auto               read = [&] {
    check(r.submit({{p}}) && r.readback_rgba16f(*rt, w, h, data));
    check(ranges::all_of(data, [](float x) { return x >= 0 && std::isfinite(x); }));
  };
  auto at = [&](unsigned i) { return data[4 * (4 * w + 8 * i + 4)]; };
  for (auto blend: {add_rgb, add_argb}) {
    p.draws = {
      rectangle(0, 0, 8, 8, 0xff555555, {}, blend),
      rectangle(8, 0, 16, 8, 0xffeeeeee, {}, blend),
      rectangle(16, 0, 24, 8, 0xffffffff, {}, blend),
      rectangle(16, 0, 24, 8, 0xff808080, {}, inv_destrgb),
      rectangle(24, 0, 32, 8, 0xff404040),
      rectangle(24, 0, 32, 8, 0xff808080, {}, inv_destrgb),
      rectangle(32, 0, 40, 8, 0xffffffff, {}, subtract),
      rectangle(32, 0, 40, 8, 0xff404040, {}, blend),
      rectangle(40, 0, 48, 8, 0xffffffff, {}, subtract_rgb),
      rectangle(40, 0, 48, 8, 0xff404040, {}, blend),
      rectangle(48, 0, 56, 8, 0xffffffff, {}, blend),
      rectangle(48, 0, 56, 8, 0xff111111, {}, source_minus_dest),
      rectangle(56, 0, 64, 8, 0x26ffffff, {}, blend)
    };
    auto before = r.telemetry().pipelines_created;
    read();
    if (blend == add_rgb)
      std::println(
        "FP16 VFX smoke={} core={} inverse={} subtract+add={} pipelines={}",
        at(0),
        at(1),
        at(2),
        at(4),
        r.telemetry().pipelines_created - before
      );
    check(std::abs(at(0) - 1.f / 3) < .001f && std::abs(at(1) - 2 * 238.f / 255) < .002f);
    check(std::abs(at(7) - (blend == add_argb ? 38.f / 255 : 2.f)) < .001f);
    check(std::abs(at(2) - 2 * 127.f / 255) < .002f && std::abs(at(3) - .501f) < .002f);
    check(std::abs(at(4) - 64.f / 255) < .001f && at(4) == at(5) && at(6) == 0);
  }
  // MAX must switch back to triangles even when a subtraction run ends in lines or points.
  for (auto primitive: {topology::lines, topology::points}) {
    p.draws = {
      rectangle(0, 0, 64, 8, 0xffffffff, {}, subtract),
      rectangle(0, 0, 8, 8, 0xffffffff, {}, subtract),
      rectangle(0, 0, 64, 8, 0xff404040, {}, add_rgb)
    };
    p.draws[1].primitive = primitive;
    read();
    check(std::abs(at(4) - 64.f / 255) < .001f);
  }
  check(static_cast<bool>(r.destroy_render_target(*rt)));
}

auto hdr_samples(auto& r) -> void {
  hdr_layers(r);
  using enum pixel_format;
  auto source = r.create_render_target({96, 8, false, 1, rgba16_float});
  auto dest   = r.create_render_target({96, 8, false, 1, rgba16_float});
  auto packed = r.create_render_target({96, 8, false, 1, rgb10a2_unorm});
  check(source && dest && packed);
  RenderPass pass{*source};
  for (unsigned i = 1; i <= 4; ++i) {
    auto color = 0xff000000u | (i * 255 / 4) * 0x10101u;
    pass.draws.push_back(rectangle(static_cast<float>(i * 16), 0, static_cast<float>(i * 16 + 16), 8, color));
  }
  for (unsigned i = 0; i < 3; ++i) pass.draws.push_back(rectangle(80, 0, 96, 8, 0xffcccccc, {}, blend_mode::add_rgb));
  check(static_cast<bool>(r.submit({{pass}})));
  unsigned           w{}, h{};
  std::vector<float> pixels;
  auto               read_float = [&](RenderTargetHandle target) {
    check(r.readback_rgba16f(target, w, h, pixels) && w == 96 && h == 8 && pixels.size() == 96 * 8 * 4);
    check(ranges::all_of(pixels, [](float v) { return std::isfinite(v) && v >= 0; }));
  };
  auto level = [&](unsigned i) { return pixels[4 * (4 * 96 + i * 16 + 8)]; };
  read_float(*source);
  float additive = level(5);
  check(additive > 2.39f && additive <= 2.41f);
  RenderFrame frame;
  auto&       present = frame.presents.emplace_back(*source, *dest);
  auto&       cfg     = present.config;
  cfg.hdr.style       = hdr_style::accurate;
  cfg.output_override = hdr_output::scrgb;
  auto run            = [&] {
    check(static_cast<bool>(r.submit(frame)));
    read_float(*dest);
  };
  run();
  check(std::abs(level(4) - 2.5f) < 0.003f && level(5) > level(4) && level(5) <= 12.5f);
  cfg.hdr.black_nits = 1.25f;
  run();
  check(std::abs(level(0) * 80 - 1.25f) < .002f && level(5) <= 12.5f);
  cfg.hdr.black_nits = 0;
  run();
  float paper    = level(4);
  float peak     = level(5);
  cfg.aa         = present_aa::fxaa;
  cfg.enable_cas = true;
  for (auto style: {hdr_style::accurate, hdr_style::danmaku_glow, hdr_style::vivid_arcade, hdr_style::cinema_soft}) {
    cfg.hdr.style = style;
    run();
    check(level(0) == 0 && ranges::max(pixels) <= 12.5f);
    for (unsigned i = 1; i < 6; ++i) check(level(i) > level(i - 1));
  }
  cfg                 = {};
  cfg.hdr.style       = hdr_style::accurate;
  cfg.output_override = hdr_output::hdr10_pq;
  auto pq             = [](double nits) {
    double p = std::pow(nits / 10000, 2610.0 / 16384);
    return std::pow((3424.0 / 4096 + 2413.0 / 128 * p) / (1 + 2392.0 / 128 * p), 2523.0 / 32);
  };
  pass.draws = {rectangle(0, 0, 96, 8, 0xffff0000)};
  check(static_cast<bool>(r.submit({{pass}})));
  run();
  std::array ref{pq(200 * 0.627404), pq(200 * 0.069097), pq(200 * 0.016391)};
  for (unsigned c = 0; c < 3; ++c) check(std::abs(pixels[c] - ref[c]) < 0.001);
  float red           = pixels[0];
  present.destination = *packed;
  std::vector<std::uint8_t> bytes;
  check(r.submit(frame) && r.readback_rgba(*packed, w, h, bytes));
  for (unsigned c = 0; c < 3; ++c) check(std::abs(bytes[c] / 255.0 - ref[c]) < 0.003);
  std::println(
    "Bicubic atlas, flip, minification and alpha passed. FP16 additive={} paper={} peak={} PQ red={}",
    additive,
    paper,
    peak,
    red
  );
  check(r.destroy_render_target(*packed) && r.destroy_render_target(*dest) && r.destroy_render_target(*source));
}

auto sprite_sampling(auto& r, PixelComparison& log) -> void {
  log.label = "sprite sampling";
  constexpr rgba8      dark{16, 32, 48, 255}, light{240, 224, 208, 255};
  constexpr std::array checker{dark, light, light, dark};
  auto                 texture = r.create_texture(2, 2, pixel_format::rgba8_unorm, std::as_bytes(std::span(checker)));
  check(texture.has_value());
  // v0.1.1 used linear sprites with sharp_bilinear presentation at native scale.
  for (unsigned scale: {2u, 3u}) {
    auto side   = 2 * scale;
    auto target = r.create_render_target(side, side);
    check(target.has_value());
    RenderPass pass{*target};
    auto&      draw = pass.draws.emplace_back(
      rectangle(0, 0, static_cast<float>(side), static_cast<float>(side), 0xffffffff, *texture)
    );
    auto contrast = [&](sampler_mode mode) {
      draw.sampler = mode;
      auto pixels  = render(r, log, pass);
      return static_cast<int>(pixels.at(scale, 0)[0]) - static_cast<int>(pixels.at(scale - 1, 0)[0]);
    };
    auto defaults = engine::presentation::default_options();
    auto baseline = contrast(sampler_mode::linear_wrap);
    auto current  = contrast(resolve_sprite_sampler(engine::presentation::make_sprite_filter(defaults), true));
    std::println("{}x edge contrast linear={} default={}", scale, baseline, current);
    check(current >= baseline && baseline > 0);
    check(r.destroy_render_target(*target).has_value());
  }
  for (unsigned side: {16u, 2u, 1u}) {
    auto target = r.create_render_target(side, side);
    check(target.has_value());
    RenderPass pass{*target};
    auto&      draw = pass.draws.emplace_back(
      rectangle(0, 0, static_cast<float>(side), static_cast<float>(side), 0xffffffff, *texture)
    );
    // A quarter-pixel shift places one sample inside the transition, away from a nearest tie.
    if (side == 16)
      for (auto& v: draw.vertices) v.u += 0.25f / static_cast<float>(side);
    auto sample = [&](sampler_mode mode) {
      draw.sampler = mode;
      return render(r, log, pass);
    };
    draw.sampler = static_cast<sampler_mode>(7);
    check(!r.submit({{pass}}));
    auto const sharp = sample(sampler_mode::sharp_wrap), smooth = sample(sampler_mode::linear_wrap);
    if (side == 16) {
      auto const point = sample(sampler_mode::point_wrap);
      check(sharp.at(4, 4) == dark && sharp.at(12, 4) == light && sharp.at(6, 4) == dark);
      check(smooth.at(6, 4)[0] > dark[0] && point.at(7, 4) == dark);
      check(std::abs(static_cast<int>(sharp.at(7, 4)[0]) - 72) <= 1);
    } else {
      check(sharp.pixels == smooth.pixels);
      if (side == 2) check(sharp.at(0, 0) == dark && sharp.at(1, 0) == light);
      else check(sharp.at(0, 0) == rgba8{128, 128, 128, 255});
    }
    check(r.destroy_render_target(*target).has_value());
  }
  check(r.destroy_texture(*texture).has_value());
}

auto presentation(auto& r, PixelComparison& comparison_log) -> void {
  comparison_log.label = "presentation";
  auto source = r.create_render_target(8, 8), out = r.create_render_target(80, 52);
  check(source && out);
  RenderPass pattern{*source};
  pattern.draws.resize(64);
  for (unsigned y = 0; y < 8; ++y)
    for (unsigned x = 0; x < 8; ++x) {
      auto const color            = x == y ? 0xffc07090u : (x + y) % 2 ? 0xff505050u : 0xffa0a0a0u;
      pattern.draws.at(y * 8 + x) = rectangle(
        static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + 1), static_cast<float>(y + 1), color
      );
    }
  check(r.submit({{pattern}}).has_value());
  auto raw     = read(r, comparison_log, *source);
  auto display = [&](PresentConfig config, bool opaque = true) {
    RenderFrame frame;
    frame.presents.push_back({*source, *out, config});
    check(r.submit(frame).has_value());
    auto image = read(r, comparison_log, *out);
    for (unsigned y = 0; y < 52; ++y)
      for (unsigned x = 0; x < 80; ++x) {
        auto const p = image.at(x, y);
        if (config.filter == present_filter::integer_nearest) {
          if (x >= 16 && x < 64 && y >= 2 && y < 50) check(p == raw.at((x - 16) / 6, (y - 2) / 6));
          else check(p == rgba8{0, 0, 0, 255});
        } else if (x < 14 || x >= 66) check(p == rgba8{0, 0, 0, 255});
        else check((!opaque || p[3] == 255) && (p[0] || p[1] || p[2]));
      }
    return image;
  };
  auto const delta = [](Readback const& a, Readback const& b) {
    unsigned count{};
    for (unsigned y = 0; y < 52; ++y)
      for (unsigned x = 0; x < 80; ++x)
        if (a.at(x, y) != b.at(x, y)) ++count;
    return count;
  };
  RenderFrame invalid_filter;
  invalid_filter.presents.push_back({*source, *out, {static_cast<present_filter>(5)}});
  check(!r.submit(invalid_filter));
  comparison_log.label = "integer nearest";
  display({present_filter::integer_nearest});
  comparison_log.label = "compat bilinear";
  auto base            = display({present_filter::compat_bilinear});
  comparison_log.label = "sharp bilinear";
  auto sharp           = display({present_filter::sharp_bilinear});
  comparison_log.label = "bicubic lanczos";
  auto cubic           = display({present_filter::bicubic_lanczos});
  comparison_log.label = "CAS";
  auto cas             = display({.enable_cas = true});
  comparison_log.label = "FXAA";
  auto fxaa            = display({.aa = present_aa::fxaa});
  for (auto bad: {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    RenderFrame invalid;
    invalid.presents.push_back({*source, *out, {.fxaa_strength = bad}});
    check(!r.submit(invalid));
  }
  for (int i = 0; i <= 100; ++i) check(engine::presentation::parse_percent(std::to_string(i)) == i);
  for (auto bad: {"", "101", "1.0", "-1", "+1", " 1", "1 ", "42x", "９", "9999999999999"})
    check(!engine::presentation::parse_percent(bad));
  auto options = engine::presentation::default_options();
  check(options.at("cas") == "1" && options.at("cas_sharpness") == "35" && options.at("fxaa_strength") == "100");
  options["cas"]           = "0";
  options["cas_sharpness"] = "37";
  options["fxaa_strength"] = "50";
  options["fxaa"]          = "1";
  auto const mixed         = engine::presentation::make_present_config(options);
  check(mixed.fxaa_strength == 0.5f && mixed.cas_sharpness == 0.37f);
  comparison_log.label = "FXAA zero";
  check(!delta(sharp, display({.aa = present_aa::fxaa, .fxaa_strength = 0.f})));
  comparison_log.label = "FXAA";
  check(!delta(fxaa, display({.aa = present_aa::fxaa, .fxaa_strength = 1.f})));
  auto const half = display(mixed);
  check(delta(sharp, half) && delta(fxaa, half));
  for (unsigned y = 0; y < 52; ++y)
    for (unsigned x = 0; x < 80; ++x)
      for (unsigned channel = 0; channel < 3; ++channel)
        check(std::abs(2 * half.at(x, y)[channel] - sharp.at(x, y)[channel] - fxaa.at(x, y)[channel]) <= 2);
  auto const ds = delta(base, sharp), dc = delta(base, cubic), dca = delta(sharp, cas), df = delta(sharp, fxaa);
  std::print(
    "present nearest=6x centered black_bars=exact sharp={:d} cubic={:d} CAS={:d} FXAA={:d} changed_pixels\n",
    ds,
    dc,
    dca,
    df
  );
  check(ds > 100 && dc > 100 && dca > 100 && df > 100);

  comparison_log.label = "EASU";
  for (unsigned y = 0; y < 8; ++y)
    for (unsigned x = 0; x < 8; ++x)
      for (auto& v: pattern.draws[y * 8 + x].vertices) v.color = 2 * x > y + 3 ? 0xc0e8d028u : 0x401828c0u;
  auto const diagonal = render(r, comparison_log, pattern);
  auto const linear   = display({present_filter::compat_bilinear}, false);
  auto const edge     = display({present_filter::easu}, false);
  auto const changed  = delta(linear, edge);
  check(changed > 100);
  for (int y = 0; y < 52; ++y)
    for (int x = 0; x < 52; ++x) {
      check(edge.at(x + 14, y)[3] == linear.at(x + 14, y)[3]);
      auto const base_index = [](int n) {
        return static_cast<int>(std::floor((static_cast<float>(n) + 0.5f) * 8 / 52 - 0.5f));
      };
      auto const texel = [&](int dx, int dy) {
        return diagonal.at(ranges::clamp(base_index(x) + dx, 0, 7), ranges::clamp(base_index(y) + dy, 0, 7));
      };
      for (int c = 0; c < 3; ++c) {
        auto const [lo, hi] = ranges::minmax({texel(0, 0)[c], texel(1, 0)[c], texel(0, 1)[c], texel(1, 1)[c]});
        int const value     = edge.at(x + 14, y)[c];
        check(lo <= value && value <= hi);
      }
    }
  std::print("sharp_wrap checker 8x/1x/0.5x passed, EASU diagonal changed={:d} local bounds exact\n", changed);
  check(r.destroy_render_target(*source) && r.destroy_render_target(*out));
}

auto legacy_paths(auto& r, PixelComparison& comparison_log) -> void {
  comparison_log.label = "legacy_paths";
  check(r.resize(640, 480).has_value() && !r.resize(0, 1));
  auto rt = r.create_render_target({16, 16, true});
  check(rt.has_value());
  RenderPass pass{*rt};
  auto       quad = rectangle(0, 0, 16, 16, 0xffff0000);
  quad.depth_test = quad.depth_write = true;
  for (auto& v: quad.vertices) v.z = 0.2f;
  pass.draws = {quad};
  check(r.submit({{pass}}).has_value());
  // A depth-only rectangle must not clear existing color or depth outside its bounds.
  pass.clear.enabled = false;
  pass.clear_rect    = {4, 4, 12, 12};
  for (auto& v: pass.draws.front().vertices) {
    v.z     = 0.8f;
    v.color = 0xff00ff00;
  }
  auto image = render(r, comparison_log, pass);
  for (unsigned y = 0; y < 16; ++y)
    for (unsigned x = 0; x < 16; ++x)
      check(image.at(x, y) == (x >= 4 && x < 12 && y >= 4 && y < 12 ? rgba8{0, 255, 0, 255} : rgba8{255, 0, 0, 255}));
  pass.clear = {
    {0, 0, 1, 1}
  };
  pass.clear_depth.enabled = false;
  pass.draws.clear();
  image = render(r, comparison_log, pass);
  check(image.at(0, 0)[0] == 255 && image.at(6, 6)[2] == 255);
  pass.clear_rect    = {};
  pass.viewport      = {4, 4, 12, 12};
  pass.logical_width = pass.logical_height = 8;
  pass.clear                               = {
    {0, 0, 0, 0}
  };
  quad                 = rectangle(0, 0, 8, 8, 0x80ff0000, {}, blend_mode::alpha);
  quad.profile         = engine::graphics::blend_profile::ph3_legacy;
  comparison_log.label = "back cull";
  quad.cull            = cull_mode::back;
  pass.draws           = {quad};
  image                = render(r, comparison_log, pass);
  check(image.at(3, 4) == rgba8{} && image.at(4, 4) == rgba8{128, 0, 0, 64} && image.at(12, 11) == rgba8{});
  comparison_log.label    = "wireframe";
  pass.draws[0].wireframe = true;
  image                   = render(r, comparison_log, pass);
  check(image.at(6, 6) == rgba8{});
  unsigned covered{};
  for (unsigned y = 4; y < 12; ++y)
    for (unsigned x = 4; x < 12; ++x) covered += image.at(x, y)[0] != 0;
  check(covered > 0 && covered < 64);
  comparison_log.label    = "front cull + line + point";
  pass.draws[0].wireframe = false;
  pass.draws[0].cull      = cull_mode::front;
  Draw2d line;
  line.primitive = topology::lines;
  line.vertices  = {
    {0.5f, 1.5f, 0, 0, 0, 0xffff0000},
    {7.5f, 1.5f, 0, 0, 0, 0xffff0000}
  };
  pass.draws.push_back(line);
  line.primitive = topology::points;
  line.vertices  = {
    {3.5f, 4.5f, 0, 0, 0, 0xff00ff00}
  };
  pass.draws.push_back(line);
  image = render(r, comparison_log, pass);
  check(image.at(7, 8)[1] == 255 && image.at(7, 5)[0] == 255 && image.at(6, 6) == rgba8{});
  comparison_log.label = "sprite depth clamp";
  pass.draws.clear();
  auto& sprites     = pass.sprites.emplace_back();
  sprites.instances = {
    {.z = -12, .w = 4, .h = 8},
    {.x = 4, .z = 12, .w = 4, .h = 8}
  };
  image = render(r, comparison_log, pass);
  for (unsigned x = 4; x < 12; ++x) check(image.at(x, 6) == rgba8{255, 255, 255, 255});
  check(r.destroy_render_target(*rt) && !r.submit({{pass}}));
  std::println("partial depth+color clear, legacy alpha, viewport, cull, lines, points passed");
}

auto regression_checks(auto& r, PixelComparison& comparison_log) -> void {
  // 1. Root CBV tail alignment (>= 256 B margin past tile=65536).
  comparison_log.label = "cbv tail alignment";
  auto cbv_program     = shader::compile(R"fx(
    float4 tint = float4(0.25, 0.5, 0.75, 1.0);
    float4 shade():COLOR0 { return tint; }
    technique main { pass p0 { PixelShader = compile ps_3_0 shade(); } }
  )fx");
  check(cbv_program.has_value());
  auto cbv_shader = r.create_shader(*cbv_program);
  auto rt         = r.create_render_target({16, 16, true});
  check(cbv_shader && rt);
  {
    RenderPass cbv_pass{*rt};
    Draw2d     filler;
    filler.vertices.assign(2742, Vertex2d{0, 0, 0, 0, 0, 0xffff0000});
    Draw2d tri;
    tri.vertices = {
      { 0,  0, 0, 0, 0, 0xffffffff},
      {32,  0, 0, 1, 0, 0xffffffff},
      { 0, 32, 0, 0, 1, 0xffffffff}
    };
    tri.shader.shader        = *cbv_shader;
    tri.shader.cbuffer_bytes = cbv_program->techniques.front().passes.front().defaults;
    cbv_pass.draws           = {std::move(filler), std::move(tri)};
    auto out                 = render(r, comparison_log, cbv_pass);
    auto p                   = out.at(4, 4);
    check(
      std::abs(static_cast<int>(p[0]) - 64) <= 1
      && std::abs(static_cast<int>(p[1]) - 128) <= 1
      && std::abs(static_cast<int>(p[2]) - 191) <= 1
    );
  }

  // 2. Draw2d premultiplied_alpha bit 0 preserved alongside alpha_threshold.
  comparison_log.label = "draw2d premultiplied alpha";
  {
    RenderPass pma{*rt, {{0, 0, 0, 1}}};
    auto       pass_quad      = rectangle(0, 0, 8, 16, 0x80ff8040u, {}, blend_mode::premultiplied_alpha);
    pass_quad.alpha_threshold = 0.2f;
    pass_quad.comparison      = alpha_compare::greater;
    auto drop_quad            = rectangle(8, 0, 16, 16, 0x20ff8040u, {}, blend_mode::premultiplied_alpha);
    drop_quad.alpha_threshold = 0.2f;
    drop_quad.comparison      = alpha_compare::greater;
    pma.draws                 = {std::move(pass_quad), std::move(drop_quad)};
    auto out                  = render(r, comparison_log, pma);
    auto p                    = out.at(4, 8);
    check(
      std::abs(static_cast<int>(p[0]) - 128) <= 1
      && std::abs(static_cast<int>(p[1]) - 64) <= 1
      && std::abs(static_cast<int>(p[2]) - 32) <= 1
      && p[3] == 255
    );
    check(out.at(12, 8) == rgba8{0, 0, 0, 255});
  }

  // 3. snapshot_feedback for pass.sprites and pass.meshes + validate_frame checks.
  comparison_log.label = "sprites+meshes feedback";
  auto scratch_rt      = r.create_render_target(16, 16);
  check(scratch_rt.has_value());
  auto rt_tex      = r.render_target_texture(*rt);
  auto scratch_tex = r.render_target_texture(*scratch_rt);
  check(rt_tex && scratch_tex);
  {
    RenderPass    sp_pass{*rt, {Color::from_rgba8({20, 40, 60, 255})}};
    DrawSprites2d s0;
    s0.instances = {
      {.w = 8, .h = 16, .color = 0xffff0000}
    };
    DrawSprites2d s1;
    s1.texture   = *rt_tex;
    s1.instances = {
      {.x = 8, .w = 8, .h = 16, .mode = sprite_mode::texture}
    };
    sp_pass.sprites = {std::move(s0), std::move(s1)};
    check(!r.submit({{sp_pass}}));
    RenderFrame sp_frame{{std::move(sp_pass)}};
    auto const  copies = snapshot_feedback(sp_frame, [&](auto target_handle) {
      return r.render_target_texture(target_handle).value();
    }, [&](auto) { return *scratch_rt; });
    check(
      copies == 1
      && sp_frame.passes.size() == 3
      && sp_frame.passes[2].sprites.size() == 1
      && sp_frame.passes[2].sprites.front().texture == *scratch_tex
      && !sp_frame.passes[2].clear.enabled
    );
    check(r.submit(sp_frame).has_value());
    auto out = read(r, comparison_log, *rt);
    check(out.at(10, 8) == rgba8{255, 0, 0, 255} && out.at(14, 8) == rgba8{20, 40, 60, 255});
  }
  {
    std::array<Vertex3d, 3> const verts{
      {{-1, 1, 0.5f, 0, 0, -1, 0, 0, 0xffffffff},
       {3, 1, 0.5f, 0, 0, -1, 2, 0, 0xffffffff},
       {-1, -3, 0.5f, 0, 0, -1, 0, 2, 0xffffffff}}
    };
    constexpr std::array<std::uint32_t, 3> idx{0, 1, 2};
    auto                                   mesh = r.create_mesh(verts, idx);
    check(mesh.has_value());
    RenderPass mesh_pass{*rt, {Color::from_rgba8({0, 255, 0, 255})}};
    mesh_pass.meshes.push_back(
      {.mesh        = *mesh,
       .texture     = *rt_tex,
       .sampler     = sampler_mode::point_clamp,
       .depth_test  = false,
       .depth_write = false}
    );
    mesh_pass.draws.push_back(rectangle(8, 8, 16, 16, 0xff0000ff));
    RenderFrame mesh_frame{{std::move(mesh_pass)}};
    auto const  copies = snapshot_feedback(mesh_frame, [&](auto target_handle) {
      return r.render_target_texture(target_handle).value();
    }, [&](auto) { return *scratch_rt; });
    check(
      copies == 1
      && mesh_frame.passes.size() == 3
      && mesh_frame.passes[2].meshes.size() == 1
      && mesh_frame.passes[2].meshes.front().texture == *scratch_tex
      && mesh_frame.passes[2].draws.size() == 1
    );
    check(r.submit(mesh_frame).has_value());
    auto out = read(r, comparison_log, *rt);
    check(out.at(4, 4) == rgba8{0, 255, 0, 255} && out.at(12, 12) == rgba8{0, 0, 255, 255});
    check(r.destroy_mesh(*mesh).has_value());
  }
  {
    Draw2d                        bad_mode;
    std::array<SpriteInstance, 1> bad_inst{{{.w = 4, .h = 4, .mode = static_cast<sprite_mode>(9)}}};
    bad_mode.instances = bad_inst;
    auto s             = r.submit({{{*rt, {}, {bad_mode}}}});
    check(!s && s.error() == error::invalid_argument);

    auto bad_fog = rectangle(0, 0, 4, 4, 0xffffffff);
    bad_fog.fog  = {true, std::numeric_limits<float>::quiet_NaN(), 5.f, {}};
    s            = r.submit({{{*rt, {}, {bad_fog}}}});
    check(!s && s.error() == error::invalid_argument);
    bad_fog.fog = {true, 0.f, std::numeric_limits<float>::infinity(), {}};
    s           = r.submit({{{*rt, {}, {bad_fog}}}});
    check(!s && s.error() == error::invalid_argument);

    auto bad_blend = rectangle(0, 0, 4, 4, 0xffffffff, {}, static_cast<blend_mode>(99));
    s              = r.submit({{{*rt, {}, {bad_blend}}}});
    check(!s && s.error() == error::invalid_argument);
  }

  // 4. clear_rect and viewport clamping to [0, width] x [0, height].
  comparison_log.label = "clear_rect+viewport clamp";
  {
    check(r.submit({{{*rt, {{0, 0, 0, 1}}}}}).has_value());
    RenderPass partial_clear{*rt, {Color::from_rgba8({255, 0, 0, 255})}};
    partial_clear.clear_rect = {-4, -4, 8, 8};
    check(r.submit({{partial_clear}}).has_value());
    partial_clear.clear.color = Color::from_rgba8({0, 0, 255, 255});
    partial_clear.clear_rect  = {20, 20, 30, 30};
    check(r.submit({{partial_clear}}).has_value());

    RenderPass clamped_vp{*rt};
    clamped_vp.clear.enabled  = false;
    clamped_vp.viewport       = {-4, -4, 12, 12};
    clamped_vp.logical_width  = 16;
    clamped_vp.logical_height = 16;
    clamped_vp.draws          = {rectangle(0, 0, 16, 16, 0xff00ff00)};
    check(r.submit({{clamped_vp}}).has_value());
    clamped_vp.viewport = {20, 20, 30, 30};
    clamped_vp.draws    = {rectangle(0, 0, 16, 16, 0xff0000ff)};
    auto out            = render(r, comparison_log, clamped_vp);
    check(out.at(4, 4) == rgba8{0, 255, 0, 255} && out.at(14, 14) == rgba8{0, 0, 0, 255});
  }

  check(r.destroy_render_target(*scratch_rt) && r.destroy_render_target(*rt) && r.destroy_shader(*cbv_shader));
  check(r.wait_for_frame().has_value());
  while (r.drain_retired_step()) {}
  check(r.telemetry().debug_error_count == 0);
  std::println("CBV tail>=256B, Draw2d PMA bit0, sprite/mesh feedback, clear_rect/viewport clamp passed");
}

auto d3d11_query_failure_destruction() -> void {
  D3d11Backend d3d11;
  check(d3d11.initialize({.prefer_warp = true, .enable_debug_layer = true, .prewarm = false}).has_value());
  std::array<std::byte, 16> const px{};
  auto                            tex = d3d11.create_texture(2, 2, pixel_format::rgba8_unorm, px);
  auto                            rt  = d3d11.create_render_target(4, 4);
  std::array<Vertex3d, 3> const   verts{
    {{0, 0, 0, 0, 0, -1, 0, 0, 0xffffffff},
     {1, 0, 0, 0, 0, -1, 1, 0, 0xffffffff},
     {0, 1, 0, 0, 0, -1, 0, 1, 0xffffffff}}
  };
  constexpr std::array<std::uint32_t, 3> idx{0, 1, 2};
  auto                                   mesh    = d3d11.create_mesh(verts, idx);
  auto                                   program = shader::compile(R"fx(
    float4 tint = float4(1, 0, 0, 1);
    float4 shade():COLOR0 { return tint; }
    technique main { pass p0 { PixelShader = compile ps_3_0 shade(); } }
  )fx");
  check(tex && rt && mesh && program);
  auto fx = d3d11.create_shader(*program);
  check(fx.has_value());
  simulate_d3d11_query_failure_for_test(d3d11);
  check(
    d3d11.destroy_texture(*tex).has_value()
    && d3d11.destroy_render_target(*rt).has_value()
    && d3d11.destroy_mesh(*mesh).has_value()
    && d3d11.destroy_shader(*fx).has_value()
  );
  auto const stats = d3d11.telemetry();
  check(stats.pending_retirements == 0 && stats.retired_resources == 4);
  check(
    d3d11.destroy_texture(*tex).error() == error::invalid_handle
    && d3d11.destroy_render_target(*rt).error() == error::invalid_handle
    && d3d11.destroy_mesh(*mesh).error() == error::invalid_handle
    && d3d11.destroy_shader(*fx).error() == error::invalid_handle
  );
  std::println("D3D11 destroy_* under query failure released immediately passed");
}

template<render_backend Backend>
auto script_target() -> void {
  auto renderer = std::make_unique<Renderer<Backend>>();
  check(renderer->initialize({.prefer_warp = true, .enable_debug_layer = true, .prewarm = false}).has_value());
  auto& gpu = *renderer;
  if constexpr (std::same_as<Backend, D3d11Backend>) {
    // A vertical edge between two midtones exercises the CAS contrast limiter.
    auto edge   = gpu.create_render_target(48, 24);
    auto output = gpu.create_render_target(48, 24);
    check(edge && output);
    RenderPass edge_pass{*edge};
    edge_pass.draws.push_back(rectangle(0, 0, 24, 24, 0xff505050));
    edge_pass.draws.push_back(rectangle(24, 0, 48, 24, 0xffb0b0b0));
    check(static_cast<bool>(gpu.submit({{edge_pass}})));
    for (float factor: {1.f, 2.f, 3.f}) {
      PresentConfig config;
      config.filter       = present_filter::sharp_bilinear;
      config.enable_cas   = true;
      config.canvas_scale = factor;
      RenderFrame frame;
      frame.presents.push_back({*edge, *output, config});
      Readback pixels;
      check(gpu.submit(frame) && gpu.readback_rgba(*output, pixels.width, pixels.height, pixels.pixels));
      auto channel = [&](unsigned x) { return static_cast<int>(pixels.at(x, 12)[0]); };
      std::println(
        "CAS scale={} edge={},{},{},{},{},{},{},{}",
        factor,
        channel(20),
        channel(21),
        channel(22),
        channel(23),
        channel(24),
        channel(25),
        channel(26),
        channel(27)
      );
      check(channel(23) < channel(20) && channel(24) > channel(27));
      check(channel(22) == channel(20) && channel(25) == channel(27));
    }
    check(gpu.destroy_render_target(*edge) && gpu.destroy_render_target(*output));
    std::array<rgba8, 15 * 15> texels{};
    for (unsigned y = 3; y < 12; ++y)
      for (unsigned x = 3; x < 12; ++x) texels[y * 15 + x] = {255, 255, 255, 255};
    auto texture = gpu.create_texture(15, 15, pixel_format::rgba8_unorm, std::as_bytes(std::span(texels)));
    check(static_cast<bool>(texture));
    auto centroid = [](Readback const& image) {
      double sum{}, xsum{}, ysum{};
      for (unsigned y = 0; y < image.height; ++y)
        for (unsigned x = 0; x < image.width; ++x) {
          auto const weight = static_cast<double>(image.at(x, y)[3]);
          sum              += weight;
          xsum             += weight * (static_cast<double>(x) + 0.5);
          ysum             += weight * (static_cast<double>(y) + 0.5);
        }
      check(sum > 0);
      return std::array{xsum / sum, ysum / sum};
    };
    {
      // Counter-rotating sprites aligned by pixel symmetry for 0..63, 1..64, and non-(%8==7) 0..30 rects.
      engine::preload::GpuImage meta;
      meta.pixels.width = meta.pixels.height = 256;
      meta.pixels.rgba.assign(256uz * 256 * 4, 0);
      auto paint = [&](double cx, double cy, double rad, int x0, int y0, int x1, int y1) {
        for (int y = y0; y < y1; ++y)
          for (int x = x0; x < x1; ++x)
            if (std::hypot(x - cx, y - cy) < rad) {
              auto const k        = (static_cast<std::size_t>(y) * 256 + x) * 4uz;
              meta.pixels.rgba[k] = meta.pixels.rgba[k + 1] = meta.pixels.rgba[k + 2] = meta.pixels.rgba[k + 3] = 255;
            }
      };
      paint(31.5, 159.5, 8., 0, 128, 64, 192);
      paint(31.5, 31.5, 8., 0, 0, 64, 64);
      // Real closed-grid 0..30 sprite over pixels 128..158 has pixel center (143.0, 15.0) = edge (143.5, 15.5).
      paint(143.0, 15.0, 6., 128, 0, 159, 31);
      auto marker = gpu.create_texture(256, 256, pixel_format::rgba8_unorm, std::as_bytes(std::span(meta.pixels.rgba)));
      check(static_cast<bool>(marker));
      for (auto const rect: std::array{
             engine::session::Rect{  0, 128,  63, 191},
             engine::session::Rect{  1,   1,  64,  64},
             engine::session::Rect{128,   0, 158,  30}
      }) {
        engine::session::Primitive2DBuffer sprite;
        sprite.set_vertex_count(4);
        sprite.set_source_rect(rect, {256, 256});
        sprite.set_dest_center({256, 256}, &meta);
        for (unsigned factor: {2u, 3u}) {
          auto rt = gpu.create_render_target(96 * factor, 96 * factor);
          check(static_cast<bool>(rt));
          double peak{};
          for (int i = 0; i < 16; ++i) {
            engine::session::Transform3D pose;
            pose.position_ = {45.f + static_cast<float>(i) * .2f, 48.f, 0};
            for (float sign: {-1.f, 1.f}) {
              pose.angle_.z       = sign * static_cast<float>(i) * 22.5f;
              auto       vertices = sprite.expand(pose, nullptr, true);
              RenderPass layer{*rt};
              layer.logical_width = layer.logical_height = 96;
              auto& draw                                 = layer.draws.emplace_back();
              draw.texture                               = *marker;
              draw.sampler                               = sampler_mode::linear_clamp;
              for (unsigned j: {0u, 1u, 2u, 2u, 1u, 3u}) {
                auto const& v = vertices[j];
                draw.vertices.push_back(
                  {pixel_edge(v.position.x), pixel_edge(v.position.y), 0, v.texcoord.x, v.texcoord.y, 0xffffffff}
                );
              }
              Readback pixels;
              check(gpu.submit({{layer}}) && gpu.readback_rgba(*rt, pixels.width, pixels.height, pixels.pixels));
              auto const actual = centroid(pixels);
              auto const dx{actual[0] / factor - pose.position_.x};
              auto const dy{actual[1] / factor - pose.position_.y};
              peak = ranges::max(peak, std::hypot(dx, dy));
            }
          }
          std::println(
            "WARP symmetry pivot {}x rect=({},{},{},{}) peak centroid error={:.6f}",
            factor,
            rect.left,
            rect.top,
            rect.right,
            rect.bottom,
            peak
          );
          check(peak < .05 && gpu.destroy_render_target(*rt));
        }
      }
      check(static_cast<bool>(gpu.destroy_texture(*marker)));
    }
    for (float scale: {2.f, 2.25f}) {
      unsigned const width  = scale == 2.f ? 1280u : 1440u;
      unsigned const height = scale == 2.f ? 960u : 1080u;
      auto           target = gpu.create_render_target(width, height);
      check(static_cast<bool>(target));
      for (auto sampler: {sampler_mode::bicubic_wrap, sampler_mode::sharp_wrap}) {
        std::array<std::array<double, 2>, 10> centers{};
        for (std::size_t frame = 0; frame < centers.size(); ++frame) {
          RenderPass pass{*target};
          auto&      draw = pass.sprites.emplace_back();
          draw.texture    = *texture;
          draw.sampler    = sampler;
          draw.blend      = blend_mode::alpha;
          auto& item      = draw.instances.emplace_back();
          item.x          = (100.3f + static_cast<float>(frame) * 0.2f) * scale;
          item.y          = 100.7f * scale;
          item.w = item.h = 15.f * scale;
          item.u1 = item.v1 = 1.f;
          item.mode         = sprite_mode::texture;
          Readback image;
          check(gpu.submit({{pass}}) && gpu.readback_rgba(*target, image.width, image.height, image.pixels));
          centers[frame] = centroid(image);
        }
        auto const expected_step = 0.2 * static_cast<double>(scale);
        for (std::size_t frame = 1; frame < centers.size(); ++frame) {
          auto const step = centers[frame][0] - centers[frame - 1][0];
          check(step > 0 && std::abs(step - expected_step) < 0.2);
        }
        std::println(
          "WARP subpixel scale={} sampler={} centroid_step={:.4f}", scale, static_cast<int>(sampler), expected_step
        );
        double max_rotation_offset{};
        for (float sprite_scale: {.5f, 2.f})
          for (float degrees: {0.f, 45.f, 90.f, 135.f, 180.f, 225.f, 270.f, 315.f}) {
            auto const angle  = degrees * (std::numbers::pi_v<float> / 180.f);
            auto const cosine = std::cos(angle), sine = std::sin(angle);
            auto const center_x = 100.3f * scale, center_y = 100.7f * scale;
            auto       draw = rectangle(-7.5f, -7.5f, 7.5f, 7.5f, 0xffffffff, *texture);
            draw.sampler    = sampler;
            for (auto& vertex: draw.vertices) {
              auto const x = vertex.x, y = vertex.y;
              vertex.x = center_x + (x * cosine - y * sine) * sprite_scale * scale;
              vertex.y = center_y + (x * sine + y * cosine) * sprite_scale * scale;
            }
            RenderPass pass{*target};
            pass.draws.push_back(std::move(draw));
            Readback image;
            check(gpu.submit({{pass}}) && gpu.readback_rgba(*target, image.width, image.height, image.pixels));
            auto const actual = centroid(image);
            auto const offset =
              std::hypot(actual[0] - static_cast<double>(center_x), actual[1] - static_cast<double>(center_y));
            check(offset < 0.25);
            max_rotation_offset = ranges::max(max_rotation_offset, offset);
          }
        std::println(
          "WARP rotation scale={} sampler={} max_center_offset={:.4f}px",
          scale,
          static_cast<int>(sampler),
          max_rotation_offset
        );
      }
      check(static_cast<bool>(gpu.destroy_render_target(*target)));
    }
    check(static_cast<bool>(gpu.destroy_texture(*texture)));
  }
  engine::presentation::Output owner;
  owner.install(std::move(renderer));
  engine::runtime::GraphicsHost session{{}};
  session.bind(owner);
  session.width = session.height  = 8;
  session.present.filter          = present_filter::sharp_bilinear;
  session.present.output_override = hdr_output::scrgb;
  session.width                   = 640;
  session.height                  = 480;
  session.resize(1280, 960);
  check(session.subpixel_rendering() && session.scale == 2.f && !session.snap_centers());
  if constexpr (std::same_as<Backend, D3d11Backend>) {
    engine::session::Camera2D flat;
    flat.reset({640, 480}, Vec2{320.25f, 240.75f});
    auto target = gpu.create_render_target(32, 32);
    check(static_cast<bool>(target));
    for (bool enabled: {false, true}) {
      session.present.subpixel = enabled;
      auto const y             = 8.f + session.scale * flat.origin(session.subpixel_rendering()).y;
      RenderPass pass{*target};
      pass.draws.push_back(rectangle(8, y, 24, 24, 0xffffffff));
      Readback pixels;
      check(gpu.submit({{pass}}) && gpu.readback_rgba(*target, pixels.width, pixels.height, pixels.pixels));
      check((pixels.at(12, 7)[0] > 0) == enabled && pixels.at(12, 10)[0] == 255);
    }
    check(static_cast<bool>(gpu.destroy_render_target(*target)));
  }
  session.present.subpixel = false;
  check(!session.subpixel_rendering() && session.scale == 2.f && session.snap_centers());
  session.resize(640, 480);
  check(!session.subpixel_rendering() && !session.snap_centers());
  for (auto filter: {present_filter::compat_bilinear, present_filter::integer_nearest}) {
    session.present.filter = filter;
    session.resize(1280, 960, true);
    check(!session.subpixel_rendering() && !session.snap_centers());
  }
  session.present.filter = present_filter::sharp_bilinear;
  session.resize(1280, 960, true);
  check(session.snap_centers());
  std::shared_ptr<engine::session::GpuImage> image = std::make_unique<engine::session::GpuImage>();
  image->target                                    = true;
  image->pixels.width = image->pixels.height = 8;
  auto tex                                   = session.resolve(image);
  check(session.push_target(image));
  check(!session.subpixel_rendering() && !session.snap_centers());
  session.present.subpixel = true;
  check(!session.subpixel_rendering());
  check(session.pop_target());
  check(session.subpixel_rendering());
  {
    engine::runtime::TextureCatalog catalog;
    auto const                      entry  = catalog.target("screen", {640, 480}).entry;
    auto const                      exact  = catalog.target("explicit", {8, 8}, true).entry->asset();
    auto const                      screen = entry->asset();
    check(screen->auto_scale && !exact->auto_scale);
    check(entry->get_width() == 1024 && entry->get_height() == 512);
    check(session.resolve(exact).generation && exact->rt_width == 8 && exact->rt_height == 8);
    check(session.push_target(screen) && session.subpixel_rendering());
    check(screen->target_scale == 2 && screen->rt_width == 2048 && screen->rt_height == 1024);
    auto const original = screen->rt;
    auto const saved    = session.viewport;
    session.viewport    = {0, 0, 640, 480};
    auto& pass          = session.pass();
    check(pass.viewport == Region{0, 0, 1280, 960} && pass.logical_width == 640 && pass.logical_height == 480);
    check(session.area({10, 12, 13, 14}) == Region{20, 24, 26, 28});
    pass.draws.push_back(rectangle(10, 12, 10.5f, 14, 0xffff0000));
    pass.draws.push_back(rectangle(10.5f, 12, 13, 14, 0xff00ff00));
    session.flush();
    Readback physical;
    check(gpu.readback_rgba(original, physical.width, physical.height, physical.pixels).has_value());
    check(physical.width == 2048 && physical.height == 1024);
    check(physical.at(20, 24)[0] == 255 && physical.at(21, 24)[1] == 255);
    engine::image::Image crop;
    check(session.readback(original, crop, Region{10, 12, 13, 14}));
    check(crop.width == 3 && crop.height == 2 && crop.rgba.size() == 24);
    check(crop.rgba[0] == 128 && crop.rgba[1] == 128 && crop.rgba[5] == 255 && crop.rgba[21] == 255);
    check(session.readback(original, crop, {}) && crop.width == 1024 && crop.height == 512);
    check(!session.readback(original, crop, Region{1024, 0, 1025, 1}));
    auto& feedback = session.pass();
    feedback.draws.push_back(rectangle(0, 0, 640, 480, 0xffffffff, screen->handle));
    feedback.draws.push_back(rectangle(20, 20, 28, 28, 0xff1020f0));
    session.flush();
    engine::image::Image before_crop;
    check(session.readback(original, before_crop, Region{22, 22, 26, 26}));
    check(
      before_crop.width == 4
      && before_crop.height == 4
      && before_crop.rgba[3] == 255
      && (before_crop.rgba[0] || before_crop.rgba[2])
    );
    check(!session.failed && session.pop_target());
    session.resize(1920, 1440);
    // Persistent auto_scale target must survive resize with its rendered content intact.
    check(screen->rt.generation && screen->handle.generation && screen->rt != original);
    check(screen->target_scale == 3 && screen->rt_width == 3072 && screen->rt_height == 1536);
    check(session.readback(screen->rt, crop, Region{22, 22, 26, 26}));
    check(crop.width == before_crop.width && crop.height == before_crop.height && crop.rgba == before_crop.rgba);
    check(session.push_target(screen) && screen->rt != original && screen->target_scale == 3);
    session.resize(1440, 1080, true);
    check(session.current == screen->rt && screen->target_scale == 2.25f);
    check(session.area({0, 0, 640, 480}) == Region{0, 0, 1440, 1080});
    session.pass().draws.push_back(rectangle(0, 0, 640, 480, 0xff00ff00));
    session.flush();
    check(session.readback(screen->rt, crop, Region{639, 479, 640, 480}));
    check(crop.width == 1 && crop.height == 1 && crop.rgba[1] == 255);
    check(session.pop_target());
    session.viewport       = saved;
    session.present.filter = present_filter::integer_nearest;
    session.resize(1280, 960, true);
    check(session.push_target(screen) && !session.subpixel_rendering() && screen->target_scale == 1);
    check(session.pop_target() && entry->get_width() == 1024 && entry->get_height() == 512);
    auto const capped      = catalog.target("wide", {1500, 64}).entry->asset();
    session.present.filter = present_filter::sharp_bilinear;
    session.resize(1920, 1440, true);
    check(session.push_target(capped) && capped->target_scale == 2 && capped->rt_width == 4096);
    check(session.area({0, 0, 1500, 64}) == Region{0, 0, 3000, 128} && session.pop_target());
  }
  session.resize(1440, 1080, true);
  check(session.subpixel_rendering() && session.scale == 2.25f);
  session.width                   = 8;
  session.height                  = 8;
  // One physical pixel per stroke at 2x. The last green quad must still cover the glyph.
  session.present.output_override = hdr_output::sdr;
  session.present.filter          = present_filter::integer_nearest;
  session.present.subpixel        = false;
  session.sprite_filter           = sprite_filter::point;
  session.dpi                     = 1.5f;
  std::array<rgba8, 8> bars{};
  for (unsigned i = 0; i < bars.size(); ++i) bars[i] = i % 2 ? rgba8{0, 0, 0, 255} : rgba8{255, 255, 255, 255};
  auto strokes = gpu.create_texture(8, 1, pixel_format::rgba8_unorm, std::as_bytes(std::span(bars)));
  check(static_cast<bool>(strokes));
  auto display = [&] {
    session.frame.presents.push_back({session.canvas, session.output, session.present});
    session.flush();
    Readback result;
    check(!session.failed && gpu.readback_rgba(session.output, result.width, result.height, result.pixels));
    return result;
  };
  for (bool separate: {false, true}) {
    session.present.separate_text = separate;
    session.resize(16, 16, true);
    check(session.scale == 1.f && session.raster_scale() == (separate ? 2.f : 1.f));
    auto& layer  = session.frame.passes.emplace_back();
    layer.target = session.canvas;
    layer.draws.push_back(rectangle(0, 0, 8, 8, 0xff000000));
    auto& glyph   = layer.draws.emplace_back(rectangle(0, 0, 4, 4, 0xffffffff, *strokes, blend_mode::alpha));
    glyph.glyph   = true;
    glyph.sampler = separate ? sampler_mode::linear_clamp : sampler_mode::point_clamp;
    layer.draws.push_back(rectangle(3, 0, 4, 4, 0xff00ff00));
    auto pixels = display();
    for (unsigned i = 0; i < 6; ++i) {
      if (separate) check(pixels.at(i, 3)[0] == (i % 2 == 0 ? 255 : 0));
      else check(pixels.at(i, 3)[0] == pixels.at(i ^ 1u, 3)[0]);
    }
    check(pixels.at(6, 3)[0] == 0 && pixels.at(6, 3)[1] == 255);
  }
  session.present.separate_text = false;
  for (unsigned side: {16u, 18u}) {
    session.present.filter = side == 16 ? present_filter::integer_nearest : present_filter::sharp_bilinear;
    session.resize(side, side, true);
    auto& layer         = session.frame.passes.emplace_back();
    layer.target        = session.canvas;
    layer.logical_width = layer.logical_height = 8;
    auto& stripe                               = layer.draws.emplace_back(rectangle(0, 0, 8, 8, 0xffffffff, *strokes));
    stripe.sampler                             = resolve_sprite_sampler(session.sprite_filter, true);
    auto pixels                                = display();
    for (unsigned i = 0; i < side; ++i) {
      auto const expected = ((2 * i + 1) * 4 / side) % 2 ? 0 : 255;
      if (pixels.at(i, 7)[0] != expected)
        std::println(
          std::cerr,
          "{} size={} x={} expected={} actual={}",
          Backend::backend_name,
          side,
          i,
          expected,
          pixels.at(i, 7)[0]
        );
      check(pixels.at(i, 7)[0] == expected);
    }
  }
  std::println("{} separate text order, 2x nearest and 2.25x point edges passed", Backend::backend_name);
  check(static_cast<bool>(gpu.destroy_texture(*strokes)));
  session.dpi                     = 1.f;
  session.present.output_override = hdr_output::scrgb;
  session.present.separate_text   = true;
  session.present.subpixel        = true;
  session.present.filter          = present_filter::easu;
  session.resize(16, 16, true);
  check(!session.subpixel_rendering());
  check(tex.generation && image->rt_format == pixel_format::rgba8_unorm);
  auto& mask  = session.frame.passes.emplace_back();
  mask.target = image->rt;
  for (int i = 0; i < 4; ++i) mask.draws.push_back(rectangle(0, 0, 8, 8, 0xffffffff, {}, blend_mode::add_argb));
  session.flush();
  engine::image::Image raw;
  check(!session.failed && session.readback(image->rt, raw, {}) && raw.rgba.size() == 256);
  check(ranges::all_of(raw.rgba, [](auto channel) { return channel == 255; }));
  for (auto mode: {hdr_output::sdr, hdr_output::scrgb}) {
    session.present.output_override = mode;
    session.resize(24, 24, true);
    check(!session.failed && session.resolve(image) == tex);
  }
  auto& composite  = session.frame.passes.emplace_back();
  composite.target = session.canvas;
  composite.draws.push_back(rectangle(0, 0, 8, 8, 0xffffffff, tex, blend_mode::alpha));
  session.flush();
  unsigned           w{}, h{};
  std::vector<float> pixels;
  check(gpu.readback_rgba16f(session.canvas, w, h, pixels) && w == 8 && h == 8);
  check(ranges::all_of(pixels, [](float v) { return v == 1.f; }));
  check(gpu.wait_idle() && !gpu.telemetry().debug_error_count);
  std::println("{} UNORM 4x overlap -> FP16 1.0, logical canvas 8x8", Backend::backend_name);
}

template<render_backend backend_type>
auto warp(PixelComparison& comparison_log, bool integrated) -> void {
  script_target<backend_type>();
  comparison_log.label = "targets";
  std::print("backend={}\n", backend_type::backend_name.data());
  Renderer<backend_type> r;
  auto const             init = r.initialize(
    {.prefer_warp        = !integrated,
     .enable_debug_layer = true,
     .gpu                = integrated ? gpu_preference::integrated : gpu_preference::automatic,
     .hdr                = hdr_mode::automatic,
     .prewarm            = !std::same_as<backend_type, D3d11Backend>}
  );
  auto info = r.telemetry();
  std::print(
    "adapter={} is_warp={:d} debug_layer={:d} hr=0x{:08x}\n",
    info.adapter_name.c_str(),
    info.is_warp,
    info.debug_layer_active,
    static_cast<unsigned>(info.last_hresult)
  );
  check(
    init
    && (integrated ? !info.is_warp : info.is_warp || std::same_as<backend_type, VulkanBackend>)
    && !info.adapter_name.empty()
  );
  check(!r.initialize({}) && !r.create_render_target(0, 1));
  auto a = r.create_render_target(16, 16), b = r.create_render_target(16, 16);
  check(a && b);
  auto verify = [&](RenderTargetHandle target, auto expected) {
    unsigned    w{}, h{};
    byte_buffer out;
    check(r.readback_rgba(target, w, h, out) && w == 16 && h == 16 && out.size() == 1024);
    comparison_log.record(out);
    for (unsigned y = 0; y < h; ++y)
      for (unsigned x = 0; x < w; ++x) {
        auto const  p = expected(x, y);
        auto const* v = out.data() + 4 * (y * w + x);
        if (!ranges::equal(p, std::span(v, p.size()))) {
          std::print(
            std::cerr,
            "({:d},{:d}) got {:d} {:d} {:d} {:d} expected {:d} {:d} {:d} {:d}\n",
            x,
            y,
            v[0],
            v[1],
            v[2],
            v[3],
            p[0],
            p[1],
            p[2],
            p[3]
          );
          std::terminate();
        }
      }
  };
  constexpr rgba8 clear{17, 56, 123, 204}, red{255, 0, 0, 255}, blue{0, 0, 255, 255};
  RenderPass      pass{*a, {Color::from_rgba8(clear)}, {}};
  check(r.submit({{pass}}) && r.present());
  verify(*a, [&](unsigned, unsigned) { return clear; });
  pass.clear_rect  = {2, 1, 5, 3};
  pass.clear.color = Color::from_rgba8(red);
  check(r.submit({{pass}}).has_value());
  verify(*a, [&](unsigned x, unsigned y) { return x >= 2 && x < 5 && y >= 1 && y < 3 ? red : clear; });
  pass.clear_rect     = {};
  pass.clear.color    = Color::from_rgba8(clear);
  pass.logical_width  = 8;
  pass.logical_height = 8;
  pass.viewport       = {0, 0, 8, 8};
  pass.draws          = {rectangle(pixel_edge(-0.5f), 0, pixel_edge(7.5f), 8, 0xffff0000)};
  check(r.submit({{pass}}).has_value());
  verify(*a, [&](unsigned x, unsigned y) { return x < 8 && y < 8 ? red : clear; });
  pass = {*a, {Color::from_rgba8(clear)}, {}};
  check(r.submit({{pass}}).has_value());
  auto const inside  = [](unsigned x, unsigned y) { return x >= 2 && x < 11 && y >= 3 && y < 14; };
  pass.clear.enabled = false;
  pass.draws         = {rectangle(2, 3, 11, 14, 0xffff0000)};
  check(r.submit({{pass}}) && r.present());
  verify(*a, [&](unsigned x, unsigned y) { return inside(x, y) ? red : clear; });
  std::array<rgba8, 16> board{};
  for (unsigned i = 0; i < 16; ++i) board[i] = ((i / 4 + i) % 2) ? red : blue;
  auto texture = r.create_texture(4, 4, pixel_format::rgba8_unorm, std::as_bytes(std::span(board)));
  check(texture.has_value());
  pass.draws = {rectangle(0, 0, 16, 16, 0xffffffff, *texture)};
  check(r.submit({{pass}}) && r.present());
  verify(*a, [&](unsigned x, unsigned y) { return board[(y / 4) * 4 + x / 4]; });
  for (auto& v: pass.draws.front().vertices) {
    v.u -= 1;
    v.v += 2;
  }
  pass.draws.front().sampler = sampler_mode::point_wrap;
  check(r.submit({{pass}}).has_value());
  verify(*a, [&](unsigned x, unsigned y) { return board[(y / 4) * 4 + x / 4]; });
  auto view = r.render_target_texture(*a);
  check(view && !r.destroy_texture(*view));
  // Copy the entire color plane. Reject bad copies and unchanged RTV/SRV conflicts.
  comparison_log.label = "copy_source";
  auto const scratch   = r.render_target_texture(*b);
  auto const wrong     = r.create_render_target(16, 8);
  check(scratch && wrong);
  RenderPass copy{.target = *b, .copy_source = *a};
  copy.clear.enabled = false;
  check(!r.submit({{copy}}));
  copy.clear_depth.enabled = false;
  copy.clear.enabled       = true;
  check(!r.submit({{copy}}));
  copy.clear.enabled = false;
  check(r.submit({{copy}}).has_value());
  verify(*b, [&](unsigned x, unsigned y) { return board[(y / 4) * 4 + x / 4]; });
  copy.target = *wrong;
  check(!r.submit({{copy}}));
  copy.target = *a;
  check(!r.submit({{copy}}));
  copy.target = *b;
  copy.draws  = pass.draws;
  check(!r.submit({{copy}}));
  check(r.destroy_render_target(*wrong).has_value());
  copy.draws.clear();
  copy.copy_source = *wrong;
  check(!r.submit({{copy}}));

  // Mirror twice in the same pass, first with the default texture and then through FX slot 7.
  auto program = shader::compile(R"fx(
    texture image;
    sampler2D source:register(s7)=sampler_state{Texture=<image>;MinFilter=Point;MagFilter=Point;};
    float4 shade(float2 uv:TEXCOORD0):COLOR0 {return tex2D(source,uv);}
    technique main {pass p0 {PixelShader=compile ps_3_0 shade();}}
  )fx");
  check(program.has_value());
  auto const before_effect = r.telemetry().pipelines_created;
  auto const effect        = r.create_shader(*program);
  check(effect.has_value());
  auto const after_effect = r.telemetry().pipelines_created;
  if constexpr (!std::same_as<backend_type, D3d11Backend>) check(after_effect > before_effect);
  comparison_log.label = "FX feedback";
  auto mirror          = rectangle(0, 0, 16, 16, 0xffffffff, *view);
  for (auto& vertex: mirror.vertices) vertex.u = 1 - vertex.u;
  auto fx                 = mirror;
  fx.texture              = *texture;
  fx.shader.shader        = *effect;
  fx.shader.cbuffer_bytes = program->techniques.front().passes.front().defaults;
  fx.shader.textures[0] = fx.shader.textures[7] = *view;
  fx.shader.textures[3]                         = *texture;
  RenderPass feedback{
    *a, {Color::from_rgba8(blue)},
     {rectangle(0, 0, 8, 16, 0xffff0000), mirror, fx}
  };
  check(!r.submit({{feedback}}));
  auto split = [&](RenderFrame& frame) {
    return snapshot_feedback(frame, [&](auto rt) { return r.render_target_texture(rt).value(); }, [&](auto rt) {
      check(rt == *a);
      return *b;
    });
  };
  RenderFrame sequence{{feedback}};
  check(split(sequence) == 2 && sequence.passes.size() == 5);
  auto const& resumed = sequence.passes.back();
  auto const& slots   = resumed.draws.front().shader.textures;
  check(!resumed.clear.enabled && !resumed.clear_depth.enabled);
  check(slots[0] == *scratch && slots[7] == *scratch && slots[3] == *texture);
  check(resumed.draws.front().texture == *texture && split(sequence) == 0);
  check(r.submit(sequence).has_value());
  if constexpr (std::same_as<backend_type, D3d11Backend>) check(r.telemetry().pipelines_created > after_effect);
  else check(r.telemetry().pipelines_created == after_effect);
  verify(*b, [&](unsigned x, unsigned) { return x < 8 ? blue : red; });
  verify(*a, [&](unsigned x, unsigned) { return x < 8 ? red : blue; });
  feedback.draws = {fx};
  check(!r.submit({{feedback}}));
  sequence = {{feedback}};
  check(split(sequence) == 1 && sequence.passes.size() == 3 && r.submit(sequence));
  verify(*a, [&](unsigned, unsigned) { return blue; });
  check(r.destroy_shader(*effect) && r.telemetry().debug_error_count == 0);
  std::println("RT copy, ordered default and FX feedback snapshots exact");

  pass.clear = {};
  pass.draws = {rectangle(2, 3, 11, 14, 0xffff0000)};
  RenderPass composite{*b, {Color::from_rgba8(blue)}, {rectangle(0, 0, 16, 16, 0x80ffffff, *view, blend_mode::alpha)}};
  check(
    r.submit({
      {pass, composite}
  })
    && r.present()
  );
  verify(*b, [&](unsigned x, unsigned y) { return inside(x, y) ? rgba8{128, 0, 127, 255} : blue; });
  for (auto mode: {blend_mode::add_rgb, blend_mode::add_argb}) {
    composite.draws = {rectangle(0, 0, 16, 16, 0x80ff0000, {}, mode)};
    check(r.submit({{composite}}).has_value());
    verify(*b, [&](unsigned, unsigned) {
      return mode == blend_mode::add_rgb ? rgba8{255, 0, 255, 255} : rgba8{128, 0, 255, 255};
    });
  }
  std::println("pixels=6x256 clear rectangle checkerboard rt_alpha add_rgb add_argb exact");
  check(r.destroy_texture(*texture) && r.destroy_render_target(*a) && r.destroy_render_target(*b));
  check(!r.destroy_texture(*texture) && !r.render_target_texture(*a) && !r.submit({{pass}}));
  check(r.wait_for_frame() && r.telemetry().pending_retirements == 5);
  check(r.drain_retired_step() && r.telemetry().pending_retirements == 4);
  while (r.drain_retired_step()) {}
  check(r.telemetry().retired_resources == 5);
  for (int i = 0; i < 6; ++i) {
    auto t    = r.create_texture(4, 4, pixel_format::rgba8_unorm, std::as_bytes(std::span(board)));
    auto dest = r.create_render_target(16, 16);
    check(t && dest && *t != *texture && !r.destroy_texture(*texture));
    RenderPass sample{*dest, {}, {rectangle(0, 0, 16, 16, 0xffffffff, *t)}};
    check(r.submit({{sample}}) && r.destroy_texture(*t) && r.destroy_render_target(*dest));
  }
  check(r.wait_for_frame().has_value());
  while (r.drain_retired_step()) {}
  legacy_paths(r, comparison_log);
  blending(r, comparison_log);
  instancing(r, comparison_log);
  geometry(r, comparison_log);
  equal_depth(r, comparison_log);
  batched_draws(r, comparison_log);
  lettering(r, comparison_log);
  sprite_sampling(r, comparison_log);
  presentation(r, comparison_log);
  check(r.wait_for_frame().has_value());
  while (r.drain_retired_step()) {}
  info = r.telemetry();
  std::print(
    "frames={:d} retired_resources={:d} pending_retirements={:d} debug_error_count={:d} removed={:d} hr=0x{:08x}\n",
    info.frames_presented,
    info.retired_resources,
    info.pending_retirements,
    info.debug_error_count,
    info.device_removed,
    static_cast<unsigned>(info.last_hresult)
  );
  check(
    info.pending_retirements == 0
    && info.retired_resources
         == 39  // Includes the fog-span mesh, checker, three sampling targets and two contrast targets.
    && !info.device_removed
    && info.debug_error_count == 0
    && info.frames_presented == 4
    && info.present_p99_ns > 0
  );
  if constexpr (!std::same_as<backend_type, D3d11Backend>) {
    auto target = r.create_render_target({16, 16, true, 1, pixel_format::rgba16_float});
    check(static_cast<bool>(target));
    RenderPass warm{*target};
    for (auto blend:
         {blend_mode::opaque,
          blend_mode::alpha,
          blend_mode::add_rgb,
          blend_mode::add_argb,
          blend_mode::multiply,
          blend_mode::subtract,
          blend_mode::shadow,
          blend_mode::premultiplied_alpha,
          blend_mode::lighten}) {
      auto& d      = warm.draws.emplace_back(rectangle(0, 0, 16, 16, 0xffffffff, {}, blend));
      d.profile    = engine::graphics::blend_profile::ph3_legacy;
      d.depth_test = true;
      auto& sprite = warm.sprites.emplace_back();
      sprite.blend = blend;
      sprite.instances.push_back({.w = 16, .h = 16});
    }
    auto before = r.telemetry().pipelines_created;
    check(before >= 256 && r.submit({{warm}}) && r.telemetry().pipelines_created == before);
    std::println("PSO prewarmed={} first FP16 frame created=0", before);
    check(static_cast<bool>(r.destroy_render_target(*target)));
  }
  bicubic_samples(r);
  hdr_samples(r);
  hdr_effects(r);
  check(r.wait_for_frame().has_value());
  while (r.drain_retired_step()) {}
  auto const extra = r.telemetry();
  check(
    extra.retired_resources == info.retired_resources + (std::same_as<backend_type, D3d11Backend> ? 11u : 12u)
    && extra.pending_retirements == 0
  );
  check(!extra.device_removed && extra.debug_error_count == 0);
  optimized_samples(r);
  check(r.wait_idle().has_value());
  while (r.drain_retired_step()) {}
  // One target, four straight source textures, and one premultiplied copy.
  check(r.telemetry().retired_resources == extra.retired_resources + 6 && !r.pending_retirements());
  aligned_present(r, comparison_log);
  indexed_clips(r, comparison_log);
  growing_uploads(r, comparison_log);
  transformed_edges(r, comparison_log);
  regression_checks(r, comparison_log);

  auto const packet = TextureUpload{4, 4, pixel_format::rgba8_unorm, std::as_bytes(std::span(board))};
  auto       bad    = packet;
  bad.width         = 0;
  check(!r.create_textures(std::array{packet, bad}));
  auto const before          = r.telemetry().copy_batches;
  auto const uploaded_before = r.telemetry().texture_uploads;
  auto       uploaded        = r.create_textures(std::array{packet, packet, packet});
  check(uploaded && uploaded->size() == 3);
  check(r.telemetry().texture_uploads == uploaded_before + 3);
  if constexpr (std::same_as<backend_type, D3d12Backend>) check(r.telemetry().copy_batches == before + 1);
  auto dest = r.create_render_target(16, 16);
  check(dest.has_value());
  for (auto t: *uploaded) {
    RenderPass sample{*dest, {}, {rectangle(0, 0, 16, 16, 0xffffffff, t)}};
    check(r.submit({{sample}}).has_value());
    verify(*dest, [&](unsigned x, unsigned y) { return board[(y / 4) * 4 + x / 4]; });
    check(r.destroy_texture(t).has_value());
  }
  check(r.destroy_render_target(*dest) && r.wait_idle());
  while (r.drain_retired_step()) {}
  check(!r.pending_retirements() && !r.telemetry().debug_error_count);
  if constexpr (std::same_as<backend_type, D3d12Backend>) {
    // Each texture needs more than half a 16 MiB page.
    std::vector<std::byte> pixels(1536 * 1536 * 4);
    TextureUpload const    big{1536, 1536, pixel_format::rgba8_unorm, pixels};
    auto                   batch = r.create_textures(std::array{big, big, big});
    check(batch && batch->size() == 3);
    for (auto t: *batch) check(static_cast<bool>(r.destroy_texture(t)));
    check(static_cast<bool>(r.wait_idle()));
    auto const start = r.telemetry().retired_resources;
    for (int i = 0; i < 3; ++i) check(r.drain_retired_step());
    check(r.telemetry().retired_resources == start + 3 && r.pending_retirements() >= 2);
    while (auto left = r.pending_retirements()) {
      check(r.drain_retired_step() && r.pending_retirements() == left - 1);
      check(r.telemetry().retired_resources == start + 3);
    }
    auto stats = r.telemetry();
    check(stats.spare_textures == 1 && stats.spare_targets == 1);
    // A fresh arena guarantees first-fit page order, independent of earlier MSAA holes.
    Renderer<D3d12Backend> fresh;
    check(static_cast<bool>(fresh.initialize({.prefer_warp = true, .enable_debug_layer = true, .prewarm = false})));
    check(fresh.telemetry().pipelines_created == 0);
    auto rt = fresh.create_render_target({64, 64, false});
    check(rt && fresh.destroy_render_target(*rt) && fresh.wait_idle() && fresh.drain_retired_step());
    auto pair = fresh.create_textures(std::array{big, big});
    check(pair.has_value());
    for (auto t: *pair) check(static_cast<bool>(fresh.destroy_texture(t)));
    check(fresh.wait_idle() && fresh.drain_retired_step() && fresh.drain_retired_step());
    check(fresh.pending_retirements() == 1 && fresh.telemetry().spare_textures == 2);
    // First fit occupies the unmarked spare. Reactivate the cooldown before the scheduled trim.
    auto reuse = fresh.create_textures(std::array{big});
    check(reuse && fresh.retirement_backlog().cooling == 1 && !fresh.drain_retired_step());
    check(fresh.wait_idle() && fresh.drain_retired_step() && !fresh.pending_retirements());
    stats = fresh.telemetry();
    check(stats.spare_textures == 1 && stats.spare_targets == 1);
    check(fresh.destroy_texture(reuse->front()) && fresh.wait_idle());
    while (fresh.drain_retired_step()) {}
    check(
      !fresh.pending_retirements() && !fresh.telemetry().debug_error_count && fresh.telemetry().spare_textures == 1
    );
  }
  check(media::blocks(r));
}

auto bytes(byte_buffer const& data) -> std::span<std::byte const> { return std::as_bytes(std::span(data)); }

auto append(byte_buffer& data, unsigned n) -> void {
  for (int shift = 24; shift >= 0; shift -= 8) data.push_back(static_cast<std::uint8_t>(n >> shift));
}

auto chunk(byte_buffer& data, std::string_view tag, byte_buffer const& payload) -> void {
  append(data, static_cast<unsigned>(payload.size()));
  auto const start = data.size();
  data.insert(data.end(), tag.begin(), tag.end());
  data.insert(data.end(), payload.begin(), payload.end());
  append(data, libdeflate_crc32(0, data.data() + start, data.size() - start));
}

auto png(
  byte_buffer const& header,
  byte_buffer const& rows,
  byte_buffer const& palette = {},
  byte_buffer const& alpha   = {},
  bool               padded  = false,
  bool               split   = true,
  std::uint8_t       trailer = 0
) -> byte_buffer {
  byte_buffer data{137, 80, 78, 71, 13, 10, 26, 10};
  chunk(data, "IHDR", header);
  if (!palette.empty()) chunk(data, "PLTE", palette);
  if (!alpha.empty()) chunk(data, "tRNS", alpha);
  auto const n = rows.size();
  // A single final, uncompressed DEFLATE block needs only stored zlib framing.
  check(n <= 65535);
  byte_buffer encoded{
    0x78,
    1,
    1,
    static_cast<std::uint8_t>(n),
    static_cast<std::uint8_t>(n >> 8),
    static_cast<std::uint8_t>(~n),
    static_cast<std::uint8_t>(~n >> 8)
  };
  encoded.insert(encoded.end(), rows.begin(), rows.end());
  append(encoded, libdeflate_adler32(1, rows.data(), n));
  if (padded) encoded.insert(encoded.end(), {0, 0, trailer});
  if (split) {
    chunk(data, "IDAT", {encoded.begin(), encoded.begin() + 2});
    chunk(data, "IDAT", {encoded.begin() + 2, encoded.end()});
  } else chunk(data, "IDAT", encoded);
  chunk(data, "IEND", {});
  return data;
}

auto images() -> void {
  using namespace engine::image;
  auto const expect = [](byte_buffer const& data, image_format format, byte_buffer const& pixels) {
    auto info  = probe(bytes(data));
    auto image = decode(bytes(data));
    check(
      info
      && info->format == format
      && image
      && image->width == info->width
      && image->height == info->height
      && image->rgba == pixels
    );
    check(!decode(bytes(data).first(data.size() - 1)));
  };
  // Two different RGBA pixels per row. Filters 0..4 encode the same row.
  byte_buffer       header{0, 0, 0, 2, 0, 0, 0, 5, 8, 6, 0, 0, 0};
  byte_buffer const raw{0, 10, 20, 30, 255, 40, 50, 60, 0,   1,  10, 20, 30,  255, 30, 30, 30, 1, 2, 0, 0, 0, 0,
                        0, 0,  0,  0,  3,   5,  10, 15, 128, 15, 15, 15, 129, 4,   0,  0,  0,  0, 0, 0, 0, 0};
  auto              data = png(header, raw);
  byte_buffer       expected;
  for (int i = 0; i < 5; ++i) expected.insert(expected.end(), {10, 20, 30, 255, 40, 50, 60, 0});
  expect(data, image_format::png, expected);
  // A four-pixel Sub prefix, carry into another block and a partial tail.
  // Check Average and Paeth against the scalar PNG definitions on the same bytes.
  for (unsigned channels: {3u, 4u}) {
    byte_buffer    encoded, pixels;
    unsigned const width = 19, pitch = width * channels;
    byte_buffer    prior(pitch), current(pitch);
    unsigned       seed = 137;
    for (unsigned y = 0; y < 64; ++y) {
      unsigned const filter = y % 3 == 0 ? 1 : y % 3 == 1 ? 3 : 4;
      encoded.push_back(static_cast<unsigned char>(filter));
      for (unsigned i = 0; i < pitch; ++i) {
        int const a = i < channels ? 0 : current[i - channels];
        int const b = prior[i], c = i < channels ? 0 : prior[i - channels];
        int const pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
        int const pred = filter == 1 ? a : filter == 3 ? (a + b) / 2 : pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
        seed           = seed * 1664525u + 1013904223u;
        current[i]     = static_cast<unsigned char>(seed >> 24);
        encoded.push_back(static_cast<unsigned char>(current[i] - pred));
        pixels.push_back(current[i]);
        if (channels == 3 && i % 3 == 2) pixels.push_back(255);
      }
      prior.swap(current);
    }
    auto const kind = static_cast<unsigned char>(channels == 4 ? 6 : 2);
    expect(png({0, 0, 0, width, 0, 0, 0, 64, 8, kind, 0, 0, 0}, encoded), image_format::png, pixels);
  }
  byte_buffer profile;
  chunk(profile, "iCCP", {1, 2, 3});
  profile.back() ^= 1;
  auto damaged    = data;
  damaged.insert(damaged.begin() + 33, profile.begin(), profile.end());
  expect(damaged, image_format::png, expected);
  auto single = decode(bytes(png(header, raw, {}, {}, false, false)));
  check(single && single->rgba == decode(bytes(data))->rgba);
  expect(
    png({0, 0, 0, 4, 0, 0, 0, 1, 2, 0, 0, 0, 0}, {0, 27}),
    image_format::png,
    {0, 0, 0, 255, 85, 85, 85, 255, 170, 170, 170, 255, 255, 255, 255, 255}
  );
  expect(
    png({0, 0, 0, 2, 0, 0, 0, 1, 4, 0, 0, 0, 0}, {0, 0x1f}), image_format::png, {17, 17, 17, 255, 255, 255, 255, 255}
  );
  check(!decode(bytes(png(header, raw, {}, {}, true, true, 1))));
  auto padded = png(header, raw, {}, {}, true);
  padded.push_back(0);
  check(decode(bytes(padded))->rgba == expected);
  byte_buffer note;
  chunk(note, "tEXt", {1, 0, 1});
  note.back() ^= 1;
  padded.insert(padded.begin() + 33, note.begin(), note.end());
  check(decode(bytes(padded))->rgba == expected);
  // One neutral grayscale JPEG block, constant DC and EOB.
  byte_buffer jpg{255, 216, 255, 219, 0, 67, 0};
  jpg.insert(jpg.end(), 64, 1);
  jpg.insert(jpg.end(), {255, 192, 0, 11, 8, 0, 8, 0, 8, 1, 1, 17, 0, 255, 196, 0, 38});
  for (auto id: {0, 16}) {
    jpg.push_back(static_cast<std::uint8_t>(id));
    jpg.push_back(1);
    jpg.insert(jpg.end(), 16, 0);
  }
  jpg.insert(jpg.end(), {255, 218, 0, 8, 1, 1, 0, 0, 63, 0, 63, 255, 217});
  auto const gray = decode(bytes(jpg));
  check(gray && gray->width == 8 && gray->height == 8 && gray->rgba[0] == 128 && gray->rgba[3] == 255);
  auto image = decode(bytes(data));
  dilate_alpha_edges(*image);
  for (std::size_t i = 0; i < expected.size(); i += 8)
    check(image->rgba[i + 4] == 10 && image->rgba[i + 5] == 20 && image->rgba[i + 6] == 30 && !image->rgba[i + 7]);
  data.back() ^= 1;
  check(!decode(bytes(data)));
  auto invalid_filter    = raw;
  invalid_filter.front() = 5;
  auto diagnostic        = [&](byte_buffer const& input, std::string_view reason) {
    engine::image::DecodeDiagnostic info;
    check(!decode(bytes(input), &info) && info.stage == reason);
  };
  diagnostic({}, "header_invalid");
  diagnostic(data, "chunk_crc_mismatch");
  auto truncated = png(header, raw);
  truncated.resize(46);
  diagnostic(truncated, "chunk_length");
  diagnostic(png(header, invalid_filter), "unfilter_invalid");
  diagnostic(png(header, raw, {}, {}, true, true, 1), "trailing_nonzero");
  diagnostic(png(header, {0, 1, 2, 3}), "size_mismatch");
  check(!decode(bytes(png(header, {0, 1, 2, 3}))));
  check(!decode(bytes(png({0, 0, 0, 1, 0, 0, 0, 1, 8, 3, 0, 0, 0}, {0, 1}, {1, 2, 3}))));
  check(!decode(bytes(png({255, 255, 255, 255, 0, 0, 0, 1, 8, 6, 0, 0, 0}, {0, 1, 2, 3, 4}))));
  expect(
    png({0, 0, 0, 2, 0, 0, 0, 1, 16, 0, 0, 0, 0}, {0, 17, 1, 17, 2}, {}, {17, 2}),
    image_format::png,
    {17, 17, 17, 255, 17, 17, 17, 0}
  );
  expect(png({0, 0, 0, 1, 0, 0, 0, 1, 16, 2, 0, 0, 0}, {0, 1, 2, 3, 4, 5, 6}), image_format::png, {1, 3, 5, 255});
  expect(png({0, 0, 0, 1, 0, 0, 0, 1, 16, 4, 0, 0, 0}, {0, 7, 8, 9, 10}), image_format::png, {7, 7, 7, 9});
  expect(png({0, 0, 0, 1, 0, 0, 0, 1, 16, 6, 0, 0, 0}, {0, 1, 2, 3, 4, 5, 6, 7, 8}), image_format::png, {1, 3, 5, 7});
  // 8x8 Adam7. Every pass contains a distinct palette index.
  byte_buffer indices, palette, alpha;
  for (std::uint8_t i = 0; i < 7; ++i) {
    palette.insert(palette.end(), {i, 0, 0});
    alpha.push_back(static_cast<std::uint8_t>(255 - i));
    constexpr std::array<int, 7> widths{1, 1, 2, 2, 4, 4, 8}, heights{1, 1, 1, 2, 2, 4, 4};
    for (int j = 0; j < heights[i]; ++j) {
      indices.push_back(0);
      indices.insert(indices.end(), static_cast<unsigned>(widths[i]), i);
    }
  }
  expected.clear();
  for (int y = 0; y < 8; ++y)
    for (int x = 0; x < 8; ++x) {
      auto const i = static_cast<std::uint8_t>(y % 2 ? 6 : x % 2 ? 5 : y % 4 ? 4 : x % 4 ? 3 : y ? 2 : x ? 1 : 0);
      expected.insert(expected.end(), {i, 0, 0, alpha[i]});
    }
  expect(png({0, 0, 0, 8, 0, 0, 0, 8, 8, 3, 0, 0, 1}, indices, palette, alpha), image_format::png, expected);
  expect(
    png({0, 0, 0, 2, 0, 0, 0, 1, 1, 3, 0, 0, 0}, {0, 64}, {1, 2, 3, 4, 5, 6}),
    image_format::png,
    {1, 2, 3, 255, 4, 5, 6, 255}
  );
  byte_buffer bmp(54);
  bmp[0]       = 'B';
  bmp[1]       = 'M';
  bmp[10]      = 54;
  bmp[14]      = 40;
  bmp[18]      = 1;
  bmp[22]      = 2;
  bmp[26]      = 1;
  auto indexed = bmp;
  indexed[28]  = 8;
  indexed[10]  = 62;
  indexed[46]  = 2;
  indexed.insert(indexed.end(), {3, 2, 1, 0, 6, 5, 4, 0, 0, 0, 0, 0, 1, 0, 0, 0});
  expect(indexed, image_format::bmp, {4, 5, 6, 255, 1, 2, 3, 255});
  indexed[62] = 2;
  check(!decode(bytes(indexed)));
  bmp[28] = 24;
  bmp.insert(bmp.end(), {3, 2, 1, 0, 6, 5, 4, 0});
  expect(bmp, image_format::bmp, {4, 5, 6, 255, 1, 2, 3, 255});
  bmp.resize(54);
  bmp[10] = 66;
  bmp[22] = 254;
  bmp[23] = bmp[24] = bmp[25] = 255;
  bmp[28]                     = 32;
  bmp[30]                     = 3;
  bmp.insert(bmp.end(), {255, 0, 0, 0, 0, 255, 0, 0, 0, 0, 255, 0, 1, 2, 3, 0, 4, 5, 6, 0});
  expect(bmp, image_format::bmp, {1, 2, 3, 255, 4, 5, 6, 255});
  bmp[54] = 0;
  check(!decode(bytes(bmp)));
  byte_buffer tga(18);
  tga[2]  = 2;
  tga[12] = 1;
  tga[14] = 2;
  tga[16] = 24;
  tga.insert(tga.end(), {1, 2, 3, 4, 5, 6});
  expect(tga, image_format::tga, {6, 5, 4, 255, 3, 2, 1, 255});
  tga.resize(18);
  tga[2]  = 10;
  tga[16] = 32;
  tga[17] = 40;
  tga.insert(tga.end(), {129, 1, 2, 3, 4});
  expect(tga, image_format::tga, {3, 2, 1, 4, 3, 2, 1, 4});
  tga[18] = 130;
  check(!decode(bytes(tga)));
  std::println("Image PNG filters=5 Adam7 palette tRNS 16bit dilation BMP TGA RLE invalid-input checks passed");
}

// Read the exact bottom-up BMPs written by the headless renderer via the engine decoder.
auto scene_image(std::string_view path, unsigned scale_factor) -> image::Image {
  auto const data    = test_files::read(path);
  auto       decoded = image::decode(std::as_bytes(std::span(data)));
  check(decoded && decoded->width == 640 * scale_factor && decoded->height == 480 * scale_factor);
  if (scale_factor == 1) return std::move(*decoded);
  image::Image small{640, 480, {}};
  small.rgba.resize(640 * 480 * 4);
  for (unsigned y = 0; y < 480; ++y)
    for (unsigned x = 0; x < 640; ++x)
      for (unsigned c = 0; c < 4; ++c) {
        auto const* p                     = decoded->rgba.data() + 8 * (y * 1280 + x) + c;
        small.rgba[(y * 640 + x) * 4 + c] = static_cast<std::uint8_t>((p[0] + p[4] + p[5120] + p[5124] + 2) / 4);
      }
  return small;
}

auto scene_checks(image::Image const& frame, std::string_view label) -> bool {
  std::array<unsigned, 7> colors{};
  unsigned                left{}, right{}, white{}, dark{}, edge{}, ink{};
  for (int y = 0; y < 480; ++y)
    for (int x = 0; x < 640; ++x) {
      auto const* p = frame.rgba.data() + 4 * (640 * y + x);
      int const   r = p[0], g = p[1], b = p[2], hi = ranges::max({r, g, b}), lo = ranges::min({r, g, b});
      ink += hi > 55;
      if (x < 4 || x >= 636 || y < 4 || y >= 476) edge += b > 40 && b > r;
      if (y >= 222 && y < 258 && x >= 250 && x < 575 && hi > 183 && lo > 85) ++(x < 419 ? left : right);
      if (x < 300 || x >= 560 || y < 115 || y >= 260) continue;
      white += lo > 190 && hi - lo < 30;
      dark  += hi < 70 && hi - lo < 15 && x >= 375 && x < 495 && y < 170;
      if (hi < 165 || hi - lo < 85) continue;
      double h = (r == hi   ? static_cast<double>(g - b) / (hi - lo)
                  : g == hi ? 2.0 + static_cast<double>(b - r) / (hi - lo)
                            : 4.0 + static_cast<double>(r - g) / (hi - lo))
               * 60;
      if (h < 0) h += 360;
      auto const k = h < 15 || h >= 335 ? 0 : h < 45 ? 1 : h < 85 ? 2 : h < 155 ? 3 : h < 200 ? 4 : h < 260 ? 5 : 6;
      ++colors[k];
    }
  std::print(" ink={:d}", ink);
  if (label == "balls") {
    std::print(" hues=");
    for (auto n: colors) std::print("{:d},", n);
    return ranges::min(colors) > 400;
  }
  if (label == "mono") {
    std::print(" white={:d} dark={:d}", white, dark);
    return white > 2100 && dark > 650;
  }
  if (label == "flip") {
    std::print(" text={:d}/{:d}", left, right);
    return left > 1550 && right > 1550;
  }
  if (label == "mask") {
    std::print(" blue_edge={:d}", edge);
    return edge > 8400;
  }
  if (label == "rotate") return ranges::count_if(colors, [](auto n) { return n > 70; }) >= 5;
  return ink > 10000;
}

// Compare the native resolution before any downsampling for cross-scale checks.
auto compare_pixels(std::string_view first, std::string_view second) -> int {
  auto const decode = [](std::string_view path) {
    auto const data = test_files::read(path);
    return image::decode(std::as_bytes(std::span(data)));
  };
  auto const a = decode(first), b = decode(second);
  if (!a || !b || a->width != b->width || a->height != b->height || !a->width || !a->height) return 1;
  std::uint64_t sum{}, different{}, beyond{}, edge{}, border{};
  int           peak{};
  for (unsigned y = 0; y < a->height; ++y)
    for (unsigned x = 0; x < a->width; ++x) {
      auto const offset = (std::size_t{y} * a->width + x) * 4;
      int        delta{};
      auto const outer = x < 4 || y < 4 || x + 4 >= a->width || y + 4 >= a->height;
      for (unsigned c = 0; c < 3; ++c) {
        auto const d = std::abs(static_cast<int>(a->rgba[offset + c]) - static_cast<int>(b->rgba[offset + c]));
        sum         += static_cast<unsigned>(d);
        delta        = ranges::max(delta, d);
        if (outer) {
          edge += static_cast<unsigned>(d);
          ++border;
        }
      }
      peak       = ranges::max(peak, delta);
      different += delta != 0;
      beyond    += delta > 1;
    }
  auto const pixels   = a->rgba.size() / 4;
  auto const mae      = static_cast<double>(sum) / (static_cast<double>(pixels) * 3),
             edge_mae = static_cast<double>(edge) / static_cast<double>(border);
  std::print(
    "{} vs {} max_diff={:d} LSB pixels={:d}/{:d} beyond_one={:d} MAE={:.5f} edge={:.5f}\n",
    first,
    second,
    peak,
    static_cast<unsigned long long>(different),
    pixels,
    static_cast<unsigned long long>(beyond),
    mae,
    edge_mae
  );
  return mae < 3 && edge_mae < 3 ? 0 : 1;
}

auto compare_scene(std::string_view first, std::string_view second, std::string_view label, bool same_scale = false)
  -> int {
  auto const    a = scene_image(first, 1), b = scene_image(second, same_scale ? 1 : 2);
  std::uint64_t sum{}, edge{};
  for (unsigned y = 0; y < 480; ++y)
    for (unsigned x = 0; x < 640; ++x)
      for (unsigned c = 0; c < 3; ++c) {
        auto const i     = (y * 640 + x) * 4 + c;
        auto const delta = static_cast<unsigned>(std::abs(static_cast<int>(a.rgba[i]) - static_cast<int>(b.rgba[i])));
        sum             += delta;
        if (x < 4 || x >= 636 || y < 4 || y >= 476) edge += delta;
      }
  auto const mae      = static_cast<double>(sum) / (640 * 480 * 3),
             edge_mae = static_cast<double>(edge) / ((640 * 480 - 632 * 472) * 3);
  std::print("{} MAE={:.3f} edge={:.3f}", first, mae, edge_mae);
  auto const one = scene_checks(a, label), two = scene_checks(b, label);
  std::println();
  return one && two && mae < (label == "mask" ? 3 : 10) && (label != "mask" || edge_mae < 9) ? 0 : 1;
}
}  // namespace

template<class Backend>
auto check_present(hdr_mode mode = hdr_mode::off, gpu_preference adapter = gpu_preference::integrated) -> void {
  for (bool sync: {false, true}) {
    engine::platform::Window window;
    check(window.open({"hidden present", 320, 240, false, Backend::sdl_window_flags}).has_value());
    Renderer<Backend> gpu;
    check(
      static_cast<bool>(gpu.initialize(
        {.window        = window.sdl_window(),
         .width         = 320,
         .height        = 240,
         .allow_tearing = !sync,
         .gpu           = adapter,
         .hdr           = mode,
         .prewarm       = false}
      ))
    );
    if (mode != hdr_mode::off) {
      check(static_cast<bool>(gpu.resize(352, 256)));
      auto state = gpu.telemetry();
      if (!sync) hdr_layers(gpu);
      if (!state.display_hdr.hdr_active) check(state.active_hdr == hdr_output::sdr);
      std::println(
        "{} mode={} HDR={} encoding={} peak={} paper={}",
        Backend::backend_name,
        std::to_underlying(mode),
        state.display_hdr.hdr_active,
        std::to_underlying(state.active_hdr),
        state.display_hdr.max_nits,
        state.display_hdr.sdr_white_nits
      );
    }
    RenderFrame frame;
    auto&       pass = frame.passes.emplace_back();
    pass.clear.color = {.25f, .5f, 1, 1};
    if (mode != hdr_mode::off) {
      pass.ui_nits = 200;
      pass.draws.push_back(rectangle(10, 10, 100, 100, 0xffffffff));
    }
    for (int n = 0; n < 6; ++n) {
      check(
        static_cast<bool>(gpu.submit(frame))
        && static_cast<bool>(gpu.present())
        && static_cast<bool>(gpu.wait_for_frame())
      );
    }
    auto const stats = gpu.telemetry();
    check(stats.frames_presented == 6 && !stats.device_removed && !stats.debug_error_count);
    engine::platform::FrameClock clock;
    auto const                   sample = clock.vblank();
    std::print(
      "hidden {} {} vsync={:d} frames=6 refresh_ns={:d}\n",
      Backend::backend_name.data(),
      stats.adapter_name.c_str(),
      sync,
      static_cast<long long>(sample.refresh.count())
    );
  }
}

auto main(int argc, char** argv) -> int {
  auto const                              arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.size() == 3 && options[1] == "--export-builtin") {
    auto const& code = engine::graphics::builtin::optimized();
    check(code.status >= 0);
    auto write = [&](std::string_view name, std::span<std::byte const> bytes) {
      auto module = engine::shader::detail::translate_builtin(bytes);
      check(module.has_value());
      auto const path = fs::path{options[2]} / std::format("{}.spv", name);
      check(engine::io::atomic_write(path, std::as_bytes(std::span{module->words})).has_value());
    };
    write("ps_main", code.pixel);
    write("ps_skin", code.skin);
    write("ps_present", code.present);
    write("ps_simple", code.select(1));
    write("ps_filtered", code.select(2));
    write("ps_object", code.select(3));
    return 0;
  }
  if (options.size() == 4 && options[1] == "--compare-pixels") return compare_pixels(options[2], options[3]);
  if (options.size() == 5 && options[1] == "--compare-scene") return compare_scene(options[2], options[3], options[4]);
  if (options.size() == 5 && options[1] == "--compare-backends")
    return compare_scene(options[2], options[3], options[4], true);
  if (options.size() == 2 && options[1] == "--hdr-display") {
    for (auto mode: {hdr_mode::automatic, hdr_mode::on}) {
      for (auto adapter: {gpu_preference::integrated, gpu_preference::high_performance}) {
        check_present<D3d12Backend>(mode, adapter);
        check_present<D3d11Backend>(mode, adapter);
        if (VulkanBackend::probe({})) check_present<VulkanBackend>(mode, adapter);
      }
    }
    return 0;
  }
  bool const integrated = options.size() == 2 && options[1] == "--gpu=integrated";
  if (!integrated && options.size() != 1) return 2;
  ScratchArena arena;
  auto*        first = arena.allocate<Vertex2d>(8).data();
  for (int i = 0; i < 1000; ++i) {
    arena.reset();
    check(arena.allocate<Vertex2d>(8).data() == first);
    check(arena.allocate<Vertex2d>(5000).size() == 5000 && arena.pages() == 2);
    check(arena.allocate<Vertex2d>(0).empty());
  }
  SceneEpoch                          epoch;
  std::array<SceneEpoch::Stamp, 1024> stamps{};
  for (auto& s: stamps) epoch.touch(s);
  epoch.advance();
  epoch.touch(stamps.front());
  check(!epoch.expired(stamps.front()) && epoch.expired(stamps.back()));
  check(stamps.front().use > stamps.back().use);
  MemoryBudget budget{1024ull << 20, 256ull << 20};
  auto         display = query_display_hdr();
  check(display.sdr_white_nits >= 80 && display.sdr_white_nits <= 500 && display.max_nits > 0);
  std::println("Display HDR={} peak={} paper={}", display.hdr_active, display.max_nits, display.sdr_white_nits);
  auto const discrete = budget.soft_limit();
  budget.uma          = true;
  check(budget.soft_limit() < discrete);
  budget.used = budget.local - budget.local / 8;
  check(!budget.soft_limit());
  budget.used        = 0;
  budget.shared      = budget.local;
  budget.shared_used = budget.shared - budget.shared / 8;
  check(!budget.soft_limit());
  budget.shared_used = 0;
  budget.used        = budget.local;
  check(!budget.soft_limit() && MemoryBudget{}.soft_limit() > 0);
  if (integrated) {
    check_present<D3d12Backend>();
    check_present<D3d11Backend>();
    check_present<VulkanBackend>();
  }
  ime_settings();
  visual_presets();
  hdr_headroom();
  selection();
  image::Image key{
    3, 1, {0, 0, 0, 255, 1, 0, 0, 255, 0, 4, 8, 255}
  };
  auto encoded = image::encode_bmp(key);
  check(encoded.has_value());
  auto decoded = image::decode(*encoded);
  check(decoded && decoded->rgba == key.rgba);
  image::apply_color_key(key, false);
  check(key.rgba[3] == 255);
  image::apply_color_key(key, true);
  check(key.rgba[3] == 0 && key.rgba[7] == 255 && key.rgba[11] == 255);
  std::println("Woo BMP roundtrip, key, RT size and pixel center checks passed");
  images();
  d3d11_query_failure_destruction();
  PixelComparison diff;
  warp<D3d12Backend>(diff, integrated);
  diff.comparing = true;
  warp<D3d11Backend>(diff, integrated);
  check(diff.exact());
  if (VulkanBackend::probe({})) {
    diff.start_vulkan();
    warp<VulkanBackend>(diff, integrated);
    check(diff.index == diff.frames.size() && diff.within_tolerance);
  }
}
