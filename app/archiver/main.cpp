import std;
import dnc.engine.graphics.backend;
import dnc.vendor.sdl;
import dnc.vendor.imgui;
import dnc.engine.core.type;
import dnc.engine.core.vfs;
import dnc.engine.platform;
import dnc.engine.graphics.imgui_host;
import dnc.engine.core.config;
import dnc.engine.asset.unicode;
import dnc.engine.session.presentation;
import dnc.archiver.cli;
import dnc.engine.platform.console;
import dnc.engine.platform.desktop;
import dnc.archiver.view;

static_assert(sizeof(void*) == 8);

namespace archiver_app {
namespace {
namespace model = engine::config_ui;
namespace gfx   = engine::graphics;
using Backends  = gfx::Backends;

auto window_scale(SDL_Window* window) -> float { return std::ranges::max(1.f, SDL_GetWindowDisplayScale(window)); }

auto size_window(SDL_Window* window, float dpi, bool initial) -> bool {
  auto const density = SDL_GetWindowPixelDensity(window);
  auto const ratio   = dpi / (density > 0 ? density : 1.f);
  int        max_w = std::numeric_limits<int>::max(), max_h = std::numeric_limits<int>::max();
  SDL_Rect   usable{};
  if (auto display = SDL_GetDisplayForWindow(window); display && SDL_GetDisplayUsableBounds(display, &usable)) {
    int top{}, left{}, bottom{}, right{};
    SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right);
    max_w = std::ranges::max(1, usable.w - left - right);
    max_h = std::ranges::max(1, usable.h - top - bottom);
  }
  auto const min_w = std::ranges::clamp(static_cast<int>(600 * ratio), 1, max_w);
  auto const min_h = std::ranges::clamp(static_cast<int>(420 * ratio), 1, max_h);
  if (!SDL_SetWindowMinimumSize(window, min_w, min_h)) return false;
  int w{}, h{};
  if (!SDL_GetWindowSize(window, &w, &h)) return false;
  auto const target_w = std::ranges::clamp(initial ? static_cast<int>(720 * ratio) : w, min_w, max_w);
  auto const target_h = std::ranges::clamp(initial ? static_cast<int>(520 * ratio) : h, min_h, max_h);
  return (w == target_w && h == target_h) || SDL_SetWindowSize(window, target_w, target_h);
}

auto wake() -> void {
  SDL_Event event{};
  event.type = SDL_EVENT_USER;
  SDL_PushEvent(&event);
}

struct Mailbox {
  std::mutex                   mutex;
  FolderIndex                  folder;
  arc::ArchiveSummary          archive;
  std::string                  retry_path;
  std::optional<engine::error> retry_error;
  std::string                  error_detail, output_path;
  arc::Progress                progress;
  labels::Id                   result{labels::ready};
};

struct DialogReply {
  std::vector<std::string> paths;
  bool                     error{};
};

// The session owns the slot until it quits. If the picker is still open then,
// ownership passes to the SDL callback, which never needs the session.
struct DialogCompletion {
  DialogReply      reply;
  std::atomic_flag finished{};
};

auto receive(void* context, char const* const* files, int) -> void {
  auto* slot  = static_cast<DialogCompletion*>(context);
  auto& reply = slot->reply;
  reply.error = !files;
  if (files)
    for (; *files; ++files) {
      if (engine::text::from_utf8(*files)) reply.paths.emplace_back(*files);
      else reply.error = true;
    }
  if (slot->finished.test_and_set(std::memory_order_acq_rel)) {
    std::unique_ptr<DialogCompletion> cleanup{slot};
    return;
  }
  wake();
}

struct Session {
  engine::config::Configuration const& config;
  View                                 view;
  SDL_Window*                          window;
  engine::presentation::Output         output;
  engine::imgui::Host                  host;
  engine::imgui::Stats                 stats;
  int                                  width{}, height{}, dirty{2};
  bool                                 quit{}, focused{}, text_input_active{}, iterating{};
  labels::Id                           pending{labels::ready};
  Inbox                                inbox;
  std::string                          recent_open, recent_save, recent_extract, default_location;
  std::vector<std::string>             dropped;
  std::unique_ptr<DialogCompletion>    dialog;
  Mailbox                              box;
  // Blocking archive and filesystem calls share a cancellable worker, joined before box is destroyed.
  std::jthread                         worker;

  Session(engine::config::Configuration const& cfg, SDL_Window* target): config(cfg), window(target) {
    auto const& lang = config.graphics.at("ui_language");
    view.language    = lang == "zh-CN" ? 1uz : lang == "ja" ? 2uz : 0uz;
  }

  ~Session() {
    if (dialog) {
      auto* pending_slot = dialog.release();
      if (pending_slot->finished.test_and_set(std::memory_order_acq_rel)) dialog.reset(pending_slot);
    }
    if (text_input_active) SDL_StopTextInput(window);
  }

  auto style() -> void {
    auto mode =
      model::resolve_theme(SDL_GetSystemTheme(), engine::platform::high_contrast(), config.graphics.at("ui_theme"));
    engine::platform::title_bar(window, mode != model::ThemeMode::light);
    view.scale   = window_scale(window);
    view.palette = model::palette_for(mode);
    engine::imgui::apply_theme(mode, view.scale);
    size_window(window, view.scale, false);
  }

  auto initialize() -> bool {
    if (!window || !SDL_GetWindowSizeInPixels(window, &width, &height) || width <= 0 || height <= 0) return false;
    engine::platform::set_window_icon(window, engine::platform::WindowIcon::archiver);
    gfx::DeviceConfig device{
      .window = window, .width = static_cast<unsigned>(width), .height = static_cast<unsigned>(height)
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
    bool  scanning = action == labels::scanning || action == labels::retry;
    bool  pack     = action == labels::start;
    bool  verify   = action == labels::verify;
    auto& state    = view.model;
    if (!pack && !scanning && !state.can_process()) return;
    if (action == labels::retry && state.retry_target().empty()) return;
    auto inputs  = pack ? state.selected_inputs() : std::vector<arc::PackInput>{};
    auto indices = action == labels::unpack_selected ? state.selected_indices() : std::vector<std::size_t>{};
    if (action == labels::unpack_one) {
      if (!view.single_entry || *view.single_entry >= state.names.size()) return;
      indices.push_back(*view.single_entry);
      view.single_entry.reset();
    }
    if (action == labels::unpack_selected && indices.empty()) return;
    view.reset_status();
    view.busy   = true;
    view.status = scanning ? labels::scanning : pack ? labels::packing : verify ? labels::verifying : labels::unpacking;
    view.progress = {};
    {
      std::scoped_lock lock{box.mutex};
      box.error_detail.clear();
      box.output_path.clear();
      box.progress = {};
      box.result   = labels::ready;
    }
    worker = std::jthread([mail     = &box,
                           language = view.language,
                           pack,
                           verify,
                           scanning,
                           retry      = action == labels::retry,
                           file_retry = action == labels::retry && !state.retry_folder(),
                           packages   = pack || scanning ? std::vector<Package>{} : state.package_selection(indices),
                           inputs     = std::move(inputs),
                           indices    = std::move(indices),
                           target     = std::move(destination),
                           options    = view.job_options(pack),
                           path       = state.archive_path](std::stop_token stop) mutable {
      auto next   = std::chrono::steady_clock::now();
      auto notify = [&](arc::Progress const& progress) {
        auto now = std::chrono::steady_clock::now();
        if (now < next && progress.completed_items != progress.total_items) return;
        next = now + std::chrono::milliseconds(40);
        {
          std::scoped_lock lock{mail->mutex};
          mail->progress = progress;
        }
        wake();
      };
      std::string         failed_entry;
      engine::status      result;
      FolderIndex         found;
      arc::ArchiveSummary summary;
      if (file_retry) {
        auto inspected = arc::inspect(target, arc::Format::auto_detect, options.key, options.read_offset);
        if (inspected) summary = std::move(*inspected);
        else result = std::unexpected(inspected.error());
      } else if (scanning) {
        auto index = scan_folder(target, options.key, stop, notify);
        if (!index) result = std::unexpected(index.error());
        else if (retry && index->packages.empty()) result = std::unexpected(engine::error::invalid_stream);
        else found = std::move(*index);
        if (!result) failed_entry = target;
      } else if (!packages.empty()) {
        result = process_folder(path, packages, target, options.key, stop, notify, failed_entry);
      } else if (pack) result = arc::pack(target, inputs, options, stop, notify);
      else if (verify) {
        auto report =
          arc::verify(path, arc::Format::auto_detect, 0, stop, notify, &failed_entry, options.key, options.read_offset);
        if (!report) result = std::unexpected(report.error());
      } else
        result = arc::unpack(
          {.archive = path, .directory = target},
          indices,
          {.key = options.key, .read_offset = options.read_offset},
          stop,
          notify
        );
      {
        std::scoped_lock lock{mail->mutex};
        if (scanning && stop.stop_requested()) mail->result = labels::cancelled;
        else if (file_retry || (retry && !result)) {
          mail->retry_path = std::move(target);
          if (!result) mail->retry_error = result.error();
          else mail->archive = std::move(summary);
          mail->result = labels::retry;
        } else if (!found.root.empty()) {
          mail->folder = std::move(found);
          mail->result = labels::scanning;
        } else if (result) {
          mail->result = pack ? labels::created : verify ? labels::verified : labels::unpacked;
          if (!verify) mail->output_path = target;
        } else if (result.error() == engine::error::cancelled || stop.stop_requested()) {
          mail->result = labels::cancelled;
        } else {
          mail->result        = labels::failed;
          auto const& context = !failed_entry.empty()                                   ? failed_entry
                              : (pack || result.error() == engine::error::write_failed) ? target
                                                                                        : path;
          mail->error_detail  = describe_error(result.error(), context, language);
        }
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
    if (action == labels::show_folder || action == labels::show_source) {
      auto const& path = action == labels::show_folder ? view.output_directory : view.folder_request;
      if (!engine::platform::desktop::open_folder(path)) {
        view.status       = labels::failed;
        view.error_detail = view.error_message(engine::error::platform_unavailable, path);
      }
      return;
    }
    view.reset_status();
    if (action == labels::retry) {
      start(action, view.model.retry_target());
      return;
    }
    if (action == labels::verify) {
      start(action);
      return;
    }
    pending                                                      = action;
    view.dialog                                                  = true;
    dialog                                                       = std::make_unique<DialogCompletion>();
    auto*                                                context = dialog.get();
    static constexpr std::array<SDL_DialogFileFilter, 2> filters{
      {{"*.dat", "dat"}, {"All Files", "*"}}
    };
    bool extract = action == labels::unpack_all || action == labels::unpack_selected || action == labels::unpack_one;
    if (action == labels::start) default_location = view.model.suggested_path(recent_save);
    else if (extract) default_location = recent_extract.empty() ? parent(view.model.archive_path) : recent_extract;
    else default_location = recent_open;
    auto location = default_location.empty() ? nullptr : default_location.c_str();
    if (action == labels::start) SDL_ShowSaveFileDialog(receive, context, window, filters.data(), 1, location);
    else if (action == labels::open)
      SDL_ShowOpenFileDialog(receive, context, window, filters.data(), 2, location, false);
    else if (action == labels::add_files) SDL_ShowOpenFileDialog(receive, context, window, nullptr, 0, location, true);
    else SDL_ShowOpenFolderDialog(receive, context, window, location, false);
  }

  static auto parent(std::string const& path) -> std::string {
    return path_text(fs::path{engine::io::native_path(path)}.parent_path());
  }

  auto load(std::span<std::string const> paths, bool launch) -> void {
    if (paths.empty()) return;
    recent_open = parent(paths.front());
    std::error_code ec;
    if (
      view.model.browsing
      && paths.size() == 1
      && fs::is_directory(engine::io::extended_path(engine::io::native_path(paths.front())), ec)
    ) {
      start(labels::scanning, paths.front());
      dirty = 2;
      return;
    }
    view.loaded(view.model.drop(paths, view.archive_key.data(), launch));
    dirty = 2;
  }

  auto enqueue(std::vector<std::string> paths, bool launch) -> bool {
    if (quit || !inbox.push(std::move(paths), launch)) return false;
    wake();
    return true;
  }

  auto poll() -> void {
    FolderIndex                  found;
    std::string                  retried;
    arc::ArchiveSummary          summary;
    std::optional<engine::error> failure;
    {
      std::scoped_lock lock{box.mutex};
      if (view.busy) {
        view.progress = box.progress;
        dirty         = std::ranges::max(dirty, 1);
        if (box.result != labels::ready) {
          if (box.result == labels::scanning) found = std::exchange(box.folder, {});
          if (box.result == labels::retry) {
            retried = std::move(box.retry_path);
            summary = std::move(box.archive);
            failure = std::exchange(box.retry_error, std::nullopt);
          }
          view.status       = box.result;
          view.error_detail = std::move(box.error_detail);
          if (!box.output_path.empty()) {
            view.output_path      = std::move(box.output_path);
            view.output_directory = view.status == labels::created ? parent(view.output_path) : view.output_path;
          }
          view.busy = false;
          dirty     = 2;
        }
      }
    }
    if (!found.root.empty()) view.loaded(view.model.install(std::move(found)));
    if (!retried.empty()) {
      view.loaded(
        failure ? view.model.failed_open(std::move(retried), *failure)
                : view.model.install(std::move(retried), std::move(summary))
      );
    }
    if (!dialog || !dialog->finished.test(std::memory_order_acquire)) return;
    auto [reply, error] = std::move(dialog->reply);
    dialog.reset();
    view.dialog = false;
    dirty       = 2;
    if (error) view.status = labels::failed;
    else if (reply.empty()) view.status = labels::cancelled;
    else if (
      pending == labels::start
      || pending == labels::unpack_all
      || pending == labels::unpack_selected
      || pending == labels::unpack_one
    ) {
      auto& path = reply.front();
      if (pending == labels::start && !std::filesystem::path(engine::io::native_path(path)).has_extension())
        path += ".dat";
      if (pending == labels::start) recent_save = parent(path);
      else recent_extract = path;
      start(pending, std::move(path));
    } else {
      recent_open = parent(reply.front());
      if (pending == labels::open) view.loaded(view.model.open(reply.front(), view.archive_key.data()));
      else {
        view.model.browsing = false;
        view.loaded(view.model.add(reply));
      }
    }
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
      if (event.drop.data)
        if (engine::text::from_utf8(event.drop.data)) dropped.emplace_back(event.drop.data);
      return;
    case SDL_EVENT_DROP_COMPLETE:
      if (!dropped.empty() && !enqueue(std::move(dropped), false)) {
        view.status = labels::handoff;
        dirty       = 2;
      }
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
      dirty = std::ranges::max(dirty, 1);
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
    if (auto request = inbox.take(view.busy, view.dialog)) load(request->paths, request->launch);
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

  ~Application() { instance.release(); }

  auto start(std::span<std::string const> paths) -> bool {
    SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");
    if (!SDL_Init(sdl::init_video)) return false;
    window.reset(SDL_CreateWindow(
      "dnc Archiver",
      720,
      520,
      sdl::window_hidden
        | sdl::window_high_pixel_density
        | sdl::window_resizable
        | Backends::window_flags("auto").value()
    ));
    if (!window || !size_window(window.get(), window_scale(window.get()), true)) return false;
    SDL_SetWindowPosition(window.get(), sdl::windowpos_centered, sdl::windowpos_centered);
    auto& ui = session.emplace(config, window.get());
    // Count the hidden first frame towards the same two-frame layout budget.
    if (!ui.initialize()) return false;
    if (instance.locked() && !instance.listen(ui.window, [&ui](auto batch) {
      return ui.enqueue(std::move(batch), true);
    }))
      return false;
    ui.load(paths, true);
    if (ui.iterate() != SDL_APP_CONTINUE || !SDL_ShowWindow(window.get())) return false;
    if (instance.locked()) instance.publish_window(ui.window);
    return true;
  }
};

// SDL borrows the session until AppQuit, including partial initialization failures.
std::optional<Application> application;
}  // namespace

auto init(void** state, std::span<std::string_view const> args) -> SDL_AppResult {
  auto [filtered, allow_multiple] = engine::platform::startup_arguments(args);
  auto paths                      = gui_paths(filtered);
  if (!filtered.empty() && paths.empty()) {
    int code = archiver_app::cli(filtered);
    if (code == 2) engine::platform::console::invalid_arguments();
    return code ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
  }
  auto root = engine::vfs::module_path();
  root.resize(root.find_last_of("/\\") + 1);
  if (root.empty()) return SDL_APP_FAILURE;
  auto& app = archiver_app::application.emplace(std::move(root));
  if (!allow_multiple && !app.instance.acquire("dnc_archiver", app.instance_directory)) {
    bool sent = paths.empty() ? app.instance.activate_existing() : app.instance.forward(paths);
    if (!sent && !paths.empty()) {
      auto lang  = engine::platform::default_ui_language();
      auto index = lang == "zh-CN" ? 1uz : lang == "ja" ? 2uz : 0uz;
      engine::platform::show_error_dialog(
        {.title = labels::strings[labels::title][index], .heading = labels::strings[labels::handoff][index]}
      );
    }
    archiver_app::application.reset();
    return (sent || paths.empty()) ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
  }
  if (!app.start(paths)) return SDL_APP_FAILURE;
  *state = &*app.session;
  return SDL_APP_CONTINUE;
}
}  // namespace archiver_app

extern "C" auto SDL_AppInit(void** state, int argc, char** argv) -> SDL_AppResult {
  engine::platform::install_crash_guard();
  auto arguments = engine::platform::normalize_arguments(argc, argv);
  return archiver_app::init(state, arguments);
}

extern "C" auto SDL_AppEvent(void* state, SDL_Event* event) -> SDL_AppResult {
  if (!state) return SDL_APP_CONTINUE;
  auto& ui = *static_cast<archiver_app::Session*>(state);
  ui.consume(*event);
  return ui.quit ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
}

extern "C" auto SDL_AppIterate(void* state) -> SDL_AppResult {
  if (!state) return SDL_APP_CONTINUE;
  auto& ui = *static_cast<archiver_app::Session*>(state);
  if (std::exchange(ui.iterating, true)) return SDL_APP_CONTINUE;
  auto result  = ui.iterate();
  ui.iterating = false;
  return result;
}

extern "C" auto SDL_AppQuit(void*, SDL_AppResult) -> void { archiver_app::application.reset(); }
