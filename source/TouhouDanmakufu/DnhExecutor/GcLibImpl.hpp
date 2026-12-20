#ifndef __TOUHOUDANMAKUFU_EXE_GCLIBIMPL__
#define __TOUHOUDANMAKUFU_EXE_GCLIBIMPL__

#include "../Common/DnhGcLibImpl.hpp"
#include "Constant.hpp"

/**********************************************************
//EApplication
**********************************************************/
import dnc.engine.session;

engine::session::Step release_step(engine::session::EngineCore& owner);
bool claim(engine::session::EngineCore& owner, engine::session::Step step);
class EApplication : public Application {
public:
  engine::session::EngineCore* owner{};
	EApplication();

public:
	bool Start(HWND window) { main_window = window; return Initialize() && _Initialize(); }
	bool Iterate() { return IsRun() && owner->begin_frame() && _Loop() && IsRun(); }
	void Finish() { End(); _Finalize(); }
	gstd::EngineServices* context{};
	HWND main_window{};
	bool screenshot{}, initial_screen{true};

protected:
	bool _Initialize();
	bool _Loop();
	bool _Finalize();

public:
 ~EApplication();
 bool sampling{};
 int pulse{};
 std::int64_t last_sample{};
 bool               headless = false, warp = false, dump_layers = false;
 int                warp_from{}, warp_scale{1};
 bool               sample_only{}, hold_shot{};
 std::map<int, int> captures, stage_captures;
 double sync_display_hz{};
 BackendRequest     backend_request;
 float              initial_dpi{1};
 std::wstring       dump;
 gfx::PresentConfig present;
 gfx::sprite_filter sprite_filter{gfx::sprite_filter::linear};
 int                frames = 0, frame_limit = 300, exit_code = 1;
 bool               live_stage{};
 std::vector<int> checkpoints;
 int                stage_seed{}, stage_limit = 0, max_shots = 0, sampled_frame = 0;
 uint64_t           input_hash = 14695981039346656037ULL;
 DWORD              started    = 0;
 std::map<int, int> keys;
};

/**********************************************************
//EDirectGraphics
**********************************************************/
class EDirectGraphics : public Singleton<EDirectGraphics>, public DirectGraphics {
	friend Singleton<EDirectGraphics>;

private:
	EDirectGraphics();


public:
	~EDirectGraphics();
	bool Initialize(HWND window) override;
	void SetRenderStateFor2D(int blend);
};

#endif
