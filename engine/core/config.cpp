module;
#include <cstddef>
#include <windows.h>
module dnc.engine.core.config;
import std;
import dnc.engine.core.utility;
import dnc.engine.core.record;
import dnc.engine.graphics;
import dnc.engine.assets.unicode;

namespace engine::config {
using record::RecordBuffer;
using record::RecordEntry;
using Backends = graphics::BackendList<graphics::D3d12Backend, graphics::D3d11Backend, graphics::VulkanBackend>;

bool enabled(std::string_view value) { return text::parse_bool_flag(value).value_or(false); }

[[nodiscard]] auto choices() -> std::vector<Choice> {
  using namespace std::string_literals;
  std::vector<Choice> list{
    {L"auto"s, true}
  };
  for (auto const& item: Backends::enumerate({}))
    list.emplace_back(std::wstring(std::from_range, item.name), item.available);
  return list;
}

auto valid(std::string_view key, std::string_view value) -> bool {
  if (key == "backend") return !value.empty() && Backends::window_flags(value).has_value();
  return engine::presentation::valid_option(key, value);
}

Configuration::Configuration(std::wstring root, std::string_view override_page): root_(std::move(root)) {
  if (!root_.empty() && !root_.ends_with(L'/') && !root_.ends_with(L'\\')) root_ += L'/';
  if (!LoadConfigFile()) graphics = defaults();
  text::set_script_codepage(override_page.empty() ? graphics.at("script_codepage") : override_page);
  utility::PropertyFile prop;
  if (!prop.Load(root_ + L"th_dnh.def")) return;
  pathPackageScript_ = prop.GetString(L"package.script.main");
  if (!pathPackageScript_.empty()) pathPackageScript_ = root_ + pathPackageScript_;

  windowTitle_ = prop.GetString(L"window.title");

  screenWidth_  = std::clamp(prop.GetInteger(L"screen.width", 640), 640, 1920);
  screenHeight_ = std::clamp(prop.GetInteger(L"screen.height", 480), 480, 1200);
}

namespace {
using KeyBlock = std::array<int, 1 + 4 * input::defaults.size()>;

[[nodiscard]] bool validConfig(RecordBuffer const& record) {
  if (record.GetRecordAsInteger("version") != 1) return false;
  for (auto name: {"version", "modeScreen", "sizeWindow", "fpsType", "padIndex", "mapKey_size"}) {
    if (!record.IsExists(name) && std::string_view(name) == "padIndex") continue;
    if (record.GetEntryType(name) != RecordEntry::TYPE_INTEGER || record.GetEntrySize(name) != sizeof(int))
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
    int const v = record.GetRecordAsInteger(r.key);
    if (v < r.lo || v > r.hi) return false;
  }
  if (record.IsExists("padIndex")) {
    int const pad = record.GetRecordAsInteger("padIndex");
    if (pad < 0 || pad >= input::max_pads) return false;
  }
  for (auto name: {"bLogWindow", "bLogFile", "bMouseVisible"}) {
    if (!record.IsExists(name) && std::string_view(name) == "bMouseVisible") continue;
    unsigned char value{};
    if (
      record.GetEntryType(name) != RecordEntry::TYPE_BOOLEAN
      || record.GetEntrySize(name) != 1
      || !record.GetRecord(name, value)
      || value > 1
    )
      return false;
  }

  KeyBlock data{};
  if (
    record.GetRecordAsInteger("mapKey_size") != sizeof(data)
    || record.GetEntrySize("mapKey") != sizeof(data)
    || record.GetEntryType("mapKey") != RecordEntry::TYPE_UNKNOWN
    || !record.GetRecord("mapKey", data)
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
  if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
    return {GetLastError() != ERROR_FILE_NOT_FOUND, {}};
  auto const time = data.ftLastWriteTime;
  return {true, (std::uint64_t(time.dwHighDateTime) << 32U) | time.dwLowDateTime};
}

bool apply_native_fields(RecordBuffer const& record, Configuration& cfg, auto& keys) {
  KeyBlock data{};
  if (!record.GetRecord("mapKey", data)) return false;
  cfg.SetScreenMode(record.GetRecordAsInteger("modeScreen"));
  cfg.SetWindowSize(record.GetRecordAsInteger("sizeWindow"));
  cfg.SetFpsType(record.GetRecordAsInteger("fpsType"));
  if (record.IsExists("padIndex")) cfg.SetPadIndex(record.GetRecordAsInteger("padIndex"));

  for (std::size_t i = 1; i < data.size(); i += 4)
    keys[static_cast<unsigned>(data[i])] = input::VirtualKey(input::Binding{data[i + 1], data[i + 2], data[i + 3]});
  cfg.SetLogWindow(record.GetRecordAsBoolean("bLogWindow"));
  cfg.SetLogFile(record.GetRecordAsBoolean("bLogFile"));
  if (record.IsExists("bMouseVisible")) cfg.SetMouseVisible(record.GetRecordAsBoolean("bMouseVisible"));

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
    if (!original->GetRecord("mapKey", data)) return false;
  } else {
    data[0] = static_cast<int>(keys.size());
    for (auto [id, vk]: keys | std::views::enumerate) {
      auto i      = 1 + 4 * static_cast<std::size_t>(id);
      data[i]     = static_cast<int>(id);
      data[i + 1] = vk.GetKeyCode();
      data[i + 2] = cfg.GetPadIndex();
      data[i + 3] = vk.GetPadButton();
    }
  }
  return record.SetRecordAsInteger("version", 1)
      && record.SetRecordAsInteger("modeScreen", cfg.GetScreenMode())
      && record.SetRecordAsInteger("sizeWindow", cfg.GetWindowSize())
      && record.SetRecordAsInteger("fpsType", cfg.GetFpsType())
      && record.SetRecordAsInteger("padIndex", cfg.GetPadIndex())
      && record.SetRecordAsInteger("mapKey_size", sizeof(data))
      && record.SetRecord("mapKey", data.data(), sizeof(data))
      && record.SetRecordAsBoolean("bLogWindow", cfg.IsLogWindow())
      && record.SetRecordAsBoolean("bLogFile", cfg.IsLogFile())
      && record.SetRecordAsBoolean("bMouseVisible", cfg.IsMouseVisible());
}

void apply_graphics_fields(RecordBuffer& record, Options& graphics) {
  for (auto& [key, setting]: graphics) {
    if (!record.IsExists(key)) continue;
    std::string candidate;
    if (is_flag(key)) {
      unsigned char bit{};
      if (
        record.GetEntryType(key) == RecordEntry::TYPE_BOOLEAN
        && record.GetEntrySize(key) == 1
        && record.GetRecord(key, bit)
        && bit <= 1
      )
        candidate = bit ? "1" : "0";
    } else if (record.GetEntryType(key) == RecordEntry::TYPE_STRING_A) {
      candidate = record.GetRecordAsStringA(key);
    }
    if (valid(key, candidate)) setting = candidate;
  }
}
}  // namespace

bool Configuration::LoadConfigFile() {
  auto const& root = root_;
  modeScreen_      = 1;
  sizeWindow_ = fpsType_ = padIndex_ = 0;
  bLogWindow_ = bLogFile_ = false;
  bMouseVisible_          = true;
  keys_                   = input::defaults;
  auto const main = root + L"dnc_config.dat", native = root + L"config.dat";
  graphics = defaults();
  persisted_.Clear();
  invalidConfig_     = false;
  auto const primary = query_mtime(main);
  auto const source  = primary.exists ? primary : query_mtime(native);
  if (!source.exists) return false;

  auto load = [](auto const& path, RecordBuffer& record) { return record.ReadFromFile(path) && validConfig(record); };
  if (
    !source.modified
    || !load(primary.exists ? main : native, persisted_)
    || !apply_native_fields(persisted_, *this, keys_)
  ) {
    persisted_.Clear();
    invalidConfig_ = true;
    return false;
  }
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

bool Configuration::SaveConfigFile(bool graphicsOnly) {
  if (graphicsOnly && invalidConfig_) return false;
  auto data = persisted_;
  if (!graphicsOnly || !data.IsExists("version")) {
    if (!write_native_fields(data, *this, keys_)) return false;
  } else {
    if (!data.IsExists("padIndex") && !data.SetRecordAsInteger("padIndex", padIndex_)) return false;
    if (!data.IsExists("bMouseVisible") && !data.SetRecordAsBoolean("bMouseVisible", bMouseVisible_)) return false;
  }
  for (auto const& [name, setting]: graphics) {
    if (!valid(name, setting)) return false;
    if (!(is_flag(name) ? data.SetRecordAsBoolean(name, setting == "1") : data.SetRecordAsStringA(name, setting)))
      return false;
  }
  if (!validConfig(data)) return false;
  auto save = [&](std::wstring const& name, RecordBuffer const& value) {
    return value.WriteToFile(root_ + name, record::header, true, RecordBuffer::Verify(validConfig));
  };
  if (!graphicsOnly) {
    RecordBuffer native;
    if (!write_native_fields(native, *this, keys_) || !save(L"config.dat", native)) return false;
  }
  if (!save(L"dnc_config.dat", data)) return false;
  persisted_     = std::move(data);
  invalidConfig_ = false;
  return true;
}
}  // namespace engine::config
