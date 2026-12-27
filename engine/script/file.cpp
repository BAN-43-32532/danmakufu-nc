module dnc.engine.script.file;
import std;
import dnc.engine.core.type;
import dnc.engine.asset.unicode;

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
  std::vector<std::byte> bytes;
  bool const loaded = load(path, bytes);
  return open_bytes(bytes) && loaded;
}

auto ScriptTextFile::open_bytes(std::span<std::byte const> bytes) -> bool {
  close();
  clear_lines();
  size_ = bytes.size();
  auto decoded = text::decode_script_text(bytes);
  if (!decoded) return false;
  encoding_ = decoded->encoding;
  if (decoded->text.contains(L"\r\n")) crlf_ = true;
  else if (decoded->text.contains(L'\n')) crlf_ = false;
  else crlf_ = true;
  std::wstring_view input{decoded->text};
  if (input.empty()) return true;
  for (;;) {
    auto end = input.find_first_of(L"\r\n");
    lines_.emplace_back(input.substr(0, end));
    if (end == input.npos) break;
    input.remove_prefix(end);
    input.remove_prefix(input.starts_with(L"\r\n") ? 2 : 1);
    // LF terminates the last line. A lone CR retains the classic trailing empty field.
    if (input.empty() && decoded->text.back() == L'\n') break;
  }
  return true;
}

auto ScriptTextFile::open_write(WriteTarget target) -> bool {
  auto const [path, allowed_root] = target;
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
    if (data.empty()) return true;
    if (!output_.write(size_, std::as_bytes(std::span(data)))) return false;
    size_ += data.size();
    return true;
  };
  auto       effective = encoding_;
  auto const encode_cp{[&](unsigned page) -> std::optional<std::string> {
    auto out{std::string{}};
    for (auto i{0uz}; i < lines_.size(); ++i) {
      if (i) out += crlf_ ? "\r\n" : "\n";
      auto const& line{lines_[i]};
      if (line.empty()) continue;
      auto const mbcs{text::to_codepage(line, page)};
      if (mbcs.empty() || text::from_codepage(mbcs, page) != line) return std::nullopt;
      out += mbcs;
    }
    return out;
  }};
  if (effective == text::Encoding::cp932 || effective == text::Encoding::cp936) {
    auto const page{effective == text::Encoding::cp936 ? 936u : 932u};
    if (auto const mbcs{encode_cp(page)}) return write(*mbcs);
    // Avoid silently corrupting Unicode lines added after loading a legacy file.
    effective = text::Encoding::utf8;
  }
  auto const sep{crlf_ ? std::wstring_view{L"\r\n"} : std::wstring_view{L"\n"}};
  auto const write_utf16{[&](bool big_endian) {
    for (auto i{0uz}; i < lines_.size(); ++i) {
      auto const emit{[&](std::wstring_view piece) {
        if (piece.empty()) return true;
        auto buf{std::string{}};
        buf.reserve(piece.size() * 2uz);
        for (auto const ch: piece) {
          auto const unit{static_cast<std::uint16_t>(ch)};
          auto const lo{static_cast<char>(unit & 0xffu)};
          auto const hi{static_cast<char>(unit >> 8u)};
          if (big_endian) {
            buf.push_back(hi);
            buf.push_back(lo);
          } else {
            buf.push_back(lo);
            buf.push_back(hi);
          }
        }
        return write(buf);
      }};
      if (i && !emit(sep)) return false;
      if (!emit(lines_[i])) return false;
    }
    return true;
  }};
  switch (effective) {
  case text::Encoding::utf8_bom:
    if (!write("\xef\xbb\xbf")) return false;
    break;
  case text::Encoding::utf16_le    : return write_utf16(false);
  case text::Encoding::utf16_le_bom: return write("\xff\xfe") && write_utf16(false);
  case text::Encoding::utf16_be_bom: return write("\xfe\xff") && write_utf16(true);
  default                          : break;
  }
  for (auto i{0uz}; i < lines_.size(); ++i) {
    if (i && !write(crlf_ ? "\r\n" : "\n")) return false;
    auto const utf8{text::to_utf8(lines_[i])};
    if (!utf8 || !write(*utf8)) return false;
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
