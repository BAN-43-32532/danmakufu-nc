module dnc.archive.cli;
import std;
import dnc.archive.platform;
import dnc.engine.core.archive;
import dnc.engine.asset.unicode;

namespace archive_app {
namespace {
namespace arc = engine::archive;
constexpr std::string_view help =
  R"(dnc_archive pack <output.dat> <input1> [input2 ...] [--format=utf16|cp932|cp936|utf8] [--level=1..12] [--compress-table] [--compress-media] [--threads=N]
dnc_archive unpack <archive.dat> <output_dir> [--format=auto|utf16|cp932|cp936|utf8] [--no-overwrite] [--threads=N]
dnc_archive list <archive.dat> [--format=auto|utf16|cp932|cp936|utf8]
dnc_archive verify <archive.dat> [--format=auto|utf16|cp932|cp936|utf8] [--threads=N]
dnc_archive --help | -h
)";

auto parse_number(std::string_view s, auto& value) -> bool {
  auto const end    = s.data() + s.size();
  auto const parsed = std::from_chars(s.data(), end, value);
  return parsed.ec == std::errc{} && parsed.ptr == end;
}

auto usage() -> int {
  emit(help, true);
  return 2;
}

auto failure() -> int {
  emit("Archive operation failed. Check the format, paths and file sizes.\n", true);
  return 1;
}
}  // namespace

auto cli(std::span<std::string_view const> args) -> int {
  if (args.empty()) return usage();
  auto const cmd = args.front();
  if (args.size() == 1 && (cmd == "--help" || cmd == "-h")) return emit(help) ? 0 : 1;
  bool const packing = cmd == "pack";
  if (!packing && cmd != "unpack" && cmd != "list" && cmd != "verify") return usage();
  arc::PackOptions          options;
  arc::UnpackOptions        extract;
  std::vector<std::wstring> paths;
  for (auto arg: args.subspan(1)) {
    if (arg.starts_with("--format=")) {
      auto value = arg.substr(9);
      if (value == "utf16") extract.format = arc::Format::classic_utf16;
      else if (value == "cp932") extract.format = arc::Format::classic_cp932;
      else if (value == "cp936") extract.format = arc::Format::classic_cp936;
      else if (value == "utf8") extract.format = arc::Format::utf8;
      else if (value == "auto" && !packing) extract.format = arc::Format::auto_detect;
      else return usage();
      options.format = extract.format;
    } else if (arg.starts_with("--threads=") && cmd != "list") {
      if (!parse_number(arg.substr(10), extract.threads)) return usage();
      options.threads = extract.threads;
    } else if (packing && arg.starts_with("--level=")) {
      if (
        !parse_number(arg.substr(8), options.compression_level)
        || options.compression_level < 1
        || options.compression_level > 12
      )
        return usage();
    } else if (packing && arg == "--compress-table") options.compress_table = true;
    else if (packing && arg == "--compress-media") options.skip_media_compression = false;
    else if (cmd == "unpack" && arg == "--no-overwrite") extract.overwrite = false;
    else {
      if (arg.empty() || arg.starts_with('-')) return usage();
      auto path = engine::text::from_utf8(arg);
      if (!path) return usage();
      paths.push_back(std::move(*path));
    }
  }
  if (packing) {
    if (paths.size() < 2) return usage();
    std::vector<arc::PackInput> items;
    if (!arc::collect_inputs(std::span(paths).subspan(1), items) || !arc::pack(paths.front(), items, options))
      return failure();
  } else if (cmd == "unpack") {
    if (paths.size() != 2) return usage();
    if (!arc::unpack(paths[0], paths[1], {}, extract)) return failure();
  } else {
    if (paths.size() != 1) return usage();
    if (cmd == "verify") {
      std::wstring entry;
      auto         report = arc::verify(paths[0], extract.format, extract.threads, {}, {}, &entry);
      if (!report) {
        if (entry.empty()) return failure();
        emit(std::format("Verification failed: {}\n", engine::text::to_utf8(entry).value_or("")), true);
        return 1;
      }
    } else {
      auto archive = arc::inspect(paths[0], extract.format);
      if (!archive) return failure();
      for (auto const& e: archive->entries) {
        auto name = engine::text::to_utf8(e.directory + e.name);
        if (
          !name
          || !emit(
            std::format(
              "{}\t{}\t{}\t{}\n", *name, e.size, e.packed, e.compression == arc::Compression::none ? "raw" : "zlib"
            )
          )
        )
          return failure();
      }
    }
  }
  return 0;
}
}  // namespace archive_app
