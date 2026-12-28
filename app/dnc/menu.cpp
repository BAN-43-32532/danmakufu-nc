module dnc.app;
import std;
import dnc.engine.core.directory;
import dnc.engine.platform.desktop;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;

namespace fs  = std::filesystem;
using Paths   = engine::stg::Paths;
using Info    = std::shared_ptr<ScriptInformation>;
using Replay  = std::shared_ptr<ReplayInformation>;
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

struct Entry {
  std::string path;
  Info         info;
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
    lines.batch.draw({app.graphics}, {.x = static_cast<float>(pos.x), .y = static_cast<float>(pos.y), .color = tint}, [&](auto v, auto* tex) {
      app.api.draw(v, tex, {});
    });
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
  int                                 pulse{}, hold{};
  bool                                ready{}, loading{};
  fs::path                            directory;
  std::vector<Entry>                  entries, pending;
  std::vector<Info>                   free_players, players;
  std::vector<std::pair<int, Replay>> slots;
  rt::TextureRef                      background, preview;
  std::string                         preview_name, chosen;
  std::mutex                          gate;
  bool                                done{};
  std::jthread                        scan;

  auto browse(Application& app, fs::path path) -> void {
    scan      = {};
    directory = path.lexically_normal();
    if (!directory.has_filename() && directory != directory.root_path()) directory = directory.parent_path();
    file = 0;
    entries.clear();
    pending.clear();
    done    = false;
    loading = true;
    change(app, Screen::files, mode != Screen::files);
    scan = std::jthread([this](std::stop_token stop) {
      std::error_code ec;
      auto            add = [this](Entry item) {
        std::scoped_lock lock{gate};
        pending.emplace_back(std::move(item));
      };
      fs::recursive_directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec);
      for (; !ec && it != fs::recursive_directory_iterator{} && !stop.stop_requested(); it.increment(ec)) {
        auto name = engine::io::utf8_path(it->path().generic_wstring());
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
        for (auto& info: ScriptInformation::create_script_information_list(name, true)) {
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
    });
  }

  auto refresh() -> void {
    if (!loading) return;
    std::vector<Entry> update;
    {
      std::scoped_lock lock{gate};
      update.swap(pending);
      loading = !done;
    }
    if (update.empty()) return;
    auto path = file < entries.size() ? entries[file].path : chosen;
    entries.append_range(update);
    std::ranges::stable_sort(entries, [](Entry const& a, Entry const& b) {
      if (static_cast<bool>(a.info) != static_cast<bool>(b.info)) return !a.info;
      return engine::platform::desktop::path_less(a.path, b.path);
    });
    if (auto it = std::ranges::find(entries, path, &Entry::path); it != entries.end())
      file = static_cast<std::size_t>(it - entries.begin());
  }

  auto change(Application& app, Screen next, bool animate) -> void {
    if (animate) app.transition();
    if (animate && (next == Screen::title || next == Screen::files)) app.clear_keys();
    mode  = next;
    ready = false;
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
    if (mode == Screen::files) refresh();
    pulse = (pulse + 1) % 60;
    if (!ready) ready = !app.key(4) && !app.key(5);
    auto&       index  = mode == Screen::title ? category
                       : mode == Screen::files ? file
                       : mode == Screen::play  ? play
                                               : player;
    auto        count  = mode == Screen::title ? modes.size()
                       : mode == Screen::files ? entries.size()
                       : mode == Screen::play  ? slots.size() + 1
                                               : players.size();
    std::size_t page   = mode == Screen::title ? 7u : mode == Screen::play ? 11u : mode == Screen::player ? 5u : 10u;
    bool        repeat = false;
    for (int i = 0; i < 4 && count; ++i) {
      auto k = app.key(i);
      if (k == 3) repeat = true;
      if (k != 1 && !(k == 3 && hold >= 15 && hold % 5 == 4)) continue;
      auto first = index / page * page, last = std::ranges::min(count, first + page) - 1;
      if (i == 0) index = std::ranges::min(count - 1, index < page ? (count - 1) / page * page + index : index - page);
      if (i == 1) index = std::ranges::min(count - 1, first + page >= count ? index % page : index + page);
      if (i == 2) index = index == first ? last : index - 1;
      if (i == 3) index = index == last ? first : index + 1;
      pulse = 0;
      break;
    }
    hold = repeat ? std::ranges::min(hold, 100) + 1 : 0;
    if (hold == 101) hold = 16;
    if (!ready) return;
    if (app.key(5) == 1) {
      if (mode == Screen::title) {
        if (category != 6) {
          category = 6;
          pulse    = 0;
        }
      } else if (mode == Screen::files) {
        if (
          category == 5
          && directory / "" != fs::path(engine::io::native_path(Paths::get_stg_script_root_directory())).lexically_normal() / ""
          && directory.has_filename()
        )
          browse(app, directory.parent_path());
        else change(app, Screen::title, true);
      } else change(app, mode == Screen::player ? Screen::play : Screen::files, false);
      return;
    }
    if (app.key(4) != 1 || !count) return;
    if (mode == Screen::title) {
      if (category == 6) {
        app.running = false;
        return;
      }
      browse(app, engine::io::native_path(Paths::get_stg_script_root_directory()));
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
        for (auto id: replay.get_index_list())
          if (auto slot = replay.get_information(id)) slots.emplace_back(id, slot);
      }
      change(app, Screen::play, false);
    } else if (mode == Screen::player) {
      if (player < players.size()) app.launch(info, players[player], {}, false);
    } else if (info->type_code() == ScriptInformation::TYPE_PACKAGE) app.launch(info, {}, {}, false);
    else {
      players =
        info->get_player_list().empty() ? free_players : info->create_player_script_information_list(app.api.client);
      if (player >= players.size()) player = 0;
      if (!play) change(app, Screen::player, true);
      else {
        auto replay = slots[play - 1].second;
        for (auto const& p: players)
          if (
            p
            && p->id_value() == replay->get_player_script_id()
            && PathProperty::get_file_name(p->get_script_path()) == replay->get_player_script_file_name()
          ) {
            app.launch(info, p, replay, false);
            return;
          }
        auto error = "Player script not found: [" + replay->get_player_script_id() + "]";
        warn(error);
        journal.dialog(error);
      }
    }
  }

  auto paint(Application& app) -> void {
    blit(app, background, full(app), 255, Rect{0, 0, 640., 480.});
    if (mode == Screen::title) {
      for (int i = 0; i < 7; ++i)
        draw(
          app,
          modes[i],
          {48 + i * 6 + (i % 2 ? 12 : -12), 154 + i * 30, 24, 0xff404040, white, 0xff202080},
          std::cmp_equal(i, category) ? pulse : -1
        );
      return;
    }
    auto path = [](std::string_view p) { return PathProperty::reduce_module_directory(p); };
    auto show = [&](Info const& entry, bool top) {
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
        {top ? 40 : 16, top ? 32 : 240, 14, red}
      );
      draw(app, entry->get_text(), {top ? 320 : 24, top ? 240 : 288, 16, blue, 0xff8080ff, white, 320});
    };
    if (mode == Screen::player) {
      draw(
        app,
        std::format(
          "{} ({}/{})",
          "攻撃方法を選択してください",
          player / 5 + 1,
          (players.size() + 4) / 5
        ),
        {32, 8, 20}
      );
      for (auto i = player / 5 * 5; i < players.size() && i < player / 5 * 5 + 5; ++i)
        if (players[i])
          draw(app, players[i]->get_title(), {320, 48 + 18 * static_cast<int>(i % 5), 16}, i == player ? pulse : -1);
      if (player < players.size()) show(players[player], true);
      return;
    }
    draw(
      app,
      std::format(
        "{} ({}:{}/{})",
        "ファイルを選択してください",
        modes[category],
        file / 10 + 1,
        (entries.size() + 9) / 10
      ),
      {32, 8, 20}
    );
    if (category == 5) draw(app, path(engine::io::utf8_path(directory.generic_wstring())), {40, 32, 14, red});
    for (auto i = file / 10 * 10; i < entries.size() && i < file / 10 * 10 + 10; ++i) {
      auto const& e = entries[i];
      draw(
        app,
        e.info ? e.info->get_title() : "[DIR.] " + PathProperty::get_file_name(e.path),
        {32, 48 + 18 * static_cast<int>(i % 10), 16, e.info ? blue : red},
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
        draw(app, row, {24, 256 + 20 * static_cast<int>(i % 11), 16}, i == play ? pulse : -1);
      }
    } else if (file < entries.size() && entries[file].info) {
      auto const& info = entries[file].info;
      for (std::size_t i = 1; i < 5; ++i)
        if (info->type_code() == types[i]) draw(app, std::format("({})", modes[i]), {32, 256, 16, 0xffff40ff});
      show(info, false);
    }
    if (loading) draw(app, "Now Loading...", {24, 452, 16});
  }
};

auto Application::reset() -> void {
  scene_pending = true;
  files.clear();
  auto path = config.get_package_script_path();
  if (path.empty()) {
    transition();
    menu = std::make_unique<Menu>();
    menu->free_players =
      ScriptInformation::find_player_script_information_list(Paths::get_player_script_root_directory());
    ScriptInformation::sort_player_list(menu->free_players);
    for (auto const& p: menu->free_players)
      if (p) journal.write("Player script: [" + PathProperty::reduce_module_directory(p->get_script_path()) + "]");
    menu->change(*this, Screen::title, false);
    return;
  }
  std::string error;
  auto         info = ScriptInformation::create_script_information(api.client, path, false, &error);
  if (!info) {
    journal.report(error.empty() ? game::ErrorUtility::get_file_not_found_error_message(path) : error);
    running = false;
    return;
  }
  launch(info, {}, {}, true);
}

auto Application::launch(Info const& main, Info const& player, Replay const& record, bool only) -> void {
  if (!main) return;
  clear_keys();
  std::shared_ptr<game::StgSystemInformation> info = std::make_unique<game::StgSystemInformation>();
  info->set_main_script_information(main);
  std::shared_ptr<System> next = std::make_unique<System>();
  if (only || main->type_code() == ScriptInformation::TYPE_PACKAGE) next->live_stage_seed = stage_seed;
  next->game_mode      = game_mode;
  next->replay_rng_ph3 = replay_rng_ph3;
  next->ended.emplace([this, only] {
    if (only) {
      if (main_window) engine::platform::desktop::hide(main_window);
      running = false;
    } else if (menu) {
      menu->change(*this, Screen::files, true);
      system.reset();
    }
  });
  next->retry_handler.emplace([this, only] {
    if (only) {
      reset();
      return;
    }
    auto* stage = system ? system->get_stage_controller() : nullptr;
    if (auto data = stage ? stage->get_stage_information() : nullptr)
      launch(data->get_main_script_information(), data->get_player_script_information(), {}, false);
  });
  next->initialize_state(info);
  next->start_scene(player, record);
  if (info->is_error()) {
    auto error = info->error_message_text();
    journal.write(error, Level::error);
    if (headless) journal.report(error);
    else {
      journal.dialog(error);
      if (!only && menu) menu->change(*this, Screen::files, true);
    }
    if (only) running = false;
    return;
  }
  transition();
  scene_pending = true;
  system        = std::move(next);
  package_only  = only;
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
  if (auto current = system) current->run_frame_step();
  else if (menu) menu->tick(*this);
  // A replacement queued during Work consumes its delay at the end of this same tick.
  bool const skip_fade = std::exchange(scene_pending, false) | std::exchange(fade_pending, false);
  if (!skip_fade && !fade.ended()) { [[maybe_unused]] auto const ignored = fade.step(); }
}

auto Application::paint_scene() -> void {
  if (auto current = system) current->render_frame();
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

Application::Application(engine::session::EngineCore& owner, Configuration& settings):
  core(owner),
  config(settings),
  graphics([] {
    engine::session::RenderHooks hooks;
    hooks.failure.emplace([](std::string const& message) { journal.report(message); });
    hooks.message.emplace([](std::string const& message, bool warning) {
      journal.write(
        message, warning ? Level::warn : Level::info
      );
    });
    hooks.submitted.emplace([](std::size_t passes) { telemetry::Order::mark(telemetry::Order::submit, passes); });
    hooks.profiling.emplace([] { return telemetry::Profile::get() != nullptr; });
    hooks.render_drill  = telemetry::enabled("DNC_RENDER_DRILL");
    hooks.profile_probe = telemetry::enabled("DNC_PROFILE_PROBE");
    return hooks;
  }()),
  textures(engine::Callback<void(std::string const&)>([](auto const& name) {
    journal.write("TextureManager: Texture released. [" + PathProperty::reduce_module_directory(name) + "]");
  })) {}

auto Application::clear_menu() noexcept -> void { menu.reset(); }

Application::~Application() = default;
