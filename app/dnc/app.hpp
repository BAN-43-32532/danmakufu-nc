#pragma once
#include <cstddef>
#include <windows.h>

// The common controls require the Win32 type declarations above.
#include <commctrl.h>
#include <mmsystem.h>

#include "diagnostics.hpp"
#include "resource.h"
import std;
import dnc.engine.session;
import dnc.engine.core.config;
import dnc.engine.assets.unicode;
import dnc.engine.core.runtime;
import dnc.engine.core.utility;
import dnc.engine.session.render_session;
import dnc.engine.session.vfs_host;
import dnc.engine.session.input;
import dnc.engine.audio.sound;
import dnc.engine.core.math;
import dnc.engine.assets.image;
import dnc.engine.core.vfs;
import dnc.engine.simd;

namespace game     = engine::stg::game;
namespace gfx      = engine::graphics;
namespace rt       = engine::runtime;
using PathProperty = engine::utility::PathProperty;
using engine::config::Configuration;
using engine::session::Step;
using engine::stg::ReplayInformation;
using engine::stg::ScriptInformation;
using System = game::StgSystemController;
Step release_step(engine::session::EngineCore&);
bool claim(engine::session::EngineCore&, Step);
void output(std::string_view);
using Level = engine::log::Level;

struct Journal {
  engine::log::FileLog* sink{};
  std::mutex            gate;
  std::wstring          problem;
  bool                  headless{};
  HWND                  window{};
  void                  write(std::wstring const&, Level = Level::info, bool script = false) const;
  void                  report(std::wstring const&);
  std::wstring          take();
  bool                  dialog(std::wstring const&);
};

extern Journal journal;

inline void warn(std::wstring const& s) { journal.write(s, Level::warn); }

bool               mount(rt::VfsHost&, std::wstring const&, std::uint64_t* epoch = nullptr);
rt::ClientServices client_services(rt::VfsHost&);

struct Application {
  void                                                                dump_projected_layers(std::wstring const&);
  unsigned                                                            task_count() const;
  engine::session::EngineCore&                                        core;
  Configuration&                                                      config;
  rt::VfsHost                                                         files{PathProperty::GetModuleDirectory()};
  rt::FrameControl                                                    timing;
  rt::SlowObservers<std::weak_ptr<game::PseudoSlowInformation>>       clocks;
  int                                                                 fast_key = 29;
  bool                                                                automatic{}, running{};
  rt::InputHost                                                       input;
  std::map<int, engine::input::VirtualKey>                            bindings;
  rt::GraphicsHost                                                    graphics;
  rt::TextureCatalog                                                  textures;
  engine::shader::ShaderRegistry                                      programs;
  std::map<std::wstring, std::shared_ptr<engine::preload::GpuEffect>> effects;
  std::mutex                                                          shader_gate;
  rt::MeshCatalog                                                     meshes;
  rt::TextHost                                                        glyphs;

  struct RemoveFont {
    void operator()(void* h) const noexcept { RemoveFontMemResourceEx(h); }
  };

  std::map<std::wstring, std::unique_ptr<void, RemoveFont>> fonts;
  std::unique_ptr<rt::SoundCatalog>                         sounds;
  long                                                      last_error{};
  bool                                                      lifetime = telemetry::enabled(L"DNH_AUDIO_LIFETIME");
  game::Services                                            api;
  game::SessionScope                                        scope{api};
  game::Counters                                            counters;
  game::Trace                                               trace;
  std::optional<telemetry::Measure>                         measure;
  std::shared_ptr<System>                                   system;

  struct MenuDeleter {
    void operator()(struct Menu*) const noexcept;
  };
  std::unique_ptr<struct Menu, MenuDeleter> menu;
  bool                                      package_only{};
  engine::session::Fade                     fade;
  void                                      launch(
    std::shared_ptr<ScriptInformation> const&,
    std::shared_ptr<ScriptInformation> const&,
    std::shared_ptr<ReplayInformation> const&,
    bool
  );
  bool scene_pending{};
  void transition();
  Application(engine::session::EngineCore&, Configuration&);
  ~Application();
  Application(Application const&)            = delete;
  Application(Application&&)                 = delete;
  Application& operator=(Application const&) = delete;
  Application& operator=(Application&&)      = delete;
  void         reset();
  void         work();
  void         render();
  bool         start(HWND);
  bool         iterate();
  void         finish();
  void         reset_input();
  void         clear_keys();
  void         reset_keys();
  int          key(int) const;
  void         update_input();
  bool         skip() const;
  float        fps() const;
  void         begin(bool clear = true);
  void         end(bool snapshot = false, bool display = true);
  void         resize(unsigned, unsigned, float);
  void         recover();
  bool capture(gfx::RenderTargetHandle, std::wstring const&, std::optional<gfx::Region> rect = {}, bool report = false);
  bool start_audio();
  void update_audio();
  auto voices() const -> std::pair<std::uint64_t, std::uint64_t>;
  void connect();
  void connect_assets();
  rt::ImageBytes                              read(std::wstring const&, bool dimensions = false);
  rt::TextureRef                              image(std::wstring const&, engine::dx::ImageRequest);
  std::shared_ptr<engine::preload::GpuEffect> shader(std::wstring const&, std::string const* text = nullptr);
  engine::dx::TextGeometry layout(std::wstring const&, engine::text::LayoutOptions const&, unsigned depth = 0);
  bool                     install(std::wstring const&);
  HWND                     main_window{};
  bool                     screenshot{}, initial_screen{true};

  bool                                 sampling{};
  int                                  pulse{};
  std::int64_t                         last_sample{};
  bool                                 headless = false, warp = false, dump_layers = false;
  int                                  warp_from{}, warp_scale{1};
  bool                                 sample_only{}, hold_shot{};
  std::map<int, int>                   captures, stage_captures;
  double                               sync_display_hz{};
  engine::presentation::BackendRequest backend_request;
  float                                initial_dpi{1};
  std::wstring                         dump;
  gfx::PresentConfig                   present;
  gfx::sprite_filter                   sprite_filter{gfx::sprite_filter::linear};
  int                                  frames = 0, frame_limit = 300, exit_code = 1;
  bool                                 live_stage{};
  std::vector<int>                     checkpoints;
  int                                  stage_seed{}, stage_limit = 0, max_shots = 0, sampled_frame = 0;
  std::uint64_t                        input_hash = 14695981039346656037ULL;
  DWORD                                started    = 0;
  std::map<int, int>                   keys;
};
