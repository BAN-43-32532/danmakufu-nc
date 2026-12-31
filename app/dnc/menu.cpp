module dnc.app;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.job;
import dnc.engine.platform.desktop;
import dnc.engine.platform.target;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.script.dialect;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;

namespace ranges = std::ranges;
namespace views = std::views;

namespace fs  = std::filesystem;
using Paths   = engine::stg::Paths;
using Info    = std::shared_ptr<ScriptInformation const>;
using Replay  = std::unique_ptr<ReplayInformation>;
using Rect    = engine::session::Rect;
using Request = engine::dx::ImageRequest;

namespace {
constexpr unsigned   blue = 0xff4040ff, red = 0xffff4040, white = 0xffffffff;
constexpr std::array modes{"All", "Single", "Plural", "Stage", "Package", "Directory", "Quit"};
constexpr std::array types{
  0,
  ScriptInformation::TYPE_SINGLE,
  ScriptInformation::TYPE_PLURAL,
  ScriptInformation::TYPE_STAGE,
  ScriptInformation::TYPE_PACKAGE,
  0
};
enum class Screen { title, files, play, player };

// A loose-script directory is playable without a package definition when
// the engine's script browser can actually launch an entry.
[[maybe_unused]] auto has_entry(bool extended) -> bool {
  std::error_code                  ec;
  auto const                       root{engine::io::native_path(Paths::get_stg_script_root_directory())};
  fs::recursive_directory_iterator it{root, fs::directory_options::skip_permission_denied, ec};
  for (; !ec && it != fs::recursive_directory_iterator{}; it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    auto const name{engine::io::utf8_path(it->path().generic_wstring())};
    for (auto const& info: ScriptInformation::create_script_information_list(name, true, extended))
      if (info && info->type_code() != ScriptInformation::TYPE_PLAYER) return true;
  }
  return false;
}

struct Entry {
  std::string path;
  Info        info;
};

auto blit(Application& app, rt::TextureRef const& tex, Rect dest, int alpha = 255, std::optional<Rect> src = {})
  -> void {
  if (!tex || !tex->loaded()) return;
  int w = tex->get_width(), h = tex->get_height();
  if (w <= 0 || h <= 0) return;
  engine::session::Primitive2DBuffer q;
  q.set_vertex_count(4);
  q.set_source_rect(src.value_or(Rect{0, 0, static_cast<double>(w), static_cast<double>(h)}), {w, h});
  q.set_dest_rect(dest);
  q.set_alpha(alpha);
  app.graphics.depth       = false;
  app.graphics.write_depth = false;
  app.graphics.fog.enabled = false;
  app.graphics.lighting    = false;
  app.graphics.set_blend(1);
  app.api.draw(q.stream(engine::session::Primitive::triangle_strip, q.vertices(), true), tex.get(), {});
}

auto fill_black(Application& app, Rect dest) -> void {
  engine::session::Primitive2DBuffer q;
  q.set_vertex_count(4);
  q.set_dest_rect(dest);
  q.set_rgb(0u);
  q.set_alpha(255);
  app.graphics.depth       = false;
  app.graphics.write_depth = false;
  app.graphics.fog.enabled = false;
  app.graphics.lighting    = false;
  app.graphics.set_blend(0);
  app.api.draw(q.stream(engine::session::Primitive::triangle_strip, q.vertices(), true), nullptr, {});
  app.graphics.set_blend(1);
}

auto full(Application& app) -> Rect {
  return {0, 0, static_cast<double>(app.graphics.width), static_cast<double>(app.graphics.height)};
}

struct Label {
  int      x{}, y{}, size{};
  unsigned bottom = blue, top = 0xff8080ff, edge = white;
  int      width = 1920;
  bool     right = false;
};

auto draw(Application& app, std::string const& text, Label pos, int selected = -1, unsigned color = white) -> void {
  engine::text::LayoutOptions o;
  auto&                       f = o.font;
  f.family                      = engine::text::from_utf8("ＭＳ ゴシック").value_or(std::wstring{});
  f.height                      = pos.size;
  f.weight                      = engine::platform::desktop::bold;
  f.charset                     = engine::platform::desktop::default_charset;
  f.top                         = pos.top;
  f.bottom                      = pos.bottom;
  f.edge                        = pos.edge;
  f.border                      = engine::text::Border::outline;
  o.width                       = pos.width;
  if (pos.right) o.horizontal = engine::text::Align::right;
  auto lines  = app.layout(text, o);
  auto submit = [&](unsigned blend, unsigned tint) {
    app.graphics.set_blend(blend);
    lines.batch.draw(
      {app.graphics},
      {.x = static_cast<float>(pos.x), .y = static_cast<float>(pos.y), .color = tint},
      [&](auto v, auto* tex) { app.api.draw(v, tex, {}); }
    );
  };
  submit(1, color);
  if (selected >= 0) {
    unsigned level = static_cast<unsigned>(255 * std::abs(selected % 60 - 30) / 30);
    submit(2, 0xff000000u | level * 0x10101u);
    app.graphics.set_blend(1);
  }
}
}  // namespace

struct Menu {
  Screen                              mode{};
  std::size_t                         category{}, file{}, play{}, player{};
  int                                 pulse{};
  std::array<unsigned, 4>             hold{};
  std::size_t                         last_player{};
  bool                                extended{}, zlabel{};
  bool                                ready{}, loading{};
  fs::path                            directory, last_directory;
  std::vector<Entry>                  entries, pending;
  std::vector<Info>                   free_players, players, confirmed;
  std::vector<std::pair<int, Replay>> slots;
  rt::TextureRef                      background, preview;
  std::string                         preview_name, chosen, waiting;
  std::mutex                          gate;
  bool                                done{};
  std::jthread                        scan;

  [[nodiscard]] auto page_size(Screen screen) const noexcept -> std::size_t {
    switch (screen) {
    case Screen::title : return modes.size();
    case Screen::play  : return 11;
    case Screen::player: return zlabel ? 12 : 5;
    case Screen::files : return zlabel ? 12 : 10;
    }
    std::unreachable();
  }

  auto browse(Application& app, fs::path path, std::string selection = {}) -> void {
    scan      = {};
    directory = path.lexically_normal();
    if (!directory.has_filename() && directory != directory.root_path()) directory = directory.parent_path();
    if (category == 5) last_directory = directory;
    waiting = std::move(selection);
    file    = 0;
    entries.clear();
    pending.clear();
    done    = false;
    loading = true;
    change(app, Screen::files, mode != Screen::files);
    auto enumerate = [this](std::stop_token stop) {
      std::error_code ec;
      auto            add = [this](Entry item) {
        std::scoped_lock lock{gate};
        pending.emplace_back(std::move(item));
      };
      fs::recursive_directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec);
      for (; !ec && it != fs::recursive_directory_iterator{} && !stop.stop_requested(); it.increment(ec)) {
        auto            name = engine::io::utf8_path(it->path().generic_wstring());
        std::error_code entry_error;
        auto const      directory_entry = it->is_directory(entry_error);
        if (entry_error) {
          it.disable_recursion_pending();
          continue;
        }
        if (directory_entry) {
          if (category == 5) {
            it.disable_recursion_pending();
            add({.path = name, .info = {}});
          }
          continue;
        }
        for (auto& info: ScriptInformation::create_script_information_list(name, true, extended)) {
          if (
            info
            && info->type_code() != ScriptInformation::TYPE_PLAYER
            && (!types[category] || types[category] == info->type_code())
          )
            add({.path = info->get_script_path(), .info = info});
        }
      }
      std::scoped_lock lock{gate};
      done = true;
    };
    if (!app.core.context.jobs.compute_workers() || app.headless || app.sampling) enumerate({});
    else scan = std::jthread{std::move(enumerate)};
  }

  auto refresh() -> void {
    if (!loading) return;
    std::vector<Entry> update;
    {
      std::scoped_lock lock{gate};
      update.swap(pending);
      loading = !done;
    }
    if (update.empty()) {
      if (!loading) waiting.clear();
      return;
    }
    auto const selected = waiting.empty() && file && file < entries.size() ? entries[file].path : waiting;
    auto const before   = static_cast<std::ptrdiff_t>(entries.size());
    auto const less     = [](Entry const& a, Entry const& b) {
      if (static_cast<bool>(a.info) != static_cast<bool>(b.info)) return !a.info;
      return engine::platform::desktop::path_less(a.path, b.path);
    };
    ranges::stable_sort(update, less);
    entries.append_range(views::as_rvalue(update));
    if (before) ranges::inplace_merge(entries, entries.begin() + before, less);
    if (!selected.empty())
      if (auto it = ranges::find(entries, selected, &Entry::path); it != entries.end()) {
        file = static_cast<std::size_t>(it - entries.begin());
        waiting.clear();
      }
    if (!loading) waiting.clear();
  }

  auto change(Application& app, Screen next, bool animate) -> void {
    if (animate) app.transition();
    if (animate && (next == Screen::title || next == Screen::files)) app.clear_keys();
    mode  = next;
    ready = false;
    hold  = {};
    pulse = 0;
    if (mode == Screen::title) {
      scan    = {};
      loading = false;
    }
    background = app.image(
      Paths::get_system_image_directory()
        + (mode == Screen::title ? "System_Title_Background.png" : "System_ScriptSelect_Background.png"),
      Request::file
    );
  }

  auto tick(Application& app) -> void {
    if (mode == Screen::files) {
      refresh();
      if (loading && !waiting.empty()) return;
    }
    pulse             = (pulse + 1) % 60;
    auto const ok     = app.key(game::Services::KEY_OK);
    auto const cancel = app.key(game::Services::KEY_CANCEL);
    if (!ready) ready = !ok && !cancel;
    auto&      index = mode == Screen::title ? category
                     : mode == Screen::files ? file
                     : mode == Screen::play  ? play
                                             : player;
    auto       count = mode == Screen::title ? modes.size()
                     : mode == Screen::files ? entries.size()
                     : mode == Screen::play  ? slots.size() + 1
                                             : players.size();
    auto const page  = page_size(mode);
    for (int i = 0; i < 4 && count; ++i) {
      auto const k    = app.key(i);
      auto&      held = hold[static_cast<std::size_t>(i)];
      if (k == game::KEY_PUSH) held = 0;
      else if (k == game::KEY_HOLD) {
        if (++held <= 15 || held % 5 != 4) continue;
        held = 19;
      } else continue;
      auto first = index / page * page, last = ranges::min(count, first + page) - 1;
      if (i == 0) index = ranges::min(count - 1, index < page ? (count - 1) / page * page + index : index - page);
      if (i == 1) index = ranges::min(count - 1, first + page >= count ? index % page : index + page);
      if (i == 2) index = index == first ? last : index - 1;
      if (i == 3) index = index == last ? first : index + 1;
      pulse = 0;
      break;
    }
    if (!ready) return;
    if (ok != game::KEY_PUSH && cancel == game::KEY_PUSH) {
      if (mode == Screen::title) {
        if (category != 6) {
          category = 6;
          pulse    = 0;
        }
      } else if (mode == Screen::files) {
        if (
          category == 5
          && directory / ""
               != fs::path(engine::io::native_path(Paths::get_stg_script_root_directory())).lexically_normal() / ""
          && directory.has_filename()
        )
          browse(app, directory.parent_path(), engine::io::utf8_path(directory.generic_wstring()));
        else change(app, Screen::title, true);
      } else change(app, mode == Screen::player ? Screen::play : Screen::files, false);
      return;
    }
    if (ok != game::KEY_PUSH || !count) return;
    if (mode == Screen::title) {
      if (category == 6) {
        app.running = false;
        return;
      }
      browse(
        app,
        category == 5 && !last_directory.empty()
          ? last_directory
          : fs::path{engine::io::native_path(Paths::get_stg_script_root_directory())},
        chosen
      );
      return;
    }
    if (file >= entries.size()) return;
    auto info = entries[file].info;
    if (!info) {
      browse(app, engine::io::native_path(entries[file].path));
      return;
    }
    chosen = info->get_script_path();
    if (mode == Screen::files) {
      play = 0;
      slots.clear();
      if (info->type_code() != ScriptInformation::TYPE_PACKAGE) {
        engine::stg::ReplayInformationManager replay;
        replay.update_information_list(chosen);
        for (auto id: replay.get_index_list()) slots.emplace_back(id, replay.take_information(id));
      }
      change(app, Screen::play, false);
    } else if (mode == Screen::player) {
      if (player < players.size()) {
        confirmed   = players;
        last_player = player;
        app.launch(info, players[player], {}, false);
      }
    } else if (info->type_code() == ScriptInformation::TYPE_PACKAGE) app.launch(info, {}, {}, false);
    else {
      players =
        info->get_player_list().empty() ? free_players : info->create_player_script_information_list(app.api.client);
      player = players == confirmed && last_player < players.size() ? last_player : 0;
      if (!play) change(app, Screen::player, true);
      else {
        auto* replay = slots[play - 1].second.get();
        for (auto const& p: players)
          if (
            p
            && p->id_value() == replay->get_player_script_id()
            && PathProperty::get_file_name(p->get_script_path()) == replay->get_player_script_file_name()
          ) {
            app.launch(info, p, replay, false);
            return;
          }
        auto error = "Player script not found: [" + replay->get_player_script_file_name() + "]";
        warn(error);
        journal.dialog(error);
        browse(app, directory, chosen);
      }
    }
  }

  [[nodiscard]] static constexpr auto pages(std::size_t count, std::size_t size) noexcept -> std::size_t {
    return count ? (count - 1) / size + 1 : 1;
  }

  auto paint(Application& app) -> void {
    blit(app, background, full(app), 255, Rect{0, 0, 640., 480.});
    if (mode == Screen::title) {
      for (int i = 0; i < 7; ++i)
        draw(
          app,
          modes[static_cast<std::size_t>(i)],
          {48 + i * 6 + (i % 2 ? 12 : -12), 154 + i * 30, 24, 0xff404040, white, 0xff202080},
          std::cmp_equal(i, category) ? pulse : -1
        );
      return;
    }
    auto const file_page   = page_size(Screen::files);
    auto const player_page = page_size(Screen::player);
    auto const stride      = zlabel ? 17 : 18;
    auto const info_y      = zlabel ? 256 : 240;
    auto       path        = [](std::string_view p) { return PathProperty::reduce_module_directory(p); };
    auto       show        = [&](Info const& entry, bool top) {
      if (!entry) return;
      auto const name = entry->get_image_path();
      if (name != preview_name) {
        preview_name = name;
        preview      = name.empty() ? nullptr : app.image(name, Request::background);
      }
      if (preview)
        blit(
          app,
          preview,
          top ? Rect{0, 48, static_cast<double>(preview->get_width()), 48. + preview->get_height()}
              : Rect{340, 250, 620, 460}
        );
      draw(
        app,
        path(entry->get_script_path())
          + (entry->get_archive_path().empty() ? "" : " [" + path(entry->get_archive_path()) + "]"),
        {top ? 40 : 16, top ? 32 : info_y, top ? 14 : 16, red}
      );
      draw(
        app,
        entry->get_text(),
        {top ? 320 : 24,
         top ? (zlabel ? 272 : 240) : (zlabel ? 302 : 288),
         top || zlabel ? 16 : 18,
         blue,
         0xff8080ff,
         white,
         320}
      );
    };
    if (mode == Screen::player) {
      draw(
        app,
        extended
          ? std::format("Player select (Page:{}/{})", player / player_page + 1, pages(players.size(), player_page))
          : std::format(
              "攻撃方法を選択してください ({}/{})", player / player_page + 1, pages(players.size(), player_page)
            ),
        {32, 8, 20}
      );
      for (auto i = player / player_page * player_page;
           i < players.size() && i < player / player_page * player_page + player_page;
           ++i)
        if (players[i])
          draw(
            app,
            players[i]->get_title(),
            {320, 48 + stride * static_cast<int>(i % player_page), 16},
            i == player ? pulse : -1
          );
      if (player < players.size()) show(players[player], true);
      return;
    }
    draw(
      app,
      extended
        ? std::format(
            "Script select ({}, Page:{}/{})", modes[category], file / file_page + 1, pages(entries.size(), file_page)
          )
        : std::format(
            "ファイルを選択してください ({}：{}/{})",
            modes[category],
            file / file_page + 1,
            pages(entries.size(), file_page)
          ),
      {32, 8, 20}
    );
    if (category == 5) draw(app, path(engine::io::utf8_path(directory.generic_wstring())), {40, 32, 14, red});
    for (auto i = file / file_page * file_page; i < entries.size() && i < file / file_page * file_page + file_page;
         ++i) {
      auto const& e = entries[i];
      draw(
        app,
        e.info ? e.info->get_title() : "[DIR.] " + PathProperty::get_file_name(e.path),
        {32, 48 + stride * static_cast<int>(i % file_page), 16, e.info ? blue : red},
        i == file && mode == Screen::files ? pulse : -1,
        mode == Screen::play ? 0xff808080 : white
      );
    }
    if (mode == Screen::play) {
      for (auto i = play / 11 * 11; i <= slots.size() && i < play / 11 * 11 + 11; ++i) {
        std::string row = "Play";
        if (i) {
          auto& [id, rec] = slots[i - 1];
          row             = std::format(
            "No.{:02} {:8} {:012} {:8} ({:.2f}fps) <{}>",
            id,
            rec->get_user_name(),
            rec->get_total_score(),
            rec->get_player_script_replay_name(),
            rec->get_average_fps(),
            rec->get_date_as_string()
          );
        }
        draw(app, row, {24, 256 + 20 * static_cast<int>(i % 10), 14}, i == play ? pulse : -1);
      }
    } else if (file < entries.size() && entries[file].info) {
      auto const& info = entries[file].info;
      for (std::size_t i = 1; i < 5; ++i)
        if (info->type_code() == types[i]) draw(app, std::format("({})", modes[i]), {32, info_y + 16, 16, 0xffff40ff});
      show(info, false);
    }
    if (loading) draw(app, "Now Loading...", {24, 452, 18});
  }
};

auto MenuDeleter::operator()(Menu* value) const noexcept -> void { std::default_delete<Menu>{}(value); }

auto Application::reset() -> void {
  scene_pending = true;
  files.clear();
  auto path = config.get_package_script_path();
  if (path.empty()) {
    if constexpr (engine::target::browser) {
      if (!menu && !has_entry(api.client.dialect && api.client.dialect->semantics.typed_int64)) {
        journal.report("No playable package or script in this directory");
        exit_code = 1;
        running   = false;
        return;
      }
    }
    clear_keys();
    transition();
    system.reset();
    auto const category = menu ? menu->category : 0;
    menu.reset(std::make_unique<Menu>().release());
    menu->category = category;
    menu->extended = api.client.dialect && api.client.dialect->semantics.typed_int64;
    menu->zlabel   = api.client.dialect && api.client.dialect->active == engine::script::Dialect::zlabel;
    menu->free_players =
      ScriptInformation::find_player_script_information_list(Paths::get_player_script_root_directory(), menu->extended);
    ScriptInformation::sort_player_list(menu->free_players);
    for (auto const& p: menu->free_players)
      if (p) journal.write("Player script: [" + PathProperty::reduce_module_directory(p->get_script_path()) + "]");
    menu->change(*this, Screen::title, false);
    return;
  }
  std::string error;
  auto        info = ScriptInformation::create_script_information(api.client, path, false, &error);
  if (!info) {
    journal.report(error.empty() ? game::ErrorUtility::get_file_not_found_error_message(path) : error);
    exit_code = 1;
    running   = false;
    return;
  }
  launch(info, {}, {}, true);
}

auto Application::launch(Info const& main, Info const& player, ReplayInformation* record, bool only) -> void {
  if (!main) return;
  if (sounds && !sounds->clear()) warn("Audio stop failed.");
  clear_keys();
  auto info = std::make_unique<game::StgSystemInformation>();
  info->set_main_script_information(main);
  auto next             = std::make_unique<System>();
  next->live_stage_seed = stage_seed;
  if (headless && telemetry::Order::active() && telemetry::enabled("DNC_ORDER_PLAYBACK"))
    next->trace_replay = ReplayInformation::create_from_file("replay/trace_replay01.dat");
  next->game_mode  = game_mode;
  next->replay_rng = replay_rng;
  next->initialize_state(std::move(info));
  next->start_scene(player, record);
  if (auto* active = next->get_system_information(); active->is_error()) {
    auto error = active->error_message_text();
    journal.write(error, Level::error);
    if (headless || sampling) journal.report(error);
    else {
      engine::io::diagnostic(error + "\n");
      journal.dialog(error);
      if (!only && menu) menu->change(*this, Screen::files, true);
    }
    if (only) {
      exit_code = 1;
      running   = false;
    }
    return;
  }
  transition();
  scene_pending = true;
  package_only  = only;
  system        = std::move(next);
}

auto Application::transition() -> void {
  if (headless) return;
  auto target = api.get_texture(game::Services::TARGET_TRANSITION);
  if (!target || !target->data) return;
  fade = {};
  api.set_render_target(target);
  begin();
  fill_black(*this, full(*this));
  paint_scene();
  end();
  api.set_render_target({});
  fade.start(10);
  fade_pending    = true;
  timing.critical = true;
}

auto Application::task_count() const -> unsigned { return 1u + unsigned{system || menu} + unsigned{!fade.ended()}; }

auto Application::work() -> void {
  // Work starts one tick after registration. Rendering is available immediately.
  if (std::exchange(scene_pending, false)) return;
  if (system) {
    // A scene replacement can repaint the old controller for the transition.
    // Finish its frame before the owning application can destroy it.
    using Action = System::FrameAction;
    switch (system->run_frame_step()) {
    case Action::stop:
      if (package_only) {
        if (main_window) engine::platform::desktop::hide(main_window);
        running = false;
      } else if (menu) {
        menu->browse(*this, menu->directory, menu->chosen);
        system.reset();
      }
      break;
    case Action::retry:
      if (package_only) reset();
      else if (auto* stage = system->get_stage_controller()) {
        if (auto data = stage->get_stage_information())
          launch(data->get_main_script_information(), data->get_player_script_information(), {}, false);
      }
      break;
    case Action::proceed: break;
    }
  } else if (menu) menu->tick(*this);
  // A replacement queued during Work consumes its delay at the end of this same tick.
  bool const pending_scene = std::exchange(scene_pending, false);
  bool const skip_fade     = std::exchange(fade_pending, false) || pending_scene;
  if (!skip_fade && !fade.ended()) { auto const _ = fade.step(); }
}

auto Application::paint_scene() -> void {
  if (system) system->render_frame();
  else if (menu) {
    menu->paint(*this);
    draw(
      *this,
      std::format("{:.2f}fps", timing.stats.work_fps),
      {0, graphics.height - 20, 14, blue, 0xffa0a0ff, white, graphics.width - 8, true}
    );
  }
}

auto Application::render() -> void {
  paint_scene();
  if (!fade.ended())
    if (auto tex = api.get_texture(game::Services::TARGET_TRANSITION))
      blit(*this, tex->data, full(*this), fade.alpha(), full(*this));
}

auto Application::clear_menu() noexcept -> void { menu.reset(); }

Application::~Application() {}
