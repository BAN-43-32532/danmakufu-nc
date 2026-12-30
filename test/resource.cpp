#include <version>
#include <cstddef>
#include <cstdint>
#include <libdeflate.h>
#include <windows.h>
import std;
import dnc.engine.core.directory;
import dnc.test.fixture;
import dnc.engine.core;
import dnc.engine.core.type;
import dnc.engine.script.client;
import dnc.engine.session.vfs_host;
import dnc.engine.core.callback;
import dnc.engine.asset.image;
import dnc.engine.asset.mesh;
import dnc.engine.asset.unicode;
import dnc.engine.core.vfs;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
std::string contents(engine::runtime::ResourceReader& reader) {
  std::string s(static_cast<std::size_t>(reader.size()), '\0');
  if (reader.read(std::as_writable_bytes(std::span{s})) != s.size()) std::terminate();
  return s;
}
namespace fs = std::filesystem;
using namespace engine;

auto check(bool ok, std::source_location loc = std::source_location::current()) -> void {
  if (!ok) {
    std::print(std::cerr, "resources check failed at {:d}\n", loc.line());
    std::terminate();
  }
}

auto bytes(auto const& s) { return std::as_bytes(std::span(s.data(), s.size())); }

auto put(fs::path const& path, std::string const& s) -> void { test_files::write(path, s); }

auto word(std::uint32_t v) -> std::string { return {reinterpret_cast<char const*>(&v), 4}; }

auto block(std::string const& s) -> std::string {
  auto const n = static_cast<unsigned>(s.size());
  check(n < 256);
  auto const  sum = libdeflate_adler32(1, s.data(), n);
  std::string z   = "\x78\x01\x01";
  z              += static_cast<char>(n);
  z              += '\0';
  z              += static_cast<char>(~n);
  z              += '\xff';
  z              += s;
  for (int i: {24, 16, 8, 0}) z += static_cast<char>(sum >> i);
  return z;
}

auto archive(
  bool             compressed,
  bool             ansi   = false,
  bool             mixed  = false,
  std::string_view first  = "\x93\x8c",
  std::string_view second = "\x93\x8c"
) -> std::string {
  auto const text = [](std::wstring_view w) {
    auto encoded = word(static_cast<unsigned>(w.size()));
    for (auto byte: std::as_bytes(std::span{w})) encoded.push_back(static_cast<char>(byte));
    return encoded;
  };
  auto const legacy = [](std::string_view dir) { return word(3) + std::string(dir) + "/" + word(6) + "\x90\xbc.txt"; };
  auto const a      = ansi ? legacy(first) : text(L"dir/") + text(L"A.txt");
  auto const b      = ansi && !mixed ? legacy(second) : text(L"alt/") + text(L"A.txt");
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
       + static_cast<char>(compressed)
       + word(compressed ? static_cast<unsigned>(table.size()) : 0)
       + table
       + "raw"
       + z;
}

auto verify(result<ByteSource> source, std::string const& expected) -> void {
  check(source && source->size() == expected.size());
  std::array<std::byte, 16> output{};
  auto const                n = source->read(output);
  check(n == expected.size() && ranges::equal(std::span(output).first(n), bytes(expected)) && !source->read(output));
  check(source->seek(1) && source->read(output) == n - 1 && !source->seek(n + 1));
}

auto extended_paths(fs::path const& root) -> void {
  using io::extended_path;
  check(extended_path({}).empty());
  for (auto const* name: {LR"(\\?\C:\a/../b)", LR"(\\.\NUL)", L"NUL", L"short/../file.txt"})
    check(extended_path(name) == name);
  auto const part       = std::wstring(118, L'x');
  auto const short_name = L"C:/" + part + L"/" + part.substr(1);
  check(short_name.size() == 239 && extended_path(short_name) == short_name);
  auto const tail = part + L"\\" + part;
  check(extended_path(L"C:/tmp/../" + part + L"/" + part) == LR"(\\?\C:\)" + tail);
  check(extended_path(L"//server/share/" + part + L"/" + part) == LR"(\\?\UNC\server\share\)" + tail);
  check(extended_path(L"C:/" + part + L"/" + part + L"/../../a") == L"C:/" + part + L"/" + part + L"/../../a");

  auto dir = root;
  while (dir.native().size() <= 270) dir /= L"deep-folder-0123456789";
  check(io::directories(dir.native()));
  auto const loose   = (dir / "test.dnh").wstring();
  auto const pack    = (dir / "test.dat").wstring();
  auto const entry   = (dir / "alt/A.txt").wstring();
  auto const logical = [](std::wstring_view name) { return !name.contains(LR"(\\?\)"); };
  check(io::atomic_write(loose, bytes(std::string_view("abc"))).has_value());
  check(!io::atomic_write(loose, {}, false, {}, [&](io::Path const& temp) {
    check(logical(temp));
    return false;
  }));
  {
    auto out = io::File::append(loose);
    check(out && out->write(3, bytes(std::string_view("def"))) && out->close());
    check(io::file_size(loose) == 6);
    auto                in = io::File::reader(loose);
    std::array<char, 6> buffer{};
    check(in && in->read_exact(0, std::as_writable_bytes(std::span(buffer))) && in->close());
    check(std::string_view(buffer) == "abcdef");
  }
  check(io::atomic_write(pack, bytes(archive(true))).has_value());
  {
    EngineContext    core;
    runtime::VfsHost files(io::utf8_path(dir.wstring()) + "\\");
    files.bind(core.jobs, core.files, nullptr);
    std::string conflict;
    check(files.mount(io::utf8_path(pack), conflict).has_value() && files.mounted(io::utf8_path(pack)));
    verify(core.files.open(engine::io::utf8_path(entry)), "packed");
    auto const resolved = core.files.resolve(engine::io::utf8_path(entry));
    check(resolved && logical(io::native_path(resolved->path)));
    runtime::IncludeBatch batch;
    for (auto const& name: {loose, entry}) {
      auto reader = files.resolve(io::utf8_path(name));
      check(reader && logical(io::native_path(reader->backing())));
      auto const input = files.include(io::utf8_path(name), runtime::ReadMode::raw, batch);
      check(input && std::string_view(input->bytes) == (name == loose ? "abcdef" : "packed"));
    }
    check(!batch.archives.empty());
    for (auto const& [name, id]: batch.archives) check(logical(io::native_path(name)) && id.valid());
    auto const listing = runtime::script_listing(dir.wstring() + L"\\", false);
    check(listing.size() == 2 && ranges::contains(listing, loose) && ranges::contains(listing, pack));
    check(ranges::all_of(listing, logical));
    files.clear();
  }
  check(DeleteFileW(extended_path(loose).c_str()) && DeleteFileW(extended_path(pack).c_str()));
  for (; dir != root; dir = dir.parent_path()) check(RemoveDirectoryW(extended_path(dir.native()).c_str()));
}

auto native_files(fs::path const& root) -> void {
  auto const dir = root / L"資料" / L"中文";
  check(vfs::create_directories(engine::io::utf8_path(dir.native())));
  auto const path  = dir / L"試験.dat";
  auto const first = std::string("abcdef");
  check(vfs::write_file_atomic(engine::io::utf8_path(path.native()), bytes(first)));
  auto slice = ByteSource::file(path.c_str(), {1, 4});
  check(slice && !ByteSource::file(path.c_str(), {4, 3}));
  slice.set_read_limit(1);
  auto output = std::vector<std::byte>(6);
  check(slice.read(output) == 4 && ranges::equal(std::span(output).first(4), bytes(first).subspan(1, 4)));
  check(slice.seek(4) && !slice.read(output) && !slice.seek(5));
  slice     = {};
  auto lock = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  check(lock != INVALID_HANDLE_VALUE);
  check(!vfs::write_file_atomic(engine::io::utf8_path(path.native()), {}));
  CloseHandle(lock);
  auto const original = vfs::read_file_bytes(engine::io::utf8_path(path.native()), first.size());
  check(original && ranges::equal(*original, bytes(first)));
  check(!vfs::read_file_bytes(engine::io::utf8_path(path.native()), first.size() + 1));
  check(vfs::write_file_atomic(engine::io::utf8_path(path.native()), {}, false));
  auto const empty = vfs::read_file_bytes(engine::io::utf8_path(path.native()));
  check(empty && empty->empty());
  check(ranges::distance(fs::directory_iterator(dir)) == 1);
}

auto archives(fs::path const& root) -> void {
  EngineContext    core;
  auto&            vfs = core.files;
  runtime::VfsHost files;
  files.bind(core.jobs, vfs, nullptr);
  std::string conflict;
  auto        mount = [&](std::string const& path, std::uint64_t* ticket = nullptr) {
    return files.mount(path, conflict, ticket).has_value();
  };
  auto const  target = (root / "atomic.dat").wstring();
  std::string first = "durable", second_write = "replaced";
  check(engine::vfs::write_file_atomic(engine::io::utf8_path(target), bytes(first)));
  verify(vfs.open(engine::io::utf8_path(target)), first);
  check(engine::vfs::write_file_atomic(engine::io::utf8_path(target), bytes(second_write), false));
  verify(vfs.open(engine::io::utf8_path(target)), second_write);
  check(!engine::vfs::write_file_atomic("", bytes(first), false));
  auto const raw = root / "dir/A.txt", packed = root / "alt/A.txt";
  fs::create_directories(raw.parent_path());
  for (bool compressed: {false, true}) {
    auto const pack = root / "pack.dat", second = root / "second.dat";
    put(pack, archive(compressed, true));
    auto entries = vfs::index_archive(engine::io::utf8_path(pack.wstring()));
    check(entries && entries->size() == 2);
    for (auto const& entry: *entries) {
      check(entry.directory == "東/" && entry.name == "西.txt");
      auto                   expected = entry.compressed ? std::string("packed") : std::string("raw");
      std::vector<std::byte> decoded(expected.size());
      check(entry.read(decoded) && ranges::equal(decoded, bytes(expected)));
    }
    check(mount(engine::io::utf8_path(pack.wstring())) && files.narrow_archives_only());
    put(second, archive(compressed));
    check(mount(engine::io::utf8_path(second.wstring())) && !files.narrow_archives_only());
    files.unmount(engine::io::utf8_path(second.wstring()));
    check(files.narrow_archives_only());
    files.unmount(engine::io::utf8_path(pack.wstring()));
    check(!files.narrow_archives_only());
    put(pack, archive(compressed, true, true));
    check(!vfs::index_archive(engine::io::utf8_path(pack.wstring())));
    auto damaged = archive(compressed, true);
    damaged[20]  = static_cast<char>(127);
    put(pack, damaged);
    check(!vfs::index_archive(engine::io::utf8_path(pack.wstring())));
    auto data = archive(compressed);
    put(pack, data);
    put(second, data);
    auto const    path    = io::utf8_path(pack.wstring());
    auto const    alias   = io::utf8_path((root / "." / "pack.dat").wstring());
    auto const    initial = files.epoch();
    std::uint64_t version{};
    check(!files.mounted(path) && mount(path, &version));
    check(version > initial && files.epoch() == version && files.mounted(path));
    check(mount(path) && mount(alias));
    check(files.epoch() == version && files.mounted(alias));
    check(!vfs.mount(engine::io::utf8_path(second.wstring())));
    check(!vfs.open(engine::io::utf8_path((root / "alt/a.txt").wstring())));
    auto const entry = vfs.resolve(engine::io::utf8_path(raw.wstring()));
    check(entry && !entry->compressed && entry->offset > 0);
    verify(vfs.open(engine::io::utf8_path(raw.wstring())), "raw");
    verify(vfs.open(engine::io::utf8_path(packed.wstring())), "packed");
    auto reader = files.resolve(engine::io::utf8_path(packed.wstring()));
    check(reader && reader->open() && reader->compressed() && contents(*reader) == "packed");
    reader->close();
    put(raw, "loose");
    verify(vfs.open(engine::io::utf8_path(raw.wstring())), "loose");
    fs::remove(raw);
    auto held = vfs.open(engine::io::utf8_path(raw.wstring()));
    files.unmount(engine::io::utf8_path(pack.wstring()));
    check(!files.mounted(engine::io::utf8_path(pack.wstring())));
    verify(std::move(held), "raw");
    check(!vfs.open(engine::io::utf8_path(raw.wstring())));
    check(files.epoch() > version && !files.mounted(path) && !files.mounted(alias));
    check(mount(alias, &version) && files.mounted(alias));
    verify(vfs.open(engine::io::utf8_path(raw.wstring())), "raw");
    files.clear();
    check(files.epoch() > version && !files.mounted(alias) && !vfs.open(engine::io::utf8_path(raw.wstring())));
    data.back() ^= 1;
    put(pack, data);
    check(
      vfs.mount(engine::io::utf8_path(pack.wstring())).value_or(false)
      && !vfs.open(engine::io::utf8_path(packed.wstring()))
    );
    check(!vfs.mount(engine::io::utf8_path((pack.parent_path() / L"." / pack.filename()).wstring())).value_or(true));
    vfs.clear();
    put(pack, data.substr(0, 26));
    check(!vfs.mount(engine::io::utf8_path(pack.wstring())));
  }
  auto const unc = vfs::split_path("\\\\server\\share\\目录\\test.png");
  check(unc.drive == "\\\\server\\share" && unc.dir == "\\目录\\" && unc.name == "test" && unc.ext == ".png");
  check(vfs::canonicalize_path("C:/中文/a/../b/./c.dnh") == "C:\\中文\\b\\c.dnh");
  {
    auto const prev = text::script_codepage();
    text::set_script_codepage("cp936");
    auto const gbk_pack  = root / "gbk_pack.dat";
    auto const gbk_entry = word(3) + "\xd6\xd0/" + word(6) + "\xce\xc4.txt";
    auto const gbk_off   = static_cast<unsigned>(40 + gbk_entry.size());
    auto const gbk_tbl =
      word(static_cast<unsigned>(gbk_entry.size()) + 16) + gbk_entry + word(0) + word(3) + word(0) + word(gbk_off);
    put(gbk_pack, "ArchiveFile" + word(1) + '\0' + word(0) + gbk_tbl + "ok!");
    auto const gbk_entries = vfs::inspect_index(io::utf8_path(gbk_pack.native()), vfs::IndexEncoding::cp936);
    check(
      gbk_entries
      && gbk_entries->entries.size() == 1
      && gbk_entries->entries[0].directory == "中/"
      && gbk_entries->entries[0].name == "文.txt"
    );
    text::set_script_codepage("auto");
    auto const ambiguous = vfs::index_archive(engine::io::utf8_path(gbk_pack.wstring()));
    check(ambiguous && ambiguous->at(0).directory == "ﾖﾐ/");
    for (bool compressed: {false, true}) {
      put(gbk_pack, archive(compressed, true, false, "\xd6\xd0", "\xc1\xfa"));
      auto const detected = vfs::index_archive(engine::io::utf8_path(gbk_pack.wstring()));
      check(
        detected && detected->size() == 2 && (*detected)[0].directory == "中/" && (*detected)[1].directory == "龙/"
      );
      text::set_script_codepage("cp932");
      check(!vfs::inspect_index(io::utf8_path(gbk_pack.native()), vfs::IndexEncoding::cp932));
      check(vfs::index_archive(io::utf8_path(gbk_pack.native())).has_value());
      text::set_script_codepage("auto");
      put(gbk_pack, archive(compressed, true, false, "\x81\x30", "\xc1\xfa"));
      check(!vfs::index_archive(engine::io::utf8_path(gbk_pack.wstring())));
    }
    text::set_script_codepage(
      prev == text::CodepagePreference::cp936   ? "cp936"
      : prev == text::CodepagePreference::cp932 ? "cp932"
                                                : "auto"
    );
  }
  {
    auto const dup = root / "dup_slash.dat";
    put(dup, archive(false));
    check(mount(engine::io::utf8_path(dup.wstring())));
    auto const mixed_root = "C:\\MOD\\";
    verify(vfs.open("c:/mod/alt/A.txt", mixed_root), "packed");
    vfs.clear();
  }
  {
    auto const path = root / "collision.dat";

    struct Asset {
      std::wstring_view dir, name;
      std::string       payload;
    };

    std::array const assets{
      Asset{     L"media/sound/bgm/", L"bgm_title.ogg",       "new"},
      Asset{ L"media/sound/bgm_old/", L"bgm_title.ogg",       "old"},
      Asset{ L"media/sound/old_bgm/", L"bgm_title.ogg", "alternate"},
      Asset{L"media/img/face/sanae/",    L"face_0.png",     "sanae"},
      Asset{L"media/img/face/reimu/",    L"face_0.png",     "reimu"},
      Asset{                 L"bgm/", L"bgm_title.ogg",     "short"}
    };
    auto field = [](std::wstring_view name) {
      auto data = word(static_cast<unsigned>(name.size()));
      for (auto b: std::as_bytes(std::span(name))) data.push_back(static_cast<char>(b));
      return data;
    };
    std::string table  = "ArchiveFile" + word(assets.size()) + '\0' + word(0), payload;
    auto        offset = table.size();
    for (auto const& a: assets) offset += 20 + field(a.dir).size() + field(a.name).size();
    for (auto const& a: assets) {
      auto meta = field(a.dir) + field(a.name);
      table    += word(static_cast<unsigned>(meta.size() + 16))
                + meta
                + word(0)
                + word(static_cast<unsigned>(a.payload.size()))
                + word(0)
                + word(static_cast<unsigned>(offset));
      payload  += a.payload;
      offset   += a.payload.size();
    }
    put(path, table + payload);
    check(mount(io::utf8_path(path.native())));
    for (auto const& base: {std::string{"C:/a/b/"}, "C:/" + std::string(80, 'x') + "/"}) {
      for (auto const& a: assets) {
        auto rel = io::utf8_path(a.dir) + io::utf8_path(a.name);
        for (auto const& query: {rel, "./" + rel, base + rel, "prefix/" + rel}) {
          auto hit = vfs.resolve(query, base);
          check(hit && hit->directory == io::utf8_path(a.dir));
          verify(vfs.open(query, base), a.payload);
        }
      }
      verify(vfs.open("media\\SOUND\\bgm_old\\..\\BGM\\BGM_TITLE.ogg", base), "new");
      check(!vfs.resolve("other/old_bgm/bgm_title.ogg", base));
      check(!vfs.resolve("media/img/face/unknown/face_0.png", base));
      check(vfs.has_directory("media/./img/face/REIMU/", base));
      check(vfs.has_directory(base + "MEDIA/sound/../img/face", base));
      check(!vfs.has_directory(base + "media/img/fac", base));
    }
    auto local = root / "media" / "sound" / "bgm";
    fs::create_directories(local);
    put(local / "bgm_title.ogg", "override");
    verify(vfs.open("media/sound/bgm/bgm_title.ogg", io::utf8_path(root.native())), "override");
    vfs.clear();
  }
  {
    // Two distinct archives with the same basename in different subdirectories must coexist.
    auto make_one = [&](std::wstring_view dir, std::wstring_view name, std::string payload) {
      auto field = [](std::wstring_view s) {
        auto data = word(static_cast<unsigned>(s.size()));
        for (auto b: std::as_bytes(std::span(s))) data.push_back(static_cast<char>(b));
        return data;
      };
      auto       meta = field(dir) + field(name);
      auto const off  = static_cast<unsigned>(40 + meta.size());
      return "ArchiveFile"
           + word(1)
           + '\0'
           + word(0)
           + word(static_cast<unsigned>(meta.size() + 16))
           + meta
           + word(0)
           + word(static_cast<unsigned>(payload.size()))
           + word(0)
           + word(off)
           + payload;
    };
    auto const pack_a = root / "split_a.dat", pack_b = root / "split_b.dat", pack_dup = root / "split_dup.dat";
    put(pack_a, make_one(L"bgm/a/", L"bgm_title.ogg", "alpha"));
    put(pack_b, make_one(L"bgm/b/", L"bgm_title.ogg", "beta"));
    put(pack_dup, make_one(L"BGM/A/", L"BGM_TITLE.OGG", "dup"));
    check(mount(io::utf8_path(pack_a.native())));
    // Unique basename lookup is case-insensitive when only one archive entry shares it.
    verify(vfs.open("unused/BGM_TITLE.OGG", "C:/mod/"), "alpha");
    check(mount(io::utf8_path(pack_b.native())));
    check(!vfs.mount(io::utf8_path(pack_dup.native())));
    verify(vfs.open("bgm/a/bgm_title.ogg", "C:/mod/"), "alpha");
    verify(vfs.open("bgm/b/bgm_title.ogg", "C:/mod/"), "beta");
    check(vfs.unmount(io::utf8_path(pack_a.native())));
    // After unmounting pack_a, only pack_b's entry remains, so unique-basename fallback resolves to "beta".
    verify(vfs.open("bgm/a/bgm_title.ogg", "C:/mod/"), "beta");
    verify(vfs.open("bgm/b/bgm_title.ogg", "C:/mod/"), "beta");
    vfs.clear();
  }
  {
    // Loose relative file lookup must still fall back to CWD when absent under module root.
    auto const rel_dir = std::format("vfs-cwd-{}", test_files::process_id());
    check(fs::create_directory(rel_dir));
    put(fs::path{rel_dir} / "probe.txt", "cwd");
    verify(vfs.open(rel_dir + "/probe.txt", "C:/nonexistent_module_root/"), "cwd");
    fs::remove_all(rel_dir);
  }
  auto const file = root / "woo.txt", pack = root / "writer.dat";
  put(file, "writer");
  for (bool compressed: {true, false}) {
    auto        field = std::wstring_view(L"woo.txt");
    std::string meta  = word(0) + word(7);
    for (auto b: std::as_bytes(std::span(field))) meta.push_back(static_cast<char>(b));
    auto payload = compressed ? block("writer") : std::string("writer");
    put(
      pack,
      "ArchiveFile"
        + word(1)
        + '\0'
        + word(0)
        + word(static_cast<unsigned>(meta.size() + 16))
        + meta
        + word(compressed)
        + word(6)
        + word(compressed ? static_cast<unsigned>(payload.size()) : 0)
        + word(static_cast<unsigned>(40 + meta.size()))
        + payload
    );
    check(mount(engine::io::utf8_path(pack.wstring())));
    verify(vfs.open(engine::io::utf8_path((root / "elsewhere/woo.txt").wstring())), "writer");
    auto reader = files.resolve(engine::io::utf8_path((root / "elsewhere/woo.txt").wstring()));
    check(reader && reader->open() && contents(*reader) == "writer");
    reader->close();
    vfs.clear();
  }
}

auto extended_models() -> void {
  std::string src{R"(Material 1 {
 "base" col(1 0.5 1 0.5) dif(1) amb(1) spc(1) emi(1) tex("base.png")
}
Object "pentagon" {
 color 0.5 0.5 0
 color_type 1
 vertex 5 {
 0 0 1
 2 0 1
 2 1 1
 1 2 1
 0 1 1
 }
 face 2 {
 5 V(0 1 2 3 4) M(0) UV(0 0 1 0 2 0 3 0 4 0)
 4 V(0 1 2 3) M(0) UV(0 0 1 0 2 0 3 0)
 }
}
Object "uncolored" {
 color 0 0 0
 color_type 0
 vertex 3 {
 0 0 0
 1 0 0
 0 1 0
 }
 face 1 {
 3 V(0 1 2) M(0)
 }
}
)"};
  auto const  model = mesh::parse_mqo(bytes(src));
  check(model && model->materials.size() == 2 && model->batches.size() == 2);
  check(model->batches[0].material == 1 && model->batches[1].material == 0);
  auto const& tinted = model->materials[1];
  auto const& base   = model->materials[0].surface.diffuse;
  check(tinted.texture == L"base.png" && base.r == 1 && base.g == .5f);
  check(tinted.surface.diffuse.r == .5f && tinted.surface.ambient.g == .25f && tinted.surface.emissive.b == 0);
  check(tinted.surface.diffuse.a == base.a);
  auto const& vertices = model->batches[0].vertices;
  auto const  indices  = std::array{0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 1, 3, 1, 2, 3};
  check(vertices.size() == indices.size());
  for (std::size_t i{}; i < indices.size(); ++i)
    check(
      vertices[i].uv.x == static_cast<float>(indices[i]) && vertices[i].position.z == -1 && vertices[i].normal.z == 1
    );
  auto const pos = src.rfind("M(0)");
  src.replace(pos, 4, "M(1)");
  check(!mesh::parse_mqo(bytes(src)));
  src.replace(pos, 4, "M(-2)");
  for (auto mode: {mesh::MqoMode::classic, mesh::MqoMode::extended}) check(!mesh::parse_mqo(bytes(src), mode));
  src.replace(pos, 5, "M(-1)");
  auto const unassigned = mesh::parse_mqo(bytes(src));
  check(unassigned && unassigned->batches[1].material == -1);
  src.replace(src.find("M(0)"), 4, "M(-1)");
  auto const standalone = mesh::parse_mqo(bytes(src));
  check(standalone && standalone->batches.front().material == 1 && standalone->materials[1].surface.diffuse.r == .5f);
}

auto models() -> void {
  extended_models();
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
  auto const        model = mesh::parse_mqo(bytes(src), mesh::MqoMode::classic);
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
  {
    auto const prev = text::script_codepage();
    text::set_script_codepage("cp936");
    auto copy = src;
    copy.replace(copy.find("a.png"), 5, "\xd6\xd0\xce\xc4.png");
    auto const decoded = mesh::parse_mqo(bytes(copy));
    text::set_script_codepage(
      prev == text::CodepagePreference::cp936   ? "cp936"
      : prev == text::CodepagePreference::cp932 ? "cp932"
                                                : "auto"
    );
    check(decoded && decoded->materials[0].texture == L"中文.png");
  }
  auto bad = src;
  bad.replace(bad.find("0 1 2)"), 5, "0 1 9");
  check(!mesh::parse_mqo(bytes(bad)) && !mesh::parse_mqo({}));

  std::string const skipped_blocks = R"(Metasequoia Document
BackImage {}
Attr "quoted { brace"
Material 1 {
 "m" col(1 1 1 1)
}
Object "single_line_blocks" {
 visible 15
 empty {}
 note "quoted } and {"
 extra {
  inline_sub { 1 2 }
  label "ignore } brace"
 }
 vertex 3 {
  0 0 0
  1 0 0
  0 1 0
 }
 face 1 {
  3 V(0 1 2) M(0)
 }
}
)";
  auto const        skipped_model  = mesh::parse_mqo(bytes(skipped_blocks));
  check(skipped_model && skipped_model->batches.size() == 1 && skipped_model->batches[0].vertices.size() == 3);
}

using ImageBytes = std::vector<std::uint8_t>;

auto png_stream(unsigned width, unsigned height, unsigned stride, ImageBytes const& rows) -> ImageBytes {
  auto const append32 = [](ImageBytes& out, std::uint32_t x) {
    for (int shift: {24, 16, 8, 0}) out.push_back(static_cast<std::uint8_t>(x >> shift));
  };
  ImageBytes png{137, 80, 78, 71, 13, 10, 26, 10};
  auto const chunk = [&](std::string_view tag, ImageBytes const& payload) {
    append32(png, static_cast<std::uint32_t>(payload.size()));
    auto const start = png.size();
    png.insert(png.end(), tag.begin(), tag.end());
    png.insert(png.end(), payload.begin(), payload.end());
    append32(png, libdeflate_crc32(0, png.data() + start, png.size() - start));
  };
  constexpr std::array<std::uint8_t, 4> types{0, 4, 2, 6};
  ImageBytes                            header;
  append32(header, width);
  append32(header, height);
  header.insert(header.end(), {8, types[stride - 1], 0, 0, 0});
  chunk("IHDR", header);

  // Emit stored DEFLATE blocks with zlib checksums.
  ImageBytes encoded{0x78, 1};
  for (std::size_t pos = 0; pos < rows.size();) {
    auto const n = ranges::min(65535uz, rows.size() - pos);
    encoded.push_back(pos + n == rows.size());
    for (auto len: {n, ~n}) {
      encoded.push_back(static_cast<std::uint8_t>(len));
      encoded.push_back(static_cast<std::uint8_t>(len >> 8));
    }
    encoded.insert(encoded.end(), rows.data() + pos, rows.data() + pos + n);
    pos += n;
  }
  append32(encoded, libdeflate_adler32(1, rows.data(), rows.size()));
  chunk("IDAT", encoded);
  chunk("IEND", {});
  return png;
}

auto check_png(unsigned width, unsigned height, unsigned stride, int filter) -> void {
  constexpr std::array<std::uint8_t, 6> edges{0, 1, 127, 128, 254, 255};
  auto const                            pitch = width * stride;
  ImageBytes                            pixels(pitch * height);
  std::uint32_t                         seed = 0x81462573;
  for (std::size_t i = 0; i < pixels.size(); ++i) {
    seed      = seed * 1664525u + 1013904223u;
    pixels[i] = i % 13 < 6 ? edges[i % 13] : static_cast<std::uint8_t>(seed >> 24);
  }

  // Forward-filter the original samples using the scalar PNG predictor.
  ImageBytes rows, expected;
  rows.reserve((pitch + 1uz) * height);
  expected.reserve(4uz * width * height);
  for (unsigned y = 0; y < height; ++y) {
    int const mode = filter < 0 ? static_cast<int>(y % 5) : filter;
    rows.push_back(static_cast<std::uint8_t>(mode));
    auto const* row = pixels.data() + y * pitch;
    auto const* up  = y ? row - pitch : nullptr;
    for (unsigned i = 0; i < pitch; ++i) {
      int const a = i >= stride ? row[i - stride] : 0;
      int const b = up ? up[i] : 0;
      int const c = up && i >= stride ? up[i - stride] : 0;
      int       pred{};
      if (mode == 1) pred = a;
      if (mode == 2) pred = b;
      if (mode == 3) pred = (a + b) >> 1;
      if (mode == 4) {
        int const p  = a + b - c;
        int const da = std::abs(p - a), db = std::abs(p - b), dc = std::abs(p - c);
        pred = da <= db && da <= dc ? a : db <= dc ? b : c;
      }
      rows.push_back(static_cast<std::uint8_t>(row[i] - pred));
    }
    for (unsigned i = 0; i < pitch; i += stride) {
      expected.push_back(row[i]);
      expected.push_back(stride < 3 ? row[i] : row[i + 1]);
      expected.push_back(stride < 3 ? row[i] : row[i + 2]);
      expected.push_back(stride % 2 ? 255 : row[i + stride - 1]);
    }
  }

  auto const png     = png_stream(width, height, stride, rows);
  auto const start   = chrono::steady_clock::now();
  auto const decoded = image::decode(bytes(png));
  auto const elapsed = chrono::steady_clock::now() - start;
  if (!decoded || decoded->width != width || decoded->height != height || decoded->rgba != expected) {
    std::print(std::cerr, "PNG {:d}x{:d} stride={:d} filter={:d} failed\n", width, height, stride, filter);
    check(false);
  }
  if (filter < 0)
    std::print(
      "PNG {:d}x{:d} mixed RGBA8 decode {:.4f} ms\n",
      width,
      height,
      chrono::duration<double, std::milli>(elapsed).count()
    );
}

auto png_filters() -> void {
  for (int filter = 0; filter <= 4; ++filter)
    for (unsigned stride = 1; stride <= 4; ++stride)
      for (unsigned width: {1u, 2u, 3u, 4u, 5u, 15u, 16u, 17u, 63u, 64u, 65u}) check_png(width, 17, stride, filter);
  check_png(1024, 1024, 4, -1);
}

auto dds_bc3() -> void {
  std::vector<std::uint8_t> data(128 + 32);
  auto                      set = [&](unsigned offset, std::uint32_t value) {
    ranges::copy(std::bit_cast<std::array<std::uint8_t, 4>>(value), data.begin() + offset);
  };
  ranges::copy(std::string_view{"DDS "}, data.begin());
  set(4, 124);
  set(8, 0x81007);
  set(12, 4);
  set(16, 5);
  set(20, 32);
  set(76, 32);
  set(80, 4);
  ranges::copy(std::string_view{"DXT5"}, data.begin() + 84);
  set(108, 0x1000);
  // Blue to red, indices 0..3. Six interpolated alpha levels, including the last texel.
  data[128] = 255;
  data[130] = 2;
  data[135] = 0xe0;
  set(136, 0xf800001f);
  set(140, 0xe4);
  // Cropped right block with the other alpha palette (indices 6 and 7).
  data[145] = 100;
  data[146] = 6;
  data[147] = 0x70;
  set(152, 0x07e0);
  auto info = image::probe(bytes(data));
  check(info && info->format == image::image_format::dds_bc3 && info->width == 5 && info->height == 4);
  auto decoded = image::decode(bytes(data));
  check(decoded && decoded->rgba.size() == 80);
  auto const& rgba = decoded->rgba;
  check(ranges::equal(std::span(rgba).first(20), std::array{0,   0,   255, 218, 255, 0,   0, 255, 85, 0,
                                                            170, 255, 170, 0,   85,  255, 0, 255, 0,  0}));
  check(rgba[39] == 255 && rgba[75] == 36);
  set(112, 0x200);
  check(!image::probe(bytes(data)));
  set(112, 0);
  data[87] = '9';
  check(!image::decode(bytes(data)));
  data[87] = '5';
  set(12, 0xffffffff);
  check(!image::decode(bytes(data)));
  set(12, 4);
  for (auto n: {159uz, 127uz, 4uz}) check(!image::decode(bytes(data).first(n)));
}

auto expect_pixels(
  ImageBytes const&    data,
  image::image_format  format,
  ImageBytes const&    rgba,
  std::source_location loc = std::source_location::current()
) -> void {
  auto const info    = image::probe(bytes(data));
  auto const decoded = image::decode(bytes(data));
  check(
    info
      && info->format == format
      && decoded
      && decoded->width == info->width
      && decoded->height == info->height
      && decoded->rgba == rgba,
    loc
  );
}

auto webp_formats() -> void {
  {
    ImageBytes data{82, 73, 70,  70,  40,  0,   0,   0,  87,  69, 66,  80, 86,  80,  56, 76,
                    27, 0,  0,   0,   47,  1,   64,  0,  16,  31, 48,  75, 99,  57,  50, 66,
                    2,  34, 218, 164, 121, 230, 122, 28, 136, 48, 214, 33, 162, 255, 17, 0};
    auto const info = image::probe(bytes(data));
    check(
      info && info->format == image::image_format::webp && info->channels == 4 && info->width == 2 && info->height == 2
    );
    auto const decoded = image::decode(bytes(data));
    check(decoded && decoded->rgba.size() == 16);
    constexpr auto alpha = std::to_array({128, 255, 64, 7});
    constexpr auto color = std::to_array({150, 75, 50});
    for (auto i = 0uz; i < 4; ++i) {
      check(decoded->rgba[i * 4 + 3] == alpha[i]);
      for (auto c = 0uz; c < 3; ++c) check(std::abs(decoded->rgba[i * 4 + c] - color[c]) <= 0);
    }
    data.pop_back();
    check(!image::probe(bytes(data)) && !image::decode(bytes(data)));
  }
  {
    ImageBytes data{82,  73,  70, 70,  94,  0,   0,   0,   87,  69,  66,  80,  86,  80,  56,  88,  10,
                    0,   0,   0,  16,  0,   0,   0,   1,   0,   0,   1,   0,   0,   65,  76,  80,  72,
                    5,   0,   0,  0,   0,   128, 255, 64,  7,   0,   86,  80,  56,  32,  50,  0,   0,
                    0,   208, 1,  0,   157, 1,   42,  2,   0,   2,   0,   0,   128, 8,   37,  160, 2,
                    116, 186, 1,  248, 0,   3,   176, 0,   254, 250, 51,  203, 255, 116, 245, 237, 61,
                    123, 79,  95, 212, 207, 255, 165, 193, 250, 56,  223, 163, 141, 255, 165, 32,  0};
    auto const info = image::probe(bytes(data));
    check(
      info && info->format == image::image_format::webp && info->channels == 4 && info->width == 2 && info->height == 2
    );
    auto const decoded = image::decode(bytes(data));
    check(decoded && decoded->rgba.size() == 16);
    constexpr auto alpha = std::to_array({128, 255, 64, 7});
    constexpr auto color = std::to_array({150, 75, 50});
    for (auto i = 0uz; i < 4; ++i) {
      check(decoded->rgba[i * 4 + 3] == alpha[i]);
      for (auto c = 0uz; c < 3; ++c) check(std::abs(decoded->rgba[i * 4 + c] - color[c]) <= 5);
    }
    data.pop_back();
    check(!image::probe(bytes(data)) && !image::decode(bytes(data)));
  }
}

auto dds_dx10() -> void {
  for (auto const format: {71, 72, 74, 75, 77, 78, 80, 83, 95, 96, 98, 99, 10, 28, 87}) {
    auto const block = format == 71 || format == 72 || format == 80 ? 8uz : 16uz;
    auto const pixel = format == 10 ? 8uz : format == 28 || format == 87 ? 4uz : 0uz;
    // 8x4, 4x2, 2x1, 1x1, including one whole block for each tail level.
    ImageBytes data(148 + (pixel ? 43 * pixel : 5 * block));
    ranges::copy(std::string_view{"DDS "}, data.begin());
    data[4]  = 124;
    data[12] = 4;
    data[16] = 8;
    data[28] = 4;
    data[76] = 32;
    data[80] = 4;
    ranges::copy(std::string_view{"DX10"}, data.begin() + 84);
    data[128]          = static_cast<std::uint8_t>(format);
    data[132]          = 3;
    data[140]          = 1;
    auto const surface = image::dds_surface(bytes(data));
    check(surface && surface->levels == 4 && surface->mip[0].row_pitch == (pixel ? 8 * pixel : 2 * block));
    check(surface->mip[3].slice_offset + surface->mip[3].slice_size == data.size());
    auto const prepared = image::prepare_texture(bytes(data), false);
    check(prepared && prepared->rgba.empty() && prepared->native_levels == 4 && image::probe(bytes(data)));
    check(!image::probe(bytes(data).first(data.size() - 1)));
    for (auto at: {4, 12, 16, 28, 76, 128, 132, 136, 140}) {
      auto const saved = data[at];
      data[at]         = static_cast<std::uint8_t>(at == 28 ? 5 : at == 136 ? 4 : 0);
      check(!image::probe(bytes(data)));
      data[at] = saved;
    }
    data.push_back(0);
    check(!image::probe(bytes(data)));
  }
}

auto dds_formats() -> void {
  using enum image::image_format;
  ImageBytes data(128);
  data[0]  = 'D';
  data[1]  = 'D';
  data[2]  = 'S';
  data[3]  = ' ';
  data[4]  = 124;
  data[12] = 1;
  data[16] = 4;
  data[76] = 32;
  data[80] = 4;
  data[84] = 'D';
  data[85] = 'X';
  data[86] = 'T';
  data[87] = '1';
  data.insert(data.end(), {31, 0, 0, 248, 228, 0, 0, 0});
  expect_pixels(data, dds_bc1, {0, 0, 255, 255, 255, 0, 0, 255, 127, 0, 127, 255, 0, 0, 0, 0});
  check(!image::decode(bytes(data).first(135)));
  data[87] = '3';
  data.insert(data.begin() + 128, {0xf0, 0x18, 0, 0, 0, 0, 0, 0});
  expect_pixels(data, dds_bc2, {0, 0, 255, 0, 255, 0, 0, 255, 85, 0, 170, 136, 170, 0, 85, 17});
  check(!image::decode(bytes(data).first(143)));

  data.resize(128);
  data[8]  = 8;
  data[12] = 2;
  data[16] = 1;
  data[20] = 4;
  data[80] = 0x40;
  ranges::fill(std::span{data}.subspan(84, 4), 0);
  data[88] = 24;
  // R8G8B8 masks with four-byte row alignment.
  data[94] = data[97] = data[100] = 255;
  data.insert(data.end(), {3, 2, 1, 4, 7, 6, 5, 8});
  expect_pixels(data, dds_rgb, {1, 2, 3, 255, 5, 6, 7, 255});
  data[88] = 32;
  expect_pixels(data, dds_rgb, {1, 2, 3, 255, 5, 6, 7, 255});
  data[80]  = 0x41;
  data[107] = 255;
  expect_pixels(data, dds_rgb, {1, 2, 3, 4, 5, 6, 7, 8});
  data[20] = 3;
  check(!image::decode(bytes(data)));
}

auto bitmap_formats() -> void {
  using enum image::image_format;
  ImageBytes data(54);
  data[0]  = 'B';
  data[1]  = 'M';
  data[10] = 54;
  data[14] = 40;
  data[18] = 2;
  data[22] = 1;
  data[26] = 1;
  data[28] = 16;
  data.insert(data.end(), {0, 124, 31, 0});
  for (auto size: std::to_array<std::uint8_t>({0, 57, 60})) {
    data[2] = size;
    expect_pixels(data, bmp, {255, 0, 0, 255, 0, 0, 255, 255});
  }
  check(!image::decode(bytes(data).first(57)));
  data[10] = 53;
  check(!image::decode(bytes(data)));
  data[10] = 66;
  data[30] = 3;
  data.resize(54);
  data.insert(data.end(), {0, 248, 0, 0, 224, 7, 0, 0, 31, 0, 0, 0, 224, 7, 31, 0});
  expect_pixels(data, bmp, {0, 255, 0, 255, 0, 0, 255, 255});

  data.resize(54);
  data[10] = 62;
  data[18] = 3;
  data[28] = 1;
  data[30] = 0;
  data[46] = 2;
  data.insert(data.end(), {0, 0, 0, 0, 0, 0, 255, 0, 0xa0, 0, 0, 0});
  ImageBytes const alternating{255, 0, 0, 255, 0, 0, 0, 255, 255, 0, 0, 255};
  expect_pixels(data, bmp, alternating);
  data[28] = 4;
  data[62] = data[63] = 0x10;
  expect_pixels(data, bmp, alternating);
  data[30] = 2;
  data[62] = 3;
  data[65] = 1;
  expect_pixels(data, bmp, alternating);
  data[62] = 4;
  check(!image::decode(bytes(data)));
  data[62] = 0;
  data[63] = 1;
  check(!image::decode(bytes(data)));
  data.resize(62);
  data[18] = 5;
  // Five literals occupy three packed bytes and a word-alignment byte.
  data.insert(data.end(), {0, 5, 0x10, 0x10, 0x10, 0, 0, 0, 0, 1});
  expect_pixels(data, bmp, {255, 0, 0, 255, 0, 0, 0, 255, 255, 0, 0, 255, 0, 0, 0, 255, 255, 0, 0, 255});
  data.resize(62);
  data[18] = 3;
  data[22] = 2;
  data[28] = 8;
  data[30] = 1;
  // Bottom row in absolute mode, top row starts with a delta and a run.
  data.insert(data.end(), {0, 3, 1, 0, 1, 0, 0, 0, 0, 2, 1, 0, 2, 1, 0, 1});
  expect_pixels(
    data, bmp, {0, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 0, 0, 0, 255, 255, 0, 0, 255}
  );
  check(!image::decode(bytes(data).first(67)));
  data[72] = 3;
  check(!image::decode(bytes(data)));
  data[72] = 1;
  data[64] = 2;
  check(!image::decode(bytes(data)));
}

auto tga_formats() -> void {
  using enum image::image_format;
  ImageBytes data{0, 1, 9, 5, 0, 2, 0, 24, 0, 0, 0, 0, 2, 0, 1, 0, 8, 48, 0, 0, 255, 255, 0, 0, 1, 5, 6};
  expect_pixels(data, tga, {0, 0, 255, 255, 255, 0, 0, 255});
  data.back() = 4;
  check(!image::decode(bytes(data)));
  data.back() = 7;
  check(!image::decode(bytes(data)));
  data.resize(18);
  data[1]  = 0;
  data[2]  = 11;
  data[17] = 32;
  data.insert(data.end(), {129, 72});
  expect_pixels(data, tga, {72, 72, 72, 255, 72, 72, 72, 255});
  data[18] = 130;
  check(!image::decode(bytes(data)));
  data[2]  = 3;
  data[16] = 16;
  data[17] = 40;
  data.insert(data.end(), {95, 0});
  expect_pixels(data, tga, {130, 130, 130, 72, 95, 95, 95, 0});
  data[2]  = 2;
  data[17] = 33;
  data.resize(18);
  data.insert(data.end(), {0, 252, 31, 0});
  expect_pixels(data, tga, {255, 0, 0, 255, 0, 0, 255, 0});
  data.pop_back();
  check(!image::decode(bytes(data)));
}

auto gif_frame() -> void {
  ImageBytes const data{'G', 'I', 'F', '8', '9', 'a', 1, 0, 1, 0, 128, 0, 0, 255, 0, 0, 0, 0,
                        0,   44,  0,   0,   0,   0,   1, 0, 1, 0, 0,   2, 2, 68,  1, 0, 59};
  expect_pixels(data, image::image_format::gif, {255, 0, 0, 255});
  check(!image::decode(bytes(data).first(9)));
}

auto images() -> void {
  dds_formats();
  dds_dx10();
  webp_formats();
  bitmap_formats();
  tga_formats();
  gif_frame();
  dds_bc3();
  auto make_bmp32 = [](std::array<std::uint8_t, 4> p0, std::array<std::uint8_t, 4> p1) {
    std::vector<std::byte> bmp(62);
    auto                   put32 = [&](std::size_t off, std::uint32_t v) {
      for (std::size_t i = 0; i < 4; ++i) bmp[off + i] = static_cast<std::byte>((v >> (8u * i)) & 0xffu);
    };
    auto put16 = [&](std::size_t off, std::uint16_t v) {
      bmp[off]     = static_cast<std::byte>(v & 0xffu);
      bmp[off + 1] = static_cast<std::byte>(v >> 8u);
    };
    bmp[0] = std::byte{'B'};
    bmp[1] = std::byte{'M'};
    put32(2, 62);
    put32(10, 54);
    put32(14, 40);
    put32(18, 2);
    put32(22, 1);
    put16(26, 1);
    put16(28, 32);
    put32(30, 0);
    for (std::size_t i = 0; i < 4; ++i) {
      bmp[54 + i] = static_cast<std::byte>(p0[i]);
      bmp[58 + i] = static_cast<std::byte>(p1[i]);
    }
    return bmp;
  };
  auto const bmp_opaque = image::decode(make_bmp32({10, 20, 30, 0}, {40, 50, 60, 0}));
  check(bmp_opaque && bmp_opaque->rgba == std::vector<std::uint8_t>{30, 20, 10, 255, 60, 50, 40, 255});
  auto const bmp_alpha = image::decode(make_bmp32({10, 20, 30, 0}, {40, 50, 60, 128}));
  check(bmp_alpha && bmp_alpha->rgba == std::vector<std::uint8_t>{30, 20, 10, 0, 60, 50, 40, 128});

  auto make_tga32 = [](std::uint8_t flags, std::array<std::uint8_t, 4> p0, std::array<std::uint8_t, 4> p1) {
    std::vector<std::byte> tga(26);
    tga[2]  = std::byte{2};
    tga[12] = std::byte{2};
    tga[14] = std::byte{1};
    tga[16] = std::byte{32};
    tga[17] = static_cast<std::byte>(flags);
    for (std::size_t i = 0; i < 4; ++i) {
      tga[18 + i] = static_cast<std::byte>(p0[i]);
      tga[22 + i] = static_cast<std::byte>(p1[i]);
    }
    return tga;
  };
  auto const tga_opaque = image::decode(make_tga32(32, {10, 20, 30, 0}, {40, 50, 60, 0}));
  check(tga_opaque && tga_opaque->rgba == std::vector<std::uint8_t>{30, 20, 10, 255, 60, 50, 40, 255});
  auto const tga_alpha = image::decode(make_tga32(32, {10, 20, 30, 0}, {40, 50, 60, 64}));
  check(tga_alpha && tga_alpha->rgba == std::vector<std::uint8_t>{30, 20, 10, 0, 60, 50, 40, 64});
}
}  // namespace

auto archive_stress(std::string const& path, unsigned jobs) -> void {
  auto const entries = vfs::index_archive(path);
  check(entries && !entries->empty());
  vfs::FileSystem files;
  check(files.mount(path).has_value());

  struct Input {
    std::string   name;
    std::uint64_t offset{};
    std::uint32_t crc{};
    bool          image{};
  };

  std::vector<Input> work;
  std::vector<Input> hot;
  for (auto const& entry: *entries) {
    auto const key =
      io::utf8_path((fs::path{io::native_path(entry.directory)} / io::native_path(entry.name)).wstring());
    auto source = entry.open();
    check(source.has_value());
    std::vector<std::byte> raw(entry.size);
    check(source->read(raw) == raw.size());
    auto const info = image::probe(raw);
    work.push_back({key, entry.offset, libdeflate_crc32(0, raw.data(), raw.size()), info.has_value()});
    for (auto name: {"stgimg01f.png", "stgimg01g.png", "BG01a_c.png", "dot_st03.png"})
      if (entry.name == name) hot.push_back(work.back());
  }
  check(hot.size() == 4 && ranges::all_of(hot, &Input::image));
  auto const full = work.size();
  for (auto i{0}; i < 64; ++i) work.insert(work.end(), hot.begin(), hot.end());
  std::atomic_size_t        decoded{};
  std::barrier              start{static_cast<std::ptrdiff_t>(jobs)};
  std::vector<std::jthread> threads;
  for (unsigned worker{}; worker < jobs; ++worker)
    threads.emplace_back([&, worker] {
      start.arrive_and_wait();
      for (std::size_t k{}; k < work.size(); ++k) {
        auto const& input = work[(k + worker) % work.size()];
        auto        entry = files.resolve(input.name);
        check(entry && entry->offset == input.offset);
        auto file = entry->open();
        check(file.has_value());
        std::vector<std::byte> raw(entry->size);
        check(file->read(raw) == raw.size());
        check(libdeflate_crc32(0, raw.data(), raw.size()) == input.crc);
        if (!input.image) continue;
        image::DecodeDiagnostic why;
        auto                    output = image::decode(raw, &why);
        if (!output) std::println(std::cerr, "{} {} zlib_rc={}", input.name, why.stage, why.zlib_rc);
        check(output && !output->rgba.empty());
        ++decoded;
      }
    });
  threads.clear();
  std::println(
    "archive={} workers={} reads={} decoded={} repeated_hot={} errors=0",
    full,
    jobs,
    work.size() * jobs,
    decoded.load(),
    hot.size() * 64 * jobs
  );
}

auto main(int argc, char** argv) -> int {
  if (argc == 3) {
    unsigned   jobs{};
    auto const count  = std::string_view{argv[2]};
    auto const parsed = std::from_chars(count.data(), count.data() + count.size(), jobs);
    check(parsed.ec == std::errc{} && jobs > 0 && jobs <= 32);
    archive_stress(argv[1], jobs);
    return 0;
  }
  auto const root = fs::current_path() / ("resources-" + std::to_string(GetCurrentProcessId()));
  check(fs::create_directory(root));
  auto const nested = root / "created" / "nested";
  check(vfs::create_directories(engine::io::utf8_path(nested.wstring())));
  check(vfs::create_directories(engine::io::utf8_path(nested.wstring())));
  check(fs::is_directory(nested));
  auto const file = root / "not-a-directory";
  put(file, "file");
  check(!vfs::create_directories(engine::io::utf8_path(file.wstring())));
  extended_paths(root);
  native_files(root);
  archives(root);
  models();
  images();
  png_filters();
  fs::remove_all(root);
  std::println("VFS slices, compressed table, Woo writer, image decoders and MQO compatibility passed");
}
