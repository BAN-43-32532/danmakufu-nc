#include "FpsController.hpp"
import std;
#include "EngineServices.hpp"
#include "../Compatibility.hpp"
import dnc.engine.platform;

using namespace gstd;

struct FpsController::Timing {
	std::unique_ptr<engine::platform::FramePacer> local;
  engine::platform::FramePacer* clock{};
  auto pacer() -> engine::platform::FramePacer& {
    if(!clock) {
      local=std::make_unique<engine::platform::FramePacer>();
      clock=local.get();
      epoch=clock->now_ns();
    }
    return *clock;
  }
	std::int64_t deadline{};
	std::int64_t epoch{};
	unsigned work{}, render{};
	float workFps = 60, renderFps = 60;
	bool hasPresentDue{};
	bool lastPresented{true};
};

FpsController::FpsController()
	: fps_(60), bUseTimer_(true), bCriticalFrame_(true), bFastMode_(false), timing_(std::make_unique<Timing>()) {}
FpsController::~FpsController() = default;

void FpsController::BindClock(EngineServices& services) {
  timing_->clock=services.clock;
  timing_->epoch=timing_->pacer().now_ns();
}

void FpsController::BeginFrame()
{
	auto& pacer = timing_->pacer();
	timing_->hasPresentDue = false;
	timing_->lastPresented = true;
	engine::platform::Pacing config;
	config.tick_hz = max(1, fps_);
	config.pseudo_slow = max(1, GetControlObjectFps()) / config.tick_hz;
	config.fast_mode = bFastMode_;
	config.uncapped = !woo::timed(bUseTimer_, rateSkip_);
	if (!pacer.configure(config)) {
		engine::platform::Pacing fallback;
		fallback.fast_mode = bFastMode_;
		fallback.uncapped = !woo::timed(bUseTimer_, rateSkip_);
		(void)pacer.configure(fallback);
	}
	pacer.begin_frame();
}

bool FpsController::PresentDue(double displayHz, bool rendered)
{
	bool const due = timing_->pacer().present_due(displayHz, rendered);
	timing_->hasPresentDue = true;
	timing_->lastPresented = due;
	return due;
}

void FpsController::ResetPacing()
{
	timing_->deadline = 0;
	timing_->pacer().reset_deadline();
}

void FpsController::WaitForSample(std::function_ref<bool(std::uint64_t)> step)
{
	if (!woo::wait_for_sample(autoSkipCount_)) return;
	auto& pacer=timing_->pacer();
  constexpr std::int64_t reserve=2'000'000;
  pacer.run_slack_maintenance(timing_->deadline,reserve,[&]{
    return step(std::uint64_t(std::max<std::int64_t>(0,timing_->deadline-reserve-pacer.now_ns())));
  });
}

void FpsController::EndFrame(long long present_ns, bool sync, bool presented)
{
	auto& timer = *timing_;
	timer.deadline = timer.pacer().end_frame(present_ns, sync);
	++timer.work;
	bool const didPresent = presented && (timer.hasPresentDue ? timer.lastPresented : !IsSkip());
	if (didPresent) ++timer.render;
	AdvanceSkip();
	bCriticalFrame_ = false;

	auto now = timer.pacer().now_ns();
	if (now - timer.epoch >= 1'000'000'000) {
		double seconds = (now - timer.epoch) / 1e9;
		timer.workFps = static_cast<float>(timer.work / seconds);
		timer.renderFps = static_cast<float>(timer.render / seconds);
		timer.epoch = now;
		timer.work = timer.render = 0;
	}
}

float FpsController::GetCurrentWorkFps() { return timing_->workFps; }
float FpsController::GetCurrentRenderFps() { return timing_->renderFps; }

void StaticFpsController::AdvanceSkip()
{
	int rate = bFastMode_ ? 10 : (rateSkip_ < 0 ? 0 : rateSkip_);
	countSkip_ = (countSkip_ + 1) % (rate + 1);
}

bool StaticFpsController::IsSkip()
{
	int rate = bFastMode_ ? 10 : (rateSkip_ < 0 ? 0 : rateSkip_);
	return !bCriticalFrame_ && rate != 0 && countSkip_ % (rate + 1) != 0;
}

void AutoSkipFpsController::AdvanceSkip()
{
	if (bCriticalFrame_) autoSkipCount_ = 0;
	else if (autoSkipCount_ > 0) --autoSkipCount_;
	else autoSkipCount_ = static_cast<int>(min(20, timing_->pacer().last_work_ns() / timing_->pacer().period_ns()));
}

void FpsController::AddFpsControlObject(ref_count_weak_ptr<FpsControlObject> obj)
{
	listFpsControlObject_.push_back(obj);
}
void FpsController::RemoveFpsControlObject(ref_count_weak_ptr<FpsControlObject> obj)
{
	std::list<ref_count_weak_ptr<FpsControlObject>>::iterator itr = listFpsControlObject_.begin();
	for (; itr != listFpsControlObject_.end(); itr++) {
		ref_count_weak_ptr<FpsControlObject> tObj = (*itr);
		if (obj.GetPointer() == tObj.GetPointer()) {
			listFpsControlObject_.erase(itr);
			break;
		}
	}
}
int FpsController::GetControlObjectFps()
{
	int res = fps_;
	std::list<ref_count_weak_ptr<FpsControlObject>>::iterator itr = listFpsControlObject_.begin();
	for (; itr != listFpsControlObject_.end();) {
		ref_count_weak_ptr<FpsControlObject> obj = (*itr);
		if (obj.IsExists()) {
			int fps = obj->GetFps();
			res = min(res, fps);
			itr++;
		} else
			itr = listFpsControlObject_.erase(itr);
	}
	return res;
}
