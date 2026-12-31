#include <version>
#ifdef _WIN32
#  include <windows.h>
#  undef get_user_name
#endif
import std;
import dnc.engine.core.type;
import dnc.engine.core.record;
import dnc.engine.core.utility;
import dnc.engine.script.client;
import dnc.engine.script.vm;
import dnc.engine.stg.system;
import dnc.engine.stg.controller;
import dnc.engine.stg.replay;
import dnc.engine.script.dialect;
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

import dnc.engine.core.directory;
import dnc.engine.platform;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
namespace fs = std::filesystem;
using Stage  = ReplayInformation::StageData;

void check(bool ok, std::source_location here = std::source_location::current()) {
  if (!ok) {
    std::println(std::cerr, "replay failed at line {:d}", here.line());
    std::terminate();
  }
}

void extended_record(fs::path const& root) {
  using namespace engine::record;
  using namespace engine::stg;
  using namespace engine::script;
  using V                         = CommonValue;
  constexpr auto             huge = std::numeric_limits<std::int64_t>::max();
  constexpr std::string_view magic{"DNHCDR\0\0", 8};
  auto                       sample = std::to_array<V>(
    {V{huge},
     V{3.125},
     V{true},
     V{std::uint16_t{U'字'}},
     V{std::vector<V>{}},
     V{std::vector<V>{V{std::uint16_t{U'A'}}, V{std::uint16_t{U'B'}}}},
     V{std::vector<V>{V{std::vector<V>{V{huge}}}}}}
  );
  static_assert(std::is_nothrow_move_constructible_v<V> && std::is_nothrow_move_assignable_v<V>);
  constexpr auto tags = std::to_array<char>({1, 2, 8, 4, 16, 16, 16});
  V              target;
  check(target.kind() == V::Kind::integer && target.integer() == 0);
  ReplayValues values;
  for (unsigned i{}; i < sample.size(); ++i) {
    auto encoded = encode_common(sample[i]);
    check(encoded && !encoded->empty() && encoded->front() == tags[i]);
    V copy{sample[i]};
    target = copy;
    copy   = V{false};
    check(encode_common(target) == encoded);
    V moved{std::move(target)};
    target = std::move(moved);
    check(encode_common(target) == encoded);
    auto restored = decode_common(*encoded);
    check(restored && *encode_common(*restored) == *encoded);
    values.emplace(std::to_string(i), ranges::to<ReplayBytes>(std::as_bytes(std::span(*encoded))));
    encoded->pop_back();
    check(!decode_common(*encoded));
  }
  check(values.at("0").size() == 9 && values.at("0").front() == std::byte{1});
  check(values.at("5").size() == 11 && values.at("5").front() == std::byte{16});
  target = target.array().front();
  check(target.array().front().integer() == huge);
  check(!decode_common(std::array<char, 2>{3, 0}));
  check(!decode_common(std::array<char, 2>{8, 2}));
  {
    std::vector<char> stream;
    CommonWriter      out{stream};
    check(
      out.begin_array(5)
      && out.write_integer(-1)
      && out.write_real(3.125)
      && out.write_char(65)
      && out.write_bool(true)
      && out.begin_array(0)
      && out.finished()
      && !out.write_bool(false)
    );
    constexpr auto golden =
      std::to_array<unsigned char>({16, 5, 0, 0, 0, 1,  255, 255, 255, 255, 255, 255, 255, 255, 2, 0, 0,
                                    0,  0, 0, 0, 9, 64, 4,   65,  0,   8,   1,   16,  0,   0,   0, 0});
    check(ranges::equal(std::as_bytes(std::span{stream}), std::as_bytes(std::span{golden})));
    auto tree = decode_common(stream);
    check(tree && encode_common(*tree) == stream);
    CommonReader in{stream};
    check(
      in.read_tag() == V::Kind::array
      && in.read_array_len() == 5
      && in.read_integer() == -1
      && in.read_real() == 3.125
      && in.read_char() == 65
      && in.read_bool() == true
      && in.read_array_len() == 0
      && in.finished()
      && !in.read_tag()
    );
    using namespace engine::limit;
    std::vector<char> nested;
    CommonWriter      depth{nested};
    for (std::uint32_t i{1}; i < max_record_depth; ++i) check(depth.begin_array(1));
    check(!depth.begin_array(1) && depth.write_bool(true) && depth.finished() && valid_common(nested));
    nested.insert(nested.begin(), {16, 1, 0, 0, 0});
    check(!valid_common(nested));
    std::vector<char> large;
    CommonWriter      items{large};
    check(!items.begin_array(max_record_items) && items.begin_array(max_record_items - 1));
    for (std::uint32_t i{1}; i < max_record_items; ++i) check(items.write_bool(true));
    check(items.budget() == 0 && items.finished() && valid_common(large));
    ranges::copy(std::bit_cast<std::array<char, 4>>(max_record_items), large.begin() + 1);
    large.append_range(std::array<char, 2>{8, 1});
    CommonReader oversized{large};
    check(!oversized.read_array_len());
  }
  std::vector<char> deep;
  for (unsigned i{}; i <= engine::limit::max_record_depth; ++i) deep.append_range(std::array<char, 5>{16, 1, 0, 0, 0});
  deep.append_range(std::array<char, 2>{8, 0});
  check(!decode_common(deep));
  for (auto format: {ReplayFormat::ph3sx, ReplayFormat::zlabel}) {
    bool              wide    = format == ReplayFormat::zlabel;
    auto              version = wide ? 0x26d0010004000000ULL : 0x026d0005ULL;
    UntypedRecordFile file{
      version, {{"one", {'x'}}, {"empty", {}}},
       wide ? 8u : 4u
    };
    for (auto mode: {Compression::plain, Compression::deflate, Compression::zlib}) {
      auto encoded = encode_untyped_record(file, magic, mode);
      check(encoded.has_value());
      auto result = decode_untyped_record(*encoded, magic);
      check(result && result->version == version && result->version_bytes == file.version_bytes);
      check(result->entries.size() == 2 && result->entries[0].data == std::vector<char>{'x'});
      encoded->push_back(0);
      check(!decode_untyped_record(*encoded, magic));
    }
    constexpr std::string_view rpy{"DNHRPY\0\0", 8};
    constexpr std::string_view cfg{"DNHCNFG\0", 8};
    auto                       plain = encode_untyped_record(file, magic, Compression::plain).value();
    ranges::copy(rpy, plain.begin());
    check(!decode_untyped_record(plain, rpy) && !decode_untyped_record(plain, rpy, Compression::plain));
    check(!encode_untyped_record(file, rpy, Compression::plain));
    auto bad_width          = file;
    bad_width.version_bytes = wide ? 4u : 8u;
    check(!encode_untyped_record(bad_width, magic));
    for (auto codec: {Compression::zlib, Compression::deflate}) {
      auto packed_file = encode_untyped_record(file, rpy, codec).value();
      check(decode_untyped_record(packed_file, rpy, codec).has_value());
      check(decode_untyped_record(packed_file, rpy).has_value());
      check(
        !decode_untyped_record(packed_file, rpy, codec == Compression::zlib ? Compression::deflate : Compression::zlib)
      );
      check(packed_file.size() >= 16);
      auto damaged = packed_file;
      if (wide) damaged.erase(damaged.begin() + 12, damaged.begin() + 16);
      else damaged.insert(damaged.begin() + 12, {0, 0, 0, 0});
      check(!decode_untyped_record(damaged, rpy));
      damaged                              = packed_file;
      damaged[8 + file.version_bytes - 1] ^= 1;
      check(!decode_untyped_record(damaged, rpy));
      ranges::copy(cfg, packed_file.begin());
      check(!decode_untyped_record(packed_file, cfg) && !decode_untyped_record(packed_file, cfg, codec));
    }
    auto oversized    = file;
    oversized.entries = {
      {"userData", {0, 0, 32, 0}}
    };
    auto invalid = encode_untyped_record(oversized, std::string_view{"DNHRPY\0\0", 8});
    check(invalid && !decode_replay(std::as_bytes(std::span(*invalid))));
    file.entries.push_back(file.entries.front());
    check(!encode_untyped_entries(file.entries));
    ReplayData data;
    data.format         = format;
    data.format_version = version;
    data.average_fps    = 59.125;
    data.player_id      = "player";
    data.user_name      = "録画";
    data.total_score    = huge;
    data.user_data      = values;
    for (int i: {1, 4}) {
      auto& stage       = data.stages[i];
      stage.main_id     = "stage";
      stage.last_score  = huge - i;
      stage.start_score = huge - 5;
      stage.graze = stage.point = huge;
      stage.key_record          = {
        {  -1,  1, 1},
        {0x1d, 17, 3}
      };
      stage.end_frame           = 31;
      stage.rand_seed           = 0xffffffffu;
      stage.fps                 = {59.f, 60.f};
      stage.common_data["area"] = values;
    }
    data.comment = std::string{"A\0BC", 4};
    check(!encode_replay(data));
    data.comment.clear();
    auto packed = encode_replay(data);
    check(
      packed
      && ranges::starts_with(
        *packed,
        std::as_bytes(
          std::span{
            std::string_view{"DNHRPY\0\0", 8}
    }
        )
      )
    );
    auto raw = decode_untyped_record(
      {reinterpret_cast<char const*>(packed->data()), packed->size()}, std::string_view{"DNHRPY\0\0", 8}
    );
    check(raw.has_value());
    auto user = ranges::find(raw->entries, std::string{"userName"}, &UntypedRecordEntry::key);
    check(user != raw->entries.end() && std::string_view(user->data.data(), user->data.size()) == data.user_name);
    auto replay = decode_replay(*packed);
    check(replay && replay->user_name == data.user_name && replay->stages.at(4).main_id == "stage");
    check(replay && replay->format == format && replay->format_version == version);
    check(replay->average_fps == 59.125 && replay->stages.size() == 2 && replay->user_data == values);
    auto const& stage = replay->stages.at(4);
    check(stage.last_score == huge - 4 && stage.rand_seed == 0xffffffffu && stage.fps.size() == 2);
    check(stage.key_record.size() == 2 && stage.key_record[1].frame == 17 && stage.key_record[1].id == 0x1d);
    check(stage.common_data.at("area") == values && encode_replay(*replay) == packed);
    auto user_data = ranges::find(raw->entries, std::string{"userData"}, &UntypedRecordEntry::key);
    check(user_data != raw->entries.end());
    auto fields = decode_untyped_entries(user_data->data);
    check(fields && fields->front().data.size() == (wide ? 13u : 9u) && fields->front().data.front() == (wide ? 9 : 1));
    auto const format_on_disk = wide ? CommonEntryFormat::zlabel_sized : CommonEntryFormat::ph3sx_plain;
    check(decode_common_entry(fields->front().data, format_on_disk).has_value());
    auto  mismatched = *raw;
    auto  bad_user   = ranges::find(mismatched.entries, std::string{"userData"}, &UntypedRecordEntry::key);
    auto& field      = fields->front().data;
    if (wide) field.erase(field.begin(), field.begin() + 4);
    else field.insert(field.begin(), {9, 0, 0, 0});
    bad_user->data = encode_untyped_entries(*fields).value();
    auto wrong     = encode_untyped_record(mismatched, std::string_view{"DNHRPY\0\0", 8});
    check(wrong && !decode_replay(std::as_bytes(std::span{*wrong})));
    auto recording = engine::io::utf8_path((root / (wide ? "sx64.dat" : "sx32.dat")).native());
    check(save_replay(recording, data));
    auto info = ReplayInformation::create_from_file(recording);
    check(info && info->get_user_data("0").as_int() == huge);
    auto area = info->get_stage_data(4)->get_common_data("area");
    check(area && area->get_value("0").as_int() == huge && area->get_value("5").utf8() == "AB");
    check(fs::remove(engine::io::native_path(recording)));
    for (auto n: {std::size_t{7}, std::size_t{15}, packed->size() - 1})
      check(!decode_replay(std::span(*packed).first(n)));
    packed->back() ^= std::byte{1};
    check(!decode_replay(*packed));

    ScriptClientBase host({}, wide ? DialectProfile::zlabel_default() : DialectProfile::ph3sx_default());
    auto             path  = engine::io::utf8_path((root / (wide ? "wide.bin" : "narrow.bin")).native());
    auto&            store = *host.get_common_data_manager();
    store.create_area("A");
    auto cell  = value::integer(huge);
    auto token = store.load_handle("A", "score", &cell);
    check(token > 0xffffffffLL && store.access_handle(token, nullptr, nullptr));
    engine::runtime::ScriptCommonDataManager second;
    second.set_data("B", store.get_data("A"));
    check(!second.access_handle(token, nullptr, nullptr));
    auto const imported = second.load_handle("B", "score", nullptr);
    value      shared;
    check(imported && second.access_handle(imported, &shared, nullptr) && shared.as_int() == huge);
    check(store.load_handle("A", "score", nullptr) == token);
    auto*                      types = ScriptClientBase::get_default_script_type_manager();
    constexpr std::string_view sample_text{"A\xf0\x9f\x98\x80"
                                           "B"};
    store.get_data("A")->set_value("text", value(types->get_string_type(), sample_text));
    store.get_data("A")->set_value("flag", value(types->get_boolean_type(), true));
    auto source = store.get_data("A");
    source->set_value("minus", value::integer(-1));
    source->set_value("real", area->get_value("1"));
    source->set_value("char", area->get_value("3"));
    source->set_value("nested", area->get_value("6"));
    source->set_value("empty", {});
    check(host.common_file("A", path, true));
    store.get_data("A")->delete_value("score");
    auto next = store.load_handle("A", "score", &cell);
    check(next != token && !store.access_handle(token, nullptr, &cell));
    check(!second.access_handle(imported, nullptr, nullptr));
    auto const renewed = second.load_handle("B", "score", nullptr);
    check(renewed != imported && second.access_handle(renewed, &shared, nullptr) && shared.as_int() == huge);
    check(host.common_file("A", path, false) && !store.access_handle(next, nullptr, nullptr));
    check(store.get_data("A")->get_value("score").as_int() == huge);
    auto restored_text = store.get_data("A")->get_value("text");
    check(restored_text.utf8() == sample_text && restored_text.length_as_array() == 3);
    check(restored_text.points() == U"A\U0001f600B");
    check(store.get_data("A")->get_value("flag").as_boolean());
    auto saved = read_untyped_record(path, {.magic = magic});
    check(saved && saved->version == version && saved->version_bytes == file.version_bytes);
    auto entry = ranges::find(saved->entries, std::string{"text"}, &UntypedRecordEntry::key);
    check(entry != saved->entries.end());
    // Four UTF-16LE tk_char values in the file, three Unicode scalars in the VM.
    constexpr std::string_view wire{"\x11\0\0\0\x10\x04\0\0\0\x04\x41\0\x04\x3d\xd8\x04\0\xde\x04\x42\0", 21};
    check(ranges::equal(entry->data, wire.substr(wide ? 0 : 4)));
    auto check_values = [&](auto const& a) {
      check(a && a->get_value("minus").as_int() == -1 && a->get_value("score").as_int() == huge);
      check(a->get_value("text").utf8() == sample_text && a->get_value("flag").as_boolean());
      check(a->get_value("real").as_real() == 3.125 && a->get_value("char").as_char() == L'字');
      check(a->get_value("nested").index_as_array(0).index_as_array(0).as_int() == huge);
      check(a->is_exists("empty") && !a->get_value("empty").has_data());
    };
    check_values(store.get_data("A"));
    auto legacy = *saved;
    for (auto& legacy_field: legacy.entries) {
      auto& bytes = legacy_field.data;
      if (!wide) {
        if (legacy_field.key == "empty") check(bytes.empty());
        if (legacy_field.key == "minus")
          check(ranges::equal(bytes, std::string_view{"\x01\xff\xff\xff\xff\xff\xff\xff\xff", 9}));
        continue;
      }
      check(bytes.size() >= 4);
      auto size = static_cast<std::uint32_t>(bytes.size() - 4);
      check(ranges::equal(std::span(bytes).first(4), std::bit_cast<std::array<char, 4>>(size)));
      if (legacy_field.key == "empty") check(!size);
      if (legacy_field.key == "minus")
        check(ranges::equal(bytes, std::string_view{"\x09\0\0\0\x01\xff\xff\xff\xff\xff\xff\xff\xff", 13}));
      bytes.erase(bytes.begin(), bytes.begin() + 4);
    }
    auto old = encode_untyped_record(legacy, magic);
    check(
      old && engine::io::atomic_write(engine::io::native_path(path), std::as_bytes(std::span(*old)), true).has_value()
    );
    check(host.common_file("A", path, false));
    check_values(store.get_data("A"));

    auto script = engine::io::utf8_path((root / "Typed.dnh").native());
    auto output = ReplayCatalog(script).path(1);
    fs::create_directories(root / "replay");
    info->set_user_data("minus", value::integer(-1));
    info->set_user_data("title", restored_text);
    info->get_stage_data(4)->set_common_data("extra", store.get_data("A").get());
    for (int pass: {0, 1}) {
      if (pass) info->get_stage_data(4)->set_common_data("area", store.get_data("A").get());
      check(info->save_to_file(script, 1));
      info = ReplayInformation::create_from_file(output);
      check(info && info->format == format && info->get_user_data("0").as_int() == huge);
      check(info->get_user_data("minus").as_int() == -1 && info->get_user_data("title").utf8() == sample_text);
      check(info->get_user_data("1").as_real() == 3.125);
      check_values(info->get_stage_data(4)->get_common_data("extra"));
      if (pass) check_values(info->get_stage_data(4)->get_common_data("area"));
      else check(info->get_stage_data(4)->get_common_data("area")->get_value("0").as_int() == huge);
      check(info->get_stage_data(1)->get_common_data("area")->get_value("5").utf8() == "AB");
    }
    check(fs::remove(engine::io::native_path(output)));
    auto id = store.load_handle("A", "score", nullptr);
    // Unpaired high and low surrogates must not replace the live area.
    for (auto corrupt: {14u, 17u}) {
      auto const offset   = corrupt - (wide ? 0u : 4u);
      entry->data[offset] = 0;
      auto malformed      = encode_untyped_record(*saved, magic);
      check(
        malformed
        && engine::io::atomic_write(engine::io::native_path(path), std::as_bytes(std::span(*malformed)), true)
             .has_value()
      );
      check(!host.common_file("A", path, false) && store.access_handle(id, nullptr, nullptr));
      entry->data[offset] = wire[corrupt];
    }
    store.get_data("A")->clear_contents();
    check(!store.access_handle(id, nullptr, nullptr));
    id = store.load_handle("A", "score", &cell);
    store.erase("A");
    check(!store.access_handle(id, nullptr, nullptr));
  }
}

auto bytes(fs::path const& path) -> std::string {
  auto file = engine::io::File::reader(path.native());
  check(file.has_value());
  auto size = file->size();
  check(size && std::in_range<std::size_t>(*size));
  std::string result(static_cast<std::size_t>(*size), '\0');
  check(file->read_exact(0, std::as_writable_bytes(std::span(result))).has_value());
  return result;
}

void write_bytes(fs::path const& path, std::string_view raw) {
  check(engine::io::atomic_write(path.native(), std::as_bytes(std::span(raw))).has_value());
}

void reject(fs::path const& path, std::string_view raw) {
  write_bytes(path, raw);
  check(ReplayInformation::create_from_file(engine::io::utf8_path(path.native())) == nullptr);
}

void malformed(fs::path const& valid, fs::path const& bad) {
  auto data = bytes(valid);
  for (std::size_t i = 0; i < 10; ++i) reject(bad, std::string_view(data).substr(0, i));
  for (std::size_t i = 11; i < data.size(); i += 53) reject(bad, std::string_view(data).substr(0, i));
  reject(bad, std::string_view(data).substr(0, data.size() - 1));
  reject(bad, data + "!");
  auto damage = [&](std::size_t i, int value) {
    auto copy = data;
    check(i + sizeof(value) <= copy.size());
    ranges::copy(std::bit_cast<std::array<char, sizeof(value)>>(value), std::span{copy}.subspan(i).begin());
    reject(bad, copy);
  };
  auto after = [&](std::string_view key) {
    auto pos = data.find(key);
    check(pos != std::string::npos);
    return pos + key.size();
  };
  for (int n: {-1, std::numeric_limits<int>::max()}) {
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
  for (std::string_view key: {"fpsAvarage", "playerLife", "playerBombCount", "playerPower"}) {
    auto pos = data.find(key);
    check(pos != std::string::npos);
    auto const offset = pos + key.size() + 4;
    for (double val:
         {std::numeric_limits<double>::quiet_NaN(),
          std::numeric_limits<double>::infinity(),
          -std::numeric_limits<double>::infinity()}) {
      auto copy = data;
      check(offset + sizeof(val) <= copy.size());
      ranges::copy(std::bit_cast<std::array<char, sizeof(val)>>(val), std::span{copy}.subspan(offset).begin());
      reject(bad, copy);
    }
  }
}

auto metadata_paths() -> void {
  using engine::stg::Paths;
  auto const root = Paths::module_directory();
  auto const dir  = root + "script/stg/";
  auto const file = root + "script/default_system/Default_System.dnh";
  check(Paths::extend_relative_to_full(dir, "/script/default_system/Default_System.dnh") == file);
  check(Paths::extend_relative_to_full(dir, R"(\script\default_system\Default_System.dnh)") == file);
  check(Paths::extend_relative_to_full(dir, file) == Paths::replace_yen_to_slash(file));
  check(Paths::extend_relative_to_full(dir, "./stage.dnh") == dir + "stage.dnh");
  check(Paths::extend_relative_to_full(dir, "//server/share/stage.dnh") == "//server/share/stage.dnh");
}

void replay_name_truncation() {
  auto info1 = ScriptInformation::create_script_information(
    "test.dnh",
    "",
    "#TouhouDanmakufu[Single]\n#ID[\"1234567\xf0\x9f\x8c\x9f"
    "9\"]\n",
    true
  );
  check(info1 != nullptr && info1->id_value() == "1234567\U0001f31f9");
  // Woo slices std::wstring at eight UTF-16 code units. Keep the valid
  // UTF-8 prefix and represent the last unpaired code unit at the boundary.
  check(info1->get_replay_name() == "1234567\ufffd");
  auto exact = ScriptInformation::create_script_information(
    "test.dnh", "", "#TouhouDanmakufu[Single]\n#ID[\"123456\U0001f31f9\"]\n", true
  );
  check(exact && exact->get_replay_name() == "123456\U0001f31f");
  auto info2 = ScriptInformation::create_script_information(
    "test.dnh", "", "#TouhouDanmakufu[Single]\n#ID[\"12345678\xf0\x9f\x8c\x9f\"]\n", true
  );
  check(info2 != nullptr && info2->get_replay_name() == "12345678");
}

void config_recovery(fs::path const& dir) {
  check(fs::create_directory(dir));
  auto const                    cfg_path = dir / "dnc_config.dat", native = dir / "config.dat";
  auto const                    folder = engine::io::utf8_path(dir.native());
  engine::config::Configuration cfg(folder);
  check(!cfg.load_config_file() && !fs::exists(cfg_path) && !fs::exists(native));
  cfg.set_window_size(2);
  for (auto mode: engine::presentation::game_modes) {
    cfg.graphics["game_mode"] = mode;
    check(cfg.save_editor());
    engine::config::Configuration saved(folder);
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
  check(legacy.read_from_file(engine::io::utf8_path(native.native())) && legacy.get_entry_count() == 10);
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
  check(
    full.read_from_file(engine::io::utf8_path(cfg_path.native())) && full.get_entry_count() == 10 + std::ssize(graphics)
  );
  check(!legacy.is_exists("ui_theme") && full.get_record_as_string_a("ui_theme") == graphics.at("ui_theme"));
  check(!legacy.is_exists("disable_ime") && full.get_record_as_boolean("disable_ime"));
  check(!legacy.is_exists("game_mode") && full.get_record_as_string_a("game_mode") == "ph3");
  check(!legacy.is_exists("subpixel") && full.get_record_as_boolean("subpixel"));
  check(!legacy.is_exists("separate_text") && full.get_record_as_boolean("separate_text"));
  check(
    full.get_entry_count() == 50
    && full.is_exists("dynamic_frame_delay")
    && full.is_exists("high_refresh_mode")
    && full.is_exists("hdr_display_id")
    && full.is_exists("hdr_black_nits")
    && full.is_exists("window_size")
    && full.is_exists("hdr_mode")
    && full.is_exists("sprite_filter")
    && !full.is_exists("preset")
  );
  for (auto const& [name, setting]: graphics) check(full.is_exists(name));
  check(fs::last_write_time(cfg_path) >= fs::last_write_time(native));

  fs::remove(native);
  fs::rename(cfg_path, native);
  auto const                    prior = bytes(native);
  engine::config::Configuration migrated(folder);
  check(migrated.load_config_file() && migrated.get_window_size() == 2 && migrated.graphics == graphics);
  check(!fs::exists(cfg_path) && migrated.save_config_file(true) && bytes(native) == prior);
  auto newer = [&] { fs::last_write_time(native, fs::last_write_time(cfg_path) + chrono::seconds(5)); };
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
  check(legacy.write_to_file(engine::io::utf8_path(native.native())));
  fs::last_write_time(native, fs::last_write_time(cfg_path));
  check(migrated.load_config_file() && migrated.get_window_size() == 2);
  newer();
  check(migrated.load_config_file() && migrated.get_window_size() == 4 && migrated.get_fps_type() == 1);
  check(migrated.get_screen_mode() == fullscreen && migrated.get_pad_index() == 2);
  check(migrated.is_log_window() && migrated.is_log_file() && !migrated.is_mouse_visible());
  check(migrated.key(0)->get_key_code() == 33 && migrated.graphics == graphics);
  migrated.graphics["window_size"] = "1440x1080";
  check(migrated.save_config_file(true));
  legacy.set_record_as_integer("sizeWindow", 3);
  check(legacy.write_to_file(engine::io::utf8_path(native.native())));
  newer();
  check(migrated.load_config_file() && migrated.get_window_size() == 3 && migrated.graphics.at("window_size").empty());
  legacy.set_record_as_integer("sizeWindow", 4);
  check(legacy.write_to_file(engine::io::utf8_path(native.native())));
  newer();
  check(migrated.load_config_file() && migrated.get_window_size() == 4);
  migrated.graphics = graphics;
  check(migrated.save_config_file(true));
  write_bytes(native, "broken legacy");
  newer();
  check(migrated.load_config_file() && migrated.get_window_size() == 4 && migrated.graphics == graphics);
  check(migrated.save_config_file(false));
  write_bytes(cfg_path, "corrupt-config");
  engine::config::Configuration damaged(folder);
  check(!damaged.load_config_file() && !damaged.save_config_file(true) && bytes(cfg_path) == "corrupt-config");
  check(damaged.save_config_file(false) && damaged.load_config_file() && damaged.save_config_file(true));
  // A failed first replacement must leave the primary untouched. A failed
  // second replacement must report failure even if the native file was saved.
  damaged.set_window_size(3);
#ifdef _WIN32
  for (auto const& target: {native, cfg_path}) {
    auto const before = bytes(cfg_path);
    auto       lock   = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    check(lock != INVALID_HANDLE_VALUE && !damaged.save_config_file(false));
    check(CloseHandle(lock) && bytes(cfg_path) == before);
    check(legacy.read_from_file(engine::io::utf8_path(native.native())) && legacy.get_entry_count() == 10);
    check(legacy.get_record_as_integer("sizeWindow") == (target == native ? 0 : 3));
  }
#endif
  check(damaged.save_config_file(false));
  for (auto [key, bad_val]: {
         std::pair{   "version",  2},
         std::pair{"modeScreen", 99},
         std::pair{"sizeWindow",  6},
         std::pair{   "fpsType",  4},
         std::pair{  "padIndex",  4}
  }) {
    RecordBuffer rec;
    check(rec.read_from_file(engine::io::utf8_path(cfg_path.native())));
    rec.set_record_as_integer(key, bad_val);
    check(rec.write_to_file(engine::io::utf8_path(cfg_path.native())));
    engine::config::Configuration probe(folder);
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
    return ranges::any_of(player.targets(), [&](int id) {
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
  RecordBuffer       bad;
  std::array<int, 6> raw{7, 0, KEY_PUSH, 7, 0, KEY_HOLD};
  bad.set_record("data", raw.data(), sizeof(raw));
  for (int count: {-1, std::numeric_limits<int>::max(), 0, 1, 3}) {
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
  auto                     script = engine::io::utf8_path((root / "Game.txt").native());
  auto                     dir    = root / "replay";
  auto                     path   = dir / "Game_replay01.dat";
  ReplayInformationManager list;
  list.update_information_list(script);
  check(list.get_index_list().empty());
  ReplayInformation source;
  check(source.get_stage_data(42) == nullptr && source.get_stage_index_list().empty());
  check(source.save_to_file(script, 1));
  auto read = [&] {
    auto r = ReplayInformation::create_from_file(engine::io::utf8_path(path.native()));
    check(r != nullptr);
    return r;
  };
  check(read()->get_stage_index_list().empty());
  std::shared_ptr<Stage> stage = std::make_unique<Stage>();
  source.set_stage_data(4, stage);
  check(source.save_to_file(script, 1));
  auto zero = read()->get_stage_data(4);
  check(zero != nullptr && zero->get_end_frame() == 0 && zero->get_frame_per_second(0) == 0);
  keys(*stage->get_replay_key_record());
  stage->set_rand_seed(0xffffffefu);
  stage->set_end_frame(3);
  stage->add_frame_per_second(59.94f);
  stage->set_start_score(12345678901LL);
  stage->set_last_score(12345678902LL);
  stage->set_player_life(3.5);
  stage->set_graze(112);
  auto*            types = ScriptClientBase::get_default_script_type_manager();
  ScriptCommonData area;
  auto             string_type = types->get_array_type(types->get_char_type());
  area.set_value("note", value(string_type, std::wstring(L"保存\U0001f31f")));
  area.set_value("empty", value(string_type, std::wstring{}));
  area.set_value("flag", value(types->get_boolean_type(), true));
  stage->set_common_data("level", &area);
  using engine::script::common_key;
  auto const chinese = common_key(L"汉");
  auto const other   = common_key(L"龙");
  area.set_value(chinese, value(types->get_real_type(), 73.));
  area.set_value(other, value(types->get_real_type(), 81.));
  stage->set_common_data(chinese, &area);
  stage->set_common_data(other, nullptr);
  source.set_user_data(chinese, value(types->get_real_type(), 47.));
  source.set_user_data("total", value(types->get_real_type(), 123.5));
  source.set_user_name("canonical");
  source.set_comment("text");
  source.set_stage_data(9, std::make_unique<Stage>());
  check(source.save_to_file(script, 1));
  auto r = read();
  check(r->get_stage_index_list() == std::vector<int>({4, 9}));
  auto out = r->get_stage_data(4);
  check(out->get_rand_seed() == 0xffffffefu && out->get_end_frame() == 3 && out->get_frame_per_second(0) == 59);
  check(out->get_start_score() == 12345678901LL && out->get_last_score() == 12345678902LL && out->get_graze() == 112);
  check(out->get_player_life() == 3.5 && r->get_user_data("total").as_real() == 123.5);
  check(r->get_user_data(chinese).as_real() == 47.);
  auto restored = out->get_common_data(chinese);
  check(restored && restored->get_value(chinese).as_real() == 73. && restored->get_value(other).as_real() == 81.);
  check(out->get_common_data(other)->get_key_list().empty());
  auto snapshot = out->get_common_data("level");
  check(snapshot->get_value("note").as_string() == L"保存\U0001f31f" && snapshot->get_value("flag").as_boolean());
  check(snapshot->get_value("empty").length_as_array() == 0);
  snapshot->clear_contents();
  check(out->get_common_data("level")->get_value("flag").as_boolean());
  check(out->get_common_data("missing")->get_key_list().empty());
  check(!out->get_common_data_area_list().contains("missing"));
  check(r->save_to_file(script, 2) && bytes(dir / "Game_replay02.dat") == bytes(path));
  malformed(path, root / "broken.dat");
  nonfinite_floats(path, root / "broken.dat");
  metadata_paths();
  replay_name_truncation();
  config_recovery(root / "config");
  auto original = bytes(path);
  source.set_user_name("alias");
#ifdef _WIN32
  auto lock = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  check(lock != INVALID_HANDLE_VALUE);
  check(!source.save_to_file(script, 1));
  check(CloseHandle(lock) && bytes(path) == original);
#endif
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
  auto const* original_slot = list.get_information(1);
  auto        menu_slot     = list.take_information(1);
  check(menu_slot && menu_slot.get() == original_slot && !list.get_information(1) && !list.take_information(1));
  check(list.get_information(100)->get_user_name() == "alias");
  list.update_information_list(script);
  check(menu_slot->get_user_name() == "canonical" && list.get_information(1) != menu_slot.get());
  std::println("replay: empty, single, multi, keys, CommonData, malformed, slots and failed replacement passed");
}
}  // namespace

auto replay_inputs(std::string const& path) -> void {
  auto info = ReplayInformation::create_from_file(path);
  check(info && !info->get_stage_index_list().empty());
  for (auto index: info->get_stage_index_list()) {
    auto stage = info->get_stage_data(index);
    check(stage && stage->get_replay_key_record());
    auto run = [&] {
      KeyReplayManager input;
      for (auto key: engine::stg::replay_keys) input.add(key);
      check(input.read(*stage->get_replay_key_record()));
      engine::runtime::ScriptRandom random;
      random.set_mode(
        info->format == engine::stg::ReplayFormat::classic ? engine::script::RngMode::ph3_mt_u32
                                                           : engine::script::RngMode::ph3sx_xoshiro256ss
      );
      random.initialize_state(stage->get_rand_seed());
      std::uint64_t digest{};
      auto          apply = [&](int key, int state) {
        digest = digest * 257u + static_cast<unsigned>(key) * 4u + static_cast<unsigned>(state);
      };
      for (std::uint32_t frame{}; frame < stage->get_end_frame(); ++frame) {
        input.update(true, [](int) { return 0; }, apply);
        digest = digest * 257u + static_cast<unsigned>(random.get_int());
      }
      return digest;
    };
    auto first = run();
    check(first == run());
    std::println(
      "stage {} frames {} seed {:#x} input and RNG digest {:x}",
      index,
      stage->get_end_frame(),
      stage->get_rand_seed(),
      first
    );
  }
}

auto main(int argc, char** argv) -> int {
  auto const                              arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.size() == 3 && options[1] == "--replay-inputs") {
    replay_inputs(std::string{options[2]});
    return 0;
  }
  if (options.size() == 2 && options[1] == "--config-fixture") {
    auto const dir = fs::path(PathProperty::get_module_directory());
    check(!fs::exists(dir / "config.dat") && !fs::exists(dir / "dnc_config.dat"));
    return engine::config::Configuration{engine::io::utf8_path(PathProperty::get_module_directory())}.save_config_file(
             false
           )
           ? 0
           : 1;
  }
  auto root =
    fs::current_path() / std::format("replay-test-{}", chrono::steady_clock::now().time_since_epoch().count());
  check(fs::create_directory(root));
  extended_record(root);
  roundtrip(root);
  auto dlw = fs::path(__FILE__).parent_path().parent_path() / "playtest/dlw/replay/DLW_replay1.dat";
  if (fs::exists(dlw)) {
    auto r = ReplayInformation::create_from_file(engine::io::utf8_path(dlw.native()));
    check(r != nullptr && r->get_stage_index_list() == std::vector<int>({4, 9, 14, 19, 24, 29}));
    check(r->save_to_file(engine::io::utf8_path((root / "DLW.txt").native()), 1));
    check(bytes(dlw) == bytes(root / "replay/DLW_replay01.dat"));
    std::print("DLW: 6 stages, {:d} bytes identical\n", static_cast<unsigned long long>(fs::file_size(dlw)));
  }
  fs::remove_all(root);
}
