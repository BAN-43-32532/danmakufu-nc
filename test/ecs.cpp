import dnc.app;
import dnc.engine.platform.desktop;
import dnc.engine.core.utility;
import dnc.engine.core.config;
import dnc.engine.core.runtime;
import dnc.engine.session.vfs_host;
import dnc.engine.session.render_session;
import dnc.engine.session.input;
import dnc.engine.audio.sound;
import std;
import dnc.engine.core.directory;
import dnc.engine.core.type;
import dnc.test.fixture;
import dnc.engine.session;
import dnc.engine.asset.image;
import dnc.engine.session.preload;
import dnc.engine.sim.ecs;
import dnc.engine.stg.game;
import dnc.engine.script.vm;
import dnc.engine.asset.unicode;
import dnc.engine.core.math;
using engine::config::Configuration;
using engine::platform::desktop::output;
using engine::utility::PathProperty;
namespace chrono    = std::chrono;
namespace rt        = engine::runtime;
namespace gfx       = engine::graphics;
namespace game      = engine::stg::game;
namespace collision = engine::collision;
using DxSoundObject = engine::dx::Sound;
using game::DxScript;
using game::DxScriptObjectManager;

namespace {
void check(bool ok, std::source_location loc = std::source_location::current()) {
  if (!ok) {
    output(std::format("ecs failed at {}\n", loc.line()));
    std::terminate();
  }
}

auto inline_text_bridge(Application& app) -> void {
  auto const classic                = app.dialect.semantics.typed_int64;
  app.dialect.semantics.typed_int64 = true;
  engine::dx::Text label;
  label.device = &app.api;
  label.set_font_type("Segoe UI");
  label.set_max_width(0);
  label.set_max_height(0);
  label.set_text("[f sz=14][f bc=(255,255,0) tc=(255,255,0)]A[f reset]B");
  label.measure();
  check(!label.b_change_ && label.obj_render_.sprites.size() == 2);
  auto const& first = label.obj_render_.sprites.front();
  check(first.top == 0xffffff00u && first.bottom == first.top && label.obj_render_.sprites.back().top == 0xffffffffu);
  label.set_font_bold(true);
  check(label.b_change_);
  label.measure();
  check(!label.b_change_ && label.text_info_.lines.at(0).marks.front().font.weight == 700);
  label.set_syntactic_analysis(false);
  check(label.b_change_);
  label.measure();
  check(!label.b_change_ && label.obj_render_.sprites.size() > 2);
  app.dialect.semantics.typed_int64 = classic;
}

void sound_bridge(Application& app) {
  auto& files      = app.files;
  auto& textures   = app.textures;
  auto& device     = app.api;
  auto  player_for = [&](auto const& name) { return device.sound(name, false); };

  struct Manager final: DxScriptObjectManager {
    auto pending() const { return map_reserved_sound_.size(); }
  };

  struct Script final: DxScript {
    Script(): DxScript(game::context().client) {}

    auto& vm() { return *machine_; }

    auto paths() const { return texture_paths_.size(); }

    auto raw() const { return texture_paths_.at(U"").raw; }

    auto clear() { clear_resources(); }
  };

  struct Log {
    std::atomic<unsigned> roots{}, archive_errors{};
  } log;

  auto& sink = app.core.context.log;
  auto  log_file =
    std::filesystem::temp_directory_path() / ("dnc_adapters_" + std::to_string(test_files::process_id()) + ".log");
  check(sink.open(log_file).has_value());
  journal.sink        = &sink;
  auto       listener = sink.add_sink([&](engine::log::Record const& event) {
    auto const& text = event.message;
    if (text.contains("[/]")) ++log.roots;
    if (text.contains("packed.wav") && text.contains("invalid_stream") && !text.contains(":/")) ++log.archive_errors;
  });
  auto const file     = std::filesystem::path(__FILE__).parent_path() / "packed.wav";
  check(!mount(files, engine::io::utf8_path(file.native())) && sink.flush() && log.archive_errors == 1);
  auto const copy =
    std::filesystem::temp_directory_path() / ("bridge_" + std::to_string(test_files::process_id()) + ".wav");
  check(std::filesystem::copy_file(file, copy, std::filesystem::copy_options::overwrite_existing));
  auto const a = engine::io::utf8_path(file.generic_wstring()), b = engine::io::utf8_path(copy.generic_wstring());
  {
    DxSoundObject survivor;
    survivor.device = &device;
    {
      DxSoundObject first;
      first.device = &device;
      check(first.load(a));
      check(first.play());
      check(
        survivor.load(a) && first.get_player() == survivor.get_player() && survivor.get_player()->is_voice_playing()
      );
    }
    auto old = survivor.get_player();
    check(!old->is_voice_playing());
    check(survivor.play() && old->is_voice_playing());
    check(old->mark_for_deletion() && old->is_voice_playing());
    auto fresh = player_for(a);
    check(fresh != nullptr && fresh != old && fresh->start_voice_playback());
    check(old->is_voice_playing() && fresh->is_voice_playing());
    check(fresh->mark_for_deletion() && !fresh->is_voice_playing() && old->is_voice_playing());
  }
  {
    auto first = player_for(a), second = player_for(b);
    {
      DxSoundObject obj;
      obj.device = &device;
      check(obj.load(a));
      check(obj.play());
      check(obj.load(b) && first->is_voice_playing());
      check(obj.play());
      check(second->is_voice_playing());
    }
    check(first->is_voice_playing() && !second->is_voice_playing());
    DxSoundObject other;
    other.device = &device;
    check(other.load(a) && !other.load("") && other.get_player() == nullptr && first->is_voice_playing());
    first->mark_for_deletion();
  }
  std::shared_ptr<Manager> manager = std::make_unique<Manager>();
  Script                   script;
  manager->device = &device;
  script.connect(device);
  script.set_object_manager(manager);
  check(script.set_source(std::string("let a=0;")));
  check(script.compile_source_unit());
  auto&      vm = script.vm();
  auto const id = script.Func_ObjSound_Create();
  check(script.Func_ObjSound_Load(vm, id, a).as_boolean());
  auto retained = script.get_object(id);
  auto player   = player_for(a);
  script.Func_ObjSound_Play(id);
  check(manager->pending() == 1);
  script.delete_object(id);
  check(!manager->pending());
  script.work_object();
  check(!player->is_voice_playing() && player->start_voice_playback());
  check(player->stop_voice_playback());
  for (int mode: {0, 1, 2}) {
    auto owner = std::make_unique<Script>();
    owner->connect(device);
    owner->set_object_manager(manager);
    check(owner->Func_LoadSound(a));
    auto cached = player_for(a);
    check(cached && cached->start_voice_playback());
    owner->Func_PlayBGM({a, 0, 1});
    check(manager->pending() == 1);
    if (mode == 0) owner->Func_RemoveSound(a);
    else if (mode == 1) owner->clear();
    else owner.reset();
    check(!manager->pending());
    script.work_object();
    check(!cached->is_voice_playing());
    std::weak_ptr<rt::SoundPlayerState> removed{cached};
    cached.reset();
    app.update_audio();
    check(removed.expired());
  }
  auto const live = script.Func_ObjSound_Create();
  check(script.Func_ObjSound_Load(vm, live, a).as_boolean());
  auto hold    = script.get_object(live);
  auto current = player_for(a);
  script.Func_ObjSound_Play(live);
  manager->delete_reserved_sound(nullptr);
  manager->delete_reserved_sound(player);
  check(manager->pending() == 1);
  script.work_object();
  check(current->is_voice_playing());
  auto                            independent = player_for(b);
  rt::SoundPlayerState::PlayStyle style;
  manager->reserve_sound(independent, style);
  script.clear_object();
  check(!manager->pending() && !current->is_voice_playing());
  check(current->start_voice_playback() && current->stop_voice_playback());
  script.work_object();
  check(!independent->is_voice_playing());
  auto const classic                = app.dialect.semantics.typed_int64;
  app.dialect.semantics.typed_int64 = true;
  auto const first_id               = script.Func_ObjSound_Create();
  auto const second_id              = script.Func_ObjSound_Create();
  check(
    script.Func_LoadSound(a)
    && script.Func_ObjSound_Load(vm, first_id, a).as_boolean()
    && script.Func_ObjSound_Load(vm, second_id, a).as_boolean()
  );
  script.Func_PlaySE(a);
  script.Func_ObjSound_Play(first_id);
  script.Func_ObjSound_Play(second_id);
  check(manager->pending() == 1);
  script.work_object();
  check(!script.Func_ObjSound_IsPlaying(vm, first_id).as_boolean());
  script.Func_ObjSound_Stop(first_id);
  check(!script.Func_ObjSound_IsPlaying(vm, first_id).as_boolean());
  check(script.Func_ObjSound_IsPlaying(vm, second_id).as_boolean());
  script.Func_RemoveSound(a);
  script.clear_object();
  app.dialect.semantics.typed_int64 = classic;
  auto const sprite                 = script.Func_ObjPrimitive_Create(DxScript::OBJ_SPRITE_2D);
  auto const prim                   = script.Func_ObjPrimitive_Create(DxScript::OBJ_PRIMITIVE_2D);
  auto const empty                  = script.create_string_value(L"");
  script.Func_ObjPrimitive_SetTexture(sprite, empty);
  script.Func_ObjPrimitive_SetTexture(prim, empty);
  check(manager->sprite_row(sprite).get_texture() == textures.missing);
  auto texture = script.get_object_pointer(prim)->prim_part()->get_texture();
  check(texture != nullptr && !texture->shared_data() && !script.paths());
  script.Func_ObjPrimitive_SetTexture(prim, script.create_real_value(0));
  check(
    script.paths() == 1
    && script.raw() == engine::io::utf8_path(script.create_real_value(0).as_string())
    && !script.raw().empty()
  );
  script.Func_ObjPrimitive_SetTexture(sprite, empty);
  check(script.paths() == 1 && player_for("") == nullptr);
  check(!script.Func_LoadTexture("") && !script.Func_LoadTextureInLoadThread(""));
  check(!script.Func_LoadSound("") && !script.Func_InstallFont(""));
  check(!script.Func_ObjSound_Load(vm, script.Func_ObjSound_Create(), "").as_boolean());
  check(!script.Func_ObjMesh_Load(vm, script.Func_ObjMesh_Create(), "").as_boolean());
  script.Func_PlayBGM({"", 0, 1});
  script.Func_PlaySE("");
  script.Func_StopSound("");
  script.Func_RemoveSound("");
  check(!manager->pending() && !log.roots && PathProperty::get_unique("").empty());
  script.clear_object();
  independent->mark_for_deletion();
  independent = nullptr;
  app.update_audio();
  check(static_cast<bool>(sink.flush()));
  sink.remove_sink(listener);
  journal.sink = nullptr;
  sink.close();
  check(std::filesystem::remove(log_file));
  check(!log.roots);
  check(std::filesystem::remove(copy));
}

void check_texture_bindings(Application& app) {
  struct Script final: game::DxScript {
    Script(): game::DxScript(game::context().client) {}

    auto vm() { return machine_; }

    auto paths() const { return texture_paths_.size(); }
  };

  auto&  device   = app.api;
  auto&  textures = app.textures;
  auto&  files    = app.files;
  Script script;
  script.connect(device);
  check(script.set_source(std::string("let a=0;")));
  check(script.compile_source_unit());
  auto& objects = script.object_table();
  auto  first   = objects.insert_sprite(1);
  auto  second  = objects.insert_sprite(1);
  auto  bind    = [&](int id, engine::script::ScriptValue const& key) {
    std::array args{script.create_real_value(id), key};
    script.Func_ObjPrimitive_SetTexture(id, args[1]);
    return objects.sprite_row(id).get_texture();
  };

  auto path = std::filesystem::temp_directory_path() / ("texture_" + std::to_string(test_files::process_id()) + ".bmp");
  auto bytes = engine::image::encode_bmp({4, 2, std::vector<std::uint8_t>(32, 255)});
  check(static_cast<bool>(bytes));
  test_files::write(path, std::as_bytes(std::span(*bytes)));
  auto                               name = path.generic_wstring();
  std::vector<std::filesystem::path> preload_paths{path};
  for (int i = 1; i < 4; ++i) {
    auto copy = std::filesystem::temp_directory_path() / std::format("texture_{}_{}.bmp", test_files::process_id(), i);
    test_files::write(copy, std::as_bytes(std::span(*bytes)));
    preload_paths.push_back(std::move(copy));
  }
  std::vector<std::string> preload_names;
  for (auto const& item: preload_paths) preload_names.push_back(engine::io::utf8_path(item.generic_wstring()));
  engine::session::Config config{};
  config.headless = true;
  engine::session::EngineCore core(config, {});
  auto&                       ctx = core.context;
  check(static_cast<bool>(ctx.jobs.start({3})));
  engine::preload::Queue queue;
  auto                   start = [&](std::vector<std::string> paths) {
    check(static_cast<bool>(queue.start({std::move(paths), {}}, ctx.jobs, core.content, ctx.files, "")));
  };
  auto wait = [&] {
    for (int i = 0; i < 5000 && queue.pending(); ++i) std::this_thread::sleep_for(chrono::milliseconds{1});
    check(!queue.pending());
  };
  start(std::vector<std::string>(16, engine::io::utf8_path(name)));
  wait();
  auto dedup = queue.take_ready(3);
  check(dedup.size() == 1 && dedup[0].pixels.width == 4 && dedup[0].encoded == *bytes && dedup[0].keyed);
  start(preload_names);
  wait();
  auto ready = queue.take_ready(3);
  check(ready.size() == 3 && ready[0].pixels.width == 4 && ready[0].encoded == *bytes && ready[0].keyed);
  core.content.change([] { return true; });
  check(queue.take_ready(16).empty());
  start(preload_names);
  queue.cancel();
  check(queue.take_ready(16).empty());
  start(preload_names);
  wait();
  core.content.close();
  check(queue.take_ready(16).empty());
  for (auto const& item: std::span{preload_paths}.subspan(1)) std::filesystem::remove(item);
  auto                            key  = script.create_string_value(name);
  std::weak_ptr<rt::TextureEntry> weak = bind(first, key);
  check(bind(second, key) == weak.lock() && script.paths() == 1);
  check(bind(first, script.create_string_value(name)) == weak.lock() && script.paths() == 1);
  check(bind(first, key) == weak.lock());
  check(weak.lock()->get_width() == 4 && weak.lock()->get_height() == 2);
  check(script.Func_LoadTexture(engine::io::utf8_path(key.as_string())));
  auto target = app.image("override", engine::dx::ImageRequest::target);
  textures.add(engine::io::utf8_path(name), target);
  check(bind(first, key) == weak.lock());
  script.Func_RemoveTexture(engine::io::utf8_path(key.as_string()));
  check(bind(first, key) == target);
  textures.release(engine::io::utf8_path(name));
  check(bind(first, key) == weak.lock());
  auto version = textures.version();
  objects.delete_object(first);
  check(textures.version() == version && textures.find(engine::io::utf8_path(name)));
  objects.delete_object(second);
  check(weak.expired() && textures.version() > version && !textures.find(engine::io::utf8_path(name)));

  auto id = objects.insert_sprite(1);
  check(bind(id, key)->get_width() == 4);
  objects.sprite_row(id).set_texture_data({});
  for (int i = 0; i < 260; ++i) {
    auto alias = L"alias_" + std::to_wstring(i);
    textures.add(engine::io::utf8_path(alias), target);
    check(bind(id, script.create_string_value(alias)) == target && script.paths() <= 256);
    textures.release(engine::io::utf8_path(alias));
  }

  // Hold the registry gate until the caller's wrapper has gone away.
  auto block = [&](auto test) {
    std::atomic<bool> entered{}, release{};
    check(static_cast<bool>(app.core.context.jobs.post_loading([&] {
      entered = true;
      entered.notify_one();
      release.wait(false);
    })));
    entered.wait(false);
    test();
    release = true;
    release.notify_one();
    files.wait();
  };
  constexpr auto background = engine::dx::ImageRequest::background;
  rt::TextureRef pending;
  block([&] {
    auto [data, fresh] = textures.request(engine::io::utf8_path(name));
    check(fresh && textures.probe(data, app.read(data->name, true)));
    check(data->get_width() == 4 && !data->loaded());
    pending = data;
    check(files.post(&textures, engine::Callback<void()>{[&] {
      if (!pending->loaded()) std::terminate();
    }}));
    textures.clear();
  });
  check(pending->loaded() && !pending->asset() && !textures.find(engine::io::utf8_path(name)));
  pending.reset();
  block([&] {
    auto held = app.image(engine::io::utf8_path(name), background);
    textures.add(engine::io::utf8_path(name), held);
    textures.release(engine::io::utf8_path(name));
    auto revived = app.image(engine::io::utf8_path(name), background);
    check(revived == held);
    objects.sprite_row(id).set_texture_data(revived);
  });
  auto data = objects.sprite_row(id).get_texture();
  check(data && data->loaded() && data->asset() && data->get_height() == 2);
  objects.delete_object(id);
  data.reset();
  auto wrapper = app.image(engine::io::utf8_path(name), background);
  files.wait();
  check(wrapper && wrapper->loaded() && wrapper->asset() && wrapper->get_width() == 4);
  std::filesystem::remove(path);
}

void graphics_pipeline(rt::GraphicsHost& session) {
  namespace gfx = engine::graphics;
  std::array<engine::session::TransformedVertex, 4> quad;
  for (unsigned i = 0; i < 4; ++i) {
    auto x = static_cast<float>(i % 2), y = static_cast<float>(i / 2);
    quad[i] = {
      {x * 32, y * 32, 0, 1},
      0xffffffff, {x, y}
    };
  }
  session.cull     = 1;
  session.fill     = 3;
  session.viewport = {0, 0, 64, 64};
  session.depth    = false;
  auto draw        = [&](rt::TextureEntry* data = nullptr) {
    session.submit_draw(
      {engine::session::Primitive::triangle_strip, 2, quad.data(), {}, 0, false, false}, data, [](auto const&) {}
    );
  };
  draw();
  draw();
  auto& rows = session.frame.passes.back().draws;
  check(rows.size() == 1 && rows[0].instance_count == 2);
  quad[0].diffuse_color = 0xffff0000;
  draw();
  draw();
  check(rows.size() == 2 && rows.back().scratch.size() == 12);
  ++session.blend;
  draw();
  check(rows.size() == 3);
  rt::TextureEntry first, second;
  draw(&first);
  draw(&second);
  check(rows.size() == 5);
  for (auto const& row: std::span{rows}.last(2))
    check(row.primitive == gfx::topology::triangle_strip && row.stream().size() == 4);
  session.binding.shader.generation = 1;
  draw();
  draw();
  check(rows.size() == 7);
  session.binding    = {};
  session.viewport.x = 1;
  draw();
  check(session.frame.passes.size() == 2);
  check(session.start());
  session.viewport = {0, 0, 64, 64};
  gfx::ScratchArena              arena;
  std::span<gfx::Vertex2d const> large = arena.allocate<gfx::Vertex2d>(3000);
  check(!arena.join(large, arena.allocate<gfx::Vertex2d>(3)));
  std::vector<std::shared_ptr<engine::preload::GpuImage>> images;
  for (int i = 0; i < 128; ++i) {
    auto item    = std::make_unique<engine::preload::GpuImage>();
    item->pixels = {
      1, 1, {1, 2, 3, 255}
    };
    images.emplace_back(std::move(item));
  }
  check(session.preload(images));
  images.clear();
  session.scene(5);
  session.collect();
  check(session.images.size() == 128);
  while (true) {
    auto const before = session.retirement.resources;
    if (!session.drain_retired_step()) break;
    check(session.retirement.resources - before <= 1);
  }
  check(session.images.empty() && session.retirement.steps >= 128 && session.finish_retirements());
  check(!session.retirement.pending);

  auto a = first.asset(), b = second.asset();
  a->pixels = {
    1, 1, {1, 2, 3, 255}
  };
  b->pixels = {
    1, 1, {4, 5, 6, 255}
  };
  check(session.preload(std::array{a, b}));
  check(a->handle.generation && b->handle.generation && a->handle != b->handle);
  auto fan = [&](auto& tex) {
    session.submit_draw(
      {engine::session::Primitive::triangle_fan, 2, quad.data(), {}, 0, false, false}, &tex, [](auto const&) {}
    );
  };
  fan(first);
  auto&      batch = session.frame.passes.back().draws;
  auto const used  = a->stamp.use;
  check(batch.size() == 1 && batch.back().texture == a->handle && batch.back().scratch.size() == 6);
  fan(first);
  check(batch.size() == 1 && batch.back().scratch.size() == 12 && a->stamp.use > used);
  fan(second);
  check(batch.size() == 2 && batch.back().texture == b->handle);
  ++session.blend;
  fan(second);
  check(batch.size() == 3 && batch.back().scratch.size() == 6);
}

void shader_file_cache(Application& app) {
  auto&      registry = app.programs;
  auto const dir      = std::filesystem::path("script_shader_test");
  check(std::filesystem::create_directory(dir));
  auto const path = dir / "cached.fx";
  auto const key  = engine::io::utf8_path(path.generic_wstring());
  test_files::write(path, R"(
    float4 shade() : COLOR0 { return float4(1,0,0,1); }
    technique red { pass p0 { PixelShader = compile ps_2_0 shade(); } }
  )");
  auto verify = [&](auto path_name) {
    engine::dx::Shader shader;
    shader.device = &app.api;
    check(shader.create_from_file(path_name));
    shader.set_technique("red");
    check(
      shader.effect
      && shader.effect->program.techniques.size() == 1
      && shader.effect->program.techniques.front().passes.size() == 1
    );
    check(registry.size() == 1);
  };
  verify(key);
  auto id       = PathProperty::get_unique(key);
  auto original = registry.at(id);
  check(original && std::filesystem::remove(path));
  app.effects.clear();
  verify("script_shader_test\\unused\\..\\cached.fx");
  check(registry.at(id) == original);
  app.effects.clear();
  registry.clear();
  check(registry.empty() && !app.shader(key));
  check(std::filesystem::remove(dir));
}

void check_async_and_render_object() {
  engine::session::Config cfg{};
  cfg.headless = true;
  engine::session::EngineCore core(cfg, {});
  check(static_cast<bool>(core.context.jobs.start({1})));
  engine::script::CompiledScript::Installation install{core.runtime};
  Configuration                                config(engine::io::utf8_path(PathProperty::get_module_directory()));
  rt::TextureRef                               survivor;
  {
    Application app(core, config);
    app.headless   = true;
    auto& graphics = app.graphics;
    graphics.bind(core.output);
    graphics.device.prefer_warp = true;
    check(graphics.open(nullptr, {64, 64}, {64, 64}));
    app.files.bind(core.context.jobs, core.context.files, &core.content);
    auto& textures = app.textures;
    app.files.subscribe(&textures);
    check(app.start_audio());
    app.connect();
    shader_file_cache(app);
    graphics_pipeline(graphics);
    inline_text_bridge(app);
    sound_bridge(app);
    check_texture_bindings(app);
    constexpr auto background = engine::dx::ImageRequest::background;
    auto           old        = app.image("reuse", engine::dx::ImageRequest::target);
    auto           image      = old->asset();
    check(graphics.resolve(image).generation);
    textures.invalidate();
    check(!image->handle.generation && !image->rt.generation);
    check(textures.restore(graphics));
    check(image->handle.generation && image->rt.generation);
    textures.clear();
    check(!textures.find("reuse"));
    survivor = app.image("reuse", engine::dx::ImageRequest::target);
    old.reset();
    check(survivor == textures.find("reuse"));
    auto missing = app.image("__missing_async_texture__.png", background);
    check(static_cast<bool>(missing));
    app.files.wait();
    check(missing->loaded() && !missing->asset());
    auto [missing_info, fresh] = textures.request("__missing_async_info__.png");
    check(fresh && !textures.probe(missing_info, app.read(missing_info->name, true)));
    // A failed header probe leaves its reservation with the caller.
    check(!missing_info->loaded());
    textures.cancel(missing_info);
    check(missing_info->loaded() && !missing_info->asset());
    std::array<engine::session::TransformedVertex, 4> quad{};
    for (auto* tex: {missing.get(), missing_info.get()})
      graphics.submit_draw(
        {engine::session::Primitive::triangle_strip, 2, quad.data(), {}, 0, true, false}, tex, [](auto const&) {}
      );
    graphics.flush();
    graphics.collect();
    while (graphics.drain_retired_step()) {}
    app.files.shutdown();
  }
  check(survivor->get_width() == 128 && survivor->asset());
}

void session_test_script_and_fps() {
  engine::session::Config cfg{};
  cfg.headless = true;
  engine::session::EngineCore core(cfg, {});
  check(core.context.jobs.start({1}).has_value());
  engine::script::CompiledScript::Installation install{core.runtime};
  rt::VfsHost                                  files;
  files.bind(core.context.jobs, core.context.files, nullptr);
  game::Services device;
  device.client = client_services(files);
  game::SessionScope scope(device);

  struct Gate {
    std::atomic<bool> entered{}, release{};
    bool              main_ran{}, final_ran{};
  };

  struct ProbeScript final: game::ManagedScript {
    Gate& gate;

    ProbeScript(Gate& g, int type): game::ManagedScript(game::context().client), gate(g) {
      type_script_ = type;
      add_function("ProbeEnter", [](engine::script::VirtualMachine* m, int, engine::script::ScriptValue const*) {
        auto& target = static_cast<ProbeScript*>(m->data)->gate;
        target.entered.store(true, std::memory_order_release);
        target.entered.notify_all();
        target.release.wait(false, std::memory_order_acquire);
        return engine::script::ScriptValue{};
      }, 0);
      add_function("ProbeMain", [](engine::script::VirtualMachine* m, int, engine::script::ScriptValue const*) {
        static_cast<ProbeScript*>(m->data)->gate.main_ran = true;
        return engine::script::ScriptValue{};
      }, 0);
      add_function("ProbeFinal", [](engine::script::VirtualMachine* m, int, engine::script::ScriptValue const*) {
        static_cast<ProbeScript*>(m->data)->gate.final_ran = true;
        return engine::script::ScriptValue{};
      }, 0);
    }
  };

  struct ProbeMgr final: game::ScriptManager {
    std::shared_ptr<game::ManagedScript> make_script(int) { return {}; }
  } mgr;

  auto path =
    std::filesystem::temp_directory_path() / (L"dnc_bg_close_" + std::to_wstring(test_files::process_id()) + L".dnh");

  struct Cleanup {
    std::filesystem::path p;

    ~Cleanup() {
      std::error_code ec;
      std::filesystem::remove(p, ec);
    }
  } rm{path};

  auto run_case = [&](char const* src, int type, auto&& on_pause, double expected) {
    test_files::write(path, std::string_view(src));
    Gate                         gate;
    std::shared_ptr<ProbeScript> script = std::make_unique<ProbeScript>(gate, type);
    script->set_script_manager(&mgr);
    auto id = mgr.load_script_file(path.wstring(), script);
    check(id >= 0 && !script->is_error());
    std::jthread worker([&] { mgr.start_loaded_script(id); });
    gate.entered.wait(false, std::memory_order_acquire);
    check(on_pause(id, script));
    mgr.run_all();
    gate.release.store(true, std::memory_order_release);
    gate.release.notify_all();
    worker.join();
    check(mgr.is_close_script(id) && mgr.get_script_result(id).as_real() == expected);
    mgr.run_all();
    check(
      !gate.main_ran
      && gate.final_ran
      && mgr.get_script(id) == nullptr
      && mgr.is_close_script(id)
      && mgr.get_script_result(id).as_real() == expected
    );
  };
  run_case(
    "@Initialize{SetScriptResult(42);CloseScript(GetOwnScriptID());ProbeEnter();}"
    "@MainLoop{ProbeMain();SetScriptResult(99);yield;}@Finalize{ProbeFinal();}",
    7,
    [&](auto id, auto const& script) {
    return mgr.get_script(id) == script && mgr.is_close_script(id) && mgr.get_script_result(id).as_real() == 42.0;
  },
    42.0
  );
  run_case(
    "@Initialize{SetScriptResult(77);ProbeEnter();}@MainLoop{ProbeMain();yield;}@Finalize{ProbeFinal();}",
    9,
    [&](auto id, auto const&) {
    mgr.close_script_on_type(9);
    return mgr.is_close_script(id) && mgr.get_script_result(id).as_real() == 77.0;
  },
    77.0
  );
  rt::FrameControl fps;
  fps.rate = -1;
  fps.fps  = 0;
  check(fps.begin({.limit = 0}));
  fps.end(chrono::nanoseconds{}, false, false, false, [] {});
}
}  // namespace

int main() {
  check_async_and_render_object();
  session_test_script_and_fps();
}
