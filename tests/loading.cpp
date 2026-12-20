#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <gstd/File.hpp>

#include <gstd/EngineServices.hpp>

import std;
namespace {
using Files = gstd::FileManager;

struct Listener final: Files::LoadThreadListener {
  int calls{};

  void CallFromLoadThread(gstd::ref_count_ptr<Files::LoadThreadEvent> event) override {
    if (event->GetPath() != L"same") std::abort();
    ++calls;
    Files::GetBase()->WaitForThreadLoadComplete();
  }
};

auto word32(std::uint32_t v) -> std::string { return {reinterpret_cast<char const*>(&v), 4}; }

auto wide_field(std::wstring const& w) -> std::string {
  return word32(static_cast<std::uint32_t>(w.size()))
       + std::string(reinterpret_cast<char const*>(w.data()), w.size() * sizeof(wchar_t));
}

auto zlib_stored(std::string_view s) -> std::string {
  auto const    n = static_cast<unsigned>(s.size());
  std::uint32_t s1 = 1, s2 = 0;
  for (char ch: s) {
    auto const c = static_cast<unsigned char>(ch);
    s1 = (s1 + c) % 65521u;
    s2 = (s2 + s1) % 65521u;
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

void write_bytes(std::filesystem::path const& path, std::string_view data) {
  std::ofstream out(path, std::ios::binary);
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  if (!out) std::abort();
}

void check_reader_bounds(gstd::ref_count_ptr<gstd::FileReader> reader, std::string_view expected) {
  if (reader == NULL || !reader->Open()) std::abort();
  auto const size = static_cast<LONG>(expected.size());
  if (reader->GetFileSize() != size) std::abort();
  if (reader->Seek(-1) || reader->GetFilePointer() != 0) std::abort();
  if (reader->Seek(size + 1) || reader->GetFilePointer() != 0) std::abort();
  LONG const mid = size / 2;
  if (!reader->Seek(mid) || reader->GetFilePointer() != mid) std::abort();
  std::array<char, 32> buf{};
  auto const           tail = expected.substr(static_cast<std::size_t>(mid));
  if (reader->Read(buf.data(), static_cast<DWORD>(buf.size())) != tail.size()) std::abort();
  if (std::string_view(buf.data(), tail.size()) != tail) std::abort();
  if (reader->GetFilePointer() != size) std::abort();
  if (reader->Read(buf.data(), 4) != 0) std::abort();
  if (!reader->SetFilePointerBegin() || reader->GetFilePointer() != 0) std::abort();
  if (!reader->SetFilePointerEnd() || reader->GetFilePointer() != size) std::abort();
  reader->Close();
}

void check_vfs_and_reader_bounds() {
  namespace fs = std::filesystem;
  auto const root = fs::current_path() / ("loading_reg_" + std::to_string(GetCurrentProcessId()));
  fs::remove_all(root);
  fs::create_directories(root / "dir");

  // ByteSource::file() missing vs existing 0-byte file (scoped so handles close before fs::remove_all).
  {
    auto const missing = root / "missing_zero.bin";
    auto       badSrc  = engine::ByteSource::file(missing.c_str(), {0, 0});
    if (badSrc.valid() || static_cast<bool>(badSrc) || badSrc.size() != 0 || badSrc.seek(0)) std::abort();
    engine::vfs::Entry missingEntry{missing.wstring(), {}, L"missing_zero.bin", 0, 0, 0, false};
    auto const         missingOpen = missingEntry.open();
    auto const         missingRead = missingEntry.read({});
    if (missingOpen || missingOpen.error() != engine::error::read_failed) std::abort();
    if (missingRead || missingRead.error() != engine::error::read_failed) std::abort();

    auto const emptyFile = root / "empty_zero.bin";
    write_bytes(emptyFile, "");
    auto emptySrc = engine::ByteSource::file(emptyFile.c_str(), {0, 0});
    if (!emptySrc.valid() || !static_cast<bool>(emptySrc) || emptySrc.size() != 0 || !emptySrc.seek(0) || emptySrc.seek(1))
      std::abort();
    engine::vfs::Entry emptyEntry{emptyFile.wstring(), {}, L"empty_zero.bin", 0, 0, 0, false};
    auto const         emptyOpen = emptyEntry.open();
    if (!emptyOpen || !emptyOpen->valid() || emptyOpen->size() != 0 || !emptyEntry.read({})) std::abort();
  }

  // Build plain-table archive with uncompressed, compressed, and "H\r" verbatim CT_COMPRESS entries.
  auto const rawMeta  = wide_field(L"dir/") + wide_field(L"raw.txt");
  auto const packMeta = wide_field(L"dir/") + wide_field(L"packed.txt");
  auto const verbMeta = wide_field(L"dir/") + wide_field(L"verbatim.txt");
  auto const zData    = zlib_stored("packed");
  auto const hdrSize  = 11u + 4u + 1u + 4u;
  auto const tblSize  = static_cast<std::uint32_t>((rawMeta.size() + 20u) + (packMeta.size() + 20u) + (verbMeta.size() + 20u));
  auto const baseOff  = hdrSize + tblSize;
  auto const offRaw   = baseOff;
  auto const offPack  = offRaw + 5u;
  auto const offVerb  = offPack + static_cast<std::uint32_t>(zData.size());

  std::string table;
  table += word32(static_cast<std::uint32_t>(rawMeta.size() + 16u)) + rawMeta + word32(0) + word32(5) + word32(0) + word32(offRaw);
  table += word32(static_cast<std::uint32_t>(packMeta.size() + 16u)) + packMeta + word32(1) + word32(6)
         + word32(static_cast<std::uint32_t>(zData.size())) + word32(offPack);
  table += word32(static_cast<std::uint32_t>(verbMeta.size() + 16u)) + verbMeta + word32(1) + word32(2) + word32(2) + word32(offVerb);

  auto const archivePath = root / "test.dat";
  write_bytes(archivePath, "ArchiveFile" + word32(3) + '\0' + word32(0) + table + "hello" + zData + "H\r");

  // Also test corrupt CT_COMPRESS entry with "H\r" where size != packed (must fail, not fall back).
  auto const badMeta = wide_field(L"dir/") + wide_field(L"bad_verbatim.txt");
  auto const badOff  = static_cast<std::uint32_t>(hdrSize + badMeta.size() + 20u);
  auto const badTbl  = word32(static_cast<std::uint32_t>(badMeta.size() + 16u)) + badMeta + word32(1) + word32(3) + word32(2) + word32(badOff);
  auto const badPath = root / "bad.dat";
  write_bytes(badPath, "ArchiveFile" + word32(1) + '\0' + word32(0) + badTbl + "H\r");

  auto const loosePath = root / "dir/loose.txt";
  write_bytes(loosePath, "hello");

  {
    engine::EngineContext context;
    gstd::EngineServices  services{context.log, context.jobs, context.audio, context.files};
    Files                 files;
    files.BindJobs(services);
    if (!files.Initialize()) std::abort();
    if (!files.AddArchiveFile(archivePath.wstring())) std::abort();
    if (!files.AddArchiveFile(badPath.wstring())) std::abort();

    check_reader_bounds(files.GetFileReader(loosePath.wstring()), "hello");
    check_reader_bounds(files.GetFileReader((root / "dir/raw.txt").wstring()), "hello");
    check_reader_bounds(files.GetFileReader((root / "dir/packed.txt").wstring()), "packed");

    auto verbatim = context.files.open((root / "dir/verbatim.txt").wstring());
    if (!verbatim || !verbatim->valid() || verbatim->size() != 2) std::abort();
    std::array<std::byte, 2> vb{};
    if (verbatim->read(vb) != 2 || vb[0] != std::byte{'H'} || vb[1] != std::byte{'\r'}) std::abort();

    auto verbReader = files.GetFileReader((root / "dir/verbatim.txt").wstring());
    if (verbReader == NULL || !verbReader->Open() || !verbReader->IsCompressed() || verbReader->ReadAllString() != "H\r")
      std::abort();
    verbReader->Close();

    auto const badOpen = context.files.open((root / "dir/bad_verbatim.txt").wstring());
    if (badOpen || badOpen.error() != engine::error::invalid_stream) std::abort();

    // Extracted engine::vfs path, atomic write, and zlib inflate helpers.
    auto const parts = engine::vfs::split_path(LR"(C:\a\b\file.txt)");
    if (parts.drive != L"C:" || parts.dir != LR"(\a\b\)" || parts.name != L"file" || parts.ext != L".txt") std::abort();
    if (engine::vfs::module_path().empty()) std::abort();
    if (engine::vfs::canonicalize_path(LR"(C:\a\b\..\c\.\d)") != LR"(C:\a\c\d)") std::abort();
    auto const atomicPath = root / "atomic.bin";
    std::string_view payload("atomic-data");
    if (!engine::vfs::write_file_atomic(atomicPath.wstring(), std::as_bytes(std::span(payload)))) std::abort();
    std::ifstream checkAtomic(atomicPath, std::ios::binary);
    std::string gotAtomic((std::istreambuf_iterator<char>(checkAtomic)), {});
    checkAtomic.close();
    if (gotAtomic != payload) std::abort();
    auto const packedBytes = std::as_bytes(std::span(zData));
    auto const infAuto     = engine::vfs::inflate_zlib(packedBytes);
    auto const infExact    = engine::vfs::inflate_zlib(packedBytes, 6);
    if (!infAuto || !infExact || infAuto->size() != 6 || *infAuto != *infExact) std::abort();
    if (engine::vfs::inflate_zlib(packedBytes, 5)) std::abort();
    auto const readBack = engine::vfs::read_file_bytes(atomicPath.wstring(), payload.size());
    if (!readBack || readBack->size() != payload.size()) std::abort();
    if (engine::vfs::read_file_bytes(atomicPath.wstring(), payload.size() + 1)) std::abort();
  }

  fs::remove_all(root);
}
}  // namespace

void check_file_loading() {
  engine::EngineContext context;
  auto&                 pool = context.jobs;
  gstd::EngineServices  services{context.log, pool, context.audio, context.files};
  if (!pool.start({1})) std::abort();
  Listener listener;
  auto post = [&](Files& files) { files.AddLoadThreadEvent(new Files::LoadThreadEvent(&listener, L"same", nullptr)); };
  {
    Files files;
    files.BindJobs(services);
    if (!files.Initialize()) std::abort();
    files.AddLoadThreadListener(&listener);
    std::atomic<bool> entered{}, release{};
    if (!pool.post_loading([&] {
      entered = true;
      entered.notify_one();
      release.wait(false);
    }))
      std::abort();
    entered.wait(false);
    if (files.IsThreadLoadComplete()) std::abort();
    post(files);
    files.RemoveLoadThreadListener(&listener);
    files.AddLoadThreadListener(&listener);
    files.AddLoadThreadListener(&listener);
    post(files);
    post(files);
    release = true;
    release.notify_one();
    files.WaitForThreadLoadComplete();
    if (listener.calls != 2 || !files.IsThreadLoadComplete()) std::abort();
    post(files);
    files.EndLoadThread();
    post(files);
    if (listener.calls != 3) std::abort();
    files.RemoveLoadThreadListener(&listener);
  }
  {
    Files files;
    if (!files.Initialize()) std::abort();
    files.AddLoadThreadListener(&listener);
    post(files);
  }
  if (listener.calls != 4 || Files::GetBase()) std::abort();
  check_vfs_and_reader_bounds();
}
