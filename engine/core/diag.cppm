export module dnc.engine.core.diag;
import std;
import dnc.engine.core.type;

export namespace engine::diag {
inline auto invariant([[maybe_unused]] bool condition) noexcept -> void {
#ifndef NDEBUG
  if (!condition) [[unlikely]]
    std::terminate();
#endif
}

enum class Severity : std::uint8_t { info, warning, error };

enum class Entry : std::uint8_t { fragment, draft, declared };

// Ignore commented-out declarations and markers in string literals. A later
// declaration takes precedence over an earlier bare entry point.
[[nodiscard]] inline auto classify_script(std::wstring_view text) noexcept -> Entry {
  auto kind = Entry::fragment;
  while (!text.empty()) {
    if (text.starts_with(L"//")) {
      auto const end = text.find_first_of(L"\r\n");
      if (end == text.npos) break;
      text.remove_prefix(end);
    } else if (text.starts_with(L"/*")) {
      auto const end = text.find(L"*/", 2);
      if (end == text.npos) break;
      text.remove_prefix(end + 2);
    } else if (text.front() == L'"' || text.front() == L'\'') {
      auto const quote = text.front();
      text.remove_prefix(1);
      while (!text.empty()) {
        auto const ch = text.front();
        text.remove_prefix(1);
        if (ch == quote) break;
        if (ch == L'\\' && !text.empty()) text.remove_prefix(1);
      }
    } else {
      if (text.starts_with(L"#TouhouDanmakufu") || text.starts_with(L"#東方弾幕風")) return Entry::declared;
      if (text.starts_with(L"@MainLoop") || text.starts_with(L"@Initialize") || text.starts_with(L"@Loading"))
        kind = Entry::draft;
      text.remove_prefix(1);
    }
  }
  return kind;
}

struct Diagnostic {
  Severity    severity{Severity::error};
  std::string path;
  unsigned    line{};
  std::string code;
  std::string message;
};

struct PrecompileSummary {
  unsigned                scripts{}, shaders{}, fragments{}, warnings{}, errors{}, traces{}, compiled{}, loaded{};
  std::vector<Diagnostic> diagnostics;
};

struct PrecompileProgress {
  unsigned    done{}, total{}, scripts{}, shaders{}, fragments{}, errors{};
  std::string current_file{};
};

[[nodiscard]] inline auto format_progress_line(PrecompileProgress const& progress) -> std::string {
  auto file = progress.current_file;
  for (auto& ch: file)
    if (ch == '\r' || ch == '\n' || ch == '\0') ch = ' ';
  return std::format(
    "precompile progress done={} total={} scripts={} shaders={} fragments={} failures={} file={}",
    progress.done,
    progress.total,
    progress.scripts,
    progress.shaders,
    progress.fragments,
    progress.errors,
    file
  );
}

[[nodiscard]] inline auto parse_progress_line(std::string_view text) -> std::optional<PrecompileProgress> {
  if (text.ends_with('\r')) text.remove_suffix(1);
  constexpr std::string_view prefix = "precompile progress done=";
  if (!text.starts_with(prefix)) return {};
  text.remove_prefix(prefix.size());
  PrecompileProgress progress;
  auto               field = [&](std::string_view key, unsigned& value) {
    if (!text.starts_with(key)) return false;
    text.remove_prefix(key.size());
    auto const [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{}) return false;
    text.remove_prefix(static_cast<std::size_t>(end - text.data()));
    return true;
  };
  if (
    !field("", progress.done)
    || !field(" total=", progress.total)
    || !field(" scripts=", progress.scripts)
    || !field(" shaders=", progress.shaders)
    || !field(" fragments=", progress.fragments)
    || !field(" failures=", progress.errors)
    || !text.starts_with(" file=")
  )
    return {};
  text.remove_prefix(6);
  if (text.find_first_of("\r\n") != text.npos || text.contains('\0')) return {};
  progress.current_file = text;
  return progress;
}

[[nodiscard]] inline auto format_summary_line(PrecompileSummary const& s) -> std::string {
  return std::format(
    "precompile scripts={} shaders={} fragments={} warnings={} traces={} compiled={} loaded={} failures={}",
    s.scripts,
    s.shaders,
    s.fragments,
    s.warnings,
    s.traces,
    s.compiled,
    s.loaded,
    s.errors
  );
}

[[nodiscard]] inline auto parse_summary_line(std::string_view text) -> std::expected<PrecompileSummary, error> {
  if (text.ends_with('\r')) text.remove_suffix(1);
  auto field = [&](std::string_view key, unsigned& value) {
    if (!text.starts_with(key)) return false;
    text.remove_prefix(key.size());
    auto const [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{}) return false;
    text.remove_prefix(static_cast<std::size_t>(end - text.data()));
    return true;
  };
  PrecompileSummary s;
  if (
    !field("precompile scripts=", s.scripts)
    || !field(" shaders=", s.shaders)
    || !field(" fragments=", s.fragments)
    || !field(" warnings=", s.warnings)
    || !field(" traces=", s.traces)
    || !field(" compiled=", s.compiled)
    || !field(" loaded=", s.loaded)
    || !field(" failures=", s.errors)
    || !text.empty()
  )
    return std::unexpected(error::invalid_argument);
  return s;
}

[[nodiscard]] inline auto format_diagnostic_line(Diagnostic const& d) -> std::string {
  std::string_view const severity = d.severity == Severity::warning ? "warning"
                                  : d.severity == Severity::info    ? "info"
                                                                    : "error";
  auto                   line     = std::string("precompile ");
  line.append(severity).append(": ").append(d.path);
  if (d.line) line.append(":").append(std::to_string(d.line));
  line.append(" | ").append(d.code).append(" | ").append(d.message);
  for (auto& c: line)
    if (c == '\r' || c == '\n' || c == '\0') c = ' ';
  return line;
}

[[nodiscard]] inline auto parse_diagnostic_line(std::string_view text) -> std::optional<Diagnostic> {
  if (text.ends_with('\r')) text.remove_suffix(1);
  if (text.find_first_of("\r\n") != text.npos || text.contains('\0')) return std::nullopt;
  Diagnostic d;
  auto       take = [&](std::string_view separator) {
    auto const pos = text.find(separator);
    if (pos == text.npos) return std::string_view{};
    auto const field = text.substr(0, pos);
    text.remove_prefix(pos + separator.size());
    return field;
  };
  auto const prefix = take(": ");
  if (prefix == "precompile warning") d.severity = Severity::warning;
  else if (prefix == "precompile info") d.severity = Severity::info;
  else if (prefix != "precompile error") return std::nullopt;
  d.path = take(" | ");
  d.code = take(" | ");
  if (d.path.empty() || d.code.empty() || text.empty()) return std::nullopt;
  // A drive letter is followed by a slash, never by a decimal line number.
  auto const colon = d.path.rfind(':');
  if (
    colon != d.path.npos && colon + 1 < d.path.size() && std::isdigit(static_cast<unsigned char>(d.path[colon + 1]))
  ) {
    auto const end       = d.path.data() + d.path.size();
    auto const [ptr, ec] = std::from_chars(d.path.data() + colon + 1, end, d.line);
    if (!colon || ec != std::errc{} || ptr != end || !d.line) return std::nullopt;
    d.path.resize(colon);
  }
  d.message = text;
  return d;
}
}  // namespace engine::diag
