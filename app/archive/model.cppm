export module dnc.archive.model;
import std;
export import dnc.engine.core.archive;
import dnc.engine.asset.unicode;

export namespace archive_app {
namespace arc = engine::archive;

struct Source {
  arc::PackInput input;
  bool           checked{true};
};

struct Model {
  static constexpr std::array formats{
    arc::Format::classic_utf16, arc::Format::classic_cp932, arc::Format::classic_cp936,
    arc::Format::utf8, arc::Format::ph3sx
  };
  std::vector<std::string>  roots;
  std::vector<Source>        sources;
  std::set<std::string>     removed;
  std::optional<std::size_t> highlighted;
  arc::PackOptions           options;
  bool                       browsing{};
  std::string               archive_path;
  arc::ArchiveSummary        archive;
  std::vector<std::string>   names;
  std::vector<std::string>  search_names;
  std::vector<bool>          checked;
  std::vector<std::size_t>   visible;

  auto rescan() -> bool {
    std::vector<arc::PackInput> inputs;
    std::vector<std::string>   existing;
    for (auto const& path: roots) {
      std::error_code ec;
      if (std::filesystem::exists(engine::io::extended_path(engine::io::native_path(path)), ec)) existing.push_back(path);
      if (ec) return false;
    }
    if (!arc::collect_inputs(existing, inputs)) return false;
    std::set<std::string> excluded;
    for (auto const& row: sources)
      if (!row.checked) excluded.insert(row.input.source_path);
    highlighted.reset();
    sources.clear();
    for (auto& item: inputs) {
      if (removed.contains(item.source_path)) continue;
      bool include = !excluded.contains(item.source_path);
      sources.push_back({std::move(item), include});
    }
    return true;
  }

  auto add(std::span<std::string const> paths) -> bool {
    auto previous    = roots.size();
    auto old_removed = removed;
    for (auto const& path: paths) {
      if (!std::ranges::contains(roots, path)) roots.push_back(path);
      removed.erase(path);
    }
    if (rescan()) return true;
    roots.resize(previous);
    removed = std::move(old_removed);
    return false;
  }

  auto remove() -> void {
    if (!highlighted || *highlighted >= sources.size()) return;
    auto const& source = sources[*highlighted].input.source_path;
    removed.insert(source);
    std::erase(roots, source);
    sources.erase(sources.begin() + static_cast<std::ptrdiff_t>(*highlighted));
    highlighted.reset();
  }

  auto clear() -> void {
    sources.clear();
    roots.clear();
    removed.clear();
    highlighted.reset();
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
  }

  auto open(std::string const& path, std::string_view key = {}) -> bool {
    auto result = arc::inspect(path, arc::Format::auto_detect, key);
    if (!result) return false;
    archive_path = path;
    archive      = std::move(*result);
    names.clear();
    search_names.clear();
    for (auto const& entry: archive.entries) {
      auto full = entry.directory + entry.name;
      names.push_back(full);
      search_names.push_back(arc::folded(full));
    }
    checked.assign(names.size(), false);
    filter({});
    return true;
  }

  auto drop(std::span<std::string const> paths, std::string_view key = {}) -> bool {
    if (!browsing) return add(paths);
    return !paths.empty() && open(paths.front(), key);
  }

  auto select(bool value) -> void {
    for (auto i: visible) checked[i] = value;
  }

  auto selected_indices() const -> std::vector<std::size_t> {
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < checked.size(); ++i)
      if (checked[i]) indices.push_back(i);
    return indices;
  }
};
}  // namespace archive_app
