#pragma once

#include "../../../engine/platform/config_text.hpp"
namespace ui = engine::config_text;
using ui::CacheResult;

CacheResult cache_action(bool compile, int page);
class CacheJob {
  struct State;
  std::unique_ptr<State> state_;
public:
  CacheJob();
  CacheJob(CacheJob const&) = delete;
  CacheJob& operator=(CacheJob const&) = delete;
  ~CacheJob();
  bool busy() const { return state_ != nullptr; }
  bool start(bool compile, int page);
  bool poll(CacheResult&);
};
