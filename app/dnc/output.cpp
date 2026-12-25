module dnc.app;
import std;
import dnc.app.platform;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;

bool Application::start_audio() {
  rt::SoundEvents events;
  events.lifetime = lifetime;
  events.order.emplace([](bool local) { telemetry::Order::mark(telemetry::Order::sound, local); });
  events.failure.emplace([](auto const& path, int code) {
    auto wide_path = engine::text::from_utf8(path).value_or(std::wstring{});
    journal.write(
      std::format(L"Audio play failed (error={}): {}", code, PathProperty::reduce_module_directory(wide_path)),
      Level::error
    );
  });
  bool trace_audio = headless && telemetry::enabled(L"DNC_AUDIO_TRACE");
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

void Application::update_audio() {
  if (!sounds->update(headless)) journal.write(L"Audio clock error", Level::error);
  auto status = core.context.audio.output_status();
  if (status.hresult != last_error) {
    last_error = status.hresult;
    warn(
      std::format(
        L"XAudio2 HRESULT=0x{:08X}, silent={:d}",
        static_cast<unsigned>(last_error),
        status.mode == engine::audio::audio_output_mode::silent_virtual_clock
      )
    );
  }
}

auto Application::voices() const -> std::pair<std::uint64_t, std::uint64_t> {
  auto status = core.context.audio.output_status();
  return {status.voices_created, status.voices_played};
}

void Application::reset_input() {
  core.input.reset_mouse();
  core.input.reset_keyboard();
  input.mouse = {};
  input.keys  = {};
  input.reset_pads();
}

void Application::reset_keys() {
  bindings.clear();
  for (int i = 0; i <= game::Services::KEY_PAUSE; ++i)
    if (auto* v = config.key(i)) bindings.emplace(i, *v);
}

void Application::clear_keys() {
  reset_input();
  for (auto& v: bindings) v.second.set_key_state(0);
}

void Application::update_input() {
  input.update();
  for (auto& [id, v]: bindings) {
    auto state = input.key(v.get_key_code());
    v.set_key_state(state ? state : input.pad({v.get_pad_index(), v.get_pad_button()}));
  }
}

int Application::key(int id) const {
  auto it = bindings.find(id);
  return it == bindings.end() ? 0 : it->second.get_key_state();
}

bool Application::skip() const { return automatic ? !timing.critical && timing.automatic > 0 : timing.skip(); }

float Application::fps() const { return automatic ? timing.stats.work_fps : timing.stats.render_fps; }

void Application::begin(bool clear) {
  if (clear) api.clear_render_target();
  graphics.view = api.projection().view();
}

void Application::end(bool snapshot, bool display) {
  if (graphics.target) return;
  if (snapshot) {
    auto const n    = desktop::local_time();
    auto       name = std::format(
      L"screenshot-{:04}{:02}{:02}-{:02}{:02}{:02}-{:03}.bmp",
      n.year,
      n.month,
      n.day,
      n.hour,
      n.minute,
      n.second,
      n.millisecond
    );
    if (!capture(graphics.canvas, PathProperty::get_module_directory() + name)) warn(L"Screenshot failed");
  }
  if (!graphics.finish(display)) recover();
}

void Application::recover() {
  api.target.reset();
  graphics.reset_targets();
  textures.invalidate();
  ++graphics.recoveries;
  if (!graphics.start()) return;
  shaders_pending = true;
  warm_shaders();
  if (!textures.restore(graphics)) journal.report(L"Texture restore failed");
  graphics.reset_state(api.projection().view());
}

void Application::resize(unsigned w, unsigned h, float dpi, bool refresh) {
  if (dpi > 0) graphics.dpi = dpi;
  if (!w || !h) return;
  graphics.resize(w, h, refresh);
  if (graphics.failed) recover();
}

bool Application::capture(
  gfx::RenderTargetHandle    handle,
  std::wstring const&        path,
  std::optional<gfx::Region> rect,
  bool                       report
) {
  std::string summary;
  auto        ok = graphics.capture_frame(
    {handle, path, rect, report ? &summary : nullptr}, [](rt::GraphicsHost::CapturePhase phase, auto action) {
    telemetry::Part part(
      phase == rt::GraphicsHost::CapturePhase::read ? telemetry::Profile::readback : telemetry::Profile::write_bmp
    );
    return action();
  }
  );
  if (!summary.empty()) output(summary);
  return ok;
}
