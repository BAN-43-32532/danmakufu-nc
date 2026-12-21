#include "FpsController.hpp"
import std;
#include "EngineServices.hpp"

using namespace gstd;
FpsController::FpsController() = default;
FpsController::~FpsController() = default;
void FpsController::BindClock(EngineServices& services) { timing_.bind(services.clock); }
void FpsController::BeginFrame() {
  if (!timing_.begin(GetControlObjectFps())) std::fputs("Failed to configure frame pacing", stderr);
}
bool FpsController::PresentDue(double hz, bool rendered) { return timing_.present_due(hz, rendered); }
void FpsController::ResetPacing() { timing_.reset(); }
void FpsController::WaitForSample(std::function_ref<bool(std::uint64_t)> step) { timing_.wait(step); }
void FpsController::EndFrame(long long stamp, bool sync, bool presented) {
  timing_.end(stamp, sync, presented, IsSkip(), [this]{ AdvanceSkip(); });
}
float FpsController::GetCurrentWorkFps() { return timing_.stats.work_fps; }
float FpsController::GetCurrentRenderFps() { return timing_.stats.render_fps; }
void StaticFpsController::AdvanceSkip() { timing_.advance_fixed(); }
bool StaticFpsController::IsSkip() { return timing_.skip(); }
void AutoSkipFpsController::AdvanceSkip() { timing_.advance_auto(); }
void FpsController::AddFpsControlObject(ref_count_weak_ptr<FpsControlObject> obj) { observers_.add(obj); }
void FpsController::RemoveFpsControlObject(ref_count_weak_ptr<FpsControlObject> obj) {
  observers_.remove([&](auto const& item){ return item.GetPointer()==obj.GetPointer(); });
}
int FpsController::GetControlObjectFps() {
  return observers_.limit(timing_.fps, [](auto& obj)->std::optional<int>{
    if (!obj.IsExists()) return {};
    return obj->GetFps();
  });
}
