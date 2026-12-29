#include <cstdint>
#include <version>
#include <cstring>
#include <windows.h>
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.test.fixture;
import dnc.engine.core;
import dnc.engine.session.vfs_host;
import dnc.engine.core.callback;

namespace {
std::string contents(engine::runtime::ResourceReader& reader) {
  std::string s(static_cast<std::size_t>(reader.size()), '\0');
  if (reader.read(std::as_writable_bytes(std::span{s})) != s.size()) std::terminate();
  return s;
}

using Files = engine::runtime::VfsHost;

auto word32(std::uint32_t v) -> std::string { return {reinterpret_cast<char const*>(&v), 4}; }

auto wide_field(std::wstring const& w) -> std::string {
  return word32(static_cast<std::uint32_t>(w.size()))
       + std::string(reinterpret_cast<char const*>(w.data()), w.size() * sizeof(wchar_t));
}

auto zlib_stored(std::string_view s) -> std::string {
  auto const    n  = static_cast<unsigned>(s.size());
  std::uint32_t s1 = 1, s2 = 0;
  for (char ch: s) {
    auto const c = static_cast<unsigned char>(ch);
    s1           = (s1 + c) % 65521u;
    s2           = (s2 + s1) % 65521u;
  }
  auto const  sum = (s2 << 16u) | s1;
  std::string z   = "\x78\x01\x01";
  z              += static_cast<char>(n);
  z              += '\0';
  z              += static_cast<char>(~n);
  z              += '\xff';
  z.append(s);
  for (int shift: {24, 16, 8, 0}) z += static_cast<char>(sum >> shift);
  return z;
}

void write_bytes(std::filesystem::path const& path, std::string_view data) { test_files::write(path, data); }

void check_reader_bounds(engine::result<engine::runtime::ResourceReader> reader, std::string_view expected) {
  if (!reader || !reader->open()) std::terminate();
  auto const size = static_cast<int>(expected.size());
  if (reader->size() != size) std::terminate();
  if (reader->seek(-1) || reader->position() != 0) std::terminate();
  if (reader->seek(size + 1) || reader->position() != 0) std::terminate();
  int const mid = size / 2;
  if (!reader->seek(mid) || reader->position() != mid) std::terminate();
  std::array<char, 32> buf{};
  auto const           tail = expected.substr(static_cast<std::size_t>(mid));
  if (reader->read(std::as_writable_bytes(std::span(buf))) != tail.size()) std::terminate();
  if (std::string_view(buf.data(), tail.size()) != tail) std::terminate();
  if (reader->position() != size) std::terminate();
  if (reader->read(std::as_writable_bytes(std::span(buf)).first(4)) != 0) std::terminate();
  if (!reader->seek(0) || reader->position() != 0) std::terminate();
  if (!reader->seek(size) || reader->position() != size) std::terminate();
  reader->close();
}

void check_vfs_and_reader_bounds() {
  namespace fs    = std::filesystem;
  auto const root = fs::current_path() / std::format("loading-{}-{}", GetCurrentProcessId(), GetTickCount64());
  if (!fs::create_directory(root) || !fs::create_directory(root / "dir")) std::terminate();

  // ByteSource::file() missing vs existing 0-byte file (scoped so handles close before fs::remove_all).
  {
    auto const missing = root / "missing_zero.bin";
    auto       bad_src = engine::ByteSource::file(missing.c_str(), {0, 0});
    if (bad_src.valid() || static_cast<bool>(bad_src) || bad_src.size() != 0 || bad_src.seek(0)) std::terminate();
    engine::vfs::Entry missing_entry{engine::io::utf8_path(missing.native()), {}, "missing_zero.bin", 0, 0, 0, false};
    auto const         missing_open = missing_entry.open();
    auto const         missing_read = missing_entry.read({});
    if (missing_open || missing_open.error() != engine::error::read_failed) std::terminate();
    if (missing_read || missing_read.error() != engine::error::read_failed) std::terminate();

    auto const empty_file = root / "empty_zero.bin";
    write_bytes(empty_file, "");
    auto empty_src = engine::ByteSource::file(empty_file.c_str(), {0, 0});
    if (
      !empty_src.valid()
      || !static_cast<bool>(empty_src)
      || empty_src.size() != 0
      || !empty_src.seek(0)
      || empty_src.seek(1)
    )
      std::terminate();
    engine::vfs::Entry empty_entry{engine::io::utf8_path(empty_file.native()), {}, "empty_zero.bin", 0, 0, 0, false};
    auto const         empty_open = empty_entry.open();
    if (!empty_open || !empty_open->valid() || empty_open->size() != 0 || !empty_entry.read({})) std::terminate();
  }

  // Build plain-table archive with uncompressed, compressed, and "H\r" verbatim CT_COMPRESS entries.
  auto const raw_meta  = wide_field(L"dir/") + wide_field(L"raw.txt");
  auto const pack_meta = wide_field(L"dir/") + wide_field(L"packed.txt");
  auto const verb_meta = wide_field(L"dir/") + wide_field(L"verbatim.txt");
  auto const z_data    = zlib_stored("packed");
  auto const hdr_size  = 11u + 4u + 1u + 4u;
  auto const tbl_size =
    static_cast<std::uint32_t>((raw_meta.size() + 20u) + (pack_meta.size() + 20u) + (verb_meta.size() + 20u));
  auto const base_off = hdr_size + tbl_size;
  auto const off_raw  = base_off;
  auto const off_pack = off_raw + 5u;
  auto const off_verb = off_pack + static_cast<std::uint32_t>(z_data.size());

  std::string table;
  table += word32(static_cast<std::uint32_t>(raw_meta.size() + 16u))
         + raw_meta
         + word32(0)
         + word32(5)
         + word32(0)
         + word32(off_raw);
  table += word32(static_cast<std::uint32_t>(pack_meta.size() + 16u))
         + pack_meta
         + word32(1)
         + word32(6)
         + word32(static_cast<std::uint32_t>(z_data.size()))
         + word32(off_pack);
  table += word32(static_cast<std::uint32_t>(verb_meta.size() + 16u))
         + verb_meta
         + word32(1)
         + word32(2)
         + word32(2)
         + word32(off_verb);

  auto const archive_path = root / "test.dat";
  write_bytes(archive_path, "ArchiveFile" + word32(3) + '\0' + word32(0) + table + "hello" + z_data + "H\r");

  // Also test corrupt CT_COMPRESS entry with "H\r" where size != packed (must fail, not fall back).
  auto const bad_meta = wide_field(L"dir/") + wide_field(L"bad_verbatim.txt");
  auto const bad_off  = static_cast<std::uint32_t>(hdr_size + bad_meta.size() + 20u);
  auto const bad_tbl  = word32(static_cast<std::uint32_t>(bad_meta.size() + 16u))
                      + bad_meta
                      + word32(1)
                      + word32(3)
                      + word32(2)
                      + word32(bad_off);
  auto const bad_path = root / "bad.dat";
  write_bytes(bad_path, "ArchiveFile" + word32(1) + '\0' + word32(0) + bad_tbl + "H\r");

  auto const loose_path = root / "dir/loose.txt";
  write_bytes(loose_path, "hello");

  {
    engine::EngineContext context;
    Files                 files;
    files.bind(context.jobs, context.files, nullptr);

    std::string conflict;
    if (!files.mount(engine::io::utf8_path(archive_path.wstring()), conflict)) std::terminate();
    if (!files.mount(engine::io::utf8_path(bad_path.wstring()), conflict)) std::terminate();

    check_reader_bounds(files.resolve(engine::io::utf8_path(loose_path.wstring())), "hello");
    check_reader_bounds(files.resolve(engine::io::utf8_path((root / "dir/raw.txt").wstring())), "hello");
    check_reader_bounds(files.resolve(engine::io::utf8_path((root / "dir/packed.txt").wstring())), "packed");

    auto verbatim = context.files.open(engine::io::utf8_path((root / "dir/verbatim.txt").wstring()));
    if (!verbatim || !verbatim->valid() || verbatim->size() != 2) std::terminate();
    std::array<std::byte, 2> vb{};
    if (verbatim->read(vb) != 2 || vb[0] != std::byte{'H'} || vb[1] != std::byte{'\r'}) std::terminate();

    auto verb_reader = files.resolve(engine::io::utf8_path((root / "dir/verbatim.txt").wstring()));
    if (!verb_reader || !verb_reader->open() || !verb_reader->compressed() || contents(*verb_reader) != "H\r")
      std::terminate();
    verb_reader->close();

    auto const bad_open = context.files.open(engine::io::utf8_path((root / "dir/bad_verbatim.txt").wstring()));
    if (bad_open || bad_open.error() != engine::error::invalid_stream) std::terminate();

    // Extracted engine::vfs path, atomic write, and zlib inflate helpers.
    auto const parts = engine::vfs::split_path(R"(C:\a\b\file.txt)");
    if (parts.drive != "C:" || parts.dir != R"(\a\b\)" || parts.name != "file" || parts.ext != ".txt") std::terminate();
    if (engine::vfs::module_path().empty()) std::terminate();
    if (engine::vfs::canonicalize_path(R"(C:\a\b\..\c\.\d)") != R"(C:\a\c\d)") std::terminate();
    auto const       atomic_path = root / "atomic.bin";
    std::string_view payload("atomic-data");
    if (!engine::vfs::write_file_atomic(
          engine::io::utf8_path(atomic_path.wstring()), std::as_bytes(std::span(payload))
        ))
      std::terminate();
    auto const got_atomic = test_files::read(atomic_path);
    if (got_atomic != payload) std::terminate();
    auto const packed_bytes = std::as_bytes(std::span(z_data));
    auto const inf_auto     = engine::vfs::inflate_zlib(packed_bytes);
    auto const inf_exact    = engine::vfs::inflate_zlib(packed_bytes, 6);
    if (!inf_auto || !inf_exact || inf_auto->size() != 6 || *inf_auto != *inf_exact) std::terminate();
    if (engine::vfs::inflate_zlib(packed_bytes, 5) || engine::vfs::inflate_zlib(packed_bytes, 7)) std::terminate();
    auto const read_back = engine::vfs::read_file_bytes(engine::io::utf8_path(atomic_path.wstring()), payload.size());
    if (!read_back || read_back->size() != payload.size()) std::terminate();
    if (engine::vfs::read_file_bytes(engine::io::utf8_path(atomic_path.wstring()), payload.size() + 1))
      std::terminate();
  }

  fs::remove_all(root);
}
}  // namespace

void check_file_loading() {
  engine::EngineContext context;
  auto&                 pool = context.jobs;
  if (!pool.start({1})) std::terminate();
  int   calls{};
  auto* listener = &calls;
  auto  post     = [&](Files& files) {
    bool closed = files.closed();
    if (files.post(listener, engine::Callback<void()>{[&files, &calls, path = std::wstring(L"same")] {
      if (path != L"same") std::terminate();
      ++calls;
      files.wait();
    }}) == closed)
      std::terminate();
  };
  {
    Files files;
    files.bind(context.jobs, context.files, nullptr);

    files.subscribe(listener);
    std::atomic<bool> entered{}, release{};
    if (!pool.post_loading([&] {
      entered = true;
      entered.notify_one();
      release.wait(false);
    }))
      std::terminate();
    entered.wait(false);
    if (files.idle()) std::terminate();
    post(files);
    files.unsubscribe(listener);
    files.subscribe(listener);
    files.subscribe(listener);
    post(files);
    post(files);
    release = true;
    release.notify_one();
    files.wait();
    if (calls != 2 || !files.idle()) std::terminate();
    post(files);
    files.wait();
    files.shutdown();
    post(files);
    if (calls != 3) std::terminate();
    files.unsubscribe(listener);
  }
  {
    Files files;

    files.subscribe(listener);
    post(files);
    files.wait();
    files.shutdown();
  }
  if (calls != 4) std::terminate();
  check_vfs_and_reader_bounds();
}
