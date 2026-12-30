module dnc.engine.stg.replay;
import std;
import dnc.engine.core.record;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;
import dnc.engine.script;
import dnc.engine.script.host;

namespace engine::stg {
namespace {
namespace fs                     = std::filesystem;
using View                       = std::span<std::byte const>;
constexpr std::string_view magic = "REPLAY";
constexpr auto             limit = std::numeric_limits<int>::max();
static_assert(
  std::is_standard_layout_v<ReplayDate>
  && std::is_trivially_copyable_v<ReplayDate>
  && std::is_standard_layout_v<ReplayKey>
  && std::is_trivially_copyable_v<ReplayKey>
  && alignof(ReplayDate) == 2
  && alignof(ReplayKey) == 4
  && sizeof(ReplayDate) == 16
  && sizeof(ReplayKey) == 12
  && sizeof(char16_t) == 2
  && std::endian::native == std::endian::little
);
enum class Tag : std::int8_t { blob = -1, integer = 2, real = 4, narrow = 5, record = 6, wide = 7 };
// Classic records use the same 32-bit integer tag for frame counters and seed bits.
template<class T>
constexpr auto tag = (std::same_as<T, int> || std::same_as<T, std::uint32_t>) ? Tag::integer
                   : std::same_as<T, double>                                  ? Tag::real
                                                                              : Tag::blob;

auto raw(auto const& item) noexcept -> View { return std::as_bytes(std::span(&item, 1)); }

auto bytes(auto const& items) noexcept -> View { return std::as_bytes(std::span(items)); }

auto append(ReplayBytes& target, View data) -> bool {
  if (data.size() > limit - target.size()) return false;
  target.append_range(data);
  return true;
}

auto put(ReplayBytes& target, View data) -> bool {
  return data.size() <= limit && append(target, raw(static_cast<int>(data.size()))) && append(target, data);
}

struct Cursor {
  View rest;

  auto take(auto& value) noexcept -> bool {
    if (rest.size() < sizeof(value)) return false;
    std::ranges::copy(rest.first(sizeof(value)), std::as_writable_bytes(std::span{&value, 1}).begin());
    rest = rest.subspan(sizeof(value));
    return true;
  }

  auto block(View& result) noexcept -> bool {
    int size{};
    if (!take(size) || size < 0 || std::cmp_greater(size, rest.size())) return false;
    result = rest.first(static_cast<std::size_t>(size));
    rest   = rest.subspan(static_cast<std::size_t>(size));
    return true;
  }
};

struct Entry {
  Tag  type{Tag::blob};
  View data{};
};

struct ListKeys {
  char const* count;
  char const* data;
};

constexpr std::string_view sx_magic{"DNHRPY\0\0", 8};

struct Reader {
  bool                   sx{};
  record::UntypedEntries storage;

  auto adopt(record::UntypedEntries entries) -> bool {
    sx      = true;
    storage = std::move(entries);
    for (auto const& [name, value]: storage) fields.emplace(name, Entry{Tag::blob, bytes(value)});
    return true;
  }

  std::map<std::string, Entry, std::less<>> fields;

  auto unpack(View source) -> bool {
    if (sx) {
      auto entries = record::decode_untyped_entries(replay_chars(source));
      return entries && adopt(std::move(*entries));
    }
    Cursor cursor{source};
    int    count{};
    if (
      !cursor.take(count)
      || count < 0
      || std::cmp_greater(count, engine::limit::max_record_items)
      || std::cmp_greater(count, cursor.rest.size() / 9)
    )
      return false;
    for (int i = 0; i < count; ++i) {
      Entry item;
      View  name;
      if (
        !cursor.take(item.type)
        || !cursor.block(name)
        || !cursor.block(item.data)
        || (item.type == Tag::wide && item.data.size() % 2 != 0)
        || !fields.try_emplace(std::string{std::from_range, replay_chars(name)}, item).second
      )
        return false;
    }
    return cursor.rest.empty();
  }

  auto get(std::string_view key, Tag type) const -> std::optional<View> {
    auto pos = fields.find(key);
    if (pos == fields.end() || (!sx && pos->second.type != type)) return {};
    return pos->second.data;
  }

  template<class T>
  auto field(std::string_view key, T& value, bool optional = false) const -> bool {
    auto data = get(key, tag<T>);
    if (!data) return optional && !fields.contains(key);
    if (data->size() != sizeof(T)) return false;
    std::ranges::copy(*data, std::as_writable_bytes(std::span{&value, 1}).begin());
    if constexpr (std::same_as<T, double>) return std::isfinite(value);
    return true;
  }

  auto field(std::string_view key, std::string& value) const -> bool {
    if (auto data = get(key, Tag::wide)) {
      // SX RecordBuffer converts wide strings to UTF-8. Earlier dnc builds
      // emitted UTF-16LE, identifiable by embedded zero bytes in file names.
      if (sx && !std::ranges::contains(*data, std::byte{})) {
        auto             input = replay_chars(*data);
        std::string_view utf8{input.data(), input.size()};
        if (text::from_utf8(utf8)) {
          value = utf8;
          return true;
        }
      }
      if (data->size() % 2) return false;
      // The legacy record stores UTF-16LE code units, even for UTF-8 metadata.
      auto const wide    = text::read_utf16(*data);
      auto       decoded = text::to_utf8(wide);
      if (!decoded) return false;
      value = std::move(*decoded);
      return true;
    }
    auto data = get(key, Tag::narrow);
    if (!data) return false;
    value = text::to_utf8(text::from_codepage(std::string_view{replay_chars(*data)}, 932)).value_or("");
    return true;
  }

  auto nested(std::string_view key, Reader& child) const -> bool {
    auto block = get(key, Tag::record);
    child.sx   = sx;
    return block && child.unpack(*block);
  }

  template<class T>
  auto list(ListKeys pair, std::vector<T>& target) const -> bool {
    int  count{};
    auto data = get(pair.data, Tag::blob);
    if (
      !data
      || !field(pair.count, count)
      || count < 0
      || data->size() % sizeof(T) != 0
      || std::cmp_not_equal(count, data->size() / sizeof(T))
    )
      return false;
    target.resize(static_cast<std::size_t>(count));
    std::ranges::copy(*data, std::as_writable_bytes(std::span{target}).begin());
    return true;
  }

  auto values(ReplayValues& dest, record::CommonEntryFormat format) const -> bool {
    if (sx) {
      for (auto const& [key, item]: fields) {
        auto payload = record::common_payload(replay_chars(item.data), format);
        if (!payload || (!payload->empty() && !record::valid_common(*payload))) return false;
        dest[key].assign_range(std::as_bytes(*payload));
      }
      return true;
    }
    int  type_token{};
    auto array = [&](script::Value const&) -> void* { return &type_token; };
    for (auto const& [key, item]: fields) {
      if (item.type == Tag::integer) continue;
      int n{};
      if (
        item.type != Tag::blob
        || !field(key + "_size", n)
        || std::cmp_not_equal(n, item.data.size())
        || script::decode_record(item.data, {&type_token, array}).kind() == script::Kind::empty
      )
        return false;
      dest.emplace(key, std::ranges::to<ReplayBytes>(item.data));
    }
    return dest.size() == fields.size() - dest.size();
  }
};

struct Writer {
  bool sx{};

  explicit Writer(bool typed): sx{typed} {}

  auto entries() const -> record::UntypedEntries {
    record::UntypedEntries out;
    for (auto const& [name, item]: fields) {
      auto view = replay_chars(item.data);
      out.push_back({
        name, {view.begin(), view.end()}
      });
    }
    return out;
  }

  struct Owned {
    Tag         type{Tag::blob};
    ReplayBytes data;
  };

  std::map<std::string, Owned> fields;

  auto pack(ReplayBytes& dest) const -> bool {
    if (sx) {
      auto encoded = record::encode_untyped_entries(entries());
      return encoded && append(dest, bytes(*encoded));
    }
    if (fields.size() > engine::limit::max_record_items || !append(dest, raw(static_cast<int>(fields.size()))))
      return false;
    for (auto const& [key, item]: fields)
      if (!append(dest, raw(item.type)) || !put(dest, bytes(key)) || !put(dest, item.data)) return false;
    return true;
  }

  auto add(std::string const& key, Tag type, View data) -> bool {
    return data.size() <= limit && fields.try_emplace(key, type, std::ranges::to<ReplayBytes>(data)).second;
  }

  template<class T>
  auto field(std::string const& key, T const& value, bool = false) -> bool {
    if constexpr (std::same_as<T, double>)
      if (!std::isfinite(value)) return false;
    return add(key, tag<T>, raw(value));
  }

  auto field(std::string const& key, std::string const& value) -> bool {
    if (sx) return !value.contains('\0') && text::from_utf8(value).has_value() && add(key, Tag::narrow, bytes(value));
    auto wide = text::from_utf8(value);
    if (!wide) return false;
    if constexpr (sizeof(wchar_t) == 2) return add(key, Tag::wide, bytes(*wide));
    return add(key, Tag::wide, bytes(text::utf16_units(*wide)));
  }

  auto nested(std::string const& key, Writer const& child) -> bool {
    auto [pos, added] = fields.try_emplace(key, Tag::record, ReplayBytes{});
    return added && child.pack(pos->second.data);
  }

  auto list(ListKeys pair, auto const& list_data) -> bool {
    return add(pair.data, Tag::blob, bytes(list_data)) && field(pair.count, static_cast<int>(list_data.size()));
  }

  auto values(ReplayValues const& source, record::CommonEntryFormat format) -> bool {
    if (sx) {
      for (auto const& [key, data]: source) {
        if (!data.empty() && !record::valid_common(replay_chars(data))) return false;
        auto& field = fields[key];
        if (
          format == record::CommonEntryFormat::zlabel_sized
          && !append(field.data, raw(static_cast<std::uint32_t>(data.size())))
        )
          return false;
        if (!append(field.data, data)) return false;
      }
      return true;
    }
    for (auto const& [key, data]: source)
      if (!add(key, Tag::blob, data) || !field(key + "_size", static_cast<int>(data.size()))) return false;
    return true;
  }
};

auto header(auto& record, auto& h) -> bool {
  int version = 1;
  return (record.sx || (record.field("version", version) && version == 1))
      && record.field("playerScriptID", h.player_id)
      && record.field("playerScriptFileName", h.player_file)
      && record.field("playerScriptReplayName", h.player_replay_name)
      && record.field("comment", h.comment)
      && record.field("userName", h.user_name)
      && record.field("totalScore", h.total_score)
      && record.field(record.sx ? "fpsAverage" : "fpsAvarage", h.average_fps)
      && record.field("date", h.date);
}

auto stage_fields(auto& record, auto& stage) -> bool {
  return record.field("playerScriptID", stage.player_id)
      && record.field("playerScriptFileName", stage.player_file)
      && record.field("playerScriptReplayName", stage.player_replay_name)
      && record.field("mainScriptID", stage.main_id)
      && record.field("mainScriptName", stage.main_name)
      && record.field("mainScriptRelativePath", stage.main_path)
      && record.field("scoreStart", stage.start_score, true)
      && record.field("scoreLast", stage.last_score, true)
      && record.field("graze", stage.graze)
      && record.field("point", stage.point)
      && record.field("frameEnd", stage.end_frame)
      && record.field("randSeed", stage.rand_seed)
      && record.field("playerLife", stage.player_life)
      && record.field("playerBombCount", stage.player_bombs)
      && record.field("playerPower", stage.player_power)
      && record.field("playerRebirthFrame", stage.rebirth_frame)
      && (record.sx || stage.end_frame <= std::numeric_limits<int>::max())
      && record.list({"countFramePerSecond", "listFramePerSecond"}, stage.fps)
      && std::ranges::all_of(stage.fps, [](float fps) { return fps >= 0 && fps < 2147483648.0f; });
}

// Upstream uses pack(2). The frame starts at byte two, with one trailing pad byte.
using PackedKey = std::array<std::byte, 8>;

auto key_list(Writer& writer, std::vector<ReplayKey> const& keys) -> bool {
  if (!writer.sx) return writer.list({"count", "data"}, keys);
  std::vector<PackedKey> packed;
  for (auto key: keys) {
    if (!std::in_range<std::int16_t>(key.id)) return false;
    auto& row = packed.emplace_back();
    auto  id  = static_cast<std::int16_t>(key.id);
    std::ranges::copy(raw(id), row.begin());
    std::ranges::copy(raw(key.frame), row.begin() + 2);
    row[6] = static_cast<std::byte>(key.state);
  }
  return writer.list({"count", "data"}, packed);
}

auto key_list(Reader& reader, std::vector<ReplayKey>& keys) -> bool {
  if (!reader.sx) return reader.list({"count", "data"}, keys);
  std::vector<PackedKey> packed;
  if (!reader.list({"count", "data"}, packed)) return false;
  for (auto const& row: packed) {
    std::int16_t id{};
    Cursor       cursor{row};
    if (!cursor.take(id)) return false;
    auto& key = keys.emplace_back();
    key.id    = id;
    if (!cursor.take(key.frame)) return false;
    key.state = std::to_integer<int>(row[6]);
  }
  return true;
}

auto valid_keys(std::span<ReplayKey const> keys, bool sx) -> bool {
  if (sx) {
    return std::ranges::is_sorted(keys, {}, [](ReplayKey key) { return static_cast<std::uint32_t>(key.frame); })
        && std::ranges::all_of(keys, [](ReplayKey key) { return key.state >= 0 && key.state <= 3; });
  }
  return std::ranges::is_sorted(keys, {}, &ReplayKey::frame)
      && std::ranges::all_of(keys, [](ReplayKey k) { return k.frame >= 0 && k.state >= 0 && k.state <= 3; });
}

auto read_file(std::string const& path) -> result<ReplayBytes> {
  auto file = io::File::reader(io::native_path(path));
  if (!file) return std::unexpected{error::read_failed};
  auto n = file->size();
  if (!n || *n > limit) return std::unexpected{error::read_failed};
  ReplayBytes data(static_cast<std::size_t>(*n));
  if (!file->read_exact(0, data) || !file->close()) return std::unexpected{error::read_failed};
  return data;
}
}  // namespace

auto encode_replay(ReplayData const& data) -> result<ReplayBytes> {
  bool       sx     = data.format != ReplayFormat::classic;
  auto const format = data.format == ReplayFormat::zlabel ? record::CommonEntryFormat::zlabel_sized
                                                          : record::CommonEntryFormat::ph3sx_plain;
  Writer     root{sx}, user{sx};
  if (!header(root, data) || !user.values(data.user_data, format) || !root.nested("userData", user))
    return std::unexpected{error::invalid_argument};
  std::vector<int> indices;
  for (auto const& [index, stage]: data.stages) {
    indices.emplace_back(index);
    Writer rec{sx}, keys{sx}, areas{sx};
    if (
      !stage_fields(rec, stage)
      || !valid_keys(stage.key_record, root.sx)
      || !key_list(keys, stage.key_record)
      || !rec.nested("recordKey", keys)
    )
      return std::unexpected{error::invalid_argument};
    for (auto const& [name, values]: stage.common_data) {
      Writer area{sx};
      if (!area.values(values, format) || !areas.nested(name, area)) return std::unexpected{error::invalid_argument};
    }
    if (!rec.nested("mapCommonData", areas) || !root.nested("stage" + std::to_string(index), rec))
      return std::unexpected{error::invalid_argument};
  }
  ReplayBytes result;
  if (!root.list({"stageCount", "stageIndexList"}, indices)) return std::unexpected{error::invalid_argument};
  if (sx) {
    bool wide    = data.format == ReplayFormat::zlabel;
    auto version = data.format_version ? data.format_version : (wide ? record::zlabel_version : record::ph3sx_version);
    auto encoded = record::encode_untyped_record({version, root.entries(), wide ? 8u : 4u}, sx_magic);
    if (!encoded) return std::unexpected{error::invalid_argument};
    return std::ranges::to<ReplayBytes>(bytes(*encoded));
  }
  if (!append(result, bytes(magic)) || !root.pack(result)) return std::unexpected{error::invalid_argument};
  return result;
}

auto decode_replay(View source) -> std::optional<ReplayData> {
  Reader           root, user;
  ReplayData       data;
  std::vector<int> indices;
  if (source.size() > limit) return {};
  if (std::ranges::starts_with(source, bytes(sx_magic))) {
    auto file = record::decode_untyped_record(replay_chars(source), sx_magic);
    if (!file) return {};
    data.format         = file->version_bytes == 8 ? ReplayFormat::zlabel : ReplayFormat::ph3sx;
    data.format_version = file->version;
    root.adopt(std::move(file->entries));
  } else if (!std::ranges::starts_with(source, bytes(magic)) || !root.unpack(source.subspan(magic.size()))) return {};
  if (
    !header(root, data) || !root.list({"stageCount", "stageIndexList"}, indices) || indices.size() > root.fields.size()
  )
    return {};
  auto const format = data.format == ReplayFormat::zlabel ? record::CommonEntryFormat::zlabel_sized
                                                          : record::CommonEntryFormat::ph3sx_plain;
  if (root.fields.contains("userData") && (!root.nested("userData", user) || !user.values(data.user_data, format)))
    return {};
  for (int index: indices) {
    auto [pos, added] = data.stages.try_emplace(index);
    auto&  stage      = pos->second;
    Reader rec, keys, areas;
    if (
      !added
      || !root.nested("stage" + std::to_string(index), rec)
      || !stage_fields(rec, stage)
      || !rec.nested("recordKey", keys)
      || !key_list(keys, stage.key_record)
      || !valid_keys(stage.key_record, root.sx)
      || !rec.nested("mapCommonData", areas)
    )
      return {};
    for (auto const& name: areas.fields | std::views::keys) {
      Reader area;
      if (!areas.nested(name, area) || !area.values(stage.common_data[name], format)) return {};
    }
  }
  return data;
}

auto load_replay(std::string const& path) -> std::optional<ReplayData> {
  auto raw_data = read_file(path);
  if (!raw_data) return {};
  auto data = decode_replay(*raw_data);
  if (data) data->path = path;
  return data;
}

auto save_replay(std::string const& path, ReplayData const& data, bool (*validate)(std::string const&)) -> bool {
  auto encoded = encode_replay(data);
  if (!encoded || path.empty()) return false;
  auto            parent = fs::path(io::native_path(path)).parent_path();
  std::error_code ec;
  if (!parent.empty()) {
    fs::create_directories(parent, ec);
    if (ec) return false;
  }
  auto verify = [&](io::Path const& native) {
    auto const temp = io::utf8_path(native);
    if (validate && !validate(temp)) return false;
    auto const actual = read_file(temp);
    return actual && *actual == *encoded && decode_replay(*actual).has_value();
  };
  return io::atomic_write(io::native_path(path), *encoded, true, {}, verify).has_value();
}

auto ReplayDate::format() const -> std::string {
  auto pad = [](unsigned value, std::size_t width) {
    auto result = std::to_string(value);
    if (result.size() < width) result.insert(0, width - result.size(), '0');
    return result;
  };
  return pad(year, 4) + "/" + pad(month, 2) + "/" + pad(day, 2) + " " + pad(hour, 2) + ":" + pad(minute, 2);
}

auto StageReplayData::average_fps() const noexcept -> double {
  double sum{};
  for (auto f: fps) sum += f;
  return fps.empty() ? 0 : sum / static_cast<double>(fps.size());
}

auto StageReplayData::fps_at(int frame) const noexcept -> float {
  if (frame < 0 || std::cmp_greater_equal(frame / 60, fps.size())) return 0;
  auto value = fps[static_cast<std::size_t>(frame / 60)];
  return value >= 0 && value < 2147483648.0f ? std::trunc(value) : 0;
}

ReplayCatalog::ReplayCatalog(std::string_view script) {
  auto split = script.find_last_of("/\\") + 1;
  directory  = std::string(script.substr(0, split)) + "replay/";
  auto name  = script.substr(split);
  prefix     = std::string(name.substr(0, name.rfind('.'))) + "_replay";
}

auto ReplayCatalog::path(int slot) const -> std::string {
  if (slot < first) return {};
  return directory + prefix + (slot < 10 ? "0" : "") + std::to_string(slot) + ".dat";
}

auto ReplayCatalog::scan() const -> std::map<int, ReplayData> {
  std::map<int, ReplayData> entries;
  std::vector<std::string>  names, users;
  auto                      listing = io::list_directory(directory);
  if (!listing) return entries;
  for (auto const& item: *listing)
    if (item.is_regular_file && !item.is_reparse_point) names.push_back(item.name);
  std::ranges::sort(names);
  for (auto const& name: names) {
    if (!name.starts_with(prefix) || name.size() <= prefix.size() + 4) continue;
    auto ext = name.substr(name.size() - 4);
    for (auto& c: ext)
      if (c >= 'A' && c <= 'Z') c += 32;
    if (ext != ".dat") continue;
    auto suffix = std::string_view(name).substr(prefix.size(), name.size() - prefix.size() - 4);
    if (suffix.find_first_not_of("0123456789") != std::string_view::npos) {
      users.emplace_back(name);
      continue;
    }
    if (suffix.size() > 2 && suffix.front() == '0') continue;
    int slot{};
    for (auto c: suffix) {
      int digit = c - '0';
      if (slot > (limit - digit) / 10) {
        slot = 0;
        break;
      }
      slot = slot * 10 + digit;
    }
    if (slot < first || (suffix.size() == 1 && entries.contains(slot))) continue;
    if (auto data = load_replay(directory + name)) entries.insert_or_assign(slot, std::move(*data));
  }
  int next = user;
  for (auto const& name: users) {
    auto data = load_replay(directory + name);
    if (!data) continue;
    while (entries.contains(next)) {
      if (next == limit) return entries;
      ++next;
    }
    entries.try_emplace(next, std::move(*data));
  }
  return entries;
}
}  // namespace engine::stg
