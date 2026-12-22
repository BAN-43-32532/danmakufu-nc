import std;
import dnc.engine.runtime.dx;
import dnc.engine.jobs;
import dnc.engine.callback;
import dnc.engine.runtime.vfs_host;
import dnc.engine.runtime.script_host;
import dnc.engine.platform.order;
import dnc.engine.runtime.manager;
import dnc.engine.runtime.objects;
import dnc.engine.stg.information;
import dnc.engine.stg.system;
import dnc.engine.stg.game;
import dnc.engine.stg.metadata;
import dnc.engine.stg.records;
import dnc.engine.stg.library;
import dnc.engine.runtime.mesh_host;
import dnc.engine.runtime.text_host;
import dnc.engine.core.types;
import dnc.engine.runtime.graphics;
import dnc.engine.render_session;
import dnc.engine.runtime.input;
import dnc.engine.runtime.sound;
import dnc.engine.runtime.texture;
import dnc.engine.runtime.host;
import dnc.engine.audio;
import dnc.engine.preload;
import dnc.engine.render_types;
import dnc.engine.geometry;
import dnc.engine.scene;
import dnc.engine.world;
import dnc.engine.script.vm;
import dnc.engine.script.file;
import dnc.engine.script.dx_objects;
import dnc.engine.script.dx_bindings;
import dnc.engine.script.stg_control_bindings;
import dnc.engine.script.stg_package_bindings;
import dnc.engine.script.stg_stage_bindings;
import dnc.engine.stg.controller;
import dnc.engine.stg.session;
import dnc.engine.collision;
import dnc.engine.file;
import dnc.engine.core.record;
import dnc.engine.core.utility;
import dnc.engine.config;
import dnc.engine.unicode;
import dnc.engine.vfs;
import dnc.engine.graphics;
import dnc.engine.script;
import dnc.engine.script.host;
import dnc.engine.script.client;
import dnc.engine.core.runtime;
import dnc.engine.session.render_objects;
import dnc.engine.math;
import dnc.engine.text.layout;
import dnc.engine.mesh.elfreina;
import dnc.engine.shader;
import dnc.engine.shader.state;

namespace {
void check(bool ok, std::source_location at = std::source_location::current()) {
  if (!ok) {
    std::println("Component failure at {}", at.line());
    std::exit(1);
  }
}

namespace fixture_dx {
using namespace engine;
using namespace engine::script;
using namespace engine::runtime;
using namespace engine::session;

struct ShaderProbe {
  int depth{};

  void Begin() { ++depth; }

  void End() { --depth; }
};

using Effect = std::shared_ptr<ShaderProbe>;

struct Object: DxObjectState, DxRenderState {
  std::uint32_t color{};

  void SetX(double x) { position_.x = number<float>(x); }

  void SetY(double y) { position_.y = number<float>(y); }

  void SetZ(double z) { position_.z = number<float>(z); }

  void SetColor(int r, int g, int b) { color = replace_rgb(color, r, g, b); }

  void SetAlpha(int a) { color = replace_alpha(color, a); }
};

using Ref = std::shared_ptr<Object>;

struct Table: DxObjectTable<Ref, TextureRef, Effect> {
  Table(): DxObjectTable(8) {}

  auto BodyColor(world::Slot slot) -> auto& { return draw_data(slot).color[slot.row]; }

  void BodyAlpha(world::Slot slot, int a) { BodyColor(slot) = set_color_a(BodyColor(slot), a); }

  bool Body(unsigned id) { return Resolve(id).body(); }

  unsigned Index(unsigned id) { return Resolve(id).row; }

  auto& DrawData(unsigned id) { return draw_data(Resolve(id)); }

  void BodyAxis(int, bool, double) { check(false); }

  Object* RenderAt(unsigned id) { return acquire(id).get(); }

  void Primitive(unsigned id, auto apply) {
    if (Sprite(id)) {
      auto row = Row(id);
      apply(&row);
    }
  }
};

struct Ports {
  Services services{};
  using TextureRef                 = runtime::TextureRef;
  using MeshRef                    = std::shared_ptr<DxMeshState<int>>;
  using ShaderRef                  = Effect;
  using DxScriptObjectManager      = Table;
  using DxBinaryFileObject         = DxBinaryFileState;
  using DxTextFileObject           = DxTextFileState;
  using DxSoundObject              = DxSoundState;
  using RECT_D                     = Rect;
  using RECT                       = Rect;
  using Shader                     = ShaderProbe;
  using Texture                    = TextureEntry;
  using DxScriptShaderObject       = DxShaderState<Effect>;
  using DxScriptObjectBase         = DxObjectState;
  using DxScriptRenderObject       = Object;
  using DxScriptMeshObject         = DxMeshState<int>;
  using DxScriptTrajectoryObject3D = Trajectory3DBuffer;
  using DxScriptPrimitiveObject2D  = Primitive2DBuffer;
  using DxScriptSpriteListObject2D = SpriteList2DBuffer;
  using DxScriptSpriteObject3D     = Sprite3DBuffer;
  using DxScriptPrimitiveObject3D  = LitPrimitive3D;
  struct DxMesh;
  struct DxFileObject;
  struct DxScriptPrimitiveObject;
  struct DxScriptTextObject;
};

struct Host: DxBindings<Host, Ports> {
  using DxBindings::DxBindings;
  Table table;

  auto& Objects() { return table; }
};

struct Label {
  int           size{}, layout_count{};
  std::uint32_t color{0xffffffffu};

  void SetFontSize(int s) { size = s; }

  void SetVertexColor(std::uint32_t c) { color = c; }

  auto GetVertexColor() { return color; }

  auto GetTextInfo() -> std::shared_ptr<int> {
    ++layout_count;
    return std::make_unique<int>(size);
  }

  auto CreateRenderObject(std::shared_ptr<int> const& info) { return info; }
};

void objects() {
  Table table;
  auto  add = [&](double priority) {
    Ref obj = std::make_unique<Object>();
    obj->SetRenderPriority(priority);
    return table.insert_object(obj, true, [](auto const& ref, int id) { ref->idObject_ = id; });
  };
  int a = add(.25), b = add(.75);
  check(table.acquire(a)->priority_index(101) == 25 && table.acquire(b)->priority_index(101) == 75);
  Effect effect = std::make_unique<ShaderProbe>();
  table.buckets_.set_shader_range(effect, .25, .75);
  check(!table.prepare_render() && table.buckets_.bucket(25).size() == 1);
  auto del     = [&](unsigned id) { table.erase_object(id, [](auto, auto&) {}); };
  int  visited = 0;
  table.draw_passes([&](int priority) {
    table.draw_bucket(priority, [&](unsigned id, auto, Ref& keep) {
      check(id == unsigned(a) && effect->depth == 1);
      del(id);
      del(b);
      check(keep && keep->IsDeleted() && !table.acquire(id));
      table.world_.compact([&](unsigned dead) {
        table.legacy_[dead].reset();
        table.world_.recycle(dead);
      });
      check(table.world_.assign(b));
      table.legacy_[b]            = std::make_unique<Object>();
      table.legacy_[b]->idObject_ = b;
      table.activate_object(b, true);
      ++visited;
    });
  });
  check(visited == 1 && effect->depth == 0);
  table.work_active(false, [&](unsigned id, auto, auto, Ref& obj) {
    ++visited;
    check(id == unsigned(b));
    del(id);
    check(obj->IsDeleted());
  });
  check(visited == 2 && table.valid_ids().empty());
  Camera3D camera;
  Camera2D flat;
  Host     host(
    Ports{
      .services = {.camera = &camera, .camera2d = &flat}
  }
  );
  host.Func_SetCameraFocusXYZ({1, 2, 3});
  host.Func_Set2DCameraRatio(2.5);
  check(host.Func_GetCameraFocusY() == 2 && host.Func_Get2DCameraRatioX() == 2.5 && flat.ratioY_ == 2.5);
  auto& t  = host.Objects();
  int   id = static_cast<int>(t.add_sprite(82));
  host.Func_ObjRender_SetPosition(id, 3.5, 4, 1);
  host.Func_ObjRender_SetColorHSV({id, 120, 255, 255});
  host.Func_ObjRender_SetAlpha({id, 73});
  check(t.sprites_.position[t.Index(id)].x == 3.5f);
  auto row = t.Row(id);
  check(row.vertices().front().diffuse_color == 0x4900ff00u);
  host.Func_ObjPrimitive_SetVertexCount({id, -3});
  check(row.GetVertexCount() == 4);
  host.Func_ObjPrimitive_SetVertexPosition({id, 0, 8, 9, 1});
  host.Func_ObjPrimitive_SetVertexPosition({id, -1, 100, 200, 0});
  host.Func_ObjPrimitive_SetVertexPosition({id, 4, 100, 200, 0});
  row.SetTextureData(std::make_unique<TextureEntry>());
  host.Func_ObjPrimitive_SetVertexUVT({id, 0, 16, 8});
  check(
    row.vertices()[0].position.x == 7.5f
    && row.GetVertexPosition(0).y == 9
    && std::isfinite(row.vertices()[0].texcoord.x)
  );
  check(number<int>(std::numeric_limits<double>::infinity()) == 0);
  std::array<LitVertex, 3> vertices{};
  DxVertices<LitVertex>    editor{vertices};
  editor.position(1, {1, 2, 3});
  editor.tint({-1, 300, 0}, 1);
  editor.alpha(255, 1);
  editor.uv(3, {1, 1});
  check(editor.position(1).z == 3 && editor.position(-1).x == 0 && vertices[1].diffuse_color == 0xff00ff00u);
  SpriteList2DBuffer list;
  list.destination = {0, 0, 16, 16};
  list.source      = list.destination;
  list.add_vertex({64, 64});
  list.close_vertex();
  check(list.closed && list.vertex_count() == 6);
  DxTextState<Label, std::shared_ptr<int>, std::shared_ptr<int>> label;
  label.SetFontSize(16);
  label.update_text(1, 1);
  label.update_text(1, 1);
  check(*label.objRender_ == 16 && label.text_.layout_count == 1);
  label.SetFontSize(32);
  label.tint({255, 0, 0});
  label.update_text(1, 1);
  check(*label.objRender_ == 32 && label.text_.color == 0xffff0000u);
  label.update_text(2, 1);
  check(label.text_.layout_count == 3);
  DxShaderState<Effect> shader{effect};
  t.buckets_.set_shader_range(shader.shader_, .5, .7);
  check(t.buckets_.shader_at(50) == effect && !t.buckets_.shader_at(49));
}

void files(std::filesystem::path const& root) {
  DxTextFileState text;
  auto            path = (root / "dx.txt").wstring();
  check(text.file_.open_write(path, root.wstring()));
  text.AddLine("AB");
  text.AddLine("CD");
  check(text.file_.store());
  text.file_.close();
  check(text.file_.open_read(path) && text.GetLineCount() == 2 && text.GetLine(-1).empty() && text.GetLine(2) == "CD");
  text.file_.close();
  DxBinaryFileState binary;
  check(binary.file.open_read(path) && !binary.IsReadableSize(-1) && !binary.IsReadableSize(7));
  check(binary.file.read_u16() == 0x4241);
  binary.file.seek(4);
  check(binary.file.read_u16() == 0x4443 && binary.file.read_u8() == 0);
  binary.file.close();
  check(std::filesystem::remove(path));
}

void catalogs() {
  TextureCatalog textures;
  auto           first = textures.request(L"dir/./sprite.png");
  auto           alias = textures.request(L"dir\\sprite.png");
  check(first.fresh && !alias.fresh && first.entry == alias.entry);
  auto key      = first.entry->name;
  auto canceled = textures.complete(first.entry, nullptr, [&](bool) -> ImageBytes {
    std::jthread clear([&] {
      check(textures.find(key) == first.entry);
      textures.clear();
    });
    return std::unexpected(L"Canceled");
  });
  check(!canceled && !textures.find(key) && first.entry->loaded());
  auto next = textures.reserve(key);
  check(next.fresh && next.entry != first.entry);
  textures.cancel(next.entry);
  next.entry.reset();
  check(!textures.find(key));
  auto target = textures.target(L"RT", {640, 480});
  check(target.fresh && target.entry->asset() && !textures.target(L"invalid", {0, 480}).entry);
  GraphicsHost graphics(RenderHooks{});
  check(!graphics.open(nullptr, {0, 1}, {1, 1}));
  graphics.width  = 640;
  graphics.height = 480;
  graphics.set_viewport({0, 0, 640, 480});
  graphics.set_viewport({2, 2, std::numeric_limits<int>::max(), 9});
  check(graphics.viewport.Width == 640 && graphics.presentation_rect({1280, 720}).left == 160);
  check(graphics.push_target(target.entry->asset()));
  check(!graphics.push_target(std::make_unique<preload::GpuImage>()) && graphics.target == target.entry->asset());
  check(graphics.pop_target() && !graphics.target && !graphics.pop_target());
  audio::AudioSystem audio;
  Player             escaped;
  auto               wav  = std::filesystem::path(__FILE__).parent_path() / "packed.wav";
  auto               open = [&]() -> result<ByteSource> {
    return ByteSource::file(wav.c_str(), {0, std::filesystem::file_size(wav)});
  };
  {
    SoundCatalog sounds(audio);
    InputHost    input;
    Camera3D     cam;
    Camera2D     flat;
    Services     services{&textures, &sounds, &graphics, &input, &cam, &flat};
    check(services.ready());
    auto player = sounds.acquire(L"sfx", false, open);
    auto reused = sounds.acquire(L"sfx", false, open);
    check(player && reused && *player == *reused);
    check(sounds.volume(audio::division::se, 60) && (*player)->SetSoundDivision(1) && !(*player)->SetSoundDivision(-1));
    check((*player)->SetVolumeRate(70) && (*player)->SetPanRate(-10) && (*player)->Play() && (*player)->SetFade(10));
    check((*player)->GetFadeVolumeRate() == 10 && sounds.update(true) && (*player)->GetVolumeRate() > 70);
    check((*player)->SetAutoDelete() && (*player)->Stop() && sounds.update(false));
    auto newer = sounds.acquire(L"sfx", false, open);
    check(newer && *newer != *player);
    escaped = *newer;
    check(sounds.clear());
  }
  check(!escaped->Play());
  std::vector<audio::VoiceActivity> voices;
  audio.read_activity(voices);
  check(std::ranges::none_of(voices, [](auto const& v) { return v.generation != 0; }));
}
}  // namespace fixture_dx

void records(std::filesystem::path const& root) {
  using namespace engine::record;
  ByteBuffer buffer;
  char       storage[4]{};
  buffer.Attach(storage, 4);
  check(buffer.WriteInteger(73) && buffer.GetSize() == 4 && buffer.GetPointer() == storage);
  check(buffer.Write(storage, 4) == 4 && buffer.GetSize() == 8);
  buffer.Seek(0);
  check(buffer.ReadInteger() == 73 && buffer.ReadInteger() == 73 && buffer.ReadInteger() == 0);
  check(!buffer.SetSize(-1) && !buffer.GetPointer(9) && !buffer.GetPointer(-1));
  RecordBuffer data, copy;
  check(data.SetRecordAsInteger("i", -19) && data.SetRecordAsFloat("f", 2.5f) && data.SetRecordAsDouble("d", .125));
  check(
    data.SetRecordAsBoolean("b", true) && data.SetRecordAsStringW("w", L"白") && data.SetRecordAsStringA("a", "abc")
  );
  check(data.SetRecord("raw", storage, 4) && copy.SetRecordAsRecordBuffer("nested", data));
  auto bytes = copy.encode();
  check(bytes.has_value());
  RecordBuffer unpacked, inner;
  check(
    unpacked.decode(*bytes) && unpacked.GetRecordAsRecordBuffer("nested", inner) && inner.encode() == data.encode()
  );
  check(
    inner.GetRecordAsInteger("i") == -19
    && inner.GetRecordAsBoolean("b")
    && inner.GetRecordAsFloat("f") == 2.5f
    && inner.GetRecordAsDouble("d") == .125
  );
  check(
    inner.GetRecordAsStringA("a") == "abc" && inner.GetRecordAsStringW("w") == L"白" && inner.GetEntrySize("raw") == 4
  );
  for (std::size_t i = 0; i < bytes->size(); ++i) check(!unpacked.decode(std::span(*bytes).first(i)));
  auto damaged = *bytes;
  damaged[19]  = 127;  // Nested count crosses the entry boundary.
  check(!unpacked.decode(damaged));
  damaged     = *bytes;
  damaged[15] = static_cast<char>(static_cast<unsigned char>(damaged[15]) + 1);
  damaged.push_back('x');
  check(!unpacked.decode(damaged));
  bytes->push_back('x');
  check(!unpacked.decode(*bytes));
  // Independent byte fixture: one UTF-16 field stored in little endian order.
  std::vector<char> fixture{1, 0, 0, 0, 7, 1, 0, 0, 0, 'x', 2, 0, 0, 0, 'A', 0};
  check(unpacked.decode(fixture) && unpacked.GetRecordAsStringW("x") == L"A" && unpacked.encode() == fixture);
  auto duplicate = fixture;
  duplicate[0]   = 2;
  duplicate.append_range(fixture | std::views::drop(4));
  check(!unpacked.decode(duplicate));
  fixture[10] = 1;
  fixture.pop_back();
  check(!unpacked.decode(fixture));
  fixture[10] = static_cast<char>(-1);
  check(!unpacked.decode(fixture));
  auto name = (root / "record.dat").wstring();
  check(data.WriteToFile(name));
  auto deny = [](RecordBuffer const& candidate) { return !candidate.IsExists("nested"); };
  check(!copy.WriteToFile(name, header, true, RecordBuffer::Verify(deny)));
  check(inner.ReadFromFile(name) && inner.encode() == data.encode());
  check(std::ranges::distance(std::filesystem::directory_iterator(root)) == 1);
}

void utility_cases() {
  using namespace engine::utility;
  check(split(L" /a//b ", L" /") == std::vector<std::wstring>{L"a", L"b"});
  check(replace({"a/b/c", "/", "@", 1}) == "a@b/c" && replace({"abc", "", "x"}) == "abc");
  check(
    ascii_case(L"abc123語", true) == L"ABC123語" && number<int>(" +72tail") == 72 && number<double>(L" -2.25s") == -2.25
  );
  check(PathProperty::GetUnique(L"C:\\demo\\a\\..\\b.dnh") == L"C:/demo/b.dnh");
  check(PathProperty::GetRelativeDirectory(L"C:\\demo", L"C:\\demo\\sub\\test.dnh") == L".\\sub\\");
  PropertyFile prop;
  check(prop.parse(std::string_view("// comment\r\n  x.y =  47  \n/* comment */ window.title = Example \r\n")));
  check(
    prop.GetInteger(L"x.y") == 47
    && prop.GetString(L"window.title") == L"Example"
    && prop.GetString(L"absent", L"default") == L"default"
  );
  check(!prop.parse(std::string_view("a = \"unclosed")));
  engine::input::KeyReplayManager events, play;
  events.add(99);
  events.add(99);
  int  state = 1;
  auto get   = [&](int id) {
    check(id == 99);
    return state;
  };
  auto set = [&](int id, int value) {
    check(id == 99);
    state = value;
  };
  events.update(false, get, set);
  state = 3;
  events.update(false, get, set);
  engine::record::RecordBuffer record;
  check(events.write(record) && record.GetRecordAsInteger("count") == 2 && play.read(record));
  play.add(99);
  play.update(true, get, set);
  check(state == 1);
  play.update(true, get, set);
  check(state == 3);
  check(record.SetRecordAsInteger("count", 3) && !play.read(record));
  auto& raw = record.GetEntry("data")->buffer;
  raw.Seek(20);
  check(raw.WriteInteger(4) && record.SetRecordAsInteger("count", 2) && !play.read(record));
}

void configs(std::filesystem::path const& root) {
  using namespace engine;
  using config::Configuration;
  using record::RecordBuffer;
  std::string_view def =
    "screen.width = 5000\nscreen.height = -50\npackage.script.main = script/game.dnh\nwindow.title = My Game\n";
  check(io::atomic_write((root / "th_dnh.def").wstring(), std::as_bytes(std::span(def))).has_value());
  auto dir = root.wstring(), primary = (root / "dnc_config.dat").wstring(), native = (root / "config.dat").wstring();
  Configuration original(dir);
  check(
    original.GetScreenWidth() == 1920
    && original.GetScreenHeight() == 480
    && original.GetWindowTitle() == L"My Game"
    && original.GetPackageScriptPath() == dir + L"/script/game.dnh"
  );
  check(original.key(0)->GetKeyCode() == 203 && original.key(11)->GetPadButton() == 10 && !original.key(12));
  original.SetWindowSize(3);
  original.SetPadIndex(2);
  check(original.SaveConfigFile());
  RecordBuffer old, complete;
  check(old.ReadFromFile(native) && old.GetEntryCount() == 10 && old.GetEntrySize("mapKey") == 196);
  check(
    complete.ReadFromFile(primary) && complete.SetRecordAsStringA("future", "retained") && complete.WriteToFile(primary)
  );
  Configuration edit(dir);
  check(edit.GetWindowSize() == 3 && edit.key(3)->GetPadIndex() == 2);
  edit.SetWindowSize(5);
  edit.key(3)->SetKeyCode(61);
  presentation::apply_visual_preset(edit.graphics, presentation::VisualPreset::pixel_art);
  check(edit.SaveConfigFile(true));
  Configuration reload(dir);
  check(
    reload.GetWindowSize() == 3
    && reload.key(3)->GetKeyCode() == 208
    && presentation::match_visual_preset(reload.graphics) == presentation::VisualPreset::pixel_art
  );
  RecordBuffer readback;
  check(
    readback.ReadFromFile(native)
    && readback.encode() == old.encode()
    && readback.ReadFromFile(primary)
    && readback.GetRecordAsStringA("future") == "retained"
  );
  for (auto field: {"version", "modeScreen", "sizeWindow", "fpsType", "padIndex", "mapKey_size", "mapKey"}) {
    auto bad = complete;
    if (std::string_view(field) == "mapKey") {
      auto& raw = bad.GetEntry(field)->buffer;
      raw.Seek(4);
      check(raw.WriteInteger(1));
    } else check(bad.SetRecordAsInteger(field, 5000));
    check(bad.WriteToFile(primary));
    Configuration rejected(dir);
    check(
      !rejected.LoadConfigFile()
      && rejected.GetWindowSize() == 0
      && rejected.GetPadIndex() == 0
      && !rejected.SaveConfigFile(true)
    );
  }
}

void text_cases() {
  using namespace engine::text;
  TextStepper step;
  step.source(L"[r]🌟");
  step.advance();
  check(step.text() == L"[r]" && step.pending());
  step.advance();
  check(step.text() == L"[r]🌟" && !step.pending());
  LayoutOptions o;
  o.font.height    = 20;
  o.font.thickness = 0;
  o.width          = 100;
  o.height         = 100;
  auto layout      = [&](std::wstring_view s) {
    return layout_text(s, o, [](std::wstring_view v, int h) {
      return Extent{static_cast<int>(v.size()) * h / 2, h};
    }, [](std::wstring_view r) { return static_cast<int>(r.size()); });
  };
  auto positions = [&](TextInfo const& info) {
    std::vector<Placement> result;
    place_text(info, o, [&](Placement p) -> std::optional<int> {
      result.push_back(p);
      return p.size / 2;
    });
    return result;
  };
  auto info = layout(L"AB[r][font size=12]C[font clear]D");
  check(info.lines.size() == 2 && info.width == 20 && info.height == 44);
  auto p = positions(info);
  check(p.size() == 4 && p[2].y == 24 && p[2].size == 12 && p[3].x == 6 && p[3].size == 20);
  o.horizontal = Align::center;
  o.vertical   = Align::center;
  p            = positions(info);
  check(p[0].x == 40 && p[0].y == 28);
  o.horizontal = Align::right;
  o.vertical   = Align::bottom;
  p            = positions(info);
  check(p[2].x == 84 && p[2].y == 80);
  o.horizontal = Align::left;
  o.vertical   = Align::top;
  o.width      = 30;
  info         = layout(L"abc");
  check(info.lines.size() == 2 && info.lines[1].codes.front() == U'c');
  info = layout(L"a字。");
  check(info.lines.front().codes.size() == 1);
  o.width = 200;
  info    = layout(LR"(a[ruby rb="abcd" rt="xy"])");
  p       = positions(info);
  check(p.size() == 6 && p[1].ruby == L"xy" && p[1].pitch == 10 && p[1].x == 15 && p[1].y == -10 && p[2].x == 10);
  info = layout(L" &osb;&csb;&quot;&nbsp;\\a\r\n\t/*hi*/[other]");
  check(std::ranges::equal(info.lines.at(0).codes, std::u32string_view(U"[]\" a[other]")));
  check(!layout(L"first[font size=12").diagnostic.empty());
  check(!layout(L"[font size=abc]rest").diagnostic.empty());
  check(!layout(L"[ruby rb=0]").diagnostic.empty());
  check(!layout(L"bad]").diagnostic.empty());
  check(layout(L"[r][r]").lines.size() == 2);
  o.font.height = 0;
  o.height      = 0;
  o.width       = 0;
  check(layout(L"X").lines.size() == 1);
  o.markup      = false;
  o.width       = 100;
  o.height      = 100;
  o.font.height = 10;
  check(layout(L"[r]").lines.at(0).codes.size() == 3);
  alignas(GlyphCacheKey) std::array<std::byte, sizeof(GlyphCacheKey)> first{}, second{};
  second.fill(std::byte{0xaa});
  auto* a = ::new (first.data()) GlyphCacheKey;
  auto* b = ::new (second.data()) GlyphCacheKey;
  a->code = b->code = U'漢';
  a->font.family = b->font.family = L"Face";
  check(*a == *b && !(*a < *b) && !(*b < *a));
  GlyphCache<int, 3> cache;
  cache.add(*a, 8);
  check(cache.find(*b) == 8);
  ++b->font.quality;
  check(*a != *b && cache.find(*b) == 0);
  cache.add(*b, 10);
  b->font.border = Border::shadow;
  cache.add(*b, 11);
  check(cache.size() == 0);
  std::destroy_at(a);
  std::destroy_at(b);
}

auto fixture() -> std::string {
  std::string src =
    "MeshContainer {\nBoneCount=5 MeshCount=1\nBoneNames { \"a\" \"b\" \"c\" \"d\" \"e\" }\nOffsetMatrices {\n";
  for (int i = 0; i < 5; ++i) src += "1:0:0:0:0:1:0:0:0:0:1:0:0:0:0:1\n";
  src += R"(}
Materials { MaterialCount=2 Material { Name="metal" } Material { Name="wood" Diffuse=1:1:0:0 TextureFilename="a.png" } }
Mesh { Name="triangle" VertexCount=3 FaceCount=1
 Positions { 0:0:0 1:0:0 0:1:0 }
 Normals { 0:0:1 0:0:1 0:0:0 }
 TextureUV { 0:0 1:0 0:1 }
 VertexIndices { 3,0:1:2 } Attributes { 1 }
 BlendList {
)";
  for (int i = 0; i < 5; ++i) {
    src += "BlendPart { BoneName=\"";
    src += static_cast<char>('a' + i);
    src += "\" TransformIndex=" + std::to_string(i) + " VertexBlend { 0," + std::to_string(i + 1);
    if (i == 0) src += " 1,0.25 2,1";
    if (i == 1) src += " 1,0.75";
    src += " } }\n";
  }
  return src + R"(} } }
HierarchyList { Node { NodeName="a" Node { NodeName="b" InitPostureMatrix=1:0:0:0:0:1:0:0:0:0:1:0:0:2:0:1 } } }
AnimationList { AnimationCount=1 AnimationData {
 AnimationName="walk" AnimationTime=1000 FrameParSecond=10 Loop=True
 BoneAnimation { AnimationPart { NodeName="a" TimeKeys { 0 1 }
 TransKeys { 0:0:0 10:0:0 } ScaleKeys { 1:1:1 3:3:3 } RotateKeys { 0:0:0:1 0:0:0:-1 }
 } } } })";
}

void native_hosts(std::filesystem::path const& root) {
  using namespace engine;
  using namespace engine::runtime;

  struct Reader {
    int         size{};
    std::size_t length{}, calls{};

    int GetFileSize() const { return size; }

    std::size_t Read(char* target, std::size_t n) {
      ++calls;
      std::fill_n(target, n, 'x');
      return length;
    }
  } reader{-1};

  std::string script_text;
  check(!script::read_player_source(reader, script_text) && reader.calls == 0);
  reader.size = 0;
  check(script::read_player_source(reader, script_text) && reader.calls == 0);
  reader.size   = 2;
  reader.length = 1;
  check(!script::read_player_source(reader, script_text));
  reader.length = 2;
  check(script::read_player_source(reader, script_text) && script_text == "xx");

  VfsHost files(root.wstring() + L"/");
  auto    path = (root / "include.dnh").wstring();
  auto    save = [](auto const& file, std::string_view content) {
    check(io::atomic_write(file, std::as_bytes(std::span(content))).has_value());
  };
  save(path, "one");
  IncludeBatch batch;
  auto         digest = files.include(path, ReadMode::digest, batch);
  check(digest && digest->size == 3 && files.cached(path, 3, batch) == digest->hash && !files.cached(path, 4, batch));
  save(path, "two");
  check(!files.cached(path, 3, batch));
  auto current = files.include(path, ReadMode::normalized, batch);
  check(current && current->hash != digest->hash && !current->bytes.empty());
  ScriptHost host(&files);
  auto       input = host(path, 3);
  check(input && input->digest == current->hash && !host(path, 1));
  auto pack  = (root / "pack.dat").wstring();
  auto word  = [](unsigned value) { return std::string(reinterpret_cast<char const*>(&value), sizeof(value)); };
  auto table = word(25) + word(0) + word(1) + "A" + word(0) + word(3) + word(0) + word(49);
  save(pack, "ArchiveFile" + word(1) + std::string(1, '\0') + word(0) + table + "abc");
  std::wstring conflict;
  auto         before  = files.epoch();
  auto         mounted = files.mount(pack, conflict);
  check(mounted && *mounted && files.epoch() != before && !files.cached(path, 3, batch));
  auto member = (root / "A").wstring();
  auto first  = files.resolve(member);
  check(first && first->archived() && first->open() && first->size() == 3);
  files.unmount(pack);
  check(!files.catalog().valid(first->ticket()) && !files.resolve(member));
  save(member, "longer");
  auto next = files.resolve(member);
  check(next && !next->archived() && next->size() == 6 && next->ticket() != first->ticket());
  first->close();
  int key{}, calls{};
  files.subscribe(&key);
  check(files.post(&key, Callback<void()>([&] {
    ++calls;
    files.unsubscribe(&key);
  })));
  files.wait();
  check(calls == 1 && !files.post(&key, Callback<void()>([&] { ++calls; })));
  jobs::JobSystem external;
  check(external.start({1}).has_value());
  vfs::FileSystem  mounted_files;
  content::Catalog catalog;
  files.bind(external, mounted_files, &catalog);
  check(&files.catalog() == &catalog && files.idle());
  files.subscribe(&key);
  check(files.post(&key, Callback<void()>([&] { ++calls; })));
  files.wait();
  check(calls == 2);
  std::atomic<bool> entered{}, leave{};
  check(files.post(&key, Callback<void()>([&] {
    entered.store(true);
    entered.notify_all();
    leave.wait(false);
  })));
  entered.wait(false);
  check(files.post(&key, Callback<void()>([&] { ++calls; })));
  std::jthread closing([&] { files.shutdown(); });
  while (!files.closed()) std::this_thread::yield();
  leave.store(true);
  leave.notify_all();
  closing.join();
  check(calls == 2);
  check(!files.post(&key, Callback<void()>([&] { ++calls; })));
  external.stop();
  check(std::filesystem::remove(path) && std::filesystem::remove(pack) && std::filesystem::remove(member));

  script::TypeRegistry types;
  CommonFields         values;
  values["value"] = script::ScriptValue(types.get_real_type(), 4.25);
  record::RecordBuffer records;
  check(write_common(records, values));
  auto restored = read_common(records, types, true);
  check(restored && restored->at("value").as_real() == 4.25);
  check(records.SetRecordAsInteger("value_size", -1) && !read_common(records, types, true));
  record::RecordBuffer bad;
  check(bad.SetRecordAsInteger("missing_size", 1) && !read_common(bad, types, true));

  GraphicsHost graphics(session::RenderHooks{});
  RenderHost   host_draw{graphics};
  ShaderHost   shader;
  check(!shader.bind(graphics, {}, -1));
  std::shared_ptr<preload::GpuEffect> effect = std::make_unique<preload::GpuEffect>();
  effect->program.techniques.emplace_back().passes.emplace_back();
  graphics.binding.pass = 17;
  check(!shader.bind(graphics, effect, 0) && graphics.binding.pass == 17);
  TextureRef page = std::make_unique<TextureEntry>();
  shader.texture("g", page);
  check(shader.texture_at("g") == page);
  shader.set("g", 1.f);
  check(!shader.texture_at("g"));
  shader.texture("other", page);
  check(shader.texture_at("other") == page);
  session::SpriteList2DBuffer sprites;
  check(host_draw.expand(sprites, {}, {}).count == 0);
  sprites.source      = {0, 0, 8, 8};
  sprites.destination = {0, 0, 8, 8};
  sprites.add_vertex({16, 16});
  auto stream = host_draw.expand(sprites, {}, {session::Primitive::triangles, true, true});
  check(stream.count == 2 && stream.sprite);
  TextBatch text_batch;
  text_batch.sprites.emplace_back();
  text_batch.sprites.push_back({
    {1, 2, 9, 10},
    {0, 0, 8,  8},
    page, 0xff112233u, 0xffffffffu, 16
  });
  int count{};
  text_batch.draw(host_draw, {3, 4}, [&](session::VertexStream v, TextureEntry const* texture) {
    check(v.count == 2 && texture == page.get());
    auto const* a = static_cast<session::TransformedVertex const*>(v.vertices);
    check(a->position.x == 3.5f && a->position.y == 5.5f && a->diffuse_color == 0xff112233u);
    ++count;
  });
  check(count == 1);
  MeshInstance mesh;
  mesh.draw({host_draw, {}}, [](auto, auto) { check(false); });
  auto missing = [](std::wstring const&) -> TextureRef { return {}; };
  check(!parse_mesh({}, missing));
  auto        source = fixture();
  MeshCatalog models;
  auto        loaded = models.acquire(L"model", [&] {
    return parse_mesh({std::as_bytes(std::span(source)), L"", MeshKind::skinned}, missing);
  });
  check(loaded && *loaded && (*loaded)->parts.size() == 1);
  mesh.asset  = *loaded;
  auto reused = models.acquire(L"model", []() -> MeshResult {
    check(false);
    return {};
  });
  check(reused && *reused == mesh.asset);
  mesh.draw(
    {
      host_draw, {L"walk", 15},
       &shader
  },
    [&](session::VertexStream v, TextureEntry const* texture) {
    check(v.count == 1 && v.format == 3 && !texture);
    ++count;
  }
  );
  check(count == 2);
}

void mesh_cases() {
  using namespace engine::mesh;
  auto raw    = fixture();
  auto parsed = parse_elfreina(raw);
  check(parse_elfreina(std::as_bytes(std::span(raw))).has_value());
  if (!parsed) std::println("parse failed at {}", parsed.error().line);
  check(parsed.has_value());
  auto& m = *parsed;
  check(m.materials.size() == 2 && m.materials[1].texture == L"a.png" && m.parts[0].material == 1);
  auto& v = m.parts[0].vertices;
  auto& w = v[0].weights;
  check(w[0].bone == 4 && w[3].bone == 1 && std::abs(w[0].weight - 5.f / 14) < 1e-6f);
  check(v[1].weights[0].weight == 0.25f && v[1].weights[1].weight == 0.75f && m.parts[0].depth_bone == 0);
  auto& a = m.animations.at(L"walk");
  check(a.time(15) == 500 && a.time(-2) == 0);
  auto pose = m.matrices({L"walk", 15});
  check(pose && pose->size() == 5);
  check((*pose)[0].m[0][0] == 2 && (*pose)[0].m[3][0] == 5 && (*pose)[1].m[3][1] == 4);
  auto bone = m.bone_matrix(
    {
      L"walk", 15
  },
    L"b",
    {.position = {1, 0, 0}}
  );
  check(bone && bone->m[3][0] == 6 && bone->m[3][1] == 4);
  a.loop = false;
  check(a.time(15) == 1000 && a.time(std::numeric_limits<double>::infinity()) == 0);
  a.fps = 0;
  check(!a.time(15));
  a.fps = -1;
  check(!a.time(15));
  a.fps      = 10;
  a.duration = 0;
  check(!a.time(15));
  a.duration              = 1000;
  a.tracks[0].rotation[0] = {};
  check(m.matrices({L"walk", 0})->front() == engine::math::identity());
  m.bones[0].parent = 1;
  check(!m.matrices({L"walk", 1}));
  m.bones[0].parent = 5;
  check(!m.matrices({L"walk", 1}));
  m.bones[0].parent = -1;
  a.tracks[0].times.clear();
  check(!m.matrices({L"walk", 1}));
  auto broken = [&](std::string_view key, std::string_view replacement) {
    auto copy = raw;
    copy.replace(copy.find(key), key.size(), replacement);
    check(!parse_elfreina(copy));
  };
  broken("TransformIndex=4", "TransformIndex=5");
  broken("3,0:1:2", "3,0:1:3");
  broken("NodeName=\"b\"", "NodeName=\"a\"");
  broken("ScaleKeys { 1:1:1 3:3:3 }", "ScaleKeys { 1:1:1 }");
  broken("1:0:0:0:0:1", "1:0");
  check(!parse_elfreina(raw.substr(0, raw.size() - 1)));
  auto bad = parse_elfreina("MeshContainer {\nBoneCount=-1\n}");
  check(!bad && bad.error().line == 2);
}

void shader_cases() {
  using namespace engine::shader;
  using engine::math::Mat4;
  using engine::math::Vec4;
  ShaderInstanceState state;
  check(!state.get("missing"));
  auto                              id = engine::math::identity();
  std::vector<ShaderParameterValue> examples{
    std::monostate{},
    0.25f, Vec4{1, 2, 3, 4},
    id, std::vector<float>{1, 2},
    std::vector<Mat4>{id},
    TextureSlot{7}
  };
  for (auto const& v: examples) {
    state.set("x", v);
    check(*state.get("x") == v);
  }
  Program program;
  program.techniques.resize(2);
  program.techniques[1].name = "main";
  check(state.select(program) == 0);
  state.technique("main");
  check(state.select(program) == 1);
  state.technique("missing");
  check(!state.select(program));
  Pass pass;
  pass.cbuffer_size = 64;
  pass.constants.push_back(
    {.name = "x", .size = 64, .rows = 4, .columns = 4, .row_major = true, .type = scalar_type::float_type}
  );
  bytecode bytes;
  state.set("x", std::vector<Mat4>{id});
  state.constants(pass, bytes);
  check(std::ranges::equal(bytes, std::as_bytes(std::span(&id, 1))));
  state.set("x", Vec4{1, 2, 3, 4});
  state.constants(pass, bytes);
  Vec4 got{};
  std::memcpy(&got, bytes.data(), sizeof(got));
  check(got == Vec4{1, 2, 3, 4});
  PassStack<int>   stack;
  std::vector<int> sequence;
  auto             stop  = [&](int h) { sequence.push_back(-h); };
  auto             start = [&](int h, int pass_index) { sequence.push_back(h * 10 + pass_index); };
  check(stack.empty() && !stack.end(1, stop, start));
  stack.begin(1, 2, stop, start);
  stack.begin(1, 3, stop, start);
  check(!stack.empty() && stack.end(1, stop, start));
  stack.begin(2, 1, stop, start);
  check(!stack.end(1, stop, start) && stack.end(2, stop, start) && stack.end(1, stop, start) && stack.empty());
  check(sequence == std::vector<int>{12, -1, 21, -2, 12, -1});
  ShaderRegistry    registry;
  NamedShaders<int> names;
  auto              key = ShaderRegistry::text_key(std::string(100, 'x'));
  check(key != ShaderRegistry::text_key(std::string(100, 'x') + "!"));
  int  builds{};
  auto build = [&]() -> BuildResult {
    ++builds;
    check(registry.empty());
    return program;
  };
  auto first = registry.load(key, build);
  check(first && registry.load(key, build) == first && builds == 1);
  check(!registry.load(L"bad", []() -> BuildResult {
    return std::unexpected(L"bad shader");
  }) && registry.last_error() == L"bad shader");
  check(!registry.load(L"aborted", [&]() -> BuildResult {
    registry.clear();
    return program;
  }) && registry.empty());
  std::vector<std::jthread> pool;
  for (int i = 1; i <= 8; ++i)
    pool.emplace_back([&, i] {
      for (int j = 0; j < 50; ++j) {
        auto code = registry.load(key, [&]() -> BuildResult {
          names.set(L"effect", i);
          return program;
        });
        check(code && code == registry.at(key));
        check(names.publish(L"other", i) > 0);
        names.set(L"effect", i);
        check(names.get(L"effect") > 0);
      }
    });
  pool.clear();
  check(registry.size() == 1);
  names.erase(L"effect");
  check(names.get(L"effect") == 0);
}

using engine::script::Value;

struct RegistryHooks {
  struct State {
    std::int64_t id{};
    bool         loaded{}, starting{}, closed{};
  };

  using Ref = std::shared_ptr<State>;

  static auto id(Ref const& s) { return s->id; }

  static int type(Ref const&) { return 4; }

  static bool ended(Ref const& s) { return s->closed; }

  static void end(Ref const& s) { s->closed = true; }

  static bool loaded(Ref const& s) { return s->loaded; }

  static void publish(Ref const& s) { s->loaded = true; }

  static void wait(Ref const& s) { check(s->loaded); }

  static void starting(Ref const& s, bool start) { s->starting = start; }

  static bool initializing(Ref const& s) { return s->starting; }

  static Value result(Ref const& s) { return Value(double(s->id)); }

  static bool needs_cleanup(Ref const&) { return false; }

  static void defer_cleanup(Ref const&) { check(false); }
};

namespace native {
using namespace engine;
using StageInfo = stg::StageInformation<stg::Bounds>;
using Start     = stg::StageStartData<StageInfo>;
struct System;

struct SceneScript {
  explicit SceneScript(System*) {}

  std::vector<int> events;
  bool             finalized{}, started{};

  int LoadScript(std::wstring const&, int role) { return role; }

  void StartScript(int) { started = true; }

  bool IsError() const { return false; }

  std::wstring LoadError() const { return {}; }

  void Work() {}

  void RequestEventAll(int code) { events.push_back(code); }

  static void AddRelativeScriptManagerMutual(auto const&, auto const&) {}

  void CallScriptFinalizeAll() { finalized = true; }

  bool IsRealValue(auto const&) { return true; }

  struct Result {
    double as_real() const noexcept { return -1.0; }
  };

  Result GetResultValue() const { return {}; }

  bool IsHasCloseScriptWork() const { return false; }
};

struct StagePort {
  explicit StagePort(System* parent): script(std::make_unique<SceneScript>(parent)), owner(parent) {}

  std::shared_ptr<SceneScript> script;

  auto GetScriptManagerR() { return script; }

  int captures{};

  void RenderToTransitionTexture() { ++captures; }

  System*                    owner{};
  std::shared_ptr<StageInfo> info;

  auto GetStageInformation() { return info; }

  void Initialize(std::shared_ptr<Start> const& stage) { info = stage->GetStageInformation(); }
};

struct PackagePort {
  explicit PackagePort(System* parent): owner(parent) {}

  std::shared_ptr<SceneScript> GetScriptManager() { return {}; }

  System*                                             owner{};
  std::shared_ptr<stg::PackageInformation<StageInfo>> info;

  auto GetPackageInformation() { return info; }

  void Initialize() {
    info = std::make_unique<stg::PackageInformation<StageInfo>>();
    info->InitializeStageData();
  }
};

struct ScenePort {
  explicit ScenePort(System* parent): owner(parent) {}

  System* owner{};
  void    Start();
};

struct System: stg::SystemController<System, StagePort, PackagePort, ScenePort, ScenePort, StageInfo> {
  using SystemController::StartStgScene;

  void StartStgScene(std::shared_ptr<Start> const& stage) { enter(stage); }

  auto CreateReplayInformation() {
    return record_replay([] { return stg::ReplayDate{}; });
  }

  std::vector<stg::Scene> transitions;
};

void ScenePort::Start() { owner->transitions.push_back(owner->GetSystemInformation()->scene); }

void scenes() {
  System host;
  host.Initialize(std::make_unique<stg::SystemInformation>());
  auto                system = host.GetSystemInformation();
  stg::ScriptMetadata data{};
  data.path    = L"test/main.dnh";
  data.archive = L"main.dat";
  data.type    = stg::ScriptType::stage;
  system->SetMainScriptInformation(std::make_unique<stg::ScriptInformation>(data));
  data.path                                      = L"test/player.dnh";
  data.id                                        = L"ship";
  data.type                                      = stg::ScriptType::player;
  data.archive                                   = L"player.dat";
  std::shared_ptr<stg::ScriptInformation> player = std::make_unique<stg::ScriptInformation>(data);
  std::vector<std::wstring>               mounts;
  auto                                    mount = [&](auto const& name) { mounts.emplace_back(name); };
  host.launch_scene(player, std::make_unique<stg::ReplayInformation>(), mount);
  check(system->IsError() && !host.GetStageController());
  system->ResetRetry();
  mounts.clear();
  host.launch_scene(player, {}, mount);
  check(mounts == std::vector<std::wstring>{L"main.dat", L"player.dat"});
  check(host.GetStageController() && system->scene == stg::Scene::stage);
  auto                                          info = host.GetStageController()->GetStageInformation();
  stg::ExtensionController<System, SceneScript> pause(&host, stg::Extension::pause);
  pause.Start();
  auto current = pause.GetScriptManager();
  auto stage   = host.stage_owner();
  check(info->paused && current && current->started && stage->captures == 1);
  bool reset{};
  pause.tick([&] { reset = true; });
  check(reset && !info->paused && current->finalized && !pause.GetScriptManager());
  check(stage->script->events == std::vector<int>{16, 17});
  stg::PackageController<System, SceneScript, stg::PackageInformation<StageInfo>> package(&host);
  package.initialize(0, [](auto const& path) { check(path == L"test/main.dnh"); }, [] { return 123; });
  check(package.GetScriptManager()->started && package.GetPackageInformation()->GetPackageStartTime() == 123);
  info->SetScore(234);
  info->SetReplayData(std::make_unique<stg::ReplayInformation::StageData>());
  host.TransStgEndScene();
  auto replay = system->GetActiveReplayInformation();
  check(
    system->scene == stg::Scene::end
    && replay
    && replay->GetTotalScore() == 234
    && replay->GetStageData(0) == info->GetReplayData()
  );
  host.TransReplaySaveScene();
  check(system->scene == stg::Scene::save && (host.transitions == std::vector{stg::Scene::stage, stg::Scene::end}));
}
struct Manager;

struct Sprite: script::DxObjectState {
  void* host{};

  void SetObjectManager(void* owner) { host = owner; }
};

using Pool = runtime::DxObjectManager<std::shared_ptr<Sprite>, runtime::TextureRef, fixture_dx::Effect>;

struct Base: runtime::ScriptClientBase {
  using ScriptClientBase::extend_path;
  using ScriptClientBase::report_compile_error;
  using ScriptClientBase::report_machine_error;

  struct World {
    void DeleteObjectByScriptID(std::int64_t) {}
  };

  World* GetObjectManager() { return nullptr; }
};

using Client = runtime::ManagedClient<Base, Manager>;

struct Manager: runtime::ScriptManagerCore<Client, Manager> {
  explicit Manager(runtime::VfsHost* files = nullptr): ScriptManagerCore({.files = files}) {}

  void competing_claim(std::shared_ptr<Client> const& script) {
    auto id     = script->GetScriptID();
    auto ticket = registry_.enqueue(script, L"worker");
    check(registry_.claim(id) == L"worker");
    registry_.cancel_pending(script, ticket);
    check(!script->IsLoad() && GetScript(id) == script);
    registry_.publish(script, false);
  }

  void SetError(std::wstring error) { registry_.set_error(std::move(error)); }

  bool IsError() { return registry_.failed(); }

  std::shared_ptr<Client> Create(int) {
    auto client = std::make_unique<Client>();
    client->SetScriptManager(this);
    return client;
  }
};

void review() {
  Base client;
  client.report_compile_error();
  client.report_machine_error();
  check(!client.IsError() && client.extend_path(L"./a") == L"./a");
  auto flag    = client.CreateBooleanValue(true);
  auto text    = client.CreateStringValue(std::string("abc"));
  auto wide    = client.CreateStringValue(std::wstring(L"xyz"));
  auto real    = client.CreateRealValue(3.25);
  auto numbers = client.CreateRealArrayValue(std::array{3.0, 4.0});
  check(
    client.IsBooleanValue(flag)
    && client.IsStringValue(text)
    && client.IsStringValue(wide)
    && client.IsRealValue(real)
    && client.IsRealArrayValue(numbers)
  );
  std::vector<std::string>         names{"A", "B"};
  std::vector<std::wstring>        unicode{L"a"};
  std::vector<script::ScriptValue> values{real};
  check(client.CreateStringArrayValue(names).length_as_array() == 2);
  check(client.CreateStringArrayValue(unicode).length_as_array() == 1);
  check(client.CreateValueArrayValue(values).length_as_array() == 1);
  client.AddArgumentValue(real);
  check(client.Func_GetScriptArgument(0).as_real() == 3.25);
  check(!client.Func_GetScriptArgument(std::numeric_limits<double>::infinity()).has_data() && client.IsError());
  check(client.Func_GetScriptArgumentCount() == 1);

  struct Rect {
    int left{}, top{}, right{}, bottom{}, padding{77};
  };

  stg::StageInformation<Rect> stage;
  stage.SetShotAutoDeleteClip({-1, 2, 3, 4});
  auto area = stage.GetShotAutoDeleteClip();
  check(area.left == -1 && area.bottom == 4 && stage.GetStgFrameRect().padding == 77);
  stg::ReplayInformationManager records;
  check(!records.GetInformation(-1) && records.GetIndexList().empty());
  check(!platform::path_before(L"Boss", L"boss") && !platform::path_before(L"boss", L"Boss"));
  runtime::VfsHost files;
  Manager          owner(&files);
  static_assert(std::same_as<decltype(owner.GetMainThreadID()), std::uint64_t>);
  owner.competing_claim(owner.Create(0));
  std::atomic<bool> started{}, release{};
  int               key{};
  files.subscribe(&key);
  check(files.post(&key, Callback<void()>([&] {
    started.store(true);
    started.notify_one();
    release.wait(false);
  })));
  started.wait(false);
  auto pending = owner.Create(0);
  auto id      = owner.LoadScriptInThread(L"cancel", pending);
  check(id >= 0 && !pending->IsLoad());
  files.unsubscribe(&owner);
  std::jthread wake([&] {
    release.store(true);
    release.notify_all();
  });
  owner.StartScript(id);
  files.wait();
  check(pending->IsLoad() && !owner.GetScript(id));
  files.shutdown();
  jobs::JobSystem pool;
  check(pool.start({1}).has_value());
  vfs::FileSystem  fs;
  content::Catalog catalog;
  for (int i = 0; i != 8; ++i) {
    runtime::VfsHost vfs;
    vfs.subscribe(&key);
    std::atomic<bool> entered{}, go{};
    check(vfs.post(&key, Callback<void()>([&] {
      entered.store(true);
      entered.notify_all();
      go.wait(false);
    })));
    entered.wait(false);
    std::jthread bind([&] { vfs.bind(pool, fs, &catalog); });
    std::jthread close([&] { vfs.shutdown(); });
    while (!vfs.closed()) std::this_thread::yield();
    go.store(true);
    go.notify_one();
    bind.join();
    close.join();
    check(vfs.idle() && !vfs.post(&key, Callback<void()>([] {})));
  }
  pool.stop();
}

void run() {
  struct Key {
    int state{};

    int GetKeyCode() const { return 55; }

    void SetKeyState(int input) { state = input; }
  };

  struct Input {
    Key key;

    int GetVirtualKeyState(int) { return key.state; }

    Key* GetVirtualKey(int id) { return id == 3 ? &key : nullptr; }
  } input;

  stg::ReplayKeys<Input> keys(&input);
  keys.AddTarget(3);
  check(keys.IsTargetKeyCode(55) && !keys.IsTargetKeyCode(11));
  input.key.state = 1;
  keys.Update();
  record::RecordBuffer buffer;
  keys.WriteRecord(buffer);
  stg::ReplayKeys<Input> playback(&input);
  playback.AddTarget(3);
  check(playback.ReadRecord(buffer));
  playback.SetManageState(playback.STATE_REPLAY);
  input.key.state = 0;
  playback.Update();
  check(input.key.state == 1);
  Pool objects(8);
  check(objects.shot_type(-1) == -1 && !objects.GetObject(-1));
  check(objects.insert(&objects, {}, false) == -1);
  Sprite negative;
  objects.recycle(&negative);

  std::shared_ptr<Sprite> old   = std::make_unique<Sprite>();
  auto                    first = objects.insert(&objects, old, true);
  check(first >= 0 && objects.GetObject(first) == old && old->host == &objects);
  objects.erase_object(first, [](auto, auto&) {});
  check(!objects.Exists(first) && !objects.GetObject(-1));
  objects.recycle(old.get());
  std::shared_ptr<Sprite> replacement = std::make_unique<Sprite>();
  auto                    second      = objects.insert(&objects, replacement, false);
  objects.recycle(old.get());
  check(objects.GetObject(second) == replacement);
  objects.disconnect();
  check(!replacement->host);
  using Stage = stg::StageInformation<stg::Bounds>;
  stg::PackageInformation<Stage> package;
  package.InitializeStageData();
  auto stage  = package.GetNextStageData()->GetStageInformation();
  auto player = std::make_unique<stg::PlayerInformation>();
  player->SetLife(7);
  stage->SetPlayerObjectInformation(std::move(player));
  stage->SetScore(std::numeric_limits<std::int64_t>::max());
  stage->AddScore(1);
  check(stage->GetScore() == std::numeric_limits<std::int64_t>::min());
  package.FinishCurrentStage();
  check(package.GetStageDataList().size() == 1 && package.GetNextStageData()->GetPrevStageInformation() == stage);
  check(package.GetNextStageData()->GetPrevPlayerInformation()->GetLife() == 7);
  stg::SystemInformation system;
  check(!system.IsPackageMode());
  system.SetRetry();
  system.ResetRetry();
  check(!system.IsRetry());
  script::TypeRegistry types;
  auto*                type = types.get_array_type(types.get_real_type());
  script::ScriptValue  other;
  {
    auto data = script::ScriptValue::numbers(type, std::array{5., 6.});
    other     = std::move(data);
    check(other.length_as_array() == 2);
  }
  auto copy = other;
  check(other.index_as_array(0).as_real() == 5. && copy.index_as_array(1).as_real() == 6.);
  Manager manager;
  static_assert(Client::bindings.size() == 13);
  auto client = manager.Create(1);
  check(!client->RequestEvent(1).has_data());
  check(client->SetSource(std::string("@Initialize{SetScriptResult(GetOwnScriptID());}")) && client->Compile());
  check(client->Run("Initialize") && client->GetResultValue().as_real() == static_cast<double>(client->GetScriptID()));
  check(manager.LoadScriptInThread(L"", client) == -1 && manager.IsError());
}
}  // namespace native

void clients() {
  using Group = engine::script::ScriptGroup<RegistryHooks::Ref, Value, RegistryHooks>;
  std::atomic<std::int64_t> ids{};
  Group                     root(&ids);
  auto                      attach = [](Group& group) {
    auto&              t = group.table();
    RegistryHooks::Ref ref(std::make_unique<RegistryHooks::State>(t.issue()));
    t.enqueue(ref, L"child");
    t.start(ref->id, true, [&](std::wstring path, auto const& s) {
      check(path == L"child");
      t.publish(s, true);
    }, [](auto const& s) { return s->starting; });
    group.work(-1, [](auto const&, bool ending, std::string_view name) {
      check(!ending && name == "MainLoop");
      return true;
    });
    return ref->id;
  };
  auto                      first  = attach(root);
  auto                      second = attach(root);
  std::vector<std::int64_t> calls;
  auto                      send = [&](auto const& ref) {
    calls.push_back(ref->id);
    return true;
  };
  {
    Group peer(&ids);
    Group::mutual(root, peer);
    auto third = attach(peer);
    peer.pause(true);
    root.broadcast(send);
    check(calls == std::vector{first, second});
    peer.pause(false);
    calls.clear();
    peer.broadcast([&](auto const& ref) {
      if (ref->id == first) root.table().close(second, true);
      return send(ref);
    });
    check(calls == std::vector{third, first});
    root.work(-1, [&](auto const& s, bool ending, std::string_view name) {
      check(ending == (s->id == second) && name == (ending ? "Finalize" : "MainLoop"));
      return true;
    });
    check(root.table().result(second).real() == static_cast<double>(second));
  }
  calls.clear();
  root.broadcast(send);
  check(calls == std::vector{first});
  root.detach();
  root.broadcast(send);
  check(calls.size() == 1);
}

void runtimes() {
  using namespace engine::runtime;
  TaskQueue<int, int> tasks;
  check(tasks.create(1, 3) && tasks.create(2, 1) && !tasks.create(1, 1));
  check(tasks.add(1) == 0 && tasks.add(2) == 1 && !tasks.add(1));
  check(tasks.enqueue({1, 2}, 2) && tasks.enqueue({1, 0}, 1) && tasks.enqueue({2, 0}, 4) && !tasks.enqueue({2, 1}, 5));
  std::vector<int> calls;
  int              ticks{};
  tasks.run(1, [&](int fn) {
    calls.push_back(fn);
    if (fn == 1) {
      tasks.remove([](int i) { return i == 2; }, std::equal_to{});
      check(tasks.enqueue({1, 0}, 3));
    }
  }, [&](int) { ++ticks; });
  check(calls == std::vector{1, 3} && ticks == 3 && tasks.size() == 1);
  tasks.run(2, [&](int fn) {
    check(fn == 4);
    tasks.clear(true);
  }, [](int) { check(false); });
  check(!tasks.contains(2) && tasks.size() == 0);
  FrameStats stats;
  stats.sample(500000000, false);
  stats.sample(1000000000, true);
  check(stats.work_fps == 2 && stats.render_fps == 1);
  FrameControl control;
  control.rate     = 1;
  control.critical = false;
  control.advance_fixed();
  check(control.skip());
  control.advance_fixed();
  check(!control.skip());
  control.fast = true;
  for (int i = 0; i < 11; ++i) {
    control.advance_fixed();
    check(control.skip() == (i < 10));
  }
  control.advance_auto(100, 0);
  check(control.automatic == 0);
  control.advance_auto(100, 30);
  check(control.automatic == 3);
  SlowObservers<int> obs;
  obs.add(20);
  obs.add(0);
  auto fps = [](int v) -> std::optional<int> {
    if (v) return v;
    return {};
  };
  check(obs.limit(60, fps) == 20);
  obs.remove([](int v) { return v == 20; });
  check(obs.limit(60, fps) == 60);
  // Frozen 9178663 MinGW sequence, first and last 1000 steps of 10000.
  auto bytes = engine::vfs::read_file_bytes((std::filesystem::path(__FILE__).parent_path() / "mt19937.bin").wstring());
  using Row  = std::array<std::uint64_t, 7>;
  check(bytes && bytes->size() == 2000 * sizeof(Row));
  Random      rng(12345);
  std::size_t offset{};
  for (int i = 0; i < 10000; ++i) {
    Row actual{
      std::uint64_t(rng.integer()),
      std::bit_cast<std::uint64_t>(rng.real(-5, 100)),
      std::uint64_t(rng.integer64()),
      std::bit_cast<std::uint64_t>(rng.real()),
      std::uint64_t(rng.integer(-340, 150)),
      std::uint64_t(rng.integer64(-2000, 4000)),
      std::uint64_t(i % 997 ? rng.seed() : rng.reseed())
    };
    if (i < 1000 || i >= 9000) {
      Row expected{};
      std::memcpy(expected.data(), bytes->data() + offset, sizeof(Row));
      offset += sizeof(Row);
      check(actual == expected);
    }
  }
}

void rendering() {
  using namespace engine::session;
  Matrices m;
  m.SetSize(1);
  check(m.palette(engine::math::identity()).size() == 1);
  auto skin = []<std::size_t N>() {
    SkinBuffer<N> b;
    b.resize(1);
    b.position(0, {2, 3, 4});
    b.blend(0, {0, 5, .25f});
    b.blend(0, {N - 1, 6, 0});
    SkinBatch result;
    b.expand(result);
    result.indices = {0};
    check(result.valid() && b.center().x == 1.5f && b.vertex(-1) == nullptr);
    auto& v = result.vertices[0];
    check(v.indices.x == 5 && v.weights.x == .25f);
    check((N == 2 ? v.weights.y : v.weights.w) == .75f && (N == 2 ? v.indices.y : v.indices.w) == 6);
    result.indices.push_back(1);
    check(!result.valid());
  };
  skin.operator()<2>();
  skin.operator()<4>();
  RenderQueue<int> q;
  q.add(1, true);
  q.add(2, false);
  q.add(3, true);
  std::vector<int> seq;
  q.render([&](bool x) { seq.push_back(x ? 10 : 20); }, [](int) {}, std::identity{}, [&](int i) { seq.push_back(i); });
  check(seq == std::vector{10, 2, 20, 3, 1});
  Fade fade;
  fade.start(2);
  check(fade.step() == 127 && fade.step() == 0 && fade.ended());
  fade.start(0, FadeDirection::in);
  check(fade.ended() && fade.alpha() == 255);
  check(hsv(0xff000000, {120, 255, 255}) == 0xff00ff00);
  check(fade_color(0xffffffff, {.5}) == 0x7f7f7f7f);
  std::array<engine::math::Vec2, 3> poly{
    {{0, 0}, {4, 0}, {0, 4}}
  };
  check(inside({1, 1}, poly) && !inside({3, 3}, poly));
  Triangle tri{
    {{0, 0, 0}, {0, 1, 0}, {1, 0, 0}}
  };
  check(crossing(
          {
            {.25f, .25f, -1},
            {.25f, .25f,  1}
  },
          tri
  )
          .has_value());
  check(transform_point({1, 2, 3, 1}, engine::math::identity()).z == 3);
}

namespace coordination {
using namespace engine;

struct Stage: stg::StageState {
  int seed{};

  Stage* GetMersenneTwister() { return this; }

  void Initialize(int value) { seed = value; }

  void SetMersenneTwisterSeed(int value) { seed = value; }

  int SeedRNG() { return seed = 111; }

  bool IsReplay() const { return replay; }

  void SetItemObjectPriority(int value) { items = value; }

  void SetShotObjectPriority(int value) { shots = value; }

  std::int64_t GetScore() const { return score; }

  void AddScore(std::int64_t n) { score += n; }

  void record(auto& data) { data.score = score; }

  auto restore(auto& data) { return score = data.score; }
};

struct Data {
  int          seed{}, *payload{};
  std::int64_t score{};

  void SetRandSeed(int n) { seed = n; }

  int GetRandSeed() const { return seed; }

  int* GetReplayKeyRecord() const { return payload; }
};

struct Keys {
  enum { STATE_REPLAY = 1, STATE_RECORD = 2 };

  int              mode{};
  std::vector<int> targets;

  void SetManageState(int value) { mode = value; }

  void AddTarget(int key) { targets.emplace_back(key); }

  bool ReadRecord(int v) const { return v == 1; }
};

struct Package {
  bool ended{};
  int  finished{};

  void SetEnd() { ended = true; }

  bool IsEnd() const { return ended; }

  void FinishCurrentStage() { ++finished; }
};

struct Controller {
  Stage*   stage{};
  Package* package{};
  int      calls{};

  auto GetStageInformation() { return stage; }

  auto GetPackageInformation() { return package; }

  auto GetStageController() { return this; }

  auto GetPlayerObject() { return this; }

  void Work() { ++calls; }

  void CloseScene() { ++calls; }

  void RenderToTransitionTexture() { ++calls; }
};

struct Ports {
  template<class T>
  using Ref                   = T*;
  using StgStageController    = Controller;
  using StgPackageController  = Controller;
  using StgPackageInformation = Package;
  using StgStageInformation   = Stage;
};

struct Host:
  script::StgControlBindings<Host, Ports>,
  script::StgPackageBindings<Host, Ports>,
  script::StgStageBindings<Host, Ports> {
  Controller *stageController_{}, *systemController_{}, *packageController_{};
  Host*       objManager_{};

  int GetRenderBucketCapacity() const { return 101; }

  struct ShotViewType {
    int id{};

    ShotViewType(Host&, int index): id(index) {}

    bool valid() const { return id == 1; }
  };

  Host& stage_objects() { return *this; }
};

struct System: stg::SystemState {
  bool IsPackageMode() const { return true; }

  void SetStgEnd() { ended = true; }
};

struct Script {
  std::vector<Script*>* running{};
  int                   calls{};

  bool IsEventExists(std::string_view) const { return true; }

  bool Run(std::string_view) {
    ++calls;
    if (running) running->clear();
    return true;
  }

  auto GetErrorMessage() const { return L"unexpected failure"; }
};

void run() {
  Host host;
  host.Func_AddScore(4);
  host.Func_ClosePackage();
  host.Func_SetShotRenderPriorityI(-1);
  check(!host.valid_priority(0) && host.Func_GetScore() == 0);
  Stage      stage;
  Package    package;
  Controller controller{&stage, &package};
  host.stageController_ = host.packageController_ = host.systemController_ = &controller;
  host.objManager_                                                         = &host;
  host.Func_SetItemRenderPriorityI(-1);
  host.Func_SetShotRenderPriorityI(101);
  check(stage.items == 60 && stage.shots == 50);
  host.Func_SetShotRenderPriorityI(100);
  check(stage.shots == 100);
  int shots{};
  for (int id: {-1, 1, std::numeric_limits<int>::max()}) host.shot_call(id, [&](auto&) { ++shots; });
  check(shots == 1);
  host.Func_AddScore(std::numeric_limits<double>::infinity());
  check(stage.score == 0);
  stage.score = std::numeric_limits<std::int64_t>::max() - 1;
  host.Func_AddScore(8);
  check(stage.score == std::numeric_limits<std::int64_t>::max());
  check(
    script::target_distance(
      {std::numeric_limits<int>::min(), std::numeric_limits<int>::min()},
      {std::numeric_limits<int>::max(), std::numeric_limits<int>::max()}
    )
    == std::numeric_limits<std::int64_t>::max()
  );
  host.Func_ClosePackage();
  check(package.ended);
  package.ended = false;

  Keys keys;
  stg::configure_keys(keys, true, std::array{256, 512});
  check(
    keys.mode == Keys::STATE_REPLAY && keys.targets == std::vector<int>{0, 1, 2, 3, 6, 7, 8, 9, 10, 4, 5, 256, 512}
  );
  Data record;
  int  saved{}, restored{};
  auto prepare = [&] {
    return stg::prepare_replay(stage, record, keys, 12345, [&] { ++saved; }, [&](auto) { ++restored; });
  };
  stage.score = 42;
  check(prepare() && record.seed == 12345 && saved == 1);
  stage.replay = true;
  stage.score  = 0;
  check(!prepare() && restored == 0);
  int payload{};
  record.payload = &payload;
  check(!prepare() && restored == 0);
  payload = 1;
  check(prepare() && saved == 1 && restored == 1 && stage.score == 42);
  check(stg::requested_areas({}).empty());

  System system;
  system.enter_stage([] {});
  stage.ended         = true;
  auto*       current = &controller;
  Controller* none{};
  auto        dispatch = [&] {
    stg::control_scene(system, current, current, none, none, [] { check(false); }, [](auto&) { return false; });
  };
  dispatch();
  check(system.scene == stg::Scene::package && stage.result == stg::Result::cleared && package.finished == 1);
  system.enter_save([] {});
  dispatch();
  check(system.scene == stg::Scene::save);

  std::vector<Script*> running;
  Script               first{&running}, removed;
  running = {&first, &removed};
  stg::finalize_scripts(running, [](auto) { check(false); });
  check(running.empty() && first.calls == 1 && removed.calls == 0);
}
}  // namespace coordination
}  // namespace

void concrete_objects() {
  namespace model = engine::dx;
  model::Device   context;
  model::DxScript client(context);
  auto&           pool = client.Objects();
  pool.SetMaxObject(32);
  check(model::dx_functions().size() == 222);
  auto primitive = client.Func_ObjPrimitive_Create(client.OBJ_PRIMITIVE_2D);
  check(primitive >= 0);
  client.Func_ObjPrimitive_SetVertexCount({primitive, 4});
  client.Func_ObjPrimitive_SetVertexPosition({primitive, 0, 12, 18, 1});
  auto v = client.Func_ObjPrimitive_GetVertexPosition({primitive, 0});
  check(v.size() == 3 && v[0] == 12 && v[1] == 18);
  auto label = client.Func_ObjText_Create();
  check(label >= 0 && static_cast<model::Text&>(*pool.GetObject(label)).GetTotalWidth() == 0);
  auto sound = client.Func_ObjSound_Create();
  check(sound >= 0 && !static_cast<model::Sound&>(*pool.GetObject(sound)).GetPlayer());
  client.DeleteObject(sound);
  auto obj = std::shared_ptr<model::Object>(std::make_unique<model::Object>());
  int  id  = pool.AddObject(obj);
  auto old = pool.world_.current(id);
  obj->tick.emplace([&] { pool.DeleteObject(id); });
  pool.WorkObject();
  check(obj->IsDeleted() && !pool.Exists(id));
  obj.reset();
  pool.WorkObject();
  check(!pool.world_.valid(id, old));
  client.ClearObject();
  check(!pool.Exists(primitive) && !pool.Exists(label));
}

void concrete_scene() {
  namespace game = engine::stg::game;
  game::Services services;
  auto*          original = &game::context();
  {
    game::SessionScope session(services);
    check(&game::context() == &services);
    game::StgSystemController controller;
    controller.Work();
    controller.Render();
    controller.Initialize(std::make_unique<game::StgSystemInformation>());
    check(controller.GetCommonDataManager() && !controller.GetStageController());
    controller.launch_scene(nullptr, nullptr, [](auto const&) { check(false); });
    check(controller.GetSystemInformation()->IsError() && !controller.GetPackageController());
    static_assert(std::has_virtual_destructor_v<game::StgMoveObject>);
    game::StgUserExtendSceneScript detached(nullptr);
    game::StgUserExtendSceneScript unstaged(&controller);
    game::StgShotManager           events(nullptr);
    events.SetDeleteEventEnableByType(-1, true);
    check(!events.EventsEnabled() && !events.IsDeleteEventEnable(-1) && !events.IsDeleteEventEnable(9999));
    events.SetDeleteEventEnableByType(game::StgStageShotScript::EV_DELETE_SHOT_FADE, true);
    check(events.EventsEnabled());
    events.SetDeleteEventEnableByType(game::StgStageShotScript::EV_DELETE_SHOT_FADE, false);
    check(!events.EventsEnabled());
    game::StgStageController stage(&controller);
    stage.Initialize(nullptr);
    check(!stage.GetStageInformation());
    game::StgStageScript                               script(nullptr);
    std::shared_ptr<game::StgStageScriptObjectManager> objects =
      std::make_unique<game::StgStageScriptObjectManager>(nullptr);
    objects->SetMaxObject(16);
    script.SetObjectManager(objects);
    auto id = objects->insert_shot(1, true, .5);
    check(id >= 0 && objects->Shot(id));
    game::ShotView shot(*objects, id);
    shot.SetDamage(11.25);
    check(shot.GetDamage() == 11.25);
    auto old = objects->Ticket(id);
    objects->DeleteObject(id);
    objects->WorkObject();
    check(!objects->Same(id, old));
    game::StgIntersectionManager hits(640, 480);
    hits.AddTarget(nullptr);
    hits.Work();
    check(hits.GetAllEnemyTargetPoint()->empty());
    game::StgItemManager items(&stage);
    check(items.GetDigitRenderer()->GetBlendType() == game::DirectGraphics::MODE_BLEND_ADD_ARGB);
    check(items.GetItemRenderer()->GetBlendType() == game::DirectGraphics::MODE_BLEND_ALPHA);
    game::StgShotDataList data;
    check(!data.GetTexture(-1) && !data.GetRenderer({.texture = 0, .blend = -1}) && !data.GetRendererList(100));
  }
  check(&game::context() == original);
}

namespace {
void common_data() {
  using Manager = engine::runtime::ScriptCommonDataManager;
  using Field   = engine::world::FieldSlotCache<engine::script::ScriptValue>;

  struct Client final: engine::runtime::ScriptClientBase {
    Field* read{};
    double result{};

    Client() {
      check(!GetCommonDataManager()->ExclusiveMainThread());
      commonDataManager_ = std::make_unique<Manager>(engine::runtime::client_thread_id());
      add_function("ProbeRead", [](engine::script::VirtualMachine* vm, int n, engine::script::ScriptValue const* args) {
        auto& self  = *static_cast<Client*>(vm->data);
        self.read   = &vm->data_field_site();
        self.result = Func_GetAreaCommonData(vm, n, args).as_real();
        return engine::script::ScriptValue{};
      }, 3);
    }
  } script;

  script.SetSource(std::string(R"(
    @Read { ProbeRead("a", "k", -1); }
    @Write { SetAreaCommonData("a", "k", 7); }
    @Default { SetCommonData("k", 13); SetScriptResult(GetCommonData("k", -1)); }
  )"));
  script.Compile();
  auto& manager = *script.GetCommonDataManager();
  check(manager.ExclusiveMainThread());
  manager.CreateArea("a");
  auto area    = manager.GetData("a");
  auto read    = [&](double expected) { check(script.Run("Read") && script.result == expected); };
  auto invalid = [&] { check(script.read->slot && script.read->epoch != manager.StructureEpoch()); };
  auto epoch   = manager.StructureEpoch();
  read(-1);
  check(!script.read->slot);
  check(script.Run("Write"));
  read(7);
  auto* slot = script.read->slot;
  check(slot && script.read->matches(&script.read->area_held, script.read->key_held, epoch, &manager.GetLock()));
  check(!script.read->matches(&script.read->area_held, script.read->key_held, epoch, nullptr));
  area->SetValue("k", script.CreateRealValue(8));
  area->SetValue("other", script.CreateRealValue(9));
  read(8);
  check(manager.StructureEpoch() == epoch && script.read->slot == slot);
  area->DeleteValue("k");
  invalid();
  read(-1);
  check(!script.read->slot);
  check(script.Run("Write"));
  read(7);
  engine::record::RecordBuffer record;
  area->WriteRecord(record);
  area->Clear();
  invalid();
  read(-1);
  area->SetValue("k", script.CreateRealValue(3));
  read(3);
  check(area->ReadRecord(record));
  invalid();
  read(7);
  manager.CopyArea("a", "");
  invalid();
  read(-1);
  check(script.Run("Write"));
  read(7);
  manager.SetData("a", area);
  invalid();
  read(7);
  manager.SetDefaultAreaName("a");
  invalid();
  check(script.Run("Default") && script.GetResultValue().as_real() == 13);
  read(13);
  {
    Manager::SharedAccessScope shared(manager);
    check(!manager.ExclusiveMainThread());
    {
      Manager::SharedAccessScope nested(manager);
      check(!manager.ExclusiveMainThread());
    }
    std::jthread worker([&] {
      check(!manager.ExclusiveMainThread());
      for (int i = 0; i < 1000; ++i) area->SetValue("k", engine::script::ScriptValue(nullptr, 13.));
    });
    for (int i = 0; i < 100; ++i) read(13);
  }
  check(manager.ExclusiveMainThread());
  std::shared_ptr<engine::runtime::ScriptCommonData> imported = std::make_unique<engine::runtime::ScriptCommonData>();
  imported->Copy(area);
  manager.SetData("a", imported);
  invalid();
  read(13);
  check(!script.read->slot);
  imported->DeleteValue("k");
  read(-1);
  manager.SetData("a", area);
  read(13);
  area->Copy(imported);
  invalid();
  read(-1);
  check(script.Run("Write"));
  read(7);
  manager.Clear();
  invalid();
  read(-1);
}
}  // namespace

int main() {
  common_data();
  concrete_scene();
  concrete_objects();
  native::run();
  native::review();
  native::scenes();
  coordination::run();
  std::println("Native STG bindings, replay boundaries and reentrant scene coordination passed");
  namespace fs = std::filesystem;
  auto root    = fs::temp_directory_path()
               / ("dnc-components-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directory(root));
  native_hosts(root);
  fixture_dx::files(root);
  fixture_dx::objects();
  fixture_dx::catalogs();
  std::println("Native catalogs, object callbacks, bindings and file operations passed");
  records(root);
  utility_cases();
  configs(root);
  check(fs::remove_all(root) == 5);
  std::println("Record, utility, key replay and configuration passed");
  clients();
  runtimes();
  rendering();
  text_cases();
  mesh_cases();
  shader_cases();
  std::println("Layout, Elfreina, shader state, clients, runtime and rendering passed");
}
