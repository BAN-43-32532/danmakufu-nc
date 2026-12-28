export module dnc.app;
import dnc.app.diagnostic;
import dnc.engine.platform.desktop;
import dnc.vendor.sdl;
import dnc.engine.stg.game;
import std;
import dnc.engine.session.presentation;
import dnc.engine.session;
import dnc.engine.platform;
import dnc.engine.core.config;
import dnc.engine.script.dialect;
import dnc.engine.asset.unicode;
import dnc.engine.core.runtime;
import dnc.engine.core.utility;
import dnc.engine.session.render_session;
import dnc.engine.session.vfs_host;
import dnc.engine.session.input;
import dnc.engine.audio.sound;
import dnc.engine.core.math;
import dnc.engine.asset.image;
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
using engine::platform::desktop::output;
struct PrecompileOptions {
  bool both{}, progress{};
  std::string_view codepage{}, game_mode{}, multiline{};
};
bool precompile(std::string_view input, PrecompileOptions options);
using Level = engine::log::Level;

export struct Journal {
  engine::log::FileLog* sink{};
  std::mutex            gate;
  std::string          problem;
  std::string          active_log_path;
  [[nodiscard]] auto    dialog_log_path() const -> std::string;
  bool                  headless{};
  SDL_Window* window{};
  void                  write(std::string const&, Level = Level::info, bool script = false) const;
  void                  report(std::string const&);
  std::string          take();
  bool                  dialog(std::string const&);
};

export extern Journal journal;

inline void warn(std::string const& s) { journal.write(s, Level::warn); }

export bool mount(
  rt::VfsHost&,
  std::string const&,
  std::uint64_t* epoch  = nullptr,
  std::uint64_t  offset = 0
);
export rt::ClientServices client_services(rt::VfsHost&, engine::script::DialectProfile profile = {});

struct Menu;

export struct Application {
  void                                                                dump_projected_layers(std::string const&);
  unsigned                                                            task_count() const;
  engine::session::EngineCore&                                        core;
  Configuration&                                                      config;
  engine::platform::SingleInstance                                    instance;
  std::string                                                         instance_directory;
  rt::VfsHost                                                         files{PathProperty::module_directory()};
  rt::FrameControl                                                    timing;
  rt::SlowObservers<std::weak_ptr<game::PseudoSlowInformation>>       clocks;
  int                                                                 fast_key = 29;
  bool                                                                automatic{}, running{};
  rt::InputHost                                                       input;
  std::map<int, engine::input::VirtualKey>                            bindings;
  rt::GraphicsHost                                                    graphics;
  rt::TextureCatalog                                                  textures;
  engine::shader::ShaderRegistry                                      programs;
  std::map<std::string, std::shared_ptr<engine::preload::GpuEffect>> effects;
  std::mutex                                                          shader_gate;
  std::thread::id const                                               render_thread{std::this_thread::get_id()};
  std::atomic_bool                                                    shaders_pending{};
  void                                                                warm_shaders();
  rt::MeshCatalog                                                     meshes;
  rt::TextHost                                                        glyphs;

  std::map<std::string, engine::platform::desktop::Font> fonts;
  std::unique_ptr<rt::SoundCatalog>     sounds;
  long                                  last_error{};
  bool                                  lifetime = telemetry::enabled("DNC_AUDIO_LIFETIME");
  game::Services                        api;
  game::SessionScope                    scope{api};
  game::Counters                        counters;
  game::Trace                           trace;
  std::optional<telemetry::Measure>     measure;
  std::shared_ptr<System>               system;

  std::unique_ptr<Menu> menu;
  void                  clear_menu() noexcept;
  bool                  package_only{};
  engine::session::Fade fade;
  void                  launch(
    std::shared_ptr<ScriptInformation> const&,
    std::shared_ptr<ScriptInformation> const&,
    std::shared_ptr<ReplayInformation> const&,
    bool
  );
  bool scene_pending{};
  bool fade_pending{};
  void transition();
  Application(engine::session::EngineCore&, Configuration&);
  ~Application();
  Application(Application const&)            = delete;
  Application(Application&&)                 = delete;
  Application& operator=(Application const&) = delete;
  Application& operator=(Application&&)      = delete;
  void         reset();
  void         work();
  void         paint_scene();
  void         render();
  bool         start(SDL_Window*);
  bool         iterate();
  bool         logic_step(bool final_step, unsigned steps);
  void         finish();
  void         reset_input();
  void         resume_timing();
  bool         stage_paused{};
  bool         invincible{};
  void         clear_keys();
  void         reset_keys();
  int          key(int) const;
  void         update_input();
  bool         skip() const;
  float        fps() const;
  void         begin(bool clear = true);
  void         end(bool snapshot = false, bool display = true);
  void         resize(unsigned, unsigned, float, bool refresh = false);
  void         recover();
  bool capture(
    gfx::RenderTargetHandle,
    std::string const&,
    std::optional<gfx::Region> rect   = {},
    bool                       report = false,
    int                        format = 0
  );
  bool start_audio();
  void update_audio();
  auto voices() const -> std::pair<std::uint64_t, std::uint64_t>;
  void connect();
  void connect_assets();
  rt::ImageBytes                              read(std::string const&, bool dimensions = false);
  rt::TextureRef                              image(std::string const&, engine::dx::ImageRequest);
  std::shared_ptr<engine::preload::GpuEffect> shader(std::string const&, std::string const* text = nullptr);
  engine::dx::TextGeometry layout(std::string const&, engine::text::LayoutOptions const&, unsigned depth = 0);
  bool                     install(std::string const&);
  SDL_Window* main_window{};
  bool                     screenshot{}, initial_screen{true};

  bool                                 sampling{};
  bool                                 pause_on_blur{true}, blur_paused{}, skip_key_enabled{true};
  int                                  pulse{};
  std::int64_t                         last_sample{};
  std::string                          default_window_title;
  std::int64_t                         last_update_time{}, last_render_time{};
  bool                                 headless = false, warp = false, dump_layers = false;
  int                                  warp_from{}, warp_scale{1};
  bool                                 sample_only{}, hold_shot{}, through_stages{};
  std::map<int, int>                   captures, stage_captures;
  double                               sync_display_hz{};
  engine::presentation::BackendRequest backend_request;
  float                                initial_dpi{1};
  std::string                         dump;
  gfx::PresentConfig                   present;
  gfx::sprite_filter                   sprite_filter{gfx::sprite_filter::linear};
  int                                  frames = 0, frame_limit = 300, exit_code = 1;
  engine::script::DialectProfile       dialect{};
  engine::presentation::GameMode       game_mode{engine::presentation::GameMode::automatic};
  std::optional<bool>                  replay_rng_ph3{};
  bool                                 live_stage{};
  std::vector<int>                     checkpoints;
  int                                  stage_seed{}, stage_limit = 0, max_shots = 0, sampled_frame = 0;
  std::uint64_t                        input_hash = 14695981039346656037ULL;
  std::uint32_t                        started    = 0;
  std::map<int, int>                   keys, stage_keys;
};

export namespace executor {
auto init(void** state, std::span<std::string_view const> args) -> SDL_AppResult;
auto event(void* state, SDL_Event* input) -> SDL_AppResult;
auto iterate(void* state) -> SDL_AppResult;
auto quit(void* state) -> void;
}  // namespace executor
