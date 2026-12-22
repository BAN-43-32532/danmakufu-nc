#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <StgSystem.hpp>

import std;
import dnc.engine.session;
import dnc.engine.image;
import dnc.engine.preload;
import dnc.engine.ecs;
import dnc.engine.collision;
import dnc.engine.stg.game;
import dnc.engine.math;
#undef GetObject
namespace game=engine::stg::game;
namespace collision=engine::collision;
using DxSoundObject=engine::dx::Sound;
using game::DxScript;
using game::DxScriptObjectManager;
namespace {
void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    std::fprintf(stderr, "ecs failed at %u\n", loc.line());
    std::exit(1);
  }
}

struct TextureProbe final : directx::TextureManager {
  std::atomic<bool> canceled{};

  void CallFromLoadThread(gstd::ref_count_ptr<gstd::FileManager::LoadThreadEvent> event) override {
    TextureManager::CallFromLoadThread(event);
    auto source = gstd::ref_count_ptr<directx::Texture>::DownCast(event->GetSource());
    canceled = source->IsLoad() && !source->asset();
  }
};

void sound_bridge(gstd::FileManager& files, directx::TextureManager& textures) {
  using namespace directx;
  struct Manager final : DxScriptObjectManager {
    auto pending() const { return mapReservedSound_.size(); }
  };
  struct Script final : DxScript {
    Script():DxScript(gstd::client_services()) {}
    auto& vm() { return *machine_; }
    auto paths() const { return texturePaths_.size(); }
    auto raw() const { return texturePaths_.at(U"").raw; }
    auto clear() { clear_resources(); }
  };
  struct Log final : gstd::Logger {
    std::atomic<unsigned> roots{}, archive_errors{};
    void _Write(SYSTEMTIME&, std::wstring text) override {
      if (text.contains(L"[/]")) ++roots;
      if (text.contains(L"packed.wav") && text.contains(L"invalid_stream") && !text.contains(L":/")) ++archive_errors;
    }
  } log;
  gstd::Logger::SetTop(&log);
  DirectSoundManager audio;
  check(audio.Initialize(nullptr, true));
  game::Services device;
  device.services.sounds=audio.catalog();
  device.sound.emplace([&audio](auto const& path,bool create){return audio.GetPlayer(path,create);});
  device.services.textures=&textures.catalog;
  device.image.emplace([&textures](auto const& path,engine::dx::ImageRequest){return textures.AcquireCanonical(path);});
  auto const file = std::filesystem::path(__FILE__).parent_path() / "packed.wav";
  check(!files.AddArchiveFile(file.wstring()) && log.archive_errors==1);
  auto const copy = std::filesystem::temp_directory_path() / ("bridge_" + std::to_string(GetCurrentProcessId()) + ".wav");
  check(std::filesystem::copy_file(file, copy, std::filesystem::copy_options::overwrite_existing));
  auto const a = file.generic_wstring(), b = copy.generic_wstring();
  {
    DxSoundObject survivor; survivor.device=&device;
    {
      DxSoundObject first; first.device=&device;
      check(first.Load(a));
      check(first.play());
      check(survivor.Load(a) && first.GetPlayer() == survivor.GetPlayer() && survivor.GetPlayer()->IsPlaying());
    }
    auto old = survivor.GetPlayer();
    check(!old->IsPlaying() && !old->Play());
    auto fresh = audio.GetPlayer(a);
    check(fresh != NULL && fresh != old && fresh->Play());
    fresh->Delete();
  }
  {
    auto first = audio.GetPlayer(a), second = audio.GetPlayer(b);
    {
      DxSoundObject obj; obj.device=&device;
      check(obj.Load(a));
      check(obj.play());
      check(obj.Load(b) && first->IsPlaying());
      check(obj.play());
      check(second->IsPlaying());
    }
    check(first->IsPlaying() && !second->IsPlaying());
    DxSoundObject other; other.device=&device;
    check(other.Load(a) && !other.Load(L"") && other.GetPlayer() == NULL && first->IsPlaying());
    first->Delete();
  }
  std::shared_ptr<Manager> manager = std::make_unique<Manager>();
  Script script;
  manager->device=&device;
  script.connect(device);
  script.SetObjectManager(manager);
  check(script.SetSource(std::string("let a=0;")));
  check(script.Compile());
  auto& vm = script.vm();
  auto const id = script.Func_ObjSound_Create();
  check(script.Func_ObjSound_Load(vm, id, a).as_boolean());
  auto retained = script.GetObject(id);
  auto player = audio.GetPlayer(a);
  script.Func_ObjSound_Play(id);
  check(manager->pending() == 1);
  script.DeleteObject(id);
  check(!manager->pending());
  script.WorkObject();
  check(!player->IsPlaying() && !player->Play());
  for (int mode : {0, 1, 2}) {
    auto owner = std::make_unique<Script>();
    owner->connect(device);
    owner->SetObjectManager(manager);
    check(owner->Func_LoadSound(a));
    auto cached = audio.GetPlayer(a);
    owner->Func_PlayBGM({a, 0, 1});
    check(manager->pending() == 1);
    if (mode == 0) owner->Func_RemoveSound(a);
    else if (mode == 1) owner->clear();
    else owner.reset();
    check(!manager->pending());
    script.WorkObject();
    check(!cached->IsPlaying() && !cached->Play());
  }
  auto const live = script.Func_ObjSound_Create();
  check(script.Func_ObjSound_Load(vm, live, a).as_boolean());
  auto hold = script.GetObject(live);
  auto current = audio.GetPlayer(a);
  script.Func_ObjSound_Play(live);
  manager->DeleteReservedSound(NULL);
  manager->DeleteReservedSound(player);
  check(manager->pending() == 1);
  script.WorkObject();
  check(current->IsPlaying());
  auto independent = audio.GetPlayer(b);
  SoundPlayer::PlayStyle style;
  manager->ReserveSound(independent, style);
  script.ClearObject();
  check(!manager->pending() && !current->IsPlaying() && !current->Play());
  script.WorkObject();
  check(!independent->IsPlaying());
  auto const sprite = script.Func_ObjPrimitive_Create(DxScript::OBJ_SPRITE_2D);
  auto const prim = script.Func_ObjPrimitive_Create(DxScript::OBJ_PRIMITIVE_2D);
  auto const empty = script.CreateStringValue(L"");
  script.Func_ObjPrimitive_SetTexture(sprite, empty);
  script.Func_ObjPrimitive_SetTexture(prim, empty);
  check(manager->Row(sprite).GetTexture() == textures.catalog.missing);
  auto texture = script.GetObjectPointer(prim)->PrimPart()->GetTexture();
  check(texture != NULL && !texture->SharedData() && !script.paths());
  script.Func_ObjPrimitive_SetTexture(prim, script.CreateRealValue(0));
  check(script.paths() == 1 && script.raw() == script.CreateRealValue(0).as_string() && !script.raw().empty());
  script.Func_ObjPrimitive_SetTexture(sprite, empty);
  check(script.paths() == 1 && audio.GetPlayer(L"") == NULL);
  check(!script.Func_LoadTexture(L"") && !script.Func_LoadTextureInLoadThread(L""));
  check(!script.Func_LoadSound(L"") && !script.Func_InstallFont(L""));
  check(!script.Func_ObjSound_Load(vm, script.Func_ObjSound_Create(), L"").as_boolean());
  check(!script.Func_ObjMesh_Load(vm, script.Func_ObjMesh_Create(), L"").as_boolean());
  script.Func_PlayBGM({L"", 0, 1});
  script.Func_PlaySE(L"");
  script.Func_StopSound(L"");
  script.Func_RemoveSound(L"");
  check(!manager->pending() && !log.roots && gstd::PathProperty::GetUnique(L"").empty());
  script.ClearObject();
  independent->Delete();
  independent = NULL;
  audio.Update();
  check(std::filesystem::remove(copy));
}

void check_texture_bindings(TextureProbe& textures, gstd::FileManager& files) {
  struct Script final : game::DxScript {
    Script():game::DxScript(gstd::client_services()) {}
    auto vm() { return machine_; }
    auto paths() const { return texturePaths_.size(); }
  };
  game::Services device;
  Script script;
  device.services.textures=&textures.catalog;
  device.image.emplace([&textures](auto const& path,engine::dx::ImageRequest){return textures.AcquireCanonical(path);});
  script.connect(device);
  check(script.SetSource(std::string("let a=0;")));
  check(script.Compile());
  auto& objects = script.Objects();
  auto first = objects.AddSprite(1);
  auto second = objects.AddSprite(1);
  auto bind = [&](int id, gstd::value const& key) {
    std::array args{script.CreateRealValue(id), key};
    script.Func_ObjPrimitive_SetTexture(id, args[1]);
    return objects.Row(id).GetTexture();
  };

  auto path = std::filesystem::temp_directory_path() / ("texture_" + std::to_string(GetCurrentProcessId()) + ".bmp");
  auto bytes = engine::image::encode_bmp({4, 2, std::vector<std::uint8_t>(32, 255)});
  check(bool(bytes));
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<char const*>(bytes->data()), bytes->size());
  auto name = path.generic_wstring();
  engine::session::Config config{};
  config.headless=true;
  engine::session::EngineCore core(config,{});
  auto& ctx=core.context;
  check(bool(ctx.jobs.start({3})));
  engine::preload::Queue queue;
  auto start=[&]{
    check(bool(queue.start({std::vector<std::wstring>(16,name),{}},ctx.jobs,core.content,ctx.files,L"")));
  };
  auto wait=[&]{
    for(int i=0;i<5000&&queue.pending();++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(!queue.pending());
  };
  start();wait();
  auto ready=queue.take_ready(3);
  check(ready.size()==3&&ready[0].pixels.width==4&&ready[0].encoded==*bytes&&ready[0].keyed);
  core.content.change([]{return true;});
  check(queue.take_ready(16).empty());
  start();queue.cancel();
  check(queue.take_ready(16).empty());
  start();wait();
  core.content.close();
  check(queue.take_ready(16).empty());
  auto key = script.CreateStringValue(name);
  std::weak_ptr<directx::TextureData> weak = bind(first, key);
  check(bind(second, key) == weak.lock() && script.paths() == 1);
  check(bind(first, script.CreateStringValue(name)) == weak.lock() && script.paths() == 1);
  check(bind(first, key) == weak.lock());
  check(weak.lock()->GetWidth() == 4 && weak.lock()->GetHeight() == 2);
  check(script.Func_LoadTexture(key.as_string()));
  auto target = textures.CreateRenderTarget(L"override");
  textures.Add(name, target);
  check(bind(first, key) == weak.lock());
  script.Func_RemoveTexture(key.as_string());
  check(bind(first, key) == target->SharedData());
  textures.Release(name);
  check(bind(first, key) == weak.lock());
  auto version = textures.Version();
  objects.DeleteObject(first);
  check(textures.Version() == version && textures.IsDataExists(name));
  objects.DeleteObject(second);
  check(weak.expired() && textures.Version() > version && !textures.IsDataExists(name));

  auto id = objects.AddSprite(1);
  check(bind(id, key)->GetWidth() == 4);
  objects.Row(id).SetTextureData({});
  for (int i = 0; i < 260; ++i) {
    auto alias = L"alias_" + std::to_wstring(i);
    textures.Add(alias, target);
    check(bind(id, script.CreateStringValue(alias)) == target->SharedData() && script.paths() <= 256);
    textures.Release(alias);
  }

  // Hold the registry gate until the caller's wrapper has gone away.
  {
    gstd::Lock guard(textures.GetLock());
    auto pending = textures.CreateFromFileInLoadThread(name, true);
    check(pending->GetWidth() == 4 && !pending->IsLoad());
    textures.Clear();
  }
  files.WaitForThreadLoadComplete();
  check(textures.canceled && !textures.IsDataExists(name));
  {
    gstd::Lock guard(textures.GetLock());
    auto pending = textures.CreateFromFileInLoadThread(name);
    textures.Add(name,pending);
    textures.Release(name);
    auto revived=textures.CreateFromFileInLoadThread(name);
    check(revived->SharedData()==pending->SharedData());
    objects.Row(id).SetTexture(revived);
  }
  files.WaitForThreadLoadComplete();
  auto data = objects.Row(id).GetTexture();
  check(!textures.canceled && data->loaded() && data->asset() && data->GetHeight() == 2);
  objects.DeleteObject(id);
  data.reset();
  auto wrapper = textures.CreateFromFileInLoadThread(name);
  files.WaitForThreadLoadComplete();
  check(wrapper->IsLoad() && wrapper->asset() && wrapper->GetWidth() == 4);
  std::filesystem::remove(path);
}

void graphics_pipeline(directx::GraphicsSession& session) {
  namespace gfx=engine::graphics;
  std::array<directx::VERTEX_TLX,4> quad;
  for(unsigned i=0;i<4;++i){
    auto x=float(i%2),y=float(i/2);
    quad[i]={{x*32,y*32,0,1},0xffffffff,{x,y}};
  }
  session.cull=D3DCULL_NONE;
  session.fill=D3DFILL_SOLID;
  session.viewport={0,0,64,64};
  session.depth=false;
  auto draw=[&](directx::TextureData* data=nullptr){
    session.draw_data(D3DPT_TRIANGLESTRIP,2,quad.data(),{},data,0,false);
  };
  draw();draw();
  auto& rows=session.frame.passes.back().draws;
  check(rows.size()==1&&rows[0].instance_count==2);
  quad[0].diffuse_color=0xffff0000;
  draw();draw();
  check(rows.size()==2&&rows.back().scratch.size()==12);
  ++session.blend;
  draw();
  check(rows.size()==3);
  directx::TextureData first,second;
  draw(&first);draw(&second);
  check(rows.size()==5);
  session.binding.shader.generation=1;
  draw();draw();
  check(rows.size()==7);
  session.binding={};
  session.viewport.X=1;
  draw();
  check(session.frame.passes.size()==2);
  check(session.start());
  session.viewport={0,0,64,64};
  gfx::ScratchArena arena;
  std::span<gfx::Vertex2d const> large=arena.allocate<gfx::Vertex2d>(3000);
  check(!arena.join(large,arena.allocate<gfx::Vertex2d>(3)));
  std::vector<std::shared_ptr<directx::GpuImage>> images;
  for(int i=0;i<128;++i){
    auto item=std::make_unique<directx::GpuImage>();
    item->pixels={1,1,{1,2,3,255}};
    images.emplace_back(std::move(item));
  }
  check(session.preload(images));
  images.clear();
  session.scene(5);
  session.collect();
  check(session.images.size()==128);
  while(true){
    auto const before=session.retirement.resources;
    if(!session.drain_retired_step())break;
    check(session.retirement.resources-before<=1);
  }
  check(session.images.empty()&&session.retirement.steps>=128&&session.finish_retirements());
  check(!session.retirement.pending);

  auto a = first.asset(), b = second.asset();
  a->pixels = {1,1,{1,2,3,255}};
  b->pixels = {1,1,{4,5,6,255}};
  check(session.preload(std::array{a,b}));
  check(a->handle.generation && b->handle.generation && a->handle != b->handle);
  auto fan = [&](auto& tex) { session.draw_data(D3DPT_TRIANGLEFAN,2,quad.data(),{},&tex,0,false); };
  fan(first);
  auto& batch = session.frame.passes.back().draws;
  auto const used = a->stamp.use;
  check(batch.size()==1 && batch.back().texture==a->handle && batch.back().scratch.size()==6);
  fan(first);
  check(batch.size()==1 && batch.back().scratch.size()==12 && a->stamp.use>used);
  fan(second);
  check(batch.size()==2 && batch.back().texture==b->handle);
  ++session.blend;
  fan(second);
  check(batch.size()==3 && batch.back().scratch.size()==6);
}

void shader_file_cache() {
  struct Manager : directx::ShaderManager {
    auto programs() const -> auto const& { return programs_; }
  };
  struct Effect : directx::Shader {
    int passes() { return _Begin(); }
  };
  gstd::FileManager files;
  check(files.Initialize());
  game::context().client=gstd::client_services();
  directx::DirectGraphics graphics;
  check(graphics.Initialize(nullptr));
  Manager manager;
  check(manager.Initialize());
  auto const dir = std::filesystem::path("script_shader_test");
  check(std::filesystem::create_directory(dir));
  auto const path = dir / "cached.fx";
  auto const key = path.generic_wstring();
  std::ofstream(path) << R"(
    float4 shade() : COLOR0 { return float4(1,0,0,1); }
    technique red { pass p0 { PixelShader = compile ps_2_0 shade(); } }
  )";
  {
    Effect first;
    check(first.CreateFromFile(key));
    check(first.SetTechnique("red") && first.passes() == 1);
    check(manager.IsDataExists(key) && manager.programs().size() == 1);
  }
  check(!manager.IsDataExists(key));
  auto const original = manager.programs().at(key);
  check(std::filesystem::remove(path));
  {
    // No source remains to re-read. Exercise normalization and CPU-only reuse.
    Effect second;
    check(second.CreateFromFile(L"script_shader_test\\unused\\..\\cached.fx"));
    check(second.SetTechnique("red") && second.passes() == 1);
    check(manager.IsDataExists(key) && manager.programs().size() == 1);
    check(manager.programs().at(key) == original);
  }
  check(!manager.IsDataExists(key));
  manager.Clear();
  check(manager.programs().empty());
  check(manager.CreateFromFile(key) == nullptr);
  check(std::filesystem::remove(dir));
}

void check_async_and_render_object() {
  shader_file_cache();
  directx::Sprite2D sprite;
  sprite.SetTexture(static_cast<directx::Texture*>(nullptr), 1);
  sprite.SetTexture(static_cast<directx::Texture*>(nullptr), -1);
  sprite.SetTexture(gstd::ref_count_ptr<directx::Texture>{}, 1);
  sprite.SetTexture(gstd::ref_count_ptr<directx::Texture>{}, -1);

  gstd::FileManager files;
  check(files.Initialize());
  game::context().client=gstd::client_services();
  directx::DirectGraphics       graphics;
  directx::DirectGraphicsConfig config;
  config.SetScreenWidth(64);
  config.SetScreenHeight(64);
  graphics.session.device.prefer_warp = true;
  check(graphics.Initialize(nullptr, config));
  graphics_pipeline(graphics.session);
  std::shared_ptr<directx::TextureData> survivor;
  {
    TextureProbe textures;
    check(textures.Initialize());
    sound_bridge(files,textures);
    check_texture_bindings(textures, files);
    auto old = textures.CreateRenderTarget(L"reuse");
    auto image = old->asset();
    check(graphics.session.resolve(image).generation);
    textures.ReleaseDxResource();
    check(!image->handle.generation && !image->rt.generation);
    textures.RestoreDxResource();
    check(image->handle.generation && image->rt.generation);
    textures.Clear();
    check(!textures.IsDataExists(L"reuse"));
    survivor = textures.CreateRenderTarget(L"reuse")->SharedData();
    old = nullptr;
    check(survivor == textures.GetTextureData(L"reuse"));
  }
  check(survivor->GetWidth() == 128 && survivor->asset());
  survivor.reset();
  directx::TextureManager textures;
  check(textures.Initialize());
  auto missing = textures.CreateFromFileInLoadThread(L"__missing_async_texture__.png", false);
  check(missing != NULL);
  files.WaitForThreadLoadComplete();
  check(missing->IsLoad() && !missing->asset());
  auto missing_info = textures.CreateFromFileInLoadThread(L"__missing_async_info__.png", true);
  check(missing_info != NULL && missing_info->IsLoad() && !missing_info->asset());
  std::array<directx::VERTEX_TLX, 4> quad{};
  graphics.session.draw(D3DPT_TRIANGLESTRIP, 2, quad.data(), {}, missing.GetPointer(), 0, true);
  graphics.session.draw(D3DPT_TRIANGLESTRIP, 2, quad.data(), {}, missing_info.GetPointer(), 0, true);
  graphics.session.flush();
  graphics.session.collect();
  while (graphics.session.drain_retired_step()) {}
}

void session_test_script_and_fps() {
  engine::session::Config cfg{};
  cfg.headless = true;
  engine::session::EngineCore core(cfg, {});
  check(core.context.jobs.start({1}).has_value());
  gstd::script_engine::Installation install{core.runtime};
  gstd::FileManager files;
  check(files.Initialize());
  game::context().client=gstd::client_services();
  struct Gate {
    std::atomic<bool> entered{}, release{};
    bool              main_ran{}, final_ran{};
  };
  struct ProbeScript final : game::ManagedScript {
    Gate& gate;
    ProbeScript(Gate& g, int type) : game::ManagedScript(gstd::client_services()), gate(g) {
      typeScript_ = type;
      add_function("ProbeEnter", [](gstd::script_machine* m, int, gstd::value const*) {
        auto& target = static_cast<ProbeScript*>(m->data)->gate;
        target.entered.store(true, std::memory_order_release);
        target.entered.notify_all();
        target.release.wait(false, std::memory_order_acquire);
        return gstd::value{};
      }, 0);
      add_function("ProbeMain", [](gstd::script_machine* m, int, gstd::value const*) {
        static_cast<ProbeScript*>(m->data)->gate.main_ran = true;
        return gstd::value{};
      }, 0);
      add_function("ProbeFinal", [](gstd::script_machine* m, int, gstd::value const*) {
        static_cast<ProbeScript*>(m->data)->gate.final_ran = true;
        return gstd::value{};
      }, 0);
    }
  };
  struct ProbeMgr final : game::ScriptManager {
    std::shared_ptr<game::ManagedScript> Create(int) { return {}; }
  } mgr;
  auto path = std::filesystem::temp_directory_path() / (L"dnh_bg_close_" + std::to_wstring(GetCurrentProcessId()) + L".dnh");
  struct Cleanup {
    std::filesystem::path p;
    ~Cleanup() { std::error_code ec; std::filesystem::remove(p, ec); }
  } rm{path};
  auto run_case = [&](char const* src, int type, auto&& on_pause, double expected) {
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(h != INVALID_HANDLE_VALUE);
    DWORD written = 0;
    std::string_view sv(src);
    check(::WriteFile(h, sv.data(), static_cast<DWORD>(sv.size()), &written, nullptr) != 0 && written == sv.size());
    ::CloseHandle(h);
    Gate gate;
    std::shared_ptr<ProbeScript> script = std::make_unique<ProbeScript>(gate, type);
    script->SetScriptManager(&mgr);
    auto id = mgr.LoadScript(path.wstring(), script);
    check(id >= 0 && !script->IsError());
    std::jthread worker([&] { mgr.StartScript(id); });
    gate.entered.wait(false, std::memory_order_acquire);
    check(on_pause(id, script));
    mgr.Work();
    gate.release.store(true, std::memory_order_release);
    gate.release.notify_all();
    worker.join();
    check(mgr.IsCloseScript(id) && mgr.GetScriptResult(id).as_real() == expected);
    mgr.Work();
    check(!gate.main_ran && gate.final_ran && mgr.GetScript(id) == NULL
          && mgr.IsCloseScript(id) && mgr.GetScriptResult(id).as_real() == expected);
  };
  run_case(
    "@Initialize{SetScriptResult(42);CloseScript(GetOwnScriptID());ProbeEnter();}"
    "@MainLoop{ProbeMain();SetScriptResult(99);yield;}@Finalize{ProbeFinal();}",
    7,
    [&](auto id, auto const& script) {
      return mgr.GetScript(id) == script && mgr.IsCloseScript(id) && mgr.GetScriptResult(id).as_real() == 42.0;
    },
    42.0
  );
  run_case(
    "@Initialize{SetScriptResult(77);ProbeEnter();}@MainLoop{ProbeMain();yield;}@Finalize{ProbeFinal();}",
    9,
    [&](auto id, auto const&) {
      mgr.CloseScriptOnType(9);
      return mgr.IsCloseScript(id) && mgr.GetScriptResult(id).as_real() == 77.0;
    },
    77.0
  );
  gstd::StaticFpsController fps;
  fps.SetSkipRate(-1);
  fps.SetFps(0);
  fps.BeginFrame();
  check(!fps.IsSkip());
  fps.EndFrame(0, false, false);
}
}  // namespace

int main() {
  check_async_and_render_object();
  session_test_script_and_fps();
}
