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

namespace chrono = std::chrono;

namespace game     = engine::stg::game;
namespace gfx      = engine::graphics;
namespace rt       = engine::runtime;
using PathProperty = engine::utility::PathProperty;
using engine::config::Configuration;
using engine::session::Step;
using engine::stg::ReplayInformation;
using engine::stg::ScriptInformation;
using System = game::StgSystemController;
auto release_step(engine::session::EngineCore&) -> Step;
auto claim(engine::session::EngineCore&, Step) -> bool;
using engine::platform::desktop::output;

struct PrecompileOptions {
  bool             both{}, progress{};
  std::string_view codepage{}, game_mode{}, multiline{};
};

auto precompile(std::string_view input, PrecompileOptions options) -> bool;
using Level = engine::log::Level;

export struct Journal {
  engine::log::FileLog* sink{};
  std::mutex            gate;
  std::string           problem;
  std::string           active_log_path;
  [[nodiscard]] auto    dialog_log_path() const -> std::string;
  bool                  suppress_dialog{};
  SDL_Window*           window{};
  auto                  write(std::string const&, Level = Level::info, bool script = false) const -> void;
  auto                  report(std::string const&) -> void;
  auto                  take() -> std::string;
  auto                  dialog(std::string const&) -> bool;
};

export extern Journal journal;

inline auto warn(std::string const& s) -> void { journal.write(s, Level::warn); }

export auto mount(rt::VfsHost&, std::string const&, std::uint64_t* epoch = nullptr, std::uint64_t offset = 0) -> bool;
export rt::ClientServices client_services(rt::VfsHost&, engine::script::DialectProfile profile = {});

struct Menu;

// Keep menu destruction in the implementation unit where Menu is complete.
struct MenuDeleter {
  auto operator()(Menu*) const noexcept -> void;
};

export struct Application {
  auto                                                               dump_projected_layers(std::string const&) -> void;
  auto                                                               task_count() const -> unsigned;
  engine::session::EngineCore&                                       core;
  Configuration&                                                     config;
  engine::platform::SingleInstance                                   instance;
  std::string                                                        instance_directory;
  rt::VfsHost                                                        files{PathProperty::module_directory()};
  rt::FrameControl                                                   timing;
  int                                                                fast_key = 29;
  bool                                                               automatic{}, running{};
  rt::InputHost                                                      input;
  std::map<int, engine::input::VirtualKey>                           bindings;
  rt::GraphicsHost                                                   graphics;
  rt::TextureCatalog                                                 textures;
  engine::shader::ShaderRegistry                                     programs;
  std::map<std::string, std::shared_ptr<engine::preload::GpuEffect>> effects;
  std::mutex                                                         shader_gate;
  std::thread::id const                                              render_thread{std::this_thread::get_id()};
  std::atomic_bool                                                   shaders_pending{};
  auto                                                               warm_shaders() -> void;
  rt::MeshCatalog                                                    meshes;
  rt::TextHost                                                       glyphs;

  std::mutex                               font_gate;
  engine::platform::desktop::FontFaceCache layout_faces;
  auto                                     resolve_layout_font(engine::text::FontStyle& font) -> void;

  engine::platform::desktop::Fonts                       font_context{engine::platform::desktop::layout_fonts()};
  std::map<std::string, engine::platform::desktop::Font> fonts;
  std::unique_ptr<rt::SoundCatalog>                      sounds;
  long                                                   last_error{};
  bool                                                   lifetime = telemetry::enabled("DNC_AUDIO_LIFETIME");
  game::Services                                         api;
  game::SessionScope                                     scope{api};
  game::Counters                                         counters;
  game::Trace                                            trace;
  std::optional<telemetry::Measure>                      measure;
  std::unique_ptr<System>                                system;
  bool                                                   package_only{};

  std::unique_ptr<Menu, MenuDeleter> menu;
  auto                               clear_menu() noexcept -> void;
  engine::session::Fade              fade;
  auto                               launch(
    std::shared_ptr<ScriptInformation const> const&,
    std::shared_ptr<ScriptInformation const> const&,
    ReplayInformation*,
    bool
  ) -> void;
  bool scene_pending{};
  bool fade_pending{};
  auto transition() -> void;
  Application(engine::session::EngineCore&, Configuration&);
  ~Application();
  Application(Application const&)                    = delete;
  Application(Application&&)                         = delete;
  auto operator=(Application const&) -> Application& = delete;
  auto operator=(Application&&) -> Application&      = delete;
  auto reset() -> void;
  auto work() -> void;
  auto paint_scene() -> void;
  auto render() -> void;
  auto start(SDL_Window*) -> bool;
  auto start_system() -> bool;
  enum class MotionProbe : std::uint8_t { off, repeat, smooth };
  MotionProbe motion_probe{};

  struct Coverage {
    std::uint64_t anchors{}, tracks{}, accepted{};
    double        distance{}, projected{};
    std::array<std::uint64_t, static_cast<std::size_t>(engine::session::DrawSnapshot::Reason::count)> reasons{};
  } coverage;

  auto                show_extra(engine::platform::DisplaySlot const& schedule) -> bool;
  auto                probe_motion() -> void;
  auto                iterate() -> bool;
  auto                logic_step(bool final_step, engine::platform::DisplaySlot const& schedule) -> bool;
  auto                finish() -> void;
  auto                reset_input() -> void;
  auto                resume_timing() -> void;
  bool                stage_paused{};
  bool                invincible{};
  auto                clear_keys() -> void;
  auto                reset_keys() -> void;
  auto                key(int) const -> int;
  auto                update_input() -> void;
  bool                experience{}, input_frozen{};
  chrono::nanoseconds sample_time{chrono::nanoseconds::max()};
  auto                freeze_input() -> void;
  auto                skip() const -> bool;
  auto                fps() const -> float;
  auto                begin(bool clear = true) -> void;
  auto end(bool snapshot = false, bool display = true, engine::platform::DisplaySlot const* projection = nullptr)
    -> void;
  auto resize(unsigned, unsigned, float, bool refresh = false) -> void;
  auto recover() -> void;
  auto capture(
    gfx::RenderTargetHandle,
    std::string const&,
    std::optional<gfx::Region> rect   = {},
    bool                       report = false,
    int                        format = 0
  ) -> bool;
  auto start_audio() -> bool;
  auto update_audio() -> void;
  auto connect() -> void;
  auto connect_assets() -> void;
  auto read(std::string const&, bool dimensions = false) -> rt::ImageBytes;
  auto image(std::string const&, engine::dx::ImageRequest) -> rt::TextureRef;
  auto shader(std::string const&, std::string const* text = nullptr) -> std::shared_ptr<engine::preload::GpuEffect>;
  auto layout(std::string const&, engine::text::LayoutOptions const&, unsigned depth = 0) -> engine::dx::TextGeometry;
  auto install(std::string const&) -> bool;
  SDL_Window* main_window{};
  bool        screenshot{}, initial_screen{true};

  struct StageAssets;
  std::shared_ptr<StageAssets>           stage_assets;
  auto                                   connect_preload() -> void;
  auto                                   flush_manifest() -> void;
  bool                                   loading_bench{};
  chrono::steady_clock::time_point       last_loading{};
  bool                                   sampling{};
  bool                                   pause_on_blur{true}, blur_paused{}, skip_key_enabled{true};
  bool                                   socd_last_input{};
  engine::input::SocdResolver            socd_resolver{};
  int                                    pulse{};
  std::int64_t                           last_sample{};
  std::string                            default_window_title;
  std::int64_t                           last_update_time{}, last_render_time{};
  bool                                   headless = false, warp = false, dump_layers = false;
  int                                    warp_from{}, warp_scale{1};
  bool                                   sample_only{}, hold_shot{}, through_stages{}, stage_reported{};
  std::map<int, int>                     captures, stage_captures;
  double                                 sync_display_hz{};
  engine::presentation::BackendRequest   backend_request;
  float                                  initial_dpi{1};
  std::string                            dump;
  gfx::PresentConfig                     present;
  gfx::sprite_filter                     sprite_filter{gfx::sprite_filter::linear};
  int                                    frames = 0, frame_limit = 300, exit_code = 1;
  engine::script::DialectProfile         dialect{};
  engine::presentation::GameMode         game_mode{engine::presentation::GameMode::automatic};
  std::optional<engine::script::RngMode> replay_rng{};
  bool                                   live_stage{};
  std::vector<int>                       checkpoints;
  int                                    stage_seed{}, stage_limit = 0, max_shots = 0, sampled_frame = 0;
  std::uint64_t                          input_hash = 14695981039346656037ULL;
  std::uint32_t                          started    = 0;
  std::map<int, int>                     keys, stage_keys;
};

Application::Application(engine::session::EngineCore& owner, Configuration& settings):
  core{owner},
  config{settings},
  graphics{[] {
    engine::session::RenderHooks hooks;
    hooks.failure.emplace([](std::string const& message) { journal.report(message); });
    hooks.message.emplace([](std::string const& message, bool warning) {
      journal.write(message, warning ? Level::warn : Level::info);
    });
    hooks.submitted.emplace([](std::size_t passes) { telemetry::Order::mark(telemetry::Order::submit, passes); });
    hooks.profiling.emplace([] { return telemetry::Profile::get() != nullptr; });
    hooks.render_drill  = telemetry::enabled("DNC_RENDER_DRILL");
    hooks.profile_probe = telemetry::enabled("DNC_PROFILE_PROBE");
    return hooks;
  }()},
  textures{engine::Callback<void(std::string const&)>{[](std::string const& name) {
    journal.write("TextureManager: Texture released. [" + PathProperty::reduce_module_directory(name) + "]");
  }}} {}

export namespace executor {
auto init(void** state, std::span<std::string_view const> args) -> SDL_AppResult;
auto event(void* state, SDL_Event* input) -> SDL_AppResult;
auto iterate(void* state) -> SDL_AppResult;
auto quit(void* state) -> void;
}  // namespace executor
