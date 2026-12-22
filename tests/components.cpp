import std;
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

void mesh_cases() {
  using namespace engine::mesh;
  auto raw    = fixture();
  auto parsed = parse_elfreina(raw);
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
}  // namespace

int main() {
  namespace fs = std::filesystem;
  auto root    = fs::temp_directory_path()
               / ("dnc-components-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  check(fs::create_directory(root));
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
