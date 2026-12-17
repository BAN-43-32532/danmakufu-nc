#pragma once
#include <string>

struct CacheResult {
  bool success{};
  std::wstring status;
};

CacheResult cache_action(bool compile);
class CacheJob {
  struct State;
  State* state_{};
public:
  CacheJob() = default;
  CacheJob(CacheJob const&) = delete;
  CacheJob& operator=(CacheJob const&) = delete;
  ~CacheJob();
  bool busy() const { return state_ != nullptr; }
  void start(bool compile);
  bool poll(CacheResult&);
};
