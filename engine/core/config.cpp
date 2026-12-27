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

bool enabled(std::string_view value) { return text::parse_bool_flag(value).value_or(false); }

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
    screen_width_ = std::clamp(prop.get_integer("screen.width", 640), 64, 3840);
    screen_height_ = std::clamp(prop.get_integer("screen.height", 480), 64, 2160);
    standard_fps_ = std::max(1, prop.get_integer("standard.fps", 60));
    skip_rate_ = std::clamp(prop.get_integer("skip.rate", 20), 1, 50);
    unfocused_processing_ = prop.get_string("unfocused.processing", "false") == "true";
    auto sizes = prop.get_string("window.size.list");
    for (auto& ch: sizes)
      if (ch == '\t' || ch == '\r' || ch == '\n' || ch == '\v' || ch == '\f') ch = ' ';
    for (auto token: std::string_view{sizes} | std::views::split(' ')) {
      std::string_view const part{token};
      auto const separator = part.find('x');
      if (separator == part.npos || separator == 0 || separator + 1 == part.size()) continue;
      presentation::WindowExtent extent{};
      auto const width = std::from_chars(part.data(), part.data() + separator, extent.width);
      auto const height = std::from_chars(part.data() + separator + 1, part.data() + part.size(), extent.height);
      if (width.ec == std::errc{} && width.ptr == part.data() + separator && height.ec == std::errc{}
          && height.ptr == part.data() + part.size() && extent.width >= 1 && extent.height >= 1)
        window_size_list_.push_back({std::clamp(extent.width, 64, 3840), std::clamp(extent.height, 64, 2160)});
    }
    has_ph3sx_def_keys_ = prop.has_property("window.size.list") || prop.has_property("unfocused.processing")
                       || prop.has_property("skip.rate") || prop.has_property("standard.fps");
  }
  if (!load_config_file()) {
    graphics = defaults();
    graphics["ui_language"] = platform::default_ui_language();
  }
  text::set_script_codepage(override_page.empty() ? graphics.at("script_codepage") : override_page);
}

namespace {
using KeyBlock = std::array<int, 1 + 4 * input::defaults.size()>;

template<class T>
bool read_scalar(std::span<char const> data, T& value) {
  if (data.size() != sizeof(T)) return false;
  std::ranges::copy(std::as_bytes(data), std::as_writable_bytes(std::span(&value, 1)).begin());
  return true;
}

auto find_untyped(record::UntypedRecordFile const& file, std::string_view key) -> std::span<char const> {
  for (auto const& entry: file.entries)
    if (entry.key == key) return entry.data;
  return {};
}

bool apply_untyped_fields(record::UntypedRecordFile const& file, Configuration& cfg, auto& keys) {
  auto const mode = find_untyped(file, "modeScreen");
  auto const fps  = find_untyped(file, "fpsType");
  auto const size = find_untyped(file, "sizeWindow");
  auto const map_size = find_untyped(file, "mapKey_size");
  auto const map  = find_untyped(file, "mapKey");
  static_assert(std::endian::native == std::endian::little);
  auto read_size = [](std::span<char const> bytes, std::uint64_t& value) {
    if (bytes.size() != 4 && bytes.size() != 8) return false;
    value = 0;
    std::ranges::copy(std::as_bytes(bytes), std::as_writable_bytes(std::span(&value, 1)).begin());
    return true;
  };
  std::uint8_t mode_value{};
  std::int32_t fps_value{}, pad_value{};
  std::uint64_t window{}, length{}, count{};
  auto const pad = find_untyped(file, "padIndex");
  if (!read_scalar(mode, mode_value) || mode_value > 1
      || !read_scalar(fps, fps_value) || fps_value < 0 || fps_value > Configuration::FPS_AUTO
      || (!pad.empty() && (!read_scalar(pad, pad_value) || pad_value < 0 || pad_value >= input::max_pads))
      || !read_size(size, window) || !read_size(map_size, length) || length != map.size()
      || map.size() < keys.size() * 8) return false;
  auto const prefix = map.size() - keys.size() * 8;
  if (!read_size(map.first(prefix), count) || count != keys.size()) return false;
  auto staged = keys;
  std::bitset<input::defaults.size()> seen;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    std::array<std::int16_t, 4> values{};
    std::ranges::copy(std::as_bytes(map.subspan(prefix + i * 8, 8)), std::as_writable_bytes(std::span(values)).begin());
    auto const id = static_cast<std::size_t>(values[0]);
    if (id >= keys.size() || seen.test(id)) return false;
    seen.set(id);
    staged[id] = input::VirtualKey{input::Binding{values[1], values[2], values[3]}};
  }
  cfg.set_screen_mode(mode_value);
  cfg.set_fps_type(fps_value);
  cfg.set_pad_index(pad_value);
  keys = staged;
  if (window < cfg.window_size_list().size()) {
    auto const extent = cfg.window_size_list()[window];
    int index{};
    auto& value = cfg.graphics["window_size"];
    presentation::choose_window({cfg.get_screen_width(), cfg.get_screen_height()}, extent, index, value);
    if (value.empty()) value = presentation::format_window_size(extent);
    cfg.set_window_size(index);
  } else if (cfg.window_size_list().empty() && window <= Configuration::WINDOW_SIZE_1920x1200) {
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

auto detect_untyped_engine(record::UntypedRecordFile const& file) -> script::DetectedEngine {
  auto launch = find_untyped(file, "pathLaunch");
  std::string text(launch.begin(), launch.end());
  for (auto& c: text)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return text.contains("zlabel") ? script::DetectedEngine::zlabel : script::DetectedEngine::ph3sx;
}

[[nodiscard]] bool valid_config(RecordBuffer const& record) {
  if (record.get_record_as_integer("version") != 1) return false;
  for (auto name: {"version", "modeScreen", "sizeWindow", "fpsType", "padIndex", "mapKey_size"}) {
    if (!record.is_exists(name) && std::string_view(name) == "padIndex") continue;
    if (record.get_entry_type(name) != RecordEntry::TYPE_INTEGER || record.get_entry_size(name) != sizeof(int))
      return false;
  }

  struct Range {
    std::string_view key;
    int              lo{}, hi{};
  };

  for (Range r: {
         Range{"modeScreen",                                  0,                                    1},
         Range{"sizeWindow", Configuration::WINDOW_SIZE_640x480, Configuration::WINDOW_SIZE_1920x1200},
         Range{   "fpsType",          Configuration::FPS_NORMAL,              Configuration::FPS_AUTO},
  }) {
    int const v = record.get_record_as_integer(r.key);
    if (v < r.lo || v > r.hi) return false;
  }
  if (record.is_exists("padIndex")) {
    int const pad = record.get_record_as_integer("padIndex");
    if (pad >= input::max_pads) return false;
  }
  for (auto name: {"bLogWindow", "bLogFile", "bMouseVisible"}) {
    if (!record.is_exists(name) && std::string_view(name) == "bMouseVisible") continue;
    unsigned char value{};
    if (
      record.get_entry_type(name) != RecordEntry::TYPE_BOOLEAN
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
    || record.get_entry_type("mapKey") != RecordEntry::TYPE_UNKNOWN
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

bool apply_native_fields(RecordBuffer const& record, Configuration& cfg, auto& keys) {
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

bool write_native_fields(
  RecordBuffer&        record,
  Configuration const& cfg,
  auto const&          keys,
  RecordBuffer const*  original = nullptr
) {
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

void apply_graphics_fields(RecordBuffer& record, Options& graphics) {
  for (auto& [key, setting]: graphics) {
    if (!record.is_exists(key)) continue;
    std::string candidate;
    if (is_flag(key)) {
      unsigned char bit{};
      if (
        record.get_entry_type(key) == RecordEntry::TYPE_BOOLEAN
        && record.get_entry_size(key) == 1
        && record.get_record(key, bit)
        && bit <= 1
      )
        candidate = bit ? "1" : "0";
    } else if (record.get_entry_type(key) == RecordEntry::TYPE_STRING_A) {
      candidate = record.get_record_as_string_a(key);
    }
    if (valid(key, candidate)) setting = candidate;
  }
}
}  // namespace

bool Configuration::load_config_file() {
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
  persisted_.clear_contents();
  invalid_config_    = false;
  auto const primary = query_mtime(main);
  auto const source  = primary.exists ? primary : query_mtime(native);
  if (!source.exists) return false;

  if (auto raw = record::read_untyped_record(native, std::string_view("DNHCNFG\0", 8)); raw) {
    detected_engine_ = detect_untyped_engine(*raw);
    native_read_only_ = true;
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

bool Configuration::save(Save mode) {
  bool const graphics_only = mode == Save::options;
  if (mode != Save::legacy_and_custom && invalid_config_) return false;
  set_pad_index(pad_index_);
  auto data = persisted_;
  data.erase("gpu_boost");
  if (!graphics_only || !data.is_exists("version")) {
    if (!write_native_fields(data, *this, keys_)) return false;
  } else {
    // Keep unrelated saved bindings intact when only graphics options are being edited.
    auto const fps = data.get_record_as_integer("fpsType");
    if ((fps == FPS_1_2 || fps == FPS_1_3) && !data.set_record_as_integer("fpsType", FPS_NORMAL)) return false;
    KeyBlock keys{};
    if (!data.get_record("mapKey", keys)) return false;
    auto const pad = std::max(0, data.get_record_as_integer("padIndex"));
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
  if (!save("dnc_config.dat", data)) return false;
  persisted_      = std::move(data);
  invalid_config_ = false;
  return true;
}
}  // namespace engine::config
