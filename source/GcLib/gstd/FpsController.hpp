#ifndef __GSTD_FPSCONTROLLER__
#define __GSTD_FPSCONTROLLER__

#include "GstdConstant.hpp"
#include "SmartPointer.hpp"

import dnc.engine.core.runtime;
namespace gstd {

struct EngineServices;
class FpsControlObject;
/**********************************************************
//FpsController
**********************************************************/
class FpsController {
public:
	enum {
		FPS_FAST_MODE = 1200,
	};

public:
	FpsController();
	virtual ~FpsController();
	virtual void SetFps(int fps) { timing_.fps = fps; }
	virtual int GetFps() { return timing_.fps; }
	virtual void SetTimerEnable(bool b) { timing_.timer = b; }

	void BindClock(EngineServices& services);
	void BeginFrame();
	bool PresentDue(double displayHz, bool rendered);
	void WaitForSample(std::function_ref<bool(std::uint64_t)> step);
	void EndFrame(long long present_ns, bool sync, bool presented = true);
	void ResetPacing();
	virtual bool IsSkip() { return false; }
	virtual void SetCriticalFrame() { timing_.critical = true; }
	virtual float GetCurrentFps() { return GetCurrentRenderFps(); }
	float GetCurrentWorkFps();
	virtual float GetCurrentRenderFps();
	bool IsFastMode() { return timing_.fast; }
	void SetFastMode(bool b) { timing_.fast = b; }

	void AddFpsControlObject(ref_count_weak_ptr<FpsControlObject> obj);
	void RemoveFpsControlObject(ref_count_weak_ptr<FpsControlObject> obj);
	int GetControlObjectFps();

protected:
  engine::runtime::FrameControl timing_;
  engine::runtime::SlowObservers<ref_count_weak_ptr<FpsControlObject>> observers_;
	virtual void AdvanceSkip() = 0;
};

class StaticFpsController : public FpsController {
public:
	bool IsSkip() override;
	void SetCriticalFrame() override { timing_.critical = true; timing_.reset_skip(); }
	float GetCurrentRenderFps() override { return FpsController::GetCurrentRenderFps(); }
	void SetSkipRate(int value) { timing_.rate = value < 0 ? 0 : value; timing_.reset_skip(); }

private:
	void AdvanceSkip() override;

};

class AutoSkipFpsController : public FpsController {
public:
	bool IsSkip() override { return !timing_.critical && timing_.automatic > 0; }
	void SetCriticalFrame() override { timing_.critical = true; timing_.automatic = 0; }
	float GetCurrentFps() override { return GetCurrentWorkFps(); }

private:
	void AdvanceSkip() override;
};

/**********************************************************
//FpsControlObject
**********************************************************/
class FpsControlObject {
public:
	FpsControlObject() {}
	virtual ~FpsControlObject() {}
	virtual int GetFps() = 0;
};

} // namespace gstd

#endif
