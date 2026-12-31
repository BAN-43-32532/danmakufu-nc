import std;
import dnc.engine.platform;
import dnc.engine.core.directory;
import dnc.engine.core.archive;
import dnc.engine.core.vfs;
import dnc.engine.session.vfs_host;
import dnc.engine.asset.unicode;
import dnc.engine.graphics.imgui_host;
import dnc.vendor.sdl;
import dnc.vendor.imgui;
import dnc.engine.session.presentation;
import dnc.archiver.view;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

namespace {
namespace arc    = engine::archive;
namespace fs     = std::filesystem;
namespace labels = archiver_app::labels;

auto check(bool ok, std::source_location loc = std::source_location::current()) -> void {
  if (!ok) {
    engine::io::diagnostic(std::format("Archive check failed at line {}\n", loc.line()));
    std::terminate();
  }
}

auto write(fs::path const& file, std::string_view data) -> void {
  check(engine::io::directories(file.parent_path().native()));
  check(engine::io::atomic_write(file.native(), std::as_bytes(std::span(data))).has_value());
}

auto read(fs::path const& file) -> std::vector<std::byte> {
  auto data = engine::vfs::read_file_bytes(engine::io::utf8_path(file.native()));
  check(data.has_value());
  return std::move(*data);
}

auto sx_mounts(fs::path const& root) -> void {
  // Independent zlib tables for one raw byte at offset 24 or 28, path dir/key.txt.
  constexpr std::string_view standard{
    "\x78\x9c\x25\xc3\xb1\x0d\x00\x11\x00\x00\xc0\x53\x5b\xc0\x0a\x1a\x96\xfa\x2f\x44\x27\x0a\xb6\x17\x71\xc9\x65\x44"
    "\x7c\x9a\xa1\xea\x7e\x5b\x31\x2d\x93\xe0\x4d\xae\x03\x7b\xd8\x04\x94",
    45
  };
  constexpr std::string_view zlabel{
    "\x78\x9c\x25\xc3\xb1\x0d\x00\x11\x00\x00\xc0\x53\x5b\xc1\x02\x1a\x96\xfa\x2f\x44\x27\x0a\xb6\x17\x71\xc9\x65\x44"
    "\x7c\x9a\xa1\xea\x7e\x5b\x31\x2d\x93\xe0\x4d\xae\x03\x7b\xf0\x04\x98",
    45
  };
  auto create = [&](bool wide, bool extra) {
    auto const folder = root / (wide ? "wide" : "standard");
    check(engine::io::directories(folder.native()));
    auto const             path  = folder / "archive.DAT";
    auto                   table = wide ? zlabel : standard;
    std::vector<std::byte> bytes;
    auto                   append = [&](auto const& value) { bytes.append_range(std::as_bytes(std::span{&value, 1})); };
    constexpr std::string_view magic{"DNHARC\0\0", 8};
    bytes.append_range(std::as_bytes(std::span{magic}));
    append(1u);
    if (wide) append(0u);
    append(1u);
    append(wide ? 29u : 25u);
    append(wide ? static_cast<unsigned>(table.size()) : 0xfffffff0u);
    auto [key, step] = engine::vfs::ph3sx_keys("test");
    engine::vfs::shift_block(bytes, key, step);
    bytes.push_back(std::byte{'X'});
    bytes.append_range(std::as_bytes(std::span{table}));
    engine::vfs::shift_block(std::span{bytes}.last(table.size()), key, step);
    if (extra) bytes.push_back(std::byte{});
    check(engine::io::atomic_write(path.native(), bytes).has_value());
    return engine::io::utf8_path(path.native());
  };
  auto const module = engine::io::utf8_path(root.native());
  auto const first  = create(false, true);
  check(!arc::inspect(create(true, true)));
  auto const              second = create(true, false);
  engine::vfs::FileSystem files;
  check(files.mount(first, nullptr, module).value_or(false) && files.mount(second, nullptr, module).value_or(false));
  check(files.has_directory("standard/dir") && files.has_directory("wide") && !files.resolve("dir/key.txt"));
  for (auto folder: {"wide", "standard"}) {
    auto                     name  = std::string{folder} + "/dir/key.txt";
    auto                     entry = files.resolve(name, module);
    std::array<std::byte, 1> data{};
    check(entry && entry->read(data) && data.front() == std::byte{'X'});
    check(!files.resolve("other/" + name, module));
  }
  check(files.unmount(first) && !files.is_mounted(first) && files.is_mounted(second));
  check(!files.resolve("unrelated/key.txt") && !files.resolve("dir/key.txt"));
  check(files.resolve("wide/dir/key.txt").has_value() && files.unmount(second));
  engine::runtime::VfsHost host(module);
  std::string              conflict;
  check(host.mount(first, conflict).value_or(false) && host.mount(second, conflict).value_or(false));
  check(host.has_directory("standard/dir") && host.open("wide/dir/key.txt") && !host.open("dir/key.txt"));
  host.unmount(first);
  check(host.mounted(second) && !host.mounted(first));
  archiver_app::Model model;
  auto const          directory = engine::io::utf8_path((root / "wide").native());
  model.browsing                = true;
  check(!model.drop(std::array{directory}, "wrong"));
  check(model.browsing && model.archive_path == directory && model.last_error == engine::error::invalid_stream);
  check(!model.can_process() && model.retry_folder() && model.retry_target() == directory);
  check(!model.retry("wrong") && !model.can_process() && model.retry_folder());
  check(model.retry("test") && model.batch());
  check(model.can_process() && model.retry_folder() && model.pending_archive_path.empty());
}

auto round_trip(fs::path const& root, arc::Format format, bool compressed) -> void {
  auto dir  = root / std::format("tree-{}-{}", std::to_underlying(format), compressed);
  dir      /= engine::io::native_path(format == arc::Format::classic_cp936 ? "简体龙" : "弾幕風");
  auto deep = dir;
  for (int i = 0; i < 12; ++i) deep /= L"long_directory_name_012345";
  write(dir / "empty.txt", {});
  write(dir / "script.txt", std::string(10240, 'a'));
  write(deep / "image.PNG", std::string(4096, 'p'));
  std::vector<arc::PackInput> items;
  std::size_t                 skipped{};
#ifdef _WIN32
  std::array paths{engine::io::utf8_path(dir.native()), "\\\\?\\" + engine::io::utf8_path(dir.native())};
#else
  std::array paths{dir.string(), (dir / ".").string()};
#endif
  check(arc::collect_inputs(paths, items, &skipped).has_value() && items.size() == 3 && skipped == 3);
  auto             path = engine::io::utf8_path((root / "sample.dat").native());
  arc::PackOptions options{.format = format, .compress_table = compressed, .threads = 1};
  arc::Progress    last;
  auto             progress = [&](arc::Progress const& p) {
    check(p.completed_bytes >= last.completed_bytes && p.completed_items >= last.completed_items);
    last = p;
  };
  check(arc::pack(path, items, options, {}, progress).has_value());
  check(last.completed_items == 3 && last.completed_bytes == 14336 && last.total_bytes == last.completed_bytes);
  auto single     = read(path);
  options.threads = 4;
  check(arc::pack(path, items, options).has_value() && read(path) == single);
  auto info = arc::inspect(path, format);
  check(
    info
    && info->format == format
    && info->compressed_table == (compressed || format == arc::Format::ph3sx || format == arc::Format::ph3sx_sp)
    && info->entries.size() == 3
  );
  check(info->total_raw_bytes == 14336 && info->total_stored_bytes < 5000);
  auto automatic = arc::inspect(path);
  check(automatic && automatic->entries.size() == 3);
  check(automatic->format == format);
  auto report = arc::verify(path, format);
  check(report && report->checked_entries == items.size() && report->checked_bytes == 14336);
  auto target = root / "out";
  check(
    arc::unpack({.archive = path, .directory = engine::io::utf8_path(target.native())}, {}, {.format = format})
      .has_value()
  );
  auto                    vfs = engine::vfs::index_archive(path);
  engine::vfs::FileSystem mounted;
  auto                    result = mounted.mount(path);
  check(result && *result && vfs && vfs->size() == items.size());
  auto const               module = engine::io::utf8_path(root.native());
  engine::runtime::VfsHost host(module);
  std::string              conflict;
  check(host.mount(path, conflict).value_or(false));
  auto const& nested =
    ranges::max_element(items, {}, [](auto const& item) { return item.directory.size(); })->directory;
  auto const prefix = nested.substr(0, nested.find_first_of("/\\"));
  check(!prefix.empty() && mounted.has_directory(prefix) && host.has_directory(prefix + "/"));
  check(host.has_directory(nested) && host.has_directory(module + "\\" + nested + "./"));
  check(host.has_directory(prefix + "/unused/../") && !host.has_directory(prefix + "-not-a-parent"));
  check(!host.has_directory(nested + "image.PNG") && !host.has_directory("../" + prefix));
  host.unmount(path);
  check(!host.has_directory(prefix));
  for (std::size_t i = 0; i < items.size(); ++i) {
    auto const& item  = items[i];
    auto const& entry = info->entries[i];
    check(entry.name == item.name && entry.directory == item.directory && entry.size == item.size);
    check((entry.compression == arc::Compression::zlib) == (item.name == "script.txt"));
    auto original = read(engine::io::native_path(item.source_path));
    check(original == read(target / engine::io::native_path(item.directory + item.name)));
    std::vector<std::byte> decoded(item.size);
    check((*vfs)[i].read(decoded).has_value() && decoded == original);
    auto opened = mounted.open(item.directory + item.name);
    check(opened && opened->size() == original.size());
    std::vector<std::byte> opened_data(original.size());
    check(opened->read(opened_data) == original.size() && opened_data == original);
  }
  check(!arc::unpack(
    {.archive = path, .directory = engine::io::utf8_path(target.native())}, {}, {.format = format, .overwrite = false}
  ));
  std::array<std::size_t, 1> selected{1};
  auto                       subset = dir.parent_path() / "selection";
  check(
    arc::unpack({.archive = path, .directory = engine::io::utf8_path(subset.native())}, selected, {.format = format})
      .has_value()
  );
  for (std::size_t i = 0; i < items.size(); ++i) {
    auto file = subset / engine::io::native_path(items[i].directory + items[i].name);
    check(fs::exists(engine::io::extended_path(file.native())) == (i == 1));
  }
  if (format != arc::Format::classic_utf16) check(!arc::inspect(path, arc::Format::classic_utf16));

  // MinGW's recursive removal cannot enumerate directories past MAX_PATH.
  // Remove the known deep leaves first, applying the extended prefix at each step.
  auto cleanup = [](fs::path leaf, fs::path const& parent) {
    while (leaf != parent) {
      check(!leaf.empty() && leaf.has_relative_path());
      check(fs::remove(engine::io::extended_path(leaf.native())));
      leaf = leaf.parent_path();
    }
  };
  auto relative = (deep / "image.PNG").lexically_relative(dir.parent_path());
  cleanup(deep / "image.PNG", dir);
  cleanup(target / relative, target / dir.filename());
  cleanup(subset / relative, subset / dir.filename());
}

auto word(std::uint32_t n) -> std::string {
  auto bytes = std::bit_cast<std::array<char, 4>>(n);
  return {bytes.begin(), bytes.end()};
}

auto fixture(std::string const& dir, std::string const& name, bool duplicate = false, std::string payload = "abc")
  -> std::string {
  auto       field  = [](std::string const& text) { return word(static_cast<std::uint32_t>(text.size())) + text; };
  auto const length = word(static_cast<std::uint32_t>(payload.size()));
  auto       body   = field(dir) + field(name) + word(1) + length + length;
  auto       count  = duplicate ? 2u : 1u;
  auto       size   = static_cast<std::uint32_t>(body.size() + 4);
  auto       record = word(size) + body + word(20 + count * (4 + size));
  return "ArchiveFile" + word(count) + std::string(5, '\0') + record + (duplicate ? record : "") + payload;
}

auto failures(fs::path const& root) -> void {
  auto path = engine::io::utf8_path((root / "bad.dat").native());
  for (auto const& dir: {"../", "/", "C:/", "a\\b/", "a/../", "a//b/", "LPT1/", "bad./"}) {
    write(path, fixture(dir, "escape.txt"));
    check(
      !arc::inspect(path)
      && !arc::unpack({.archive = path, .directory = engine::io::utf8_path((root / "unsafe").native())}, {}, {})
    );
  }
  for (std::string const& name: std::vector<std::string>{
         ".", "..", "../escape.txt", "/x", "x:y", "a\\b", "NUL.txt", "COM1", "", std::string("a\0b", 3)
       }) {
    write(path, fixture("", name));
    check(!arc::inspect(path));
  }
  write(path, fixture("", "same", true));
  check(!arc::inspect(path));
  // Eleven bytes of compressed data decode to eleven 'a' characters.
  std::string block{"\x78\x9c\x4b\x4c\x84\x03\x00\x19\x0d\x04\x2c", 11};
  write(path, fixture("", "same.txt", false, block));
  check(arc::verify(path).has_value());
  block.back() ^= 1;
  write(path, fixture("", "same.txt", false, block));
  auto const broken = engine::vfs::inspect_index(path, engine::vfs::IndexEncoding::automatic);
  check(broken && !broken->entries.front().open() && !arc::verify(path));
  write(path, fixture("", "woo.txt"));
  check(
    arc::verify(path).has_value()
    && arc::unpack({.archive = path, .directory = engine::io::utf8_path((root / "woo").native())}, {}, {}).has_value()
  );
  check(read(root / "woo" / "woo.txt") == std::vector{std::byte{'a'}, std::byte{'b'}, std::byte{'c'}});
  auto source = root / "stage..01.dnh";
  write(source, std::string(20000, 'Z'));
  std::vector<arc::PackInput> items;
  check(arc::collect_inputs(std::array{engine::io::utf8_path(source.native())}, items).has_value());
  check(!arc::pack(engine::io::utf8_path(source.native()), items, {}));
  auto alias = root / "alias.txt";
  fs::create_hard_link(source, alias);
  check(!arc::pack(engine::io::utf8_path(alias.native()), items, {}) && fs::equivalent(source, alias));
  check(!arc::pack(path, std::array{items.front(), items.front()}, {}));
  check(!arc::pack(engine::io::utf8_path(root.native()), items, {}));
  check(arc::pack(path, items, {}).has_value());
  auto info = arc::inspect(path);
  check(info && info->entries[0].compression == arc::Compression::zlib);
  std::string entry = "stale";
  check(arc::verify(path, {}, 2, {}, arc::ignore_progress, &entry).has_value() && entry.empty());
  check(
    arc::unpack({.archive = path, .directory = engine::io::utf8_path((root / "valid").native())}, {}, {}).has_value()
  );
  check(read(root / "valid" / source.filename()) == read(source));
  auto blocked =
    arc::unpack({.archive = path, .directory = engine::io::utf8_path((source / "blocked").native())}, {}, {});
  check(!blocked && blocked.error() == engine::error::write_failed);
  auto saved = read(path);
  for (bool truncate: {false, true}) {
    auto data = saved;
    if (truncate) data.pop_back();
    else data.back() ^= std::byte{1};
    check(engine::io::atomic_write(engine::io::native_path(path), data).has_value());
    auto damaged = arc::verify(path, {}, 2, {}, arc::ignore_progress, &entry);
    check(!damaged && damaged.error() == engine::error::invalid_stream);
    check(truncate ? entry.empty() : entry == engine::io::utf8_path(source.filename().native()));
    check(!arc::unpack({.archive = path, .directory = engine::io::utf8_path((root / "broken").native())}, {}, {}));
  }
  check(arc::pack(path, items, {.compress_table = true}).has_value());
  auto bad_index = read(path);
  bad_index[20] ^= std::byte{1};
  check(engine::io::atomic_write(engine::io::native_path(path), bad_index).has_value() && !arc::inspect(path));
  check(arc::pack(path, items, {}).has_value());
  std::stop_source cancelled;
  cancelled.request_stop();
  entry        = "stale";
  auto stopped = arc::verify(path, {}, 1, cancelled.get_token(), arc::ignore_progress, &entry);
  check(!stopped && stopped.error() == engine::error::cancelled && entry.empty());
  check(!arc::unpack(
    {.archive = path, .directory = engine::io::utf8_path((root / "stopped").native())}, {}, {}, cancelled.get_token()
  ));
  check(!fs::exists(root / "stopped"));
  auto batch = std::vector<arc::PackInput>(8, items.front());
  for (std::size_t i = 0; i < batch.size(); ++i) {
    batch[i].directory = "script/";
    batch[i].name      = std::format("stage..{}.dnh", i);
  }
  check(arc::pack(path, batch, {.threads = 4}).has_value());
  auto indexed = arc::inspect(path);
  check(indexed && indexed->entries.size() == batch.size());
  auto damaged                         = read(path);
  damaged[indexed->entries[4].offset] ^= std::byte{1};
  check(engine::io::atomic_write(engine::io::native_path(path), damaged).has_value());
  auto result = arc::verify(path, {}, 4, {}, arc::ignore_progress, &entry);
  check(!result && result.error() == engine::error::invalid_stream && entry == "script/stage..4.dnh");
  write(path, "keep");
  auto             previous = read(path);
  std::stop_source stop;
  auto             cancel = [&](arc::Progress const& p) {
    if (p.completed_items) stop.request_stop();
  };
  auto many = std::vector<arc::PackInput>(32, items.front());
  for (std::size_t i = 0; i < many.size(); ++i) many[i].name = std::format("{}.txt", i);
  check(!arc::pack(path, many, {.threads = 4}, stop.get_token(), cancel));
  check(stop.stop_requested() && read(path) == previous);
  items.front().size++;
  check(!arc::pack(path, items, {}) && read(path) == previous);
  items.front().size--;
  items.front().name = "NUL.bin";
  check(!arc::pack(path, items, {}));
  items.front().name = "good";
  items.front().size = 2147483648ull;
  check(!arc::pack(path, items, {}));
  for (auto const& file: fs::directory_iterator(root)) check(file.path().extension() != ".tmp");
}

auto command_line(fs::path const& root, fs::path const& exe) -> void {
  auto run = [&](std::vector<std::string> args, int expected) {
    auto                     program = engine::io::utf8_path(exe.native());
    std::vector<char const*> argv{program.c_str()};
    for (auto& arg: args) argv.push_back(arg.c_str());
    argv.push_back(nullptr);
    std::unique_ptr<SDL_Process, decltype(&SDL_DestroyProcess)> child(
      SDL_CreateProcess(argv.data(), true), SDL_DestroyProcess
    );
    check(static_cast<bool>(child));
    int                                        code = -1;
    std::size_t                                length{};
    std::unique_ptr<void, decltype(&SDL_free)> data(SDL_ReadProcess(child.get(), &length, &code), SDL_free);
    check(code == expected);
    return length ? std::string(static_cast<char const*>(data.get()), length) : std::string{};
  };
  auto src  = root / "cli";
  auto dest = root / "extracted";
  auto dat  = (root / "cli.dat").string();
  write(src / "empty.txt", {});
  write(src / "sample.png", "abc");
  check(run({"--help"}, 0).contains("--compress-table"));
  run({"pack", dat, src.string(), "--level=13"}, 2);
  run({"pack", dat, src.string(), "--format=auto"}, 2);
  run({"list", dat, "--threads=2"}, 2);
  run({"verify", dat, "--threads=-1"}, 2);
  run({"verify", dat}, 1);
  run({"pack", dat, src.string(), "--format=utf16", "--level=12", "--compress-table", "--threads=2"}, 0);
  check(run({"list", dat}, 0) == "cli/empty.txt\t0\t0\traw\ncli/sample.png\t3\t0\traw\n");
  run({"verify", dat, "--threads=1"}, 0);
  run({"pack", dat, src.string(), "--format=cp932", "--compress-media"}, 0);
  run({"verify", dat, "--format=cp932"}, 0);
  run({"unpack", dat, dest.string(), "--no-overwrite"}, 0);
  run({"unpack", dat, dest.string(), "--no-overwrite"}, 1);
  check(read(dest / "cli" / "sample.png") == read(src / "sample.png"));
  auto ph3sx  = (root / "cli-ph3sx.dat").string();
  auto ph3out = root / "ph3sx-out";
  run({"pack", ph3sx, src.string(), "--format=ph3sx", "--key=fixture secret"}, 0);
  check(run({"list", ph3sx, "--format=ph3sx", "--key=fixture secret"}, 0).contains("cli/sample.png\t3\t3\traw"));
  run({"verify", ph3sx, "--format=ph3sx", "--key=fixture secret"}, 0);
  run({"verify", ph3sx, "--format=ph3sx", "--key=wrong"}, 1);
  run({"unpack", ph3sx, ph3out.string(), "--format=ph3sx", "--key=fixture secret"}, 0);
  check(read(ph3out / "cli" / "sample.png") == read(src / "sample.png"));
  auto ph3auto = root / "ph3sx-auto-out";
  check(run({"list", ph3sx}, 0).contains("cli/sample.png\t3\t3\traw"));
  run({"verify", ph3sx}, 0);
  run({"unpack", ph3sx, ph3auto.string()}, 0);
  check(read(ph3auto / "cli" / "sample.png") == read(src / "sample.png"));
  auto const embedded{(root / "embedded.dat").string()};
  run({"pack", embedded, src.string(), "--format=ph3sx-sp", "--offset=12288"}, 0);
  check(!arc::inspect(embedded));
  engine::vfs::FileSystem mounts;
  check(mounts.mount(embedded, nullptr, {}, 12288).value_or(false) && mounts.has_v130_archive());
  check(mounts.unmount(embedded) && !mounts.has_v130_archive());
  auto const index{arc::inspect(embedded, arc::Format::auto_detect, {}, 12288)};
  check(index && index->format == arc::Format::ph3sx_sp && index->entries.size() == 2);
  check(run({"list", embedded, "--offset=12288"}, 0).contains("cli/sample.png"));
  run({"verify", embedded, "--offset=12288"}, 0);
  run({"verify", embedded, "--offset=12287"}, 1);
  run({"list", embedded, "--offset=-1"}, 2);
  run({"unpack", embedded, (root / "sp-out").string(), "--offset=12288"}, 0);
  check(read(root / "sp-out/cli/sample.png") == read(src / "sample.png"));
  auto automatic = (root / "cli-ph3sx-auto.dat").string();
  run({"pack", automatic, src.string(), "--format=ph3sx"}, 0);
  run({"list", automatic}, 0);
  run({"verify", automatic}, 0);
}

auto luminance(ImVec4 c) -> double {
  auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
  return .2126 * linear(c.x) + .7152 * linear(c.y) + .0722 * linear(c.z);
}

#ifdef _WIN32
auto capture_archive() -> void {
  using namespace engine;
  std::error_code ec;
  fs::create_directories("build/ux", ec);
  check(!ec);
  presentation::Output output;
  auto                 renderer = std::make_unique<graphics::Renderer<graphics::D3d11Backend>>();
  auto&                gpu      = *renderer;
  check(static_cast<bool>(gpu.initialize({.prefer_warp = true, .enable_debug_layer = true, .prewarm = false})));
  check(gpu.telemetry().is_warp && gpu.telemetry().debug_layer_active);
  output.install(std::move(renderer));
  imgui::Host   host;
  imgui::Stats  stats;
  constexpr int width = 820, height = 548;
  auto          target = gpu.create_render_target(width, height);
  check(static_cast<bool>(target));
  for (auto theme: {config_ui::ThemeMode::light, config_ui::ThemeMode::dark}) {
    imgui::apply_theme(theme, 1);
    for (int state = 0; state < 5; ++state) {
      archiver_app::View view;
      view.palette  = config_ui::palette_for(theme);
      view.language = 1;
      auto& model   = view.model;
      if (state == 1 || state == 3) {
        model.roots = {"D:/project/image"};
        for (int i = 0; i < 16; ++i) {
          auto name = std::format("frame_{:02}.png", i);
          model.sources.push_back({
            .input =
              {.source_path = "D:/project/image/" + name,
                      .directory   = "image/",
                      .name        = name,
                      .size        = static_cast<std::uint64_t>(28150 + i * 1143)},
            .checked  = i != 1 && i != 4,
            .selected = i == 0 || i == 2,
            .search   = arc::folded(name)
          });
        }
        model.filter_sources({});
      }
      if (state == 2) {
        arc::ArchiveSummary summary{};
        summary.format = arc::Format::ph3sx;
        for (int i = 0; i < 12; ++i) {
          auto name = std::format("stage_{:02}.dnh", i);
          summary.entries.push_back(
            {.directory = "script/", .name = name, .size = 8192, .packed = 2048, .compression = arc::Compression::zlib}
          );
        }
        summary.entries.push_back({.directory = "image/", .name = "logo.png", .size = 4096});
        summary.total_raw_bytes    = 12 * 8192 + 4096;
        summary.total_stored_bytes = 12 * 2048 + 4096;
        model.install("D:/project/game.dat", std::move(summary));
        view.expand_key = true;
        ranges::copy(std::string_view{"stage"}, view.query.begin());
        model.filter(view.query.data());
        model.toggle(0, false);
        model.toggle(2, false);
      }
      if (state == 4) {
        archiver_app::FolderIndex index;
        index.root = "D:/project/素材";
        for (auto path: {"角色/a.dat", "背景/a.dat", "背景/二面/b.dat"}) {
          index.packages.push_back(
            {.relative = path, .output = {}, .format = arc::Format::ph3sx, .raw = 243512, .stored = 174521}
          );
        }
        index.skip("config.dat");
        model.install(std::move(index));
        model.toggle(0, false);
      }
      if (state == 3) {
        view.busy     = true;
        view.status   = labels::packing;
        view.progress = {.completed_items = 9, .total_items = 14};
      }
      for (int i = 0; i < 3; ++i) {
        host.begin({width, height, 1});
        check(view.draw() == labels::ready);
        check(static_cast<bool>(host.submit(output, stats, *target)) && stats.draws);
      }
      // Read back before sending pointer input to keep captures free of hover colors.
      unsigned                  w{}, h{};
      std::vector<std::uint8_t> pixels;
      check(static_cast<bool>(gpu.readback_rgba(*target, w, h, pixels)) && w == width && h == height);
      auto file = std::format("build/ux/archive-{}-{}.rgba", std::to_underlying(theme), state);
      check(io::atomic_write(io::native_path(file), std::as_bytes(std::span(pixels))).has_value());
      if (state == 1) {
        auto& io    = gui::GetIO();
        auto  frame = [&] {
          host.begin({width, height, 1});
          check(view.draw() == labels::ready);
          gui::EndFrame();
        };
        auto click = [&](float x, float y) {
          io.AddMousePosEvent(x, y);
          frame();
          for (bool down: {true, false}) {
            io.AddMouseButtonEvent(0, down);
            frame();
          }
        };
        // Hit a different column from the filename, then toggle only its checkbox.
        click(390, 235);
        check(!model.sources[0].selected && model.sources[1].selected && !model.sources[1].checked);
        click(45, 235);
        check(model.sources[1].selected && model.sources[1].checked);
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        click(105, 194);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frame();
        check(model.sources[0].selected && model.sources[1].selected);
        io.AddKeyEvent(ImGuiKey_Delete, true);
        frame();
        io.AddKeyEvent(ImGuiKey_Delete, false);
        io.AddMousePosEvent(-1, -1);
        frame();
        check(model.sources.size() == 14 && model.sources.front().input.name == "frame_02.png");
      }
    }
  }
  check(static_cast<bool>(gpu.destroy_render_target(*target)));
  check(static_cast<bool>(gpu.wait_idle()) && !gpu.telemetry().debug_error_count);
  std::println(
    "archive WARP={} debug={} errors={}",
    gpu.telemetry().is_warp,
    gpu.telemetry().debug_layer_active,
    gpu.telemetry().debug_error_count
  );
}

#endif
auto folder_unpack(fs::path const& root) -> void {
  using archiver_app::path_text;
  using archiver_app::process_folder;
  auto tree = root / "tree", target = root / "output-folder";
  auto character = engine::io::native_path("角色");
  fs::create_directories(tree / character);
  fs::create_directories(tree / "other" / "a");
  fs::create_directories(target);
  for (auto const& relative:
       {fs::path{character} / "a.dat", fs::path{"other/a.DAT"}, fs::path{"extra.bin"}, fs::path{"other/a/nested.dat"}})
    fs::create_hard_link(root / "cli.dat", tree / relative);
  write(tree / "other" / "plain.txt", "plain");
  write(tree / "bad.dat", "invalid");
  auto                source = path_text(tree);
  archiver_app::Model model;
  model.browsing = true;
  check(model.drop(std::array{source}) && model.browsing && model.batch());
  check(model.names.size() == 4 && model.folder.skipped == 1 && model.folder.first_skipped == "bad.dat");
  model.sort(true, {.column = 4, .descending = true});
  model.filter("other/");
  model.select(true);
  auto subset = model.package_selection(model.selected_indices());
  check(subset.size() == 2 && model.raw(0) == 3 && model.stored(0) == 3);
  auto          all = model.package_selection({});
  std::string   destination, failed;
  arc::Progress latest;
  auto          report = [&](arc::Progress const& current) { latest = current; };
  check(static_cast<bool>(process_folder(source, all, destination, {}, {}, report, failed)));
  check(latest.completed_items == 4 && latest.completed_bytes == 12 && failed.empty());
  destination = path_text(target);
  check(static_cast<bool>(process_folder(source, subset, destination, {}, {}, report, failed)));
  check(destination == path_text(target / "tree") && !fs::exists(target / "tree" / character));
  auto sample = read(root / "cli" / "sample.png");
  check(read(target / "tree" / "other" / "a (2)" / "cli" / "sample.png") == sample);
  check(read(target / "tree" / "other" / "a" / "nested" / "cli" / "sample.png") == sample);
  write(target / "tree" / "marker", "keep");
  destination = path_text(target);
  check(static_cast<bool>(process_folder(source, all, destination, {}, {}, report, failed)));
  check(destination == path_text(target / "tree (2)") && fs::file_size(target / "tree" / "marker") == 4);
  check(read(target / "tree (2)" / character / "a" / "cli" / "sample.png") == sample);
  check(read(target / "tree (2)" / "extra" / "cli" / "sample.png") == sample);
  std::stop_source stop;
  stop.request_stop();
  check(archiver_app::scan_folder(source, {}, stop.get_token()).error() == engine::error::cancelled);
  check(
    process_folder(source, all, destination, {}, stop.get_token(), report, failed).error() == engine::error::cancelled
  );
  model.close_archive();
  check(!model.batch() && model.names.empty() && model.folder.root.empty());
}

auto model_and_view(fs::path const& root) -> void {
  for (auto const& text: labels::strings)
    for (auto value: text) check(!value.empty() && engine::text::from_utf8(value).has_value());
  archiver_app::View view;
  auto&              model = view.model;
  auto               dir   = root / "inputs";
  write(dir / "a.dat", "data");
  write(dir / "b.txt", "b");
  check(model.drop(std::array{engine::io::utf8_path(dir.native())}) && model.sources.size() == 2);
  model.sources[0].checked = false;
  check(model.selected_inputs().size() == 1);
  write(dir / "a.dat", "changed");
  check(fs::remove(dir / "b.txt"));
  write(dir / "c.txt", "c");
  check(
    model.rescan()
    && model.sources.size() == 2
    && model.sources[0].input.size == 7
    && !model.sources[0].checked
    && model.sources[1].checked
  );
  model.choose(1, false, false);
  model.remove();
  check(model.rescan() && model.sources.size() == 1);
  model.clear();
  check(model.roots.empty() && model.sources.empty());
  auto path = engine::io::utf8_path((root / "cli.dat").native());
  using archiver_app::path_text;
  folder_unpack(root);
  auto folder = path_text(dir);
  auto batch  = std::array<std::string_view, 2>{path, folder};
  check(archiver_app::gui_paths(batch).size() == 2);
  for (auto word: {"pack", "unpack", "inspect", "verify", "list", "help", "--help", "-h", "--bogus"})
    check(archiver_app::gui_paths(std::array<std::string_view, 2>{word, path}).empty());
  check(archiver_app::gui_paths(std::array<std::string_view, 2>{path, "-h"}).empty());
  check(archiver_app::gui_paths(std::array<std::string_view, 1>{"not-present"}).empty());
  archiver_app::Inbox inbox;
  check(inbox.push({path}, true) && inbox.push({folder}, false));
  check(!inbox.take(true, false) && !inbox.take(false, true));
  auto first = inbox.take(false, false);
  check(first && first->launch && first->paths.front() == path);
  auto second = inbox.take(false, false);
  check(second && !second->launch && second->paths.front() == folder && !inbox.take(false, false));
  check(model.drop(std::array{path}) && model.browsing && model.archive_path == path && model.sources.empty());
  model.toggle(0, false);
  model.sort(true, {.column = 2, .descending = true});
  check(model.visible.front() == 1 && model.checked[0]);
  model.toggle(0, true);
  check(model.selected_indices().size() == 2);
  model.directory(1, false);
  check(model.selected_indices().empty());
  model.sort(true, {.column = 3, .descending = false});
  check(model.visible.front() == 0);
  model.directory(0, true);
  check(model.selected_indices().size() == 2);
  view.query.front() = 'x';
  view.close_archive();
  check(
    model.archive_path.empty()
    && model.archive.entries.empty()
    && model.names.empty()
    && model.search_names.empty()
    && model.checked.empty()
    && model.visible.empty()
    && !model.anchor_entry
    && !model.archive_sort.column
    && model.pending_archive_path.empty()
    && !model.last_error
    && !view.query.front()
  );
  check(!model.drop(std::array{folder}) && model.browsing && model.archive_path == folder && model.sources.empty());
  check(!model.can_process() && model.retry_folder() && !model.folder.first_skipped.empty());
  fs::rename(dir / "a.dat", dir / "a.txt");
  check(model.drop(std::array{folder}) && !model.browsing && model.sources.size() == 2);
  check(model.suggested_path() == path_text(root / "inputs.dat"));
  check(model.drop(std::array{path}) && !model.browsing && model.sources.size() == 3);
  check(model.drop(std::array{path}, {}, true) && model.browsing && model.sources.size() == 3);
  auto renamed = path_text(root / "other.xyz");
  fs::create_hard_link(root / "cli.dat", root / "other.xyz");
  check(model.drop(std::array{renamed}) && model.browsing);
  check(model.drop(std::array{path_text(dir / "c.txt")}) && !model.browsing);
  model.clear();
  check(model.drop(std::array{folder, path}) && !model.browsing && model.sources.size() == 3);
  model.sort(false, {.column = 1, .descending = false});
  model.choose(0, false, false);
  model.choose(1, true, false);
  check(model.sources[model.source_visible[0]].selected && model.sources[model.source_visible[1]].selected);
  model.filter_sources("C.TXT");
  check(model.source_visible.size() == 1);
  model.include_visible(false);
  check(model.selected_inputs().size() == 2);
  model.include_visible(true);
  model.remove();
  check(model.sources.size() == 2 && !model.has_selection());
  model.filter_sources({});
  check(model.has_selection() && model.selected_inputs().size() == 2);
  model.choose(0, false, false);
  model.choose(1, false, true);
  model.remove();
  check(model.sources.empty() && !model.anchor_source);
  model.clear();
  check(model.drop(std::array{folder}));
  model.filter_sources("INPUTS");
  check(model.source_visible.size() == 2);
  model.filter_sources({});
  model.choose(0, false, false);
  model.remove();
  check(model.has_selection() && model.sources.size() == 1);
  model.clear();
  auto nested_file = path_text(dir / "c.txt");
  check(model.add(std::array{folder, nested_file}) && model.sources.size() == 3);
  model.choose(0, false, false);
  // A loose c.txt and the nested c.txt share one physical path. On POSIX both
  // use forward slashes, so select a different archive member for this filter.
  model.filter_sources("inputs/a.txt");
  check(model.source_visible.size() == 1 && !model.has_selection());
  model.remove();
  check(model.sources.size() == 3);
  model.clear();
  model.browsing   = true;
  auto const keyed = engine::io::utf8_path((root / "cli-ph3sx.dat").native());
  check(model.drop(std::array{keyed}, view.archive_key.data()));
  view.loaded(model.drop(std::array{keyed}, "wrong"));
  check(model.pending_archive_path == keyed && model.last_error && view.expand_key && !view.error_detail.empty());
  check(!model.can_process() && !model.retry_folder() && model.retry_target() == keyed);
  ranges::copy(std::string_view{"fixture secret"}, view.archive_key.begin());
  view.loaded(model.retry(view.archive_key.data()));
  check(
    !model.last_error && model.pending_archive_path.empty() && model.archive_path == keyed && view.error_detail.empty()
  );
  check(view.job_options(true).key.empty());
  model.options.format = arc::Format::ph3sx;
  auto snapshot        = view.job_options(true);
  check(snapshot.key == "fixture secret" && view.job_options(false).key == snapshot.key);
  view.show_key = true;
  view.close_archive();
  check(!model.can_process() && model.retry_target().empty() && !view.show_key && !model.retry("test"));
  check(view.job_options(true).key.empty() && view.job_options(false).key.empty());
  check(arc::verify(keyed, arc::Format::auto_detect, 0, {}, arc::ignore_progress, nullptr, snapshot.key).has_value());
  check(model.drop(std::array{path}) && model.visible.size() == 2);
  check(archiver_app::display_size(1023) == "1023 B");
  check(archiver_app::display_size(1536) == "1.5 KiB");
  check(archiver_app::display_size(1048576) == "1.00 MiB");
  model.filter(".PnG");
  model.select(true);
  check(model.visible.size() == 1 && model.selected_indices() == std::vector<std::size_t>{1});
  model.filter({});
  model.select(false);
  check(model.selected_indices().empty());
  engine::imgui::Host host;
  for (auto theme:
       {engine::config_ui::ThemeMode::light,
        engine::config_ui::ThemeMode::dark,
        engine::config_ui::ThemeMode::high_contrast}) {
    view.palette = engine::config_ui::palette_for(theme);
    engine::imgui::apply_theme(theme, 1);
    auto const& colors  = gui::GetStyle().Colors;
    auto        matches = [&](int id, std::uint32_t rgb) {
      auto expected = engine::imgui::color(rgb);
      auto actual   = colors[id];
      check(actual.x == expected.x && actual.y == expected.y && actual.z == expected.z);
    };
    matches(ImGuiCol_Header, view.palette.control_hover);
    matches(ImGuiCol_HeaderHovered, view.palette.control_active);
    matches(ImGuiCol_CheckboxSelectedBg, view.palette.control_active);
    auto fg = luminance(colors[ImGuiCol_Text]), bar = luminance(colors[ImGuiCol_PlotHistogram]);
    check((ranges::max(fg, bar) + .05) / (ranges::min(fg, bar) + .05) >= 4.5);
    if (theme == engine::config_ui::ThemeMode::dark) {
      check(luminance(colors[ImGuiCol_HeaderHovered]) > luminance(colors[ImGuiCol_Header]));
      check(luminance(colors[ImGuiCol_HeaderActive]) > luminance(colors[ImGuiCol_HeaderHovered]));
    }
    for (view.language = 0; view.language < 3; ++view.language)
      for (bool browse: {false, true}) {
        model.browsing = browse;
        for (int frame = 0; frame < 2; ++frame) {
          host.begin({600, 420, 1});
          check(view.draw() == labels::ready);
          gui::Begin("##test_key");
          view.key_field();
          gui::End();
          gui::EndFrame();
        }
      }
  }
}
}  // namespace

auto main(int argc, char** argv) -> int {
  auto const                              arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.empty()) return 2;
  {
    std::array<std::string_view, 2> gui_args{"tool", "--allow-multiple"};
    auto                            gui = engine::platform::startup_arguments(gui_args);
    check(gui.allow_multiple && gui.options.empty());
    std::array<std::string_view, 3> cli_args{"tool", "--help", "--allow-multiple"};
    auto                            cli = engine::platform::startup_arguments(cli_args);
    check(cli.allow_multiple && cli.options.size() == 1 && cli.options.front() == cli_args[1]);
  }
  static_assert(engine::vfs::fnv1a("Mima for Touhou 18") == 0x733f7b7bu);
  static_assert(engine::vfs::v130_keys({}).base == 0x1bu && engine::vfs::v130_keys({}).step == 0xfeu);
  {
    constexpr std::string_view custom{"custom-sp-key"};
    constexpr auto             h  = engine::vfs::fnv1a(custom);
    constexpr auto             b0 = h & 0xffu, b1 = (h >> 8u) & 0xffu, b2 = (h >> 16u) & 0xffu, b3 = (h >> 24u) & 0xffu;
    constexpr auto             expected_base = static_cast<std::uint8_t>(
      b0
      ^ b1
      ^ (b3 & 0x66u)
      ^ (b2 | 0x3cu)
      ^ ((h >> 20u) & 0xffu)
      ^ (((h >> 12u) & 0xffu) | 0x7bu)
      ^ (((h >> 4u) & 0xffu) & 0xe4u)
      ^ 0xcau
    );
    constexpr auto expected_step = static_cast<std::uint8_t>(b0 ^ b3 ^ (b2 | 0x68u) ^ (b1 & 0xaau) ^ 0x37u);
    static_assert(engine::vfs::v130_keys(custom).base == expected_base);
    static_assert(engine::vfs::v130_keys(custom).step == expected_step);
  }
  auto [base, step] = engine::vfs::ph3sx_keys({});
  check(base == 46 && step == 179);
  std::array<std::byte, 28> header{};
  std::array<std::byte, 3>  table{};
  engine::vfs::shift_block(header, base, step);
  check(header.back() == std::byte{15} && base == 194);
  engine::vfs::shift_block(table, base, step);
  check(table == std::array{std::byte{194}, std::byte{117}, std::byte{40}});
  auto root = fs::absolute(std::format("archive-test-{}", chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directory(root));
  for (auto format:
       {arc::Format::classic_utf16,
        arc::Format::classic_cp932,
        arc::Format::classic_cp936,
        arc::Format::utf8,
        arc::Format::ph3sx,
        arc::Format::ph3sx_sp})
    for (bool compressed: {false, true}) round_trip(root, format, compressed);
  auto nested = root;
  while (nested.native().size() < 275) nested /= "directory_123456789";
  auto const name = "中文弾幕風.txt";
  write(nested / engine::io::native_path(name), "long path");
  auto files = engine::io::list_directory(engine::io::utf8_path(nested.native()));
  check(files && files->size() == 1 && files->front().name == name && files->front().is_regular_file);
  check(fs::remove(engine::io::extended_path((nested / engine::io::native_path(name)).native())));
  while (nested != root) {
    check(fs::remove(engine::io::extended_path(nested.native())));
    nested = nested.parent_path();
  }
  sx_mounts(root);
  failures(root);
#ifdef _WIN32
  command_line(root, fs::path(options[0]).parent_path() / "dnc_archiver.exe");
  if (options.size() == 2 && options[1] == "--capture-warp") capture_archive();
#else
  command_line(root, fs::path(options[0]).parent_path() / "dnc_archiver");
#endif
  model_and_view(root);
  check(root.parent_path() == fs::current_path() && root.filename().string().starts_with("archive-test-"));
  check(fs::remove_all(root) > 0);
}
