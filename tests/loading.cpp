#include <atomic>
#include <coroutine>
#include <cstdlib>
#include <expected>
#include <gstd/File.hpp>
#include <memory>
#include <thread>

#include <gstd/EngineServices.hpp>

namespace {
using Files = gstd::FileManager;

struct Listener final: Files::LoadThreadListener {
  int calls{};

  void CallFromLoadThread(gstd::ref_count_ptr<Files::LoadThreadEvent> event) override {
    if (event->GetPath() != L"same") std::abort();
    ++calls;
    Files::GetBase()->WaitForThreadLoadComplete();
  }
};
}  // namespace

void check_file_loading() {
  engine::EngineContext context;
  auto&                 pool = context.jobs;
  gstd::EngineServices  services{context.log, pool, context.audio, context.files};
  if (!pool.start({1})) std::abort();
  Listener listener;
  auto post = [&](Files& files) { files.AddLoadThreadEvent(new Files::LoadThreadEvent(&listener, L"same", nullptr)); };
  {
    Files files;
    files.BindJobs(services);
    if (!files.Initialize()) std::abort();
    files.AddLoadThreadListener(&listener);
    std::atomic<bool> entered{}, release{};
    if (!pool.post_loading([&] {
      entered = true;
      entered.notify_one();
      release.wait(false);
    }))
      std::abort();
    entered.wait(false);
    if (files.IsThreadLoadComplete()) std::abort();
    post(files);
    files.RemoveLoadThreadListener(&listener);
    files.AddLoadThreadListener(&listener);
    files.AddLoadThreadListener(&listener);
    post(files);
    post(files);
    release = true;
    release.notify_one();
    files.WaitForThreadLoadComplete();
    if (listener.calls != 2 || !files.IsThreadLoadComplete()) std::abort();
    post(files);
    files.EndLoadThread();
    post(files);
    if (listener.calls != 3) std::abort();
    files.RemoveLoadThreadListener(&listener);
  }
  {
    Files files;
    if (!files.Initialize()) std::abort();
    files.AddLoadThreadListener(&listener);
    post(files);
  }
  if (listener.calls != 4 || Files::GetBase()) std::abort();
}
