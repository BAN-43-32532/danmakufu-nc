module dnc.app;
import std;
import dnc.engine.platform.desktop;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;

auto Application::start_audio() -> bool {
  rt::SoundEvents events;
  events.lifetime = lifetime;
  events.order.emplace([](bool local) { telemetry::Order::mark(telemetry::Order::sound, local); });
  events.failure.emplace([](auto const& path, int code) {
    journal.write(
      std::format("Audio play failed (error={}): {}", code, PathProperty::reduce_module_directory(path)), Level::error
    );
  });
  bool trace_audio = headless && telemetry::enabled("DNC_AUDIO_TRACE");
  if (trace_audio || lifetime)
    events.trace.emplace([trace_audio](auto const& path, rt::SoundEvents::Trace v) {
      auto utf8_name = PathProperty::get_file_name(path);
      if (v.stop)
        output(
          std::format("audio_stop frame={} deleted={:d} playing={:d} file={}\n", v.frame, v.local, v.active, utf8_name)
        );
      else if (trace_audio)
        output(
          std::format(
            "audio_event frame={} active={:d} local={:d} started={} file={}\n",
            v.frame,
            v.active,
            v.local,
            v.started,
            utf8_name
          )
        );
    });
  sounds = std::make_unique<rt::SoundCatalog>(core.context.audio, std::move(events));
  return true;
}

auto Application::update_audio() -> void {
  if (!sounds->update(headless, 1. / timing.effective_logic_hz())) journal.write("Audio clock error", Level::error);
  auto status = core.context.audio.output_status();
  if (status.hresult != last_error) {
    last_error = status.hresult;
    warn(
      std::format(
        "XAudio2 HRESULT=0x{:08X}, silent={:d}",
        static_cast<unsigned>(last_error),
        status.mode == engine::audio::audio_output_mode::silent_virtual_clock
      )
    );
  }
}

auto Application::freeze_input() -> void {
  if (input_frozen || headless || sampling) return;
  update_input();
  input_frozen = true;
}

auto Application::reset_input() -> void {
  input_frozen = false;
  core.input.reset_mouse();
  core.input.reset_keyboard();
  input.mouse = {};
  input.keys  = {};
  input.reset_pads();
}

auto Application::reset_keys() -> void {
  socd_resolver.reset();
  bindings.clear();
  for (int i = 0; i <= game::Services::KEY_PAUSE; ++i)
    if (auto* v = config.key(i)) bindings.emplace(i, *v);
}

auto Application::clear_keys() -> void {
  socd_resolver.reset();
  reset_input();
  for (auto& v: bindings) v.second.set_key_state(0);
}

auto Application::update_input() -> void {
  if (!engine::platform::desktop::foreground(main_window)) {
    clear_keys();
    return;
  }
  input.update();
  engine::input::SocdResolver::Directions            raw{};
  std::array<engine::input::VirtualKey*, raw.size()> directions{};
  for (auto& [id, v]: bindings) {
    auto const keyboard = input.key(v.get_key_code());
    auto const pad      = input.pad({.slot = v.get_pad_index(), .code = v.get_pad_button()});
    auto const state    = keyboard ? keyboard : pad;
    if (id < game::Services::KEY_LEFT || id > game::Services::KEY_DOWN) {
      v.set_key_state(state);
      continue;
    }
    auto const index  = static_cast<std::size_t>(id);
    directions[index] = &v;
    // With SOCD enabled a keyboard release must not mask a held pad direction.
    raw[index]        = socd_last_input && keyboard == 2 && (pad == 1 || pad == 3) ? pad : state;
  }
  auto const resolved = socd_resolver.step(socd_last_input, raw);
  for (std::size_t i{}; i < directions.size(); ++i)
    if (directions[i]) directions[i]->set_key_state(resolved[i]);
}

auto Application::key(int id) const -> int {
  auto it = bindings.find(id);
  return it == bindings.end() ? 0 : it->second.get_key_state();
}

auto Application::skip() const -> bool {
  return automatic && !timing.fast ? !timing.critical && timing.automatic > 0 : timing.skip();
}

auto Application::fps() const -> float { return timing.stats.work_fps; }

auto Application::begin(bool clear) -> void {
  if (clear) api.clear_render_target();
  graphics.view = api.projection().view();
}

auto Application::end(bool snapshot, bool display, engine::platform::DisplaySlot const* projection) -> void {
  if (graphics.target) return;
  if (snapshot) {
    auto const n    = engine::platform::desktop::local_time();
    auto       name = std::format(
      "screenshot-{:04}{:02}{:02}-{:02}{:02}{:02}-{:03}.bmp",
      n.year,
      n.month,
      n.day,
      n.hour,
      n.minute,
      n.second,
      n.millisecond
    );
    if (!capture(graphics.canvas, PathProperty::module_directory() + name)) warn("Screenshot failed");
  }
  if (!projection) {
    if (!graphics.finish(display)) recover();
    return;
  }
  auto project = [&] { show_extra(*projection); };
  if (!graphics.finish(display, project)) recover();
}

auto Application::recover() -> void {
  api.target.reset();
  graphics.reset_targets();
  textures.invalidate();
  ++graphics.recoveries;
  if (!graphics.start()) return;
  shaders_pending = true;
  warm_shaders();
  if (!textures.restore(graphics)) journal.report("Texture restore failed");
  graphics.reset_state(api.projection().view());
}

auto Application::resize(unsigned w, unsigned h, float dpi, bool refresh) -> void {
  if (dpi > 0) graphics.dpi = dpi;
  if (!w || !h) return;
  graphics.resize(w, h, refresh);
  if (graphics.failed) recover();
}

auto Application::capture(
  gfx::RenderTargetHandle    handle,
  std::string const&         path,
  std::optional<gfx::Region> rect,
  bool                       report,
  int                        format
) -> bool {
  std::string summary;
  auto        ok = graphics.capture_frame(
    {.handle = handle, .path = path, .rect = rect, .report = report ? &summary : nullptr, .format = format},
    [](rt::GraphicsHost::CapturePhase phase, auto action) {
    telemetry::Part part(
      phase == rt::GraphicsHost::CapturePhase::read ? telemetry::Profile::readback : telemetry::Profile::write_bmp
    );
    return action();
  }
  );
  if (!summary.empty()) output(summary);
  return ok;
}
