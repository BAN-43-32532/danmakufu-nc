module dnc.engine.script.file;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;

namespace engine::script {
namespace {
namespace fs = std::filesystem;

auto load(std::wstring_view path, auto& data) -> bool {
  data.clear();
  auto file = io::File::reader(io::native_path(path));
  if (!file) return false;
  auto size = file->size();
  if (!size || *size > std::numeric_limits<int>::max()) return false;
  data.resize(static_cast<std::size_t>(*size));
  if (file->read_exact(0, std::as_writable_bytes(std::span(data)))) return true;
  data.clear();
  return false;
}

auto inside(fs::path dir, fs::path const& root) -> bool {
  std::error_code ec;
  while (!dir.empty()) {
    if (fs::equivalent(dir, root, ec) && !ec) return true;
    if (dir == dir.root_path()) break;
    dir = dir.parent_path();
  }
  return false;
}
}  // namespace

auto ScriptTextFile::open_read(std::wstring_view path, line_format format) -> bool {
  std::vector<std::byte> bytes;
  bool const             loaded = load(path, bytes);
  return open_bytes(bytes, format) && loaded;
}

auto ScriptTextFile::open_bytes(std::span<std::byte const> bytes, line_format format) -> bool {
  close();
  clear_lines();
  size_        = bytes.size();
  auto decoded = text::decode_script_text(bytes);
  if (!decoded) return false;
  encoding_ = decoded->encoding;
  if (format == line_format::extended) {
    crlf_                   = false;
    bool              first = true;
    std::wstring_view rest{decoded->text};
    while (!rest.empty()) {
      auto const end  = rest.find(L'\n');
      auto       line = rest.substr(0, end);
      if (!line.empty() && first) {
        crlf_ = line.back() == L'\r';
        first = false;
      }
      while (line.ends_with(L'\r')) line.remove_suffix(1);
      lines_.emplace_back(line);
      if (end == rest.npos) break;
      rest.remove_prefix(end + 1);
    }
    return true;
  }
  crlf_ = format == line_format::classic || decoded->text.contains(L"\r\n") || !decoded->text.contains(L'\n');
  std::wstring_view input{decoded->text};
  if (input.empty()) return true;
  for (;;) {
    auto end = input.find_first_of(L"\r\n");
    lines_.emplace_back(input.substr(0, end));
    if (end == input.npos) break;
    input.remove_prefix(end);
    input.remove_prefix(input.starts_with(L"\r\n") ? 2 : 1);
    // LF terminates the last line. A lone CR retains the classic trailing empty field.
    if (format != line_format::classic && input.empty() && decoded->text.back() == L'\n') break;
  }
  return true;
}

namespace {
auto writable_path(WriteTarget target) -> io::Path {
  auto const [path, allowed_root] = target;
  if (path.empty() || allowed_root.empty() || path.contains(L'\0') || allowed_root.contains(L'\0')) return {};
  std::error_code ec;
  auto            root = fs::canonical(fs::path(io::native_path(allowed_root)), ec);
  if (ec || !fs::is_directory(root, ec)) return {};
  fs::path file(io::native_path(path));
  if (file.is_relative()) file = root / file;
  file = fs::weakly_canonical(file, ec);
  if (ec || !file.has_filename() || file.filename().native().find(':') != fs::path::string_type::npos) return {};
  auto const dir = file.parent_path();
  if (!inside(dir, root)) return {};
  fs::create_directories(dir, ec);
  if (ec) return {};
  auto const resolved = fs::canonical(dir, ec);
  if (ec || !inside(resolved, root)) return {};
  return file.native();
}
}  // namespace

auto ScriptTextFile::open_write(WriteTarget target) -> bool {
  close();
  size_     = 0;
  auto path = writable_path(target);
  if (path.empty() || !io::atomic_write(path, {})) return false;
  root_   = io::native_path(target.allowed_root);
  output_ = std::move(path);
  return true;
}

auto ScriptTextFile::open_rw(WriteTarget target) -> bool {
  close();
  auto path = writable_path(target);
  if (path.empty()) return false;
  std::error_code ec;
  if (fs::exists(path, ec)) {
    if (!open_read(io::wide_path(path), line_format::extended)) return false;
  } else {
    if (ec || !io::atomic_write(path, {})) return false;
    size_ = 0;
    lines_.clear();
  }
  if (!size_) {
    encoding_ = text::Encoding::utf16_le_bom;
    crlf_     = false;
  }
  root_   = io::native_path(target.allowed_root);
  output_ = std::move(path);
  return true;
}

auto ScriptTextFile::store() -> bool {
  if (!writable() || writable_path({io::wide_path(output_), io::wide_path(root_)}) != output_) return false;
  std::wstring joined{};
  for (std::size_t i{}; i < lines_.size(); ++i) {
    if (i) joined += crlf_ ? L"\r\n" : L"\n";
    joined += lines_[i];
  }

  std::string contents{};
  if (
    encoding_ == text::Encoding::utf16_le
    || encoding_ == text::Encoding::utf16_le_bom
    || encoding_ == text::Encoding::utf16_be_bom
  ) {
    if (encoding_ != text::Encoding::utf16_le) joined.insert(0, 1, L'\ufeff');
    bool const big = encoding_ == text::Encoding::utf16_be_bom;
    if (big != (std::endian::native == std::endian::big))
      for (auto& unit: joined) unit = std::byteswap(unit);
    auto const bytes = std::as_bytes(std::span{joined});
    if (!io::atomic_write(output_, bytes)) return false;
    size_ = bytes.size();
    return true;
  }
  if (encoding_ == text::Encoding::cp932 || encoding_ == text::Encoding::cp936) {
    auto const page = encoding_ == text::Encoding::cp936 ? 936u : 932u;
    contents        = text::to_codepage(joined, page);
    // Fall back to UTF-8 if a new line cannot round-trip through the original code page.
    if (text::from_codepage(contents, page) != joined) contents.clear();
  }
  if (contents.empty()) {
    if (encoding_ == text::Encoding::utf8_bom) joined.insert(0, 1, L'\ufeff');
    auto utf8 = text::to_utf8(joined);
    if (!utf8) return false;
    contents = std::move(*utf8);
  }
  if (!io::atomic_write(output_, std::as_bytes(std::span{contents}))) return false;
  size_ = contents.size();
  return true;
}

auto ScriptBinaryFile::open_rw(WriteTarget target) -> bool {
  close();
  auto path = writable_path(target);
  if (path.empty()) return false;
  std::error_code ec{};
  if (fs::exists(path, ec)) {
    if (!load(io::wide_path(path), bytes_)) return false;
  } else if (ec || !io::atomic_write(path, {})) return false;
  root_   = io::native_path(target.allowed_root);
  output_ = std::move(path);
  return true;
}

auto ScriptBinaryFile::store() -> bool {
  return writable()
      && writable_path({io::wide_path(output_), io::wide_path(root_)}) == output_
      && io::atomic_write(output_, bytes_).has_value();
}

auto ScriptBinaryFile::write_bytes(std::span<std::byte const> data) -> bool {
  if (output_.empty() || data.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()) - cursor_)
    return false;
  // A caller can write back a view obtained from read_bytes(), even across a resize.
  std::vector<std::byte> snapshot{};
  if (
    !data.empty()
    && !bytes_.empty()
    && !std::less{}(data.data(), bytes_.data())
    && std::less{}(data.data(), bytes_.data() + size())
  ) {
    snapshot.assign_range(data);
    data = snapshot;
  }
  auto const end = cursor_ + data.size();
  if (end > size()) bytes_.resize(end);
  std::ranges::copy(data, bytes_.begin() + static_cast<std::ptrdiff_t>(cursor_));
  cursor_ = end;
  return true;
}

auto ScriptBinaryFile::write_string(std::wstring_view value, text::CodePage page) -> bool {
  if (page == text::CodePage::utf16_le || page == text::CodePage::utf16_be) {
    std::wstring units{value};
    if ((page == text::CodePage::utf16_be) != (std::endian::native == std::endian::big))
      for (auto& unit: units) unit = std::byteswap(unit);
    return write_bytes(std::as_bytes(std::span{units}));
  }
  auto const data = text::to_codepage(value, std::to_underlying(page));
  return (value.empty() || !data.empty()) && write_bytes(std::as_bytes(std::span{data}));
}

auto ScriptBinaryFile::open_read(std::wstring_view path) -> bool {
  close();
  return load(io::wide_path(path), bytes_);
}

auto ScriptBinaryFile::read_string(std::size_t bytes, text::CodePage page) -> std::wstring {
  auto input = read_bytes(bytes);
  if (input.empty()) return {};
  if (page != text::CodePage::utf16_le && page != text::CodePage::utf16_be) {
    auto const chars = input | std::views::transform([](std::byte value) { return std::bit_cast<char>(value); });
    return text::from_codepage(std::string(std::from_range, chars), std::to_underlying(page));
  }
  std::wstring result;
  result.reserve(input.size() / 2);
  for (std::size_t i = 0; i + 1 < input.size(); i += 2) {
    auto unit = std::bit_cast<std::uint16_t>(std::array{input[i], input[i + 1]});
    if ((page == text::CodePage::utf16_be) != (std::endian::native == std::endian::big)) unit = std::byteswap(unit);
    result.push_back(static_cast<wchar_t>(unit));
  }
  return result;
}
}  // namespace engine::script
