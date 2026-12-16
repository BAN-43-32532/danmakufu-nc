#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <gstd/File.hpp>
#include <source_location>
#include <span>
#include <string>
#include <vector>
#include <zlib.h>
// Import the engine graph after the Woo headers.
#include <gstd/EngineServices.hpp>
import dnh.engine.mesh;
import dnh.engine.vfs;

namespace {
namespace fs = std::filesystem;
using namespace engine;

auto check(bool ok, std::source_location loc = std::source_location::current()) -> void {
  if (!ok) {
    std::fprintf(stderr, "resources check failed at %u\n", loc.line());
    std::abort();
  }
}

auto bytes(auto const& s) { return std::as_bytes(std::span(s.data(), s.size())); }

auto put(fs::path const& path, std::string const& s) -> void {
  std::ofstream f(path, std::ios::binary);
  f.write(s.data(), static_cast<std::streamsize>(s.size()));
  check(bool(f));
}

auto word(std::uint32_t v) -> std::string { return {reinterpret_cast<char const*>(&v), 4}; }

auto block(std::string const& s) -> std::string {
  auto const n = static_cast<unsigned>(s.size());
  check(n < 256);
  auto const  sum = adler32(1, reinterpret_cast<Bytef const*>(s.data()), n);
  std::string z   = "\x78\x01\x01";
  z              += static_cast<char>(n);
  z              += '\0';
  z              += static_cast<char>(~n);
  z              += '\xff';
  z              += s;
  for (int i: {24, 16, 8, 0}) z += static_cast<char>(sum >> i);
  return z;
}

auto archive(bool compressed) -> std::string {
  auto const text = [](std::wstring const& w) {
    return word(static_cast<unsigned>(w.size())) + std::string(reinterpret_cast<char const*>(w.data()), 2 * w.size());
  };
  auto const a      = text(L"dir/") + text(L"A.txt");
  auto const b      = text(L"alt/") + text(L"A.txt");
  auto const z      = block("packed");
  auto const offset = static_cast<unsigned>(20 + a.size() + b.size() + 40 + (compressed ? 11 : 0));
  auto       table  = word(static_cast<unsigned>(a.size()) + 16) + a + word(0) + word(3) + word(0) + word(offset);
  table            += word(static_cast<unsigned>(b.size()) + 16)
                    + b
                    + word(1)
                    + word(6)
                    + word(static_cast<unsigned>(z.size()))
                    + word(offset + 3);
  if (compressed) table = block(table);
  return "ArchiveFile"
       + word(2)
       + char(compressed)
       + word(compressed ? static_cast<unsigned>(table.size()) : 0)
       + table
       + "raw"
       + z;
}

auto verify(result<ByteSource> source, std::string const& expected) -> void {
  check(source && source->size() == expected.size());
  std::array<std::byte, 16> output{};
  auto const                n = source->read(output);
  check(
    n == expected.size() && std::ranges::equal(std::span(output).first(n), bytes(expected)) && !source->read(output)
  );
  check(source->seek(1) && source->read(output) == n - 1 && !source->seek(n + 1));
}

auto archives(fs::path const& root) -> void {
  EngineContext        core;
  auto&                vfs = core.files;
  gstd::EngineServices services{core.log, core.jobs, core.audio, core.files};
  gstd::FileManager    files;
  files.BindJobs(services);
  check(files.Initialize());
  auto const raw = root / "dir/A.txt", packed = root / "alt/A.txt";
  fs::create_directories(raw.parent_path());
  for (bool compressed: {false, true}) {
    auto const pack = root / "pack.dat", second = root / "second.dat";
    auto       data = archive(compressed);
    put(pack, data);
    put(second, data);
    check(files.AddArchiveFile(pack.wstring()) && files.AddArchiveFile(pack.wstring()));
    check(!vfs.mount(second.wstring()));
    check(!vfs.open((root / "alt/a.txt").wstring()));
    auto const entry = vfs.resolve(raw.wstring());
    check(entry && !entry->compressed && entry->offset > 0);
    verify(vfs.open(raw.wstring()), "raw");
    verify(vfs.open(packed.wstring()), "packed");
    auto reader = files.GetFileReader(packed.wstring());
    check(reader != NULL && reader->Open() && reader->IsCompressed() && reader->ReadAllString() == "packed");
    reader->Close();
    put(raw, "loose");
    verify(vfs.open(raw.wstring()), "loose");
    fs::remove(raw);
    auto held = vfs.open(raw.wstring());
    check(files.RemoveArchiveFile(pack.wstring()));
    verify(std::move(held), "raw");
    check(!vfs.open(raw.wstring()));
    data.back() ^= 1;
    put(pack, data);
    check(bool(vfs.mount(pack.wstring())) && !vfs.open(packed.wstring()));
    vfs.clear();
    put(pack, data.substr(0, 26));
    check(!vfs.mount(pack.wstring()));
  }
  auto const file = root / "woo.txt", pack = root / "writer.dat";
  put(file, "writer");
  for (auto kind: {gstd::ArchiveFileEntry::CT_NON, gstd::ArchiveFileEntry::CT_COMPRESS}) {
    gstd::FileArchiver                          writer;
    gstd::ref_count_ptr<gstd::ArchiveFileEntry> member = new gstd::ArchiveFileEntry();
    member->SetName(file.wstring());
    member->SetCompressType(kind);
    writer.AddEntry(member);
    check(writer.CreateArchiveFile(pack.wstring()) && vfs.mount(pack.wstring()));
    verify(vfs.open((root / "elsewhere/woo.txt").wstring()), "writer");
    auto reader = files.GetFileReader((root / "elsewhere/woo.txt").wstring());
    check(reader != NULL && reader->Open() && reader->ReadAllString() == "writer");
    reader->Close();
    vfs.clear();
  }
}

auto models() -> void {
  std::string const src   = R"(Metasequoia Document
Material 1 {
 "test" col(1 0.5 0 1) dif(0.5) amb(1) spc(1) emi(1) power(3) tex("a.png") bump("b.png")
}
Object "visible" {
 visible 15
 vertex 4 {
 0 0 2
 1 0 2
 1 1 2
 0 1 2
 }
 face 3 {
 6 V(0 1 2 3 0 1) M(0)
 4 V(0 1 2 3) M(0) UV(0 0 1 0 1 1 0 1)
 3 V(0 1 2) M(0)
 }
}
Object "hidden" {
 visible 0
 vertex 1 {
 0 0 0
 }
 face 1 {
 3 V(0 0 0) M(0)
 }
}
)";
  auto const        model = mesh::parse_mqo(bytes(src));
  check(model && model->batches.size() == 1 && model->materials.size() == 1);
  auto const& m = model->materials.front();
  check(m.texture == L"a.png" && m.name == L"b.png" && m.surface.diffuse.g == .25f && m.surface.power == 3);
  auto const& v = model->batches.front().vertices;
  check(
    v.size() == 15
    && v[0].position.z == -2
    && v[0].normal.z == 1
    && v[3].uv.x == 1
    && v[4].uv.y == 1
    && v[5].uv.x == 0
    && v[8].position.y == 1
  );
  for (auto const& zero: std::span(v).subspan(9))
    check(zero.position == math::Vec3{} && zero.normal == math::Vec3{} && zero.uv == math::Vec2{});
  auto const wide = std::wstring(L"\ufeff") + std::wstring(src.begin(), src.end());
  check(mesh::parse_mqo(bytes(wide)).has_value());
  for (auto const* path: {"\x93\x8c.png", "\xe6\x9d\xb1.png"}) {
    auto copy = src;
    copy.replace(copy.find("a.png"), 5, path);
    auto const decoded = mesh::parse_mqo(bytes(copy));
    check(decoded && decoded->materials[0].texture == L"東.png");
  }
  auto bad = src;
  bad.replace(bad.find("0 1 2)"), 5, "0 1 9");
  check(!mesh::parse_mqo(bytes(bad)) && !mesh::parse_mqo({}));
}
}  // namespace

auto check_residency() -> void;

auto main() -> int {
  check_residency();
  auto const root = fs::current_path() / ("resources-" + std::to_string(GetCurrentProcessId()));
  check(fs::create_directory(root));
  archives(root);
  models();
  fs::remove_all(root);
  std::puts("VFS slices, compressed table, Woo writer and MQO compatibility passed");
}
