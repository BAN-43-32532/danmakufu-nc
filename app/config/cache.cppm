export module dnc.config.cache;
import std;

import dnc.engine.platform.config_text;
import dnc.engine.core.diag;
namespace ui = engine::config_text;
using ui::CacheResult;

export class CacheJob {
  struct State;
  std::unique_ptr<State> state_;

 public:
  CacheJob();
  CacheJob(CacheJob const&)            = delete;
  CacheJob& operator=(CacheJob const&) = delete;
  CacheJob(CacheJob&&)                 = delete;
  CacheJob& operator=(CacheJob&&)      = delete;
  ~CacheJob();

  [[nodiscard]] bool busy() const noexcept { return state_ != nullptr; }
  [[nodiscard]] auto progress() const -> std::optional<engine::diag::PrecompileProgress>;
  void cancel() noexcept;

  [[nodiscard]] bool start(
    bool compile,
    int page,
    ui::Report report = ui::Report::window,
    std::function<void()> wake = {}
  );
  [[nodiscard]] bool poll(CacheResult&);
};
