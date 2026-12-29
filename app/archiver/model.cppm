export module dnc.archiver.model;
import std;
export import dnc.engine.core.archive;
import dnc.engine.asset.unicode;

export namespace archiver_app {
namespace arc = engine::archive;

namespace fs = std::filesystem;

inline auto path_text(fs::path const& path) -> std::string { return engine::io::utf8_path(path.native()); }

inline auto gui_paths(std::span<std::string_view const> args) -> std::vector<std::string> {
  static constexpr auto commands =
    std::to_array<std::string_view>({"pack", "unpack", "inspect", "verify", "list", "help"});
  if (args.empty() || std::ranges::contains(commands, args.front())) return {};
  std::vector<std::string> result;
  for (auto arg: args) {
    if (arg.empty() || arg.starts_with('-')) return {};
    std::error_code ec;
    auto            native = engine::io::native_path(arg);
    if (native.empty()) return {};
    auto path = fs::absolute(native, ec);
    if (ec) return {};
    auto info = fs::status(engine::io::extended_path(path.native()), ec);
    if (ec || !(fs::is_directory(info) || fs::is_regular_file(info))) return {};
    result.push_back(path_text(path));
  }
  return result;
}

struct Sort {
  int  column{};
  bool descending{};
};

inline auto stored_size(arc::EntryInfo const& entry) -> std::uint64_t {
  return entry.compression == arc::Compression::none ? entry.size : entry.packed;
}

// The same source can appear both as a root and inside a dropped folder.
using SourceKey = std::pair<std::string, std::string>;

inline auto source_key(arc::PackInput const& input) -> SourceKey { return {input.source_path, input.directory}; }

struct Source {
  arc::PackInput input;
  bool           checked{true};
  bool           selected{};
  std::string    search;
};

struct Request {
  std::vector<std::string> paths;
  bool                     launch{};
};

struct Inbox {
  std::deque<Request> requests;

  auto push(std::vector<std::string> paths, bool launch) -> bool {
    if (paths.empty() || requests.size() >= 32) return false;
    requests.push_back({.paths = std::move(paths), .launch = launch});
    return true;
  }

  auto take(bool busy, bool dialog) -> std::optional<Request> {
    if (busy || dialog || requests.empty()) return {};
    auto request = std::move(requests.front());
    requests.pop_front();
    return request;
  }
};

// Rows in a folder view identify source archives, never entries inside them.
struct Package {
  std::string   relative, output;
  arc::Format   format{};
  std::uint64_t raw{}, stored{};
};

struct FolderIndex {
  std::string          root;
  std::vector<Package> packages;
  std::size_t          skipped{};
  std::string          first_skipped;

  auto skip(std::string const& path) -> void {
    ++skipped;
    if (first_skipped.empty()) first_skipped = path;
  }
};

inline auto scan_folder(
  std::string            root,
  std::string_view       key,
  std::stop_token        stop,
  arc::progress_callback notify = arc::ignore_progress
) -> engine::result<FolderIndex> {
  FolderIndex result;
  result.root = std::move(root);
  std::vector<std::string> directories(1);
  std::set<std::string>    occupied;
  auto                     native = fs::path{engine::io::native_path(result.root)};
  std::uint64_t            scanned{};
  while (!directories.empty()) {
    if (stop.stop_requested()) return std::unexpected(engine::error::cancelled);
    auto prefix = std::move(directories.back());
    directories.pop_back();
    auto entries = engine::io::list_directory(path_text(native / engine::io::native_path(prefix)));
    if (!entries) {
      if (prefix.empty()) return std::unexpected(entries.error());
      result.skip(prefix);
      continue;
    }
    for (auto const& item: *entries) {
      if (stop.stop_requested()) return std::unexpected(engine::error::cancelled);
      auto name = prefix + item.name;
      if (item.is_reparse_point) continue;
      if (item.is_directory) {
        directories.push_back(name + "/");
        occupied.insert(arc::folded(name));
        continue;
      }
      if (!item.is_regular_file) continue;
      auto file = fs::path{engine::io::native_path(name)};
      auto path = path_text(native / file);
      auto info = arc::inspect(path, arc::Format::auto_detect, key);
      if (info) {
        result.packages.push_back(
          {.relative = name,
           .output   = {},
           .format   = info->format,
           .raw      = info->total_raw_bytes,
           .stored   = info->total_stored_bytes}
        );
      } else if (arc::folded(path_text(file.extension())) == ".DAT") result.skip(name);
      ++scanned;
      notify({.completed_items = scanned});
    }
  }
  // Reserve actual directory names first. Two archives with the same stem must
  // never write into one another's output, even on case-insensitive volumes.
  std::ranges::sort(result.packages, {}, &Package::relative);
  for (auto& item: result.packages) {
    auto file = fs::path{engine::io::native_path(item.relative)};
    file.replace_extension();
    auto base = path_text(file);
    if (base.empty() || base.ends_with('.') || base.ends_with(' ')) base = item.relative;
    item.output = base;
    for (int n = 2; !occupied.insert(arc::folded(item.output)).second; ++n)
      item.output = std::format("{} ({})", base, n);
  }
  return result;
}

inline auto process_folder(
  std::string const&       source,
  std::span<Package const> packages,
  std::string&             destination,
  std::string_view         key,
  std::stop_token          stop,
  arc::progress_callback   notify,
  std::string&             failed
) -> engine::status {
  if (packages.empty()) return std::unexpected(engine::error::invalid_argument);
  if (stop.stop_requested()) return std::unexpected(engine::error::cancelled);
  auto     root   = fs::path{engine::io::native_path(source)}.lexically_normal();
  auto     verify = destination.empty();
  fs::path output;
  if (!verify) {
    auto parent = fs::path{engine::io::native_path(destination)};
    auto name   = root.filename();
    if (name.empty()) name = root.parent_path().filename();
    if (name.empty() || name == "." || name == "..") name = "archive";
    for (int n = 1;; ++n) {
      if (stop.stop_requested()) return std::unexpected(engine::error::cancelled);
      output = parent / name;
      if (n != 1) output += engine::io::native_path(std::format(" ({})", n));
      std::error_code ec;
      if (fs::create_directory(engine::io::extended_path(output.native()), ec)) break;
      if (ec && ec != std::errc::file_exists) return std::unexpected(engine::error::write_failed);
    }
    destination = path_text(output);
  }
  arc::Progress progress{.total_items = packages.size()};
  for (auto const& item: packages) progress.total_bytes += item.raw;
  for (auto const& item: packages) {
    if (stop.stop_requested()) return std::unexpected(engine::error::cancelled);
    failed      = item.relative;
    auto path   = path_text(root / engine::io::native_path(item.relative));
    auto update = [&](arc::Progress const& inner) {
      auto current             = progress;
      current.completed_bytes += std::ranges::min(inner.completed_bytes, item.raw);
      notify(current);
    };
    if (verify) {
      std::string entry;
      auto        result = arc::verify(path, arc::Format::auto_detect, 0, stop, update, &entry, key);
      if (!result) {
        if (!entry.empty()) failed += " / " + entry;
        return std::unexpected(result.error());
      }
    } else {
      auto relative = fs::path{engine::io::native_path(item.output)}.lexically_normal();
      if (relative.empty() || relative.has_root_path() || *relative.begin() == ".." || relative == ".")
        return std::unexpected(engine::error::invalid_argument);
      auto target = path_text(output / relative);
      auto result = arc::unpack(
        {.archive = path, .directory = target}, {}, {.overwrite = false, .key = std::string{key}}, stop, update
      );
      if (!result) return result;
    }
    ++progress.completed_items;
    progress.completed_bytes += item.raw;
    notify(progress);
  }
  failed.clear();
  return {};
}

struct Model {
  static constexpr std::array formats{
    arc::Format::classic_utf16,
    arc::Format::classic_cp932,
    arc::Format::classic_cp936,
    arc::Format::utf8,
    arc::Format::ph3sx,
    arc::Format::ph3sx_sp
  };
  std::vector<std::string>     roots;
  std::vector<Source>          sources;
  std::set<SourceKey>          removed;
  std::optional<std::size_t>   anchor_source, anchor_entry;
  std::vector<std::size_t>     source_visible;
  std::string                  source_filter, pending_archive_path;
  std::optional<engine::error> last_error;
  Sort                         source_sort, archive_sort;
  arc::PackOptions             options;
  bool                         browsing{};
  std::string                  archive_path;
  arc::ArchiveSummary          archive;
  std::vector<std::string>     names;
  std::vector<std::string>     search_names;
  std::vector<std::uint8_t>    checked;
  std::vector<std::size_t>     visible;

  FolderIndex folder;

  [[nodiscard]] auto batch() const noexcept -> bool { return !folder.packages.empty(); }

  [[nodiscard]] auto can_process() const noexcept -> bool {
    return !archive_path.empty() && pending_archive_path.empty() && (folder.root.empty() || batch());
  }

  [[nodiscard]] auto retry_target() const noexcept -> std::string const& {
    return pending_archive_path.empty() ? archive_path : pending_archive_path;
  }

  [[nodiscard]] auto retry_folder() const noexcept -> bool {
    return !folder.root.empty() && retry_target() == folder.root;
  }

  auto raw(std::size_t i) const -> std::uint64_t { return batch() ? folder.packages[i].raw : archive.entries[i].size; }

  auto stored(std::size_t i) const -> std::uint64_t {
    return batch() ? folder.packages[i].stored : stored_size(archive.entries[i]);
  }

  auto package_selection(std::span<std::size_t const> indices) const -> std::vector<Package> {
    if (!batch() || indices.empty()) return folder.packages;
    std::vector<Package> result;
    for (auto i: indices) result.push_back(folder.packages.at(i));
    return result;
  }

  auto sort(bool browse, Sort order) -> void {
    (browse ? archive_sort : source_sort) = order;
    auto compare                          = [&](std::size_t i, std::size_t j) {
      if (browse) {
        switch (order.column) {
        case 1: return search_names[i] <=> search_names[j];
        case 2: return raw(i) <=> raw(j);
        case 3: return stored(i) <=> stored(j);
        case 4:
          return batch() ? folder.packages[i].format <=> folder.packages[j].format
                         : archive.entries[i].compression <=> archive.entries[j].compression;
        }
      } else {
        auto const& a = sources[i].input;
        auto const& b = sources[j].input;
        switch (order.column) {
        case 1: return a.name <=> b.name;
        case 2: return a.directory <=> b.directory;
        case 3: return a.size <=> b.size;
        case 4: return a.source_path <=> b.source_path;
        }
      }
      return i <=> j;
    };
    if (order.column)
      std::ranges::sort(browse ? visible : source_visible, [&](auto i, auto j) {
        auto result = compare(i, j);
        return result == 0 ? i < j : order.descending ? result > 0 : result < 0;
      });
  }

  auto filter_sources(std::string_view query) -> void {
    source_filter = arc::folded(std::string{query});
    source_visible.clear();
    for (std::size_t i = 0; i < sources.size(); ++i)
      if (sources[i].search.contains(source_filter)) source_visible.push_back(i);
    sort(false, source_sort);
  }

  auto choose(std::size_t row, bool ctrl, bool shift) -> void {
    if (row >= source_visible.size()) return;
    auto index  = source_visible[row];
    auto anchor = std::ranges::find(source_visible, anchor_source.value_or(sources.size()));
    if (!ctrl)
      for (auto& source: sources) source.selected = false;
    if (shift && anchor != source_visible.end()) {
      auto start = static_cast<std::size_t>(anchor - source_visible.begin());
      for (auto i = std::ranges::min(start, row); i <= std::ranges::max(start, row); ++i)
        sources[source_visible[i]].selected = true;
    } else {
      sources[index].selected = !ctrl || !sources[index].selected;
      anchor_source           = index;
    }
  }

  auto has_selection() const -> bool {
    return std::ranges::any_of(source_visible, [&](auto i) { return sources[i].selected; });
  }

  auto include_visible(bool value) -> void {
    for (auto i: source_visible) sources[i].checked = value;
  }

  auto rescan() -> bool {
    std::vector<arc::PackInput> inputs;
    std::vector<std::string>    existing;
    for (auto const& path: roots) {
      std::error_code ec;
      if (std::filesystem::exists(engine::io::extended_path(engine::io::native_path(path)), ec))
        existing.push_back(path);
      if (ec) {
        last_error = engine::error::read_failed;
        return false;
      }
    }
    if (auto result = arc::collect_inputs(existing, inputs); !result) {
      last_error = result.error();
      return false;
    }
    last_error.reset();
    std::set<SourceKey> excluded;
    for (auto const& row: sources)
      if (!row.checked) excluded.insert(source_key(row.input));
    anchor_source.reset();
    sources.clear();
    for (auto& item: inputs) {
      auto key = source_key(item);
      if (removed.contains(key)) continue;
      bool include = !excluded.contains(key);
      auto search  = arc::folded(item.directory + item.name + "\n" + item.source_path);
      sources.push_back({.input = std::move(item), .checked = include, .search = std::move(search)});
    }
    filter_sources(source_filter);
    return true;
  }

  auto add(std::span<std::string const> paths) -> bool {
    auto previous    = roots.size();
    auto old_removed = removed;
    for (auto const& path: paths) {
      if (!std::ranges::contains(roots, path)) roots.push_back(path);
      removed.erase({path, {}});
    }
    if (rescan()) return true;
    roots.resize(previous);
    removed = std::move(old_removed);
    return false;
  }

  auto remove() -> void {
    auto                next = source_visible.size();
    std::set<SourceKey> discard;
    for (std::size_t row = 0; row < source_visible.size(); ++row) {
      auto const& source = sources[source_visible[row]];
      if (!source.selected) continue;
      next = std::ranges::min(next, row);
      discard.insert(source_key(source.input));
    }
    if (discard.empty()) return;
    removed.insert(discard.begin(), discard.end());
    std::erase_if(roots, [&](auto const& path) { return discard.contains({path, {}}); });
    std::erase_if(sources, [&](auto const& source) { return discard.contains(source_key(source.input)); });
    anchor_source.reset();
    filter_sources(source_filter);
    if (!source_visible.empty()) {
      anchor_source                    = source_visible[std::ranges::min(next, source_visible.size() - 1)];
      sources[*anchor_source].selected = true;
    }
  }

  auto clear() -> void {
    sources.clear();
    roots.clear();
    source_visible.clear();
    source_filter.clear();
    source_sort = {};
    last_error.reset();
    removed.clear();
    anchor_source.reset();
  }

  auto suggested_path(std::string_view directory = {}) const -> std::string {
    if (roots.empty()) return {};
    auto first = fs::path{engine::io::native_path(roots.front())}.lexically_normal();
    if (first.filename().empty()) first = first.parent_path();
    auto            parent = directory.empty() ? first.parent_path() : fs::path{engine::io::native_path(directory)};
    std::error_code ec;
    auto            stem = fs::is_directory(first, ec) ? first.filename() : first.stem();
    if (stem.empty()) stem = "archive";
    auto suggested = parent / stem;
    suggested     += ".dat";
    if (fs::equivalent(first, suggested, ec)) {
      suggested  = parent / stem;
      suggested += "-packed.dat";
    }
    return path_text(suggested);
  }

  auto selected_inputs() const -> std::vector<arc::PackInput> {
    std::vector<arc::PackInput> result;
    for (auto const& row: sources)
      if (row.checked) result.push_back(row.input);
    return result;
  }

  auto filter(std::string_view query) -> void {
    visible.clear();
    auto const text = engine::text::from_utf8(query);
    if (!text) return;
    auto const needle = arc::folded(std::string{query});
    for (std::size_t i = 0; i < search_names.size(); ++i)
      if (search_names[i].contains(needle)) visible.push_back(i);
    sort(true, archive_sort);
  }

  auto close_archive() -> void {
    archive_path.clear();
    pending_archive_path.clear();
    folder  = {};
    archive = {};
    names.clear();
    search_names.clear();
    checked.clear();
    visible.clear();
    archive_sort = {};
    anchor_entry.reset();
    last_error.reset();
  }

  auto install(FolderIndex index) -> bool {
    if (index.packages.empty()) {
      if (index.skipped) {
        close_archive();
        browsing             = true;
        folder               = std::move(index);
        archive_path         = folder.root;
        pending_archive_path = folder.root;
        last_error           = engine::error::invalid_stream;
        return false;
      }
      browsing = false;
      return add(std::array{index.root});
    }
    close_archive();
    browsing     = true;
    folder       = std::move(index);
    archive_path = folder.root;
    for (auto const& package: folder.packages) {
      names.push_back(package.relative);
      search_names.push_back(arc::folded(package.relative));
      archive.total_raw_bytes    += package.raw;
      archive.total_stored_bytes += package.stored;
    }
    checked.assign(names.size(), false);
    filter({});
    return true;
  }

  auto install(std::string path, arc::ArchiveSummary summary) -> bool {
    close_archive();
    browsing     = true;
    archive_path = std::move(path);
    archive      = std::move(summary);
    for (auto const& entry: archive.entries) {
      auto full = entry.directory + entry.name;
      names.push_back(full);
      search_names.push_back(arc::folded(full));
    }
    checked.assign(names.size(), false);
    filter({});
    return true;
  }

  auto open(std::string path, std::string_view key = {}) -> bool {
    browsing    = true;
    auto result = arc::inspect(path, arc::Format::auto_detect, key, options.read_offset);
    if (result) return install(std::move(path), std::move(*result));
    return failed_open(std::move(path), result.error());
  }

  auto failed_open(std::string path, engine::error why) -> bool {
    browsing             = true;
    pending_archive_path = std::move(path);
    last_error           = why;
    return false;
  }

  auto retry(std::string_view key) -> bool {
    if (retry_target().empty()) return false;
    if (retry_folder()) {
      auto index = scan_folder(folder.root, key, {});
      if (!index) return failed_open(folder.root, index.error());
      if (index->packages.empty()) return failed_open(folder.root, engine::error::invalid_stream);
      return install(std::move(*index));
    }
    return open(retry_target(), key);
  }

  auto drop(std::span<std::string const> paths, std::string_view key = {}, bool launch = false) -> bool {
    if (paths.empty()) return false;
    if (paths.size() == 1 && (launch || browsing || sources.empty())) {
      auto const&     path = paths.front();
      std::error_code ec;
      auto            native = engine::io::native_path(path);
      if (browsing && fs::is_directory(engine::io::extended_path(native), ec)) {
        auto index = scan_folder(path, key, {});
        if (index) return install(std::move(*index));
        last_error = index.error();
        return false;
      }
      if (fs::is_regular_file(engine::io::extended_path(native), ec)) {
        if (arc::folded(path_text(fs::path{native}.extension())) == ".DAT") return open(path, key);
        if (auto result = arc::inspect(path, arc::Format::auto_detect, key, options.read_offset))
          return install(path, std::move(*result));
      }
    }
    browsing = false;
    return add(paths);
  }

  auto toggle(std::size_t row, bool shift) -> void {
    if (!can_process() || row >= visible.size()) return;
    auto index  = visible[row];
    bool value  = !checked[index];
    auto anchor = std::ranges::find(visible, anchor_entry.value_or(names.size()));
    if (shift && anchor != visible.end()) {
      auto start = static_cast<std::size_t>(anchor - visible.begin());
      for (auto i = std::ranges::min(row, start); i <= std::ranges::max(row, start); ++i) checked[visible[i]] = value;
    } else {
      anchor_entry   = index;
      checked[index] = value;
    }
  }

  auto directory(std::size_t index, bool value) -> void {
    if (!can_process() || index >= names.size()) return;
    auto parent = [](std::string_view path) { return path.substr(0, path.find_last_of("/\\") + 1); };
    for (std::size_t i = 0; i < names.size(); ++i)
      if (parent(names[i]) == parent(names[index])) checked[i] = value;
  }

  auto select(bool value) -> void {
    if (!can_process()) return;
    for (auto i: visible) checked[i] = value;
  }

  auto selected_indices() const -> std::vector<std::size_t> {
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < checked.size(); ++i)
      if (checked[i]) indices.push_back(i);
    return indices;
  }
};
}  // namespace archiver_app
