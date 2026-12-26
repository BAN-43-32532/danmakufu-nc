#include <cstdio>
#include <version>
#include <cstring>
#include <windows.h>
#undef get_user_name
import dnc.engine.core.type;
import dnc.engine.core.record;
import dnc.engine.core.utility;
import dnc.engine.script.client;
import dnc.engine.script.vm;
import dnc.engine.stg.system;
import dnc.engine.core.config;
using engine::input::KeyReplayManager;
using engine::input::VirtualKey;
using engine::record::RecordBuffer;
using engine::runtime::ScriptClientBase;
using engine::runtime::ScriptCommonData;
using engine::runtime::value;
using engine::stg::ReplayInformation;
using engine::stg::ReplayInformationManager;
using engine::stg::ScriptInformation;
using engine::utility::PathProperty;
constexpr int KEY_FREE = 0, KEY_PUSH = 1, KEY_HOLD = 3, fullscreen = 0;

import std;
import dnc.engine.core.directory;
import dnc.engine.platform;

namespace {
namespace fs = std::filesystem;
using Stage  = ReplayInformation::StageData;

void check(bool ok, std::source_location here = std::source_location::current()) {
  if (!ok) {
    std::print(stderr, "replay failed at line {:d}\n", here.line());
    std::exit(1);
  }
}

auto bytes(fs::path const& path) -> std::string {
  auto file = engine::io::File::reader(path.native());
  check(file.has_value());
  auto size = file->size();
  check(size.has_value());
  std::string result(*size, '\0');
  check(file->read_exact(0, std::as_writable_bytes(std::span(result))).has_value());
  return result;
}

void write_bytes(fs::path const& path, std::string_view raw) {
  check(engine::io::atomic_write(path.native(), std::as_bytes(std::span(raw))).has_value());
}

void reject(fs::path const& path, std::string_view raw) {
  write_bytes(path, raw);
  check(ReplayInformation::create_from_file(engine::io::utf8_path(path.wstring())) == NULL);
}

void malformed(fs::path const& valid, fs::path const& bad) {
  auto data = bytes(valid);
  for (size_t i = 0; i < 10; ++i) reject(bad, std::string_view(data).substr(0, i));
  for (size_t i = 11; i < data.size(); i += 53) reject(bad, std::string_view(data).substr(0, i));
  reject(bad, std::string_view(data).substr(0, data.size() - 1));
  reject(bad, data + "!");
  auto damage = [&](size_t i, int value) {
    auto copy = data;
    check(i + sizeof(value) <= copy.size());
    memcpy(copy.data() + i, &value, sizeof(value));
    reject(bad, copy);
  };
  auto after = [&](std::string_view key) {
    auto pos = data.find(key);
    check(pos != std::string::npos);
    return pos + key.size();
  };
  for (int n: {-1, INT_MAX}) {
    damage(6, n);   // top-level entry count
    damage(11, n);  // first key length
    damage(after("comment"), n);
    damage(after("stageCount") + 4, n);
    damage(after("stage4") + 4, n);
    damage(after("countFramePerSecond") + 4, n);
    damage(after("recordKey") + 4, n);
    damage(after("recordKey") + 4 + 4 + 1 + 4 + 5 + 4, n);
    damage(after("note_size") + 4, n);
    damage(after("note") + 8, n);  // nested string length
  }
  damage(after("stageCount") + 4, 1);
  damage(after("comment"), 3);
  damage(after("stageIndexList") + 8, 4);
  damage(after("frameEnd") + 4, -1);
  damage(after("note") + 4, 99);
}

void nonfinite_floats(fs::path const& valid, fs::path const& bad) {
  auto data = bytes(valid);
  for (char const* key: {"fpsAvarage", "playerLife", "playerBombCount", "playerPower"}) {
    auto pos = data.find(key);
    check(pos != std::string::npos);
    size_t offset = pos + std::strlen(key) + 4;
    for (double val:
         {std::numeric_limits<double>::quiet_NaN(),
          std::numeric_limits<double>::infinity(),
          -std::numeric_limits<double>::infinity()}) {
      auto copy = data;
      check(offset + sizeof(val) <= copy.size());
      memcpy(copy.data() + offset, &val, sizeof(val));
      reject(bad, copy);
    }
  }
}

void replay_name_truncation() {
  auto info1 = ScriptInformation::create_script_information(
    "test.dnh",
    "",
    "#TouhouDanmakufu[Single]\n#ID[\"1234567\xf0\x9f\x8c\x9f"
    "9\"]\n",
    true
  );
  check(info1 != NULL && info1->id_value() == "1234567\U0001f31f9");
  check(info1->get_replay_name() == "1234567\U0001f31f");
  auto info2 = ScriptInformation::create_script_information(
    "test.dnh", "", "#TouhouDanmakufu[Single]\n#ID[\"12345678\xf0\x9f\x8c\x9f\"]\n", true
  );
  check(info2 != NULL && info2->get_replay_name() == "12345678");
}

void config_recovery() {
  auto const dir      = fs::path(PathProperty::get_module_directory());
  auto const cfg_path = dir / "dnc_config.dat", native = dir / "config.dat";

  struct Guard {
    fs::path path, backup;

    explicit Guard(fs::path p): path(p), backup(p.native() + L".test_backup") {
      check(!fs::exists(backup));
      if (fs::exists(path)) fs::rename(path, backup);
    }

    ~Guard() {
      fs::remove(path);
      if (fs::exists(backup)) fs::rename(backup, path);
    }
  } main_guard(cfg_path), native_guard(native);

  engine::config::Configuration cfg(engine::io::utf8_path(PathProperty::get_module_directory()));
  check(!cfg.load_config_file() && !fs::exists(cfg_path) && !fs::exists(native));
  cfg.set_window_size(2);
  for (auto mode: engine::presentation::game_modes) {
    cfg.graphics["game_mode"] = mode;
    check(cfg.save_editor());
    engine::config::Configuration saved(engine::io::utf8_path(PathProperty::get_module_directory()));
    check(saved.graphics.at("game_mode") == mode);
  }
  cfg.graphics["game_mode"]     = "ph3";
  cfg.graphics["sprite_filter"] = "point";
  cfg.graphics["cas_sharpness"] = "32";
  cfg.graphics["fxaa_strength"] = "78";
  cfg.graphics["filter"]        = "integer_nearest";
  check(cfg.save_config_file(false));
  auto const   graphics = cfg.graphics;
  RecordBuffer legacy;
  check(legacy.read_from_file(engine::io::utf8_path(native.wstring())) && legacy.get_entry_count() == 10);
  for (auto name:
       {"version",
        "modeScreen",
        "sizeWindow",
        "fpsType",
        "padIndex",
        "mapKey_size",
        "mapKey",
        "bLogWindow",
        "bLogFile",
        "bMouseVisible"})
    check(legacy.is_exists(name));
  RecordBuffer full;
  check(full.read_from_file(engine::io::utf8_path(cfg_path.wstring())) && full.get_entry_count() == 10 + std::ssize(graphics));
  check(!legacy.is_exists("ui_theme") && full.get_record_as_string_a("ui_theme") == graphics.at("ui_theme"));
  check(!legacy.is_exists("disable_ime") && full.get_record_as_boolean("disable_ime"));
  check(!legacy.is_exists("game_mode") && full.get_record_as_string_a("game_mode") == "ph3");
  check(!legacy.is_exists("subpixel") && full.get_record_as_boolean("subpixel"));
  check(!legacy.is_exists("separate_text") && full.get_record_as_boolean("separate_text"));
  check(full.get_entry_count() == 46 && full.is_exists("hdr_display_id") && full.is_exists("hdr_black_nits")
        && full.is_exists("window_size") && full.is_exists("hdr_mode") && full.is_exists("sprite_filter")
        && !full.is_exists("preset"));
  for (auto const& [name, setting]: graphics) check(full.is_exists(name));
  check(fs::last_write_time(cfg_path) >= fs::last_write_time(native));

  fs::remove(native);
  fs::rename(cfg_path, native);
  auto const       prior = bytes(native);
  engine::config::Configuration migrated(engine::io::utf8_path(PathProperty::get_module_directory()));
  check(migrated.load_config_file() && migrated.get_window_size() == 2 && migrated.graphics == graphics);
  check(!fs::exists(cfg_path) && migrated.save_config_file(true) && bytes(native) == prior);
  auto newer = [&] { fs::last_write_time(native, fs::last_write_time(cfg_path) + std::chrono::seconds(5)); };
  legacy.set_record_as_integer("sizeWindow", 4);
  legacy.set_record_as_integer("fpsType", 1);
  legacy.set_record_as_integer("modeScreen", fullscreen);
  legacy.set_record_as_integer("padIndex", 2);
  legacy.set_record_as_boolean("bLogWindow", true);
  legacy.set_record_as_boolean("bLogFile", true);
  legacy.set_record_as_boolean("bMouseVisible", false);
  legacy.set_record_as_string_a("cas_sharpness", "99");
  auto& keys = legacy.get_entry("mapKey")->get_buffer_ref();
  keys.seek_position(2 * sizeof(int));
  keys.write_integer(33);
  check(legacy.write_to_file(engine::io::utf8_path(native.wstring())));
  fs::last_write_time(native, fs::last_write_time(cfg_path));
  check(migrated.load_config_file() && migrated.get_window_size() == 2);
  newer();
  check(migrated.load_config_file() && migrated.get_window_size() == 4 && migrated.get_fps_type() == 0);
  check(migrated.get_screen_mode() == fullscreen && migrated.get_pad_index() == 2);
  check(migrated.is_log_window() && migrated.is_log_file() && !migrated.is_mouse_visible());
  check(migrated.key(0)->get_key_code() == 33 && migrated.graphics == graphics);
  check(migrated.save_config_file(true));
  write_bytes(native, "broken legacy");
  newer();
  check(migrated.load_config_file() && migrated.get_window_size() == 4 && migrated.graphics == graphics);
  check(migrated.save_config_file(false));
  write_bytes(cfg_path, "corrupt-config");
  engine::config::Configuration damaged(engine::io::utf8_path(PathProperty::get_module_directory()));
  check(!damaged.load_config_file() && !damaged.save_config_file(true) && bytes(cfg_path) == "corrupt-config");
  check(damaged.save_config_file(false) && damaged.load_config_file() && damaged.save_config_file(true));
  // A failed first replacement must leave the primary untouched. A failed
  // second replacement must report failure even if the native file was saved.
  damaged.set_window_size(3);
  for (auto const& target: {native, cfg_path}) {
    auto const before = bytes(cfg_path);
    auto       lock   = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    check(lock != INVALID_HANDLE_VALUE && !damaged.save_config_file(false));
    check(CloseHandle(lock) && bytes(cfg_path) == before);
    check(legacy.read_from_file(engine::io::utf8_path(native.wstring())) && legacy.get_entry_count() == 10);
    check(legacy.get_record_as_integer("sizeWindow") == (target == native ? 0 : 3));
  }
  check(damaged.save_config_file(false));
  for (auto [key, bad_val]: {
         std::pair{   "version",  2},
         std::pair{"modeScreen", 99},
         std::pair{"sizeWindow",  6},
         std::pair{   "fpsType",  4},
         std::pair{  "padIndex",  4}
  }) {
    RecordBuffer rec;
    check(rec.read_from_file(engine::io::utf8_path(cfg_path.wstring())));
    rec.set_record_as_integer(key, bad_val);
    check(rec.write_to_file(engine::io::utf8_path(cfg_path.wstring())));
    engine::config::Configuration probe(engine::io::utf8_path(PathProperty::get_module_directory()));
    check(!probe.load_config_file());
    check(probe.save_config_file(false));
  }
}

void keys(RecordBuffer& rec) {
  VirtualKey                 storage(engine::input::Binding{55, 0, 0});
  auto*                      key = &storage;
  std::map<int, VirtualKey*> mapped{
    {7, key}
  };
  KeyReplayManager writer, player;
  auto             sample = [&](int id) { return mapped.contains(id) ? mapped.at(id)->get_key_state() : KEY_FREE; };
  auto             apply  = [&](int id, int state) {
    if (mapped.contains(id)) mapped.at(id)->set_key_state(state);
  };
  auto target = [&](int code) {
    return std::ranges::any_of(player.targets(), [&](int id) {
      return mapped.contains(id) && mapped.at(id)->get_key_code() == code;
    });
  };
  writer.add(7);
  writer.add(7);
  key->set_key_state(KEY_PUSH);
  writer.update(false, sample, apply);
  key->set_key_state(KEY_HOLD);
  writer.update(false, sample, apply);
  writer.add(7);
  writer.update(false, sample, apply);
  check(writer.write(rec));
  check(rec.get_record_as_integer("count") == 2 && rec.get_entry_size("data") == 24);
  player.add(7);
  player.add(88);
  check(player.read(rec));
  check(!target(99));
  player.update(true, sample, apply);
  check(key->get_key_state() == KEY_PUSH);
  // Paused stage does not advance keys. The next logical tick consumes HOLD.
  player.add(7);
  player.update(true, sample, apply);
  check(key->get_key_state() == KEY_HOLD);
  mapped.erase(7);
  check(!target(55));
  player.update(true, sample, apply);
  mapped.emplace(7, key);
  key->set_key_state(KEY_FREE);
  player.update(true, sample, apply);
  check(key->get_key_state() == KEY_HOLD);  // no synthetic release at EOF
  RecordBuffer bad;
  std::array<int, 6> raw{7, 0, KEY_PUSH, 7, 0, KEY_HOLD};
  bad.set_record("data", raw.data(), sizeof(raw));
  for (int count: {-1, INT_MAX, 0, 1, 3}) {
    bad.set_record_as_integer("count", count);
    check(!player.read(bad));
  }
  bad.set_record_as_integer("count", 2);
  check(player.read(bad));  // old duplicate targets, last state wins
  player.update(true, sample, apply);
  check(key->get_key_state() == KEY_HOLD);
  raw[5] = 5;
  bad.set_record("data", raw.data(), sizeof(raw));
  check(!player.read(bad));
  raw[5] = 0;
  raw[1] = 1;
  bad.set_record("data", raw.data(), sizeof(raw));
  check(!player.read(bad));
  bad.set_record("data", raw.data(), sizeof(raw) - 1);
  check(!player.read(bad));
}

void roundtrip(fs::path const& root) {
  auto                     script = engine::io::utf8_path((root / "Game.txt").wstring());
  auto                     dir    = root / "replay";
  auto                     path   = dir / "Game_replay01.dat";
  ReplayInformationManager list;
  list.update_information_list(script);
  check(list.get_index_list().empty());
  ReplayInformation source;
  check(source.get_stage_data(42) == NULL && source.get_stage_index_list().empty());
  check(source.save_to_file(script, 1));
  auto read = [&] {
    auto r = ReplayInformation::create_from_file(engine::io::utf8_path(path.wstring()));
    check(r != NULL);
    return r;
  };
  check(read()->get_stage_index_list().empty());
  std::shared_ptr<Stage> stage = std::make_unique<Stage>();
  source.set_stage_data(4, stage);
  check(source.save_to_file(script, 1));
  auto zero = read()->get_stage_data(4);
  check(zero != NULL && zero->get_end_frame() == 0 && zero->get_frame_per_second(0) == 0);
  keys(*stage->get_replay_key_record());
  stage->set_rand_seed(-17);
  stage->set_end_frame(3);
  stage->add_frame_per_second(59.94f);
  stage->set_start_score(12345678901LL);
  stage->set_last_score(12345678902LL);
  stage->set_player_life(3.5);
  stage->set_graze(112);
  auto*                             types       = ScriptClientBase::get_default_script_type_manager();
  std::shared_ptr<ScriptCommonData> area        = std::make_unique<ScriptCommonData>();
  auto                              string_type = types->get_array_type(types->get_char_type());
  area->set_value("note", value(string_type, std::wstring(L"保存\U0001f31f")));
  area->set_value("empty", value(string_type, std::wstring{}));
  area->set_value("flag", value(types->get_boolean_type(), true));
  stage->set_common_data("level", area);
  using engine::script::common_key;
  auto const chinese = common_key(L"汉");
  auto const other   = common_key(L"龙");
  area->set_value(chinese, value(types->get_real_type(), 73.));
  area->set_value(other, value(types->get_real_type(), 81.));
  stage->set_common_data(chinese, area);
  stage->set_common_data(other, std::make_unique<ScriptCommonData>());
  source.set_user_data(chinese, value(types->get_real_type(), 47.));
  source.set_user_data("total", value(types->get_real_type(), 123.5));
  source.set_user_name("canonical");
  source.set_comment("text");
  source.set_stage_data(9, std::make_unique<Stage>());
  check(source.save_to_file(script, 1));
  auto r = read();
  check(r->get_stage_index_list() == std::vector<int>({4, 9}));
  auto out = r->get_stage_data(4);
  check(out->get_rand_seed() == -17 && out->get_end_frame() == 3 && out->get_frame_per_second(0) == 59);
  check(out->get_start_score() == 12345678901LL && out->get_last_score() == 12345678902LL && out->get_graze() == 112);
  check(out->get_player_life() == 3.5 && r->get_user_data("total").as_real() == 123.5);
  check(r->get_user_data(chinese).as_real() == 47.);
  auto restored = out->get_common_data(chinese);
  check(restored && restored->get_value(chinese).as_real() == 73. && restored->get_value(other).as_real() == 81.);
  check(out->get_common_data(other)->get_key_list().empty());
  auto snapshot = out->get_common_data("level");
  check(snapshot->get_value("note").as_string() == L"保存\U0001f31f" && snapshot->get_value("flag").as_boolean());
  check(snapshot->get_value("empty").length_as_array() == 0);
  check(r->save_to_file(script, 2) && bytes(dir / "Game_replay02.dat") == bytes(path));
  malformed(path, root / "broken.dat");
  nonfinite_floats(path, root / "broken.dat");
  replay_name_truncation();
  config_recovery();
  auto original = bytes(path);
  auto lock     = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  check(lock != INVALID_HANDLE_VALUE);
  source.set_user_name("alias");
  check(!source.save_to_file(script, 1));
  check(CloseHandle(lock) && bytes(path) == original);
  ReplayInformation invalid;
  invalid.set_user_data("absent", value());
  check(!invalid.save_to_file(script, 1) && bytes(path) == original);
  ReplayInformation conflict;
  conflict.set_user_data("a", value(types->get_boolean_type(), true));
  conflict.set_user_data("a_size", value(types->get_boolean_type(), false));
  check(!conflict.save_to_file(script, 1) && bytes(path) == original);
  for (auto const& item: fs::directory_iterator(dir)) check(item.path().extension() == ".dat");
  check(source.save_to_file(script, 100));
  for (auto name:
       {"OtherGame_replay01.dat",
        "Game_replay1.dat",
        "Game_replay00.dat",
        "Game_replay3.tmp",
        "Game_replay999999999999.dat",
        "Game_replayuser.dat",
        "Game_replay3abc.dat"})
    fs::copy_file(dir / "Game_replay100.dat", dir / name);
  list.update_information_list(script);
  check(list.get_index_list() == std::vector<int>({1, 2, 100, 101, 102}));
  check(list.get_information(1)->get_user_name() == "canonical");
  check(list.get_information(100)->get_user_name() == "alias");
  std::puts("replay: empty, single, multi, keys, CommonData, malformed, slots and failed replacement passed");
}
}  // namespace

auto main(int argc, char** argv) -> int {
  auto const arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.size() == 2 && options[1] == "--config-fixture") {
    auto const dir = fs::path(PathProperty::get_module_directory());
    check(!fs::exists(dir / "config.dat") && !fs::exists(dir / "dnc_config.dat"));
    return engine::config::Configuration{engine::io::utf8_path(PathProperty::get_module_directory())}.save_config_file(false) ? 0 : 1;
  }
  auto root = fs::current_path()
            / ("replay-test-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
  check(fs::create_directory(root));
  roundtrip(root);
  auto dlw = fs::path(__FILE__).parent_path().parent_path() / "playtest/dlw/replay/DLW_replay1.dat";
  if (fs::exists(dlw)) {
    auto r = ReplayInformation::create_from_file(engine::io::utf8_path(dlw.wstring()));
    check(r != NULL && r->get_stage_index_list() == std::vector<int>({4, 9, 14, 19, 24, 29}));
    check(r->save_to_file(engine::io::utf8_path((root / "DLW.txt").wstring()), 1));
    check(bytes(dlw) == bytes(root / "replay/DLW_replay01.dat"));
    std::print("DLW: 6 stages, {:d} bytes identical\n", static_cast<unsigned long long>(fs::file_size(dlw)));
  }
  fs::remove_all(root);
}
