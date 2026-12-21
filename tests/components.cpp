import std;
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
}  // namespace

int main() {
  text_cases();
  mesh_cases();
  shader_cases();
  std::println("Layout, Elfreina and shader state passed");
}
