module;
#include <version>
#include <windows.h>
module dnc.engine.core.config;
import std;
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
  using namespace std::string_literals;
  std::vector<Choice> list{
    {L"auto"s, true}
  };
  for (auto const& item: Backends::enumerate({}, inspect_gpus)) {
    list.emplace_back(std::wstring(std::from_range, item.name), item.available, item.high_performance, item.integrated);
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
  if (!load_config_file()) {
    graphics = defaults();
    graphics["ui_language"] = platform::default_ui_language();
  }
  text::set_script_codepage(override_page.empty() ? graphics.at("script_codepage") : override_page);
  utility::PropertyFile prop;
  if (!prop.load(io::native_path(root_ + "th_dnh.def"))) return;
  path_package_script_ = io::utf8_path(prop.get_string(L"package.script.main"));
  if (!path_package_script_.empty()) path_package_script_ = root_ + path_package_script_;

  window_title_ = text::to_utf8(prop.get_string(L"window.title")).value_or("");

  screen_width_  = std::clamp(prop.get_integer(L"screen.width", 640), 640, 1920);
  screen_height_ = std::clamp(prop.get_integer(L"screen.height", 480), 480, 1200);
}

namespace {
using KeyBlock = std::array<int, 1 + 4 * input::defaults.size()>;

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

struct FileTime {
  bool                         exists{};
  std::optional<std::uint64_t> modified;
};

auto query_mtime(std::wstring const& path) -> FileTime {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  auto const                physical = io::extended_path(path);
  if (!GetFileAttributesExW(physical.c_str(), GetFileExInfoStandard, &data))
    return {GetLastError() != ERROR_FILE_NOT_FOUND, {}};
  auto const time = data.ftLastWriteTime;
  return {true, (std::uint64_t(time.dwHighDateTime) << 32U) | time.dwLowDateTime};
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
  cfg.set_log_file(record.get_record_as_boolean("bLogFile"));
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
  auto const root = io::native_path(root_);
  mode_screen_     = 1;
  size_window_ = fps_type_ = pad_index_ = 0;
  b_log_window_                         = false;
  b_log_file_                           = true;
  b_mouse_visible_            = true;
  keys_                       = input::defaults;
  auto const main = root + L"dnc_config.dat", native = root + L"config.dat";
  graphics = defaults();
  persisted_.clear_contents();
  invalid_config_    = false;
  auto const primary = query_mtime(main);
  auto const source  = primary.exists ? primary : query_mtime(native);
  if (!source.exists) return false;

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
  if (!primary.exists) graphics["ui_language"] = platform::default_ui_language();
  apply_graphics_fields(persisted_, graphics);
  if (primary.exists) {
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
  auto save = [&](std::wstring const& name, RecordBuffer const& value) {
    return value.write_to_file(io::native_path(root_) + name, record::header, true, RecordBuffer::Verify(valid_config));
  };
  if (mode == Save::legacy_and_custom) {
    RecordBuffer native;
    if (!write_native_fields(native, *this, keys_) || !save(L"config.dat", native)) return false;
  }
  if (!save(L"dnc_config.dat", data)) return false;
  persisted_      = std::move(data);
  invalid_config_ = false;
  return true;
}
}  // namespace engine::config
