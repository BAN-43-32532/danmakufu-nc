export module dnc.engine.platform.update;
import std;
import dnc.vendor.sdl;
import dnc.engine.core.callback;

namespace chrono = std::chrono;
namespace fs = std::filesystem;

export namespace engine::limit {
// Updater wire budgets. Three decimal components fit the release tag field.
inline constexpr std::size_t   max_version_bytes         = 32;
// Bound per-field storage and total UTF-8 manifest bytes before conversion.
inline constexpr std::size_t   max_update_field_bytes    = 2048;
inline constexpr std::size_t   max_update_manifest_bytes = 65536;
// Unknown fields are skipped recursively. The public format itself is flat.
inline constexpr unsigned      max_update_depth          = 16;
// Cap each staged executable at 512 MiB before allocating disk space.
inline constexpr std::uint64_t max_update_asset_bytes    = 512ull << 20u;
}  // namespace engine::limit

export namespace engine::update {
enum class UpdateError : std::uint8_t {
  invalid_version,
  invalid_url,
  invalid_manifest,
  invalid_asset,
  invalid_key,
  transport,
  signature,
  cancelled
};
using Version = std::array<std::string_view, 3>;

[[nodiscard]] constexpr auto version(std::string_view text) noexcept -> std::expected<Version, UpdateError> {
  if (text.size() > limit::max_version_bytes) return std::unexpected{UpdateError::invalid_version};
  Version     parts{};
  std::size_t pos{};
  for (auto& part: parts) {
    if (&part != &parts.front()) {
      if (pos == text.size() || text[pos] != '.') return std::unexpected{UpdateError::invalid_version};
      ++pos;
    }
    auto first = pos;
    while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') ++pos;
    if (pos == first || (pos - first > 1 && text[first] == '0')) return std::unexpected{UpdateError::invalid_version};
    part = text.substr(first, pos - first);
  }
  if (pos != text.size()) return std::unexpected{UpdateError::invalid_version};
  return parts;
}

struct VersionComparison {
  std::string_view candidate, current;
  std::uint32_t    candidate_revision{}, current_revision{};
};

[[nodiscard]] constexpr auto newer(VersionComparison versions) noexcept -> bool {
  auto const a = version(versions.candidate), b = version(versions.current);
  if (!a || !b) return false;
  for (unsigned i = 0; i < 3; ++i) {
    auto x = (*a)[i], y = (*b)[i];
    if (x.size() != y.size()) return x.size() > y.size();
    if (x != y) return x > y;
  }
  return versions.candidate_revision > versions.current_revision;
}

struct ReleaseKey {
  Version       version{};
  std::uint32_t revision{};
};

[[nodiscard]] constexpr auto parse_release_key(std::string_view text) noexcept
  -> std::expected<ReleaseKey, UpdateError> {
  auto const plus = text.find('+');
  auto const tag  = plus == text.npos ? text : text.substr(0, plus);
  auto const ver  = version(tag);
  if (!ver) return std::unexpected{ver.error()};
  if (plus == text.npos) return ReleaseKey{.version = *ver, .revision = 0};
  auto const tail = text.substr(plus + 1);
  if (tail.empty() || tail.size() > 9 || tail.front() == '0') return std::unexpected{UpdateError::invalid_version};
  std::uint32_t rev{};
  for (char c: tail) {
    if (c < '0' || c > '9') return std::unexpected{UpdateError::invalid_version};
    rev = rev * 10u + static_cast<std::uint32_t>(c - '0');
  }
  return ReleaseKey{.version = *ver, .revision = rev};
}

[[nodiscard]] auto format_release_key(std::string_view tag, std::uint32_t revision) -> std::string;

struct Asset {
  std::string   url, sha256, mirror;
  std::uint64_t size{};
};

struct Manifest {
  std::string                tag;
  std::uint32_t              revision{};
  std::string                archive_url, archive_mirror;
  Asset                      game, config, archiver;
  std::array<std::string, 3> notes;

  [[nodiscard]] auto has_archiver() const noexcept -> bool { return !archiver.url.empty(); }

  [[nodiscard]] auto has_target() const noexcept -> bool { return !game.url.empty() && !config.url.empty(); }
};

struct SignedComment {
  std::string manifest, signature;
};

using ManifestResult = std::expected<Manifest, UpdateError>;

struct Progress {
  std::atomic<std::uint64_t> bytes{};
  std::stop_source           cancel;
};

struct TransferMetrics {
  std::uint64_t         bytes{}, total{};
  std::optional<double> bytes_per_sec{};
};

[[nodiscard]] auto format_transfer_progress(TransferMetrics metrics) -> std::string;

class SpeedTracker {
  using Clock = chrono::steady_clock;

  struct Sample {
    Clock::time_point at;
    std::uint64_t     bytes;
  };

  std::deque<Sample> samples_;

 public:
  [[nodiscard]] auto sample(std::uint64_t bytes, Clock::time_point now = Clock::now()) -> std::optional<double> {
    if (!samples_.empty() && (bytes < samples_.back().bytes || now < samples_.back().at)) samples_.clear();
    while (!samples_.empty() && now - samples_.front().at > chrono::seconds{1}) samples_.pop_front();
    if (samples_.empty() || now - samples_.back().at >= chrono::milliseconds{50})
      samples_.push_back({.at = now, .bytes = bytes});
    auto const elapsed = now - samples_.front().at;
    if (elapsed < chrono::milliseconds{500}) return {};
    return static_cast<double>(bytes - samples_.front().bytes) / chrono::duration<double>{elapsed}.count();
  }
};

auto show_download_dialog(
  SDL_Window*                          owner,
  Manifest const&                      release,
  int                                  language,
  engine::FunctionRef<bool(Progress&)> runner
) -> bool;
auto show_error_dialog(SDL_Window* owner, int language, bool save_failed = false) -> void;

struct DeleteFont {
  auto operator()(void* font) const noexcept -> void;
};

using MessageFont = std::unique_ptr<void, DeleteFont>;
[[nodiscard]] auto message_font(unsigned dpi) -> MessageFont;

using Path    = fs::path;
using Options = std::map<std::string, std::string>;
using Save    = Callback<bool()>;

auto               current_version() noexcept -> std::string_view;
auto               current_revision() noexcept -> std::uint32_t;
[[nodiscard]] auto is_hotfix(Manifest const& release) noexcept -> bool;
[[nodiscard]] auto prompt_instruction(Manifest const& release, int language) -> std::string;
auto               enabled(std::span<std::string_view const> arguments, bool automatic) noexcept -> bool;

struct ManifestInput {
  std::string_view json;
  std::string_view endpoint;
};

[[nodiscard]] auto extract_zip_comment(std::span<std::byte const> tail) -> std::optional<SignedComment>;
[[nodiscard]] auto
extract_archive(Path const& zip_path, Path const& folder, Manifest const& release, bool include_archiver) -> bool;
[[nodiscard]] auto parse(ManifestInput input) -> ManifestResult;
auto               verify(std::string_view bytes, std::string_view signature, std::string_view public_key) -> bool;
[[nodiscard]] auto probe(std::string_view endpoints, std::string_view public_key, std::stop_token stop = {})
  -> ManifestResult;
[[nodiscard]] auto find_installed_archiver(Path const& root) -> std::optional<Path>;
auto               cleanup(Path const& root) -> void;
auto               repair(Path const& root, Manifest const& release, std::stop_token const& stop = {}) -> bool;
auto               download(Path const& folder, Manifest const& release, Progress& progress) -> bool;

// Both callbacks run synchronously within install(), before returning to the UI.
struct RestartHooks {
  static auto noop() noexcept -> void {}

  engine::FunctionRef<void()> before_restart{noop};
  engine::FunctionRef<void()> after_restart_failure{noop};
};

auto
install(Path const& root, Path const& folder, bool keep, engine::FunctionRef<bool()> launch, RestartHooks hooks = {})
  -> bool;

struct Choice {
  enum Action : std::uint8_t { later, skip, fetch } action{};

  bool automatic{true}, keep{true};
};

enum class ManualState : std::uint8_t { idle, checking, up_to_date, available, failed };

using Wake = void (*)();

class ManualCheck {
  struct State;
  std::unique_ptr<State> state_;

 public:
  ManualCheck();
  ~ManualCheck();
  [[nodiscard]] auto begin(Wake wake = nullptr) -> bool;
  [[nodiscard]] auto state() const noexcept -> ManualState;
  [[nodiscard]] auto execute(SDL_Window* owner, Options& options, Save save, RestartHooks hooks = {}) -> bool;
};

auto               prompt(SDL_Window* owner, Manifest const& release, int language, bool keep = true) -> Choice;
auto               prompt_manual(SDL_Window* owner, Manifest const& release, int language) -> void;
[[nodiscard]] auto manual_download_text(int language) noexcept -> std::string_view;
auto apply_choice(Options& options, std::string_view remote, Choice choice, engine::FunctionRef<bool()> save) -> bool;

class Check {
  struct State;
  auto                   start(Options& options, Save save, Wake wake = nullptr) -> void;
  std::unique_ptr<State> state_;

 public:
  Check();
  ~Check();

  template<std::invocable F>
  auto begin(std::span<std::string_view const> arguments, Options& options, F save, Wake wake = nullptr) -> void {
    if (enabled(arguments, options.at("auto_update") == "1")) start(options, Save{std::move(save)}, wake);
  }

  auto               poll(SDL_Window* owner, bool initial, RestartHooks hooks = {}) -> bool;
  [[nodiscard]] auto active() const noexcept -> bool;

  [[nodiscard]] auto pending() const noexcept -> bool { return active(); }
};
}  // namespace engine::update
