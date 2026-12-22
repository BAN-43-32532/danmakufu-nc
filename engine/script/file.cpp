module dnc.engine.script.file;
import std;
import dnc.engine.core.types;
import dnc.engine.assets.unicode;

namespace engine::script {
namespace {
namespace fs = std::filesystem;

auto load(std::wstring_view path, auto& data) -> bool {
  data.clear();
  auto file = io::File::reader(fs::path(path).native());
  if (!file) return false;
  auto size = file->size();
  if (!size || *size > std::numeric_limits<int>::max()) return false;
  data.resize(*size);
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

auto ScriptTextFile::open_read(std::wstring_view path) -> bool {
  close();
  clear_lines();
  size_ = 0;
  std::string bytes;
  if (!load(path, bytes)) return false;
  size_ = bytes.size();
  if (bytes.empty()) return true;
  std::size_t begin = 0;
  while (true) {
    auto const end = bytes.find_first_of("\r\n", begin);
    lines_.push_back(bytes.substr(begin, end - begin));
    if (end == bytes.npos) break;
    begin = end + 1;
    if (bytes[end] == '\r' && begin < bytes.size() && bytes[begin] == '\n') ++begin;
  }
  return true;
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
auto ScriptTextFile::open_write(std::wstring_view path, std::wstring_view allowed_root) -> bool {
  close();
  size_ = 0;
  if (path.empty() || allowed_root.empty() || path.contains(L'\0') || allowed_root.contains(L'\0')) return false;
  std::error_code ec;
  auto            root = fs::canonical(fs::path(allowed_root), ec);
  if (ec || !fs::is_directory(root, ec)) return false;
  fs::path file(path);
  if (file.is_relative()) file = root / file;
  file = fs::weakly_canonical(file, ec);
  if (ec || !file.has_filename() || file.filename().native().find(':') != fs::path::string_type::npos) return false;
  auto const dir = file.parent_path();
  if (!inside(dir, root)) return false;
  fs::create_directories(dir, ec);
  if (ec) return false;
  auto const resolved = fs::canonical(dir, ec);
  if (ec || !inside(resolved, root)) return false;
  if (!io::atomic_write(file.native(), {})) return false;
  auto output = io::File::append(file.native());
  if (!output) return false;
  output_ = std::move(*output);
  return true;
}

auto ScriptTextFile::store() -> bool {
  if (!output_) return false;
  auto write = [&](std::string_view data) {
    if (!output_.write(size_, std::as_bytes(std::span(data)))) return false;
    size_ += data.size();
    return true;
  };
  for (std::size_t i = 0; i < lines_.size(); ++i) {
    if (i && !write("\r\n")) return false;
    if (!write(lines_[i])) return false;
  }
  return true;
}

auto ScriptBinaryFile::open_read(std::wstring_view path) -> bool {
  close();
  return load(path, bytes_);
}

auto ScriptBinaryFile::read_string(std::size_t bytes, text::CodePage page) -> std::wstring {
  auto input = read_bytes(bytes);
  if (input.empty()) return {};
  if (page != text::CodePage::utf16_le && page != text::CodePage::utf16_be) {
    auto const chars = input | std::views::transform([](std::byte value) { return std::bit_cast<char>(value); });
    return text::from_codepage(std::string(std::from_range, chars), std::to_underlying(page));
  }
  std::wstring result;
  result.reserve(bytes / 2);
  for (std::size_t i = 0; i + 1 < input.size(); i += 2) {
    std::uint16_t unit;
    std::memcpy(&unit, &input[i], sizeof unit);
    if ((page == text::CodePage::utf16_be) != (std::endian::native == std::endian::big)) unit = std::byteswap(unit);
    result.push_back(static_cast<wchar_t>(unit));
  }
  return result;
}
}  // namespace engine::script
