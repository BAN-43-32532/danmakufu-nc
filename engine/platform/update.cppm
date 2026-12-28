export module dnc.engine.platform.update;
import std;
import dnc.vendor.sdl;
import dnc.engine.core.callback;

export namespace engine::update {
using Version = std::array<std::string_view, 3>;

[[nodiscard]] constexpr auto version(std::string_view text) noexcept -> std::optional<Version> {
  if (text.size() > 32) return {};
  Version     parts{};
  std::size_t pos{};
  for (auto& part: parts) {
    if (&part != &parts.front()) {
      if (pos == text.size() || text[pos] != '.') return {};
      ++pos;
    }
    auto first = pos;
    while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') ++pos;
    if (pos == first || (pos - first > 1 && text[first] == '0')) return {};
    part = text.substr(first, pos - first);
  }
  if (pos != text.size()) return {};
  return parts;
}

struct VersionComparison {
  std::string_view candidate, current;
};

[[nodiscard]] constexpr auto newer(VersionComparison versions) noexcept -> bool {
  auto const a = version(versions.candidate), b = version(versions.current);
  if (!a || !b) return false;
  for (unsigned i = 0; i < 3; ++i) {
    auto x = (*a)[i], y = (*b)[i];
    if (x.size() != y.size()) return x.size() > y.size();
    if (x != y) return x > y;
  }
  return false;
}

struct Asset {
  std::string   url, sha256, mirror;
  std::uint64_t size{};
};

struct Manifest {
  std::string                tag;
  Asset                      game, config;
  std::array<std::string, 3> notes;

  [[nodiscard]] auto has_target() const noexcept -> bool { return !game.url.empty() && !config.url.empty(); }
};

struct Progress {
  std::atomic<std::uint64_t> bytes{};
  std::stop_source           cancel;
};

struct TransferMetrics {
  std::uint64_t bytes{}, total{};
  std::optional<double> bytes_per_sec{};
};

[[nodiscard]] auto format_transfer_progress(TransferMetrics metrics) -> std::string;

class SpeedTracker {
  using Clock = std::chrono::steady_clock;
  struct Sample {
    Clock::time_point at;
    std::uint64_t bytes;
  };
  std::deque<Sample> samples_;

 public:
  [[nodiscard]] auto sample(std::uint64_t bytes, Clock::time_point now = Clock::now()) -> std::optional<double> {
    if (!samples_.empty() && (bytes < samples_.back().bytes || now < samples_.back().at)) samples_.clear();
    while (!samples_.empty() && now - samples_.front().at > std::chrono::seconds{1}) samples_.pop_front();
    if (samples_.empty() || now - samples_.back().at >= std::chrono::milliseconds{50})
      samples_.push_back({.at = now, .bytes = bytes});
    auto const elapsed = now - samples_.front().at;
    if (elapsed < std::chrono::milliseconds{500}) return {};
    return static_cast<double>(bytes - samples_.front().bytes) / std::chrono::duration<double>{elapsed}.count();
  }
};

auto show_download_dialog(SDL_Window* owner, Manifest const& release, int language,
                          std::function_ref<bool(Progress&)> runner) -> bool;
auto               show_error_dialog(SDL_Window* owner, int language, bool save_failed = false) -> void;
[[nodiscard]] auto message_font(unsigned dpi) -> std::shared_ptr<void>;

using Path    = std::filesystem::path;
using Options = std::map<std::string, std::string>;
using Save    = Callback<bool()>;

auto current_version() noexcept -> std::string_view;
auto enabled(std::span<std::string_view const> arguments, bool automatic) noexcept -> bool;
auto parse(std::string_view json, std::string_view endpoint) -> std::optional<Manifest>;
auto verify(std::string_view bytes, std::string_view signature, std::string_view public_key) -> bool;
auto probe(std::string_view endpoints, std::string_view public_key, std::stop_token stop = {})
  -> std::optional<Manifest>;
auto cleanup(Path const& root) -> void;
auto repair(Path const& root, Manifest const& release, std::stop_token const& stop = {}) -> bool;
auto download(Path const& folder, Manifest const& release, Progress& progress) -> bool;
struct RestartHooks {
  void* context{};
  void (*before_restart)(void*){};
  void (*after_restart_failure)(void*){};
};

auto install(Path const& root, Path const& folder, bool keep, std::function_ref<bool()> launch, RestartHooks hooks = {})
  -> bool;

struct Choice {
  enum Action : std::uint8_t { later, skip, fetch } action{};

  bool automatic{true}, keep{true};
};

enum class ManualState : std::uint8_t { idle, checking, up_to_date, available, failed };

struct ManualResult {
  ManualState             state{ManualState::idle};
  std::optional<Manifest> manifest{};
};

using Wake = void (*)();

class ManualCheck {
  struct State;
  std::unique_ptr<State> state_;

 public:
  ManualCheck();
  ~ManualCheck();
  [[nodiscard]] auto begin(Wake wake = nullptr) -> bool;
  [[nodiscard]] auto state() const noexcept -> ManualState;
  [[nodiscard]] auto poll() -> ManualResult;
  [[nodiscard]] auto execute(SDL_Window* owner, Options& options, Save save, RestartHooks hooks = {}) -> bool;
};

auto prompt(SDL_Window* owner, Manifest const& release, int language, bool keep = true) -> Choice;
auto               prompt_manual(SDL_Window* owner, Manifest const& release, int language) -> void;
[[nodiscard]] auto manual_download_text(int language) noexcept -> std::string_view;
auto apply_choice(Options& options, std::string_view remote, Choice choice, std::function_ref<bool()> save) -> bool;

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
