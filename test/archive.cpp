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
import dnc.archive.view;

namespace {
namespace arc    = engine::archive;
namespace fs     = std::filesystem;
namespace labels = archive_app::labels;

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

auto round_trip(fs::path const& root, arc::Format format, bool compressed) -> void {
  auto dir  = root / std::format("tree-{}-{}", std::to_underlying(format), compressed);
  dir      /= format == arc::Format::classic_cp936 ? L"简体龙" : L"弾幕風";
  auto deep = dir;
  for (int i = 0; i < 12; ++i) deep /= L"long_directory_name_012345";
  write(dir / "empty.txt", {});
  write(dir / "script.txt", std::string(10240, 'a'));
  write(deep / "image.PNG", std::string(4096, 'p'));
  std::vector<arc::PackInput> items;
  std::size_t                 skipped{};
  std::array paths{engine::io::utf8_path(dir.native()), "\\\\?\\" + engine::io::utf8_path(dir.native())};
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
  check(info && info->format == format && info->compressed_table == (compressed || format == arc::Format::ph3sx) && info->entries.size() == 3);
  check(info->total_raw_bytes == 14336 && info->total_stored_bytes < 5000);
  auto automatic = arc::inspect(path);
  check(automatic && automatic->entries.size() == 3);
  check(automatic->format == format);
  auto report = arc::verify(path, format);
  check(report && report->checked_entries == items.size() && report->checked_bytes == 14336);
  auto target = root / "out";
  check(arc::unpack(path, engine::io::utf8_path(target.native()), {}, {.format = format}).has_value());
  auto                    vfs = engine::vfs::index_archive(path);
  engine::vfs::FileSystem mounted;
  auto                    result = mounted.mount(path);
  check(result && *result && vfs && vfs->size() == items.size());
  auto const module = engine::io::utf8_path(root.native());
  engine::runtime::VfsHost host(module);
  std::string conflict;
  check(host.mount(path, conflict).value_or(false));
  auto const& nested = std::ranges::max_element(items, {}, [](auto const& item) { return item.directory.size(); })->directory;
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
  check(!arc::unpack(path, engine::io::utf8_path(target.native()), {}, {.format = format, .overwrite = false}));
  std::array<std::size_t, 1> selected{1};
  auto                       subset = dir.parent_path() / "selection";
  check(arc::unpack(path, engine::io::utf8_path(subset.native()), selected, {.format = format}).has_value());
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

auto fixture(std::string const& dir, std::string const& name, bool duplicate = false) -> std::string {
  auto field  = [](std::string const& text) { return word(static_cast<std::uint32_t>(text.size())) + text; };
  auto body   = field(dir) + field(name) + word(1) + word(3) + word(3);
  auto count  = duplicate ? 2u : 1u;
  auto size   = static_cast<std::uint32_t>(body.size() + 4);
  auto record = word(size) + body + word(20 + count * (4 + size));
  return "ArchiveFile" + word(count) + std::string(5, '\0') + record + (duplicate ? record : "") + "abc";
}

auto failures(fs::path const& root) -> void {
  auto path = engine::io::utf8_path((root / "bad.dat").native());
  for (auto const& dir: {"../", "/", "C:/", "a\\b/", "a/../", "a//b/", "LPT1/", "bad./"}) {
    write(path, fixture(dir, "escape.txt"));
    check(!arc::inspect(path) && !arc::unpack(path, engine::io::utf8_path((root / "unsafe").native()), {}, {}));
  }
  for (std::string const& name: std::vector<std::string>{
         ".", "..", "../escape.txt", "/x", "x:y", "a\\b", "NUL.txt", "COM1", "", std::string("a\0b", 3)
       }) {
    write(path, fixture("", name));
    check(!arc::inspect(path));
  }
  write(path, fixture("", "same", true));
  check(!arc::inspect(path));
  write(path, fixture("", "woo.txt"));
  check(arc::verify(path).has_value() && arc::unpack(path, engine::io::utf8_path((root / "woo").native()), {}, {}).has_value());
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
  check(arc::verify(path, {}, 2, {}, {}, &entry).has_value() && entry.empty());
  check(arc::unpack(path, engine::io::utf8_path((root / "valid").native()), {}, {}).has_value());
  check(read(root / "valid" / source.filename()) == read(source));
  auto blocked = arc::unpack(path, engine::io::utf8_path((source / "blocked").native()), {}, {});
  check(!blocked && blocked.error() == engine::error::write_failed);
  auto saved = read(path);
  for (bool truncate: {false, true}) {
    auto data = saved;
    if (truncate) data.pop_back();
    else data.back() ^= std::byte{1};
    check(engine::io::atomic_write(engine::io::native_path(path), data).has_value());
    auto damaged = arc::verify(path, {}, 2, {}, {}, &entry);
    check(!damaged && damaged.error() == engine::error::invalid_stream);
    check(truncate ? entry.empty() : entry == engine::io::utf8_path(source.filename().native()));
    check(!arc::unpack(path, engine::io::utf8_path((root / "broken").native()), {}, {}));
  }
  check(arc::pack(path, items, {.compress_table = true}).has_value());
  auto bad_index = read(path);
  bad_index[20] ^= std::byte{1};
  check(engine::io::atomic_write(engine::io::native_path(path), bad_index).has_value() && !arc::inspect(path));
  check(arc::pack(path, items, {}).has_value());
  std::stop_source cancelled;
  cancelled.request_stop();
  entry        = "stale";
  auto stopped = arc::verify(path, {}, 1, cancelled.get_token(), {}, &entry);
  check(!stopped && stopped.error() == engine::error::cancelled && entry.empty());
  check(!arc::unpack(path, engine::io::utf8_path((root / "stopped").native()), {}, {}, cancelled.get_token()));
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
  auto result = arc::verify(path, {}, 4, {}, {}, &entry);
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
    check(bool(child));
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
  auto ph3sx = (root / "cli-ph3sx.dat").string();
  auto ph3out = root / "ph3sx-out";
  run({"pack", ph3sx, src.string(), "--format=ph3sx", "--key=fixture secret"}, 0);
  check(run({"list", ph3sx, "--format=ph3sx", "--key=fixture secret"}, 0)
          .contains("cli/sample.png\t3\t3\traw"));
  run({"verify", ph3sx, "--format=ph3sx", "--key=fixture secret"}, 0);
  run({"verify", ph3sx, "--format=ph3sx", "--key=wrong"}, 1);
  run({"unpack", ph3sx, ph3out.string(), "--format=ph3sx", "--key=fixture secret"}, 0);
  check(read(ph3out / "cli" / "sample.png") == read(src / "sample.png"));
  auto ph3auto = root / "ph3sx-auto-out";
  check(run({"list", ph3sx}, 0).contains("cli/sample.png\t3\t3\traw"));
  run({"verify", ph3sx}, 0);
  run({"unpack", ph3sx, ph3auto.string()}, 0);
  check(read(ph3auto / "cli" / "sample.png") == read(src / "sample.png"));
  auto automatic = (root / "cli-ph3sx-auto.dat").string();
  run({"pack", automatic, src.string(), "--format=ph3sx"}, 0);
  run({"list", automatic}, 0);
  run({"verify", automatic}, 0);
}

auto model_and_view(fs::path const& root) -> void {
  for (auto const& text: labels::strings)
    for (auto value: text) check(!value.empty() && engine::text::from_utf8(value).has_value());
  archive_app::View view;
  auto&             model = view.model;
  auto              dir   = root / "inputs";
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
  model.highlighted = 1;
  model.remove();
  check(model.rescan() && model.sources.size() == 1);
  model.clear();
  check(model.roots.empty() && model.sources.empty());
  auto path = engine::io::utf8_path((root / "cli.dat").native());
  check(model.drop(std::array{path}) && model.sources.size() == 1 && model.archive_path.empty());
  model.browsing = true;
  auto const keyed = engine::io::utf8_path((root / "cli-ph3sx.dat").native());
  check(model.drop(std::array{keyed}, view.archive_key.data()));
  check(!model.drop(std::array{keyed}, "wrong"));
  std::ranges::copy(std::string_view{"fixture secret"}, view.archive_key.begin());
  check(model.drop(std::array{keyed}, view.archive_key.data()));
  check(view.job_options(true).key.empty());
  model.options.format = arc::Format::ph3sx;
  auto snapshot = view.job_options(true);
  check(snapshot.key == "fixture secret" && view.job_options(false).key == snapshot.key);
  view.archive_key.fill(0);
  check(view.job_options(true).key.empty() && view.job_options(false).key.empty());
  check(arc::verify(keyed, arc::Format::auto_detect, 0, {}, {}, nullptr, snapshot.key).has_value());
  check(model.drop(std::array{path}) && model.visible.size() == 2);
  check(archive_app::display_size(1023) == "1023 B");
  check(archive_app::display_size(1536) == "1.5 KiB");
  check(archive_app::display_size(1048576) == "1.00 MiB");
  model.filter(".PnG");
  model.select(true);
  check(model.visible.size() == 1 && model.selected_indices() == std::vector<std::size_t>{1});
  model.filter({});
  model.select(false);
  check(model.selected_indices().empty());
  engine::imgui::Host host;
  for (auto theme: {engine::config_ui::ThemeMode::light, engine::config_ui::ThemeMode::dark}) {
    view.palette = engine::config_ui::palette_for(theme);
    engine::imgui::apply_theme(theme, 1);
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
  auto const arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (options.empty()) return 2;
  {
    std::array<std::string_view, 2> gui_args{"tool", "--allow-multiple"};
    auto gui = engine::platform::startup_arguments(gui_args);
    check(gui.allow_multiple && gui.options.empty());
    std::array<std::string_view, 3> cli_args{"tool", "--help", "--allow-multiple"};
    auto cli = engine::platform::startup_arguments(cli_args);
    check(cli.allow_multiple && cli.options.size() == 1 && cli.options.front() == cli_args[1]);
  }
  static_assert(engine::vfs::fnv1a("Mima for Touhou 18") == 0x733f7b7bu);
  auto [base, step] = engine::vfs::ph3sx_keys({});
  check(base == 46 && step == 179);
  std::array<std::byte, 28> header{};
  std::array<std::byte, 3> table{};
  engine::vfs::shift_block(header, base, step);
  check(header.back() == std::byte{15} && base == 194);
  engine::vfs::shift_block(table, base, step);
  check(table == std::array{std::byte{194}, std::byte{117}, std::byte{40}});
  auto root = fs::absolute(std::format("archive-test-{}", std::chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directory(root));
  for (auto format: {arc::Format::classic_utf16, arc::Format::classic_cp932, arc::Format::classic_cp936,
                     arc::Format::utf8, arc::Format::ph3sx})
    for (bool compressed: {false, true}) round_trip(root, format, compressed);
  auto nested = root;
  while (nested.native().size() < 275) nested /= "directory_123456789";
  auto const name = "中文弾幕風.txt";
  write(nested / *engine::text::from_utf8(name), "long path");
  auto files = engine::io::list_directory(*engine::text::to_utf8(nested.native()));
  check(files && files->size() == 1 && files->front().name == name && files->front().is_regular_file);
  check(fs::remove(engine::io::extended_path((nested / *engine::text::from_utf8(name)).native())));
  while (nested != root) {
    check(fs::remove(engine::io::extended_path(nested.native())));
    nested = nested.parent_path();
  }
  failures(root);
  command_line(root, fs::path(options[0]).parent_path() / "dnc_archive.exe");
  model_and_view(root);
  check(root.parent_path() == fs::current_path() && root.filename().string().starts_with("archive-test-"));
  check(fs::remove_all(root) > 0);
}
