#pragma once

import dnc.engine.platform.config_text;
namespace ui = engine::config_text;
using ui::CacheResult;

[[nodiscard]] bool emit_bytes(DWORD stream, std::string_view s);
[[nodiscard]] bool emit_line(DWORD stream, std::string_view s);

class CacheJob {
  struct State;
  std::unique_ptr<State> state_;

 public:
  CacheJob();
  CacheJob(CacheJob const&)            = delete;
  CacheJob& operator=(CacheJob const&) = delete;
  CacheJob(CacheJob&&)                 = delete;
  CacheJob& operator=(CacheJob&&)      = delete;
  ~CacheJob();

  [[nodiscard]] bool busy() const { return state_ != nullptr; }

  [[nodiscard]] bool start(bool compile, int page);
  [[nodiscard]] bool poll(CacheResult&);
};
