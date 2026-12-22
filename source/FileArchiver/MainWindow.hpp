#pragma once
#include <atomic>
#include <thread>
#include <windows.h>

#include "LibImpl.hpp"

namespace archive {
class MainWindow {
  enum class Job { idle, running, success, failed };
  HWND             window_{};
  HWND             list_{};
  Selection        files_;
  std::atomic<Job> job_{};
  std::jthread     worker_;

  void                 refresh();
  void                 pick();
  void                 drop(WPARAM);
  void                 remove_selected();
  void                 start();
  void                 complete();
  auto                 message(UINT code, WPARAM arg) -> INT_PTR;
  static auto CALLBACK route(HWND window, UINT code, WPARAM arg, LPARAM data) -> INT_PTR;

 public:
  [[nodiscard]] auto run(HINSTANCE app) -> int;
};
}  // namespace archive
