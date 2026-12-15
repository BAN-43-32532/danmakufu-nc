#ifndef __TOUHOUDANMAKUFU_EXE_GCLIBIMPL__
#define __TOUHOUDANMAKUFU_EXE_GCLIBIMPL__

#include "../Common/DnhGcLibImpl.hpp"
#include "Constant.hpp"

/**********************************************************
//EApplication
**********************************************************/
class EApplication : public Singleton<EApplication>, public Application {
	friend Singleton<EApplication>;

private:
	EApplication();

protected:
	bool _Initialize();
	bool _Loop();
	bool _Finalize();

public:
	~EApplication();
	bool headless = false;
	int frames = 0, frame_limit = 300, exit_code = 1;
	int stage_limit = 0, max_shots = 0, sampled_frame = 0;
	uint64_t input_hash = 14695981039346656037ULL;
	DWORD started = 0;
	std::map<int, int> keys;
};

/**********************************************************
//EDirectGraphics
**********************************************************/
class EDirectGraphics : public Singleton<EDirectGraphics>, public DirectGraphicsPrimaryWindow {
	friend Singleton<EDirectGraphics>;

private:
	EDirectGraphics();

protected:
	virtual LRESULT _WindowProcedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

public:
	~EDirectGraphics();
	virtual bool Initialize();
	void SetRenderStateFor2D(int blend);
};

#endif
