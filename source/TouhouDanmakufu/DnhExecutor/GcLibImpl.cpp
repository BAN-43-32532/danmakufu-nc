#include "GcLibImpl.hpp"
import std;
#include "../../GcLib/gstd/Order.hpp"
#include "../../GcLib/gstd/FrameProfile.hpp"
#include "StgScene.hpp"
#include "System.hpp"
import dnc.engine.stg.game;
#include "../../GcLib/gstd/EngineServices.hpp"
import dnc.engine.unicode;
namespace game=engine::stg::game;

struct Slow final: gstd::FpsControlObject {
 std::shared_ptr<game::PseudoSlowInformation> value;
 int GetFps() override{return value?value->GetFps():60;}
};
struct GameSession {
 game::Services api;
 game::SessionScope bind{api};
 game::Counters counters;
 game::Trace trace;
 std::map<game::PseudoSlowInformation*,ref_count_ptr<gstd::FpsControlObject>> clocks;
 std::optional<woo::Measure> timing;
};


EApplication::EApplication() = default;
EApplication::~EApplication() = default;
using engine::session::Step;
Step release_step(engine::session::EngineCore& owner){
  auto step=owner.pop();
#ifdef DNH_SESSION_TEST
  extern void session_release(unsigned);
  session_release(static_cast<unsigned>(step));
#endif
  return step;
}
bool claim(engine::session::EngineCore& owner, Step step) {
  if(!owner.acquired(step))return false;
#ifdef DNH_SESSION_TEST
  extern bool session_checkpoint(unsigned);
  return session_checkpoint(static_cast<unsigned>(step));
#else
  return true;
#endif
}

bool EApplication::_Initialize()
{
	Logger::WriteTop(L"Initializing application.");

	EFileManager* fileManager = EFileManager::CreateInstance();
  if(!claim(*owner,Step::files))return false;
	if (context) {
		if (!context->jobs.start()) return false;
		fileManager->BindJobs(*context);
    if(!owner->config.scripts.empty()) gstd::script_engine::prime_cache();
	}
	if (!fileManager->Initialize()) return false;

	EFpsController* fpsController = EFpsController::CreateInstance();
  if(!claim(*owner,Step::timing))return false;
  fpsController->BindClock(*context);

	DnhConfiguration* config = DnhConfiguration::GetInstance();
  EDirectGraphics*  graphics                  = EDirectGraphics::CreateInstance();
  if(!claim(*owner,Step::graphics))return false;
  graphics->session.bind(owner->output);
  if(!headless) graphics->session.overlay=&owner->overlay;
  if(!headless||warp)graphics->session.warmup.configure(context->jobs,owner->content,owner->context.files,PathProperty::GetModuleDirectory());
  graphics->session.request                   = backend_request;
  graphics->session.dpi                       = initial_dpi;
  auto& cache = graphics->session.shader_cache;
  cache.directory = owner->config.shaders;
  graphics->session.device.shader_cache = &cache;
  graphics->session.device.prefer_warp = warp && backend_request.gpu == gfx::gpu_preference::automatic;
  graphics->session.device.gpu = backend_request.gpu;
  graphics->session.device.allow_tearing = !backend_request.vsync;
  graphics->session.device.enable_debug_layer = warp;
  graphics->session.sprite_filter = sprite_filter;
  graphics->session.present                   = present;
  { woo::Part init(woo::Profile::device); if (!graphics->Initialize(main_window)) return false; }
  if (warp_scale > 1) {
    auto& session = graphics->session;
    session.resize(session.width * warp_scale, session.height * warp_scale);
    if (session.failed) return false;
  }
  HWND hWndMain = main_window;
  if (hWndMain) {
		auto icon = LoadIcon(GetApplicationHandle(), MAKEINTRESOURCE(IDI_ICON));
		SendMessage(hWndMain, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
		SendMessage(hWndMain, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
		ErrorDialog::SetParentWindowHandle(hWndMain);
	}

	ETextureManager* textureManager = ETextureManager::CreateInstance();
  if(!claim(*owner,Step::textures))return false;
	if (!textureManager->Initialize()) return false;

	EShaderManager* shaderManager = EShaderManager::CreateInstance();
  if(!claim(*owner,Step::shaders))return false;
	{ woo::Part init(woo::Profile::shader); if (!shaderManager->Initialize()) return false; }

	EMeshManager* meshManager = EMeshManager::CreateInstance();
  if(!claim(*owner,Step::meshes))return false;
	if (!meshManager->Initialize()) return false;

	EDxTextRenderer* textRenderer = EDxTextRenderer::CreateInstance();
  if(!claim(*owner,Step::text))return false;
	if (!textRenderer->Initialize()) return false;

	EDirectSoundManager* soundManager = EDirectSoundManager::CreateInstance();
  if(!claim(*owner,Step::sound))return false;
	{ woo::Part init(woo::Profile::audio); if (!soundManager->Initialize(hWndMain, headless, context)) return false; }

	EDirectInput* input = EDirectInput::CreateInstance();
  if(!claim(*owner,Step::input))return false;
  input->BindInput(*context);
	if (!input->Initialize(hWndMain)) return false;

	ETaskManager* taskManager = ETaskManager::CreateInstance();
  if(!claim(*owner,Step::tasks))return false;
	if (!taskManager->Initialize()) return false;

	  game_=std::make_unique<GameSession>();
  auto& api=game_->api;
  api.services={&textureManager->catalog,soundManager->catalog(),&graphics->session,input->native_input(),
    graphics->GetCamera().GetPointer(),graphics->GetCamera2D().GetPointer()};
  api.client=client_services();
  api.jobs=&context->jobs;
  api.plan=owner->config.plan;
  api.pad=input->GetPadIndex();
  if(auto* observer=woo::Order::active()){
    api.trace=&game_->trace;
    api.trace->scalar=observer->scalar;
    api.trace->notify.emplace([observer](bool detail,game::Trace::Kind kind,std::uint64_t a,std::uint64_t b){
       if(detail)observer->observe(kind,a,b);
       else woo::Order::mark(static_cast<woo::Order::Kind>(kind),a,b);
    });
    api.observe.emplace([](engine::session::VertexStream s){woo::Order::mark(woo::Order::draw,static_cast<int>(s.primitive),s.count);});
  }
  if(woo::Profile::get())api.profile=&game_->counters;
  api.phase.emplace([this](int phase){
    game_->timing.reset();
    if(phase)game_->timing.emplace(phase==1?woo::Profile::objects:woo::Profile::collisions);
    if(auto* p=woo::Profile::get(); p&&!phase){
       auto v=std::exchange(game_->counters,{});
       p->moved+=v.moved;p->deferred+=v.deferred;p->parallel+=v.parallel;p->passive+=v.passive;
       p->motionFallback+=v.motionFallback;p->candidates+=v.candidates;p->batches+=v.batches;
       for(std::size_t i=0;i<std::min(v.slowTypes.size(),p->slowTypes.size());++i)p->slowTypes[i]+=v.slowTypes[i];
    }
  });
  api.info.emplace([](auto const& message){Logger::WriteTop(message);});
  api.failure.emplace([](auto const& message){RuntimeFailure::report(message);});
  api.error.emplace([]{return RuntimeFailure::take();});
  if(graphics->windowed())api.dialog.emplace([](auto const& message){ErrorDialog::ShowErrorDialog(message);});
  api.action.emplace([=](game::Action op){
    using enum game::Action;
    switch(op){
      case clear_keys:input->ClearKeyState();break;
      case reset_keys:input->ResetVirtualKeyMap();break;
      case reset_input:input->ResetInputState();break;
      case reset_archives:fileManager->ResetArchiveFile();break;
      case clear_sounds:soundManager->Clear();break;
      case clear_shaders:shaderManager->Clear();break;
      case begin_clear:graphics->BeginScene(true);break;
      case begin:graphics->BeginScene(false);break;
      case end:graphics->EndScene();break;
      case reset_view:graphics->ResetViewPort();break;
      case reset_fpu:Math::InitializeFPU();break;
    }
  });
  api.mount.emplace([fileManager](auto const& path,auto* epoch){return fileManager->AddArchiveFile(path,epoch);});
  api.map_key.emplace([input](int id,engine::input::VirtualKey key){
    input->AddKeyMap(id,new VirtualKey(key.GetKeyCode(),key.GetPadIndex(),key.GetPadButton()));
  });
  api.target_key.emplace([input](int code){return input->IsTargetKeyCode(code);});
  api.key.emplace([input](int id)->engine::input::VirtualKey*{return input->GetVirtualKey(id).GetPointer();});
  api.mouse.emplace([input]{auto pt=input->GetMousePosition();return engine::math::Vec2{float(pt.x),float(pt.y)};});
  api.fps.emplace([fpsController](bool work){return work?fpsController->GetCurrentWorkFps():fpsController->GetCurrentFps();});
  api.fast.emplace([fpsController](int code){fpsController->SetFastModeKey(code);});
  api.clock.emplace([](bool seed){return seed?woo::Order::clock_seed(timeGetTime()):timeGetTime();});
  api.date.emplace([]{SYSTEMTIME n{};GetLocalTime(&n);return engine::stg::ReplayDate{n.wYear,n.wMonth,n.wDayOfWeek,n.wDay,n.wHour,n.wMinute,n.wSecond,n.wMilliseconds};});
  api.slow.emplace([this,fpsController](bool add,auto slow){
    auto& clocks=game_->clocks;
    if(add){auto& ref=clocks[slow.get()];auto* hook=new Slow();hook->value=slow;ref=hook;fpsController->AddFpsControlObject(ref);}
    else if(auto it=clocks.find(slow.get());it!=clocks.end()){fpsController->RemoveFpsControlObject(it->second);clocks.erase(it);}
  });
  api.list.emplace([](auto const& path){return File::GetFilePathList(path);});
  api.units.emplace([](std::wstring_view s){std::wstring copy(s);return StringUtility::CountAsciiSizeCharacter(copy);});
  api.image.emplace([textureManager](auto const& path,engine::dx::ImageRequest request)->engine::runtime::TextureRef{
     using enum engine::dx::ImageRequest;
     if(request==canonical)return textureManager->AcquireCanonical(path);
     ref_count_ptr<Texture> tex;
     switch(request){
     case file:tex=textureManager->CreateFromFile(path);break;
     case background:tex=textureManager->CreateFromFileInLoadThread(path);break;
     case named:tex=textureManager->GetTexture(path);break;
     case target:tex=textureManager->CreateRenderTarget(path);break;
     default:return {};
     }
     return tex!=nullptr?tex->SharedData():nullptr;
  });
  api.sound.emplace([soundManager](auto const& path,bool create){return soundManager->GetPlayer(path,create);});
  api.program.emplace([shaderManager](auto& shader,auto const& path){
    auto ref=shaderManager->CreateFromFile(path);
    shader.effect=ref!=nullptr?ref->native_effect():nullptr;
    return bool(shader.effect);
  });
  api.model.emplace([&api](auto& mesh,auto const& path){
    DxMesh source(mesh.skinned);
    if(!source.CreateFromFile(path))return false;
    mesh.asset=source.asset;mesh.path_=source.path_;
    if(source.skin_!=nullptr){
       mesh.skin=std::make_unique<engine::dx::Shader>();
       mesh.skin->device=&api;
       mesh.skin->effect=source.skin_->native_effect();
    }
    return true;
  });
  api.last_error.emplace([shaderManager]{return shaderManager->GetLastError();});
  api.font.emplace([textRenderer](auto const& path){return textRenderer->AddFontFromFile(path);});
  api.layout.emplace([textRenderer](auto const& content,auto const& spec){
    auto& f=spec.font;
    LOGFONT lf{f.height,f.width,f.escapement,f.orientation,f.weight,f.italic,f.underline,f.strike,f.charset,f.output,f.clip,f.quality,f.pitch,{}};
    std::ranges::copy(f.family|std::views::take(LF_FACESIZE-1),lf.lfFaceName);
    DxText text;
    text.SetText(content);text.SetFont(lf);
    text.SetFontColorTop(f.top);text.SetFontColorBottom(f.bottom);text.SetFontBorderType(static_cast<int>(f.border));
    text.SetFontBorderColor(f.edge);text.SetFontBorderWidth(f.thickness);text.SetMaxWidth(spec.width);text.SetMaxHeight(spec.height);
    text.SetMargin(RECT{spec.left,spec.top,0,0});text.SetSidePitch(spec.spacing);text.SetLinePitch(spec.leading);
    text.SetHorizontalAlignment(static_cast<int>(spec.horizontal));text.SetVerticalAlignment(static_cast<int>(spec.vertical));
    text.SetSyntacticAnalysis(spec.markup);
    engine::dx::TextGeometry result;
    auto info=textRenderer->GetTextInfo(&text);
    if(info!=nullptr){
      auto draw=textRenderer->CreateRenderObject(&text,info);
      if(draw!=nullptr)result.batch=draw->take_batch();
      result.info=std::move(info->take_info());
    }
    return result;
  });
  api.select.emplace([graphics](auto const& img){
    ref_count_ptr<Texture> tex;
    if(img)tex=new Texture(img->data);
    graphics->SetRenderTarget(tex);
  });
  api.save.emplace([graphics](auto* img,auto const& path,auto const& region){
    auto* area=&region;
    RECT rect{};
    if(area)rect={area->left,area->top,area->right,area->bottom};
    Texture tex(img?img->data:nullptr);
    if(!graphics->save_surface(img?&tex:nullptr,path,area?&rect:nullptr))Logger::WriteError(L"Cannot save snapshot");
  });
SystemController* systemController = SystemController::CreateInstance();
  if(!claim(*owner,Step::system))return false;
	systemController->Reset();

	Logger::WriteTop(L"Application initialized.");

  return true;
}

// Optional WARP diagnostics. Keep draw order and depth contents across readbacks.
static auto dump_projected_layers(GraphicsSession& session, std::wstring const& path) -> void {
  session.prepare_frame();
  auto passes = std::move(session.frame.passes);
  session.frame.passes.clear();
  unsigned index = 0;
  for (auto& pass: passes) {
    auto draws = std::move(pass.draws);
    pass.draws.clear();
    session.frame.passes.push_back(pass);
    pass.clear.enabled       = false;
    pass.clear_depth.enabled = false;
    for (auto& item: draws) {
      if (session.frame.passes.empty()) session.frame.passes.push_back(pass);
      auto&       p    = session.frame.passes.back();
      auto const& draw = p.draws.emplace_back(std::move(item));
      if (p.target != session.canvas || !draw.projected || index >= 64 || draw.stream().empty()) continue;
      auto const& v      = draw.stream().front();
      auto const& matrix = draw.camera.projection;
      std::printf(
        "layer=%u texture=%u vertices=%zu color=%08x fog=%d near=%g far=%g depth=%d write=%d\n",
        index,
        draw.texture.index,
        draw.stream().size(),
        v.color,
        draw.fog.enabled,
        draw.fog.start,
        draw.fog.end,
        draw.depth_test,
        draw.depth_write
      );
      if (draw.stream().size() == 6)
        for (auto const& point: draw.stream()) {
          auto pos  = woo::Vec4{point.x, point.y, point.z, 1};
          auto clip = woo::m::mul(pos, matrix);
          if (clip.w == 0) continue;
          auto eye = woo::m::mul(pos, draw.camera.view);
          std::printf(
            "  %.3f %.3f z=%.2f uv=%.3f,%.3f argb=%08x\n",
            p.viewport.left + p.logical_width * (1 + clip.x / clip.w) / 2,
            p.viewport.top + p.logical_height * (1 - clip.y / clip.w) / 2,
            eye.z,
            point.u,
            point.v,
            point.color
          );
        }
      if (!session.capture(session.canvas, path + L".layer-" + std::to_wstring(index++) + L".bmp", nullptr))
        return gstd::RuntimeFailure::report(L"Layer readback failed");
    }
  }
}

bool EApplication::_Loop() {
  ETaskManager*    taskManager   = ETaskManager::GetInstance();
  EFpsController*  fpsController = EFpsController::GetInstance();
  EDirectGraphics* graphics      = EDirectGraphics::GetInstance();

  EDirectInput* input = EDirectInput::GetInstance();
  auto* probe=sampling ? woo::Profile::get() : nullptr;
  std::int64_t start{}, before[woo::Profile::count];
  if(probe){
    probe->enter(woo::Profile::other);
    if(probe->pulse_only && pulse && sampled_frame+1==pulse)
      probe->op_detail=probe->detail=true;
    start=probe->last;
    std::copy_n(probe->ticks,woo::Profile::count,before);
  }
  if (!headless) {
    if (!sampling) input->Update();
    fpsController->BeginFrame();
  }
  if (headless || sampling) {
    input->ClearKeyState();
    if(pulse && sampled_frame+1==pulse) input->GetVirtualKey(EDirectInput::KEY_USER1)->SetKeyState(KEY_PUSH);
    if(pulse && sampled_frame==pulse) input->GetVirtualKey(EDirectInput::KEY_USER1)->SetKeyState(KEY_PULL);
    if (hold_shot && sampled_frame)
      input->GetVirtualKey(EDirectInput::KEY_SHOT)->SetKeyState(sampled_frame == 1 ? KEY_PUSH : KEY_HOLD);
    if (auto it = keys.find(frames); it != keys.end()) input->GetVirtualKey(it->second)->SetKeyState(KEY_PULL);
    if (auto it = keys.find(frames + 1); it != keys.end()) input->GetVirtualKey(it->second)->SetKeyState(KEY_PUSH);
  }
  if (
    input->GetKeyState(DIK_LCONTROL) == KEY_HOLD
    && input->GetKeyState(DIK_LSHIFT) == KEY_HOLD
    && input->GetKeyState(DIK_R) == KEY_PUSH
  ) {
    // リセット
    SystemController* systemController = SystemController::CreateInstance();
    systemController->Reset();
  }

  if(woo::Order::active()){
    woo::Order::active()->flush();
    woo::Order::mark(woo::Order::frame);
    for(int key=EDirectInput::KEY_LEFT;key<=EDirectInput::KEY_USER2;++key)
      woo::Order::mark(woo::Order::input,key,input->GetVirtualKeyState(key));
  }
  using engine::session::Phase;
  if(!owner->advance(Phase::work))return false;
  taskManager->CallWorkFunction();
  if(!owner->advance(Phase::draw))return false;

  if (graphics->session.active()) {
    auto task = taskManager->GetTask(typeid(PStgSystemController));
    auto* system = dynamic_cast<StgSystemController*>(task.GetPointer());
    auto info = system ? system->GetSystemInformation() : std::shared_ptr<StgSystemInformation>();
    if (info != NULL && info->GetScene() == StgSystemInformation::SCENE_STG) initial_screen = false;
    auto& session=graphics->session;
    session.scene(info != NULL ? info->GetScene() : -1);
    auto* stage=system ? system->GetStageController() : nullptr;
    auto* collisions=stage ? stage->GetIntersectionManager() : nullptr;
    if(collisions)collisions->observing=owner->overlay.wants_info();
    if(owner->overlay.wants_info()){
      auto& view=owner->overlay.snapshot;
      view={fpsController->GetCurrentFps(),session.atlas.rasterizations(),taskManager->TaskCount()};
      view.retirements(session.retirement.pending,session.pacer.telemetry());
      if(auto* package=system ? system->GetPackageController() : nullptr)view.objects=package->GetMainObjectManager()->GetAliveObjectCount();
      if(stage && collisions){
        view.objects+=stage->GetMainObjectManager()->GetAliveObjectCount();
        view.shots=stage->GetShotManager()->GetShotCountAll();
        view.enemies=stage->GetEnemyManager()->GetEnemyCount();
        view.items=stage->GetItemManager()->GetItemCount();
        view.intersections=collisions->registrations;
        view.seed=stage->GetStageInformation()->GetMersenneTwister()->GetSeed();
      }
    }
  }
  int stage_tick = sampled_frame + 1;
  if (warp && (sample_only || !stage_captures.empty())) {
    auto task = taskManager->GetTask(typeid(PStgSystemController));
    auto* system = dynamic_cast<StgSystemController*>(task.GetPointer());
    auto* stage = system ? system->GetStageController() : nullptr;
    auto data = stage ? stage->GetStageInformation() : std::shared_ptr<StgStageInformation>();
    stage_tick = data != NULL && data->IsReplay() != live_stage ? data->GetCurrentFrame() : 0;
  }
  bool const capture_frame = warp && captures.contains(frames + 1);
  bool const capture_stage = warp && stage_captures.contains(stage_tick);
  bool const render = warp && (capture_frame || capture_stage ||
      (sample_only ? (stage_limit ? stage_tick == stage_limit : frames + 1 == frame_limit) : stage_tick >= warp_from));
  bool const draw = render || (!headless && (screenshot || !fpsController->IsSkip()));
  bool const present = headless || fpsController->PresentDue(sync_display_hz, draw);
  if (draw) {
    woo::Measure timer(woo::Profile::rendering);
    woo::Part submit(woo::Profile::submit);
    auto& meter=graphics->session.times;
    auto const startDraw=graphics->session.drill?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
    meter={};
    graphics->BeginScene();
    taskManager->CallRenderFunction();
    if(graphics->session.drill)meter.build=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-startDraw).count();
    if (dump_layers && sampled_frame + 1 == stage_limit) dump_projected_layers(graphics->session, dump);
    graphics->EndScene(screenshot, present);
    auto save = [&](wchar_t const* suffix, int n) {
      return graphics->session.capture(graphics->session.output, dump + suffix + std::to_wstring(n) + L".bmp", nullptr);
    };
    if ((capture_frame && !save(L".f", frames + 1)) || (capture_stage && !save(L".s", stage_tick))) {
      exit_code = 1;
      return false;
    }
    screenshot = false;
  }
  if (!headless) fpsController->EndFrame(std::exchange(graphics->session.present_ns, 0), backend_request.vsync, present);

  if(!owner->advance(Phase::audio))return false;
  woo::Order::mark(woo::Order::tick);
  EDirectSoundManager::GetInstance()->Update();
  if(!owner->advance(Phase::idle))return false;
  if (headless || sampling) {
    ++frames;
    if (!stage_limit && frames < frame_limit && IsRun()) return true;
    auto  task         = taskManager->GetTask(typeid(PStgSystemController));
    auto* stg          = dynamic_cast<StgSystemController*>(task.GetPointer());
    auto* package      = stg ? stg->GetPackageController() : nullptr;
    auto  info         = stg ? stg->GetSystemInformation() : std::shared_ptr<StgSystemInformation>();
    auto* stage        = stg ? stg->GetStageController() : nullptr;
    auto  data         = stage ? stage->GetStageInformation() : std::shared_ptr<StgStageInformation>();
    bool  replay       = data != NULL && data->IsReplay();
    if(woo::Order::active() && info!=NULL) woo::Order::mark(woo::Order::scene,info->GetScene(),data!=NULL?data->GetCurrentFrame():0);
    bool const tracking = live_stage ? data != NULL && !replay : replay;
    int   stage_frames = tracking ? data->GetCurrentFrame() : 0;
    // Package scripts may start temporary stages before activating a replay.
    if (stage) keys.clear();
    if (tracking && !info->IsError() && stage_frames > sampled_frame) {
      sampled_frame = stage_frames;
      max_shots     = std::max(max_shots, stage->GetShotManager()->GetShotCountAll());
      // FNV-1a over the live virtual keys (left through user2), once per stage frame.
      for (int key = EDirectInput::KEY_LEFT; key <= EDirectInput::KEY_USER2; ++key)
        input_hash = (input_hash ^ input->GetVirtualKeyState(key)) * 1099511628211ULL;
    }
    bool ended  = !IsRun() || (tracking && data->IsEnd());
    bool failed = info == NULL || info->IsError();
    if (failed && info != NULL) {
      auto problem=info->GetErrorMessage();
      Logger::WriteError(problem);
      std::fprintf(stderr, "script failure: %s\n", engine::text::to_utf8(problem).value_or("Script failure").c_str());
    }
    if(probe && tracking && !failed){
      probe->enter(woo::Profile::other);
      auto end=probe->last;
      auto dt=[&](int i){return (probe->ticks[i]-before[i])*probe->tick_ms;};
      auto [created,played]=EDirectSoundManager::GetInstance()->voice_counts();
      std::fprintf(stderr,"frame %d shots=%d work=%.5f interval=%.5f vm=%.5f bindings=%.5f objects=%.5f collision=%.5f render=%.5f other=%.5f present=%d created=%llu played=%llu\n",
        stage_frames,stage->GetShotManager()->GetShotCountAll(),(end-start)*probe->tick_ms,
        last_sample?(end-last_sample)*probe->tick_ms:0.,dt(woo::Profile::vm_bytecode),
        dt(woo::Profile::binding_frame)+dt(woo::Profile::binding_startup),dt(woo::Profile::objects),
        dt(woo::Profile::collisions),dt(woo::Profile::rendering),dt(woo::Profile::other),int(present && draw),
        static_cast<unsigned long long>(created),static_cast<unsigned long long>(played));
      if(last_sample)std::fprintf(stderr,"pacing %d slot=%.5f wait=%.5f drain=%.5f residual=%.5f\n",stage_frames,
          probe->slot_ticks*probe->tick_ms,probe->wait_ticks*probe->tick_ms,probe->drain_ticks*probe->tick_ms,
          (start-last_sample-probe->slot_ticks-probe->wait_ticks-probe->drain_ticks)*probe->tick_ms);
      if(graphics->session.drill&&draw){
        auto const& m=graphics->session.times;
        std::fprintf(stderr,"render_detail %d build=%.5f resolve=%.5f validate=%.5f fence=%.5f prepare=%.5f record=%.5f execute=%.5f slot=%.5f present=%.5f cleanup=%.5f draws=%llu submits=%llu bytes=%llu growth=%llu\n",
          stage_frames,m.build,m.resolve,m.validate,m.fence,m.prepare,m.record,m.execute,m.slot,m.present,m.cleanup,m.draws,m.submits,m.bytes,m.growth);
      }
      if(probe->pulse_only && probe->op_detail) probe->report_pulse();
      last_sample=end;
    }
    bool const more=stage_limit && !failed && !ended && stage_frames < stage_limit && frames-stage_frames<frame_limit;
    if(more){
      if(!headless || warp || checkpoints.empty())return true;
      auto where=std::find(checkpoints.begin(),checkpoints.end(),stage_frames);
      if(where==checkpoints.end())return true;
      checkpoints.erase(where);
    }
    exit_code = !more && (failed || (stage_limit && (!tracking || !stage_frames || (!ended && stage_frames < stage_limit))));
    if (warp && !graphics->session.capture(graphics->session.output, dump, nullptr, true)) exit_code = 1;
    double life = 0;
    if (stage && !failed) {
      auto player = stage->GetPlayerObject();
      if (player != NULL) life = player->GetLife();
    }
    auto [created, played] = EDirectSoundManager::GetInstance()->voice_counts();
    auto summary           = StringUtility::Format(
      headless ? L"headless frames=%d scene=%d package_objects=%d script_threads=%d state=%ls replay=%d stage=%d "
      L"stage_frames=%d score=%lld graze=%lld life=%g max_shots=%d audio_voices_created=%llu "
      L"audio_voices_played=%llu elapsed_ms=%lu"
      : L"window frames=%d scene=%d package_objects=%d script_threads=%d state=%ls replay=%d stage=%d stage_frames=%d score=%lld graze=%lld life=%g max_shots=%d audio_voices_created=%llu audio_voices_played=%llu elapsed_ms=%lu",
      frames,
      info != NULL ? info->GetScene() : -1,
      package ? package->GetMainObjectManager()->GetAliveObjectCount() : 0,
      stage && !failed ? stage->GetScriptManagerP()->GetAllScriptThreadCount()
      : package        ? package->GetScriptManager()->GetAllScriptThreadCount()
                       : 0,
      exit_code ? L"error"
      : ended   ? L"ended"
                : L"running",
      replay,
      data != NULL ? data->GetStageIndex() : -1,
      stage_frames,
      data != NULL ? data->GetScore() : 0,
      data != NULL ? data->GetGraze() : 0,
      life,
      max_shots,
      created,
      played,
      timeGetTime() - started
    );
    if (replay && package) {
      auto recording = package->GetPackageInformation()->GetReplayInformation();
      if (recording != NULL) summary += L" replay_file=" + PathProperty::GetFileName(recording->GetPath());
    }
    if (tracking) {
      summary += StringUtility::Format(
        L" seed=%d input_hash=%016llx paused=%d", data->GetMersenneTwister()->GetSeed(), input_hash, data->IsPause()
      );
    }
    Logger::WriteTop(summary);
    printf("%ls\n", summary.c_str());
    fflush(stdout);
    return more;
  }

	//高速動作
	int fastModeKey = fpsController->GetFastModeKey();
	auto keyState=input->GetKeyState(fastModeKey);
	if (keyState==KEY_HOLD && !fpsController->IsFastMode()) fpsController->SetFastMode(true);
	if ((keyState==KEY_PULL || keyState==KEY_FREE) && fpsController->IsFastMode()) fpsController->SetFastMode(false);
	return true;
}
bool EApplication::_Finalize()
{
	Logger::WriteTop(L"Finalizing application.");
	if (auto* files = FileManager::GetBase()) files->EndLoadThread();
  owner->quiesce();
  while(owner->step()>Step::application) {
    switch(release_step(*owner)) {
    case Step::system: SystemController::DeleteInstance(); break;
    case Step::tasks: ETaskManager::DeleteInstance(); game_.reset(); break;
    case Step::input: EDirectInput::DeleteInstance(); break;
    case Step::sound: EDirectSoundManager::DeleteInstance(); break;
    case Step::text: EDxTextRenderer::DeleteInstance(); break;
    case Step::meshes: EMeshManager::DeleteInstance(); break;
    case Step::shaders: EShaderManager::DeleteInstance(); break;
    case Step::textures: ETextureManager::DeleteInstance(); break;
    case Step::graphics: EDirectGraphics::DeleteInstance(); owner->output.reset(); break;
    case Step::timing: EFpsController::DeleteInstance(); break;
    case Step::files: EFileManager::DeleteInstance(); break;
    default: std::terminate();
    }
  }
  ErrorDialog::SetParentWindowHandle(nullptr);
	Logger::WriteTop(L"Application finalized.");
	return true;
}

EDirectGraphics::EDirectGraphics() = default;
EDirectGraphics::~EDirectGraphics() = default;
bool EDirectGraphics::Initialize(HWND window)
{
	auto* config = DnhConfiguration::GetInstance();
	DirectGraphicsConfig graphics;
	graphics.SetScreenWidth(config->GetScreenWidth());
	graphics.SetScreenHeight(config->GetScreenHeight());
	graphics.SetShowWindow(window != nullptr);
	return DirectGraphics::Initialize(window, graphics);
}
void EDirectGraphics::SetRenderStateFor2D(int blend)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetBlendMode(blend);
	graphics->SetZBufferEnable(false);
	graphics->SetZWriteEnalbe(false);
}
