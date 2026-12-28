module dnc.engine.core.config;
import std;
import dnc.engine.core.directory;
import dnc.engine.platform;
import dnc.engine.core.type;
import dnc.engine.core.utility;
import dnc.engine.core.record;
import dnc.engine.graphics;
import dnc.engine.asset.unicode;

namespace engine::config {
using record::RecordBuffer;
using record::RecordEntry;
using Backends = graphics::BackendList<graphics::D3d12Backend, graphics::D3d11Backend, graphics::VulkanBackend>;

auto enabled(std::string_view value) -> bool { return text::parse_bool_flag(value).value_or(false); }

[[nodiscard]] auto choices(bool inspect_gpus) -> std::vector<Choice> {
  std::vector<Choice> list{Choice{.name = "auto", .available = true}};
  for (auto const& item: Backends::enumerate({}, inspect_gpus)) {
    list.push_back({
      .name             = std::string{item.name},
      .available        = item.available,
      .high_performance = item.high_performance,
      .integrated       = item.integrated
    });
    list.front().high_performance |= item.high_performance;
    list.front().integrated       |= item.integrated;
  }
  return list;
}

auto valid(std::string_view key, std::string_view value) -> bool {
  if (key == "backend") return !value.empty() && Backends::window_flags(value).has_value();
  return engine::presentation::valid_option(key, value);
}

Configuration::Configuration(std::string root, std::string_view override_page): root_(std::move(root)) {
  if (!root_.empty() && !root_.ends_with('/') && !root_.ends_with('\\')) root_ += '/';
  utility::PropertyFile prop;
  if (prop.load(root_ + "th_dnh.def")) {
    path_package_script_ = prop.get_string("package.script.main");
    if (!path_package_script_.empty()) path_package_script_ = root_ + path_package_script_;
    window_title_ = prop.get_string("window.title");
    screen_width_  = std::ranges::clamp(prop.get_integer("screen.width", 640), 64, 3840);
    screen_height_ = std::ranges::clamp(prop.get_integer("screen.height", 480), 64, 2160);
    standard_fps_  = std::ranges::max(1, prop.get_integer("standard.fps", 60));
    skip_rate_     = std::ranges::clamp(prop.get_integer("skip.rate", 20), 1, 50);
    unfocused_processing_ =
      prop.get_string("unfocused.processing") == "true" || prop.get_integer("unfocused.processing") != 0;
    auto sizes = prop.get_string("window.size.list");
    for (auto& ch: sizes)
      if (ch == ',' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\v' || ch == '\f') ch = ' ';
    for (auto token: std::string_view{sizes} | std::views::split(' ')) {
      std::string_view const part{token};
      auto const separator = part.find('x');
      if (separator == part.npos || separator == 0 || separator + 1 == part.size()) continue;
      presentation::WindowExtent extent{};
      auto const width = std::from_chars(part.data(), part.data() + separator, extent.width);
      auto const height = std::from_chars(part.data() + separator + 1, part.data() + part.size(), extent.height);
      if (width.ec == std::errc{} && width.ptr == part.data() + separator && height.ec == std::errc{}
          && height.ptr == part.data() + part.size() && extent.width >= 1 && extent.height >= 1)
        window_size_list_.push_back(
          {std::ranges::clamp(extent.width, 64, 3840), std::ranges::clamp(extent.height, 64, 2160)}
        );
    }
    has_ph3sx_def_keys_ = prop.has_property("window.size.list") || prop.has_property("unfocused.processing")
                       || prop.has_property("skip.rate") || prop.has_property("standard.fps");
  }
  if (!load_config_file()) {
    graphics["ui_language"] = platform::default_ui_language();
  }
  text::set_script_codepage(override_page.empty() ? graphics.at("script_codepage") : override_page);
}

namespace {
using KeyBlock = std::array<int, 1 + 4 * input::defaults.size()>;

template<class T>
auto read_scalar(std::span<char const> data, T& value) -> bool {
  if (data.size() != sizeof(T)) return false;
  std::ranges::copy(std::as_bytes(data), std::as_writable_bytes(std::span(&value, 1)).begin());
  return true;
}

auto read_size(std::span<char const> bytes, std::uint64_t& value) -> bool {
  if (bytes.size() != 4 && bytes.size() != 8) return false;
  value = 0;
  std::ranges::copy(std::as_bytes(bytes), std::as_writable_bytes(std::span{&value, 1}).begin());
  return true;
}

auto find_untyped(record::UntypedRecordFile const& file, std::string_view key) -> std::span<char const> {
  for (auto const& entry: file.entries)
    if (entry.key == key) return entry.data;
  return {};
}

constexpr auto unified_button(int button) noexcept -> int { return button >= 4 && button < 24 ? button - 4 : button; }

struct KeyMap {
  record::UntypedEntries nested;
  std::size_t            prefix{};
  using Row = std::array<std::int16_t, 4>;
  std::array<Row, input::defaults.size()> rows{};
};

auto read_key_map(record::UntypedRecordFile const& file) -> std::optional<KeyMap> {
  KeyMap result{};
  auto   map = find_untyped(file, "mapKey");
  if (std::ranges::any_of(file.entries, [](auto const& item) { return item.key == "mapKey_size"; })) {
    auto const length = find_untyped(file, "mapKey_size");
    if (map.size() < sizeof(result.rows)) return {};
    result.prefix = map.size() - sizeof(result.rows);
    std::uint64_t size{}, count{};
    if (
      !read_size(length, size)
      || size != map.size()
      || !read_size(map.first(result.prefix), count)
      || count != result.rows.size()
    )
      return {};
    map = map.subspan(result.prefix);
  } else {
    auto nested = record::decode_untyped_entries(map);
    if (!nested) return {};
    result.nested = std::move(*nested);
    std::uint32_t count{};
    map = {};
    for (auto const& item: result.nested) {
      if (item.key == "count" && !read_scalar(item.data, count)) return {};
      if (item.key == "data") map = item.data;
    }
    if (count != result.rows.size() || map.size() != sizeof(result.rows)) return {};
  }
  if (!read_scalar(map, result.rows)) return {};
  std::bitset<input::defaults.size()> seen;
  for (auto const& row: result.rows) {
    auto const id = static_cast<std::size_t>(row[0]);
    if (id >= result.rows.size() || seen.test(id)) return {};
    seen.set(id);
  }
  return result;
}

auto apply_untyped_fields(record::UntypedRecordFile const& file, Configuration& cfg, auto& keys) -> bool {
  auto const mode = find_untyped(file, "modeScreen");
  auto const fps  = find_untyped(file, "fpsType");
  auto const size = find_untyped(file, "sizeWindow");
  auto const map  = read_key_map(file);
  static_assert(std::endian::native == std::endian::little);
  std::uint8_t mode_value{};
  std::int32_t fps_value{}, pad_value{};
  std::uint64_t window{};
  auto const pad = find_untyped(file, "padIndex");
  if (
    !read_scalar(mode, mode_value)
    || mode_value > 1
    || !read_scalar(fps, fps_value)
    || fps_value < 0
    || fps_value > Configuration::fps_auto
    || (!pad.empty() && (!read_scalar(pad, pad_value) || pad_value < 0 || pad_value >= input::max_pads))
    || !read_size(size, window)
    || !map
  )
    return false;
  for (auto const& [id, key, device, button]: map->rows)
    keys[static_cast<std::size_t>(id)] = input::VirtualKey{
      input::Binding{key, device, unified_button(button)}
    };
  cfg.set_screen_mode(mode_value);
  cfg.set_fps_type(fps_value);
  cfg.set_pad_index(pad_value);
  if (window < cfg.window_size_list().size()) {
    auto const extent = cfg.window_size_list()[window];
    int index{};
    auto& value = cfg.graphics["window_size"];
    presentation::choose_window({cfg.get_screen_width(), cfg.get_screen_height()}, extent, index, value);
    if (value.empty()) value = presentation::format_window_size(extent);
    cfg.set_window_size(index);
  } else if (cfg.window_size_list().empty() && window <= Configuration::window_size_1920x1200) {
    cfg.set_window_size(static_cast<int>(window));
  }
  auto set_bool = [&](std::string_view key, auto setter) {
    auto bytes = find_untyped(file, key);
    if (bytes.size() == 1 && (bytes.front() == 0 || bytes.front() == 1)) setter(bytes.front() != 0);
  };
  set_bool("bVSync", [&](bool value) { cfg.graphics["vsync"] = value ? "1" : "0"; });
  set_bool("bLogWindow", [&](bool value) { cfg.set_log_window(value); });
  // New installations keep file logging enabled during the first native migration.
  set_bool("bMouseVisible", [&](bool value) { cfg.set_mouse_visible(value); });
  return true;
}

// Only the explicit legacy save writes config.dat. Keep the original record
// widths, key ordering, unknown fields and analog vs D-pad direction codes.
auto save_untyped(std::string const& path, Configuration const& cfg) -> bool {
  constexpr std::string_view magic{"DNHCNFG\0", 8};
  auto                       file = record::read_untyped_record(path, magic);
  if (!file) return false;
  auto map = read_key_map(*file);
  if (!map) return false;
  bool changed{};
  for (auto& [id, key, device, button]: map->rows) {
    auto const& vk   = cfg.keys()[static_cast<std::size_t>(id)];
    auto const  code = vk.get_key_code();
    auto const  pad  = vk.get_pad_button();
    if (!std::in_range<std::int16_t>(code) || pad < -1 || pad >= 20) return false;
    if (code == key && device == cfg.get_pad_index() && unified_button(button) == pad) continue;
    changed = true;
    key     = static_cast<std::int16_t>(code);
    device  = static_cast<std::int16_t>(cfg.get_pad_index());
    if (unified_button(button) != pad) button = static_cast<std::int16_t>(pad >= 4 ? pad + 4 : pad);
  }
  for (auto& [name, bytes]: file->entries) {
    auto update = [&](auto value) {
      if (bytes.size() != sizeof(value)) return false;
      auto const source = std::as_bytes(std::span{&value, 1});
      auto       target = std::as_writable_bytes(std::span{bytes});
      if (!std::ranges::equal(source, target)) {
        std::ranges::copy(source, target.begin());
        changed = true;
      }
      return true;
    };
    if (name == "fpsType" && !update(cfg.get_fps_type())) return false;
    if (name == "modeScreen" && !update(static_cast<std::uint8_t>(cfg.get_screen_mode()))) return false;
    if (name == "padIndex" && !update(cfg.get_pad_index())) return false;
    if (name == "mapKey") {
      auto const rows = std::as_bytes(std::span{map->rows});
      if (map->prefix) std::ranges::copy(rows, std::as_writable_bytes(std::span{bytes}).subspan(map->prefix).begin());
      else {
        for (auto& item: map->nested)
          if (item.key == "data") std::ranges::copy(rows, std::as_writable_bytes(std::span{item.data}).begin());
        auto nested = record::encode_untyped_entries(map->nested);
        if (!nested) return false;
        bytes = std::move(*nested);
      }
    }
  }
  if (!changed) return true;
  auto encoded = record::encode_untyped_record(*file, magic);
  return encoded && io::atomic_write(io::native_path(path), std::as_bytes(std::span{*encoded})).has_value();
}

auto detect_untyped_engine(record::UntypedRecordFile const& file) -> script::DetectedEngine {
  auto launch = find_untyped(file, "pathLaunch");
  std::string text(launch.begin(), launch.end());
  if (text.contains('\0') && launch.size() % sizeof(wchar_t) == 0) {
    std::wstring wide(launch.size() / sizeof(wchar_t), L'\0');
    std::ranges::copy(std::as_bytes(launch), std::as_writable_bytes(std::span{wide}).begin());
    text = io::utf8_path(wide);
  }
  for (auto& c: text)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return text.contains("zlabel") ? script::DetectedEngine::zlabel : script::DetectedEngine::ph3sx;
}

[[nodiscard]] auto valid_config(RecordBuffer const& record) -> bool {
  if (record.get_record_as_integer("version") != 1) return false;
  for (auto name: {"version", "modeScreen", "sizeWindow", "fpsType", "padIndex", "mapKey_size"}) {
    if (!record.is_exists(name) && std::string_view(name) == "padIndex") continue;
    if (record.get_entry_type(name) != RecordEntry::type_integer || record.get_entry_size(name) != sizeof(int))
      return false;
  }

  struct Range {
    std::string_view key;
    int              lo{}, hi{};
  };

  for (Range r: {
         Range{"modeScreen",                                  0,                                    1},
         Range{"sizeWindow", Configuration::window_size_640x480, Configuration::window_size_1920x1200},
         Range{   "fpsType",          Configuration::fps_normal,              Configuration::fps_auto},
  }) {
    int const v = record.get_record_as_integer(r.key);
    if (v < r.lo || v > r.hi) return false;
  }
  if (record.is_exists("padIndex")) {
    int const pad = record.get_record_as_integer("padIndex");
    if (pad < 0 || pad >= input::max_pads) return false;
  }
  for (auto name: {"bLogWindow", "bLogFile", "bMouseVisible"}) {
    if (!record.is_exists(name) && std::string_view(name) == "bMouseVisible") continue;
    unsigned char value{};
    if (
      record.get_entry_type(name) != RecordEntry::type_boolean
      || record.get_entry_size(name) != 1
      || !record.get_record(name, value)
      || value > 1
    )
      return false;
  }

  KeyBlock data{};
  if (
    record.get_record_as_integer("mapKey_size") != sizeof(data)
    || record.get_entry_size("mapKey") != sizeof(data)
    || record.get_entry_type("mapKey") != RecordEntry::type_unknown
    || !record.get_record("mapKey", data)
    || !std::cmp_equal(data[0], input::defaults.size())
  )
    return false;
  std::array<bool, input::defaults.size()> seen{};
  for (std::size_t i = 1; i < data.size(); i += 4) {
    auto id = data[i];
    if (id < 0 || std::cmp_greater_equal(id, seen.size()) || std::exchange(seen[static_cast<unsigned>(id)], true))
      return false;
  }
  return true;
}

auto apply_native_fields(RecordBuffer const& record, Configuration& cfg, auto& keys) -> bool {
  KeyBlock data{};
  if (!record.get_record("mapKey", data)) return false;
  cfg.set_screen_mode(record.get_record_as_integer("modeScreen"));
  cfg.set_window_size(record.get_record_as_integer("sizeWindow"));
  cfg.set_fps_type(record.get_record_as_integer("fpsType"));

  for (std::size_t i = 1; i < data.size(); i += 4)
    keys[static_cast<unsigned>(data[i])] = input::VirtualKey(input::Binding{data[i + 1], data[i + 2], data[i + 3]});
  cfg.set_pad_index(record.is_exists("padIndex") ? record.get_record_as_integer("padIndex") : 0);
  cfg.set_log_window(record.get_record_as_boolean("bLogWindow"));
  if (record.is_exists("bLogFile")) cfg.set_log_file(record.get_record_as_boolean("bLogFile"));
  if (record.is_exists("bMouseVisible")) cfg.set_mouse_visible(record.get_record_as_boolean("bMouseVisible"));

  return true;
}

auto write_native_fields(
  RecordBuffer&        record,
  Configuration const& cfg,
  auto const&          keys,
  RecordBuffer const*  original = nullptr
) -> bool {
  KeyBlock data{};
  if (original) {
    if (!original->get_record("mapKey", data)) return false;
    for (std::size_t i = 3; i < data.size(); i += 4) data[i] = cfg.get_pad_index();
  } else {
    data[0] = static_cast<int>(keys.size());
    for (auto [id, vk]: keys | std::views::enumerate) {
      auto i      = 1 + 4 * static_cast<std::size_t>(id);
      data[i]     = static_cast<int>(id);
      data[i + 1] = vk.get_key_code();
      data[i + 2] = cfg.get_pad_index();
      data[i + 3] = vk.get_pad_button();
    }
  }
  return record.set_record_as_integer("version", 1)
      && record.set_record_as_integer("modeScreen", cfg.get_screen_mode())
      && record.set_record_as_integer("sizeWindow", cfg.get_window_size())
      && record.set_record_as_integer("fpsType", cfg.get_fps_type())
      && record.set_record_as_integer("padIndex", cfg.get_pad_index())
      && record.set_record_as_integer("mapKey_size", sizeof(data))
      && record.set_record("mapKey", data.data(), sizeof(data))
      && record.set_record_as_boolean("bLogWindow", cfg.is_log_window())
      && record.set_record_as_boolean("bLogFile", cfg.is_log_file())
      && record.set_record_as_boolean("bMouseVisible", cfg.is_mouse_visible());
}

auto apply_graphics_fields(RecordBuffer& record, Options& graphics) -> void {
  for (auto& [key, setting]: graphics) {
    if (!record.is_exists(key)) continue;
    std::string candidate;
    if (is_flag(key)) {
      unsigned char bit{};
      if (
        record.get_entry_type(key) == RecordEntry::type_boolean
        && record.get_entry_size(key) == 1
        && record.get_record(key, bit)
        && bit <= 1
      )
        candidate = bit ? "1" : "0";
    } else if (record.get_entry_type(key) == RecordEntry::type_string_a) {
      candidate = record.get_record_as_string_a(key);
    }
    if (valid(key, candidate)) setting = candidate;
  }
}
}  // namespace

auto Configuration::load_config_file() -> bool {
  auto const& root = root_;
  mode_screen_     = 1;
  size_window_ = fps_type_ = pad_index_ = 0;
  b_log_window_                         = false;
  b_log_file_                           = true;
  b_mouse_visible_            = true;
  keys_                       = input::defaults;
  native_read_only_           = false;
  detected_engine_            = has_ph3sx_def_keys_ ? script::DetectedEngine::ph3sx : script::DetectedEngine::classic;
  auto const main = root + "dnc_config.dat", native = root + "config.dat";
  graphics = defaults();
  if (unfocused_processing_) graphics["pause_on_blur"] = "0";
  auto const ensure_sizes = [&] {
    if (window_size_list_.empty())
      for (int scale: {4, 5, 6, 8})
        window_size_list_.push_back(
          {std::ranges::min(3840, screen_width_ * scale / 4), std::ranges::min(2160, screen_height_ * scale / 4)}
        );
  };
  if (has_ph3sx_def_keys_) ensure_sizes();
  persisted_.clear_contents();
  invalid_config_    = false;
  auto const primary = query_mtime(main);
  auto const source  = primary.exists ? primary : query_mtime(native);
  if (!source.exists) return false;

  if (auto raw = record::read_untyped_record(native, std::string_view("DNHCNFG\0", 8)); raw) {
    detected_engine_ = detect_untyped_engine(*raw);
    native_read_only_ = true;
    ensure_sizes();
    if (!primary.exists) {
      invalid_config_ = !apply_untyped_fields(*raw, *this, keys_);
      if (invalid_config_) return false;
      graphics["ui_language"] = platform::default_ui_language();
      return true;
    }
  }

  auto load = [](auto const& path, RecordBuffer& record) {
    return record.read_from_file(path) && valid_config(record);
  };
  if (
    !source.modified
    || !load(primary.exists ? main : native, persisted_)
    || !apply_native_fields(persisted_, *this, keys_)
  ) {
    persisted_.clear_contents();
    invalid_config_ = true;
    return false;
  }
  graphics["ui_language"] = platform::default_ui_language();
  if (!primary.exists) set_log_file(true);
  apply_graphics_fields(persisted_, graphics);
  auto const mode = presentation::parse_game_mode(graphics.at("game_mode"));
  if (mode == presentation::GameMode::ph3sx || mode == presentation::GameMode::zlabel) ensure_sizes();
  if (primary.exists && !native_read_only_) {
    auto const   other = query_mtime(native);
    RecordBuffer legacy;
    if (other.modified > primary.modified && load(native, legacy)) {
      if (!apply_native_fields(legacy, *this, keys_) || !write_native_fields(persisted_, *this, keys_, &legacy))
        return false;
    }
  }
  return true;
}

auto Configuration::save(Save mode) -> bool {
  bool const graphics_only = mode == Save::options;
  if (mode != Save::legacy_and_custom && invalid_config_) return false;
  set_pad_index(pad_index_);
  auto data = persisted_;
  data.erase("gpu_boost");
  if (!graphics_only || !data.is_exists("version")) {
    if (!write_native_fields(data, *this, keys_)) return false;
  } else {
    // Keep unrelated saved bindings intact when only graphics options are being edited.
    KeyBlock keys{};
    if (!data.get_record("mapKey", keys)) return false;
    auto const pad = std::ranges::max(0, data.get_record_as_integer("padIndex"));
    for (std::size_t i = 3; i < keys.size(); i += 4) keys[i] = pad;
    if (!data.set_record_as_integer("padIndex", pad) || !data.set_record("mapKey", keys.data(), sizeof(keys)))
      return false;
    if (!data.is_exists("bMouseVisible") && !data.set_record_as_boolean("bMouseVisible", b_mouse_visible_))
      return false;
  }
  for (auto const& [name, setting]: graphics) {
    if (!valid(name, setting)) return false;
    if (!(is_flag(name) ? data.set_record_as_boolean(name, setting == "1")
                        : data.set_record_as_string_a(name, setting)))
      return false;
  }
  if (!valid_config(data)) return false;
  auto save = [&](std::string const& name, RecordBuffer const& value) {
    return value.write_to_file(root_ + name, record::header, true, RecordBuffer::Verify(valid_config));
  };
  if (mode == Save::legacy_and_custom && !native_read_only_) {
    RecordBuffer native;
    if (!write_native_fields(native, *this, keys_) || !save("config.dat", native)) return false;
  }
  if (
    mode == Save::legacy_and_custom
    && native_read_only_
    && (invalid_config_ || !save_untyped(root_ + "config.dat", *this))
  )
    return false;
  if (!save("dnc_config.dat", data)) return false;
  persisted_      = std::move(data);
  invalid_config_ = false;
  return true;
}
}  // namespace engine::config
