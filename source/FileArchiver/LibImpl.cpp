#include <algorithm>
#include <bit>
#include <cstdint>
#include <libdeflate.h>
#include <limits>
#include <memory>
#include <set>
#include <windows.h>

#include "Constant.hpp"
#include "LibImpl.hpp"

namespace archive {
namespace {
static_assert(sizeof(wchar_t) == 2 && std::endian::native == std::endian::little);
using Word            = std::uint32_t;
// Both Woo's file offsets and the record lengths are signed 32-bit values.
constexpr Word limit  = std::numeric_limits<std::int32_t>::max();
constexpr Word header = 20;
static_assert(signature.size() + sizeof(Word) * 2 + 1 == header);

struct Close {
  void operator()(HANDLE handle) const noexcept { CloseHandle(handle); }
};

using Handle = std::unique_ptr<void, Close>;

auto file(Path const& path, bool output) -> Handle {
  auto h = output
           ? CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)
           : CreateFileW(
               path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr
             );
  return Handle{h == INVALID_HANDLE_VALUE ? nullptr : h};
}

auto send(HANDLE out, std::span<std::byte const> bytes) -> bool {
  if (bytes.empty()) return true;
  if (bytes.size() > limit) return false;
  DWORD written{};
  return WriteFile(out, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) && written == bytes.size();
}

auto number(HANDLE out, Word n) -> bool { return send(out, std::as_bytes(std::span(&n, 1))); }

auto text(HANDLE out, std::wstring_view s) -> bool {
  return s.size() <= limit && number(out, static_cast<Word>(s.size())) && send(out, std::as_bytes(std::span(s)));
}

struct Location {
  Word size{}, packed{}, offset{};
};

auto compressible(Path const& path) -> bool {
  static constexpr std::wstring_view media[]{L".jpg", L".png", L".wav", L".ogg", L".mp3"};
  auto ext = path.extension().wstring();
  for (auto& c: ext)
    if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
  return !std::ranges::contains(media, ext);
}

auto payload(HANDLE out, Entry const& entry, Location& row, libdeflate_compressor* codec) -> bool {
  auto          in = file(entry.path, false);
  LARGE_INTEGER length{};
  if (!in || !GetFileSizeEx(in.get(), &length) || length.QuadPart < 0 || length.QuadPart > limit) return false;
  row.size = static_cast<Word>(length.QuadPart);
  if (row.size == 0) return true;
  Handle map{CreateFileMappingW(in.get(), nullptr, PAGE_READONLY, 0, 0, nullptr)};
  if (!map) return false;
  std::unique_ptr<void, decltype(&UnmapViewOfFile)> view{
    MapViewOfFile(map.get(), FILE_MAP_READ, 0, 0, 0), UnmapViewOfFile
  };
  if (!view) return false;
  // Storing plain bytes is valid if compression would expand the payload.
  if (compressible(entry.path)) {
    auto                                     release = [](void* p) { VirtualFree(p, 0, MEM_RELEASE); };
    std::unique_ptr<void, decltype(release)> compressed{
      VirtualAlloc(nullptr, row.size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)
    };
    if (compressed) {
      auto const count = libdeflate_zlib_compress(codec, view.get(), row.size, compressed.get(), row.size);
      if (count > 0 && count < row.size && count * 1032ULL >= row.size) {
        row.packed = static_cast<Word>(count);
        return count <= limit - row.offset && send(out, {static_cast<std::byte const*>(compressed.get()), count});
      }
    }
  }
  return row.size <= limit - row.offset && send(out, {static_cast<std::byte const*>(view.get()), row.size});
}

auto emit(HANDLE out, std::span<Entry const> entries, Word data_start, std::stop_token stop) -> bool {
  std::unique_ptr<libdeflate_compressor, decltype(&libdeflate_free_compressor)> codec{
    libdeflate_alloc_compressor(6), libdeflate_free_compressor
  };
  LARGE_INTEGER pos{};
  pos.QuadPart = data_start;
  if (!codec || !SetFilePointerEx(out, pos, nullptr, FILE_BEGIN)) return false;
  std::vector<Location> rows(entries.size());
  auto                  offset = data_start;
  for (std::size_t i = 0; i < entries.size(); ++i) {
    auto& row  = rows[i];
    row.offset = offset;
    if (stop.stop_requested() || !payload(out, entries[i], row, codec.get())) return false;
    offset += row.packed ? row.packed : row.size;
  }
  std::byte const plain{};
  if (
    !SetFilePointerEx(out, {}, nullptr, FILE_BEGIN)
    || !send(out, std::as_bytes(std::span(signature)))
    || !number(out, static_cast<Word>(entries.size()))
    || !send(out, {&plain, 1})
    || !number(out, 0)
  )
    return false;
  for (std::size_t i = 0; i < entries.size(); ++i) {
    auto const& entry = entries[i];
    auto const& row   = rows[i];
    if (
      !number(out, 24 + 2 * static_cast<Word>(entry.directory.size() + entry.name.size()))
      || !text(out, entry.directory)
      || !text(out, entry.name)
      || !number(out, row.packed ? 1u : 0u)
      || !number(out, row.size)
      || !number(out, row.packed)
      || !number(out, row.offset)
    )
      return false;
  }
  return FlushFileBuffers(out) != FALSE;
}

auto acceptable(Entry const& entry) -> bool {
  auto const& name = entry.name;
  auto const& dir  = entry.directory;
  if (
    name.empty()
    || name == L".."
    || name == L"."
    || name.find_first_of(L"\\/:") != name.npos
    || name.contains(L'\0')
    || dir.contains(L'\0')
    || dir.find_first_of(L"\\:") != dir.npos
  )
    return false;
  if (dir.empty()) return true;
  if (dir.front() == L'/' || dir.back() != L'/' || dir.contains(L"//")) return false;
  return std::ranges::none_of(Path(dir), [](Path const& part) { return part == "." || part == ".."; });
}

auto collect(Selection& files, Path const& path, std::set<std::wstring>& names) -> bool {
  auto const        input = !path.has_filename() && path.has_relative_path() ? path.parent_path() : path;
  auto const        base  = input.parent_path();
  std::vector<Path> work{input};
  while (!work.empty()) {
    auto current = std::move(work.back());
    work.pop_back();
    DWORD const attrs = GetFileAttributesW(current.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) { return false; }
    if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) continue;
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
      std::error_code                     ec;
      std::filesystem::directory_iterator it(current, ec);
      auto const                          first = work.size();
      while (!ec && it != std::filesystem::directory_iterator{}) {
        work.push_back(it->path());
        it.increment(ec);
      }
      if (ec) { return false; }
      std::ranges::sort(std::span(work).subspan(first), std::greater{});
      continue;
    }
    auto const key = current.lexically_relative(base).generic_wstring();
    if (!names.insert(key).second) continue;
    auto name = current.filename().wstring();
    if (name.empty() || key.size() < name.size()) { return false; }
    files.emplace_back(current, key.substr(0, key.size() - name.size()), std::move(name));
  }
  return true;
}
}  // namespace

auto add_many(Selection& files, std::span<Path const> paths) -> bool {
  std::set<std::wstring> names;
  for (auto const& entry: files) names.emplace(entry.directory + entry.name);
  auto const initial  = files.size();
  bool       complete = true;
  for (auto const& path: paths) {
    auto const first = files.size();
    if (!collect(files, path, names)) {
      for (auto const& entry: std::span(files).subspan(first)) names.erase(entry.directory + entry.name);
      files.resize(first);
    }
    if (first == files.size()) complete = false;
  }
  return complete && files.size() != initial;
}

auto add(Selection& files, Path const& path) -> bool { return add_many(files, std::span(&path, 1)); }

auto write(Path const& output, std::span<Entry const> entries, std::stop_token stop) -> bool {
  if (entries.empty() || entries.size() > limit / 28 || stop.stop_requested()) return false;
  auto const attrs = GetFileAttributesW(output.c_str());
  if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
    return false;
  std::set<std::wstring> names;
  Word                   index_end = header;
  for (auto const& e: entries) {
    std::error_code error;
    if (
      !acceptable(e)
      || !names.insert(e.directory + e.name).second
      || (attrs != INVALID_FILE_ATTRIBUTES && (std::filesystem::equivalent(output, e.path, error) || error))
    )
      return false;
    if (e.name.size() > limit / 2 || e.directory.size() > limit / 2) return false;
    auto const bytes = 28 + 2 * (e.name.size() + e.directory.size());
    if (bytes > limit - index_end) return false;
    index_end += static_cast<Word>(bytes);
  }
  auto temp = output;
  temp +=
    std::wstring(L".tmp.") + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetCurrentThreadId());
  auto out = file(temp, true);
  if (!out) return false;
  auto const ok     = emit(out.get(), entries, index_end, stop);
  auto const closed = CloseHandle(out.release());
  if (
    closed
    && ok
    && !stop.stop_requested()
    && MoveFileExW(
      temp.c_str(),
      output.c_str(),
      MOVEFILE_WRITE_THROUGH | (attrs == INVALID_FILE_ATTRIBUTES ? 0u : MOVEFILE_REPLACE_EXISTING)
    )
  )
    return true;
  DeleteFileW(temp.c_str());
  return false;
}
}  // namespace archive
