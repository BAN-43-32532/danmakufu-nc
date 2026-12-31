module dnc.engine.core.config;
import std;
import dnc.engine.graphics.backend;
import dnc.engine.core.directory;
import dnc.engine.core.vfs;
import dnc.engine.platform;
import dnc.engine.core.type;
import dnc.engine.core.utility;
import dnc.engine.core.record;
import dnc.engine.graphics;
import dnc.engine.asset.unicode;

namespace fs     = std::filesystem;
namespace ranges = std::ranges;

namespace engine::config {
using record::RecordBuffer;
using record::RecordEntry;
using Backends = graphics::Backends;

auto enabled(std::string_view value) -> bool { return text::parse_bool_flag(value).value_or(false); }

[[nodiscard]] auto choices(bool inspect_gpus) -> std::vector<Choice> {
  std::vector<Choice> list{
    Choice{.name = "auto", .available = true}
  };
  for (auto const& item: Backends::enumerate({}, inspect_gpus)) {
    list.push_back(
      {.name             = std::string{item.name},
       .available        = item.available,
       .high_performance = item.high_performance,
       .integrated       = item.integrated}
    );
    list.front().high_performance |= item.high_performance;
    list.front().integrated       |= item.integrated;
  }
  return list;
}

auto valid(std::string_view key, std::string_view value) -> bool {
  if (key == "backend") return !value.empty() && Backends::window_flags(value).has_value();
  return engine::presentation::valid_option(key, value);
}

namespace {
// Decide before launching any loaders. A file that only decodes as GBK is
// evidence for all ANSI siblings, including ambiguous shared data keys.
auto script_page(std::string const& root, std::string_view requested) -> std::string_view {
  if (requested != "auto") return requested;
  if (root.empty()) return "cp932";
  bool                     saw_utf8{}, saw_cp932{};
  std::vector<std::string> pending{root};
  while (!pending.empty()) {
    auto const directory = std::move(pending.back());
    pending.pop_back();
    auto entries = io::list_directory(directory);
    if (!entries) continue;
    for (auto const& entry: *entries) {
      if (entry.is_reparse_point || entry.name == "." || entry.name == "..") continue;
      if (entry.is_directory) {
        if (entry.name != "dnc_cache" && !entry.name.starts_with('.')) pending.push_back(directory + entry.name + "/");
        continue;
      }
      if (!entry.is_regular_file) continue;
      auto const suffix = entry.name.rfind('.');
      if (suffix == entry.name.npos) continue;
      auto extension = entry.name.substr(suffix);
      for (auto& c: extension)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
      if (extension != ".dnh" && extension != ".txt" && extension != ".fx") continue;
      auto const bytes = vfs::read_file_bytes(directory + entry.name);
      if (!bytes || bytes->empty()) continue;
      auto const raw = std::string_view{reinterpret_cast<char const*>(bytes->data()), bytes->size()};
      if (extension == ".txt" && !raw.contains("#") && !raw.contains("{") && !raw.contains(";")) continue;
      if (ranges::all_of(raw, [](unsigned char c) { return c > 0 && c < 0x80; })) continue;
      auto const decoded = text::decode_text(*bytes);
      if (!decoded) continue;
      if (decoded->encoding == text::Encoding::cp936) return "cp936";
      if (decoded->encoding == text::Encoding::utf8 || decoded->encoding == text::Encoding::utf8_bom) {
        saw_utf8 = true;
        continue;
      }
      if (decoded->encoding == text::Encoding::cp932) saw_cp932 = true;
      // GBK "汉化" and "简体中文" can also form valid Shift-JIS byte pairs.
      // Confirm the decoded phrase so a substring straddling two characters cannot select GBK.
      if (
        decoded->encoding == text::Encoding::cp932
        && (raw.contains("\xba\xba\xbb\xaf") || raw.contains("\xbc\xf2\xcc\xe5\xd6\xd0\xce\xc4"))
      ) {
        auto const chinese = text::decode_ansi(raw, 936);
        if (chinese && (chinese->contains(L"汉化") || chinese->contains(L"简体中文"))) return "cp936";
      }
    }
  }
  return !saw_cp932 && saw_utf8 ? "utf8" : "cp932";
}
}  // namespace

Configuration::Configuration(std::string root, std::string_view override_page): root_(std::move(root)) {
  if (!root_.empty() && !root_.ends_with('/') && !root_.ends_with('\\')) root_ += '/';
  auto const initial = script_page(root_, override_page.empty() ? "auto" : override_page);
  detected_codepage_ = std::string{initial};
  auto const startup = (override_page.empty() || override_page == "auto") && initial == "utf8" ? "auto" : initial;
  text::set_script_codepage(startup);
  utility::PropertyFile prop;
  if (prop.load(io::resolved_utf8(root_ + "th_dnh.def"))) {
    path_package_script_ = prop.get_string("package.script.main");
    if (!path_package_script_.empty()) path_package_script_ = root_ + path_package_script_;
    window_title_ = prop.get_string("window.title");
    definition_   = {.width = prop.get_integer("screen.width", 640), .height = prop.get_integer("screen.height", 480)};
    definition_sizes_ = prop.get_string("window.size.list");
    standard_fps_     = ranges::max(1, prop.get_integer("standard.fps", 60));
    skip_rate_        = ranges::clamp(prop.get_integer("skip.rate", 20), 1, 50);
    unfocused_processing_ =
      prop.get_string("unfocused.processing") == "true" || prop.get_integer("unfocused.processing") != 0;
    has_standard_fps_def_key_ = prop.has_property("standard.fps");
    has_ph3sx_def_keys_       = prop.has_property("window.size.list")
                             || prop.has_property("unfocused.processing")
                             || prop.has_property("skip.rate")
                             || has_standard_fps_def_key_;
  }

  if (!load_config_file()) { graphics["ui_language"] = platform::default_ui_language(); }
  auto const requested = override_page.empty() ? std::string_view{graphics.at("script_codepage")} : override_page;
  if (requested == "auto" || requested == startup) return;
  text::set_script_codepage(requested);
  // The saved preference becomes available after definition-based engine detection.
  // Reload the two text fields with the same decoder the package will use.
  utility::PropertyFile resolved;
  if (resolved.load(io::resolved_utf8(root_ + "th_dnh.def"))) {
    path_package_script_ = resolved.get_string("package.script.main");
    if (!path_package_script_.empty()) path_package_script_ = root_ + path_package_script_;
    window_title_ = resolved.get_string("window.title");
  }
}

namespace {
using KeyBlock = std::array<int, 1 + 4 * input::defaults.size()>;

template<class T>
auto read_scalar(std::span<char const> data, T& value) -> bool {
  if (data.size() != sizeof(T)) return false;
  ranges::copy(std::as_bytes(data), std::as_writable_bytes(std::span(&value, 1)).begin());
  return true;
}

auto read_size(std::span<char const> bytes, std::uint64_t& value) -> bool {
  if (bytes.size() != 4 && bytes.size() != 8) return false;
  value = 0;
  ranges::copy(std::as_bytes(bytes), std::as_writable_bytes(std::span{&value, 1}).begin());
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
  if (ranges::any_of(file.entries, [](auto const& item) { return item.key == "mapKey_size"; })) {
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
  std::uint8_t  mode_value{};
  std::int32_t  fps_value{}, pad_value{};
  std::uint64_t window{};
  auto const    pad = find_untyped(file, "padIndex");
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
    auto const extent = cfg.window_size_list()[static_cast<std::size_t>(window)];
    int        index{};
    auto&      value = cfg.graphics["window_size"];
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
  auto                       file = record::read_untyped_record(path, {.magic = magic});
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
      if (!ranges::equal(source, target)) {
        ranges::copy(source, target.begin());
        changed = true;
      }
      return true;
    };
    if (name == "fpsType" && !update(cfg.get_fps_type())) return false;
    if (name == "modeScreen" && !update(static_cast<std::uint8_t>(cfg.get_screen_mode()))) return false;
    if (name == "padIndex" && !update(cfg.get_pad_index())) return false;
    if (name == "mapKey") {
      auto const rows = std::as_bytes(std::span{map->rows});
      if (map->prefix) ranges::copy(rows, std::as_writable_bytes(std::span{bytes}).subspan(map->prefix).begin());
      else {
        for (auto& item: map->nested)
          if (item.key == "data") ranges::copy(rows, std::as_writable_bytes(std::span{item.data}).begin());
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

auto detect_archive_header(std::string const& archive_path, std::uint64_t offset)
  -> std::optional<script::DetectedEngine> {
  auto file = io::File::reader(io::native_path(archive_path));
  if (!file) return std::nullopt;
  auto const size = file->size();
  if (!size || *size < offset + 20) return std::nullopt;
  std::array<std::byte, 28> raw{};
  std::size_t const         wanted =
    static_cast<std::size_t>(ranges::min(static_cast<std::uint64_t>(raw.size()), *size - offset));
  if (!file->read_exact(offset, std::span{raw}.first(wanted))) return std::nullopt;
  constexpr std::string_view magic{"DNHARC\0\0", 8};
  {
    std::array<std::byte, 20> hdr{};
    ranges::copy(std::span{raw}.first(hdr.size()), hdr.begin());
    auto [base, step] = vfs::v130_keys({});
    vfs::shift_block_sp(hdr, base, step);
    if (ranges::equal(std::span{hdr}.first(magic.size()), std::as_bytes(std::span{magic})))
      return script::DetectedEngine::ph3sx_130;
  }
  if (wanted == raw.size()) {
    std::array<std::byte, 28> hdr = raw;
    auto [base, step]             = vfs::ph3sx_keys({});
    vfs::shift_block(hdr, base, step);
    if (ranges::equal(std::span{hdr}.first(magic.size()), std::as_bytes(std::span{magic})))
      return script::DetectedEngine::ph3sx;
  }
  return std::nullopt;
}

// An unpacked entry point can identify an extended engine when neither
// configuration format supplies a dialect. Require two different ph3sx
// signatures (or a recognized archive header) and disregard script-defined names.
auto detect_package_engine(std::string const& root, std::string const& path) -> std::optional<script::DetectedEngine> {
  if (path.empty()) return std::nullopt;
  auto file = io::File::reader(io::native_path(path));
  if (!file) return std::nullopt;
  auto const size = file->size();
  if (!size || !*size || *size > 128ull * 1024) return std::nullopt;
  std::vector<char> source(static_cast<std::size_t>(*size));
  if (!file->read_exact(0, std::as_writable_bytes(std::span{source}))) return std::nullopt;
  using utility::Token;

  struct Signature {
    std::wstring_view name;
    unsigned          arguments;
  };

  constexpr auto                        signatures = std::to_array<Signature>({
    {            L"AddArchiveFile", 2},
    {      L"CreateRenderTargetEx", 3},
    {    L"GetArchiveFilePathList", 2},
    {   L"GetConfigWindowSizeList", 0},
    {L"GetConfigVirtualKeyMapping", 1},
    {       L"GetCurrentRenderFps", 0},
    {       L"GetCurrentUpdateFps", 0},
    {     L"SaveRenderedTextureA3", 7},
    {           L"GetScriptStatus", 1}
  });
  std::bitset<signatures.size()>        calls, declarations;
  std::optional<script::DetectedEngine> archive_hint;
  bool                                  early_sx_call{};
  utility::Scanner                      scan{source};
  bool                                  declaring{};
  while (scan.has_next()) {
    auto& token = scan.advance_to_next();
    if (token.type_code() == Token::tk_newline) continue;
    bool const declaration = std::exchange(declaring, false);
    if (token.type_code() != Token::tk_id) continue;
    auto const& name          = token.get_identifier();
    declaring                 = name == L"function" || name == L"task" || name == L"sub";
    auto const match          = ranges::find(signatures, name, &Signature::name);
    bool const is_add_archive = name == L"AddArchiveFile";
    bool const is_as_real     = name == L"as_real";
    if (match == signatures.end() && !is_as_real) continue;
    auto const index = match == signatures.end() ? std::size_t{} : static_cast<std::size_t>(match - signatures.begin());
    if (declaration) {
      if (match != signatures.end()) declarations.set(index);
      continue;
    }
    if (!scan.has_next() || scan.advance_to_next(false).type_code() != Token::tk_openp) continue;
    unsigned      depth{1}, arguments{};
    std::string   archive_rel;
    std::uint64_t archive_offset{};
    while (scan.has_next()) {
      auto&      tok  = scan.advance_to_next(is_add_archive);
      auto const kind = tok.type_code();
      if (kind == Token::tk_newline) continue;
      if (kind == Token::tk_closep || kind == Token::tk_closeb || kind == Token::tk_closec) {
        if (--depth == 0) {
          if (kind == Token::tk_closep) {
            if (match != signatures.end() && arguments == match->arguments) calls.set(index);
            if (is_as_real && arguments == 1) early_sx_call = true;
            if (is_add_archive && !archive_rel.empty() && (arguments == 1 || arguments == 2)) {
              if (auto hint = detect_archive_header(root + archive_rel, archive_offset)) {
                if (*hint == script::DetectedEngine::ph3sx_130) return script::DetectedEngine::ph3sx_130;
                archive_hint = *hint;
              }
            }
          }
          break;
        }
      } else {
        if (depth == 1) {
          if (!arguments) arguments = 1;
          if (kind == Token::tk_comma) ++arguments;
          else if (is_add_archive && arguments == 1 && kind == Token::tk_string && archive_rel.empty()) {
            if (auto utf8 = text::to_utf8(tok.get_string())) {
              std::string_view rel{*utf8};
              while (rel.starts_with("./") || rel.starts_with(".\\") || rel.starts_with('/') || rel.starts_with('\\'))
                rel.remove_prefix(rel.starts_with('.') ? 2 : 1);
              archive_rel = rel;
            }
          } else if (is_add_archive && arguments == 2 && kind == Token::tk_int) {
            auto const value = tok.get_integer();
            if (value >= 0) archive_offset = static_cast<std::uint64_t>(value);
          }
        }
        if (kind == Token::tk_openp || kind == Token::tk_openb || kind == Token::tk_openc) ++depth;
      }
    }
  }
  if (scan.has_error()) return std::nullopt;
  if (archive_hint) return *archive_hint;
  if ((calls & ~declarations).count() >= 2)
    return early_sx_call ? script::DetectedEngine::ph3sx_130 : script::DetectedEngine::ph3sx;
  return std::nullopt;
}

auto detect_untyped_engine(record::UntypedRecordFile const& file) -> script::DetectedEngine {
  auto        launch = find_untyped(file, "pathLaunch");
  std::string text(launch.begin(), launch.end());
  if (text.contains('\0') && launch.size() % sizeof(char16_t) == 0)
    text = io::utf8_path(engine::text::read_utf16(std::as_bytes(launch)));
  for (auto& c: text)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return text.contains("zlabel") ? script::DetectedEngine::zlabel : script::DetectedEngine::ph3sx;
}

auto lower_ascii(std::string_view input) -> std::string {
  std::string out{input};
  for (auto& c: out)
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return out;
}

auto is_zlabel_common_data(fs::path const& file) -> bool {
  auto reader = io::File::reader(file.native());
  if (!reader) return false;
  auto const size = reader->size();
  if (!size || *size < 16) return false;
  std::array<std::byte, 16> header{};
  if (!reader->read_exact(0, std::span{header})) return false;
  constexpr std::string_view magic{"DNHCDR\0\0", 8};
  if (!ranges::equal(std::span{header}.first(magic.size()), std::as_bytes(std::span{magic}))) return false;
  std::uint64_t version{};
  for (unsigned i{}; i < 8; ++i)
    version |= static_cast<std::uint64_t>(std::to_integer<unsigned>(header[8 + i])) << (i * 8U);
  return (version >> 24U) == (record::zlabel_version >> 24U);
}

auto read_pe_major_linker(io::File& reader, std::uint64_t size) -> std::optional<std::uint8_t> {
  if (size < 0x40) return std::nullopt;
  std::array<std::byte, 0x40> dos{};
  if (!reader.read_exact(0, std::span{dos})) return std::nullopt;
  if (dos[0] != std::byte{'M'} || dos[1] != std::byte{'Z'}) return std::nullopt;
  std::uint32_t e_lfanew{};
  for (unsigned i{}; i < 4; ++i)
    e_lfanew |= static_cast<std::uint32_t>(std::to_integer<unsigned>(dos[0x3c + i])) << (i * 8U);
  if (e_lfanew > size || size - e_lfanew < 0x1b) return std::nullopt;
  std::array<std::byte, 0x1b> pe{};
  if (!reader.read_exact(e_lfanew, std::span{pe})) return std::nullopt;
  constexpr std::string_view signature{"PE\0\0", 4};
  if (!ranges::equal(std::span{pe}.first(signature.size()), std::as_bytes(std::span{signature}))) return std::nullopt;
  // PE signature + 20-byte COFF header. Magic and MajorLinkerVersion occupy the first three optional bytes.
  constexpr auto optional_header = 24uz;
  auto const     length          = std::to_integer<unsigned>(pe[20]) | (std::to_integer<unsigned>(pe[21]) << 8u);
  auto const     magic           = std::to_integer<unsigned>(pe[24]) | (std::to_integer<unsigned>(pe[25]) << 8u);
  if (length < 3 || length > size - e_lfanew - optional_header || (magic != 0x10b && magic != 0x20b))
    return std::nullopt;
  return std::to_integer<std::uint8_t>(pe[0x1a]);
}

auto engine_rank(script::DetectedEngine engine) noexcept -> unsigned {
  using enum script::DetectedEngine;
  switch (engine) {
  case ph3      : return 0;
  case woo      : return 1;
  case ph3sx_130: return 2;
  case ph3sx    : return 3;
  case zlabel   : return 4;
  }
  return 0;
}

auto classify_executable(fs::path const& file) -> std::optional<script::DetectedEngine> {
  auto reader = io::File::reader(file.native());
  if (!reader) return std::nullopt;
  auto const size = reader->size();
  if (!size || !read_pe_major_linker(*reader, *size)) return std::nullopt;
  // Stream large PE files, retaining enough overlap for every ASCII or UTF-16 marker.

  constexpr std::size_t      chunk_size{64uz * 1024};
  constexpr std::size_t      overlap{64uz};
  constexpr std::string_view self_marker{"dnc_config.dat"};
  constexpr std::string_view zlabel_tag{"ph3sx-zlabel"};
  constexpr std::string_view u16_zlabel{
    "p\0h\0"
    "3\0s\0x\0-\0z\0l\0a\0b\0e\0l\0",
    24
  };
  constexpr std::string_view sprite_anim{"ObjSpriteAnim"};
  constexpr std::string_view round_base{"round_base\0", 11};
  constexpr std::string_view floor_base{"floor_base\0", 11};
  constexpr std::string_view ceil_base{"ceil_base\0", 10};
  constexpr std::string_view ph3sx_tag{"ph3sx"};
  constexpr std::string_view u16_ph3sx{
    "p\0h\0"
    "3\0s\0x\0",
    10
  };
  constexpr std::string_view sx_window_list{"GetConfigWindowSizeList"};
  constexpr std::string_view sx_rt_ex{"CreateRenderTargetEx"};
  constexpr std::string_view v130_tag{"v1.30"};
  constexpr std::string_view u16_v130{
    "v\0"
    "1\0.\0"
    "3\0"
    "0\0",
    10
  };
  constexpr std::string_view v133_tag{"v1.33"};
  constexpr std::string_view u16_v133{
    "v\0"
    "1\0.\0"
    "3\0"
    "3\0",
    10
  };
  constexpr std::string_view woo_dnh{"dnh_woo"};
  constexpr std::string_view woo_bslash{"_woo\\"};
  constexpr std::string_view woo_slash{"_woo/"};
  constexpr std::string_view woo_edition{"Woo-Edition"};
  constexpr std::string_view woo_open_nf{"open nf"};
  constexpr std::string_view u16_open_nf{"o\0p\0e\0n\0 \0n\0f\0", 14};
  constexpr std::string_view u16_pre{
    "[\0.\0"
    "1\0 \0p\0r\0e\0",
    14
  };
  constexpr std::string_view dnh_def{"th_dnh.def"};
  constexpr std::string_view dnh_name{"TouhouDanmakufu"};
  constexpr std::string_view u16_dnh{"T\0o\0u\0h\0o\0u\0D\0a\0n\0m\0a\0k\0u\0f\0u\0", 30};
  constexpr std::string_view dnh_cnfg{"DNHCNFG"};
  constexpr std::string_view dnh_cfg_dat{"config.dat"};

  std::vector<char> buffer(overlap + chunk_size);
  std::size_t       keep{};
  std::uint64_t     offset{};
  bool              has_zlabel{}, has_round{}, has_floor{}, has_ceil{};
  bool              has_ph3sx{}, has_v130{}, has_v133{};
  bool              has_woo{}, has_classic{};

  while (offset < *size) {
    auto const count = static_cast<std::size_t>(ranges::min(static_cast<std::uint64_t>(chunk_size), *size - offset));
    auto const total = static_cast<std::size_t>(keep + count);
    auto const dest  = std::as_writable_bytes(std::span{buffer}.subspan(keep, count));
    if (!reader->read_exact(offset, dest)) return std::nullopt;
    std::string_view const view{buffer.data(), total};
    if (view.contains(self_marker)) return std::nullopt;
    has_zlabel |= view.contains(zlabel_tag) || view.contains(u16_zlabel) || view.contains(sprite_anim);
    has_round  |= view.contains(round_base);
    has_floor  |= view.contains(floor_base);
    has_ceil   |= view.contains(ceil_base);
    has_ph3sx |=
      view.contains(ph3sx_tag) || view.contains(u16_ph3sx) || view.contains(sx_window_list) || view.contains(sx_rt_ex);
    has_v130    |= view.contains(v130_tag)
                || view.contains(u16_v130)
                || view.contains("v1.31")
                || view.contains(
                  std::string_view{
                    "v\0"
                    "1\0.\0"
                    "3\0"
                    "1\0",
                    10
                  }
                );
    has_v133    |= view.contains(v133_tag) || view.contains(u16_v133);
    has_woo     |= view.contains(woo_dnh)
                || view.contains(woo_bslash)
                || view.contains(woo_slash)
                || view.contains(woo_edition)
                || view.contains(woo_open_nf)
                || view.contains(u16_open_nf);
    has_classic |= view.contains(u16_pre)
                || view.contains(dnh_def)
                || view.contains(dnh_name)
                || view.contains(u16_dnh)
                || view.contains(dnh_cnfg)
                || view.contains(dnh_cfg_dat);
    offset      += count;
    keep         = ranges::min(overlap, view.size());
    ranges::copy(view.substr(view.size() - keep), buffer.begin());
  }
  if (has_zlabel || (has_round && has_floor && has_ceil)) return script::DetectedEngine::zlabel;
  if (has_ph3sx) return (has_v130 && !has_v133) ? script::DetectedEngine::ph3sx_130 : script::DetectedEngine::ph3sx;
  if (has_woo) return script::DetectedEngine::woo;
  // The official open build and Woo both ship with MSVC linker 14.
  if (has_classic) return script::DetectedEngine::ph3;
  return std::nullopt;
}

auto detect_directory_executables(std::string const& root) -> std::optional<script::DetectedEngine> {
  std::error_code ec;
#ifdef __EMSCRIPTEN__
  // Host supplies only PE header and marker evidence outside the script-visible game directory.
  static_cast<void>(root);
  auto const root_path = fs::path{"/dnc-pe"};
#else
  auto const root_path = fs::path{io::native_path(root)};
#endif
  if (!fs::is_directory(root_path, ec) || ec) return std::nullopt;

  auto const excluded = [](std::string_view name) {
    return !name.ends_with(".exe")
        || name.starts_with("dnc")
        || name.contains("archiver")
        || name.contains("launcher")
        || name.starts_with("unins")
        || name.starts_with("setup");
  };
  auto const scan = [&](bool config_tools) -> std::optional<script::DetectedEngine> {
    std::optional<script::DetectedEngine> best;
    for (fs::directory_iterator it{root_path, ec}, end; !ec && it != end; it.increment(ec)) {
      if (!it->is_regular_file(ec) || ec) {
        ec.clear();
        continue;
      }
      auto const name = lower_ascii(io::utf8_path(it->path().filename().native()));
      if (excluded(name) || name.starts_with("config") != config_tools) continue;
      if (auto found = classify_executable(it->path())) {
        if (!best || engine_rank(*found) > engine_rank(*best)) best = *found;
      }
    }
    ec.clear();
    return best;
  };
  if (auto main_exe = scan(false)) return main_exe;
  return scan(true);
}

auto detect_directory_zlabel_data(std::string const& root) -> bool {
  std::error_code ec;
  auto const      root_path = fs::path{io::native_path(root)};
  auto const      scan_dat  = [&](fs::path const& dir) {
    if (!fs::is_directory(dir, ec) || ec) {
      ec.clear();
      return false;
    }
    for (fs::directory_iterator it{dir, ec}, end; !ec && it != end; it.increment(ec)) {
      if (!it->is_regular_file(ec) || ec) {
        ec.clear();
        continue;
      }
      auto const name = lower_ascii(io::utf8_path(it->path().filename().native()));
      if (name.ends_with(".dat") && is_zlabel_common_data(it->path())) return true;
    }
    ec.clear();
    return false;
  };
  return scan_dat(io::resolved((root_path / "data").native(), true)) || scan_dat(root_path);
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
    for (std::size_t id{}; id < keys.size(); ++id) {
      auto const& vk = keys[id];
      auto        i  = 1 + 4 * static_cast<std::size_t>(id);
      data[i]        = static_cast<int>(id);
      data[i + 1]    = vk.get_key_code();
      data[i + 2]    = cfg.get_pad_index();
      data[i + 3]    = vk.get_pad_button();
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

auto Configuration::apply_screen_mode(presentation::GameMode requested) -> void {
  using presentation::GameMode;
  using presentation::WindowExtent;
  auto const mode = script::effective_game_mode(requested, detected_engine_);
  window_size_list_.clear();
  bool const sx = mode == GameMode::ph3sx || mode == GameMode::ph3sx_130;
  if (!sx && mode != GameMode::zlabel) {
    screen_ = {
      .width = ranges::clamp(definition_.width, 640, 1920), .height = ranges::clamp(definition_.height, 480, 1200)
    };
    return;
  }
  int const  minimum{sx ? 150 : 64};
  auto const bounded = [minimum](WindowExtent size) {
    return WindowExtent{
      .width = ranges::clamp(size.width, minimum, 3840), .height = ranges::clamp(size.height, minimum, 2160)
    };
  };
  screen_ = bounded(definition_);
  // Both extended engines search for non-overlapping [0-9]+x[0-9]+ pairs.
  std::string_view rest{definition_sizes_};
  auto const       number = [&rest]() {
    int        result{};
    auto const start  = rest.data();
    auto const parsed = std::from_chars(start, start + rest.size(), result);
    rest.remove_prefix(static_cast<std::size_t>(parsed.ptr - start));
    return parsed.ec == std::errc::result_out_of_range ? std::numeric_limits<int>::max() : result;
  };
  while (!rest.empty()) {
    auto const first = rest.find_first_of("0123456789");
    if (first == rest.npos) break;
    rest.remove_prefix(first);
    int const width{number()};
    if (!rest.starts_with('x')) continue;
    rest.remove_prefix(1);
    if (rest.empty() || rest.front() < '0' || rest.front() > '9') continue;
    window_size_list_.push_back(bounded({.width = width, .height = number()}));
  }
  if (window_size_list_.empty())
    window_size_list_ = {
      { 640, 480},
      { 800, 600},
      { 960, 720},
      {1280, 960}
    };
}

auto Configuration::load_config_file() -> bool {
  auto const& root = root_;
  mode_screen_     = 1;
  size_window_ = fps_type_ = pad_index_ = 0;
  b_log_window_                         = false;
  b_log_file_                           = true;
  b_mouse_visible_                      = true;
  keys_                                 = input::defaults;
  native_read_only_                     = false;
  detected_engine_                      = script::DetectedEngine::ph3;
  auto const main = io::resolved_utf8(root + "dnc_config.dat"), native = io::resolved_utf8(root + "config.dat");
  graphics = defaults();
  if (unfocused_processing_) graphics["pause_on_blur"] = "0";
  persisted_.clear_contents();
  invalid_config_           = false;
  auto const primary        = query_mtime(main);
  auto const original       = query_mtime(native);
  auto const source         = primary.exists ? primary : original;
  auto const exe_engine     = detect_directory_executables(root_);
  auto const zlabel_data    = detect_directory_zlabel_data(root_);
  auto       untyped_raw    = record::read_untyped_record(native, {.magic = std::string_view("DNHCNFG\0", 8)});
  auto const untyped_engine = untyped_raw ? std::optional{detect_untyped_engine(*untyped_raw)} : std::nullopt;
  auto const package_engine = (!original.exists && !has_standard_fps_def_key_)
                              ? detect_package_engine(root_, path_package_script_)
                              : std::nullopt;

  using enum script::DetectedEngine;
  if (exe_engine) {
    detected_engine_ = *exe_engine == ph3sx && package_engine == ph3sx_130 ? ph3sx_130 : *exe_engine;
  } else if (zlabel_data || untyped_engine == zlabel) {
    detected_engine_ = zlabel;
  } else if (package_engine == ph3sx_130) {
    detected_engine_ = ph3sx_130;
  } else if (untyped_engine) {
    detected_engine_ = *untyped_engine;
  } else if (package_engine) {
    detected_engine_ = *package_engine;
  } else if (has_ph3sx_def_keys_) {
    detected_engine_ = ph3sx;
  } else {
    detected_engine_ = ph3;
  }

  native_read_only_ = static_cast<bool>(untyped_raw);
  apply_screen_mode(presentation::GameMode::automatic);
  if (!source.exists) return false;

  std::optional<record::UntypedRecordFile> untyped_native;
  if (untyped_raw) {
    if (!primary.exists) {
      invalid_config_ = !apply_untyped_fields(*untyped_raw, *this, keys_);
      if (invalid_config_) return false;
      graphics["ui_language"] = platform::default_ui_language();
      return true;
    }
    untyped_native = std::move(*untyped_raw);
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
  apply_screen_mode(mode);
  if (primary.exists && !native_read_only_) {
    RecordBuffer legacy;
    if (original.modified > primary.modified && load(native, legacy)) {
      auto const prev_size = size_window_;
      if (!apply_native_fields(legacy, *this, keys_) || !write_native_fields(persisted_, *this, keys_, &legacy))
        return false;
      auto const expected = size_window_ >= 0 && std::cmp_less(size_window_, window_size_list_.size())
                            ? window_size_list_[static_cast<std::size_t>(size_window_)]
                            : presentation::resolve_window_extent({screen_.width, screen_.height, size_window_});
      if (
        size_window_ != prev_size
        || (!graphics["window_size"].empty() && presentation::parse_window_size(graphics["window_size"]) != expected)
      )
        graphics["window_size"].clear();
    }
  } else if (primary.exists && native_read_only_ && untyped_native && original.modified > primary.modified) {
    auto const saved_mode   = mode_screen_;
    auto const saved_size   = size_window_;
    auto const saved_fps    = fps_type_;
    auto const saved_pad    = pad_index_;
    auto const saved_log    = b_log_window_;
    auto const saved_file   = b_log_file_;
    auto const saved_mouse  = b_mouse_visible_;
    auto const saved_keys   = keys_;
    auto const saved_window = graphics["window_size"];
    auto const saved_vsync  = graphics["vsync"];
    if (!(apply_untyped_fields(*untyped_native, *this, keys_) && write_native_fields(persisted_, *this, keys_))) {
      mode_screen_            = saved_mode;
      size_window_            = saved_size;
      fps_type_               = saved_fps;
      pad_index_              = saved_pad;
      b_log_window_           = saved_log;
      b_log_file_             = saved_file;
      b_mouse_visible_        = saved_mouse;
      keys_                   = saved_keys;
      graphics["window_size"] = saved_window;
      graphics["vsync"]       = saved_vsync;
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
    auto const pad = ranges::max(0, data.get_record_as_integer("padIndex"));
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
    return value.write_to_file(io::resolved_utf8(root_ + name), {}, true, RecordBuffer::Verify(valid_config));
  };
  if (mode == Save::legacy_and_custom && !native_read_only_) {
    RecordBuffer native;
    if (!write_native_fields(native, *this, keys_) || !save("config.dat", native)) return false;
  }
  if (
    mode == Save::legacy_and_custom
    && native_read_only_
    && (invalid_config_ || !save_untyped(io::resolved_utf8(root_ + "config.dat"), *this))
  )
    return false;
  if (!save("dnc_config.dat", data)) return false;
  persisted_      = std::move(data);
  invalid_config_ = false;
  return true;
}
}  // namespace engine::config
