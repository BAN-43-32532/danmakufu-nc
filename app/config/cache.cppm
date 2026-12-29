export module dnc.config.cache;
import std;

import dnc.engine.platform.config_text;
import dnc.engine.core.diag;
import dnc.engine.core.config;
namespace ui = engine::config_text;
using ui::CacheResult;

export class CacheJob {
  struct State;
  std::unique_ptr<State> state_;

 public:
  using Wake = void (*)();
  CacheJob();
  CacheJob(CacheJob const&)                    = delete;
  auto operator=(CacheJob const&) -> CacheJob& = delete;
  CacheJob(CacheJob&&)                         = delete;
  auto operator=(CacheJob&&) -> CacheJob&      = delete;
  ~CacheJob();

  [[nodiscard]] auto busy() const noexcept -> bool { return state_ != nullptr; }

  [[nodiscard]] auto progress() const -> std::optional<engine::diag::PrecompileProgress>;
  auto               cancel() noexcept -> void;

  [[nodiscard]] auto start(
    bool                           compile,
    engine::config::Options const& options,
    ui::Report                     report = ui::Report::window,
    Wake                           wake   = nullptr
  ) -> bool;
  [[nodiscard]] auto poll(CacheResult&) -> bool;
};
