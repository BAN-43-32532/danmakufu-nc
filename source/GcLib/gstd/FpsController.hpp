#ifndef __GSTD_FPSCONTROLLER__
#define __GSTD_FPSCONTROLLER__

#include "GstdConstant.hpp"
#include "SmartPointer.hpp"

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
	virtual void SetFps(int fps) { fps_ = fps; }
	virtual int GetFps() { return fps_; }
	virtual void SetTimerEnable(bool b) { bUseTimer_ = b; }

	void BindClock(EngineServices& services);
	void BeginFrame();
	bool PresentDue(double displayHz, bool rendered);
	void WaitForSample(std::function_ref<bool(std::uint64_t)> step);
	void EndFrame(long long present_ns, bool sync, bool presented = true);
	void ResetPacing();
	virtual bool IsSkip() { return false; }
	virtual void SetCriticalFrame() { bCriticalFrame_ = true; }
	virtual float GetCurrentFps() { return GetCurrentRenderFps(); }
	float GetCurrentWorkFps();
	virtual float GetCurrentRenderFps();
	bool IsFastMode() { return bFastMode_; }
	void SetFastMode(bool b) { bFastMode_ = b; }

	void AddFpsControlObject(ref_count_weak_ptr<FpsControlObject> obj);
	void RemoveFpsControlObject(ref_count_weak_ptr<FpsControlObject> obj);
	int GetControlObjectFps();

protected:
	int fps_; //設定されているFPS
	bool bUseTimer_; //タイマー制御
	bool bCriticalFrame_;
	bool bFastMode_;
	int rateSkip_{};
	int autoSkipCount_{};

	std::list<ref_count_weak_ptr<FpsControlObject>> listFpsControlObject_;

	struct Timing;
	std::unique_ptr<Timing> timing_;
	virtual void AdvanceSkip() = 0;
};

class StaticFpsController : public FpsController {
public:
	bool IsSkip() override;
	void SetCriticalFrame() override { bCriticalFrame_ = true; countSkip_ = 0; }
	float GetCurrentRenderFps() override { return FpsController::GetCurrentRenderFps(); }
	void SetSkipRate(int value) { rateSkip_ = value < 0 ? 0 : value; countSkip_ = 0; }

private:
	void AdvanceSkip() override;
	int countSkip_{};
};

class AutoSkipFpsController : public FpsController {
public:
	bool IsSkip() override { return !bCriticalFrame_ && autoSkipCount_ > 0; }
	void SetCriticalFrame() override { bCriticalFrame_ = true; autoSkipCount_ = 0; }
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
