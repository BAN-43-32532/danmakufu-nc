module dnc.engine.session.render_session;
import std;
import dnc.vendor.sdl;
import dnc.engine.platform.target;

namespace ranges = std::ranges;

namespace engine::runtime {
namespace chrono = std::chrono;
auto GraphicsHost::current_monitor() const -> session::Extent {
  if (device.window)
    if (auto* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(device.window))) return {mode->w, mode->h};
  return monitor;
}

auto GraphicsHost::open(SDL_Window* window, session::Extent logical, session::Extent client) -> bool {
  if (logical.width <= 0 || logical.height <= 0 || client.width < 0 || client.height < 0) return false;
  monitor = logical;
  if (window)
    if (auto* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window))) monitor = {mode->w, mode->h};
  width         = logical.width;
  height        = logical.height;
  device.window = window;
  device.width  = static_cast<unsigned>(client.width);
  device.height = static_cast<unsigned>(client.height);
  return (!window && !request.offscreen && !device.prefer_warp) || start();
}

auto GraphicsHost::reset_state(math::Mat4 const& camera) -> void {
  view = camera;
  if (width > 0 && height > 0)
    projection = math::perspective_from_scale_lh(
      1.f / std::tan(static_cast<float>(math::to_radians(45)) * .5f),
      static_cast<float>(width) / static_cast<float>(height),
      10,
      2000
    );
  cull        = 1;
  lighting    = true;
  light       = session::Light{};
  blend       = 1;
  threshold   = 0;
  comparison  = graphics::alpha_compare::greater;
  depth       = false;
  write_depth = false;
  filter      = 10;
  viewport    = {0, 0, width, height};
}

auto GraphicsHost::fullscreen() const -> bool {
  return device.window && (SDL_GetWindowFlags(device.window) & sdl::window_fullscreen);
}

namespace {
auto use_fullscreen_display(GraphicsHost const& host) noexcept -> bool {
  return host.fullscreen() || (!host.device.window && !host.windowed_transform && !host.windowed_shader);
}
}  // namespace

auto GraphicsHost::finish(bool display, std::optional<engine::FunctionRef<void()>> before_present) -> bool {
  auto&      session    = *this;
  auto const slot_begin = chrono::steady_clock::now();
  if (display) {
    session.wait_for_slot();
    auto const  full{use_fullscreen_display(*this)};
    auto const& matrix{full ? display_transform : windowed_transform};
    auto const& shader{full ? display_shader : windowed_shader};
    auto const& effect{full ? display_effect : windowed_effect};
    auto        previous{std::move(binding)};
    bool const  bound{shader && shader->bind(*this, effect, 0)};
    if (matrix || bound) transform_canvas(matrix.value_or(math::identity()), bound);
    binding           = std::move(previous);
    auto pass_present = session.present;
    if (!target::browser && matrix.has_value()) pass_present.stretch_fill = true;
    session.frame.presents.push_back({session.canvas, session.output, pass_present});
  }
  auto const waited = chrono::steady_clock::now() - slot_begin;
  if (session.drill) session.times.slot += chrono::duration<double, std::milli>(waited).count();
  session.flush();
  // The authoritative canvas and feedback history are committed. Replace only the output,
  // then present exactly once through the regular Base path.
  if (display && before_present && !session.failed && session.preview.committed && session.preview.valid)
    (*before_present)();
  auto const begin = chrono::steady_clock::now();
  auto const ok    = !session.failed && (!display || session.present_frame());
  session.present_time = chrono::duration_cast<chrono::nanoseconds>(chrono::steady_clock::now() - begin + waited);
  auto cleanup = session.drill ? chrono::steady_clock::now() : chrono::steady_clock::time_point{};
  if (session.drill) session.times.present = chrono::duration<double, std::milli>(cleanup - begin).count();
  if (!ok || !display) session.preview.committed = false;
  if (display && ok && session.device.window) session.slot.submitted();
  if (ok && antialias != canvas_antialias) resize(device.width, device.height, true);
  if (!ok || session.failed) return false;
  session.collect();
  // Headless replay has no pacing callback. Only retire already completed work.
  if (!session.device.window)
    while (session.drain_retired_step()) {}
  if (session.failed) return false;
  ++session.frames;
  if (session.drill)
    session.times.cleanup =
      chrono::duration<double, std::milli>(chrono::steady_clock::now() - cleanup).count();
  return true;
}

auto GraphicsHost::clear_area(graphics::Region rect, std::optional<math::Color> color) -> void {
  if (rect.left >= rect.right || rect.top >= rect.bottom) return;
  auto& p               = pass();
  p.clear               = {color.value_or(math::Color{0, 0, 0, target ? 0.f : 1.f}), true};
  p.clear_depth.enabled = true;
  p.clear_rect          = area(rect);
}

auto GraphicsHost::reset_targets() -> void {
  stack.clear();
  target.reset();
  current         = canvas;
  offscreen_scale = 1.f;
}

auto GraphicsHost::select_target(std::shared_ptr<preload::GpuImage> const& image) -> bool {
  if (image) {
    if (!image->target) return false;
    auto handle = resolve(image);
    if (failed || (!handle.generation && active())) return false;
    current = image->rt;
    ++targets;
  } else current = canvas;
  offscreen_scale = image ? image->target_scale : 1.f;
  target          = image;
  return true;
}

auto GraphicsHost::push_target(std::shared_ptr<preload::GpuImage> const& image) -> bool {
  auto saved = target;
  if (!select_target(image)) return false;
  stack.emplace_back(std::move(saved));
  return true;
}

auto GraphicsHost::pop_target() -> bool {
  if (stack.empty() || !select_target(stack.back())) return false;
  stack.pop_back();
  return true;
}

auto GraphicsHost::set_blend(unsigned mode) noexcept -> void {
  if (mode <= 8) blend = mode;
}

auto GraphicsHost::set_filter(unsigned mode) noexcept -> void {
  if (mode >= 8 && mode <= 10) filter = mode;
}

auto GraphicsHost::set_fog(bool enabled, std::uint32_t color, math::Vec2 range) -> void {
  fog = {enabled, range.x, range.y, math::Color::from_argb_u32(color)};
}

auto GraphicsHost::set_viewport(session::Viewport value) noexcept -> void {
  if (
    value.width < 0
    || value.height < 0
    || value.x > std::numeric_limits<int>::max() - value.width
    || value.y > std::numeric_limits<int>::max() - value.height
  )
    return;
  viewport = value;
}

auto GraphicsHost::presentation_rect(session::Extent client) const noexcept -> graphics::Region {
  if (width <= 0 || height <= 0 || client.width <= 0 || client.height <= 0) return {};
  if constexpr (target::browser) {
    // Match the rounded render target and WebGL bottom-left viewport edges,
    // including integer filtering and the spare pixel of an odd-sized bar.
    auto const sw{std::round(static_cast<float>(width) * scale)};
    auto const sh{std::round(static_cast<float>(height) * scale)};
    auto const dw{static_cast<float>(client.width)};
    auto const dh{static_cast<float>(client.height)};
    auto const integer{present.filter == graphics::present_filter::integer_nearest};
    auto const fit{ranges::min(dw / sw, dh / sh)};
    auto const factor{integer && fit >= 1 ? std::floor(fit) : fit};
    auto const origin = [integer](float space) { return integer ? std::floor(space / 2) : space / 2; };
    auto const x{origin(dw - sw * factor)};
    auto const y{origin(dh - sh * factor)};
    auto const edge = [](float value) { return static_cast<int>(std::round(value)); };
    return {edge(x), client.height - edge(y + sh * factor), edge(x + sw * factor), client.height - edge(y)};
  }
  if (use_fullscreen_display(*this) ? display_transform : windowed_transform)
    return {0, 0, client.width, client.height};
  auto ratio = ranges::min(static_cast<double>(client.width) / width, static_cast<double>(client.height) / height);
  auto w     = static_cast<int>(ranges::min(width * ratio + .5, static_cast<double>(client.width)));
  auto h     = static_cast<int>(ranges::min(height * ratio + .5, static_cast<double>(client.height)));
  int  x = (client.width - w) / 2, y = (client.height - h) / 2;
  return {x, y, x + w, y + h};
}

auto GraphicsHost::screen_point(graphics::Region rect, math::Vec2 pos) const noexcept -> std::array<int, 2> {
  if (rect.right <= rect.left || rect.bottom <= rect.top) return {};
  auto pixel = [](double v) {
    return v >= std::numeric_limits<int>::min() && v <= std::numeric_limits<int>::max() ? static_cast<int>(v) : 0;
  };
  return {
    pixel((static_cast<double>(pos.x) - rect.left) * width / (static_cast<double>(rect.right) - rect.left)),
    pixel((static_cast<double>(pos.y) - rect.top) * height / (static_cast<double>(rect.bottom) - rect.top))
  };
}
}  // namespace engine::runtime
