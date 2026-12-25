import std;
import dnc.vendor.sdl;
import dnc.vendor.imgui;
import dnc.engine.core.type;
import dnc.engine.core.vfs;
import dnc.engine.platform;
import dnc.engine.graphics.imgui_host;
import dnc.engine.core.config;
import dnc.engine.asset.unicode;
import dnc.engine.session.presentation;
import dnc.archive.cli;
import dnc.archive.platform;
import dnc.archive.view;

static_assert(sizeof(void*) == 8);

namespace archive_app {
namespace {
namespace model = engine::config_ui;
namespace gfx   = engine::graphics;
using Backends  = gfx::BackendList<gfx::D3d12Backend, gfx::D3d11Backend, gfx::VulkanBackend>;

auto window_scale(SDL_Window* window) -> float { return std::max(1.f, SDL_GetWindowDisplayScale(window)); }

auto size_window(SDL_Window* window, float dpi, bool initial) -> bool {
  auto const density = SDL_GetWindowPixelDensity(window);
  auto const ratio   = dpi / (density > 0 ? density : 1.f);
  int        max_w = std::numeric_limits<int>::max(), max_h = std::numeric_limits<int>::max();
  SDL_Rect   usable{};
  if (auto display = SDL_GetDisplayForWindow(window); display && SDL_GetDisplayUsableBounds(display, &usable)) {
    int top{}, left{}, bottom{}, right{};
    SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
    max_w = std::max(1, usable.w - left - right);
    max_h = std::max(1, usable.h - top - bottom);
  }
  auto const min_w = std::clamp(static_cast<int>(600 * ratio), 1, max_w);
  auto const min_h = std::clamp(static_cast<int>(420 * ratio), 1, max_h);
  if (!SDL_SetWindowMinimumSize(window, min_w, min_h)) return false;
  int w{}, h{};
  if (!SDL_GetWindowSize(window, &w, &h)) return false;
  auto const target_w = std::clamp(initial ? static_cast<int>(720 * ratio) : w, min_w, max_w);
  auto const target_h = std::clamp(initial ? static_cast<int>(520 * ratio) : h, min_h, max_h);
  return (w == target_w && h == target_h) || SDL_SetWindowSize(window, target_w, target_h);
}

auto wake() -> void {
  SDL_Event event{};
  event.type = SDL_EVENT_USER;
  SDL_PushEvent(&event);
}

struct Mailbox {
  std::mutex                               mutex;
  std::optional<std::vector<std::string>> paths;
  bool                                     error{};
  arc::Progress                            progress;
  labels::Id                               result{labels::ready};
};

// SDL may return dialog results on another thread, including during shutdown.
auto receive(void* context, char const* const* files, int) -> void {
  std::unique_ptr<std::shared_ptr<Mailbox>> owner(static_cast<std::shared_ptr<Mailbox>*>(context));
  auto&                                     box = **owner;
  {
    std::scoped_lock lock(box.mutex);
    box.paths.emplace();
    box.error = !files;
    if (files)
      for (; *files; ++files) {
        if (engine::text::from_utf8(*files)) box.paths->emplace_back(*files);
        else box.error = true;
      }
  }
  wake();
}

struct Session {
  engine::config::Configuration const& config;
  View                                 view;
  SDL_Window*                          window;
  void*                                handle;
  engine::presentation::Output         output;
  engine::imgui::Host                  host;
  engine::imgui::Stats                 stats;
  int                                  width{}, height{}, dirty{2};
  bool                                 quit{}, focused{}, text_input_active{}, iterating{};
  labels::Id                           pending{labels::ready};
  std::vector<std::string>            dropped;
  std::shared_ptr<Mailbox>             box{new Mailbox};
  std::jthread                         worker;

  Session(engine::config::Configuration const& cfg, SDL_Window* target):
    config(cfg),
    window(target),
    handle(SDL_GetPointerProperty(SDL_GetWindowProperties(target), sdl::prop_window_win32_hwnd_pointer, nullptr)) {
    auto const& lang = config.graphics.at("ui_language");
    view.language    = lang == "zh-CN" ? 1uz : lang == "ja" ? 2uz : 0uz;
  }

  ~Session() {
    if (text_input_active) SDL_StopTextInput(window);
  }

  auto style() -> void {
    auto mode =
      model::resolve_theme(SDL_GetSystemTheme(), engine::platform::high_contrast(), config.graphics.at("ui_theme"));
    engine::platform::title_bar(handle, mode != model::ThemeMode::light);
    view.scale   = window_scale(window);
    view.palette = model::palette_for(mode);
    engine::imgui::apply_theme(mode, view.scale);
    size_window(window, view.scale, false);
  }

  auto initialize() -> bool {
    if (!handle || !SDL_GetWindowSizeInPixels(window, &width, &height) || width <= 0 || height <= 0) return false;
    set_icons(handle);
    gfx::DeviceConfig device{
      .native_window = handle, .width = static_cast<unsigned>(width), .height = static_cast<unsigned>(height)
    };
    device.prewarm = false;
    device.hdr     = gfx::hdr_mode::off;
    device.gpu     = engine::presentation::make_backend_request(config.graphics, {}).gpu;
    auto attempt =
      [&]<class Backend>(std::type_identity<Backend>, gfx::DeviceConfig const& selected) -> engine::status {
      auto renderer = std::make_unique<gfx::Renderer<Backend>>();
      auto status   = renderer->initialize(selected);
      if (status) output.install(std::move(renderer));
      return status;
    };
    auto const& backend = config.graphics.at("backend");
    if (!Backends::start(backend, device, attempt) && (backend == "auto" || !Backends::start("auto", device, attempt)))
      return false;

    // SDL drives live resize from a Win32 modal timer. Waiting inside AppIterate
    // pumps that same timer recursively until the thread runs out of stack.
    if (!SDL_SetHintWithPriority(sdl::hint_main_callback_rate, "waitevent", SDL_HINT_OVERRIDE)) return false;
    gui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    style();
    return SDL_SetWindowTitle(window, view.label(labels::title));
  }

  auto sync_text() -> void {
    bool want = focused && gui::GetIO().WantTextInput;
    if (want != text_input_active && (want ? SDL_StartTextInput(window) : SDL_StopTextInput(window)))
      text_input_active = want;
  }

  auto start(labels::Id action, std::string destination = {}) -> void {
    bool  pack    = action == labels::start;
    bool  verify  = action == labels::verify;
    auto& state   = view.model;
    auto  inputs  = pack ? state.selected_inputs() : std::vector<arc::PackInput>{};
    auto  indices = action == labels::unpack_selected ? state.selected_indices() : std::vector<std::size_t>{};
    if (action == labels::unpack_selected && indices.empty()) return;
    view.busy     = true;
    view.status   = pack ? labels::packing : verify ? labels::verifying : labels::unpacking;
    view.progress = {};
    {
      std::scoped_lock lock(box->mutex);
      box->progress = {};
      box->result   = labels::ready;
    }
    worker = std::jthread([mail = box,
                           pack,
                           verify,
                           inputs  = std::move(inputs),
                           indices = std::move(indices),
                           target  = std::move(destination),
                           options = state.options,
                           path    = state.archive_path](std::stop_token stop) {
      auto next   = std::chrono::steady_clock::now();
      auto notify = [&](arc::Progress const& progress) {
        auto now = std::chrono::steady_clock::now();
        if (now < next && progress.completed_items != progress.total_items) return;
        next = now + std::chrono::milliseconds(40);
        {
          std::scoped_lock lock(mail->mutex);
          mail->progress = progress;
        }
        wake();
      };
      auto ok = pack   ? arc::pack(target, inputs, options, stop, notify).has_value()
              : verify ? arc::verify(path, arc::Format::auto_detect, 0, stop, notify).has_value()
                       : arc::unpack(path, target, indices, {}, stop, notify).has_value();
      {
        std::scoped_lock lock(mail->mutex);
        mail->result = ok                    ? (pack     ? labels::created
                                                : verify ? labels::verified
                                                         : labels::unpacked)
                     : stop.stop_requested() ? labels::cancelled
                                             : labels::failed;
      }
      wake();
    });
  }

  auto command(labels::Id action) -> void {
    if (action == labels::ready) return;
    dirty = 2;
    if (action == labels::cancel) {
      worker.request_stop();
      return;
    }
    if (action == labels::verify) {
      start(action);
      return;
    }
    pending                                       = action;
    view.dialog                                   = true;
    auto                                  context = new std::shared_ptr<Mailbox>(box);
    static constexpr SDL_DialogFileFilter dat{"*.dat", "dat"};
    if (action == labels::start) SDL_ShowSaveFileDialog(receive, context, window, &dat, 1, nullptr);
    else if (action == labels::open) SDL_ShowOpenFileDialog(receive, context, window, &dat, 1, nullptr, false);
    else if (action == labels::add_files) SDL_ShowOpenFileDialog(receive, context, window, nullptr, 0, nullptr, true);
    else SDL_ShowOpenFolderDialog(receive, context, window, nullptr, false);
  }

  auto load(std::span<std::string const> paths) -> void {
    if (!view.model.drop(paths)) view.status = view.model.browsing ? labels::invalid_archive : labels::failed;
    else {
      view.status = labels::ready;
      if (view.model.browsing) view.query.fill('\0');
    }
    dirty = 2;
  }

  auto poll() -> void {
    std::optional<std::vector<std::string>> reply;
    bool                                     error{};
    {
      std::scoped_lock lock(box->mutex);
      if (view.busy) {
        view.progress = box->progress;
        dirty         = std::max(dirty, 1);
        if (box->result != labels::ready) {
          view.status = box->result;
          view.busy   = false;
          dirty       = 2;
        }
      }
      reply = std::exchange(box->paths, std::nullopt);
      error = box->error;
    }
    if (!reply) return;
    view.dialog = false;
    dirty       = 2;
    if (error) view.status = labels::failed;
    else if (reply->empty()) view.status = labels::cancelled;
    else if (pending == labels::start || pending == labels::unpack_all || pending == labels::unpack_selected) {
      auto& path = reply->front();
      if (pending == labels::start && !std::filesystem::path(engine::io::native_path(path)).has_extension()) path += ".dat";
      start(pending, std::move(path));
    } else load(*reply);
  }

  auto consume(SDL_Event const& event) -> void {
    switch (event.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
      quit = true;
      worker.request_stop();
      return;
    case SDL_EVENT_DROP_BEGIN: dropped.clear(); return;
    case SDL_EVENT_DROP_FILE:
      if (event.drop.data && !view.dialog && !view.busy)
        if (engine::text::from_utf8(event.drop.data)) dropped.emplace_back(event.drop.data);
      return;
    case SDL_EVENT_DROP_COMPLETE:
      if (!dropped.empty() && !view.dialog && !view.busy) load(dropped);
      dropped.clear();
      return;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      focused = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
      sync_text();
      break;
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED      :
    case SDL_EVENT_WINDOW_HDR_STATE_CHANGED    :
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_SYSTEM_THEME_CHANGED:
      width = 0;
      style();
      break;
    case SDL_EVENT_MOUSE_MOTION      :
    case SDL_EVENT_WINDOW_EXPOSED    :
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_MOUSE_WHEEL:
      host.event(event);
      dirty = std::max(dirty, 1);
      return;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_KEY_UP                   :
    case SDL_EVENT_KEY_DOWN                 :
    case SDL_EVENT_TEXT_INPUT               :
    case SDL_EVENT_MOUSE_BUTTON_UP          :
    case SDL_EVENT_MOUSE_BUTTON_DOWN        : break;
    default                                 : return;
    }
    host.event(event);
    dirty = 2;
  }

  auto iterate() -> SDL_AppResult {
    poll();
    if (dirty) {
      --dirty;
      if (!draw()) return SDL_APP_FAILURE;
      if (dirty) wake();
    }
    return quit ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
  }

  auto draw() -> bool {
    int w{}, h{};
    if (!SDL_GetWindowSizeInPixels(window, &w, &h)) return false;
    if (w <= 0 || h <= 0 || (SDL_GetWindowFlags(window) & sdl::window_minimized)) return true;
    if (w != width || h != height) {
      if (!output.visit([&](auto& renderer) {
        return renderer.resize(static_cast<unsigned>(w), static_cast<unsigned>(h));
      }))
        return false;
      width  = w;
      height = h;
    }

    host.begin({w, h, SDL_GetWindowPixelDensity(window)});
    auto lang   = view.language;
    auto action = view.draw();
    if (!host.submit(output, stats) || !output.present()) return false;
    if (view.language != lang && !SDL_SetWindowTitle(window, view.label(labels::title))) return false;
    sync_text();
    command(action);
    return true;
  }
};

struct Application {
  explicit Application(std::string root): config(root), instance_directory(std::move(root)) {}

  engine::config::Configuration                             config;
  std::string                                               instance_directory;
  engine::platform::SingleInstance                          instance;
  std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window{nullptr, SDL_DestroyWindow};
  std::optional<Session>                                    session;

  auto start() -> bool {
    SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
    if (!SDL_Init(sdl::init_video)) return false;
    window.reset(SDL_CreateWindow(
      "Danmakufu: New Classic", 720, 520, sdl::window_hidden | sdl::window_high_pixel_density | sdl::window_resizable
    ));
    if (!window || !size_window(window.get(), window_scale(window.get()), true)) return false;
    SDL_SetWindowPosition(window.get(), sdl::windowpos_centered, sdl::windowpos_centered);
    auto& ui = session.emplace(config, window.get());
    // Count the hidden first frame towards the same two-frame layout budget.
    if (!ui.initialize() || ui.iterate() != SDL_APP_CONTINUE || !SDL_ShowWindow(window.get())) return false;
    if (instance.locked()) instance.publish_window(window.get());
    return true;
  }
};

// SDL borrows the session until AppQuit, including partial initialization failures.
std::optional<Application> application;
}  // namespace
}  // namespace archive_app

extern "C" SDL_AppResult SDL_AppInit(void** state, int argc, char** argv) {
  auto arguments = engine::platform::normalize_arguments(argc, argv);
  std::vector<std::string_view> filtered;
  if (!arguments.empty()) filtered.push_back(arguments.front());
  bool allow_multiple{};
  for (auto argument: std::span<std::string_view const>{arguments}.subspan(std::min<std::size_t>(1, arguments.size()))) {
    if (argument == "--allow-multiple") allow_multiple = true;
    else filtered.push_back(argument);
  }
  if (filtered.size() > 1) {
    int code = archive_app::cli(std::span<std::string_view const>{filtered}.subspan(1));
    if (code == 2) archive_app::invalid_arguments();
    return code ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
  }
  auto root = engine::vfs::module_path();
  root.resize(root.find_last_of("/\\") + 1);
  if (root.empty()) return SDL_APP_FAILURE;
  auto& app = archive_app::application.emplace(std::move(root));
  if (!allow_multiple && !app.instance.acquire("dnc_archive", app.instance_directory)) {
    [[maybe_unused]] auto activated = app.instance.activate_existing();
    archive_app::application.reset();
    return SDL_APP_SUCCESS;
  }
  if (!app.start()) return SDL_APP_FAILURE;
  *state = &*app.session;
  return SDL_APP_CONTINUE;
}

extern "C" SDL_AppResult SDL_AppEvent(void* state, SDL_Event* event) {
  if (!state) return SDL_APP_CONTINUE;
  auto& ui = *static_cast<archive_app::Session*>(state);
  ui.consume(*event);
  return ui.quit ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
}

extern "C" SDL_AppResult SDL_AppIterate(void* state) {
  if (!state) return SDL_APP_CONTINUE;
  auto& ui = *static_cast<archive_app::Session*>(state);
  if (std::exchange(ui.iterating, true)) return SDL_APP_CONTINUE;
  auto result  = ui.iterate();
  ui.iterating = false;
  return result;
}

extern "C" void SDL_AppQuit(void*, SDL_AppResult) { archive_app::application.reset(); }
