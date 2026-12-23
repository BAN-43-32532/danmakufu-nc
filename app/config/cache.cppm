export module dnc.config.cache;
import std;

import dnc.engine.platform.config_text;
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

  [[nodiscard]] bool start(bool compile, int page, ui::Report report = ui::Report::window);
  [[nodiscard]] bool poll(CacheResult&);
};
