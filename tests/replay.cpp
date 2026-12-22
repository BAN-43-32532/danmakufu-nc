#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <windows.h>
#undef GetUserName
import dnc.engine.core.types;
import dnc.engine.core.record;
import dnc.engine.core.utility;
import dnc.engine.script.client;
import dnc.engine.stg.system;
import dnc.engine.core.config;
using engine::stg::ReplayInformation;
using engine::stg::ReplayInformationManager;
using engine::stg::ScriptInformation;
using engine::runtime::ScriptCommonData;
using engine::runtime::ScriptClientBase;
using engine::runtime::value;
using engine::record::RecordBuffer;
using engine::utility::PathProperty;
using engine::input::KeyReplayManager;
using engine::input::VirtualKey;
using DnhConfiguration = engine::config::Configuration;
constexpr int KEY_FREE=0,KEY_PUSH=1,KEY_HOLD=3,fullscreen=0;

import std;
namespace {
namespace fs = std::filesystem;
using Stage  = ReplayInformation::StageData;

void check(bool ok, std::source_location here = std::source_location::current()) {
  if (!ok) {
    std::fprintf(stderr, "replay failed at line %u\n", here.line());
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
  check(engine::io::atomic_write(path.native(),std::as_bytes(std::span(raw))).has_value());
}
void reject(fs::path const& path, std::string_view raw) {
  write_bytes(path, raw);
  check(ReplayInformation::CreateFromFile(path.wstring()) == NULL);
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
  auto info1 = ScriptInformation::CreateScriptInformation(
    L"test.dnh", L"", "#TouhouDanmakufu[Single]\n#ID[\"1234567\xf0\x9f\x8c\x9f" "9\"]\n", true);
  check(info1 != NULL && info1->GetID() == L"1234567\U0001f31f9");
  check(info1->GetReplayName() == L"1234567\U0001f31f");
  auto info2 = ScriptInformation::CreateScriptInformation(
    L"test.dnh", L"", "#TouhouDanmakufu[Single]\n#ID[\"12345678\xf0\x9f\x8c\x9f\"]\n", true);
  check(info2 != NULL && info2->GetReplayName() == L"12345678");
}

void config_recovery() {
  auto const dir = fs::path(PathProperty::GetModuleDirectory());
  auto const cfgPath = dir / "dnc_config.dat", native = dir / "config.dat";
  struct Guard {
    fs::path path, backup;
    explicit Guard(fs::path p) : path(p), backup(p.native() + L".test_backup") {
      check(!fs::exists(backup));
      if (fs::exists(path)) fs::rename(path, backup);
    }
    ~Guard() {
      fs::remove(path);
      if (fs::exists(backup)) fs::rename(backup, path);
    }
  } main_guard(cfgPath), native_guard(native);

  DnhConfiguration cfg(PathProperty::GetModuleDirectory());
  check(!cfg.LoadConfigFile() && !fs::exists(cfgPath) && !fs::exists(native));
  cfg.SetWindowSize(2);
  cfg.graphics["sprite_filter"] = "point";
  cfg.graphics["cas_sharpness"] = "32";
  cfg.graphics["fxaa_strength"] = "78";
  cfg.graphics["filter"] = "integer_nearest";
  check(cfg.SaveConfigFile(false));
  auto const graphics = cfg.graphics;
  RecordBuffer legacy;
  check(legacy.ReadFromFile(native.wstring()) && legacy.GetEntryCount() == 10);
  for (auto name : {"version", "modeScreen", "sizeWindow", "fpsType", "padIndex", "mapKey_size",
                    "mapKey", "bLogWindow", "bLogFile", "bMouseVisible"}) check(legacy.IsExists(name));
  RecordBuffer full;
  check(full.ReadFromFile(cfgPath.wstring()) && full.GetEntryCount() == 10 + std::ssize(graphics));
  check(full.GetEntryCount() == 25 && full.IsExists("sprite_filter") && !full.IsExists("preset"));
  for (auto const& [name, setting] : graphics) check(full.IsExists(name));
  check(fs::last_write_time(cfgPath) >= fs::last_write_time(native));

  fs::remove(native);
  fs::rename(cfgPath, native);
  auto const prior = bytes(native);
  DnhConfiguration migrated(PathProperty::GetModuleDirectory());
  check(migrated.LoadConfigFile() && migrated.GetWindowSize() == 2 && migrated.graphics == graphics);
  check(!fs::exists(cfgPath) && migrated.SaveConfigFile(true) && bytes(native) == prior);
  auto newer = [&] { fs::last_write_time(native, fs::last_write_time(cfgPath) + std::chrono::seconds(5)); };
  legacy.SetRecordAsInteger("sizeWindow", 4);
  legacy.SetRecordAsInteger("fpsType", 1);
  legacy.SetRecordAsInteger("modeScreen", fullscreen);
  legacy.SetRecordAsInteger("padIndex", 2);
  legacy.SetRecordAsBoolean("bLogWindow", true);
  legacy.SetRecordAsBoolean("bLogFile", true);
  legacy.SetRecordAsBoolean("bMouseVisible", false);
  legacy.SetRecordAsStringA("cas_sharpness", "99");
  auto& keys = legacy.GetEntry("mapKey")->GetBufferRef();
  keys.Seek(2 * sizeof(int));
  keys.WriteInteger(33);
  check(legacy.WriteToFile(native.wstring()));
  fs::last_write_time(native, fs::last_write_time(cfgPath));
  check(migrated.LoadConfigFile() && migrated.GetWindowSize() == 2);
  newer();
  check(migrated.LoadConfigFile() && migrated.GetWindowSize() == 4 && migrated.GetFpsType() == 1);
  check(migrated.GetScreenMode() == fullscreen && migrated.GetPadIndex() == 2);
  check(migrated.IsLogWindow() && migrated.IsLogFile() && !migrated.IsMouseVisible());
  check(migrated.key(0)->GetKeyCode() == 33 && migrated.graphics == graphics);
  check(migrated.SaveConfigFile(true));
  write_bytes(native, "broken legacy");
  newer();
  check(migrated.LoadConfigFile() && migrated.GetWindowSize() == 4 && migrated.graphics == graphics);
  check(migrated.SaveConfigFile(false));
  write_bytes(cfgPath, "corrupt-config");
  DnhConfiguration damaged(PathProperty::GetModuleDirectory());
  check(!damaged.LoadConfigFile() && !damaged.SaveConfigFile(true) && bytes(cfgPath) == "corrupt-config");
  check(damaged.SaveConfigFile(false) && damaged.LoadConfigFile() && damaged.SaveConfigFile(true));
  // A failed first replacement must leave the primary untouched. A failed
  // second replacement must report failure even if the native file was saved.
  damaged.SetWindowSize(3);
  for (auto const& target : {native, cfgPath}) {
    auto const before = bytes(cfgPath);
    auto lock = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    check(lock != INVALID_HANDLE_VALUE && !damaged.SaveConfigFile(false));
    check(CloseHandle(lock) && bytes(cfgPath) == before);
    check(legacy.ReadFromFile(native.wstring()) && legacy.GetEntryCount() == 10);
    check(legacy.GetRecordAsInteger("sizeWindow") == (target == native ? 0 : 3));
  }
  check(damaged.SaveConfigFile(false));
  for (auto [key, badVal]:
       {std::pair{"version", 2},
        std::pair{"modeScreen", 99},
        std::pair{"sizeWindow", 6},
        std::pair{"fpsType", 4},
        std::pair{"padIndex", 4}}) {
    RecordBuffer rec;
    check(rec.ReadFromFile(cfgPath.wstring()));
    rec.SetRecordAsInteger(key, badVal);
    check(rec.WriteToFile(cfgPath.wstring()));
    DnhConfiguration probe(PathProperty::GetModuleDirectory());
    check(!probe.LoadConfigFile());
    check(probe.SaveConfigFile(false));
  }
}

void keys(RecordBuffer& rec) {
  VirtualKey storage(engine::input::Binding{55,0,0});
  auto* key = &storage;
  std::map<int,VirtualKey*> mapped{{7,key}};
  KeyReplayManager writer, player;
  auto sample = [&](int id){return mapped.contains(id)?mapped.at(id)->GetKeyState():KEY_FREE;};
  auto apply = [&](int id,int state){if(mapped.contains(id))mapped.at(id)->SetKeyState(state);};
  auto target = [&](int code){return std::ranges::any_of(player.targets(),[&](int id){return mapped.contains(id)&&mapped.at(id)->GetKeyCode()==code;});};
  writer.add(7);
  writer.add(7);
  key->SetKeyState(KEY_PUSH);
  writer.update(false,sample,apply);
  key->SetKeyState(KEY_HOLD);
  writer.update(false,sample,apply);
  writer.add(7);
  writer.update(false,sample,apply);
  check(writer.write(rec));
  check(rec.GetRecordAsInteger("count") == 2 && rec.GetEntrySize("data") == 24);
  player.add(7);
  player.add(88);
  check(player.read(rec));
  check(!target(99));
  player.update(true,sample,apply);
  check(key->GetKeyState() == KEY_PUSH);
  // Paused stage does not advance keys. The next logical tick consumes HOLD.
  player.add(7);
  player.update(true,sample,apply);
  check(key->GetKeyState() == KEY_HOLD);
  mapped.erase(7);
  check(!target(55));
  player.update(true,sample,apply);
  mapped.emplace(7,key);
  key->SetKeyState(KEY_FREE);
  player.update(true,sample,apply);
  check(key->GetKeyState() == KEY_HOLD);  // no synthetic release at EOF
  RecordBuffer bad;
  int          raw[] = {7, 0, KEY_PUSH, 7, 0, KEY_HOLD};
  bad.SetRecord("data", raw, sizeof(raw));
  for (int count: {-1, INT_MAX, 0, 1, 3}) {
    bad.SetRecordAsInteger("count", count);
    check(!player.read(bad));
  }
  bad.SetRecordAsInteger("count", 2);
  check(player.read(bad));  // old duplicate targets, last state wins
  player.update(true,sample,apply);
  check(key->GetKeyState() == KEY_HOLD);
  raw[5] = 5;
  bad.SetRecord("data", raw, sizeof(raw));
  check(!player.read(bad));
  raw[5] = 0;
  raw[1] = 1;
  bad.SetRecord("data", raw, sizeof(raw));
  check(!player.read(bad));
  bad.SetRecord("data", raw, sizeof(raw) - 1);
  check(!player.read(bad));
}

void roundtrip(fs::path const& root) {
  auto                     script = (root / "Game.txt").wstring();
  auto                     dir    = root / "replay";
  auto                     path   = dir / "Game_replay01.dat";
  ReplayInformationManager list;
  list.UpdateInformationList(script);
  check(list.GetIndexList().empty());
  ReplayInformation source;
  check(source.GetStageData(42) == NULL && source.GetStageIndexList().empty());
  check(source.SaveToFile(script, 1));
  auto read = [&] {
    auto r = ReplayInformation::CreateFromFile(path.wstring());
    check(r != NULL);
    return r;
  };
  check(read()->GetStageIndexList().empty());
  std::shared_ptr<Stage> stage = std::make_unique<Stage>();
  source.SetStageData(4, stage);
  check(source.SaveToFile(script, 1));
  auto zero = read()->GetStageData(4);
  check(zero != NULL && zero->GetEndFrame() == 0 && zero->GetFramePerSecond(0) == 0);
  keys(*stage->GetReplayKeyRecord());
  stage->SetRandSeed(-17);
  stage->SetEndFrame(3);
  stage->AddFramePerSecond(59.94f);
  stage->SetStartScore(12345678901LL);
  stage->SetLastScore(12345678902LL);
  stage->SetPlayerLife(3.5);
  stage->SetGraze(112);
  auto*                           types      = ScriptClientBase::GetDefaultScriptTypeManager();
  std::shared_ptr<ScriptCommonData> area       = std::make_unique<ScriptCommonData>();
  auto                            stringType = types->get_array_type(types->get_char_type());
  area->SetValue("note", value(stringType, std::wstring(L"保存\U0001f31f")));
  area->SetValue("empty", value(stringType, std::wstring{}));
  area->SetValue("flag", value(types->get_boolean_type(), true));
  stage->SetCommonData("level", area);
  source.SetUserData("total", value(types->get_real_type(), 123.5));
  source.SetUserName(L"canonical");
  source.SetComment(L"text");
  source.SetStageData(9, std::make_unique<Stage>());
  check(source.SaveToFile(script, 1));
  auto r = read();
  check(r->GetStageIndexList() == std::vector<int>({4, 9}));
  auto out = r->GetStageData(4);
  check(out->GetRandSeed() == -17 && out->GetEndFrame() == 3 && out->GetFramePerSecond(0) == 59);
  check(out->GetStartScore() == 12345678901LL && out->GetLastScore() == 12345678902LL && out->GetGraze() == 112);
  check(out->GetPlayerLife() == 3.5 && r->GetUserData("total").as_real() == 123.5);
  auto snapshot = out->GetCommonData("level");
  check(snapshot->GetValue("note").as_string() == L"保存\U0001f31f" && snapshot->GetValue("flag").as_boolean());
  check(snapshot->GetValue("empty").length_as_array() == 0);
  check(r->SaveToFile(script, 2) && bytes(dir / "Game_replay02.dat") == bytes(path));
  malformed(path, root / "broken.dat");
  nonfinite_floats(path, root / "broken.dat");
  replay_name_truncation();
  config_recovery();
  auto original = bytes(path);
  auto lock     = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  check(lock != INVALID_HANDLE_VALUE);
  source.SetUserName(L"alias");
  check(!source.SaveToFile(script, 1));
  check(CloseHandle(lock) && bytes(path) == original);
  ReplayInformation invalid;
  invalid.SetUserData("absent", value());
  check(!invalid.SaveToFile(script, 1) && bytes(path) == original);
  ReplayInformation conflict;
  conflict.SetUserData("a", value(types->get_boolean_type(), true));
  conflict.SetUserData("a_size", value(types->get_boolean_type(), false));
  check(!conflict.SaveToFile(script, 1) && bytes(path) == original);
  for (auto const& item: fs::directory_iterator(dir)) check(item.path().extension() == ".dat");
  check(source.SaveToFile(script, 100));
  for (auto name:
       {"OtherGame_replay01.dat",
        "Game_replay1.dat",
        "Game_replay00.dat",
        "Game_replay3.tmp",
        "Game_replay999999999999.dat",
        "Game_replayuser.dat",
        "Game_replay3abc.dat"})
    fs::copy_file(dir / "Game_replay100.dat", dir / name);
  list.UpdateInformationList(script);
  check(list.GetIndexList() == std::vector<int>({1, 2, 100, 101, 102}));
  check(list.GetInformation(1)->GetUserName() == L"canonical");
  check(list.GetInformation(100)->GetUserName() == L"alias");
  std::puts("replay: empty, single, multi, keys, CommonData, malformed, slots and failed replacement passed");
}
}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--config-fixture") {
    auto const dir = fs::path(PathProperty::GetModuleDirectory());
    check(!fs::exists(dir / "config.dat") && !fs::exists(dir / "dnc_config.dat"));
    return DnhConfiguration{PathProperty::GetModuleDirectory()}.SaveConfigFile(false) ? 0 : 1;
  }
  auto root = fs::current_path()
            / ("replay-test-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
  check(fs::create_directory(root));
  roundtrip(root);
  auto dlw = fs::path(__FILE__).parent_path().parent_path() / "playtest/dlw/replay/DLW_replay1.dat";
  if (fs::exists(dlw)) {
    auto r = ReplayInformation::CreateFromFile(dlw.wstring());
    check(r != NULL && r->GetStageIndexList() == std::vector<int>({4, 9, 14, 19, 24, 29}));
    check(r->SaveToFile((root / "DLW.txt").wstring(), 1));
    check(bytes(dlw) == bytes(root / "replay/DLW_replay01.dat"));
    std::printf("DLW: 6 stages, %llu bytes identical\n", static_cast<unsigned long long>(fs::file_size(dlw)));
  }
  fs::remove_all(root);
}
