#ifdef _WIN32
#  include <version>
#  include <windows.h>
#else
import dnc.engine.graphics.shot;
import dnc.engine.graphics.pair;
#endif
import std;
import dnc.vendor.quadmath;
import dnc.engine.core.callback;
import dnc.engine.core.archive;
import dnc.engine.core.record;
import dnc.engine.core.directory;
import dnc.engine.asset.unicode;
import dnc.engine.asset.image;
import dnc.engine.graphics.shader;
import dnc.engine.stg.shot;
import dnc.engine.session.entity;
import dnc.engine.session.preload;
import dnc.test.fixture;
import dnc.app.diagnostic;
import dnc.engine.core.type;
import dnc.engine.sim.world;
import dnc.engine.simd;
import dnc.engine.stg.game;
import dnc.engine.stg.metadata;
import dnc.engine.sim.ecs;
import dnc.engine.script;
import dnc.engine.script.host;
import dnc.engine.core.job;
import dnc.engine.script.bind;
import dnc.engine.core.math;
import dnc.engine.session.dx;
import dnc.engine.session.render_session;
import dnc.engine.audio;
import dnc.engine.audio.sound;
import dnc.engine.script.vm;
import dnc.engine.session.vfs_host;
import dnc.engine.core.utility;
import dnc.engine.script.native;
import dnc.engine.script.client;

namespace chrono = std::chrono;
namespace fs     = std::filesystem;
namespace ranges = std::ranges;
namespace views  = std::views;

namespace fixture {
using namespace engine::script;
using engine::runtime::function;
using engine::runtime::script_machine;
using engine::runtime::script_type_manager;
using engine::runtime::ScriptEngineCache;
using engine::runtime::value;
using engine::utility::PathProperty;
using telemetry::script_hooks;
engine::runtime::VfsHost files(PathProperty::module_directory());

class ScriptClientBase: public engine::runtime::ScriptClientBase {
 public:
  explicit ScriptClientBase(DialectProfile mode = {}):
    engine::runtime::ScriptClientBase({.files = &files, .hooks = script_hooks()}, mode) {}
};

class script_engine: public ::engine::script::CompiledScript {
 public:
  class Installation: public CompiledScript::Installation {
   public:
    explicit Installation(::engine::script::Runtime& runtime): CompiledScript::Installation(runtime, script_hooks()) {}
  };

  script_engine(
    script_type_manager*             types,
    std::string const&               source,
    int                              count,
    function const*                  functions,
    ::engine::script::DialectProfile profile = {}
  ):
    CompiledScript(script_hooks()) {
    [[maybe_unused]] auto const compiled =
      compile(*types, source, {functions, static_cast<std::size_t>(count)}, {}, profile);
  }

  script_engine(
    script_type_manager*             types,
    std::vector<char> const&         source,
    int                              count,
    function const*                  functions,
    ::engine::script::Cache          cache   = {},
    ::engine::script::DialectProfile profile = {}
  ):
    CompiledScript(script_hooks()) {
    [[maybe_unused]] auto const compiled =
      compile(*types, source, {functions, static_cast<std::size_t>(count)}, std::move(cache), profile);
    need_source = CompiledScript::need_source();
  }

  bool need_source{};
};

struct ScriptString {
  value cell;
};

struct BindingAdapter {
  static constexpr unsigned max_direct_args = ::engine::script::max_direct_args;
  using Entry                               = function;
  using Kind                                = ::engine::script::Kind;

  template<class T>
  static constexpr bool scalar = std::is_same_v<T, double>
                              || std::is_same_v<T, float>
                              || std::is_same_v<T, int>
                              || std::is_same_v<T, unsigned>
                              || std::is_same_v<T, std::int64_t>
                              || std::is_same_v<T, bool>;

  template<class T>
  static consteval auto kind() -> Kind {
    if constexpr (std::is_same_v<T, ScriptString>) return Kind::array;
    else if constexpr (std::is_same_v<T, bool>) return Kind::boolean;
    else if constexpr (scalar<T>) return Kind::real;
    else if constexpr (std::is_void_v<T> || std::is_same_v<T, value>) return Kind::empty;
    else return Kind::array;
  }

  template<class T>
  static decltype(auto) decode(value const& arg) {
    if constexpr (std::is_same_v<T, value const&>) return (arg);
    else if constexpr (std::is_same_v<T, std::wstring>) return arg.as_string();
    else if constexpr (std::is_same_v<T, bool>) return arg.as_boolean();
    else {
      static_assert(scalar<T>);
      return static_cast<T>(arg.as_real());
    }
  }

  template<class Host, class T>
  static auto encode(script_machine& vm, T result) -> value {
    if constexpr (std::is_same_v<T, ScriptString>) return std::move(result.cell);
    else if constexpr (std::is_same_v<T, value>) return result;
    else if constexpr (std::is_same_v<T, bool>) return value(vm.get_engine()->get_boolean_type(), result);
    else if constexpr (scalar<T>) return value(vm.get_engine()->get_real_type(), static_cast<double>(result));
    else if constexpr (std::is_same_v<T, std::wstring>) return value(vm.get_engine()->get_string_type(), result);
    else if constexpr (std::is_same_v<T, std::vector<double>>)
      return static_cast<Host*>(vm.data)->create_real_array_value(result);
    else if constexpr (std::is_same_v<T, std::vector<value>>)
      return static_cast<Host*>(vm.data)->create_value_array_value(result);
    else return static_cast<Host*>(vm.data)->create_string_array_value(result);
  }

  template<class Host, auto fn, class R, class... Args>
  struct Thunk {
    template<class T>
    static constexpr bool     context  = std::is_same_v<T, Host&> || std::is_same_v<T, script_machine&>;
    static constexpr unsigned contexts = (0u + ... + static_cast<unsigned>(context<Args>));
    static constexpr unsigned arity    = sizeof...(Args) - contexts;

    template<class T, std::size_t I, class Input>
    static decltype(auto) argument(void* owner, script_machine* vm, Input const* args) {
      static_assert(context<T> == (I < contexts), "Context parameters must precede script arguments");
      if constexpr (std::is_same_v<T, Host&>) return *static_cast<Host*>(owner);
      else if constexpr (std::is_same_v<T, script_machine&>) {
        if constexpr (std::is_same_v<Input, value>) return *vm;
        else return *static_cast<Host*>(owner)->machine_;
      } else if constexpr (std::is_same_v<Input, value>) return decode<T>(args[I - contexts]);
      else return static_cast<T>(args[I - contexts]);
    }

    template<class Input, std::size_t... I>
    static auto invoke(void* owner, script_machine* vm, Input const* args, std::index_sequence<I...>) -> R {
      if constexpr (std::is_member_function_pointer_v<decltype(fn)>)
        return (static_cast<Host*>(owner)->*fn)(argument<Args, I>(owner, vm, args)...);
      else return fn(argument<Args, I>(owner, vm, args)...);
    }

    static auto boxed(script_machine* vm, int, value const* args) -> value {
      if constexpr (std::is_void_v<R>) {
        invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
        return {};
      } else if constexpr (std::is_same_v<R, value>) {
        return invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
      } else {
        auto result = invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
        if (vm->get_error()) return {};
        return encode<Host>(*vm, std::move(result));
      }
    }

    static auto direct(void* owner, double const* args) -> double {
      if constexpr (std::is_void_v<R>) {
        invoke(owner, nullptr, args, std::index_sequence_for<Args...>{});
        return 0.;
      } else return static_cast<double>(invoke(owner, nullptr, args, std::index_sequence_for<Args...>{}));
    }
  };

  template<class Host, auto fn, class R, class... Args>
  static consteval auto make(std::string_view name, ::engine::script::ScriptFn attr) -> Entry {
    using Call = Thunk<Host, fn, R, Args...>;
    Entry entry(name, Call::boxed, Call::arity, attr.numeric);
    entry.leaf        = attr.leaf;
    entry.effects     = attr.effects(name);
    entry.return_kind = kind<R>();
    if constexpr (
      Call::arity <= max_direct_args
      && ((Call::template context<Args> || scalar<Args>) && ...)
      && (std::is_void_v<R> || scalar<R>)
    )
      if (attr.leaf && attr.numeric == NumericBinding::none) entry.direct = Call::direct;
    return entry;
  }
};

template<int num>
class constant {
 public:
  static value invoke(script_machine* machine, int, value const*) {
    return value(machine->get_engine()->get_real_type(), (double) num);
  }

  static constexpr LiteralBinding func{invoke, num};
};
}  // namespace fixture

extern "C" double dnc_round_product_sum(double, double, double);

namespace {
using namespace engine::script;

void check(bool ok, std::source_location where = std::source_location::current()) {
  if (!ok) {
    std::print(std::cerr, "script test line {:d}\n", where.line());
    std::terminate();
  }
}

template<class Range>
consteval auto binding_index(Range const& range, std::string_view name) -> std::size_t {
  for (std::size_t i = 0; i < range.size(); ++i)
    if (range[i].name == name) return i;
  return range.size();
}

enum class ProbeConstant { first = 41, null_value[[= ScriptConst{.name = "NULL"}]] = 0 };

struct ProbeHost {
  int base{10};

  [[= ScriptFn{.name = "Add", .leaf = true}]] auto add(int a, double b) const -> double { return base + a + b; }

  [[= ScriptFn{.leaf = true}]] static auto test(ProbeHost& host, unsigned n) -> bool {
    return n == static_cast<unsigned>(host.base);
  }

  [[= ScriptFn{}]] static auto text(fixture::script_machine&, std::wstring s) -> std::wstring { return s; }

  [[= ScriptFn{.name = "Set", .leaf = true}]] auto set(bool x) -> void { base = x ? 1 : 0; }

  [[= ScriptFn{.name = "Digits", .leaf = true}]] static double
    digits(int a, int b, int c, int d, int e, int f, int g, int h, int i) {
    return a * 100000000 + b * 10000000 + c * 1000000 + d * 100000 + e * 10000 + f * 1000 + g * 100 + h * 10 + i;
  }
};

struct OverloadProbe {
  [[= ScriptFn{}]] auto Overload(int value) const noexcept -> double { return value; }

  [[= ScriptFn{}]] auto Overload(int value, double extra) const -> double { return value + extra; }
};

struct ScalarProbe {
  [[= ScriptFn{.leaf = true, .fx = Effects{.allocates = true}}]] auto
    Blend(ScriptValue const& left, ScriptValue const&, double) -> ScriptValue {
    return left;
  }

  [[= ScriptScalarFn{}]] auto Blend(double left, double right, double t) -> double { return left + (right - left) * t; }
};

constexpr auto scalar_bindings = collect_bindings<ScalarProbe, DxAdapter>();
static_assert(scalar_bindings.size() == 1 && scalar_bindings[0].scalar_overload && scalar_bindings[0].arguments == 3);
static_assert(scalar_bindings[0].name == "Blend" && scalar_bindings[0].effects.allocates);

constexpr auto overload_bindings = collect_bindings<OverloadProbe, fixture::BindingAdapter>();
static_assert(
  overload_bindings.size() == 2 && overload_bindings[0].arguments == 1 && overload_bindings[1].arguments == 2
);
constexpr auto variadic_overlap = [] {
  NativeFunction fixed{"Overlap", callback{}, 2};
  NativeFunction variadic{"Overlap", callback{}, 1};
  variadic.variadic = true;
  return std::array{fixed, variadic};
}();
static_assert(binding_conflict(variadic_overlap[0], variadic_overlap[1]));
static_assert(binding_conflict(variadic_overlap[0], variadic_overlap[0]));
static_assert(!binding_conflict(overload_bindings[0], overload_bindings[1]));

void check_streams() {
  auto ph3          = DialectProfile::ph3_woo_default();
  ph3.semantics.rng = RngMode::ph3_mt_u32;
  engine::runtime::ScriptClientBase classic{
    {.files = &fixture::files, .hooks = fixture::script_hooks(), .seed = 5489u, .dialect = ph3}
  };
  check(
    classic.set_source("@Test { SetScriptResult([rand(0,1),rand(0,1)]); }")
    && classic.compile_source_unit()
    && classic.run_script("Test")
  );
  auto const       draws = classic.get_result_value();
  constexpr double scale{1. / 4294967295.};
  check(draws.index_as_array(0).as_real() == 3499211612u * scale);
  check(draws.index_as_array(1).as_real() == 581869302u * scale);
  // ver-tcl RandProvider, seed 314159. Compare IEEE-754 bits rather than rounded script output.
  constexpr std::array<std::uint64_t, 16> bits{
    0x3fe29c0696ff65a7ULL,
    0x3fee9a6ae47473b4ULL,
    0x3fdca24a25b05afdULL,
    0x3fd2635a6c701fe4ULL,
    0x3feabee124be150aULL,
    0x3fd1e067db3ebeadULL,
    0x3fea769a62c74284ULL,
    0x3fb3326191a48881ULL,
    0x3fc8a79533891715ULL,
    0x3fe383c9d9a9bba3ULL,
    0x3fea1d33d8686b29ULL,
    0x3fd26cf889b8b483ULL,
    0x3fcaf246573d3d38ULL,
    0x3feb1d3b41a3f30dULL,
    0x3fbb156dba54e071ULL,
    0x3fe9ccfd72152daeULL
  };
  constexpr std::array<int, 16> integers{37, 82, 21, 1, 68, 0, 67, -23, -9, 40, 65, 1, -7, 69, -20, 64};
  for (auto profile: {DialectProfile::ph3sx_default(), DialectProfile::zlabel_default()}) {
    for (auto fn: {"rand", "rand_int", "prand", "prand_int"}) {
      engine::runtime::ScriptClientBase script(
        {.files = &fixture::files, .hooks = fixture::script_hooks(), .seed = 314159u ^ 0xc3c3c3c3u, .dialect = profile}
      );
      bool        integral = std::string_view(fn).ends_with("int");
      std::string code     = "@Test { psrand(314159); let results = [";
      for (std::size_t i{}; i < bits.size(); ++i) {
        if (i) code += ",";
        code += fn;
        code += integral ? "(-33,87)" : "(0,1)";
      }
      code         += "]; SetScriptResult(results); }";
      auto const ok = script.set_source(code) && script.compile_source_unit() && script.run_script("Test");
      if (!ok)
        std::println(std::cerr, "RNG {} {}", fn, engine::text::to_utf8(script.error_message_text()).value_or(""));
      check(ok);
      auto result = script.get_result_value();
      check(result.length_as_array() == 16);
      for (unsigned i{}; i < bits.size(); ++i) {
        auto x = result.index_as_array(i);
        if (integral) check(x.as_int() == integers[i]);
        else check(std::bit_cast<std::uint64_t>(x.as_real()) == bits[i]);
      }
    }
  }
  engine::runtime::ScriptClientBase client(
    {.files   = &fixture::files,
     .hooks   = fixture::script_hooks(),
     .seed    = 314159u ^ 0xc3c3c3c3u,
     .dialect = DialectProfile::zlabel_default()}
  );
  check(
    client.set_source(R"(@Test {
   psrand(314159);
   assert(prand(9,9)==9 && pchoose([1,2,3,4,5])==3,"choice");
   psrand(314159);
   assert(shuffle([1,2,3,4,5])==[3,5,2,1,4] && pshuffle([1,2,3,4,5])==[3,5,2,1,4],"shuffle");
   psrand(314159);
   assert(prand_int_array(4,-33,87)==[37,82,21,1],"array");
 })")
    && client.compile_source_unit()
    && client.run_script("Test")
  );
  for (auto n: {2u, 17u, 64u, 257u}) {
    auto const                        typed = DialectProfile::zlabel_default();
    engine::runtime::ScriptClientBase shuffled{
      {.files = &fixture::files, .hooks = fixture::script_hooks(), .dialect = typed}
    };
    std::vector<unsigned> indices;
    std::string           code{"@Test { psrand(314159); reset_count_prand(); let result = pshuffle(["};
    for (unsigned i{}; i < n; ++i) {
      indices.push_back(i);
      if (i) code += ',';
      code += std::to_string(i);
    }
    code += "]); assert(count_prand()==" + std::to_string(n - 1) + ",\"draw count\"); SetScriptResult(result); }";
    check(shuffled.set_source(code) && shuffled.compile_source_unit() && shuffled.run_script("Test"));
    auto result = shuffled.get_result_value();
    check(result.length_as_array() == n);
    engine::runtime::ScriptRandom reference{314159u};
    reference.set_mode(typed.semantics.rng);
    for (unsigned i{}; i < n; ++i) {
      auto const pos = i + 1 == n ? 0u : static_cast<unsigned>(reference.get_real(0, n - .0000001 - i));
      check(pos < indices.size() && result.index_as_array(i).as_int() == indices[pos]);
      indices.erase(indices.begin() + pos);
    }
  }
}

auto control_host(engine::stg::game::Services& device, engine::stg::game::StgStageScript& stage) -> void {
  namespace game = engine::stg::game;
  auto& host{device.control};
  check(!stage.AddArchiveFile("pack", 123) && !stage.SaveSnapShotA3("image", 0, 0, 2, 2, 3));
  host.mount_at.emplace([](std::string const& path, std::uint64_t offset) {
    return path == "pack" && offset == 4294967299ull;
  });
  host.archive_paths.emplace([](std::string const& path, bool full) {
    return std::vector<std::string>{path + (full ? "/data/shot" : "/shot")};
  });
  host.default_title.emplace([] { return std::string{"title"}; });
  std::string title;
  host.set_title.emplace([&](std::string const& text) { title = text; });
  host.size_index.emplace([] { return 2; });
  host.window_sizes.emplace([] {
    return std::vector<game::WindowSize>{
      { 640, 480},
      { 960, 720},
      {1280, 960}
    };
  });
  host.key_mapping.emplace([](int key) { return game::KeyMapping{key + 10, key + 20}; });
  host.fast_mode.emplace([] { return true; });
  host.update_time.emplace([] { return 7; });
  host.render_time.emplace([] { return 9; });
  device.fps.emplace([](bool work) { return work ? 60.f : 55.f; });
  host.render_fps.emplace([] { return 30.f; });
  bool focused{true}, enabled{};
  host.focused.emplace([&] { return focused; });
  host.set_unfocused.emplace([&](bool value) { enabled = value; });
  bool range{}, object{};
  host.render_range.emplace([&](std::string const& name, int first, int last, bool clear) {
    range = name == "a" && first == 3 && last == 7 && clear;
  });
  host.render_object.emplace([&](std::string const& name, int id, bool clear) {
    object = name == "b" && id == 23 && !clear;
  });
  host.snapshot.emplace([&](std::string const& path, game::RECT area, int format) {
    if (path == "all")
      return !area.left
          && !area.top
          && area.right == device.get_screen_width()
          && area.bottom == device.get_screen_height()
          && !format;
    return area.left == 1
        && area.top == 2
        && area.right == 31
        && area.bottom == 42
        && ((path == "crop" && !format) || (path == "format" && format == 3));
  });
  check(stage.AddArchiveFile("pack", 4294967299ll) && !stage.AddArchiveFile("pack", 3));
  check(stage.GetArchiveFilePathList("pack", true).front() == "pack/data/shot");
  check(stage.GetArchiveFilePathList("pack", false).front() == "pack/shot");
  check(stage.GetConfigWindowTitle() == "title" && stage.GetConfigWindowSizeIndex() == 2);
  check(stage.GetConfigWindowSizeList().index_as_array(2).index_as_array(1).as_int() == 960);
  check(stage.GetConfigVirtualKeyMapping(5).index_as_array(1).as_int() == 25);
  stage.SetWindowTitle("next");
  check(title == "next" && stage.IsEngineFastMode());
  check(stage.Func_GetCurrentFps() == 60 && stage.GetCurrentUpdateFps() == 60 && stage.GetCurrentRenderFps() == 30);
  check(stage.GetLastFrameUpdateSpeed() == 7 && stage.GetLastFrameRenderSpeed() == 9);
  stage.SetEnableUnfocusedProcessing(true);
  check(enabled && stage.IsWindowFocused() && !host.focus_event());
  focused = false;
  check(!stage.IsWindowFocused() && host.focus_event() == 10000 && !host.focus_event());
  focused = true;
  check(host.focus_event() == 10001 && !host.focus_event());
  stage.SetEnableUnfocusedProcessing(false);
  check(!enabled);
  stage.RenderToTextureA2("a", 3, 7, true);
  stage.RenderToTextureB2("b", 23, false);
  check(range && object);
  check(stage.Func_SaveSnapShotA1("all").as_boolean() && !stage.Func_SaveSnapShotA1("bad").as_boolean());
  check(stage.Func_SaveSnapShotA2({"crop", 1, 2, 31, 42}).as_boolean());
  check(stage.SaveSnapShotA3("format", 1, 2, 31, 42, 3) && !stage.SaveSnapShotA3("format", 1, 2, 31, 42, 4));
  host = {};
}

auto zlabel_sprite_animation(engine::dx::Device& device) -> void {
  engine::runtime::TextureCatalog textures;
  engine::dx::DxScript            client{device};
  client.set_max_object(32);
  auto const image{engine::dx::dx_texture(client.ports_, textures.target("sheet", {32, 32}, true).entry)};
  check(client.set_source(R"(
    @Start {
      let s = GetScriptArgument(0);
      assert(LOOP_FORWARD == 0 && LOOP_BACKWARD == 1, "direction constants");
      assert(LOOP_FORWARD_BACKWARD == 2 && LOOP_BACKWARD_FORWARD == 3, "loop constants");
      assert(ObjSpriteAnim_GetAnimationID(s) == -1 && !ObjSpriteAnim_IsAnimating(s), "idle");
      ObjSpriteAnim_AddAnimationFrame(s,5,2,[2,4,10,12]);
      ObjSpriteAnim_AddAnimationFrame(s,5,1,12,8,20,16);
      ObjSpriteAnim_AddAnimationFrame(s,9,1,[0,0,1,1]);
      ObjSpriteAnim_StartAnimation(s,5,false);
      assert(ObjSpriteAnim_GetAnimationID(s) == 5 && ObjSpriteAnim_IsAnimating(s), "started");
      assert(!ObjSpriteAnim_IsReversedAnimation(s) && ObjSpriteAnim_IsCompleteAnimation(s), "initial counters");
      assert(ObjSpriteAnim_IsCompleteLoop(s) && ObjSpriteAnim_IsCompleteFrame(s), "initial boundary");
    }
    @Pause {
      let s = GetScriptArgument(0);
      assert(!ObjSpriteAnim_IsCompleteFrame(s) && !ObjSpriteAnim_IsCompleteLoop(s), "holding frame");
      ObjSpriteAnim_PauseAnimation(s);
      assert(!ObjSpriteAnim_IsAnimating(s) && ObjSpriteAnim_GetAnimationID(s) == 5, "paused");
      SetScriptResult(Obj_Clone(s));
    }
    @Resume {
      let s = GetScriptArgument(0);
      ObjSpriteAnim_ResumeAnimation(s);
      assert(ObjSpriteAnim_IsAnimating(s) && !ObjSpriteAnim_IsCompleteFrame(s), "resume in frame");
    }
    @Reverse {
      let s = GetScriptArgument(0);
      assert(ObjSpriteAnim_IsCompleteLoop(s) && !ObjSpriteAnim_IsCompleteAnimation(s), "loop boundary");
      assert(ObjSpriteAnim_IsAnimating(s), "default unlimited");
      ObjSpriteAnim_StartAnimation(s,5,true,2);
      ObjSpriteAnim_ClearAnimation(s,9);
      assert(ObjSpriteAnim_IsReversedAnimation(s) && ObjSpriteAnim_IsAnimating(s), "reverse");
    }
    @Finish {
      let s = GetScriptArgument(0);
      assert(!ObjSpriteAnim_IsAnimating(s) && ObjSpriteAnim_GetAnimationID(s) == 5, "loop limit");
      assert(ObjSpriteAnim_IsCompleteLoop(s) && !ObjSpriteAnim_IsCompleteAnimation(s), "limit counters");
      ObjSpriteAnim_StopAnimation(s);
      ObjSpriteAnim_ResumeAnimation(s);
      assert(!ObjSpriteAnim_IsAnimating(s) && !ObjSpriteAnim_IsReversedAnimation(s), "stop");
      assert(ObjSpriteAnim_GetAnimationID(s) == -1 && ObjSpriteAnim_IsCompleteAnimation(s), "reset");
      ObjSpriteAnim_StartAnimation(s,5,false);
      assert(ObjSpriteAnim_IsAnimating(s), "stop keeps frames");
      ObjSpriteAnim_ClearAnimation(s,5);
      assert(!ObjSpriteAnim_IsAnimating(s) && ObjSpriteAnim_GetAnimationID(s) == -1, "clear current");
      ObjSpriteAnim_StartAnimation(s,5,true);
      assert(!ObjSpriteAnim_IsAnimating(s) && ObjSpriteAnim_IsReversedAnimation(s), "missing sequence");
    }
    @Clear {
      let s = GetScriptArgument(0);
      ObjSpriteAnim_StartAnimation(s,9,false);
      assert(ObjSpriteAnim_IsAnimating(s), "independent sequences");
      ObjSpriteAnim_ClearAllAnimation(s);
      assert(ObjSpriteAnim_GetAnimationID(s) == -1 && !ObjSpriteAnim_IsAnimating(s), "clear all");
      ObjSpriteAnim_StartAnimation(s,5,false);
      assert(!ObjSpriteAnim_IsAnimating(s), "all sequences gone");
    }
    @InvalidRect {
      ObjSpriteAnim_AddAnimationFrame(GetScriptArgument(0),1,2,[1,2,3]);
    }
  )"));
  check(client.compile_source_unit());
  auto run = [&](int id, std::string event) -> void {
    check(client.set_argument_value(engine::script::ScriptValue::integer(id)));
    if (!client.run_script(event)) {
      std::println(std::cerr, "{}: {}", event, engine::text::to_utf8(client.error_message_text()).value_or(""));
      check(false);
    }
  };
  auto check_rect = [&](int id, bool first) -> void {
    auto* sprite{client.get_object_pointer(id)->prim_part()};
    auto  uv = [&](int index) -> engine::math::Vec2 {
      if (sprite->flat())
        return static_cast<engine::dx::Plane*>(sprite)->buffer.vertices()[static_cast<std::size_t>(index)].texcoord;
      return static_cast<engine::dx::Billboard*>(sprite)->buffer.vertices()[static_cast<std::size_t>(index)].texcoord;
    };
    check(uv(0) == engine::math::Vec2{first ? 2.f / 32 : 12.f / 32, first ? 4.f / 32 : 8.f / 32});
    check(uv(3) == engine::math::Vec2{first ? 10.f / 32 : 20.f / 32, first ? 12.f / 32 : 16.f / 32});
  };
  for (int type: {client.ZL_OBJ_SPRITE_2D, client.ZL_OBJ_SPRITE_3D}) {
    auto const id{client.Func_ObjPrimitive_Create(type)};
    check(id >= 0 && client.Func_Obj_GetType(id) == type);
    client.get_object_pointer(id)->prim_part()->image = image;
    run(id, "Start");
    client.work_object();
    check_rect(id, true);
    run(id, "Pause");
    auto const copy{static_cast<int>(client.get_result_value().as_int())};
    check(copy >= 0 && copy != id && client.Func_Obj_GetType(copy) == type);
    client.work_object();
    check_rect(copy, true);
    run(id, "Resume");
    client.work_object();
    check_rect(id, true);
    check(client.sprite_is_complete_frame(id) && !client.sprite_is_complete_loop(id));
    client.work_object();
    check_rect(id, false);
    run(id, "Reverse");
    for (int loop{}; loop < 2; ++loop) {
      client.work_object();
      check_rect(id, false);
      client.work_object();
      check_rect(id, true);
      check(!client.sprite_is_complete_frame(id));
      client.work_object();
      check_rect(id, true);
      check(client.sprite_is_complete_loop(id) && client.sprite_is_animating(id) == (loop == 0));
    }
    client.work_object();
    check_rect(id, true);
    run(id, "Finish");
    check(!client.sprite_is_animating(copy) && !client.sprite_is_reversed_animation(copy));
    run(copy, "Resume");
    client.work_object();
    check(client.sprite_is_complete_frame(copy));
    client.work_object();
    check_rect(copy, false);
    run(copy, "Clear");
    client.sprite_add_animation_frame(id, 0, 0, 12, 8, 20, 16);
    client.sprite_start_animation(id, 0, false, 1);
    client.set_object_active(id, false);
    client.work_object();
    check(client.sprite_is_animating(id));
    check_rect(id, true);
    client.set_object_active(id, true);
    client.work_object();
    check(!client.sprite_is_animating(id));
    check_rect(id, false);
  }
  auto const primitive{client.Func_ObjPrimitive_Create(client.ZL_OBJ_PRIMITIVE_2D)};
  client.sprite_add_animation_frame(primitive, 1, 1, 0, 0, 2, 2);
  client.sprite_start_animation(primitive, 1, false);
  check(client.sprite_get_animation_id(primitive) == 0 && !client.sprite_is_animating(primitive));
  check(!client.sprite_is_complete_frame(-1) && !client.sprite_is_complete_loop(-1));
  check(!client.run_script("InvalidRect") && client.is_error());
}

auto zlabel_simulation(engine::dx::Device& device) -> void {
  engine::dx::DxScript client{device};
  client.set_max_object(32);
  check(client.set_source(R"(
    @Spline {
      let s = ObjSpline_Create();
      assert(OBJ_SPLINE == 1 && Obj_GetType(s) == OBJ_SPLINE, "spline type");
      assert(ObjSpline_GetNodeCount(s) == 0 && ObjSpline_GetArcLength(s,1) == 0, "empty");
      assert(ObjSpline_LerpArc(s,0.5) == [0.0,0.0,0.0,0.0,0.0,0.0], "empty sample");
      ObjSpline_AddNode(s,0,0,0,4);
      assert(ObjSpline_Lerp(s,1) == [0.0,0.0,0.0,0.0,4.0,0.0], "single node");
      ObjSpline_AddNode(s,4,0,0,0,-4,0);
      assert(ObjSpline_Lerp(s,0.5) == [2.0,1.0,0.0,6.0,0.0,0.0], "Hermite derivative");
      assert(abs(ObjSpline_GetArcLength(s,2)-4.879528007650499) < 0.0000001, "20 chords");
      ObjSpline_Align(s);
      assert(ObjSpline_GetNode(s,1)[3] == 4 && ObjSpline_GetArcLength(s,1) == 4, "aligned line");
      ObjSpline_SetNode(s,1,2,0,0,0,0,0);
      ObjSpline_AddNode(s,8,0);
      ObjSpline_Align(s);
      assert(ObjSpline_GetNodeCount(s) == 3 && ObjSpline_GetNode(s,0)[3] == 0, "first tangent");
      assert(ObjSpline_GetNode(s,1)[3] == 4 && ObjSpline_GetNode(s,2)[3] == 8, "other tangents");
      assert(ObjSpline_Lerp(s,0.5)[0] == 2 && ObjSpline_GetArcLength(s,0.5) == 2, "parameter");
      assert(abs(ObjSpline_LerpArc(s,0.5)[0]-3.9989904586026466) < 0.0000001, "inverse distance");
      assert(ObjSpline_LerpArc(s,-1)[0] == 0 && ObjSpline_LerpArc(s,2)[0] == 8, "clamp");
      let copy = Obj_Clone(s);
      ObjSpline_SetNode(s,2,2,0,0,0,0,0);
      assert(ObjSpline_GetArcLength(s,1) < 4 && ObjSpline_GetArcLength(copy,1) == 8, "invalidate cache");
      ObjSpline_SetNode(s,20,2,0,3,0,0,5);
      assert(ObjSpline_GetNodeCount(s) == 4 && ObjSpline_GetNode(s,20)[5] == 5, "append and clamp");
      Obj_Delete(s);
      assert(ObjSpline_GetNodeCount(s) == 0 && ObjSpline_GetNodeCount(copy) == 3, "delete");
      let flat = ObjSpline_Create();
      ObjSpline_AddNode(flat,1,2,3);
      ObjSpline_AddNode(flat,1,2,3);
      assert(ObjSpline_LerpArc(flat,0.5)[2] == 3 && ObjSpline_GetArcLength(flat,1) == 0, "zero arc");
    }
    @Spring {
      let s = ObjSpring_Create();
      assert(OBJ_SPRING_MASS_SYSTEM == 2 && Obj_GetType(s) == OBJ_SPRING_MASS_SYSTEM, "spring type");
      ObjSpring_AddNode(s,1,2,3,4,0,0,2,true);
      ObjSpring_SetGravity(s,0,1,-2);
      ObjSpring_SetGlobalDrag(s,0.5);
      ObjSpring_Step(s);
      assert(ObjSpring_GetNode(s,0) == [4.0,3.0,1.0,3.0,1.0,-2.0,2.0], "drag and gravity");
      ObjSpring_SetGravity(s,0,0,0);
      ObjSpring_SetGlobalDrag(s,0);
      ObjSpring_SetNode(s,0,0,0,0,0,0,0,1,false);
      ObjSpring_AddNode(s,3,0,0,1,0,0,2,true);
      ObjSpring_AddSpring(s,0,1,12,5,-1);
      assert(ObjSpring_GetSpring(s,0) == [0.0,1.0,5.0,12.0,3.0], "rest length and kd/ks order");
      ObjSpring_SetSpring(s,0,0,1,60,60,1);
      ObjSpring_Step(s);
      assert(ObjSpring_GetNode(s,0)[0] == 0 && ObjSpring_GetNode(s,1)[0] == 2.5, "anchor");
      loop(240) { ObjSpring_Step(s); }
      assert(abs(ObjSpring_GetNode(s,1)[0]-1) < 0.000001, "damped convergence");
      ObjSpring_SetNode(s,2,1,3,4,0,0,0,1,true);
      ObjSpring_AddSpring(s,1,2,2,3,-1);
      ObjSpring_AddSpring(s,0,2,4,5,2);
      let copy = Obj_Clone(s);
      ObjSpring_RemoveNode(s,0);
      assert(ObjSpring_GetSpring(s,1) == [0.0,1.0,3.0,2.0,5.0], "remove incident and reindex");
      assert(ObjSpring_GetSpring(copy,2)[1] == 2, "clone");
      ObjSpring_RemoveSpring(s,0);
      ObjSpring_RemoveSpring(s,9);
      ObjSpring_RemoveNode(s,-1);
      ObjSpring_Step(s);
      assert(ObjSpring_GetNode(s,1)[2] == 4, "disconnected");
      ObjSpline_AddNode(s,3,4);
      assert(ObjSpline_GetNodeCount(s) == 0, "wrong class");
    }
    @Plane {
      let s = ObjSpring_Create();
      ObjSpring_AddNode(s,0,0,0,0,-1,0,2,true);
      ObjSpring_AddPlane(s,1,2,3,0,0,4,120,60,1);
      assert(ObjSpring_GetPlane(s,0)[5] == 1, "unit normal");
      ObjSpring_SetPlane(s,0,0,0,0,0,2,0);
      assert(ObjSpring_GetPlane(s,0) == [0.0,0.0,0.0,0.0,1.0,0.0,120.0,60.0,1.0], "retain material");
      ObjSpring_Step(s);
      assert(ObjSpring_GetNode(s,0)[1] == 0.5 && ObjSpring_GetNode(s,0)[4] == 0.5, "penalty");
      ObjSpring_SetPlane(s,0,1,0,0,4,0,0,60,0,0);
      assert(ObjSpring_GetPlane(s,0)[6] == 60, "replace material");
      ObjSpring_Step(s);
      assert(ObjSpring_GetNode(s,0)[0] == 0.5, "changed normal");
      ObjSpring_RemovePlane(s,0);
      ObjSpring_RemovePlane(s,0);
      ObjSpring_Step(s);
      assert(ObjSpring_GetNode(s,0)[0] == 1, "removed plane");
      ObjSpring_SetNode(s,0,0,0,0,0,0,0,0,true);
      ObjSpring_AddNode(s,0,0,0,0,0,0,1,true);
      ObjSpring_AddSpring(s,0,1,2,1,3);
      ObjSpring_AddPlane(s,0,0,0,0,0,0,1,1,1);
      ObjSpring_Step(s);
      assert(ObjSpring_GetNode(s,0)[0] == 0 && ObjSpring_GetNode(s,1)[0] == 0, "degenerate");
    }
    @Types {
      assert(OBJ_SPLINE == 1 && OBJ_SPRING_MASS_SYSTEM == 2, "sim constants");
      assert(OBJ_PRIMITIVE_2D == 3 && OBJ_SPRITE_2D == 4 && OBJ_SPRITE_LIST_2D == 5, "2d constants");
      assert(OBJ_PRIMITIVE_3D == 6 && OBJ_SPRITE_3D == 7 && OBJ_TRAJECTORY_3D == 8, "3d constants");
      assert(OBJ_PARTICLE_LIST_2D == 9 && OBJ_PARTICLE_LIST_3D == 10, "particle constants");
      assert(OBJ_SHADER == 11 && OBJ_MESH == 12 && OBJ_TEXT == 13 && OBJ_SOUND == 14, "resource constants");
      assert(OBJ_FILE_TEXT == 15 && OBJ_FILE_BINARY == 16, "file constants");
      assert(OBJ_SPLINE != OBJ_PRIMITIVE_2D && OBJ_SPRING_MASS_SYSTEM != OBJ_SPRITE_2D, "distinct");
      assert(ObjPrim_Create(OBJ_SPLINE) == ID_INVALID && ObjPrim_Create(OBJ_SPRING_MASS_SYSTEM) == ID_INVALID, "reject");
      assert(Obj_GetType(ObjPrim_Create(OBJ_PRIMITIVE_2D)) == OBJ_PRIMITIVE_2D, "prim2d type");
      assert(Obj_GetType(ObjPrim_Create(OBJ_SPRITE_2D)) == OBJ_SPRITE_2D, "sprite2d type");
      assert(Obj_GetType(ObjParticleList_Create(OBJ_PARTICLE_LIST_2D)) == OBJ_PARTICLE_LIST_2D, "particle2d type");
      assert(Obj_GetType(ObjShader_Create()) == OBJ_SHADER, "shader type");
      assert(Obj_GetType(ObjText_Create()) == OBJ_TEXT, "text type");
      assert(Obj_GetType(ObjFile_Create(OBJ_FILE_TEXT)) == OBJ_FILE_TEXT, "file text type");
      assert(Obj_GetType(ObjFile_Create(OBJ_FILE_BINARY)) == OBJ_FILE_BINARY, "file binary type");
    }
  )"));
  auto verify = [&](bool ok) -> void {
    if (!ok)
      std::println(std::cerr, "simulation error {}", engine::text::to_utf8(client.error_message_text()).value_or(""));
    check(ok);
  };
  verify(client.compile_source_unit());
  verify(client.run_script("Spline"));
  verify(client.run_script("Spring"));
  verify(client.run_script("Plane"));
  verify(client.run_script("Types"));
}

void standard_library() {
  auto const folder{
    fs::temp_directory_path() / std::format("dnc-library-{}", chrono::steady_clock::now().time_since_epoch().count())
  };
  check(fs::create_directory(folder));
  for (bool wide: {false, true}) {
    using namespace engine::record;
    fixture::ScriptClientBase host{wide ? DialectProfile::zlabel_default() : DialectProfile::ph3sx_default()};
    auto&                     store = *host.get_common_data_manager();
    store.create_area("wire");
    auto const path = engine::io::utf8_path((folder / "common.bin").native());
    store.get_data("wire")->set_value("n", engine::runtime::value::integer(42));
    check(host.common_file("wire", path, true));
    auto saved = read_untyped_record(
      path,
      {
        .magic = std::string_view{"DNHCDR\0\0", 8}
    }
    );
    check(
      saved
      && saved->version_bytes == (wide ? 8u : 4u)
      && saved->version == (wide ? 0x26d0010004000000ULL : 0x026d0005ULL)
      && saved->entries.size() == 1
    );
    constexpr std::array<char, 13> wire{9, 0, 0, 0, 1, 42};
    check(ranges::equal(saved->entries.front().data, std::span{wire}.subspan(wide ? 0 : 4)));
    store.get_data("wire")->clear_contents();
    check(host.common_file("wire", path, false) && store.get_data("wire")->get_value("n").as_int() == 42);
    check(fs::remove(engine::io::native_path(path)));
  }
  auto const archive{engine::io::utf8_path((folder / "library.dat").native())};
  auto const sample{fs::path(__FILE__).parent_path() / "packed.wav"};
  std::array items{
    engine::archive::PackInput{
                               engine::io::utf8_path(sample.native()), "archive-dir/", "sample.wav", fs::file_size(sample)
    }
  };
  check(engine::archive::pack(archive, items, {}).has_value());
  engine::runtime::VfsHost library_files{engine::io::utf8_path(folder.native())};
  std::string              conflict;
  check(library_files.mount(archive, conflict).value_or(false));
  Runtime                              runtime;
  fixture::script_engine::Installation install(runtime);
  {
    auto const embedded{engine::io::utf8_path((folder / "early.dat").native())};
    check(engine::archive::pack(embedded, items, {.format = engine::archive::Format::ph3sx_sp}).has_value());
    engine::runtime::VfsHost mounted{engine::io::utf8_path(folder.native())};
    check(mounted.mount(embedded, conflict).value_or(false));
    // Mounting an older archive must not override a profile chosen by configuration.
    for (auto early: {false, true}) {
      auto const profile = early ? DialectProfile::ph3sx_130_default() : DialectProfile::ph3sx_default();
      engine::runtime::ScriptClientBase client{
        {.files = &mounted, .hooks = fixture::script_hooks(), .dialect = profile}
      };
      check(
        client.set_source(R"(
      @Test {
        let delay = 5;
        loop(80) { delay = max(0.3, delay - 0.08); }
        SetScriptResult(delay);
      }
    )")
        && client.compile_source_unit()
        && client.run_script("Test")
      );
      auto const result = client.get_result_value();
      check(result.is_integer() != early);
      if (early) check(result.as_real() == 0.3);
    }
    mounted.clear();
    check(fs::remove(engine::io::native_path(embedded)));
  }
  constexpr auto shared    = std::to_array<std::string_view>({
    "GetScriptArgument",
    "GetScriptArgumentCount",
    "SetScriptResult",
    "Float_Classify",
    "Float_IsNan",
    "Float_IsInf",
    "Float_GetSign",
    "Float_CopySign",
    "min",
    "max",
    "clamp",
    "log",
    "log2",
    "log10",
    "logn",
    "erf",
    "gamma",
    "cos",
    "sin",
    "tan",
    "sincos",
    "rcos",
    "rsin",
    "rtan",
    "rsincos",
    "acos",
    "asin",
    "atan",
    "atan2",
    "racos",
    "rasin",
    "ratan",
    "ratan2",
    "ToDegrees",
    "ToRadians",
    "NormalizeAngle",
    "NormalizeAngleR",
    "AngularDistance",
    "AngularDistanceR",
    "ReflectAngle",
    "ReflectAngleR",
    "exp",
    "sqrt",
    "cbrt",
    "nroot",
    "hypot",
    "distance",
    "distancesq",
    "dottheta",
    "rdottheta",
    "rand",
    "rand_int",
    "prand",
    "prand_int",
    "psrand",
    "count_rand",
    "count_prand",
    "reset_count_rand",
    "reset_count_prand",
    "Interpolate_Linear",
    "Interpolate_Smooth",
    "Interpolate_Smoother",
    "Interpolate_Accelerate",
    "Interpolate_Decelerate",
    "Interpolate_Modulate",
    "Interpolate_Overshoot",
    "Interpolate_QuadraticBezier",
    "Interpolate_CubicBezier",
    "Interpolate_Hermite",
    "Interpolate_X",
    "Interpolate_X_PackedInt",
    "Interpolate_X_Angle",
    "Interpolate_X_AngleR",
    "Interpolate_X_Array",
    "Rotate2D",
    "Rotate3D",
    "ToString",
    "IntToString",
    "itoa",
    "rtoa",
    "rtos",
    "vtos",
    "StringFormat",
    "atoi",
    "ator",
    "TrimString",
    "SplitString",
    "SplitString2",
    "RegexMatch",
    "RegexMatchRepeated",
    "RegexReplace",
    "GetParentScriptDirectory",
    "GetCurrentScriptDirectory",
    "GetFilePathList",
    "GetDirectoryList",
    "GetWorkingDirectory",
    "GetModuleName",
    "GetModuleDirectory",
    "GetFileDirectory",
    "GetFileDirectoryFromModule",
    "GetFileTopDirectory",
    "GetFileName",
    "GetFileNameWithoutExtension",
    "GetFileExtension",
    "IsFileExists",
    "IsDirectoryExists",
    "GetSystemTimeMilliS",
    "GetSystemTimeNanoS",
    "GetCurrentDateTimeS",
    "WriteLog",
    "RaiseError",
    "RaiseMessageWindow",
  });
  constexpr auto exclusive = std::to_array<std::string_view>({
    "cossin",
    "rcossin",
    "sec",
    "csc",
    "cot",
    "rsec",
    "rcsc",
    "rcot",
    "asec",
    "acsc",
    "acot",
    "rasec",
    "racsc",
    "racot",
    "cas",
    "rcas",
    "cosh",
    "sinh",
    "tanh",
    "acosh",
    "asinh",
    "atanh",
    "sech",
    "csch",
    "coth",
    "asech",
    "acsch",
    "acoth",
    "triangular",
    "tetrahedral",
    "nsimplex",
    "PolarToCartesian",
    "PolarToCartesianR",
    "CartesianToPolar",
    "CartesianToPolarR",
    "rand_array",
    "rand_int_array",
    "prand_array",
    "prand_int_array",
    "choose",
    "pchoose",
    "shuffle",
    "pshuffle",
    "Kinematic_U_VAD",
    "Kinematic_U_VAT",
    "Kinematic_U_VDT",
    "Kinematic_U_ADT",
    "Kinematic_V_UAD",
    "Kinematic_V_UAT",
    "Kinematic_V_UDT",
    "Kinematic_V_ADT",
    "Kinematic_A_UVD",
    "Kinematic_A_UVT",
    "Kinematic_A_UDT",
    "Kinematic_A_VDT",
    "Kinematic_D_UVA",
    "Kinematic_D_UVT",
    "Kinematic_D_UAT",
    "Kinematic_D_VAT",
    "Kinematic_T_UVA",
    "Kinematic_T_UVD",
    "Kinematic_T_UAD",
    "Kinematic_T_VAD",
    "ToUpper",
    "ToLower",
    "IsUpper",
    "IsLower",
    "IsAlpha",
    "IsAlnum",
    "IsAscii",
    "DigitToArray",
    "CountDigits",
    "GetPoints_Line",
    "GetPoints_Circle",
    "GetPoints_Ellipse",
    "GetPoints_EquidistantEllipse",
    "GetPoints_RegularPolygon",
    "GetCurrentScriptPath",
    "GetSystemTimeMicroS",
  });
  constexpr auto constants = std::to_array<std::string_view>({
    "INF",
    "NAN",
    "FLOAT_TYPE_SUBNORMAL",
    "FLOAT_TYPE_NORMAL",
    "FLOAT_TYPE_ZERO",
    "FLOAT_TYPE_INFINITY",
    "FLOAT_TYPE_NAN",
    "VAR_INT",
    "VAR_FLOAT",
    "VAR_CHAR",
    "VAR_BOOL",
    "VAR_ARRAY",
    "VAR_STRING",
    "LERP_LINEAR",
    "LERP_SMOOTH",
    "LERP_SMOOTHER",
    "LERP_ACCELERATE",
    "LERP_DECELERATE",
    "M_PI",
    "M_PI_2",
    "M_PI_4",
    "M_PI_X2",
    "M_PI_X4",
    "M_1_PI",
    "M_2_PI",
    "M_SQRTPI",
    "M_1_SQRTPI",
    "M_2_SQRTPI",
    "M_SQRT2",
    "M_SQRT2_2",
    "M_SQRT2_X2",
    "M_E",
    "M_LOG2E",
    "M_LOG10E",
    "M_LN2",
    "M_LN10",
    "M_PHI",
    "M_1_PHI",
  });
  for (auto profile:
       {DialectProfile::ph3_woo_default(),
        DialectProfile::dnh_012m_default(),
        DialectProfile::ph3sx_default(),
        DialectProfile::zlabel_default()}) {
    engine::runtime::ClientServices library_ports{
      .files = &library_files, .hooks = fixture::script_hooks(), .dialect = profile, .parent_directory = "親/😀/"
    };
    unsigned dialogs{};
    library_ports.message.emplace([&](auto title, auto body, std::uint32_t flags) {
      check(title == "親" && body == "試験😀");
      check(flags == (dialogs++ ? 4u : 0u));
      return flags ? 7 : 1;
    });
    engine::runtime::ScriptClientBase host{library_ports};
    auto                              registered = [&](std::string_view name) {
      return ranges::any_of(host.registered_functions(), [&](auto const& f) { return f.name == name; });
    };
    bool                        label = profile.active == Dialect::zlabel;
    engine::stg::game::Services device{};
    device.client = {.files = &fixture::files, .hooks = fixture::script_hooks(), .dialect = profile};
    engine::stg::game::SessionScope   scope{device};
    engine::stg::game::StgStageScript stage{nullptr};
    engine::runtime::GraphicsHost     screen{{}};
    screen.width  = 960;
    screen.height = 720;
    engine::dx::Device plain;
    plain.client            = device.client;
    plain.services.graphics = &screen;
    engine::dx::DxScript dx{plain};
    auto                 has_dx = [&](std::string_view name, unsigned arity) {
      return ranges::count_if(dx.registered_functions(), [&](auto const& fn) {
        return fn.name == name && fn.arguments == arity;
      }) == 1;
    };
    check(has_dx("SCREEN_WIDTH", 0) == profile.semantics.typed_int64);
    check(has_dx("SCREEN_HEIGHT", 0) == profile.semantics.typed_int64);
    check(has_dx("IsIntersected_Line_Circle", 8) == profile.semantics.typed_int64);
    if (profile.semantics.typed_int64) {
      auto const table_source = std::string(
                                  label ? R"(
        @Dimensions { SetScriptResult(SCREEN_WIDTH*10000+SCREEN_HEIGHT); }
        @Tables {
          assert(OBJ_SHADER==11 && OBJ_MESH==12 && OBJ_TEXT==13 && OBJ_SOUND==14,"type");
          assert(OBJ_FILE_TEXT==15 && OBJ_FILE_BINARY==16 && ALIGNMENT_CENTER==2,"file");)"
                                        : R"(
        @Dimensions { SetScriptResult(SCREEN_WIDTH*10000+SCREEN_HEIGHT); }
        @Tables {
          assert(OBJ_SHADER==9 && OBJ_MESH==10 && OBJ_TEXT==11 && OBJ_SOUND==12,"type");
          assert(OBJ_FILE_TEXT==13 && OBJ_FILE_BINARY==14 && ALIGNMENT_CENTER==2,"file");)"
                                )
                              + R"(
          assert(ALIGNMENT_TOP==3 && ALIGNMENT_BOTTOM==4 && FILTER_POINT==1 && FILTER_LINEAR==2,"state");
          assert(ColorHexToARGB(0x12345678,COLOR_PERMUTE_BGRA)==[120,86,52,18],"bgra");
          assert(IsIntersected_Line_Circle(0,0,5,0,1,4,1,1),"line");
          let a=Obj_Create();
          let b=Obj_Create();
          Obj_SetValue(a,"one",1);
          Obj_SetValue(b,"one",8);
          assert(Obj_CopyValueTable(b,a,2)==1 && Obj_GetValue(b,"one")==8,"preserve");
          assert(Obj_CopyValueTable(b,a,1)==1 && Obj_GetValue(b,"one")==8,"mode 1 source lookup");
          Obj_SetValueI(a,9,72);
          assert(Obj_CopyValueTableI(b,a,2)==1 && !Obj_IsValueExistsI(b,9),"mode 2 source lookup");
          Obj_SetValueI(b,9,17);
          assert(Obj_CopyValueTableI(b,a,1)==1 && Obj_GetValueI(b,9)==17,"mode 1 integer key");
          assert(Obj_CopyValueTable(b,a,0)==1 && Obj_GetValue(b,"one")==1,"replace");
          assert(Obj_CopyValueTableI(b,a,0)==1 && Obj_GetValueI(b,9)==72,"replace integer");
          assert(Obj_CopyValueTable(b,b,0)==1 && !Obj_IsValueExists(b,"one"),"clear self");
          assert(Obj_CopyValueTableI(b,b,0)==1 && !Obj_IsValueExistsI(b,9),"clear self integer");
          assert(!Obj_IsValueExists(-1,"one"),"absent object");
          let c=Obj_Clone(a);
          assert(Obj_GetValue(c,"one")==1 && Obj_GetValueI(c,9)==72,"copy");
          Obj_SetValueI(c,9,0);
          assert(Obj_GetValueI(a,9)==72,"independent");
          Obj_SetParentScriptID(c,172);
          assert(Obj_GetParentScriptID(c)==172,"owner");
          Obj_SetParentScriptID(c);
        }
      )";
      check(dx.set_source(table_source));
      check(dx.compile_source_unit() && dx.run_script("Dimensions") && dx.get_result_value().as_real() == 9600720);
      screen.width  = 1024;
      screen.height = 768;
      check(dx.run_script("Dimensions") && dx.get_result_value().as_real() == 10240768);
      check(dx.run_script("Tables"));
    }

    struct Symbol {
      std::string_view name;
      int              value;
      bool             label_only;
    };

    constexpr auto dx_symbols = std::to_array<Symbol>({
      {                      "ClearRenderTargetA2",  5, false},
      {                      "ClearRenderTargetA3",  9, false},
      {                         "ColorHexRGBtoHSV",  1, false},
      {                            "ColorRGBtoHSV",  3, false},
      {                "GetCameraProjectionMatrix",  0, false},
      {                      "GetCameraViewMatrix",  0, false},
      {            "GetCameraViewProjectionMatrix",  0, false},
      {                      "GetObjectDistanceSq",  2, false},
      {               "GetSoundDivisionVolumeRate",  1, false},
      {                     "GetVirtualKeyMapping",  1, false},
      {                        "GetWindowedHeight",  0, false},
      {                         "GetWindowedWidth",  0, false},
      {                         "IsFullscreenMode",  0, false},
      {                  "IsVertexShaderSupported",  2, false},
      {                                 "LoadMesh",  1, false},
      {                            "LoadTextureEx",  3, false},
      {                "LoadTextureInLoadThreadEx",  3, false},
      {                                "MatrixAdd",  2, false},
      {                        "MatrixDeterminant",  1, false},
      {                             "MatrixDivide",  2, false},
      {                           "MatrixIdentity",  0, false},
      {                            "MatrixInverse",  1, false},
      {                           "MatrixLookAtLH",  3, false},
      {                           "MatrixLookAtRH",  3, false},
      {                             "MatrixRotate",  4, false},
      {                           "MatrixSubtract",  2, false},
      {                    "MatrixTransformVector",  2, false},
      {                          "MatrixTranspose",  1, false},
      {                     "ObjFileB_GetLastRead",  1, false},
      {            "ObjParticleList_ClearInstance",  1, false},
      {     "ObjParticleList_SetAutoClearInstance",  2,  true},
      {             "ObjSpriteAnim_StartAnimation",  4,  true},
      {             "ObjSpriteAnim_StartAnimation",  3,  true},
      {             "ObjSpriteAnim_PauseAnimation",  1,  true},
      {            "ObjSpriteAnim_ResumeAnimation",  1,  true},
      {              "ObjSpriteAnim_StopAnimation",  1,  true},
      {             "ObjSpriteAnim_ClearAnimation",  2,  true},
      {          "ObjSpriteAnim_ClearAllAnimation",  1,  true},
      {             "ObjSpriteAnim_GetAnimationID",  1,  true},
      {        "ObjSpriteAnim_IsReversedAnimation",  1,  true},
      {          "ObjSpriteAnim_AddAnimationFrame",  7,  true},
      {          "ObjSpriteAnim_AddAnimationFrame",  4,  true},
      {        "ObjSpriteAnim_IsCompleteAnimation",  1,  true},
      {             "ObjSpriteAnim_IsCompleteLoop",  1,  true},
      {            "ObjSpriteAnim_IsCompleteFrame",  1,  true},
      {                "ObjSpriteAnim_IsAnimating",  1,  true},
      {                             "LOOP_FORWARD",  0,  true},
      {                            "LOOP_BACKWARD",  0,  true},
      {                    "LOOP_FORWARD_BACKWARD",  0,  true},
      {                    "LOOP_BACKWARD_FORWARD",  0,  true},
      {                               "OBJ_SPLINE",  0,  true},
      {                   "OBJ_SPRING_MASS_SYSTEM",  0,  true},
      {                         "ObjSpline_Create",  0,  true},
      {                        "ObjSpline_AddNode",  3,  true},
      {                        "ObjSpline_AddNode",  4,  true},
      {                        "ObjSpline_AddNode",  5,  true},
      {                        "ObjSpline_AddNode",  7,  true},
      {                        "ObjSpline_SetNode",  8,  true},
      {                        "ObjSpline_GetNode",  2,  true},
      {                   "ObjSpline_GetNodeCount",  1,  true},
      {                   "ObjSpline_GetArcLength",  2,  true},
      {                          "ObjSpline_Align",  1,  true},
      {                           "ObjSpline_Lerp",  2,  true},
      {                        "ObjSpline_LerpArc",  2,  true},
      {                         "ObjSpring_Create",  0,  true},
      {                           "ObjSpring_Step",  1,  true},
      {                     "ObjSpring_SetGravity",  4,  true},
      {                  "ObjSpring_SetGlobalDrag",  2,  true},
      {                        "ObjSpring_AddNode",  9,  true},
      {                        "ObjSpring_SetNode", 10,  true},
      {                        "ObjSpring_GetNode",  2,  true},
      {                     "ObjSpring_RemoveNode",  2,  true},
      {                      "ObjSpring_AddSpring",  6,  true},
      {                      "ObjSpring_SetSpring",  7,  true},
      {                      "ObjSpring_GetSpring",  2,  true},
      {                   "ObjSpring_RemoveSpring",  2,  true},
      {                       "ObjSpring_AddPlane", 10,  true},
      {                       "ObjSpring_SetPlane",  8,  true},
      {                       "ObjSpring_SetPlane", 11,  true},
      {                       "ObjSpring_GetPlane",  2,  true},
      {                    "ObjSpring_RemovePlane",  2,  true},
      {                 "ObjPrim_GetPrimitiveType",  1, false},
      {                       "ObjPrim_GetTexture",  1, false},
      {                   "ObjPrim_GetVertexAlpha",  2, false},
      {                   "ObjPrim_GetVertexColor",  2, false},
      {                "ObjPrim_GetVertexColorHex",  2, false},
      {                       "ObjRender_GetColor",  1, false},
      {                         "ObjRender_Render",  1, false},
      {"ObjRender_SetEnableDefaultTransformMatrix",  2, false},
      {              "ObjRender_SetRelativeObject",  2, false},
      {               "ObjRender_SetTextureFilter",  4, false},
      {                       "ObjShader_GetFloat",  2, false},
      {                         "ObjShader_GetInt",  2, false},
      {                    "ObjShader_GetIntArray",  2, false},
      {                      "ObjShader_GetMatrix",  2, false},
      {                 "ObjShader_GetMatrixArray",  2, false},
      {                     "ObjShader_GetTexture",  2, false},
      {                      "ObjShader_GetVector",  2, false},
      {                     "ObjShader_SetShaderT",  3, false},
      {              "ObjShader_ValidateTechnique",  2, false},
      {                   "ObjSound_GetSamplesFFT",  4, false},
      {                          "ObjText_GetText",  1, false},
      {                    "ObjText_SetFixedWidth",  2, false},
      {             "ObjText_SetVerticalAlignment",  2, false},
      {                                "Obj_Clone",  1, false},
      {                       "Obj_CopyValueTable",  3, false},
      {                      "Obj_CopyValueTableI",  3, false},
      {                        "Obj_GetExistFrame",  1, false},
      {                    "Obj_GetParentScriptID",  1, false},
      {                    "Obj_SetParentScriptID",  1, false},
      {                    "Obj_SetParentScriptID",  2, false},
      {                               "RemoveMesh",  1, false},
      {                    "SetEnableAntiAliasing",  1, false},
      {               "SetFullscreenDisplayShader",  1, false},
      {               "SetSoundDivisionVolumeRate",  2, false},
      {                 "SetWindowedDisplayMatrix",  1, false},
      {                 "SetWindowedDisplayShader",  1, false},
      {                         "ObjMesh_SetColor",  2, false},
      {                   "ObjText_SetVertexColor",  2, false},
      {                    "ObjFileB_WriteBoolean",  2, false},
      {                       "ObjFileB_WriteByte",  2, false},
      {                      "ObjFileB_WriteShort",  2, false},
      {                    "ObjFileB_WriteInteger",  2, false},
      {                       "ObjFileB_WriteLong",  2, false},
      {                      "ObjFileB_WriteFloat",  2, false},
      {                     "ObjFileB_WriteDouble",  2, false},
      {              "IsIntersected_Circle_Circle",  6, false},
      {             "IsIntersected_Circle_Ellipse",  7, false},
      {             "IsIntersected_Circle_Polygon",  4, false},
      {      "IsIntersected_Circle_RegularPolygon",  8, false},
      {               "IsIntersected_Line_Ellipse",  9, false},
      {                  "IsIntersected_Line_Line", 10, false},
      {               "IsIntersected_Line_Polygon",  6, false},
      {        "IsIntersected_Line_RegularPolygon", 10, false},
      {                 "IsIntersected_Point_Line",  7, false},
      {              "IsIntersected_Point_Polygon",  3, false},
      {       "IsIntersected_Point_RegularPolygon",  7, false},
      {            "IsIntersected_Polygon_Ellipse",  5, false},
      {            "IsIntersected_Polygon_Polygon",  2, false},
      {     "IsIntersected_Polygon_RegularPolygon",  6, false},
      {                "ObjSprite2D_SetSourceRect",  2, false},
      {                  "ObjSprite2D_SetDestRect",  2, false},
    });
    for (auto const& symbol: dx_symbols) {
      auto const expected{symbol.label_only ? label : profile.semantics.typed_int64};
      check(has_dx(symbol.name, static_cast<unsigned>(symbol.value)) == expected);
    }

    if (label) {
      zlabel_simulation(plain);
      zlabel_sprite_animation(plain);
    }

    auto visible = [&](Symbol symbol, int arity) {
      auto found = ranges::any_of(stage.registered_functions(), [&](auto const& entry) {
        return entry.name == symbol.name && entry.arguments == static_cast<unsigned>(arity);
      });
      check(found == (symbol.label_only ? label : profile.semantics.typed_int64));
      return found;
    };
    for (auto symbol: std::to_array<Symbol>({
           {                                "AddArchiveFile",  2, false},
           {                        "GetArchiveFilePathList",  2, false},
           {                    "GetConfigVirtualKeyMapping",  1, false},
           {                      "GetConfigWindowSizeIndex",  0, false},
           {                       "GetConfigWindowSizeList",  0, false},
           {                          "GetConfigWindowTitle",  0, false},
           {                           "GetCurrentRenderFps",  0, false},
           {                           "GetCurrentUpdateFps",  0, false},
           {                       "GetLastFrameRenderSpeed",  0, false},
           {                       "GetLastFrameUpdateSpeed",  0, false},
           {                              "IsEngineFastMode",  0, false},
           {                               "IsWindowFocused",  0, false},
           {                             "RenderToTextureA2",  4, false},
           {                             "RenderToTextureB2",  3, false},
           {                                "SaveSnapShotA3",  6, false},
           {                  "SetEnableUnfocusedProcessing",  1, false},
           {                                      "SetGraze",  1, false},
           {                                      "SetPoint",  1, false},
           {                                      "SetScore",  1, false},
           {                                "SetWindowTitle",  1, false},
           {                                   "SetStgFrame",  7, false},
           {                                "ObjShot_Create",  2, false},
           {                                 "CreateShotOC1",  6, false},
           {                           "GetItemIdInCircleA1",  3, false},
           {                           "GetItemIdInCircleA2",  4, false},
           {                            "GetPlayerItemScope",  0, false},
           {                     "IsIntersected_Obj_Obj_All",  2, false},
           {             "ObjCol_GetListOfIntersectedShotID",  2, false},
           {                            "ObjCrLaser_AddNode",  5, false},
           {                            "ObjCrLaser_AddNode",  6, false},
           {                       "ObjCrLaser_GetNodeAngle",  2, false},
           {                       "ObjCrLaser_GetNodeColor",  2, false},
           {                    "ObjCrLaser_GetNodeColorHex",  2, false},
           {                     "ObjCrLaser_GetNodePointer",  2, false},
           {                  "ObjCrLaser_GetNodeWidthScale",  2, false},
           {                            "ObjCrLaser_SetNode",  6, false},
           {                            "ObjCrLaser_SetNode",  7, false},
           {                       "ObjCrLaser_SetNodeAngle",  3, false},
           {                       "ObjCrLaser_SetNodeColor",  3, false},
           {                    "ObjEnemyBossScene_EndSpell",  1, false},
           {                            "ObjEnemy_AddLifeEx",  2, false},
           {    "ObjEnemy_GetIntersectionCircleListToPlayer",  1, false},
           {      "ObjEnemy_GetIntersectionCircleListToShot",  1, false},
           {                       "ObjEnemy_SetDeleteFrame",  2, false},
           {                               "ObjItem_Collect",  1, false},
           {                 "ObjItem_GetIntersectionEnable",  1, false},
           {                 "ObjItem_SetIntersectionRadius",  2, false},
           {                   "ObjItem_SetPositionRounding",  2, false},
           {                          "ObjMove_AddPatternC1",  5, false},
           {                          "ObjMove_AddPatternC2", 10, false},
           {                          "ObjMove_AddPatternC3", 11, false},
           {                          "ObjMove_AddPatternC4", 13, false},
           {                          "ObjMove_AddPatternD1",  5, false},
           {                          "ObjMove_AddPatternD3",  6, false},
           {                          "ObjMove_GetMoveFrame",  1, false},
           {                       "ObjMove_GetMovementType",  1, false},
           {                    "ObjMove_GetProcessMovement",  1, false},
           {                "ObjMove_SetAngularAcceleration",  2, false},
           {                 "ObjMove_SetAngularMaxVelocity",  2, false},
           {                          "ObjShot_IsValidGraze",  1, false},
           {                      "ObjShot_SetAngleRounding",  2, false},
           {                 "ObjShot_SetIntersectionScaleX",  2, false},
           {                 "ObjShot_SetIntersectionScaleY",  2, false},
           {                          "ObjShot_SetOwnerType",  2, false},
           {                "ObjShot_SetPenetrateShotEnable",  2, false},
           {                  "SetIntersectionVisualization",  1, false},
           {    "SetIntersectionVisualizationRenderPriority",  1, false},
           {                          "SetItemTextureFilter",  2, false},
           {                       "SetPlayerStateEndEnable",  1, false},
           {                          "SetShotTextureFilter",  2, false},
           {                    "DeleteShotInRegularPolygon",  7,  true},
           {                                 "GetAllLaserID",  1,  true},
           {                   "GetShotIdInRegularPolygonA1",  5,  true},
           {                   "GetShotIdInRegularPolygonA2",  6,  true},
           {                 "ObjCrLaser_SetAngleSmoothness",  2,  true},
           {                   "ObjCrLaser_SetTipConnecting",  2,  true},
           {             "ObjCrLaser_SetUniformMotionEnable",  2,  true},
           {                 "ObjStLaser_SetAngularVelocity",  2,  true},
           {                      "SetShotDeleteEventEnable",  2, false},
           {                                    "Obj_Create",  0, false},
           {                                  "Obj_IsExists",  1, false},
           {                               "GetMonitorWidth",  0, false},
           {                              "GetMonitorHeight",  0, false},
           {                           "IsLoadThreadLoading",  0,  true},
           {                                "MatrixMultiply",  2, false},
           {                    "SetFullscreenDisplayMatrix",  1, false},
           {                                 "ColorHSVtoRGB",  3, false},
           {                              "ColorHSVtoHexRGB",  3, false},
           {                                "ColorHexToARGB",  1, false},
           {                                "ColorHexToARGB",  2, false},
           {                                "ColorARGBToHex",  1, false},
           {                                "ColorARGBToHex",  4, false},
           {                          "CreateRenderTargetEx",  3, false},
           {                           "ClearRenderTargetA1",  1, false},
           {                                    "LoadShader",  1, false},
           {                            "ObjRender_GetAlpha",  1, false},
           {                         "ObjRender_GetColorHex",  1, false},
           {                         "ObjRender_GetPosition",  1,  true},
           {                     "ObjRender_SetRenderTarget",  2, false},
           {                 "ObjRender_SetTextureFilterMin",  2, false},
           {                 "ObjRender_SetTextureFilterMag",  2, false},
           {                 "ObjRender_SetTextureFilterMip",  2, false},
           {        "ObjRender_SetVertexShaderRenderingMode",  2, false},
           {                     "ObjPrim_SetVertexColorHSV",  5, false},
           {                        "ObjPrim_SetVertexIndex",  2, false},
           {       "ObjSpriteList2D_SetAutoClearVertexCount",  2, false},
           {                   "ObjText_SetFontCharacterSet",  2, false},
           {                         "ObjText_SetFontWeight",  2, false},
           {                      "ObjText_SetFontUnderLine",  2, false},
           {                              "ObjSound_GetInfo",  2, false},
           {                                 "ObjSound_Seek",  2, false},
           {                      "ObjSound_SeekSampleCount",  2, false},
           {                         "ObjSound_SetFrequency",  2, false},
           {                      "ObjSound_SetResumeEnable",  2, false},
           {                        "ObjParticleList_Create",  1, false},
           {                   "ObjParticleList_AddInstance",  1, false},
           {                   "ObjParticleList_SetPosition",  4, false},
           {                      "ObjParticleList_SetScale",  2, false},
           {                      "ObjParticleList_SetScale",  4, false},
           {                      "ObjParticleList_SetAngle",  4, false},
           {                      "ObjParticleList_SetColor",  2, false},
           {                      "ObjParticleList_SetColor",  4, false},
           {                      "ObjParticleList_SetAlpha",  2, false},
           {                  "ObjParticleList_SetExtraData",  4, false},
           {                    "IsIntersected_Point_Circle",  5, false},
           {                   "IsIntersected_Point_Ellipse",  6, false},
           {                           "GetObjectDeltaAngle",  2, false},
           {                             "GetPlayerPosition",  0,  true},
           {                  "GetPlayerAutoItemCollectLine",  0, false},
           {                            "SetPlayerItemScope",  1, false},
           {                                    "KillPlayer",  0, false},
           {                      "SetPlayerInvincibleGraze",  1, false},
           {            "ObjEnemy_SetDamageRateByShotDataID",  3, false},
           {                     "ObjEnemy_SetMaximumDamage",  2, false},
           {                                  "GetAllItemID",  0, false},
           {                         "SetItemAutoDeleteClip",  4, false},
           {                        "ObjItem_IsMoveToPlayer",  1, false},
           {                       "ObjItem_SetMoveToPlayer",  2, false},
           {             "ObjItem_SetAutoCollectEnableFlags",  2, false},
           {                 "ObjItem_SetIntersectionEnable",  2, false},
           {                           "ObjMove_GetPosition",  1,  true},
           {                        "ObjMove_CancelMovement",  1, false},
           {                    "ObjStLaser_GetPermitExpand",  1, false},
           {                    "ObjStLaser_SetPermitExpand",  2, false},
           {                         "ObjItem_SetAutoDelete",  2, false},
           {                 "ObjShot_GetIntersectionEnable",  1, false},
           {                         "ObjShot_SetGrazeFrame",  2, false},
           {                            "ObjMove_SetSpeedXY",  3, false},
           {                             "ObjMove_SetSpeedX",  2, false},
           {                             "ObjMove_SetSpeedY",  2, false},
           {                             "ObjMove_GetSpeedX",  1, false},
           {                             "ObjMove_GetSpeedY",  1, false},
           {                                 "Obj_GetValueI",  2, false},
           {                                 "Obj_GetValueI",  3, false},
           {                                "Obj_GetValueDI",  3, false},
           {                                 "Obj_SetValueI",  3, false},
           {                            "Obj_IsValueExistsI",  2, false},
           {                       "ObjShader_GetFloatArray",  2, false},
           {                         "SaveRenderedTextureA3",  7, false},
           {                     "ObjParticleList_SetAngleX",  2, false},
           {                     "ObjParticleList_SetAngleY",  2, false},
           {                     "ObjParticleList_SetAngleZ",  2, false},
           {                     "ObjParticleList_SetScaleX",  2, false},
           {                     "ObjParticleList_SetScaleY",  2, false},
           {                      "SetPlayerRebirthPosition",  2, false},
           {                 "SetPlayerShootdownEventEnable",  1, false},
           {                "SetPlayerIntersectionEraseShot",  1, false},
           {                                  "GetAllShotID",  1, false},
           {                        "ObjEnemy_SetAutoDelete",  2, false},
           {"ObjEnemy_SetEnableIntersectionPositionFetching",  2, false},
           {              "ObjEnemyBossScene_SetUnloadCache",  2, false},
           {             "ObjItem_SetDefaultCollectMovement",  2, false},
           {                    "ObjMove_SetProcessMovement",  2, false},
           {                                  "CreateShotC1",  7, false},
           {                                  "CreateShotC2", 12, false},
           {                "ObjShot_SetIntersectionScaleXY",  2, false},
           {                "ObjShot_SetSpinAngularVelocity",  2, false},
           {                     "ObjStLaser_SetEndPosition",  3,  true},
           {                     "ObjStLaser_GetEndPosition",  1,  true},
           {                "ObjShot_SetIntersectionScaleXY",  3, false},
           {                         "ObjShot_SetFixedAngle",  2, false},
           {                   "ObjShot_SetPositionRounding",  2, false},
           {                    "ObjShot_SetFrameDeleteType",  2, false},
           {      "ObjShot_SetEnemyIntersectionInvalidFrame",  2, false},
           {                "ObjShot_SetDelayAlphaParameter",  4, false},
           {               "ObjShot_SetDelayAngularVelocity",  2, false},
           {                     "ObjShot_SetDelayBlendType",  2, false},
           {                         "ObjShot_SetDelayColor",  2, false},
           {                "ObjShot_SetDelayColoringEnable",  2, false},
           {                       "ObjShot_SetDelayGraphic",  2, false},
           {                          "ObjShot_SetDelayMode",  4, false},
           {                  "ObjShot_SetDelayMotionEnable",  2, false},
           {                "ObjShot_SetDelayScaleParameter",  4, false},
           {                 "ObjShot_SetDelayScalingEnable",  2, false},
           {                        "ObjLaser_SetExtendRate",  2,  true},
           {                         "ObjLaser_SetMaxLength",  2,  true},
           {                             "ObjStLaser_SetEnd",  2, false},
           {                      "ObjStLaser_SetEndGraphic",  2, false},
           {                      "ObjStLaser_SetDelayScale",  3, false},
           {                         "ObjPatternShot_Create",  0, false},
           {                     "ObjPatternShot_FireReturn",  1, false},
           {                       "ObjPatternShot_SetAngle",  3, false},
           {                     "ObjPatternShot_SetGraphic",  2, false},
           {            "ObjPatternShot_SetInitialBlendMode",  2, false},
           {                "ObjPatternShot_SetParentObject",  2, false},
           {                 "ObjPatternShot_SetPatternType",  2, false},
           {                 "ObjPatternShot_SetShootRadius",  2, false},
           {                   "ObjPatternShot_SetShotCount",  3, false},
           {                    "ObjPatternShot_SetShotType",  2, false},
           {                       "ObjPatternShot_SetSpeed",  3, false},
           {                      "ObjCrLaser_SetTipCapping",  2, false},
           {                         "ObjRender_SetScaleXYZ",  2, false},
           {                            "ObjRender_SetColor",  2, false},
           {                        "ObjPrim_SetVertexColor",  3, false},
           {                       "ObjText_SetFontColorTop",  2, false},
           {                    "ObjText_SetFontColorBottom",  2, false},
           {                    "ObjText_SetFontBorderColor",  2, false},
           {                              "ObjShader_SetInt",  3, false},
           {                         "ObjShader_SetIntArray",  3, false},
           {                   "ObjRender_SetLightingEnable",  3, false},
           {                "ObjRender_SetLightingDirection",  4, false},
           {             "ObjRender_SetLightingDiffuseColor",  4, false},
           {            "ObjRender_SetLightingSpecularColor",  2, false},
           {             "ObjRender_SetLightingAmbientColor",  2, false},
           {                                 "SetCameraMode",  1, false},
           {                               "SetCameraPosEye",  3, false},
           {                            "SetCameraPosLookAt",  3, false},
           {                                   "SetFogParam",  3, false},
           {                     "ObjSprite2D_SetSourceRect",  2, false},
           {                       "ObjSprite2D_SetDestRect",  2, false},
           {                 "ObjSpriteList2D_SetSourceRect",  2, false},
           {                   "ObjSpriteList2D_SetDestRect",  2, false},
           {                     "ObjSprite3D_SetSourceRect",  2, false},
           {                       "ObjSprite3D_SetDestRect",  2, false},
           {                 "ObjSprite3D_SetSourceDestRect",  2, false},
           {                                  "CreateShotA2",  9, false},
           {                        "ObjMove_SetDestAtFrame",  5, false},
           {                                  "Obj_GetValue",  3, false},
           {                          "ObjMove_AddPatternA5", 11, false},
           {                          "ObjMove_AddPatternD2",  5, false},
           {                          "ObjMove_AddPatternD2",  6, false},
           {                 "ObjCrLaser_GetNodePointerList",  1, false},
           {                    "ObjCrLaser_GetNodePosition",  2, false},
           {                    "ObjCrLaser_SetNodePosition",  4, false},
           {                  "ObjCrLaser_SetNodeWidthScale",  3, false},
           {                          "ObjMoveParent_Create",  0,  true},
           {                        "ObjMoveParent_AddChild",  2,  true},
           {                  "ObjMoveParent_RemoveChildren",  1,  true},
           {                     "ObjMoveParent_GetChildren",  1,  true},
           {                 "ObjMoveParent_SetParentObject",  2,  true},
           {               "ObjMoveParent_SetPositionOffset",  3,  true},
           {                   "ObjMoveParent_SetAutoDelete",  2,  true},
           {           "ObjMoveParent_SetAutoDeleteChildren",  2,  true},
           {               "ObjMoveParent_SetTransformScale",  2,  true},
           {               "ObjMoveParent_SetTransformScale",  3,  true},
           {               "ObjMoveParent_SetTransformOrder",  2,  true},
           {               "ObjMoveParent_SetChildAngleMode",  3,  true},
           {          "ObjMoveParent_SetLaserRotationEnable",  2,  true},
           {               "ObjMoveParent_SetTransformAngle",  2,  true},
           {               "ObjMoveParent_GetTransformAngle",  1,  true},
           {             "ObjMoveParent_ApplyTransformation",  1,  true},
           {                          "ObjMove_RemoveParent",  1,  true},
           {                   "ObjMove_SetRelativePosition",  3,  true},
    }))
      visible(symbol, symbol.value);
    std::string probe{"function acceptIds(ids) {return length(ids ~ [1]);} @Test {"};
    for (auto symbol: std::to_array<Symbol>({
           {                "BLEND_ALPHA_INV",              8, false},
           {                  "CAMERA_NORMAL",              0, false},
           {                  "CAMERA_LOOKAT",              1, false},
           {              "COLOR_PERMUTE_RGB",            620, false},
           {             "COLOR_PERMUTE_RGBA",            876, false},
           {                    "FILTER_NONE",              0, false},
           {             "FILTER_ANISOTROPIC",              3, false},
           {                        "IFF_PNG",              3, false},
           {               "INFO_SAMPLE_RATE",              2, false},
           {           "OBJ_PARTICLE_LIST_2D",  label ? 9 : 7, false},
           {           "OBJ_PARTICLE_LIST_3D", label ? 10 : 8, false},
           {                     "DELAY_LERP",              1, false},
           {    "EV_REQUEST_REQUIRE_ALL_DOWN",              6, false},
           {            "INFO_MAXIMUM_DAMAGE",             13, false},
           {     "INFO_DAMAGE_PREVIOUS_FRAME",             14, false},
           {                  "DELAY_DEFAULT",              0, false},
           {                    "INFO_EXISTS",             36, false},
           {            "INFO_IS_FIXED_ANGLE",             43, false},
           {       "INFO_IS_REQUIRE_ALL_DOWN",             21, false},
           {            "INFO_ITEM_MOVE_TYPE",             34, false},
           {   "ITEM_AUTOCOLLECT_COLLECT_ALL",              2, false},
           {"ITEM_AUTOCOLLECT_COLLECT_CIRCLE",              8, false},
           {  "ITEM_AUTOCOLLECT_PLAYER_SCOPE",              1, false},
           {      "ITEM_AUTOCOLLECT_POC_LINE",              4, false},
           {                "ITEM_MOVE_SCORE",              4, false},
           {                     "MOVE_ANGLE",              1, false},
           {                      "MOVE_LINE",              4, false},
           {                     "MOVE_OTHER",             -1, false},
           {                        "MOVE_XY",              2, false},
           {                  "MOVE_XY_ANGLE",              3, false},
           {                   "OWNER_PLAYER",              0, false},
           {                "TOPLAYER_CHANGE",       16777216, false},
           {                 "TRANSFORM_WAIT",              0, false},
           {      "TRANSFORM_ADD_SPEED_ANGLE",              1, false},
           {         "TRANSFORM_ANGULAR_MOVE",              2, false},
           {       "TRANSFORM_N_DECEL_CHANGE",              3, false},
           {       "TRANSFORM_GRAPHIC_CHANGE",              4, false},
           {         "TRANSFORM_BLEND_CHANGE",              5, false},
           {       "TRANSFORM_TO_SPEED_ANGLE",              6, false},
           {        "TRANSFORM_ADDPATTERN_A1",              7, false},
           {        "TRANSFORM_ADDPATTERN_A2",              8, false},
           {        "TRANSFORM_ADDPATTERN_B1",              9, false},
           {        "TRANSFORM_ADDPATTERN_B2",             10, false},
           {        "TRANSFORM_ADDPATTERN_C1",             11, false},
           {        "TRANSFORM_ADDPATTERN_C2",             12, false},
           {              "EV_APP_LOSE_FOCUS",          10000, false},
           {           "EV_APP_RESTORE_FOCUS",          10001, false},
           {                 "INFO_ITEM_TYPE",             35, false},
           {                      "INFO_PATH",             37, false},
           {           "ITEM_AUTOCOLLECT_ALL",             15, false},
           {                    "OWNER_ENEMY",              1, false},
           {                 "ANGLE_ABSOLUTE",              4,  true},
           {                   "ANGLE_CENTER",              2,  true},
           {                    "ANGLE_FIXED",              0,  true},
           {                 "ANGLE_RELATIVE",              5,  true},
           {                   "ANGLE_ROTATE",              1,  true},
           {              "ORDER_ANGLE_SCALE",              0,  true},
           {              "ORDER_SCALE_ANGLE",              1,  true},
    }))
      if (visible(symbol, 0)) probe += std::format("assert({} == {},\"{}\");", symbol.name, symbol.value, symbol.name);
    if (profile.semantics.typed_int64) {
      probe +=
        profile.syntax.integer_decimal_literals
          ? R"(assert(abs(-9007199254740993) == 9007199254740993 && typeof(abs(-7)) == VAR_INT, "integer abs");)"
          : R"(assert(abs(-9007199254740993i) == 9007199254740993i && typeof(abs(-7i)) == VAR_INT && typeof(abs(-7)) == VAR_FLOAT, "integer abs");)";
      probe += R"(
        assert(abs(-2.25) == 2.25, "float abs");
        assert(typeof(GetKeyState(0))==VAR_INT && typeof(GetMouseState(0))==VAR_INT, "input type");
        assert(typeof(GetScore())==VAR_INT && typeof(GetPlayerState())==VAR_INT, "gameplay type");
        assert(typeof(Obj_GetType(-1))==VAR_INT && Obj_GetType(-1)==255, "invalid type");
        assert(typeof(ObjFileB_ReadLong(-1))==VAR_INT && typeof(ObjFileB_WriteFloat(-1,1))==VAR_FLOAT, "binary type");
        assert(typeof(ObjRender_GetAlpha(-1))==VAR_FLOAT && ObjRender_GetAlpha(-1)==0, "alpha type");
        let source = [1,2,3,4,5];
        assert(length(source[1 .. 4])==3 && length(slice(source,1,4))==3, "three-argument slice");
        let forward = slice(source,0,5,2);
        let backward = slice([1,2,3,4,5],5,0,-2);
        assert(length(forward)==3 && forward[2]==5 && length(backward)==3 && backward[2]==1, "slice");
        assert(TARGET_PLAYER==25 && TARGET_ALL==23 && INFO_TIMER==15 && INFO_LIFE==9 && INFO_RECT==38, "selectors");
        assert(acceptIds(GetAllItemID())==1 && acceptIds(GetAllShotID(TARGET_ALL))==1, "typed empty IDs");
        assert(acceptIds(ObjCrLaser_GetNodePointerList(-1))==1, "typed empty nodes");
        assert(GetPlayerItemScope()==-1 && !SaveSnapShotA1("none") && !SaveSnapShotA2("none",1,2,3,4), "control");
        SetShotDeleteEventEnable(20,false);
        SetIntersectionVisualization(true);
        assert(EV_REQUEST_SPELL_SCORE==7 && EV_REQUEST_REQUIRE_ALL_DOWN==6 && EV_PLAYER_SHOOTDOWN==15,"events");
        let c = ColorHexToARGB(0x80402010);
        assert(length(c)==4 && c[0]==128 && c[3]==16, "ARGB");
        assert(ColorARGBToHex(c)==0x80402010, "roundtrip");
        let rgb=ColorHexToARGB(0x80402010,COLOR_PERMUTE_RGB);
        assert(length(rgb)==3 && rgb[0]==64 && rgb[2]==16, "RGB");
        assert(ColorHSVtoHexRGB(120,255,255)==65280, "HSV");
        let m=MatrixMultiply([1,0,0,0,0,1,0,0,0,0,1,0,2,3,0,1],[2,0,0,0,0,3,0,0,0,0,1,0,0,0,0,1]);
        assert(m[12]==4 && m[13]==9, "order");
      )";
    }
    if (profile.semantics.typed_int64) {
      std::shared_ptr<engine::stg::game::StgStageScriptObjectManager> world =
        std::make_unique<engine::stg::game::StgStageScriptObjectManager>(nullptr);
      world->set_max_object(32);
      stage.set_object_manager(world);
      auto shot = world->insert_shot(0, true, .5);
      stage.Func_ObjMove_SetPosition({shot, 1.5, -3.25});
      check(stage.ObjMove_GetPosition(shot) == std::vector<double>{1.5, -3.25});
      stage.ObjMove_SetSpeedXY(shot, 3., 4.);
      check(std::abs(stage.ObjMove_GetSpeedX(shot) - 3) < 1e-6);
      check(std::abs(stage.ObjMove_GetSpeedY(shot) - 4) < 1e-6);
      stage.ObjMove_CancelMovement(shot);
      check(stage.ObjMove_GetSpeedX(shot) == 0);
      stage.ObjShot_SetDelayMode(shot, 1, 3, 4);
      stage.ObjShot_SetDelayScaleParameter(shot, 1, 5, 10);
      auto& style = world->shot_extras().styles.get(static_cast<unsigned>(shot));
      check(style.size.evaluate({.remaining = 5, .mode = style.mode}) == 2.);
      stage.ObjShot_SetIntersectionScaleXY(shot, 1.25);
      check(style.scale_x == 1.25 && style.scale_y == 1.25);
      auto group = stage.ObjMoveParent_Create();
      check(group >= 0);
      stage.ObjMoveParent_SetParentObject(group, shot);
      auto child = world->insert_shot(0, true, .5);
      stage.ObjMoveParent_AddChild(group, child);
      check(stage.ObjMoveParent_GetChildren(group).length_as_array() == 1);
      stage.ObjMove_SetRelativePosition(child, 2, 0);
      stage.ObjMoveParent_SetTransformScale(group, 2., 3.);
      stage.ObjMoveParent_SetTransformOrder(group, 1);
      stage.ObjMoveParent_SetTransformAngle(group, 90.);
      auto* parent = world->find_parent(group);
      check(parent != nullptr);
      world->update_parent(*parent);
      auto pos = stage.ObjMove_GetPosition(child);
      check(pos.size() == 2 && std::abs(pos[0] - 1.5) < 1e-6 && std::abs(pos[1] - .75) < 1e-6);
      check(stage.ObjMove_GetParent(child) == group && stage.ObjMoveParent_GetParentObject(group) == shot);
      check(std::abs(stage.ObjMove_GetDistanceFromParent(child) - 4.) < 1.e-6);
      check(std::abs(stage.ObjMove_GetAngleFromParent(child) - 90.) < 1.e-6);
      stage.ObjMoveParent_ApplyTransformation(group);
      check(stage.ObjMoveParent_GetTransformAngle(group) == 0);
      auto other_group = stage.ObjMoveParent_Create();
      stage.ObjMoveParent_TransferChildren(group, other_group);
      check(stage.ObjMove_GetParent(child) == other_group);
      check(stage.ObjMoveParent_GetChildren(group).length_as_array() == 0);
      check(stage.ObjMoveParent_GetChildren(other_group).length_as_array() == 1);
      stage.ObjMoveParent_SetTransformScaleX(other_group, 3.);
      stage.ObjMoveParent_SetTransformScaleY(other_group, 4.);
      check(stage.ObjMoveParent_GetTransformScaleX(other_group) == 3.);
      check(stage.ObjMoveParent_GetTransformScaleY(other_group) == 4.);
      stage.ObjMoveParent_SetTransformAngularAcceleration(other_group, 2.);
      stage.ObjMoveParent_SetTransformAngularMaxVelocity(other_group, 3.);
      stage.ObjMoveParent_SetTransformAngularVelocity(other_group, 2.);
      stage.ObjMoveParent_SetPositionOffsetCircle(other_group, 90., 7.);
      stage.ObjMoveParent_SetChildMotionEnable(other_group, false);
      auto* other = world->find_parent(other_group);
      check(other && !other->move_child && std::abs(other->offset.y - 7.) < 1.e-6);
      world->update_parent(*other);
      check(stage.ObjMoveParent_GetTransformAngle(other_group) == 3.);
      stage.ObjMoveParent_ResetTransformation(other_group);
      check(other->scale_x == 1. && other->scale_y == 1. && other->angle == 0.);
      stage.ObjMove_RemoveParent(child);
      check(stage.ObjMoveParent_GetChildren(other_group).length_as_array() == 0);
      auto const empty_pattern = stage.ObjPatternShot_FireReturn(-1);
      auto*      stage_types   = stage.get_default_script_type_manager();
      control_host(device, stage);
      for (auto const& list: {stage.GetAllItemID(), stage.GetAllShotID(23), stage.ObjCrLaser_GetNodePointerList(-1)})
        check(!list.length_as_array() && list.get_type()->get_element() == stage_types->get_int_type());
      check(empty_pattern.has_data() && empty_pattern.length_as_array() == 0);
      check(empty_pattern.get_type() && empty_pattern.get_type()->get_element() == stage_types->get_int_type());
      stage.ObjMove_AddPatternA5(child, 0, 2., 0., 0., 3., 1., 2., 4., -1, -1);
      auto* body = world->movement_at(child);
      body->stage_move();
      check(std::abs(body->get_direction_angle() - 3.) < 1e-5);
      body->stage_move();
      check(std::abs(body->get_direction_angle() - 7.) < 1e-5);
      stage.ObjMove_AddPatternD2(child, 0, 10., 20., 2.);
      body->stage_move();
      body->stage_move();
      check(stage.ObjMove_GetPosition(child) == std::vector<double>{10., 20.});
      auto                        curve = world->insert_shot(0, true, .5, engine::world::Beam::curve);
      engine::stg::game::ShotView beam{*world, curve};
      for (auto form:
           {engine::world::Beam::normal,
            engine::world::Beam::loose,
            engine::world::Beam::straight,
            engine::world::Beam::curve}) {
        auto id = world->insert_shot(0, true, .5, form);
        check(id >= 0);
        for (auto interval: {5, 0}) {
          stage.Func_ObjShot_SetGrazeInvalidFrame({id, interval});
          check(world->shots_.interval[world->row_index(static_cast<unsigned>(id))] == interval);
        }
      }
      beam.history().push({2., 3.}, 32);
      auto handles = stage.ObjCrLaser_GetNodePointerList(curve);
      check(handles.length_as_array() == 1);
      auto handle = handles.index_as_array(0).as_int();
      stage.ObjCrLaser_SetNodePosition(curve, handle, 7., 11.);
      stage.ObjCrLaser_SetNodeWidthScale(curve, handle, 2.);
      check(stage.ObjCrLaser_GetNodePosition(curve, handle) == std::vector<double>{7., 11.});
      check(stage.ObjCrLaser_GetNodePointerList(child).length_as_array() == 0);
      stage.ObjCrLaser_SetNodeAngle(curve, handle, 23.);
      stage.ObjCrLaser_SetNodeColor(curve, handle, 0xff123456);
      check(stage.ObjCrLaser_GetNodePointer(curve, 0) == handle && stage.ObjCrLaser_GetNodeAngle(curve, handle) == 23.);
      check(
        stage.ObjCrLaser_GetNodeColorHex(curve, handle) == 0xff123456
        && stage.ObjCrLaser_GetNodeColor(curve, handle).index_as_array(1).as_int() == 52
      );
      check(stage.ObjCrLaser_GetNodeWidthScale(curve, handle) == 2.);
      auto& trail = *world->shot_extras().styles.find(static_cast<unsigned>(curve));
      beam.history().push({8., 12.}, 32);
      // A raw history push bypasses the parallel handle insertion in run_frame_step.
      trail.nodes.push_front({.handle = ++world->node_serial, .angle = {}});
      stage.Func_ObjLaser_SetLength({curve, 1});
      check(beam.data.lasers.length[beam.slot()] == 1 && trail.length == 1);
      check(beam.history().size() == 2 && trail.nodes.size() == 2);
      check(stage.ObjCrLaser_GetNodePosition(curve, handle) == std::vector<double>{7., 11.});
      beam.history().push({15., 20.}, beam.data.lasers.length[beam.slot()]);
      check(beam.history().size() == 1 && beam.history()[0].x == 15. && beam.history()[0].y == 20.);
      beam.history().push({21., 22.}, 0);
      check(beam.history().size() == 0);
      trail.nodes.clear();

      beam.set_automatic_deletion(false);
      beam.set_delay(12);
      stage.Func_ObjLaser_SetLength({curve, 4});
      for (int i{}; i < 4; ++i) beam.run_frame_step();
      check(beam.history().size() == 4 && trail.nodes.size() == 4);
      stage.ObjLaser_SetMaxLength(curve, 1);
      stage.ObjLaser_SetExtendRate(curve, -2.);
      auto const delayed_head = trail.nodes.front().handle;
      beam.run_frame_step();
      // zlabel StgCurveLaserObject::_Move pushes a node even when movement
      // and length extension are suspended by the launch delay.
      check(beam.data.lasers.length[beam.slot()] == 4 && trail.nodes.front().handle != delayed_head);
      stage.ObjShot_SetDelayMotionEnable(curve, true);
      beam.run_frame_step();
      check(beam.data.lasers.length[beam.slot()] == 2 && trail.length == 2);
      check(beam.history().size() == 2 && trail.nodes.size() == 2);
      stage.ObjShot_SetDelayMotionEnable(curve, false);
      auto const head = trail.nodes.front().handle;
      beam.run_frame_step();
      check(beam.data.lasers.length[beam.slot()] == 2 && trail.nodes.front().handle != head);
      stage.Func_ObjLaser_SetLength({curve, 1});
      beam.run_frame_step();
      check(beam.history().size() == 1 && trail.nodes.size() == 1 && trail.nodes.front().handle != head);
      stage.ObjShot_SetDelayMotionEnable(curve, true);
      beam.run_frame_step();
      check(beam.history().size() == 1 && trail.nodes.size() == 1 && trail.nodes.front().handle != head);

      auto                        straight = world->insert_shot(0, true, .5, engine::world::Beam::straight);
      engine::stg::game::ShotView ray{*world, straight};
      ray.set_automatic_deletion(false);
      ray.set_delay(5);
      stage.Func_ObjLaser_SetLength({straight, 3});
      stage.ObjLaser_SetMaxLength(straight, 12);
      stage.ObjLaser_SetExtendRate(straight, 2.);
      ray.run_frame_step();
      check(ray.data.lasers.length[ray.slot()] == 5);

      auto                        loose = world->insert_shot(0, true, .5, engine::world::Beam::loose);
      engine::stg::game::ShotView moving_ray{*world, loose};
      moving_ray.set_automatic_deletion(false);
      moving_ray.set_delay(5);
      stage.Func_ObjLaser_SetLength({loose, 3});
      stage.ObjLaser_SetMaxLength(loose, 12);
      stage.ObjLaser_SetExtendRate(loose, 2.);
      moving_ray.run_frame_step();
      check(moving_ray.data.lasers.length[moving_ray.slot()] == 3);
      stage.ObjShot_SetDelayMotionEnable(loose, true);
      moving_ray.run_frame_step();
      check(moving_ray.data.lasers.length[moving_ray.slot()] == 5);

      auto particle = stage.ObjParticleList_Create(
        label ? engine::dx::DxScript::ZL_OBJ_PARTICLE_LIST_2D : engine::dx::DxScript::OBJ_PARTICLE_LIST_2D
      );
      check(particle >= 0 && stage.Obj_IsExists(particle));
      check(
        stage.ObjParticleList_Create(label ? engine::dx::DxScript::ZL_OBJ_TEXT : engine::dx::DxScript::OBJ_TEXT) == -1
      );
      check(stage.IsIntersected_Point_Ellipse(0, 0, 0, 0, -2, 4));
      stage.ObjParticleList_SetScaleZ(particle, 7);
      check(stage.get_object_pointer(particle)->prim_part()->particles->next.pose.scale_.z == 7);
      stage.SetInvalidPositionReturn(-42, -84);
      check(stage.ObjCrLaser_GetNodePosition(curve, -1) == std::vector<double>{-42, -84});
      stage.ObjParticleList_SetScale(particle, 2.);
      stage.ObjParticleList_SetPosition(particle, 1., 2., 3.);
      stage.ObjParticleList_SetColor(particle, 0x123456);
      stage.ObjParticleList_SetAlpha(particle, 128);
      stage.ObjParticleList_AddInstance(particle);
      stage.ObjParticleList_SetScale(particle, 3., 4., 5.);
      auto& list = *stage.get_object_pointer(particle)->prim_part()->particles;
      check(list.instances.size() == 1 && list.instances[0].color == 0x80123456u);
      check(
        list.instances[0].pose.position_.z == 3 && list.instances[0].pose.scale_.x == 2 && list.next.pose.scale_.z == 5
      );
      check(stage.GetPlayerPosition() == std::vector<double>{0., 0.});
      stage.ObjItem_SetMoveToPlayer(shot, true);
      check(!stage.ObjItem_IsMoveToPlayer(shot));
      stage.ObjRender_SetScaleXYZ(particle, 2.5);
      stage.ObjRender_SetColor(particle, 0x1256ef);
      check((stage.ObjRender_GetColorHex(particle) & 0xffffff) == 0x1256ef);
      stage.ObjSound_SetFrequency(-1, 0.);
      check(stage.ObjSound_GetInfo(-1, 2).as_int() == 0);
      check(!stage.ObjSound_GetInfo(-1, 10).get_type());
      probe += R"(
        let o=Obj_Create();
        assert(Obj_IsExists(o), "create");
        Obj_SetValueI(o,0x1000000000000001,22);
        assert(Obj_GetValueI(o,0x1000000000000001)==22 && Obj_GetValueDI(o,1,-3)==-3,"keys");
        Obj_DeleteValueI(o,0x1000000000000001);
        assert(!Obj_IsValueExistsI(o,0x1000000000000001),"delete integer key");
        Obj_Delete(o);
        assert(!Obj_IsExists(o),"delete");
      )";
    }
    probe += "SetScriptResult(1);}";
    check(
      stage.set_source(probe)
      && stage.compile_source_unit()
      && stage.run_script("Test")
      && stage.get_result_value().as_real() == 1
    );
    for (auto name: exclusive) check(registered(name) == label);
    for (auto name: constants) check(registered(name) == profile.semantics.typed_int64);
    check(!registered("M_SQRT1_2") && !registered("abs") && !registered("FLOAT_CLASSIFY_ZERO"));
    if (!profile.semantics.typed_int64) {
      check(host.registered_functions().size() == 49);
      check(host.set_source(
        "function range(x){return x;} function sqrt(x){return range(x);} @Test { SetScriptResult(sqrt(7)); }"
      ));
      check(host.compile_source_unit() && host.run_script("Test") && host.get_result_value().as_real() == 7);
      continue;
    }
    for (auto name: shared) check(registered(name));
    if (label) {
      unsigned leaves{}, pure{}, direct{}, values{};
      for (auto const& e: host.registered_functions()) {
        if (
          !e.leaf
          || (e.dialects != std::to_underlying(Dialect::ph3sx) && e.dialects != std::to_underlying(Dialect::zlabel))
        )
          continue;
        ++leaves;
        pure   += !e.effects.bits();
        direct += e.direct != nullptr;
        values += e.direct_values != nullptr;
      }
      std::println("standard leaf={} pure={} direct={} direct_values={}", leaves, pure, direct, values);
      check(leaves == 176 && pure == 98 && direct == values);
    }
    for (auto id: {NumericBinding::min, NumericBinding::max}) {
      auto name    = id == NumericBinding::min ? "min" : "max";
      auto entries = host.registered_functions();
      check(ranges::count(entries, name, &NativeFunction::name) == 1);
      auto entry = ranges::find(entries, name, &NativeFunction::name);
      check(entry->leaf && entry->numeric == id && entry->arguments == 2);
    }
    auto binding = [&](std::string_view name, unsigned count, bool variadic = false) -> NativeFunction {
      auto entries = host.registered_functions();
      auto it      = ranges::find_if(entries, [&](auto const& e) {
        return e.name == name && e.arguments == count && e.variadic == variadic;
      });
      check(it != entries.end());
      return *it;
    };
    for (auto const& [name, n]: std::to_array<std::pair<std::string_view, unsigned>>({
           {          "clamp", 3},
           {          "hypot", 2},
           {           "rsin", 1},
           {           "rcos", 1},
           {      "ToRadians", 1},
           { "NormalizeAngle", 1},
           {       "distance", 4},
           {    "Float_IsNan", 1},
           { "Float_Classify", 1},
           {"Kinematic_V_UAT", 3},
           {    "CountDigits", 1}
    })) {
      if (!label && (name == "Kinematic_V_UAT" || name == "CountDigits")) continue;
      auto entry = binding(name, n);
      check(entry.leaf && !entry.effects.bits());
      check(
        static_cast<bool>(entry.direct) == (name != "CountDigits")
        && static_cast<bool>(entry.direct_values) == static_cast<bool>(entry.direct)
      );
    }
    for (auto const& [name, n]: std::to_array<std::pair<std::string_view, unsigned>>({
           {                  "Rotate2D", 3},
           {                  "Rotate2D", 5},
           {                  "Rotate3D", 6},
           {                  "Rotate3D", 9},
           {                      "atoi", 1},
           {                      "atoi", 2},
           {"LoadCommonDataValuePointer", 1},
           {"LoadCommonDataValuePointer", 2},
           {              "DigitToArray", 1},
           {              "DigitToArray", 2}
    })) {
      if (!label && name == "DigitToArray") continue;
      check(binding(name, n).leaf);
    }
    for (auto name:
         {"Interpolate_Linear",
          "Interpolate_Smooth",
          "Interpolate_Smoother",
          "Interpolate_Accelerate",
          "Interpolate_Decelerate",
          "Interpolate_X"}) {
      auto e = binding(name, std::string_view{name} == "Interpolate_X" ? 4 : 3);
      check(e.scalar_overload && e.direct && e.direct_values);
    }
    check(binding("StringFormat", 3, true).effects.allocates);
    check(binding("WriteLog", 1, true).effects.writes == Domain::state);
    check(binding("prand", 2).effects.writes == Domain::state);
    for (auto entry: {binding("GetSystemTimeNanoS", 0), binding("atoi", 1), binding("Interpolate_X_PackedInt", 4)})
      check(entry.integral_result && !entry.direct && !entry.direct_values);
    engine::stg::game::ManagedScript managed(
      engine::runtime::ClientServices{.files = &fixture::files, .hooks = fixture::script_hooks(), .dialect = profile}
    );
    for (auto const& [name, count]: std::to_array<std::pair<std::string_view, int>>({
           {            "LoadScript",  1},
           {    "LoadScriptInThread",  1},
           {          "UnloadScript",  1},
           { "UnloadScriptFromCache",  1},
           {           "StartScript",  1},
           {           "StartScript",  2},
           {           "CloseScript",  1},
           {         "IsCloseScript",  1},
           {        "GetOwnScriptID",  0},
           {          "GetEventType",  0},
           {      "GetEventArgument",  1},
           { "GetEventArgumentCount",  0},
           {     "SetScriptArgument",  3},
           {       "GetScriptResult",  1},
           {   "SetAutoDeleteObject",  1},
           {"GetAllObjectIdInScript",  0},
           {"GetAllObjectIdInScript",  1},
           {  "GetAllObjectIdInPool",  0},
           {           "NotifyEvent", -3},
           {        "NotifyEventOwn", -2},
           {        "NotifyEventAll", -2},
           {           "PauseScript",  2},
           {       "GetScriptStatus",  1}
    })) {
      check(ranges::any_of(managed.registered_functions(), [&](auto const& entry) {
        return entry.name == name
            && entry.variadic == (count < 0)
            && std::cmp_equal(entry.arguments, count < 0 ? -count - 1 : count);
      }));
    }
    std::string source = R"dnc(@Test {
      assert(RaiseMessageWindow("親","試験😀") == 1 && RaiseMessageWindow("親","試験😀",4) == 7, "message");
      WriteLog("single");
      WriteLog("many", 1, "more");
      assert(typeof(GetSystemTimeNanoS()) == VAR_INT && typeof(Float_Classify(0.0)) == VAR_INT, "typed results");
      assert(typeof(atoi("9007199254740993")) == VAR_INT && atoi("9007199254740993") == 9007199254740993i, "exact");
      assert(Rotate2D(3,4,0,1,2) == [3.0,4.0] && Rotate3D(3,4,5,0,0,0,1,2,3) == [3.0,4.0,5.0], "origins");
      assert(Float_GetSign(-0.0) == -1 && Float_IsInf(1.0/0.0), "nonfinite");
      assert(IsDirectoryExists("archive-dir") && !IsDirectoryExists("missing-child-dir"), "directory");
      assert(GetParentScriptDirectory() == "親/😀/" && GetFileName("親/😀.txt") == "😀.txt", "UTF-8 path");
      assert(GetFileNameWithoutExtension("親/😀.txt") == "😀" && GetFileExtension("親/😀.txt") == ".txt", "file parts");
      assert(RegexReplace("a1b2c", "[0-9]", "[$`]") == "a[a]b[b]c", "prefix per match");
      assert(RegexReplace("ab","^|a","X")=="XXb","empty alternative before nonempty");
      assert(RegexReplace("ab","a*?","X")=="XXXbX","lazy iterator progress");
      assert(RegexMatchRepeated("ab","^|a")==[[""],["a"]],"empty match retry");
      assert(RegexMatch("ab","(a?){2}b")[1]=="","empty required repetition");
      assert(RegexMatch("ab","(?:(a)|b)+")[1]=="","reset nested capture");
      assert(RegexMatch("ab","(?:(?=(a))z|a)b")[1]=="","failed lookahead rollback");
      assert(StringFormat("%#.4g %#.4G %#.3g %#.0g","ffff",1.5,120000.0,0.001,0.0)=="1.500 1.200E+05 0.00100 0.","alternate general");
      assert(StringFormat("%08.2f|%08.2f","ff",1.0/0.0,-1.0/0.0) == "     inf|    -inf", "nonfinite padding");
      assert(StringFormat("%.2s","s","A😀B") == "A😀", "scalar precision");
      assert(StringFormat("%*.*f","ddf",-6,2,1.5) == "1.50  ", "dynamic width");
      assert(StringFormat("%.1a %.1A","ff",1.5,1.5) == "0x1.8p+0 0X1.8P+0", "hex float");
      assert(StringFormat("%c","d",128512) == "😀" && StringFormat("%c","d",55296) == "[invalid format]", "scalar");
      assert(StringFormat("%c","l",4294967361) == "[invalid format]", "wide scalar");
      assert(vtos("d",9007199254740993i) == "9007199254740993" && vtos("s","😀") == "😀", "vtos");
      assert(vtos("q",1) == "[invalid format]" && rtos("0..0",1) == "[invalid format]", "invalid format");
      assert(Float_IsInf(ator("-inf")) && Float_IsNan(ator("nan")) && ator("0x1.8p2") == 6, "ator");
      assert(Float_IsInf(as_float("inf")) && Float_IsNan(as_float("nan")), "float conversion");
      assert(SplitString(",a|,b,",",|") == ["","a","","b",""] && SplitString("",",") == [""], "split fields");
      assert(GetFileDirectoryFromModule("abc/xyz.txt") == "abc/", "relative directory");
      assert(RegexMatch("A😀B","^A(.)B$")[1] == "😀" && RegexReplace("A😀B","😀","字") == "A字B", "scalar regex");
      assert(M_PI > 3.14 && M_PI_X2 == M_PI * 2 && VAR_STRING == 64 && VAR_INT == 1, "constants");
      assert(Float_IsInf(INF) && Float_IsNan(NAN) && Float_Classify(0) == FLOAT_TYPE_ZERO, "floats");
      assert(FLOAT_TYPE_ZERO==0 && FLOAT_TYPE_NORMAL==-1 && FLOAT_TYPE_SUBNORMAL==-2,"UCRT finite categories");
      assert(Float_Classify(1.0)==-1 && Float_Classify(INF)==1 && Float_Classify(NAN)==2,"UCRT classification");
      assert(FLOAT_TYPE_NAN==2 && FLOAT_TYPE_INFINITY==1,"UCRT special categories");
      assert(sqrt(9) == 3 && clamp(5,1,2) == 2 && hypot(3,4) == 5 && nroot(16,2) == 4, "math");
      assert(Float_CopySign(4,-1) == -4 && Float_GetSign(-9) == -1 && log2(8) == 3 && logn(4,2) == 2, "sign log");
      assert(exp(0) == 1 && erf(0) == 0 && gamma(3) == 2 && cbrt(1) == 1, "special");
      assert(ToRadians(180) == M_PI && ToDegrees(M_PI) == 180 && rsincos(0) == [0.0,1.0], "radians");
      assert(rcos(0) == 1 && rsin(0) == 0 && rtan(0) == 0 && racos(1) == 0, "trig rad");
      assert(rasin(0) == 0 && ratan(0) == 0 && ratan2(0,1) == 0 && rdottheta(0,0,1,0) == 0, "inverse");
      assert(dottheta(0,0,0,1) == 90 && ReflectAngleR(0,1) == 2 && AngularDistanceR(1,2) == 1, "direction");
      assert(NormalizeAngleR(1) == 1 && Rotate3D(1,2,3,0,0,0) == [1.0,2.0,3.0], "rotation");
      assert(NormalizeAngle(-10) == 350 && AngularDistance(350,10) == 20 && ReflectAngle(5,20) == 35, "angle");
      assert(distance(1,2,4,6) == 5 && distancesq(1,2,4,6) == 25 && sincos(0) == [0.0,1.0], "vector");
      assert(Interpolate_X(2,6,0.5,LERP_LINEAR) == 4 && Interpolate_X_Angle(350,10,0.5,0) == 0, "lerp");
      assert(Interpolate_Linear(2,6,0.5) == 4 && Interpolate_Smoother(2,6,0.5) == 4, "smooth");
      assert(Interpolate_Accelerate(2,6,0.5) == 3 && Interpolate_Decelerate(2,6,0.5) == 5, "ease");
      assert(Interpolate_Modulate(2,6,0,0.5) == 4 && Interpolate_Overshoot(2,6,0,0.5) == 4, "wave");
      assert(Interpolate_QuadraticBezier(0,4,2,0.5) == 2 && Interpolate_CubicBezier(0,4,2,1,0.5) == 2, "bezier");
      assert(Interpolate_Hermite(0,0,2,4,0,0,0,0,0.5) == [1.0,2.0] && Interpolate_X_AngleR(0,2,0.5,0) == 1, "hermite");
      assert(Interpolate_X_PackedInt(0,0x8080,0.5,0) == 0x4040 && Interpolate_X_Array([2,6],1.5,0) == 4, "packed");
      assert(Interpolate_Smooth([0,1],[4,5],0.5) == [2.0,3.0] && Rotate2D(1,2,0) == [1.0,2.0], "array");
      assert(atoi("7fffffffffffffff",16) == 0x7fffffffffffffff && itoa(1 << 60) == "1152921504606846976", "wide");
      assert(atoi(" -0x8000000000000000",0) == (-1 << 63) && atoi("+077tail",0) == 63, "radix");
      assert(atoi("9223372036854775808") == 0x7fffffffffffffff && atoi("invalid") == 0, "saturation");
      assert(StringFormat("%04d:%s","ds",12,"abc") == "0012:abc", "format");
      assert(StringFormat("%0d%00d%02.1f","ddf",1,2,3.5) == "123.5", "padding");
      assert(StringFormat("%f","s","bad") == "[invalid format]", "format mismatch");
      assert(RegexMatch("abc123","^([a-z]+)([0-9]+)$")[2] == "123", "capture");
      assert(RegexMatch("abcabc","^([a-z]+)\\1$")[1] == "abc", "backreference");
      assert(RegexReplace("abc123","([a-z]+)([0-9]+)","$2-$1") == "123-abc", "substitute");
      assert(RegexMatch("abcd","a(b)c")[1] == "b" && RegexReplace("aa","a","b") == "bb", "regex");
      assert(length(RegexMatchRepeated("aba","a")) == 2 && SplitString2("a..b..","..") == ["a","b",""], "split");
      reset_count_rand(); reset_count_prand(); psrand(7);
      let saved = prand(0,1); psrand(7);
      assert(saved == prand(0,1) && rand_int(2,2) == 2 && count_rand() == 1 && count_prand() == 2, "random");
      let id = LoadCommonDataValuePointer("key", 3);
      assert(GetCommonDataPtr(LoadCommonDataValuePointer("key")) == 3, "load without default");
      assert(IsValidCommonDataValuePointer(id) && GetCommonDataPtr(id) == 3, "pointer");
      SetCommonDataPtr(id, 1 << 60);
      assert(GetCommonData("key",0) == 1 << 60, "put");
      DeleteCommonData("key"); SetCommonData("key",7);
      SetCommonDataPtr(id,42);
      assert(!IsValidCommonDataValuePointer(id) && GetCommonDataPtr(id,9) == 9 && GetCommonData("key") == 7,"stale");
      CreateCommonDataArea("named");
      let named = LoadAreaCommonDataValuePointer("named","v",5);
      assert(GetAreaCommonData("named","v") == 5,"get");
      DeleteWholeAreaCommonData("named");
      assert(!IsValidCommonDataValuePointer(named),"removed");
    )dnc";
    if (label)
      source += R"(
      assert(CountDigits(9999999999999999) == 17 && CountDigits(0) == 1 && DigitToArray(-23,3) == [0,2,3] && triangular(4) == 10, "digit");
      assert(IsUpper("ABC") && ToLower("ABC") == "abc" && IsAscii("a") && IsAlpha('x'), "case");
      assert(ToUpper("a😀ß") == "A😀ß" && ToLower("ÉZ") == "Éz", "stable case");
      assert(!IsAscii("😀") && !IsAlpha("É") && IsAlnum("A2") && IsLower("z"), "stable classification");
      assert(Kinematic_U_VAD(5,2,4) == 3 && Kinematic_V_UAD(3,2,4) == 5, "speed");
      assert(Kinematic_U_VDT(5,4,1) == 3 && Kinematic_U_ADT(2,4,1) == 3, "initial");
      assert(Kinematic_V_UAT(3,2,1) == 5 && Kinematic_V_UDT(3,4,1) == 5 && Kinematic_V_ADT(2,4,1) == 5, "final");
      assert(Kinematic_A_UVD(3,5,4) == 2 && Kinematic_A_UVT(3,5,1) == 2, "acceleration");
      assert(Kinematic_A_UDT(3,4,1) == 2 && Kinematic_A_VDT(5,4,1) == 2, "acceleration");
      assert(Kinematic_D_UVA(3,5,2) == 4 && Kinematic_D_UAT(3,2,1) == 4 && Kinematic_D_VAT(5,2,1) == 4, "distance");
      assert(Kinematic_T_UVA(3,5,2) == 1 && Kinematic_T_UVD(3,5,4) == 1, "time");
      assert(Kinematic_T_UAD(3,2,4) == 1 && Kinematic_T_VAD(5,2,4) == 1, "time");
      assert(Kinematic_U_VAT(10,2,3) == 4 && Kinematic_D_UVT(1,3,2) == 4 && nsimplex(3,2) == 6, "kinematic");
      assert(length(GetPoints_Line(0,0,1,1,2)) == 4 && length(GetPoints_Circle(0,0,4,1,0)) == 4, "points");
      assert(length(GetPoints_Ellipse(0,0,6,1,2,0,0)) == 6 && length(GetPoints_EquidistantEllipse(0,0,6,1,2,0,0)) == 6, "ellipse");
      assert(length(GetPoints_RegularPolygon(0,0,3,1,1,5,0)) == 6 && tetrahedral(3) == 10, "shape");
      assert(CartesianToPolar(2,0) == [2.0,0.0] && CartesianToPolarR(2,0) == [2.0,0.0], "polar");
      assert(PolarToCartesianR(2,0) == [2.0,0.0] && cossin(0) == rcossin(0), "cartesian");
      assert(sinh(0) == 0 && tanh(0) == 0 && asinh(0) == 0 && acosh(1) == 0 && atanh(0) == 0, "hyperbolic");
      assert(sec(0) == 1 && rsec(0) == 1 && asec(1) == 0 && rasec(1) == 0 && cas(0) == rcas(0), "reciprocal");
      assert(csc(90) == 1 && rcsc(M_PI_2) == 1 && acsc(1) == 90 && racsc(1) == M_PI_2, "cosecant");
      assert(cot(45) == rcot(M_PI_4) && acot(1) == 45 && racot(1) == M_PI_4, "cotangent");
      assert(sech(0) == 1 && asech(1) == 0 && csch(1) == 1.0/sinh(1) && coth(1) == 1.0/tanh(1), "sech");
      assert(acsch(1) == asinh(1) && acoth(2) == atanh(0.5), "inverse hyperbolic");
      assert(choose([3]) == 3 && pchoose([5]) == 5 && shuffle([1]) == [1], "choose");
      assert(rand_int_array(2,4,4) == [4,4] && prand_int_array(2,5,5) == [5,5] && length(rand_array(2,0,1)) == 2, "samples");
      loop(1024) {
        assert(rand_int(0,0) == 0 && prand_int(0,0) == 0, "truncation");
        let x = rand_int(-5,-1); assert(x >= -5 && x <= 0, "signed truncation");
      }
      assert(PolarToCartesian(2,0) == [2.0,0.0] && cosh(0) == 1 && sec(0) == 1, "trig");
      reset_count_prand();
      assert(DigitToArray(123) == [1,2,3] && DigitToArray(12,3) == [0,1,2], "digit overloads");
      assert(rand_array(2,0.25,0.25) == [0.25,0.25], "fractional bounds");
      assert(length(prand_array(3,0,1)) == 3 && length(pshuffle([1,2,3])) == 3 && count_prand() == 5, "draws");
    )";
    source += "SetScriptResult(42); }";
    check(host.set_source(source));
    if (!host.compile_source_unit() || !host.run_script("Test")) {
      std::println("library error {}", engine::text::to_utf8(host.error_message_text()).value_or(""));
      check(false);
    }
    check(dialogs == 2 && host.get_result_value().as_int() == 42);
    for (auto bad: {R"(StringFormat("hello","");)", "WriteLog();"}) {
      fixture::ScriptClientBase invalid(profile);
      check(invalid.set_source(bad) && !invalid.compile_source_unit());
    }
  }
  library_files.clear();
  check(fs::remove(engine::io::native_path(archive)) && fs::remove(folder));
}

void reflected_bindings() {
  ScalarProbe scalar;
  std::array  args_fast{2., 6., .5};
  check(scalar_bindings[0].direct(&scalar, args_fast.data()) == 4.);
  std::array inputs{
    ScriptValue(&real_descriptor, 2.), ScriptValue(&real_descriptor, 6.), ScriptValue(&real_descriptor, .5)
  };
  double blended{};
  check(scalar_bindings[0].direct_values(&scalar, inputs.data(), blended) && blended == 4.);
  inputs[0] = ScriptValue::from_cell(Value::sequence(nullptr));
  check(!scalar_bindings[0].direct_values(&scalar, inputs.data(), blended));
  constexpr auto constants = collect_constants<ProbeConstant, fixture::function, [](std::string_view name, auto n) {
    return fixture::function{name, fixture::constant<n.value>::func, 0};
  }>();
  static_assert(constants.size() == 2 && constants[0].name == "first" && constants[0].number == 41);
  static_assert(constants[1].name == "NULL" && constants[1].number == 0);
  constexpr auto table   = collect_bindings<ProbeHost, fixture::BindingAdapter>();
  constexpr auto add     = binding_index(table, "Add");
  constexpr auto test_fn = binding_index(table, "test");
  constexpr auto text_fn = binding_index(table, "text");
  constexpr auto set_fn  = binding_index(table, "Set");
  static_assert(table.size() == 5 && add < table.size() && table[add].arguments == 2);
  static_assert(table[add].return_kind == Kind::real && table[test_fn].return_kind == Kind::boolean);
  static_assert(table[test_fn].arguments == 1);
  static_assert(table[text_fn].return_kind == Kind::array && table[text_fn].arguments == 1 && !table[text_fn].direct);
  static_assert(table[set_fn].return_kind == Kind::empty);
  using Digits =
    fixture::BindingAdapter::Thunk<ProbeHost, &ProbeHost::digits, double, int, int, int, int, int, int, int, int, int>;
  constexpr auto digits = binding_index(table, "Digits");
  static_assert(table[digits].arguments == 9 && table[digits].direct == Digits::direct);
  auto     common = fixture::ScriptClientBase::bindings();
  unsigned math   = 0;
  for (auto const& fn: common) {
    if (fn.numeric != NumericBinding::none) {
      ++math;
      check(fn.leaf && !fn.direct && fn.return_kind == Kind::real);
    }
    if (fn.name == "GetCurrentScriptDirectory") check(fn.return_kind == Kind::array);
    if (fn.name == "rand") check(fn.direct && fn.arguments == 2 && fn.return_kind == Kind::real);
    if (fn.name == "GetCommonData" || fn.name == "GetAreaCommonData") check(fn.return_kind == Kind::empty);
    if (fn.name == "ator") check(fn.return_kind == Kind::real);
  }
  check(common.size() == 48 && math == 11);
  auto dx = engine::dx::dx_functions();
  check(dx.size() == 450);
  check(ranges::count(dx, std::to_underlying(Dialect::core), &NativeFunction::dialects) == 222);
  unsigned numeric = 0, direct = 0;
  for (auto const& fn: dx) {
    if (fn.dialects != std::to_underlying(Dialect::core)) continue;
    if (fn.numeric != NumericBinding::none) {
      ++numeric;
      check(fn.leaf && !fn.direct);
    }
    if (fn.direct) {
      ++direct;
      check(fn.leaf && fn.arguments <= 6);
    }
    if (
      fn.name == "ObjPrim_SetVertexUVT"
      || fn.name == "ObjPrim_SetVertexColor"
      || fn.name == "ObjPrim_SetVertexAlpha"
      || fn.name == "ObjPrim_Create"
      || fn.name == "GetObjectDistance"
    )
      check(fn.direct);
    if (fn.name == "Obj_GetValue" || fn.name == "Obj_GetValueD")
      check(fn.leaf && !fn.direct && fn.return_kind == Kind::empty);
    if (fn.name == "ObjPrim_SetTexture") check(fn.leaf && !fn.direct);
    if (fn.name == "ObjShader_SetShaderF") check(!fn.leaf && !fn.direct);
  }
  check(numeric == 9 && direct == 58);
  ProbeHost  host;
  std::array args{10.75, 1.5};
  check(table[add].direct(&host, args.data()) == 21.5 && table[test_fn].direct(&host, args.data()) == 1.);
  check(table[set_fn].direct(&host, args.data()) == 0. && host.base == 1);

  for (auto mode: {Jit::off, Jit::offline}) {
    Runtime runtime;
    runtime.options.mode = mode;
    fixture::script_engine::Installation install(runtime);
    fixture::script_type_manager         types;
    auto                                 bindings = table;
    // Test-only callbacks are outside the production API registry.
    for (auto& fn: bindings)
      if (fn.direct) fn.effects = {Domain::state, Domain::state};
    // Numeric calls must not enter the boxed callbacks.
    for (auto& fn: bindings)
      if (fn.direct)
        fn.func = [](fixture::script_machine*, int, fixture::value const*) -> fixture::value { std::terminate(); };
    fixture::script_engine code(
      &types,
      R"(
      @Event {
        let result = Digits(1, 2, 3, 4, 5, 6, 7, 8, 9);
        let a = Add(10.75, 1.5);
        let b = test(10);
        Set(0);
        assert(result == 123456789 && a == 21.5 && b && Add(1, 2) == 3, "direct");
      }
    )",
      static_cast<int>(bindings.size()),
      bindings.data()
    );
    check(!code.get_error());
    host.base = 10;
    telemetry::Profile profile;
    profile.detail = true;
    profile.start();
    fixture::script_machine vm(&code);
    vm.data = &host;
    vm.run();
    vm.notify();
    check(!vm.get_error() && host.base == 0);
    check(
      profile.bindings[1][profile.binding_ids.at("Add") - 1].calls == 2
      && profile.bindings[1][profile.binding_ids.at("Set") - 1].calls == 1
    );
    check(profile.bindings[1][profile.binding_ids.at("test") - 1].calls == 1 && profile.nesting.empty());
    check((profile.native_hits != 0) == (test_files::native_jit && mode != Jit::off));
    profile.report();
  }
}

void first_turn() {
  using Frame = FlatTask<Value, int>;
  FramePool<Frame> arena;
  TaskQueue<Frame> queue;
  auto*            main = arena.acquire();
  queue.insert(0, main);
  auto const reserved = queue.capacity();
  auto const pages    = arena.pages();
  auto*      child    = arena.acquire();
  queue.insert(1, child);
  auto* address = child->variables.at;
  queue.erase(1);
  arena.recycle(child);
  for (unsigned i = 0; i < 4096; ++i) {
    auto* task = arena.acquire();
    task->variables.push_back(Value(static_cast<double>(i)));
    queue.insert(1, task);
    check(queue[0] == main && queue[1] == child && queue.size() == 2);
    check(task->variables.at == address);
    queue.erase(1);
    arena.recycle(task);
  }
  check(pages == 1 && arena.pages() == pages && queue.capacity() == reserved);
}

void pages() {
  TaskQueue<unsigned>        queue;
  std::vector<unsigned*>     ordered;
  std::array<unsigned, 1024> tasks{};
  for (unsigned i = 0; i < tasks.size(); ++i) {
    unsigned pos = (i * i + 13) % (i + 1);
    queue.insert(pos, &tasks[i]);
    ordered.insert(ordered.begin() + static_cast<std::ptrdiff_t>(pos), &tasks[i]);
    for (unsigned j = 0; j <= i; ++j) check(queue[j] == ordered[j]);
  }
  while (!ordered.empty()) {
    auto pos = ordered.size() / 3;
    queue.erase(pos);
    ordered.erase(ordered.begin() + static_cast<std::ptrdiff_t>(pos));
    check(queue.size() == ordered.size());
    for (unsigned j = 0; j < ordered.size(); ++j) check(queue[j] == ordered[j]);
  }
  using Frame = FlatTask<Value, int>;
  FramePool<Frame>          pool;
  FramePool<Frame>::Retired retired;
  auto*                     root = pool.acquire();
  root->variables.push_back(Value(42.));
  for (unsigned i = 0; i < 1024; ++i) {
    auto* child   = pool.acquire();
    child->parent = root;
    for (unsigned n = 0; n < 24; ++n) child->stack.push_back(Value(true));
    check(child->parent->variables[0].real() == 42.);
  }
  std::vector<Frame*> burst;
  for (unsigned cycle = 0; cycle < 2; ++cycle) {
    auto before = pool.pages();
    for (unsigned i = 0; i < 4096; ++i) {
      auto* f = pool.acquire();
      check(f->variables.length == 0 && f->stack.length == 0);
      for (unsigned n = 0; n < 32; ++n) f->variables.push_back(Value(static_cast<double>(n)));
      burst.push_back(f);
    }
    if (cycle) check(pool.pages() == before);
    for (auto* f: burst) pool.recycle(f);
    burst.clear();
  }
  pool.recycle(root);
  auto* next = pool.acquire();
  check(next == root && next->variables.length == 0);
  pool.retire(retired);
  check(retired.drain_one() && retired.drain_one());
  while (retired.drain_one()) {}
  check(!retired.drain_one());
}

void native_locals() {
  // A false local must be published, while trailing untouched slots stay invisible.
  std::array     cells{Value(1.), Value(false), Value{}};
  Batch          batch{.locals = cells.data(), .local_count = 1, .results = {}};
  SiteMeta const site{.locals = 3, .flow_start = 0};
  check(site.finish(batch, 1).resume == 1 && batch.local_count == 2);
  cells[2] = Value(true);
  check(site.finish(batch, 1).resume == 1 && batch.local_count == 3);
}

void cells() {
  static_assert(sizeof(Value) == 8 && sizeof(ScriptValue) == 8);
  static_assert(Value::integer_tag < Value::wide_integer_tag && Value::wide_integer_tag < Value::empty_tag);
  for (std::int64_t number: std::to_array<std::int64_t>(
         {std::numeric_limits<std::int64_t>::min(),
          -(1LL << 47) - 1,
          -(1LL << 47),
          -1,
          0,
          (1LL << 47) - 1,
          1LL << 47,
          (1LL << 60) + 3,
          std::numeric_limits<std::int64_t>::max()}
       )) {
    Value item{number};
    bool  boxed = number < -(1LL << 47) || number >= (1LL << 47);
    check(item.kind() == Kind::integer && item.integer() == number && item.is_heap() == boxed);
    check(!item.is_real() && !item.is_array() && item.size() == 0 && item.descriptor() == nullptr);
    auto copy = item;
    item.clear();
    auto restored = Value::from_raw(copy.into_raw());
    check(restored.integer() == number && copy.kind() == Kind::empty);
    auto list = Value::sequence(nullptr);
    list.append(nullptr, restored);
    list.publish();
    auto alias = list;
    list.replace(0, Value{std::int64_t{12}});
    check(alias.at(0).integer() == number && list.at(0).integer() == 12);
    check(alias.element_kind() == Kind::integer);
    check(Value(std::bit_cast<double>(boxed ? Value::wide_integer_tag : Value::integer_tag)).is_real());
  }
  static_assert(Value::empty_tag < Value::boolean_tag);
  static_assert(Value::boolean_tag < Value::character_tag);
  static_assert(Value::character_tag < Value::inline_array_tag);
  static_assert(Value::inline_array_tag < Value::heap_array_tag);
  unsigned descriptor = 0;
  auto     empty      = Value::sequence(&descriptor);
  check(empty.is_array() && !empty.is_heap() && !empty.is_real());
  check(Value{}.into_raw() == Value::empty_tag);
  check(Value(true).into_raw() == (Value::boolean_tag | 1));
  check(Value(U'x').into_raw() == (Value::character_tag | U'x'));
  check(Value(empty).into_raw() == (Value::inline_array_tag | std::bit_cast<std::uintptr_t>(&descriptor)));
  auto alias = empty;
  alias.append(&descriptor, Value(1.));
  check(!empty.size() && empty.descriptor() == &descriptor && alias.at(0).real() == 1.);
  std::array<double, 3> data{-0., 1., 2.};
  Value                 scratch;
  auto                  escaped = scratch.pair(&descriptor, 1., 2.);
  auto                  nested  = scratch.pair(&descriptor, 3., 4.);
  check(escaped.at(0).real() == 1. && nested.at(1).real() == 4.);
  nested.replace(0, Value(6.));
  check(scratch.at(0).real() == 3. && nested.at(0).real() == 6.);
  check(scratch.pair(&descriptor, -0., 7.).at(1).real() == 7.);
  {
    auto key = Value::sequence(&descriptor);
    key.append(&descriptor, Value(U'a'));
    key.remember_name(17);
    key.replace(0, Value(U'b'));
    check(!key.name_hint() && key.points() == U"b");
    key.remember_name(18);
    key.append(&descriptor, Value(U'c'));
    check(!key.name_hint() && key.points() == U"bc");
    key.remember_name(19);
    key.concat(key);
    check(!key.name_hint() && key.points() == U"bcbc");
  }
  auto packed = Value::numbers(&descriptor, data);
  check(packed.is_heap() && packed.is_array());
  auto promoted = Value::numbers(&descriptor, std::array{1., 2., 3., 4., 5.});
  check(promoted.size() == 5 && promoted.at(0).real() == 1. && promoted.at(4).real() == 5.);
  auto promoted_copy = promoted;
  promoted_copy.replace(2, Value(9.));
  check(promoted.at(2).real() == 3. && promoted_copy.at(2).real() == 9.);
  check(packed.writable() && !packed.published());
  std::array<double, 4> small_data{1., 2., 3., 4.};
  for (std::size_t size = 0; size <= 4; ++size) {
    auto small = Value::numbers(&descriptor, std::span(small_data).first(size));
    check(small.size() == size);
    auto grown = small;
    grown.append(&descriptor, Value(5.));
    check(grown.size() == size + 1 && grown.at(size).real() == 5. && small.size() == size);
    small.concat(small);
    check(small.size() == size * 2);
    for (std::size_t i = 0; i < size; ++i) check(small.at(i + size).real() == small_data[i]);
    for (std::size_t i = 0; i < size; ++i) check(small.at(i).real() == small_data[i]);
  }
  {
    auto local = packed;
    check(!packed.writable() && !local.published());
    local.replace(1, Value(9.));
    check(local.writable() && packed.writable() && packed.at(1).real() == 1.);
    auto tree = Value::sequence(&descriptor);
    tree.append(&descriptor, local);
    tree.publish();
    check(tree.published() && local.published() && !tree.writable() && !local.writable());
    auto copy = [tree] {
      for (unsigned i = 0; i < 2000; ++i) {
        auto take = tree.at(0);
        check(take.published() && take.at(1).real() == 9.);
        take.replace(1, Value(static_cast<double>(i)));
        check(take.writable() && !take.published() && take.at(1).real() == static_cast<double>(i));
      }
    };
    std::jthread consumer(copy);
    copy();
    check(local.at(1).real() == 9.);
  }
  check(packed.size() == 3 && std::signbit(packed.at(0).real()));
  auto v = Value::sequence(nullptr);
  check(v.element_kind() == Kind::empty);
  v.append(nullptr, Value(-0.));
  v.append(nullptr, Value(2.));
  check(v.element_kind() == Kind::real && std::signbit(v.at(0).real()));
  auto copy = v;
  copy.replace(1, Value(3.));
  check(v.at(1).real() == 2. && copy.at(1).real() == 3.);
  auto s = Value::sequence(nullptr);
  s.append(nullptr, Value(U'🌟'));
  check(s.size() == 1 && s.element_kind() == Kind::character && s.at(0).scalar() == 0x1f31f);
  s.concat(s);
  check(s.size() == 2 && s.at(1).scalar() == 0x1f31f);
  s.append(nullptr, v);
  check(s.element_kind() == Kind::array && s.at(2).size() == 2);
  check(Value(true).scalar() == 1 && Value{}.kind() == Kind::empty);
  for (auto bits: {0xfffe000000000000ULL, 0xfffc000000000000ULL, 0x7ff8000000000011ULL}) {
    auto x = Value(std::bit_cast<double>(bits));
    check(x.is_real() && std::isnan(x.real()));
  }
}

void utf8_values() {
  unsigned          descriptor{};
  std::string const sample = "ASCII 中文 日本語 😀";
  auto              value  = Value::string_utf8(&descriptor, sample);
  check(value.utf8() == sample && value.points() == U"ASCII 中文 日本語 😀");
  std::string buffer(256, '\0');
  std::string overflow;
  for (auto size: {256u, 257u}) {
    auto text    = std::string(size - sample.size(), 'x') + sample;
    auto encoded = Value::string_utf8(&descriptor, text);
    auto view    = encoded.utf8(buffer, overflow);
    check(view == text && (view.data() == buffer.data()) == (size == 256));
  }
  check(Value::string_utf8(&descriptor, std::string_view{"a\0b", 3}).utf8() == std::string("a\0b", 3));
  check(Value::string_utf8(&descriptor, "\xed\xa0\x80").points().empty());
}

auto cache_cleanup_history() -> void {
  auto const root{
    fs::current_path() / std::format("cache-history-{}", chrono::steady_clock::now().time_since_epoch().count())
  };
  check(fs::create_directory(root));
  auto const other{root / "other"};
  check(fs::create_directory(other));
  Cache const first{.directory = root.wstring(), .key = 11};
  Cache const second{.directory = root.wstring(), .key = 12};
  Cache const separate{.directory = other.wstring(), .key = 12};
  auto const  file{root / "11.sse2"};
  auto const  nested{other / "11.sse2"};
  first.write_native(false, std::array{std::byte{1}});
  auto           stale{test_files::read(file)};
  // Keep the cache signature and replace the version word with an unsupported revision.
  constexpr auto word{sizeof(std::uint64_t)};
  check(stale.size() >= 2 * word);
  ranges::fill(std::span{stale}.subspan(word, word), '\0');
  test_files::write(file, stale);
  test_files::write(nested, stale);
  check(first.read_native(false).empty() && !fs::exists(file));
  test_files::write(file, stale);
  check(second.forecast().empty() && fs::exists(file));
  check(fs::exists(nested) && separate.forecast().empty() && !fs::exists(nested));
  check(fs::remove(file) && fs::remove(other) && fs::remove(root));
}

void analysis() {
  using enum Op;
  Program p;
  p.blocks = {
    {.length = 3,    .kind = Routine::loop, .name = "loop"},
    { .begin = 3, .kind = Routine::builtin,  .name = "add"}
  };
  p.blocks[1].arguments = 2;
  p.literals            = {
    {Kind::real, 1., {}},
    {Kind::real, 2., {}}
  };
  p.code = {
    {.command = pc_push_value},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_call_and_push_result, .operand = 1, .arg = 2}
  };
  check(analyze(p).has_value() && p.folded == 1 && p.invariants == 1 && p.literals.back().number == 3.);
  check(p.inferred == 3 && !p.blocks[0].effect);
  auto      path = fs::current_path() / "script-test-cache";
  Cache     cache{path.wstring(), 42};
  Expansion source{
    {{L"nested.dnh", 2, 3, 4}},
    {'a', 0, 'b', 0},
    19
  };
  cache.write(source);
  Expansion saved;
  check(cache.read(saved) && saved.digest == 19 && saved.source == source.source && saved.inputs.size() == 1);
  check(saved.inputs.front().line == 2 && saved.inputs.front().path == L"nested.dnh");
  auto expansion = path / "42.src";
  fs::resize_file(expansion, 2);
  check(!cache.read(saved));
  fs::remove(expansion);
  cache.write(p);
  Program out;
  check(
    cache.read(out)
    && out.code.size() == 1
    && out.code.front().command == pc_push_value
    && out.literals.back().number == 3.
  );
  check(!Cache{path.wstring(), 43}.read(out));
  auto          file = path / "42.ir";
  std::uint64_t revision{};
  check(test_files::read_at(file, sizeof revision, std::as_writable_bytes(std::span{&revision, 1})) && revision == 25);
  fs::resize_file(file, 7);
  check(!cache.read(out));
  cache.write(p);
  check(cache.read(out));
  auto corrupted = test_files::read(file);
  check(!corrupted.empty());
  corrupted.back() ^= 1;
  test_files::write(file, corrupted);
  check(!cache.read(out));
  fs::remove(file);
  fs::remove(path);
  Program counted;
  counted.blocks = {
    {.length = 9, .name = "counted"},
    {.begin = 9, .arguments = 2, .kind = Routine::builtin, .name = "multiply"}
  };
  counted.literals = {
    {Kind::real, 4., {}},
    {Kind::real, 8., {}}
  };
  counted.code = {
    {.command = pc_push_value},
    {.command = pc_assign},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_loop_count},
    {.command = pc_push_variable},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_call_and_push_result, .operand = 1, .arg = 2},
    {.command = pc_pop},
    {.command = pc_loop_back, .operand = 3}
  };
  check(analyze(counted).has_value() && counted.invariants == 1 && counted.literals.back().number == 32.);
  check(counted.code.back().operand == 3 && counted.code[3].operand == counted.code.size());
  for (auto barrier: {pc_call, pc_yield}) {
    Program suspended;
    suspended.blocks = {
      {.length = 6, .kind = Routine::task, .name = "reader"},
      {.begin = 6, .kind = Routine::binding, .name = "callback"},
      {.begin = 6, .arguments = 2, .kind = Routine::builtin, .name = "add"}
    };
    suspended.literals = {
      {Kind::real, 1., {}}
    };
    suspended.code = {
      {.command = pc_push_value},
      {.command = pc_assign},
      {.command = barrier, .operand = 1},
      {.command = pc_push_variable},
      {.command = pc_push_value},
      {.command = pc_call_and_push_result, .operand = 2, .arg = 2}
    };
    auto captured = suspended;
    check(analyze(suspended).has_value() && suspended.code.back().numeric);
    captured.blocks.push_back({.begin = 6, .length = 1, .level = 1, .kind = Routine::task, .name = "writer"});
    captured.code.push_back({.command = pc_assign});
    check(analyze(captured).has_value() && !captured.code[5].numeric);
  }
  Program graph;
  graph.blocks = {
    {.length = 1, .name = "outer"},
    {.begin = 1, .length = 2, .level = 1, .kind = Routine::task, .name = "inner"}
  };
  graph.code = {
    {.command = pc_call, .operand = 1},
    {.command = pc_yield},
    {.command = pc_assign}
  };
  Program leaves;
  leaves.blocks = {
    {.length = 1, .kind = Routine::task, .name = "parent"},
    { .begin = 1, .kind = Routine::task,  .name = "child"}
  };
  leaves.code = {
    {.command = pc_call, .operand = 1}
  };
  check(
    analyze(leaves).has_value()
    && !leaves.blocks[0].escapes
    && leaves.blocks[0].synchronous()
    && leaves.blocks[1].synchronous()
  );
  leaves.blocks[1].kind = Routine::binding;
  check(analyze(leaves).has_value() && !leaves.blocks[0].synchronous());
  check(analyze(graph).has_value() && graph.blocks[0].escapes && !graph.blocks[0].may_yield && graph.blocks[0].effect);
  check(graph.blocks[1].may_yield);
  Program spawn;
  spawn.blocks = {
    {.length = 2, .kind = Routine::task, .name = "parent"},
    {.begin = 2, .length = 1, .kind = Routine::task, .name = "child"},
    {.begin = 3, .kind = Routine::binding, .leaf = true, .name = "read"}
  };
  spawn.code = {
    {.command = pc_call, .operand = 2},
    {.command = pc_call, .operand = 1},
    {.command = pc_yield}
  };
  check(
    analyze(spawn).has_value()
    && spawn.blocks[0].escapes
    && spawn.blocks[0].synchronous()
    && !spawn.blocks[1].synchronous()
  );
  check(!spawn.blocks[0].effects.suspends && spawn.blocks[1].effects.suspends);
  constexpr auto unknown = api_effects("ObjMove_GetFutureField", true, {});
  static_assert(unknown.reenters && unknown.suspends && unknown.structural);
  static_assert(Effects::decode(unknown.bits()).bits() == Effects::unknown().bits());
  auto indirect           = spawn;
  indirect.blocks[1].kind = Routine::sub;
  check(analyze(indirect).has_value() && indirect.blocks[0].may_yield);
  spawn.blocks[1].length = 2;
  spawn.blocks[2].begin  = 4;
  spawn.blocks.push_back({.begin = 4, .kind = Routine::binding, .name = "notify"});
  spawn.code.push_back({.command = pc_call, .operand = 3});
  check(analyze(spawn).has_value() && spawn.blocks[0].may_reenter && !spawn.blocks[0].synchronous());
  static_assert(api_effects("NotifyEventAll", true, {}).reenters);
  static_assert(api_effects("Obj_Delete", true, {}).barrier());
  static_assert(api_effects("GetScore", true, {}).reads == Domain::state);
  static_assert(api_effects("ObjRender_GetBlendType", true, {}).reads == Domain::blend);
  static_assert(!api_effects("Obj_GetValueD", true, {}).observable());
  static_assert(api_effects("ObjPrim_SetVertexCount", true, {}).allocates);
  static_assert(!api_effects("ObjPrim_SetVertexPosition", true, {}).barrier());
  static_assert(api_effects("ObjMove_GetX", true, {}).reads == Domain::motion);
  static_assert(api_effects("ObjPrim_SetTexture", true, {}).writes == Domain::texture);
  static_assert(!api_effects("sin", true, NumericBinding::sin).observable());
  Program events;
  events.blocks = {
    {.length = 1, .kind = Routine::task, .name = "caller"},
    {.begin = 1, .length = 1, .kind = Routine::sub, .name = "nested"},
    {.begin = 2, .length = 1, .kind = Routine::task, .name = "worker"},
    {.begin   = 3,
     .kind    = Routine::binding,
     .leaf    = true,
     .name    = "NotifyEvent",
     .effects = api_effects("NotifyEvent", true, {})}
  };
  events.code = {
    {.command = pc_call, .operand = 1},
    {.command = pc_call, .operand = 2},
    {.command = pc_call, .operand = 3}
  };
  check(analyze(events).has_value());
  for (auto const& region: events.blocks)
    check(region.effects.barrier() && region.may_reenter && !region.synchronous());
  graph.code[0].arg = 1;
  check(!analyze(graph));
  graph.code[0] = {.command = pc_case_next};
  check(!analyze(graph));
}

void flow_graphs() {
  using enum Op;
  Program branches;
  branches.literals = {
    {   Kind::real, -0., {}},
    {Kind::boolean,  1., {}},
    {   Kind::real,  0., {}}
  };
  branches.blocks = {
    {.length = 10, .name = "join"}
  };
  branches.code = {
    {.command = pc_case_begin},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_case_if_not},
    {.command = pc_push_value},
    {.command = pc_assign},
    {.command = pc_case_next},
    {.command = pc_push_value, .operand = 2},
    {.command = pc_assign},
    {.command = pc_case_end},
    {.command = pc_push_variable}
  };
  auto conflict            = branches;
  conflict.code[6].operand = 1;
  check(analyze(branches, true).has_value() && branches.code.back().inferred == Kind::real);
  check(
    branches.literals.size() == 3
    && std::signbit(branches.literals[1].number)
    && !std::signbit(branches.literals[2].number)
  );
  check(analyze(conflict, true).has_value() && conflict.code.back().inferred == Kind::empty);
  Program loop;
  loop.blocks = {
    {.length = 10, .name = "main"},
    {.begin = 10, .length = 5, .level = 1, .arguments = 1, .kind = Routine::loop, .name = "body"},
    {.begin = 15, .arguments = 2, .kind = Routine::builtin, .name = "compare"}
  };
  loop.literals = {
    {Kind::real, 5., {}},
    {Kind::real, 0., {}}
  };
  loop.code = {
    {.command = pc_push_value},
    {.command = pc_assign},
    {.command = pc_push_value},
    {.command = pc_push_value, .operand = 1},
    {.command = pc_dup2},
    {.command = pc_call_and_push_result, .operand = 2, .arg = 2},
    {.command = pc_loop_ascent},
    {.command = pc_dup},
    {.command = pc_call, .operand = 1, .arg = 1},
    {.command = pc_loop_back, .operand = 4},
    {.command = pc_assign, .operand = 1},
    {.command = pc_push_variable, .operand = 1},
    {.command = pc_pop},
    {.command = pc_push_variable},
    {.command = pc_pop}
  };
  check(analyze(loop, true).has_value());
  check(loop.code[11].inferred == Kind::real && loop.code[13].inferred == Kind::real);
}

void global_constants() {
  using enum Op;
  auto                         dir = fs::current_path() / "script_global_test";
  Cache                        cache{dir.wstring(), 91};
  fixture::script_type_manager types;
  std::string const            source = R"(
    let ev_a = 1000 + 1;
    let ev_b = ev_a + 1;
    let changed = 10;
    let conditional;
    if (true) { conditional = 11; }
    @Event {
      let x = 1002;
      let result = 0;
      alternative(x)
        case(ev_a) { result = 1; }
        case(ev_b) { result = 2; }
        case(1003) { result = 3; }
        case(1004) { result = 4; }
      changed = changed + 1;
      assert(result == 2 && changed == conditional, "propagation");
    }
  )";
  std::vector<char>            bytes(source.begin(), source.end());
  for (bool warm: {false, true}) {
    cache.manifest = warm;
    fixture::script_engine code(&types, bytes, 0, nullptr, cache);
    check(!code.need_source && !code.get_error());
    fixture::script_machine vm(&code);
    vm.run();
    vm.notify();
    check(!vm.get_error());
  }
  Program p;
  cache.key = ::engine::script::DialectProfile{}.fingerprint(cache.key);
  check(cache.read(p) && p.switches.size() == 1);
  auto const& sw = p.switches.front();
  check(sw.dense_base == 1001 && sw.dense_count == 4);
  unsigned global_reads{};
  for (auto const& r: p.blocks) {
    for (auto const& op: std::span(p.code).subspan(r.begin, r.length)) {
      if (op.command != pc_push_variable || op.operand != 0) continue;
      check(r.level > 0 && (op.arg == 2 || op.arg == 3));
      ++global_reads;
    }
  }
  check(global_reads == 3);
  fs::remove(dir / (std::to_string(cache.key) + ".ir"));
  fs::remove(dir);
}

void portable_literals_and_switches() {
  using Form = Literal::Form;
  Program zeros;
  zeros.literals = {
    {Kind::array,  0., {}},
    { Kind::real, -0., {}},
    { Kind::real,  0., {}}
  };
  zeros.blocks = {
    {.length = 6, .name = "zeros"},
    {.begin = 6, .arguments = 2, .kind = Routine::builtin, .name = "append"}
  };
  for (unsigned id: {1u, 2u}) {
    zeros.code.push_back({.command = Op::pc_push_value});
    zeros.code.push_back({.command = Op::pc_push_value, .operand = id});
    zeros.code.push_back({.command = Op::pc_call_and_push_result, .operand = 1, .arg = 2});
  }
  check(analyze(zeros).has_value() && zeros.code.size() == 2 && zeros.folded == 2);
  check(
    zeros.literals.size() == 2
    && std::signbit(zeros.literals[0].numbers[0])
    && !std::signbit(zeros.literals[1].numbers[0])
  );

  auto                         dir = fs::current_path() / "script_ir_test";
  Cache                        cache{dir.wstring(), 21};
  fixture::script_type_manager types;
  std::string const            source = R"(
    let calls = 0;
    let dynamicHits = 0;
    function Label() { dynamicHits = dynamicHits + 1; return 9; }
    function Dense(x) {
      let y = 0;
      alternative(x)
        case(-1, 0) { y = 1; }
        case(1) { y = 2; }
        case(1, 3) { y = 3; }
        case(4) { y = 4; }
        case(Label()) { y = 5; }
        others { y = 6; }
      return y;
    }
    function Sparse(x) {
      let y = 0;
      alternative(x)
        case(0.25) { y = 1; }
        case(30) { y = 2; }
        case(5000) { y = 3; }
        case(3000000000) { y = 4; }
        others { y = 5; }
      return y;
    }
    function Wide(a,b,c,d,e,f,g,h,i,j) {
      let t = a + b + c + d + e + f + g + h + i + j;
      return t + calls;
    }
    @Event {
      let a = [1,2];
      assert(a[0] == 1, "literal changed");
      a[0] = 99;
      a = append(a, 3);
      assert(a[0] == 99 && length(a) == 3 && [1,2][1] == 2, "copy");
      assert([1,3][1] == 3 && [true,false][0] && ['a','b'][1] == 'b', "forms");
      assert(Wide(1,2,3,4,5,6,7,8,9,10) == 55 + calls, "wide");
      calls = calls + 1;
    }
    @Verify {
      assert(calls == 3, "notify");
      assert(Dense(1) == 2 && Dense(3) == 3 && Dense(-1) == 1 && Dense(4) == 4, "first match");
      assert(dynamicHits == 0, "unexpected dynamic case");
      assert(Dense(2) == 6 && Dense(2.25) == 6 && Dense(9) == 5 && dynamicHits == 3, "fallback");
      assert(Sparse(0.25) == 1 && Sparse(5000) == 3 && Sparse(3000000000) == 4, "sparse");
      assert(Sparse(0/0) == 5 && Sparse(17) == 5, "default");
    }
    @Mismatch { Dense("1"); }
  )";
  std::vector<char>            bytes(source.begin(), source.end());
  for (bool cached: {false, true}) {
    cache.manifest = cached;
    fixture::script_engine code(&types, bytes, 0, nullptr, cache);
    if (code.get_error())
      std::print(std::cerr, "{}\n", engine::text::to_utf8(code.get_error_message()).value_or("<invalid UTF-16>"));
    check(!code.need_source && !code.get_error());
    fixture::script_machine vm(&code);
    vm.run();
    for (int i = 0; i < 3; ++i) {
      vm.notify();
      check(!vm.get_error() && vm.get_thread_count() == 1);
    }
    vm.call("Verify");
    if (vm.get_error())
      std::print(std::cerr, "{}\n", engine::text::to_utf8(vm.get_error_message()).value_or("<invalid UTF-16>"));
    check(!vm.get_error());
    vm.call("Mismatch");
    check(vm.get_error() && vm.get_error_message().find(L"different types") != std::wstring::npos);
  }
  cache.key       = ::engine::script::DialectProfile{}.fingerprint(cache.key);
  auto const file = dir / (std::to_string(cache.key) + ".ir");
  {
    std::uint64_t version{};
    check(test_files::read_at(file, sizeof version, std::as_writable_bytes(std::span(&version, 1))) && version == 25);
  }
  Program p;
  check(cache.read(p));
  unsigned reals{}, booleans{}, chars{};
  for (auto const& lit: p.literals) {
    if (lit.form == Form::real_array) {
      ++reals;
      check(lit.numbers.size() == 2 && lit.numbers[0] == 1 && (lit.numbers[1] == 2 || lit.numbers[1] == 3));
    }
    booleans += lit.form == Form::bool_array;
    chars    += lit.form == Form::char_array;
  }
  check(reals == 2 && booleans == 1 && chars == 1);
  bool wide{};
  for (auto const& r: p.blocks)
    if (r.name == "Wide") wide = r.local_slots >= 12;
  check(wide && p.switches.size() == 2);
  for (unsigned i = 0; i < p.switches.size(); ++i) {
    auto const& sw = p.switches[i];
    check(p.code[sw.site_pc].command == Op::pc_dup && p.code[sw.site_pc].arg == i + 1);
    if (sw.dense_count)
      check(
        sw.dense_base == -1 && sw.dense_count == 6 && sw.arms_count == 5 && p.switch_dense[sw.dense_begin + 3] == ~0u
      );
    else check(sw.arms_count == 4 && p.switch_arms[sw.arms_begin].key == 0.25);
  }
  check(p.switch_dense.size() == 6 && p.switch_arms.size() == 9);
  auto reject = [&](auto mutate) {
    auto bad = p;
    mutate(bad);
    cache.write(bad);
    Program out;
    check(!cache.read(out));
  };
  {
    auto indexed = p;
    indexed.heads.clear();
    for (std::uint32_t pc{}; pc < indexed.code.size(); ++pc)
      if (indexed.code[pc].command == Op::pc_push_value) indexed.heads.push_back(pc);
    check(indexed.heads.size() > 1);
    ranges::reverse(indexed.heads);
    cache.write(indexed);
    Program restored;
    check(cache.read(restored) && restored.heads == indexed.heads);
  }
  reject([](Program& bad) { bad.counters = {1, 0}; });
  reject([](Program& bad) { bad.blocks.front().return_kind = static_cast<Kind>(255); });
  reject([](Program& bad) { bad.blocks.front().local_slots ^= 1; });
  reject([](Program& bad) { bad.switches.front().default_pc = ~0u; });
  reject([](Program& bad) { bad.switch_arms.front().target = ~0u; });
  reject([](Program& bad) { bad.switch_dense.front() = ~0u; });
  reject([](Program& bad) { bad.code[bad.switches.front().site_pc].arg = ~0u; });
  reject([](Program& bad) { bad.literals.front().form = static_cast<Form>(255); });
  reject([](Program& bad) {
    bad.literals.emplace_back(Kind::real, Form::scalar, 1., std::wstring{}, std::vector<double>{1.});
  });
  fs::remove(file);
  fs::remove(dir);

  fixture::script_engine invalid(&types, "let bad = [1,2][5];", 0, nullptr);
  check(!invalid.get_error());
  fixture::script_machine bad_index(&invalid);
  bad_index.run();
  check(bad_index.get_error());
  fixture::script_engine cow(
    &types,
    R"(
    let a = [1,2];
    function modify() { a[1] = 9; return 5; }
    a[0] = modify();
    if (false) { let dead = "ab"[2]; }
    assert(a == [5,9], "writable");
  )",
    0,
    nullptr
  );
  check(!cow.get_error());
  fixture::script_machine mutations(&cow);
  mutations.run();
  check(!mutations.get_error());
}

void local_frames() {
  struct Block {
    unsigned                 level{};
    std::vector<Instruction> body;
  } main, nested{3, {}}, routine{1, {}};

  using Frame = FlatTask<Value, Block>;
  FramePool<Frame> pool;
  auto*            root = pool.acquire();
  root->sub             = &main;
  auto* caller          = pool.acquire();
  caller->sub           = &nested;
  auto* frame           = pool.acquire();
  frame->sub            = &routine;
  frame->inherit(caller, 1, root);
  check(frame->parent == caller && frame->display.length == 1 && frame->owner(0) == root);
  for (unsigned i = 1; i <= 12; ++i) {
    routine.body.push_back({.command = Op::pc_assign, .operand = 1, .arg = i});
    caller->stack.push_back(Value(static_cast<double>(i)));
  }
  frame->reserve_locals(13);
  frame->take(caller->stack, 12, Op::pc_assign, true);
  check(frame->ip == 12 && frame->variables.length == 13 && frame->variables[12].real() == 12);
  check(!frame->stack.length && !caller->stack.length);
}

auto lex_blocks() -> void {
  using engine::simd::TextRun;
  engine::simd::Plan plan;
  constexpr auto     width = 32uz;  // AVX2 register bytes. Test one byte short through two full registers.
  for (auto tier: {"scalar", "sse2", "avx2"}) {
    if (!plan.select(tier)) continue;
    for (auto const kind: {TextRun::space, TextRun::identifier, TextRun::quoted, TextRun::line, TextRun::block}) {
      auto const stop = kind == TextRun::block      ? '*'
                      : kind == TextRun::quoted     ? '\\'
                      : kind == TextRun::identifier ? '-'
                                                    : '\n';
      for (auto stride: {1uz, 2uz}) {
        for (auto offset = 0uz; offset < width; offset += stride) {
          std::array<char, 2 * width> input{};
          for (auto i = 0uz; i < input.size(); i += stride) input[i] = kind == TextRun::space ? ' ' : 'a';
          input[offset]     = stop;
          auto const length = engine::simd::ascii_run(plan.level(), kind, input, stride == 2);
          if (plan.level() == engine::simd::tier::scalar) check(!length);
          else check(length == offset);
          auto const tail = engine::simd::ascii_run(plan.level(), kind, std::span{input}.first(offset), stride == 2);
          check(tail <= offset && tail % stride == 0);
        }
      }
    }
  }
}

auto parser_boundaries() -> void {
  fixture::script_type_manager         types;
  Runtime                              runtime;
  fixture::script_engine::Installation installed{runtime};
  for (auto const profile:
       {DialectProfile::ph3_woo_default(),
        DialectProfile::ph3sx_130_default(),
        DialectProfile::ph3sx_default(),
        DialectProfile::zlabel_default()}) {
    // A local routine shadows explicit calls but cannot intercept arithmetic.
    auto const             source = std::string{R"(
   function F(){
     function add(x,y){return x-y;}
     return add(8,5)+(2+3)*2;
   }
   assert(F()==13,"scope");
   assert(2^3^2==512,"power");
   assert(16/4/2==2,"left");
   assert((|-2|)==2,"absolute");
   )"};
    fixture::script_engine program{&types, source, 0, nullptr, profile};
    check(!program.get_error());
    fixture::script_machine machine{&program};
    machine.run();
    check(!machine.get_error());
    fixture::script_engine collision{&types, std::string{"function add(x,y){return x;}"}, 0, nullptr, profile};
    check(collision.error() && collision.error_message().starts_with(L"Cannot overload builtin:"));
    fixture::script_engine chain{&types, std::string{"let x=1<2<3;"}, 0, nullptr, profile};
    check(chain.error());
  }
  // Wide lookahead skips field-access dots until it enters the corresponding block.
  // A malformed outer expression wins even when another routine follows it.
  auto const             outer = IncludeExpander::normalize(std::string{"missing();\nfunction F(){return a.b;}"});
  fixture::script_engine first{&types, outer, 0, nullptr};
  check(first.error() && first.error_line() == 1 && first.error_message().starts_with(L"missing "));
  auto const             inner = IncludeExpander::normalize(std::string{"function F(){\nreturn 1. ;}"});
  fixture::script_engine second{&types, inner, 0, nullptr};
  check(
    second.error() && second.error_line() == 2 && second.error_message().starts_with(L"It's script does not allow")
  );
  // Exercise both sides of every byte boundary in a 256-bit register.
  constexpr unsigned width = 32;
  for (unsigned n = 0; n <= width + 1; ++n) {
    auto const pad = std::string(n, 'a');
    auto const source =
      std::string(n, ' ') + "/*" + pad + "*/ //" + pad + "\nlet x" + pad + "=\"" + pad + "\";\n" + "let bad=missing;";
    auto const wide = IncludeExpander::normalize(source);
    for (auto const& bytes: {std::vector<char>(source.begin(), source.end()), wide}) {
      fixture::script_engine program{&types, bytes, 0, nullptr};
      check(program.error() && program.error_line() == 3 && program.error_message().starts_with(L"missing "));
    }
  }
  auto const             typed = DialectProfile::ph3sx_default();
  fixture::script_engine operators{
    &types,
    std::string{R"(
 int a=7~/2;
 a<<=2;
 assert(a==12,"quotient");
 assert((1|2&4)==1,"bits");
 assert((1==1 ? 0==1 ? 2 : 3 : 4)==3,"conditional");
 )"},
    0,
    nullptr,
    typed
  };
  check(!operators.error());
  fixture::script_machine machine{&operators};
  machine.run();
  check(!machine.get_error());
}

void syntax() {
  fixture::script_type_manager types;
  auto                         compile = [&](std::string source) {
    return std::make_unique<fixture::script_engine>(&types, source, 0, nullptr);
  };
  {
    auto const pause = [](fixture::script_machine* vm, int count, fixture::value const* args) -> fixture::value {
      check(count == 5 && args[0].as_int() == 17 && args[4].index_as_array(0).as_int() == 29);
      if (!vm->get_resuming()) vm->stop();
      return args[4];
    };
    NativeFunction         binding{"PauseOnce", pause, 5};
    fixture::script_engine code(&types, R"(let x=PauseOnce(17,2,3,4,[29]);assert(x[0]==29,"restore");)", 1, &binding);
    check(!code.get_error());
    fixture::script_machine vm(&code);
    vm.run();
    check(vm.get_stopped());
    vm.resume();
    check(!vm.get_error() && !vm.get_stopped() && !vm.get_resuming());
  }
  auto direct = compile(
    "let trace=0; task Inner(){trace=trace*10+2;} task Outer(){trace=1;Inner();trace=trace*10+3;}"
    "@Initialize{Outer();assert(trace==123,\"nested synchronous tasks\");}"
  );
  check(!direct->get_error());
  fixture::script_machine fast(direct.get());
  fast.run();
  fast.call("Initialize");
  check(!fast.get_error() && fast.get_thread_count() == 1);
  for (unsigned n = 2; n <= 8; ++n) {
    auto list      = std::string("[1,2,3,4,5,6,7,8").substr(0, 2 * n) + "]";
    auto suspended = compile(
      "let saved=[];let ok=0;task Child(a){saved=a;a[0]=9;yield;ok=a[0]+saved[0]+length(a);}"
      "task Parent(){Child("
      + list
      + ");} @Initialize{Parent();} @MainLoop{yield;}"
        "@Check{assert(ok=="
      + std::to_string(10 + n)
      + ",\"packet escape\");}"
    );
    check(!suspended->get_error());
    fixture::script_machine task(suspended.get());
    task.run();
    task.call("Initialize");
    check(task.get_thread_count() == 2);
    task.call("MainLoop");
    task.call("Check");
    check(!task.get_error());
  }
  auto script = compile(
    "let x=0; task Step(){x=1; yield; x=2;} @Verify {assert(x==2,\"resumed\");} @Initialize { Step(); } @MainLoop "
    "{assert(x==1,\"task\");yield;}"
  );
  if (script->get_error())
    std::print(std::cerr, "{}\n", engine::text::to_utf8(script->get_error_message()).value_or("<invalid UTF-16>"));
  check(!script->get_error());
  fixture::script_machine m(script.get());
  m.run();
  m.call("Initialize");
  m.call("MainLoop");
  m.call("Verify");
  check(!m.get_error());
  auto wait = compile(
    "let x=0;let y=0;task A(){times(0){yield;} x=1;loop(2.5){yield;} x=2;}"
    "task B(){y=1;yield;yield;yield;y=2;} @Initialize{A();B();}"
    "@MainLoop{assert(x==1 && y==1,\"wait too short\");yield;}"
    "@Verify{assert(x==2 && y==2,\"wait too long\");}"
  );
  check(!wait->get_error());
  fixture::script_machine waiting(wait.get());
  waiting.run();
  waiting.call("Initialize");
  for (int i = 0; i < 3; ++i) waiting.call("MainLoop");
  waiting.call("Verify");
  check(!waiting.get_error());
  {
    auto unset = compile("function F(){let x;return x;} @Call{F();}");
    check(!unset->get_error());
    fixture::script_machine vm(unset.get());
    vm.run();
    check(!vm.get_error());
    vm.call("Call");
    check(vm.get_error() && vm.get_error_message().starts_with(L"you are using a variable that has not been set yet."));
  }
  check(compile("let y=length();")->get_error());
  check(!compile("let y=\"ab\"[2];")->get_error());
  check(compile("let y=1;let y=2;")->get_error());
  check(!compile("let x = 1; // eof")->get_error());
  check(!compile("task T(){let a=\"}\";/* { */ loop(2){ // }\n yield; }} T();")->get_error());
  check(compile("/* unterminated")->get_error());
  check(!compile("")->get_error());
  auto loops = compile(
    "let a=[0,1];let b=a;loop(4){a[0]=a[0]+2;} if(a[0]==8){a[1]=a[0]+1;} "
    "assert(a[1]==9 && b[0]==0,\"alias\");"
  );
  check(!loops->get_error());
  fixture::script_machine loop(loops.get());
  loop.run();
  check(!loop.get_error());
}

void native_bindings() {
  using namespace fixture;

  struct Client: engine::dx::DxScript {
    std::vector<std::size_t> pcs;
    std::array<void*, 3>     sites{};
    std::array<void*, 3>     fields{};
    int                      id = object_table().insert_sprite(0);
    value                    held;
    unsigned                 calls{};

    void record(script_machine& vm, unsigned i) {
      auto* site  = &vm.data_sites();
      auto* field = &vm.data_field_site();
      if (sites[i]) check(sites[i] == site && fields[i] == field);
      sites[i]  = site;
      fields[i] = field;
      pcs.push_back(vm.data_pc());
    }
  };

  auto bindings       = std::to_array<function>({
    {"SetAreaCommonData",
     [](script_machine* vm, int n, value const* a) {
 static_cast<Client*>(vm->data)->record(*vm, 0);
 auto result = Client::Func_SetAreaCommonData(vm, n, a);
 check(vm->data_field_site().slot);
 return result;
 }, 3,
     Leaf{}                                                         },
    {"GetAreaCommonData",
     [](script_machine* vm, int n, value const* a) {
 static_cast<Client*>(vm->data)->record(*vm, 1);
 auto result = Client::Func_GetAreaCommonData(vm, n, a);
 check(vm->data_field_site().slot);
 return result;
 }, 3,
     Leaf{}                                                         },
    {     "Obj_SetValue",
     [](script_machine* vm, int n, value const* a) {
 auto& client = *static_cast<Client*>(vm->data);
 client.record(*vm, 2);
 check(a[0].number() == client.id && a[1].points() == U"key" && a[2].as_boolean());
 check(n == 3);
 client.Func_Obj_SetValue(*vm, static_cast<int>(a[0].number()), a[1], a[2]);
 return value{};
 }, 3,
     Leaf{}                                                         },
    {           "Packet",
     [](script_machine* vm,   int, value const*) {
 auto& client = *static_cast<Client*>(vm->data);
 ++client.calls;
 return client.held;
 }, 0,
     Leaf{}                                                         },
    {             "Fail", [](script_machine* vm,   int, value const* a) -> value {
 check(a[0].points() == U"abc");
 vm->raise_error(L"failed binding");
 return {};
 }, 1, Leaf{}},
  });
  bindings[3].effects = {Domain::state, Domain::state};
  bindings[4].effects = {Domain::state, Domain::state};
  std::vector<std::size_t> expected;
  for (auto mode: {Jit::off, Jit::offline}) {
    script_type_manager types;
    Runtime             runtime;
    runtime.options.mode = mode;
    script_engine::Installation install(runtime);
    telemetry::Profile          profile;
    profile.detail = true;
    profile.start();
    Client client;
    client.get_common_data_manager()->create_area("area");
    auto* type   = types.get_array_type(types.get_real_type());
    client.held  = value::numbers(type, std::array{5., 6.});
    auto address = [&] {
      static_assert(sizeof(client.held) == sizeof(std::uint64_t));
      return std::vector<std::byte>{std::from_range, std::as_bytes(std::span{&client.held, 1})};
    };
    auto const  before = address();
    std::string source = "let id=" + std::to_string(client.id) + R"(;
      @Event {
        let i=1;
        SetAreaCommonData("area","key",[4,7]);
        let a=GetAreaCommonData("area","key",[]);
        Obj_SetValue(id,"key",true);
        let n=[1,2,3][i]+a[i];
        let s="abc"[i];
        let b=[true,false][i];
        let packet=Packet();
        Packet();
        if(Packet()){n=n+1;}
        assert(n==10 && s=='b' && !b && packet[0]==5,"native values");
      }
    )";
    auto        make   = [&](std::string const& text) {
      auto code = std::make_unique<script_engine>(&types, text, static_cast<int>(std::size(bindings)), bindings.data());
      if (code->get_error())
        std::print(std::cerr, "{}\n", engine::text::to_utf8(code->get_error_message()).value_or("<invalid UTF-16>"));
      check(!code->get_error());
      check(code->native_stats().compiled == static_cast<unsigned>(test_files::native_jit && mode != Jit::off));
      return code;
    };
    {
      auto           code = make(source);
      script_machine vm(code.get());
      vm.data = &client;
      vm.run();
      for (int i = 0; i < 3; ++i) vm.notify();
      if (vm.get_error())
        std::print(std::cerr, "{}\n", engine::text::to_utf8(vm.get_error_message()).value_or("<invalid UTF-16>"));
      check(!vm.get_error() && client.calls == 9 && client.pcs.size() == 9);
      check(client.sites[0] != client.sites[1] && client.sites[1] != client.sites[2]);
      check((profile.native_hits != 0) == (test_files::native_jit && mode != Jit::off));
      check(profile.bindings[1][profile.binding_ids.at("Packet") - 1].calls == 9 && profile.nesting.empty());
      if (mode == Jit::off) expected = client.pcs;
      else check(expected == client.pcs);
    }
    auto failure = [&](std::string const& text, std::wstring_view message) {
      auto           code = make("@Event {" + text + "}");
      script_machine vm(code.get());
      vm.data = &client;
      vm.run();
      vm.notify();
      if (!vm.get_error() || vm.get_error_line() != 3 || !vm.get_error_message().starts_with(message))
        std::print(
          std::cerr,
          "error line {:d} {}\n",
          vm.get_error_line(),
          engine::text::to_utf8(vm.get_error_message()).value_or("<invalid UTF-16>")
        );
      check(vm.get_error() && vm.get_error_line() == 3 && vm.get_error_message().starts_with(message));
    };
    failure("let i=4;\nlet a=[1,2];\nlet n=a[i];", L"Array index out of bounds");
    failure("let i=0;\nlet a=1;\nlet n=a[i];", L"This variables");
    failure("let i=0.5;\nlet a=[1,2];\nlet n=a[i];", L"Array index access");
    failure("let n=1;\nlet a=2;\nn=Packet();", L"A variable was changing");
    failure("let n=1;\nlet a=2;\nFail(\"abc\");", L"failed binding");
    failure(
      "let dummy = 600;\nlet graphic = 1;\nlet l_graphic = l_graphic + (graphic - 1) % 16;",
      L"you are using a variable that has not been set yet."
    );
    {
      auto code = make(
        "task dead(graphic) { let dummy = 600; let l_graphic = l_graphic + (graphic - 1) % 16; }\n"
        "@Event { let x = 1; }"
      );
      check(!code->get_error());
      script_machine vm(code.get());
      vm.data = &client;
      vm.run();
      vm.notify();
      check(!vm.get_error());
    }
    check(profile.nesting.empty());
    // pair() reuses the allocation only if every returned owner was released.
    client.held.pair(type, 7., 8.);
    check(address() == before);
    profile.report();
    if (mode == Jit::off) continue;

    // Force deferred lowering from IR without a native image. The only
    // possible region entry is a zero-argument generic call.
    auto              directory = fs::current_path() / "script_leaf_test";
    Cache             cache{directory.wstring(), 347};
    std::string const body = "@Event {Packet();Packet();}";
    std::vector<char> bytes(body.begin(), body.end());
    runtime.options.mode = Jit::sync;
    for (bool cached: {false, true}) {
      cache.manifest = cached;
      script_engine restored(&types, bytes, static_cast<int>(std::size(bindings)), bindings.data(), cache);
      check(!restored.need_source && !restored.get_error());
      if (!cached) continue;
      script_machine machine(&restored);
      machine.data = &client;
      auto count   = client.calls;
      machine.run();
      machine.notify();
      machine.notify();
      check(
        !machine.get_error()
        && client.calls == count + 4
        && restored.native_stats().compiled == static_cast<unsigned>(test_files::native_jit)
      );
    }
    for (auto const& entry: fs::directory_iterator(directory))
      if (entry.path().extension() == ".ir" || entry.path().extension() == ".sse2") fs::remove(entry);
    check(fs::remove(directory / engine::io::native_key) == test_files::native_jit);
    check(fs::remove(directory));
  }
}

void guarded_paths() {
  using namespace fixture;
  std::string_view text = R"(
        let a=[1,2];
        @Event {
            let snapshot=a;
            Commit();
            a[0]=a[0]+1;
            a[0]=a[0]+1;
            assert(a[0]==snapshot[0]+2,"CoW side exit");
            Observe(snapshot[0],a[0]);
        }
    )";
  using Log             = std::vector<std::uint64_t>;
  auto callbacks        = std::to_array<function>({
    { "Commit",
     [](script_machine* vm, int, value const*) {
 static_cast<Log*>(vm->data)->push_back(0);
 return value{};
 }, 0,
     Leaf{}                                             },
    {"Observe", [](script_machine* vm, int, value const* args) {
 auto& log = *static_cast<Log*>(vm->data);
 for (int i: {0, 1}) log.push_back(std::bit_cast<std::uint64_t>(args[i].number()));
 return value{};
 }, 2, Leaf{}}
  });
  for (auto& callback: callbacks) callback.effects = {Domain::state, Domain::state};
  auto const path =
    fs::current_path() / std::format("guard_{}", chrono::steady_clock::now().time_since_epoch().count());
  check(fs::create_directory(path));
  Log      reference;
  unsigned pass{};
  for (auto mode: {Jit::off, Jit::sync, Jit::async, Jit::sync}) {
    engine::jobs::JobSystem jobs;
    Runtime                 runtime;
    runtime.options.mode = mode;
    if (mode == Jit::async) {
      check(jobs.start().has_value());
      runtime.options.jobs = &jobs;
    }
    script_engine::Installation install(runtime);
    script_type_manager         types;
    Cache                       cache{};
    if (pass >= 2) cache = Cache{path.wstring(), 1287};
    cache.manifest = pass == 3;
    std::vector<char> source(text.begin(), text.end());
    script_engine     code(&types, source, 2, callbacks.data(), cache);
    check(!code.need_source && !code.get_error());
    Log            log;
    script_machine machine(&code);
    machine.data = &log;
    machine.run();
    for (unsigned i = 0; i < 32; ++i) {
      machine.notify();
      if (i == 7 && mode == Jit::async) jobs.stop();
    }
    check(!machine.get_error() && log.size() == 96 && log.back() == std::bit_cast<std::uint64_t>(65.));
    if (!pass) reference = log;
    else check(reference == log);
    auto const stats = code.native_stats();
    check(
      stats.compiled == static_cast<unsigned>(test_files::native_jit && (pass == 1 || pass == 2))
      && stats.loaded == static_cast<unsigned>(test_files::native_jit && pass == 3)
    );
    ++pass;
  }
  std::error_code ec;
  fs::remove_all(path, ec);
  check(!ec);
}

void scheduler() {
  fixture::script_type_manager types;
  for (auto mode: {Jit::off, Jit::sync, Jit::async}) {
    engine::script::Runtime runtime;
    runtime.options.mode = mode;
    fixture::script_engine::Installation installation(runtime);
    fixture::function state{"Record", [](fixture::script_machine* vm, int, fixture::value const* argv) {
      auto& log = *static_cast<int*>(vm->data);
      log       = 10 * log + static_cast<int>(argv[0].number());
      check(vm->get_thread_count() == static_cast<int>(argv[1].number()));
      return fixture::value{};
    }, 2, fixture::Leaf{}};
    state.effects = {Domain::state, Domain::state};
    fixture::script_engine spawned(
      &types,
      "task Parent(){let captured=[4,5];task Child(){Record(2,2);yield;Record(captured[0],2);}"
      "Record(1,1);Child();Record(3,2);} @Initialize{Parent();} @MainLoop{yield;}",
      1,
      &state
    );
    check(!spawned.get_error());
    int                     log = 0;
    fixture::script_machine child(&spawned);
    child.data = &log;
    child.run();
    child.call("Initialize");
    check(!child.get_error() && log == 123);
    child.call("MainLoop");
    check(!child.get_error() && log == 1234 && child.get_thread_count() == 1);

    fixture::script_engine updates(
      &types,
      "let x=7; task Sum(n){x+=n;} task Scale(n){x*=n;} task Drop(n){x-=n;} task Divide(n){x/=n;}"
      "@Initialize{Sum(2); Scale(3); Drop(1); Divide(4); assert(x==6.5,\"outer\");"
      "let y=11; task Inner(n){y=y-n;} Inner(3); assert(y==8,\"capture\");}",
      0,
      nullptr
    );
    check(!updates.get_error());
    fixture::script_machine calc(&updates);
    calc.run();
    calc.call("Initialize");
    check(!calc.get_error() && calc.get_thread_count() == 1);

    fixture::script_engine alias(
      &types,
      "let a=[1,2]; let b=a; @Initialize{Record(5,1);a[0]=a[0]+1;a[0]=a[0]+1;"
      "assert(b[0]==1 && a[0]==3,\"alias\");}",
      1,
      &state
    );
    check(!alias.get_error());
    log = 0;
    fixture::script_machine mutation(&alias);
    mutation.data = &log;
    mutation.run();
    mutation.call("Initialize");
    check(!mutation.get_error() && log == 5);
    fixture::script_engine code(
      &types,
      "let log=0; let seen=0; function Pause(n){loop(n){yield;}} "
      "task A(){loop(2.5){log=log+1;yield;}seen=log;} "
      "task B(){Pause(1.5);log=log*10;yield;} "
      "@Initialize{A();B();A();} @MainLoop{yield;} "
      "@First{assert(log==2,\"first\");} @Second{assert(log==4,\"second\");} "
      "@Third{assert(log==51,\"third\");} @End{assert(seen==51,\"resume\");}",
      0,
      nullptr
    );
    check(!code.get_error());
    fixture::script_machine vm(&code);
    vm.run();
    vm.call("Initialize");
    vm.call("First");
    for (auto event: {"Second", "Third", "End"}) {
      vm.call("MainLoop");
      vm.call(event);
    }
    check(!vm.get_error());

    fixture::script_engine waits(
      &types,
      "let value=0; function Pause(n){ loop(n){ yield; } } "
      "task Wait(n){Pause(n); value=value*10+n;} "
      "@Initialize{Wait(2); Wait(1); Wait(2);} @MainLoop{yield;} "
      "@One{assert(value==1, \"ready task skipped\");} "
      "@Two{assert(value==122, \"combined too many turns\");}",
      0,
      nullptr
    );
    check(!waits.get_error());
    fixture::script_machine ready(&waits);
    ready.run();
    ready.call("Initialize");
    ready.call("MainLoop");
    ready.call("One");
    ready.call("MainLoop");
    ready.call("Two");
    check(!ready.get_error());
  }
}

void failed_start() {
  fixture::script_type_manager types;
  int                          entries{};
  fixture::function            entry{"Enter", [](fixture::script_machine* vm, int, fixture::value const*) {
    ++*static_cast<int*>(vm->data);
    return fixture::value{};
  }, 0};
  fixture::script_engine       code(&types, "assert(false,\"startup failure\"); @Event {Enter();}", 1, &entry);
  check(!code.get_error());
  fixture::script_machine vm(&code);
  vm.data = &entries;
  check(!vm.get_stopped());
  vm.notify();
  check(vm.get_error() && entries == 0);
}

void nested_events() {
  namespace game = engine::stg::game;
  auto const path =
    fs::current_path() / std::format("event-{}.dnh", chrono::steady_clock::now().time_since_epoch().count());
  {
    test_files::write(path, R"dnh(
      let completed = false;
      let posted = false;
      let frames = 0;
      @Initialize { assert(typeof(GetOwnScriptID()) == 1, "integer id"); Go(); }
      task Spawn() { yield; posted = true; }
      task Go() {
        yield;
        let got = NotifyEvent(GetOwnScriptID(), 101, 1);
        assert(got == "ok", "task result");
        let data = NotifyEvent(GetOwnScriptID(), 104, 7);
        assert(data[0][0] == 9007199254740993i && data[1][0] == 7, "nested array");
        assert(NotifyEvent(GetOwnScriptID(), 107, 0) == "queued", "shifted sender");
        completed = true;
        yield;
        assert(frames > 0, "task continuation");
      }
      func<string> Nested(int n) { return NotifyEvent(GetOwnScriptID(), 102, n); }
      @Event {
        alternative (GetEventType())
        case (101) { SetScriptResult(Nested(GetEventArgument(0))); }
        case (102) { SetScriptResult("ok"); }
        case (103) { SetScriptResult(9007199254740993i); }
        case (104) {
          let outer = GetEventArgument(0);
          let inner = NotifyEvent(GetOwnScriptID(), 105, 0);
          assert(GetEventType() == 104, "event restore");
          assert(GetEventArgument(0) == outer, "restored event arguments");
          SetScriptResult([[inner],[outer]]);
        }
        case (105) { SetScriptResult(NotifyEvent(GetOwnScriptID(), 103, 0)); }
        case (106) { SetScriptResult(1.25); }
        case (107) { Spawn(); SetScriptResult("queued"); }
      }
      @MainLoop {
        frames += 1;
        assert(NotifyEvent(GetOwnScriptID(), 101, 1) == "ok", "main string");
        let data = NotifyEvent(GetOwnScriptID(), 104, frames);
        assert(data[0][0] == 9007199254740993i && data[1][0] == frames, "main nested");
        assert(NotifyEvent(GetOwnScriptID(), 106, 0) == 1.25, "real");
        yield;
        assert(completed && posted, "caller lost");
        SetScriptResult(frames);
      }
    )dnh");
  }
  for (auto mode: {Jit::off, Jit::sync, Jit::async}) {
    engine::jobs::JobSystem jobs;
    Runtime                 runtime;
    runtime.options.mode = mode;
    if (mode == Jit::async) {
      check(jobs.start().has_value());
      runtime.options.jobs = &jobs;
    }
    fixture::script_engine::Installation install(runtime);
    game::Services                       device;
    device.client.files   = &fixture::files;
    device.client.hooks   = fixture::script_hooks();
    device.client.dialect = DialectProfile::zlabel_default();
    game::SessionScope                   scope(device);
    game::ScriptManager                  manager;
    std::shared_ptr<game::ManagedScript> script = std::make_unique<game::ManagedScript>(device.client);
    script->set_script_manager(&manager);
    auto id = manager.load_script_file(path.wstring(), script);
    if (id < 0) std::println(std::cerr, "{}", engine::script::from_script_text(manager.load_error()));
    check(id >= 0);
    manager.start_loaded_script(id);
    check(!manager.is_error());
    auto const& route = script->subscribed_events();
    check(route.enabled && !route.dynamic_fallback && !route.others && route.arms.size() == 7);
    check(route.find(102) && route.find(102)->const_literal != ~0u);
    check(route.find(107) && route.find(107)->spawns_task);
    check(route.find(101) && route.find(101)->may_yield && !route.find(101)->spawns_task);
    int  built{};
    auto build_args = [&] {
      ++built;
      return std::span<ScriptValue const>{};
    };
    check(!script->request_event_lazy(999, build_args).has_data() && built == 0);
    check(script->request_event_lazy(102, build_args).as_string() == L"ok" && built == 1);
    for (int frame = 1; frame <= 32; ++frame) {
      if (frame == 8 && mode == Jit::async) jobs.stop();
      if (!script->run_script("MainLoop")) {
        std::println(std::cerr, "{}", engine::script::from_script_text(script->error_message_text()));
        check(false);
      }
      check(script->get_result_value().as_int() == frame);
    }
  }
  check(fs::remove(path));
}

auto stage_preparation(fs::path const& path) -> void {
  namespace game       = engine::stg::game;
  auto&      api       = game::context();
  auto const directory = path.parent_path() / (path.stem().string() + "-asset");
  check(fs::create_directory(directory));
  Runtime                              runtime{{}, engine::io::wide_path(directory.native())};
  fixture::script_engine::Installation install{runtime};
  auto const                           nested = directory / "nested.txt";
  auto const                           entry  = directory / "entry.txt";
  test_files::write(entry, "#include \"./nested.txt\"\n");
  for (auto const pass: {0, 1, 2}) {
    if (!pass)
      test_files::write(nested, R"(
      let base = GetCurrentScriptDirectory();
      @Initialize { let file = base ~ "atlas.png"; ObjPrim_SetTexture(0,file); SetCommonData("seen",1); }
    )");
    if (pass == 2) test_files::write(nested, R"(@Initialize {ObjSound_Load(0,"effect.wav");})");
    game::StgStageScript probe{nullptr};
    probe.set_script_engine_cache(std::make_unique<game::ScriptEngineCache>());
    check(probe.set_source_from_file(engine::io::wide_path(entry.native())) && probe.compile_source_unit());
    auto const& assets = probe.compiled_engine()->assets;
    check(assets.hit == (pass == 1));
    check(assets.paths.size() == 1 && assets.paths.front().name.ends_with(pass == 2 ? "effect.wav" : "atlas.png"));
    check(ranges::contains(assets.writes, std::string_view{"seen"}) == (pass != 2));
  }
  engine::jobs::JobSystem jobs;
  check(jobs.start({.compute_workers = 2}).has_value());
  api.jobs        = &jobs;
  api.async_stage = true;
  enum class Gate { ready, common, area, pause, terminate, close, event, broadcast, finalize };
  for (auto const gate:
       {Gate::ready,
        Gate::common,
        Gate::area,
        Gate::pause,
        Gate::terminate,
        Gate::close,
        Gate::event,
        Gate::broadcast,
        Gate::finalize}) {
    game::StgSystemController controller;
    controller.initialize_state(std::make_unique<game::StgSystemInformation>());
    engine::stg::ScriptMetadata meta{};
    meta.type = engine::stg::ScriptType::package;
    meta.path = engine::io::utf8_path(path.native());
    controller.get_system_information()->set_main_script_information(std::make_unique<game::ScriptInformation>(meta));
    game::StgPackageController package{&controller};
    game::StgPackageScript     host{&package};
    test_files::write(path, R"(
      let home=GetCurrentScriptDirectory();
      function Store(area,key,n){SetAreaCommonData(area,key,n);}
      @Initialize {SetCommonData("written",23);Store("progress",GetCommonData("k","id"),42);}
      @MainLoop {let path=home ~ "stage.png"; ObjPrim_SetTexture(0,path);}
    )");
    auto const original = api.client.stage_fence;
    api.client.stage_fence.emplace([&](
                                     engine::script::ScriptValue const*        key,
                                     engine::script::ScriptValue const*        area,
                                     engine::runtime::ScriptCommonDataManager* manager
                                   ) {
      if (key && (area || manager)) {
        auto const name = area ? engine::script::common_key(area->as_string()) : manager->get_default_area_name();
        controller.commit_stage(true, engine::script::common_key(key->as_string()), name);
      } else controller.commit_stage(true);
    });
    game::ScriptManager    manager;
    game::StgPackageScript reader{&package};
    reader.set_script_manager(&manager);
    reader.get_common_data_manager()->create_area("progress");
    check(reader.set_source(R"(
      @Read {SetScriptResult(GetCommonData("written",0));}
      @Menu {SetScriptResult(GetAreaCommonData("menu","id",7));}
      @Progress {SetScriptResult(GetAreaCommonData("progress","id",0));}
      @EventOne {NotifyEvent(1,10,0);}
      @Broadcast {NotifyEventAll(10,0);}
    )") && reader.compile_source_unit());
    std::shared_ptr<game::StgStageStartData> data  = std::make_unique<game::StgStageStartData>();
    auto                                     stage = std::make_unique<game::StgStageInformation>();
    meta.system.clear();
    meta.type = engine::stg::ScriptType::stage;
    stage->set_main_script_information(std::make_unique<game::ScriptInformation>(meta));
    meta.path.clear();
    meta.type = engine::stg::ScriptType::player;
    stage->set_player_script_information(std::make_unique<game::ScriptInformation>(meta));
    data->set_stage_information(std::move(stage));
    controller.start_stg_scene(data);
    check(controller.preparing && !controller.get_stage_controller() && host.Func_GetStageSceneState() == -1);
    check(reader.run_script("Menu") && reader.get_result_value().as_real() == 7);
    check(controller.preparing && !controller.get_stage_controller());
    switch (gate) {
    case Gate::ready    : controller.commit_stage(false); break;
    case Gate::common   : check(reader.run_script("Read")); break;
    case Gate::area     : check(reader.run_script("Progress") && reader.get_result_value().as_real() == 42); break;
    case Gate::pause    : host.Func_PauseStageScene(true); break;
    case Gate::terminate: host.Func_TerminateStageScene(); break;
    case Gate::close    : host.Func_ClosePackage(); break;
    case Gate::event    : check(reader.run_script("EventOne")); break;
    case Gate::broadcast: check(reader.run_script("Broadcast")); break;
    case Gate::finalize : host.Func_FinalizeStageScene(); break;
    }
    check(
      !controller.preparing && controller.get_stage_controller() && !controller.get_system_information()->is_error()
    );
    check(
      data->get_stage_information()->get_current_frame() == 0
      && data->get_stage_information()->is_pause() == (gate == Gate::pause)
    );
    if (gate == Gate::common) check(reader.get_result_value().as_real() == 23);
    api.client.stage_fence = original;
  }
  jobs.stop();
  api.jobs        = nullptr;
  api.async_stage = false;
  fs::remove_all(directory);
}

auto stage_extensions(fs::path const& path) -> void {
  namespace game = engine::stg::game;

  struct System: game::StgSystemController {
    auto install_stage() -> void {
      stage_controller_ = std::make_unique<game::StgStageController>(this);
      std::shared_ptr<game::StgStageInformation> info{std::make_unique<game::StgStageInformation>()};
      stage_controller_->initialize_combat(info);
    }
  };

  auto&        ports{game::context().control};
  std::int64_t clock{4294967297ll};
  ports.milliseconds.emplace([&] { return clock; });
  System system;
  system.initialize_state(std::make_unique<game::StgSystemInformation>());
  test_files::write(path, R"(
    @Initialize { SetEnableUnfocusedProcessing(true); }
    @Event {
      alternative(GetEventType())
      case(EV_APP_LOSE_FOCUS) { SetWindowTitle("lost"); }
      case(EV_APP_RESTORE_FOCUS) { SetWindowTitle("restored"); }
    }
  )");
  engine::stg::ScriptMetadata main{};
  main.type = engine::stg::ScriptType::package;
  main.path = engine::io::utf8_path(path.wstring());
  system.get_system_information()->set_main_script_information(std::make_unique<game::ScriptInformation>(main));
  system.launch_scene(nullptr, nullptr, [](auto const&) { check(false); });
  auto* package{system.get_package_controller()};
  check(package && package->get_package_information() && !system.get_system_information()->is_error());
  bool        focused{};
  std::string title;
  ports.focused.emplace([&] { return focused; });
  ports.set_title.emplace([&](auto const& text) { title = text; });
  check(system.run_frame_step() == System::FrameAction::proceed);
  check(title == "lost");
  focused = true;
  check(system.run_frame_step() == System::FrameAction::proceed);
  check(title == "restored");
  system.install_stage();
  auto* stage{system.get_stage_controller()};
  auto  info{stage->get_stage_information()};
  info->set_stage_start_time(clock + 6);
  clock += 9007199254741013ll;
  auto world{stage->get_main_object_manager()};
  world->set_max_object(64);
  world->create_player_object();
  game::StgStageScript host{stage};
  host.set_object_manager(world);
  check(host.Func_GetStageTime().as_int() == 9007199254741007ll);
  check(host.Func_GetPackageTime().as_int() == 9007199254741013ll);
  host.SetScore(9007199254740993ll);
  check(host.Func_GetScore() == 9007199254740993ll);
  host.Func_AddScore(9007199254740993ll);
  check(host.Func_GetScore() == 18014398509481986ll);
  host.Func_AddScore(-9007199254740993ll);
  host.SetGraze(123);
  host.SetPoint(456);
  check(info->get_score() == 9007199254740993ll && info->get_graze() == 123 && info->get_point() == 456);
  host.SetStgFrame(12, 24, 396, 472, 20, 80, 51);
  check(info->get_stg_frame_rect().left == 12 && info->get_camera_focus_permit_priority() == 50);
  host.SetPlayerItemScope(33.25);
  check(host.GetPlayerItemScope() == 33.25);
  std::vector<int> filters;
  ports.texture_filter.emplace([&](std::optional<game::TextureFilter> filter) {
    filters.push_back(filter ? filter->minification * 10 + filter->magnification : -1);
  });
  host.SetShotTextureFilter(2, 3);
  host.SetItemTextureFilter(-1, 1);
  stage->get_shot_manager()->render_frame(0);
  stage->get_item_manager()->render_frame(0);
  check(filters == std::vector<int>{23, -1, 1, -1});
  host.SetIntersectionVisualization(true);
  host.SetIntersectionVisualizationRenderPriority(43);
  auto* hits{stage->get_intersection_manager()};
  check(hits->visualize && hits->visualization_priority == 43);
  auto const enemy{static_cast<int>(host.Func_ObjEnemy_Create(131))};
  host.Func_ObjEnemy_SetIntersectionCircleToShot({enemy, 80, 90, 5.});
  host.Func_ObjEnemy_SetIntersectionCircleToPlayer({enemy, 72, 91, 2.});
  auto const shot_boxes{host.ObjEnemy_GetIntersectionCircleListToShot(enemy)};
  auto const player_boxes{host.ObjEnemy_GetIntersectionCircleListToPlayer(enemy)};
  check(shot_boxes.length_as_array() == 1 && shot_boxes.index_as_array(0).index_as_array(2).as_real() == 5.);
  check(player_boxes.length_as_array() == 1 && player_boxes.index_as_array(0).index_as_array(2).as_real() == 2.);
  host.SetShotDeleteEventEnable(20, false);
  check(!stage->get_shot_manager()->is_delete_event_enable(1));
  host.SetShotDeleteEventEnable(20, true);
  check(stage->get_shot_manager()->is_delete_event_enable(1));
  auto const id{host.ObjShot_Create(134, game::ShotView::OWNER_PLAYER)};
  check(id >= 0 && game::ShotView{*world, id}.get_owner_type() == game::ShotView::OWNER_PLAYER);
  host.ObjShot_SetOwnerType(id, game::ShotView::OWNER_ENEMY);
  host.Func_ObjShot_Regist(id);
  check(host.GetAllShotID(24).length_as_array() == 1 && !host.GetAllLaserID(24).length_as_array());
  host.ObjMove_AddPatternC1(id, 0, 3., 0., 90.);
  auto* mover{world->movement_at(id)};
  host.ObjMove_SetAngularAcceleration(id, 0.);
  host.ObjMove_SetAngularMaxVelocity(id, 2.);
  mover->step();
  check(host.ObjMove_GetMovementType(id) == 3 && host.ObjMove_GetMoveFrame(id) == 1);
  check(std::abs(mover->get_position_y() - 3.) < 1.e-5);
  host.ObjMove_AddPatternD1(id, 0, 0., 9., 3.);
  mover->step();
  mover->step();
  check(host.ObjMove_GetMovementType(id) == 4 && std::abs(mover->get_position_y() - 9.) < 1.e-5);
  check(host.GetShotIdInRegularPolygonA2(0, 0, 20, 4, 0., 24).length_as_array() == 1);
  check(
    host.DeleteShotInRegularPolygon(
      game::StgStageScript::TYPE_ALL, game::StgStageScript::TYPE_IMMEDIATE, 0, 0, 20, 4, 0.
    )
    == 1
  );
  auto const curve{host.ObjShot_Create(137, game::ShotView::OWNER_ENEMY)};
  host.Func_ObjLaser_SetLength({curve, 3});
  host.ObjCrLaser_AddNode(curve, 1., 2., 90., 0xff112233, 2.);
  auto const handle{host.ObjCrLaser_GetNodePointer(curve, 0)};
  check(handle > 0 && host.ObjCrLaser_GetNodeWidthScale(curve, handle) == 2.);
  host.ObjCrLaser_SetNode(curve, handle, 4., 5., 30., 0xff102030);
  check(host.ObjCrLaser_GetNodePosition(curve, handle) == std::vector<double>{4., 5.});
  check(
    host.ObjCrLaser_GetNodeColorHex(curve, handle) == 0xff102030
    && host.ObjCrLaser_GetNodeWidthScale(curve, handle) == 1.
  );
  auto const laser = host.Obj_Clone(curve);
  check(laser >= 0 && laser != curve && host.Func_ObjLaser_GetLength(laser) == 3);
  host.Func_ObjLaser_SetLength({curve, 9});
  host.ObjCrLaser_SetNode(curve, handle, 16., 18., 10., 0xff010203);
  check(host.Func_ObjLaser_GetLength(laser) == 3);
  check(host.ObjCrLaser_GetNodePosition(laser, handle) == std::vector<double>{4., 5.});

  auto const original = host.Func_ObjShot_Create(134);
  host.Func_ObjMove_SetPosition({original, 7., 12.});
  host.Func_ObjMove_AddPatternA1({original, 0, 1., 0.});
  host.Func_ObjMove_AddPatternA1({original, 1, 3., 0.});
  host.Func_ObjMove_AddPatternA1({original, 1, 4., 0.});
  host.Func_ObjMove_AddPatternA1({original, 2, 8., 0.});
  game::ShotView{*world, original}.set_damage(5.);
  host.Func_ObjShot_Regist(original);
  auto const bullet = host.Obj_Clone(original);
  check(bullet >= 0 && bullet != original && game::ShotView{*world, bullet}.get_damage() == 5.);
  check(game::ShotView{*world, bullet}.is_active());
  host.Func_ObjMove_SetX({original, 96.});
  host.delete_object(original);
  auto* copy = world->movement_at(bullet);
  check(copy && copy->get_position_x() == 7.);
  copy->step();
  copy->step();
  copy->step();
  check(copy->speed_value() == 8. && copy->get_position_x() == 20.);

  host.Func_ObjEnemy_AddIntersectionCircleA({enemy, 1, 2, 5.});
  host.Func_ObjEnemy_SetLife({enemy, 71.});
  auto const other = host.Obj_Clone(enemy);
  check(other >= 0 && other != enemy);
  auto* enemy_copy = game::as_stg<game::StgEnemyObject>(world->get_object_pointer(static_cast<unsigned>(other)));
  check(enemy_copy && enemy_copy->get_life() == 71.);
  host.delete_object(enemy);
  auto box = enemy_copy->get_intersection_relative_target(0);
  check(box && box->get_object().get() == static_cast<game::StgIntersectionObject*>(enemy_copy));

  auto const item = host.Func_ObjItem_Create(game::StgItemManager::ITEM_USER);
  host.Func_ObjMove_SetPosition({item, 42., 84.});
  auto const second = host.Obj_Clone(item);
  check(second >= 0 && second != item && host.Func_ObjMove_GetX(second) == 42.);
  auto const pattern = host.ObjPatternShot_Create();
  host.ObjPatternShot_SetDelay(pattern, 44);
  auto const duplicate = host.Obj_Clone(pattern);
  host.ObjPatternShot_SetDelay(pattern, 8);
  check(duplicate >= 0 && world->patterns.at(duplicate).pattern.delay == 44);
  auto const parent = host.ObjMoveParent_Create();
  host.ObjMoveParent_SetTransformScaleX(parent, 3.);
  host.ObjMoveParent_AddChild(parent, item);
  auto const group = host.Obj_Clone(parent);
  check(group >= 0 && host.ObjMoveParent_GetTransformScaleX(group) == 3.);
  check(world->parents.at(parent).children.size() == 1 && world->parents.at(group).children.empty());
  check(host.Obj_Clone(world->get_player_object_id()) == -1 && host.is_error());
  check(host.error_message_text().contains(L"ObjPlayer"));
  ports = {};
}

auto combat_events(fs::path const& path) -> void {
  namespace game = engine::stg::game;
  using Player   = game::StgPlayerObject;
  game::StgSystemController system;
  system.initialize_state(std::make_unique<game::StgSystemInformation>());
  engine::stg::ScriptMetadata main{};
  main.type = engine::stg::ScriptType::package;
  system.get_system_information()->set_main_script_information(std::make_unique<game::ScriptInformation>(main));
  game::StgStageController                   stage{&system};
  std::shared_ptr<game::StgStageInformation> info{std::make_unique<game::StgStageInformation>()};
  info->set_stg_frame_rect({0, 0, 384, 448});
  stage.initialize_combat(info);
  auto world{stage.get_main_object_manager()};
  world->set_max_object(32);
  world->create_player_object();
  auto player{stage.get_player_object()};
  test_files::write(path, R"(
    let sequence = 0;
    @Initialize {
      assert(OBJ_PLAYER == 128 && OBJ_SPELL_MANAGE == 129 && OBJ_SPELL == 130, "player object tags");
      assert(OBJ_ENEMY == 131 && OBJ_ENEMY_BOSS == 132 && OBJ_ENEMY_BOSS_SCENE == 133, "enemy object tags");
      assert(OBJ_SHOT == 134 && OBJ_LOOSE_LASER == 135 && OBJ_STRAIGHT_LASER == 136, "projectile object tags");
      assert(OBJ_CURVE_LASER == 137 && OBJ_SHOT_PATTERN == 138 && OBJ_ITEM == 139, "item object tags");
      SetPlayerLife(0);
      SetPlayerRebirthFrame(0);
      SetPlayerDownStateFrame(2);
      SetPlayerShootdownEventEnable(true);
      SetPlayerInvincibleGraze(true);
    }
    @Event {
      alternative(GetEventType())
      case(EV_HIT) {
        let culprit = GetEventArgument(0);
        assert(GetPlayerState() == STATE_HIT && Obj_GetType(culprit) == OBJ_SHOT, "live hit");
        ObjShot_ToItem(culprit);
        sequence = sequence * 10 + 1;
      }
      case(EV_PLAYER_SHOOTDOWN) { sequence = sequence * 10 + 2; }
      case(EV_PLAYER_REBIRTH) {
        assert(GetPlayerState() == STATE_NORMAL, "rebirth");
        SetPlayerInvincibilityFrame(3);
        sequence = sequence * 10 + 3;
      }
      case(EV_GRAZE) {
        assert(GetEventArgument(0) == 1 && length(GetEventArgument(1)) == 1, "graze");
        sequence = sequence * 10 + 4;
      }
      case(991) { SetScriptResult(sequence); }
      case(992) {
        let enemy = GetEventArgument(0);
        assert(ObjEnemy_GetInfo(enemy, INFO_DAMAGE_RATE_SHOT) == 1, "default rate");
        ObjEnemy_SetDamageRate(enemy, 1, 0.5);
        ObjEnemy_SetDamageRateByShotDataID(enemy, 73, 2);
        ObjEnemy_SetMaximumDamage(enemy, 15);
        SetScriptResult(ObjEnemy_GetInfo(enemy, INFO_MAXIMUM_DAMAGE));
      }
      case(993) { SetScriptResult(ObjEnemy_GetInfo(GetEventArgument(0), INFO_DAMAGE_PREVIOUS_FRAME)); }
    }
  )");
  auto*      scripts{stage.get_script_manager_p()};
  auto const id{scripts->load_script_file(path.wstring(), game::StgStageScript::TYPE_PLAYER)};
  if (id < 0) std::println(std::cerr, "{}", engine::text::to_utf8(scripts->load_error()).value_or("load failed"));
  check(id >= 0);
  auto script{std::static_pointer_cast<game::StgStagePlayerScript>(scripts->get_script(id))};
  scripts->set_player_script_id(id);
  player->set_script(script);
  scripts->start_loaded_script(id);
  auto sequence{[&] { return script->request_event(991).as_int(); }};
  check(!script->is_error() && player->get_rebirth_frame() == 0);
  game::StgIntersectionManager hits{640, 480};
  hits.world = world.get();
  auto contact{[&](bool graze) {
    int const      key{world->insert_shot(0, true, .5)};
    game::ShotView bullet{*world, key};
    bullet.set_owner_type(game::ShotView::OWNER_ENEMY);
    bullet.set_item_change_enable(false);
    std::shared_ptr<game::StgIntersectionTarget_Player> body{
      std::make_unique<game::StgIntersectionTarget_Player>(graze)
    };
    body->set_object(player);
    game::DxCircle circle{20., 30., 2.};
    body->set_circle(circle);
    hits.add_target(body);
    hits.add_target(engine::collision::Circle{20., 30., 1.}, bullet.register_target());
    hits.run_frame_step();
    check(world->is_shot_slot(static_cast<unsigned>(key)) == graze);
  }};
  contact(false);
  check(player->get_state() == Player::STATE_HIT && sequence() == 1);
  player->simulate();
  check(player->get_state() == Player::STATE_DOWN && player->get_life() == -1 && sequence() == 12);
  player->simulate();
  check(player->get_state() == Player::STATE_DOWN);
  player->simulate();
  check(player->get_state() == Player::STATE_NORMAL && sequence() == 123 && player->get_invincibility_frame() == 2);
  player->simulate();
  contact(false);
  contact(true);
  check(info->get_graze() == 0);
  player->send_graze_event();
  check(sequence() == 1234 && info->get_graze() == 1 && player->get_invincibility_frame() == 1);
  script->SetPlayerInvincibleGraze(false);
  contact(true);
  player->send_graze_event();
  check(sequence() == 1234 && info->get_graze() == 1);
  player->simulate();
  player->simulate();
  contact(false);
  check(sequence() == 12341 && player->get_state() == Player::STATE_HIT);

  int const enemy_id{static_cast<int>(script->Func_ObjEnemy_Create(131))};
  auto*     enemy{game::as_stg<game::StgEnemyObject>(world->get_object_pointer(static_cast<unsigned>(enemy_id)))};
  auto      args{std::array{ScriptValue::integer(enemy_id)}};
  check(enemy && script->request_event(992, args).as_real() == 15.);
  enemy->set_life(100.);
  enemy->simulate();
  game::ShotView shot{*world, world->insert_shot(0, true, .5)};
  shot.set_owner_type(game::ShotView::OWNER_PLAYER);
  shot.set_shot_data_id(73);
  shot.set_damage(10.);
  game::StgIntersectionTarget_Circle target;
  target.set_target_type(game::StgIntersectionTarget::TYPE_PLAYER_SHOT);
  target.set_object(world->hit_target(shot.object_id, true));
  enemy->handle_intersection(nullptr, &target);
  check(enemy->get_life() == 85.);
  enemy->simulate();
  check(script->request_event(993, args).as_real() == 15.);
  enemy->simulate();
  target.world      = world.get();
  target.normal     = shot.object_id;
  target.generation = world->slot_ticket(static_cast<unsigned>(shot.object_id));
  shot.set_spell_factor(true);
  enemy->handle_intersection(nullptr, &target);
  check(enemy->get_life() == 75. && script->request_event(993, args).as_real() == 0.);
  check(!script->is_error());
}

auto shot_metadata(fs::path const& path, DialectProfile profile) -> void {
  namespace game                         = engine::stg::game;
  auto&                           device = game::context();
  engine::runtime::TextureCatalog textures;
  auto                            sheet = textures.target("sheet", {32, 32}, true).entry;
  device.services.textures              = &textures;
  device.image.emplace([sheet](std::string const&, engine::dx::ImageRequest) { return sheet; });
  test_files::write(path, R"(shot_image="sheet.png"
ShotData { id=21 rect=(2,3,9,10) collision=(3,-1,2) fixed_angle=false delay_color=(4,25,81) render=ADD_RGB }
)");
  game::StgStageController stage{nullptr};
  stage.initialize_combat(std::make_unique<game::StgStageInformation>());
  auto* manager = stage.get_shot_manager();
  check(manager && manager->load_enemy_shot_data(engine::io::utf8_path(path.native())));
  game::StgStageScript api{&stage};
  auto                 world = stage.get_main_object_manager();
  world->set_max_object(16);
  api.set_object_manager(world);
  auto*                   types = api.get_default_script_type_manager();
  fixture::script_engine  code(types, "let i = 1;", 0, nullptr, profile);
  fixture::script_machine vm(&code);
  bool const              typed = profile.semantics.typed_int64;
  auto       get       = [&](int index, int selector) { return api.Func_GetShotDataInfoA1({vm, index, -1, selector}); };
  auto const rectangle = get(21, typed ? 38 : 133);
  auto const channels  = get(21, typed ? 39 : 134);
  auto const blend     = get(21, typed ? 40 : 135);
  auto*      numeric   = typed ? types->get_int_type() : types->get_real_type();
  check(rectangle.length_as_array() == 4 && rectangle.get_type()->get_element() == numeric);
  check(rectangle.index_as_array(0).as_int() == 2 && rectangle.index_as_array(3).as_int() == 10);
  check(channels.length_as_array() == 3 && channels.get_type()->get_element() == numeric);
  check(channels.index_as_array(0).as_int() == 4 && channels.index_as_array(2).as_int() == 81);
  check(blend.get_type() == numeric && blend.as_int() == 2);
  constexpr std::int64_t exact = 9'007'199'254'740'993LL;
  auto const             item  = api.Func_CreateItemA1({game::StgItemManager::ITEM_POINT, 1., 2., typed ? exact : 123});
  check(item >= 0);
  check(api.Func_Obj_GetType(item) == (typed ? 139 : 110));
  auto const enemy = api.Func_ObjEnemy_Create(typed ? 131 : 103);
  check(enemy >= 0 && api.Func_Obj_GetType(enemy) == (typed ? 131 : 103));
  check(api.Func_ObjEnemy_Create(typed ? 103 : 131) == -1);
  auto* const empty_type = typed ? types->get_array_type(nullptr) : types->get_string_type();
  for (auto const& empty:
       {api.Func_GetAllEnemyIntersectionPosition(),
        api.Func_GetEnemyIntersectionPosition({0., 0., 1}),
        api.Func_GetEnemyIntersectionPositionByIdA1(enemy),
        api.Func_GetEnemyIntersectionPositionByIdA2({enemy, 0, 0})})
    check(empty.get_type() == empty_type && empty.length_as_array() == 0);
  if (typed) {
    check(api.ObjEnemy_GetIntersectionCircleListToShot(enemy).get_type() == empty_type);
    check(api.ObjEnemy_GetIntersectionCircleListToPlayer(enemy).get_type() == empty_type);
  }
  api.Func_ObjEnemy_SetIntersectionCircleToShot({enemy, 3, 4, 2.});
  api.Func_ObjEnemy_SetIntersectionCircleToShot({enemy, 4, 3, 2.});
  stage.get_intersection_manager()->run_frame_step();
  auto const positions = api.Func_GetAllEnemyIntersectionPosition();
  check(positions.length_as_array() == 2);
  check(positions.index_as_array(0).index_as_array(0).as_real() == 3.);
  check(api.Func_GetEnemyIntersectionPosition({0., 0., 0}).get_type() == empty_type);
  for (int count: {1, 2}) {
    auto const nearest = api.Func_GetEnemyIntersectionPosition({0., 0., count});
    check(nearest.length_as_array() == static_cast<unsigned>(typed ? 1 : count));
    check(nearest.index_as_array(0).index_as_array(0).as_real() == (typed ? 4. : 3.));
  }
  stage.get_intersection_manager()->run_frame_step();
  check(api.Func_GetAllEnemyIntersectionPosition().get_type() == empty_type);
  check(api.Func_ObjShot_Create(typed ? 106 : 134) == -1);
  auto const shader_id = profile.active == Dialect::zlabel ? api.Func_ObjShader_Create() : -1;
  if (profile.active == Dialect::zlabel) {
    check(shader_id >= 0);
    world->set_object_shader(shader_id, std::make_unique<engine::dx::Shader>());
  }
  for (int form: views::iota(0, 4)) {
    int const  tag    = (typed ? 134 : 106) + form;
    auto const object = api.Func_ObjShot_Create(tag);
    check(object >= 0 && api.Func_Obj_GetType(object) == tag);
    if (shader_id >= 0) {
      check(api.Func_ObjShader_SetShaderO(object, shader_id));
      check(world->shader_slot_at(object) == world->shader_slot_at(shader_id));
      api.ObjRender_SetRenderTarget(object, "sheet");
      check(world->slot_targets.contains(object) && world->slot_targets.at(object)->data == sheet);
      api.Func_ObjShader_ResetShader(object);
      api.ObjRender_SetRenderTarget(object, "");
      check(!world->shader_slot_at(object) && !world->slot_targets.contains(object));
    }
  }
  if (typed) {
    auto const wrapped = api.Func_ObjShot_Create(390);
    check(wrapped >= 0 && api.Func_Obj_GetType(wrapped) == 134);
  }
  auto const score = api.Func_ObjItem_GetInfo({vm, item, typed ? 33 : 132});
  check(score.get_type() == numeric && score.as_int() == (typed ? exact : 123));
  auto const zero = api.Func_ObjItem_GetInfo({vm, -1, typed ? 33 : 132});
  check(zero.get_type() == numeric && zero.as_int() == 0);
  if (typed) {
    check(api.Func_ObjItem_GetInfo({vm, -1, 34}).as_int() == 0);
    check(api.Func_ObjItem_GetInfo({vm, -1, 35}).as_int() == std::numeric_limits<int>::min());
  }
  check(get(21, typed ? 41 : 136).as_real() == 3.);
  auto const circle = get(21, typed ? 42 : 137).index_as_array(0);
  check(circle.length_as_array() == 3 && circle.get_type()->get_element() == types->get_real_type());
  check(circle.index_as_array(1).as_real() == -1.);
  if (typed) {
    check(get(21, 36).as_boolean() && !get(-1, 36).as_boolean());
    check(get(21, 37).utf8() == "sheet" && get(-1, 37).utf8().empty());
    check(!get(21, 43).as_boolean() && get(-1, 43).as_boolean());
    check(get(-1, 38).index_as_array(3).as_int() == 0 && get(-1, 39).index_as_array(2).as_int() == 255);
    check(get(-1, 40).is_integer() && get(-1, 40).as_int() == 0);
    auto const missing = get(-1, 42).index_as_array(0);
    check(missing.length_as_array() == 3 && missing.get_type()->get_element() == types->get_real_type());
    check(missing.index_as_array(0).as_real() == 0. && !get(-1, 2000).has_data());
  }
  device.image.reset();
  if (profile.active == Dialect::ph3_woo) {
    auto const sprite = world->insert_sprite(0);
    check(sprite >= 0);
    auto stale = textures.reserve("transient.png").entry;
    int  attempts{};
    device.image.emplace([&](std::string const&, engine::dx::ImageRequest) { return ++attempts == 1 ? stale : sheet; });
    auto const key = ScriptValue{types->get_string_type(), std::string_view{"transient.png"}};
    api.Func_ObjPrimitive_SetTexture(sprite, key);
    check(world->sprites_.texture[world->row_index(static_cast<unsigned>(sprite))] == stale);
    textures.cancel(stale);
    api.Func_ObjPrimitive_SetTexture(sprite, key);
    api.Func_ObjPrimitive_SetTexture(sprite, key);
    check(attempts == 2 && world->sprites_.texture[world->row_index(static_cast<unsigned>(sprite))] == sheet);
    stale    = textures.reserve("async.png").entry;
    attempts = 0;
    check(api.Func_LoadTextureInLoadThread("async.png") && attempts == 1);
    textures.cancel(stale);
    check(api.Func_LoadTexture("async.png") && attempts == 2);
    check(api.Func_LoadTextureInLoadThread("async.png") && attempts == 2);
    device.image.reset();
  }
  device.services.textures = nullptr;

  using Beam = engine::world::Beam;
  auto add   = [&](double x, double y, Beam form) {
    auto const id = world->insert_shot(0, true, .5, form);
    check(id >= 0);
    game::ShotView view{*world, id};
    view.set_owner_type(game::ShotView::OWNER_ENEMY);
    view.set_x_value(x);
    view.set_y_value(y);
    if (form != Beam::normal) {
      api.Func_ObjLaser_SetLength({id, 77});
      api.Func_ObjLaser_SetItemDistance({id, 24.});
    }
    manager->add_shot(view);
    return id;
  };
  auto       gone    = [&](int id) { return game::ShotView{*world, id}.is_deleted(); };
  auto const distant = add(70000., 0., Beam::normal);
  auto const inside  = add(3., 4., Beam::normal);
  auto const edge    = add(5., 1., Beam::normal);
  auto const ray     = add(0., 3., Beam::straight);
  bool const label   = profile.active == Dialect::zlabel;
  auto const removed = api.Func_DeleteShotInCircle({4, 7, 0, 0, 5.5});
  if (label) check(removed.is_integer() && removed.as_int() == 4);
  else check(!removed.has_data());
  check(gone(inside) && gone(ray) && !gone(distant) && gone(edge) == !typed);
  auto const all = api.Func_DeleteShotAll({4, 7});
  if (label) check(all.is_integer() && all.as_int() == 2);
  else check(!all.has_data());
  check(gone(edge) && gone(distant) == typed);
  if (label) {
    auto const beam    = add(1., 1., Beam::straight);
    auto const rotated = add(9., 0., Beam::normal);
    check(api.DeleteShotInRegularPolygon(4, 7, 0, 0, 10, 4, 15.) == 4);
    check(gone(beam) && gone(rotated));
  }
}

auto shot_pixels(engine::stg::game::Services& device, engine::runtime::GraphicsHost& screen, fs::path const& path)
  -> void {
  namespace game = engine::stg::game;
  screen.width = screen.height = 32;
  screen.device                = {.width = 32, .height = 32, .prefer_warp = true, .prewarm = false};
  screen.request.name          = test_files::pixel_backend;
  screen.request.strict        = true;
  check(screen.start());
  screen.reset_state(engine::math::identity());
  screen.reset_targets();
  device.set_allow_render_target_change(true);
  engine::runtime::TextureCatalog catalog;
  engine::dx::Image               rt = std::make_unique<engine::dx::Texture>();
  rt->data                           = catalog.target("shot-target", {32, 32}, true).entry;
  engine::dx::Texture texture{};
  texture.data = catalog.reserve("shot-mask").entry;
  auto bytes   = engine::image::encode_image(
    {
      1, 1, {255, 255, 255, 255}
  },
    2
  );
  check(bytes.has_value());
  check(catalog.complete(texture.data, &screen, [&](bool) -> engine::runtime::ImageBytes {
    return *bytes;
  }).has_value());
  auto effect = [](engine::math::Vec4 color) {
#ifdef _WIN32
    auto code = engine::shader::compile(R"fx(
      float4x4 world : WORLD;
      float4x4 vp : VIEWPROJECTION;
      float4 tint : ICOLOR;
      float4 color_;
      sampler samp0_ : register(s0);
      struct Link { float4 pos : POSITION; float4 color : COLOR0; float2 uv : TEXCOORD0; };
      Link vs(float3 p:POSITION, float4 c:COLOR0, float2 uv:TEXCOORD0) {
        Link v; v.pos=mul(mul(float4(p,1),world),vp); v.color=c*tint; v.uv=uv; return v;
      }
      float4 ps(Link v) : COLOR0 { return tex2D(samp0_,v.uv)*v.color*color_; }
      technique Main { pass P { VertexShader=compile vs_3_0 vs(); PixelShader=compile ps_3_0 ps(); } }
    )fx");
#else
    // The serialized output of the same program exercises Vulkan DXBC translation.
    auto code = engine::shader::shot_program();
#endif
    check(code.has_value());
    engine::dx::Effect fx = std::make_unique<engine::dx::Shader>();
    fx->effect            = std::make_unique<engine::preload::GpuEffect>();
    fx->effect->program   = std::move(*code);
    fx->set_vector("color_", color);
    return fx;
  };
  game::OrderedSprites queue;
  constexpr auto       blend = game::DirectGraphics::MODE_BLEND_ALPHA;
  auto                 paint = [&](float x, engine::dx::Image const& target, engine::dx::Effect const& fx) {
    auto* batch = queue.select(blend, texture, target, fx);
    check(batch != nullptr);
    batch->quad(
      {0, 0, 1, 1}, engine::stg::RectF{-3, -3, 3, 3}, {1, 1}, 0x80ffffffu, engine::math::translation(x, 16, 0), true
    );
  };
  auto calls = 0;
  device.observe.emplace([&](engine::session::VertexStream) { ++calls; });
  device.with_render_target(rt, [&] { device.clear_render_target(); });
  auto red = effect({1, 0, 0, 1});
  paint(6, rt, red);
  paint(16, rt, red);
  paint(26, rt, effect({0, 1, 0, 1}));
#ifdef _WIN32
  auto pair = engine::shader::compile(R"fx(
    float4 tint : ICOLOR;
    float4 first(float2 uv:TEXCOORD0):COLOR0 {return tint*float4(1,0,0,1);}
    float4 last(float2 uv:TEXCOORD0):COLOR0 {return tint*float4(0,0,1,1);}
    technique Main {
      pass A { PixelShader=compile ps_3_0 first(); }
      pass B { PixelShader=compile ps_3_0 last(); }
    }
  )fx");
#else
  auto pair = engine::shader::pair_program();
#endif
  check(pair.has_value());
  engine::dx::Effect duo = std::make_unique<engine::dx::Shader>();
  duo->effect            = std::make_unique<engine::preload::GpuEffect>();
  duo->effect->program   = std::move(*pair);
  auto* cut              = queue.select(blend, texture, rt, duo);
  check(cut != nullptr);
  cut->quad(
    {0, 0, 1, 1}, engine::stg::RectF{-3, -3, 3, 3}, {1, 1}, 0x80ffffffu, engine::math::translation(16, 6, 0), true
  );
  paint(6, {}, {});
  paint(26, {}, {});
  queue.submit(false);
  device.observe.reset();
  check(calls == 6 && !device.get_render_target() && !screen.target);
  screen.flush();
  engine::image::Image pixels;
  check(screen.readback(rt->data->image->rt, pixels, {}));
  check(pixels.width == 32 && pixels.height == 32);
  auto channel = [&](unsigned x, unsigned c) { return pixels.rgba[4 * (16 * 32 + x) + c]; };
  for (auto x: {6u, 16u}) check(channel(x, 0) == 128 && !channel(x, 1));
  check(!channel(26, 0) && channel(26, 1) == 128 && !channel(11, 0));
  constexpr auto center = 4 * (6 * 32 + 16);
  check(pixels.rgba[center] == 64 && pixels.rgba[center + 1] == 0 && pixels.rgba[center + 2] == 128);

  // Exercise the actual manager, including slot lookup, owner queue,
  // shader reference, RT and readback for each script-visible form.
  device.services.textures = &catalog;
  device.image.emplace([&](std::string const& name, engine::dx::ImageRequest) {
    return name == "shot-target" ? rt->data : texture.data;
  });
  test_files::write(path, R"(shot_image="mask.png"
ShotData { id=21 rect=(0,0,1,1) fixed_angle=true render=ALPHA }
)");
  {
    game::StgStageController stage{nullptr};
    stage.initialize_combat(std::make_unique<game::StgStageInformation>());
    // Stage creation initializes focus using the full-size game field.
    // Match its camera to the offscreen target before projecting the shots.
    device.plane().sx = true;
    stage.get_stage_information()->set_stg_frame_rect({0, 0, 32, 32});
    auto* manager = stage.get_shot_manager();
    check(manager && manager->load_enemy_shot_data(engine::io::utf8_path(path.native())));
    game::StgStageScript api{&stage};
    auto                 world = stage.get_main_object_manager();
    world->set_max_object(16);
    api.set_object_manager(world);
    auto const shader_id = api.Func_ObjShader_Create();
    check(shader_id >= 0);
    using Beam = engine::world::Beam;
    std::array palette{red, effect({0, 1, 0, 1}), effect({0, 0, 1, 1}), effect({1, 1, 0, 1})};
    auto       priority = -1;
    for (int i{}; i < 4; ++i) {
      auto const id = api.Func_ObjShot_Create(134 + i);
      check(id >= 0);
      game::ShotView view{*world, id};
      view.set_shot_data_id(21);
      auto const y = 4. + 8. * i;
      view.set_x_value(i ? 8. : 12.);
      view.set_y_value(y);
      view.data.blend[view.row] = blend;
      view.data.color[view.row] = 0x80ffffffu;
      if (view.form() == Beam::normal) view.data.scale[view.row] = {6, 6, 1};
      else {
        auto&      lasers = view.data.lasers;
        auto const slot   = view.slot();
        lasers.set_width(slot, 6);
        lasers.set_length(slot, 8);
        lasers.tip[slot]       = 0.;
        lasers.source[slot]    = 0;
        lasers.direction[slot] = 0.;
        lasers.growth[slot]    = 1.;
        lasers.tail_x[slot]    = 16.;
        lasers.tail_y[slot]    = y;
        if (view.form() == Beam::curve) {
          view.history().push({16., y}, 8);
          view.history().push({8., y}, 8);
        }
      }
      world->set_object_shader(shader_id, palette[static_cast<unsigned>(i)]);
      check(api.Func_ObjShader_SetShaderO(id, shader_id));
      api.ObjRender_SetRenderTarget(id, "shot-target");
      check(world->slot_targets.contains(id) && world->slot_targets.at(id)->data == rt->data);
      api.Func_ObjShot_Regist(id);
      if (!i) priority = view.get_render_priority_i();
      check(view.is_active() && view.get_render_priority_i() == priority);
      check(view.data.flags[view.row].visible && !view.is_deleted());
      check(view.data.shader[view.row] == palette[static_cast<unsigned>(i)]);
      check(view.stage_get_shot_data() && view.stage_get_shot_data()->get_texture()->data == texture.data);
      check(view.get_position_x() == (i ? 8. : 12.) && view.get_position_y() == y);
      check(view.data.delay[view.row] == 0 && view.data.fade[view.row] < 0);
      check(texture.get_width() == 1 && texture.get_height() == 1);
    }
    device.with_render_target(rt, [&] { device.clear_render_target(); });
    check(device.is_allow_render_target_change());
    auto const transform = device.plane().matrix();
    check(transform.m[3][0] == 0 && transform.m[3][1] == 0);
    calls = 0;
    device.observe.emplace([&](engine::session::VertexStream stream) {
      check(stream.count == 2 && device.get_render_target() && device.get_render_target()->data == rt->data);
      ++calls;
    });
    manager->render_frame(priority);
    device.observe.reset();
    check(calls == 4);
    check(!device.get_render_target() && !screen.target);
    screen.flush();
    check(screen.readback(rt->data->image->rt, pixels, {}));
    for (unsigned i{}; i < 4; ++i) {
      auto const pixel = 4 * ((4 + 8 * i) * 32 + 12);
      auto const r = pixels.rgba[pixel], g = pixels.rgba[pixel + 1], b = pixels.rgba[pixel + 2];
      auto const match =
        r == (i == 0 || i == 3 ? 128 : 0) && g == (i == 1 || i == 3 ? 128 : 0) && b == (i == 2 ? 128 : 0);
      if (!match) std::println(std::cerr, "form={} rgb=({},{},{})", i, r, g, b);
      check(match);
    }
  }
  device.image.reset();
  device.services.textures = nullptr;
}

void routed_events() {
  namespace game = engine::stg::game;
  auto const path =
    fs::current_path() / std::format("route-{}.dnh", chrono::steady_clock::now().time_since_epoch().count());
  for (auto profile:
       {DialectProfile::ph3_woo_default(), DialectProfile::ph3sx_default(), DialectProfile::zlabel_default()}) {
    Runtime                              runtime;
    fixture::script_engine::Installation install(runtime);
    game::Services                       device;
    device.client.files   = &fixture::files;
    device.client.hooks   = fixture::script_hooks();
    device.client.dialect = profile;
    game::SessionScope scope(device);
    {
      engine::runtime::GraphicsHost screen{{}};
      screen.width             = 640;
      screen.height            = 480;
      device.services.graphics = &screen;
      shot_metadata(path, profile);
      if (profile.active == Dialect::zlabel) shot_pixels(device, screen, path);
      device.services.graphics = nullptr;
    }
    game::ScriptManager manager;
    auto                load = [&](std::string_view source) {
      test_files::write(path, source);
      std::shared_ptr<game::ManagedScript> script = std::make_unique<game::ManagedScript>(device.client);
      script->set_script_manager(&manager);
      auto id = manager.load_script_file(path.wstring(), script);
      if (id < 0) std::println(std::cerr, "{}", engine::script::from_script_text(manager.load_error()));
      check(id >= 0);
      manager.start_loaded_script(id);
      check(!manager.is_error());
      return script;
    };
    if (profile.semantics.typed_int64) {
      test_files::write(path, R"(
        let runs = 41;
        @Initialize { runs++; SetScriptResult(runs); }
        @MainLoop { runs++; SetScriptResult(runs); }
      )");
      std::shared_ptr<game::ManagedScript> script = std::make_unique<game::ManagedScript>(device.client);
      script->set_script_manager(&manager);
      auto const id = manager.load_script_file(path.wstring(), script);
      check(id >= 0 && !manager.get_script(id, false) && manager.get_script(id, true) == script);
      script->pause_script(true);
      check(script->script_status(id) == 2);
      for (int attempt{}; attempt < 2; ++attempt) {
        script->start_with_policy(id, false);
        check(!manager.is_error() && script->script_status(id) == 3);
        check(script->get_result_value().as_int() == 42);
        manager.run_frame_step(-1);
        check(script->get_result_value().as_int() == 43);
        manager.close_script(id);
        manager.run_frame_step(-1);
        check(!manager.running_script(id));
      }
      manager.unload_script(id);
    }
    if (profile.active == Dialect::ph3_woo) {
      auto road = load(R"(
        let step = 0;
        function FrameWait(n) { loop(n) { yield; } }
        task Road04() { NotifyEventAll(1000002, [1,0]); FrameWait(90); step = 1; }
        @Event { alternative(GetEventType()) case(1000002) { step = 2; } }
        @Initialize { Road04(); let after = step; }
        @MainLoop { yield; SetScriptResult(step); }
      )");
      for (auto tick{1}; tick <= 90; ++tick) {
        check(road->run_script("MainLoop"));
        check(road->get_result_value().as_int() == (tick == 90 ? 1 : 2));
      }
      auto child = load(R"(
        let seq = 0;
        function Child() { yield; seq = seq * 10 + 3; }
        task Sender() { NotifyEventAll(711, [1,0]); Child(); }
        task End() { NotifyEventAll(712, [1,0]); }
        @Event { alternative(GetEventType()) case(711) { seq = 1; } case(712) { seq = seq*10+2; } }
        @Initialize { Sender(); End(); }
        @MainLoop { yield; SetScriptResult(seq); }
      )");
      check(child->run_script("MainLoop"));
      check(child->get_result_value().as_int() == 123);
      // Start on thread 0. The inserted sender enters a child during its
      // callback. The second sender exits before its callback returns.
      auto nested = load(R"(
        let order = 0;
        function Finish() { yield; order = order * 10 + 4; }
        task Post() { NotifyEventAll(802, [1,0]); Finish(); }
        @Event { alternative(GetEventType())
          case(801) { order = 1; Post(); }
          case(802) { order = order*10+2; yield; order = order*10+3; }
        }
        @Initialize { NotifyEventAll(801,[0]); }
        @MainLoop { yield; SetScriptResult(order); }
      )");
      check(nested->run_script("MainLoop"));
      check(nested->get_result_value().as_int() == 1234);
      auto ending = load(R"(
        let entered = 0;
        task End() { NotifyEventAll(803,[4,5]); }
        @Event { alternative(GetEventType()) case(803) { entered++; yield; } }
        @Initialize { End(); }
        @MainLoop { yield; SetScriptResult(entered); }
      )");
      check(ending->run_script("MainLoop") && ending->get_result_value().as_int() == 1);
      auto sender = load(R"(
        let seq = 0;
        let captured = -1;
        task First() { NotifyEventAll(315, [98,99]); seq = seq * 10 + 1; yield; }
        @Event { alternative(GetEventType()) case(328) { seq = 8; } }
        @Initialize { First(); captured = seq; }
        @MainLoop { SetScriptResult([captured, seq]); }
      )");
      check(sender->subscribed_events().enabled && !sender->subscribed_events().find(315));
      check(sender->run_script("MainLoop"));
      auto const result = sender->get_result_value();
      check(
        result.length_as_array() == 2
        && result.index_as_array(0).as_int() == 0
        && result.index_as_array(1).as_int() == 1
      );
    }
    auto yielding = load(R"(
      let answer = 0;
      task Caller() { answer = 3 + NotifyEvent(GetOwnScriptID(), 731, 9); }
      @Event { alternative(GetEventType()) case(731) { yield; SetScriptResult(39); } }
      @Initialize { Caller(); }
      @MainLoop { yield; SetScriptResult(answer); }
    )");
    check(yielding->run_script("MainLoop"));
    check(yielding->get_result_value().as_int() == 42);
    auto        target = load(R"(
      @Event {
        alternative(GetEventType())
        case(0, 2047) { SetScriptResult(true); }
        case(2048 + 9) { SetScriptResult("user"); }
        case(11) {
          let v = NotifyEvent(GetOwnScriptID(), 12, 9);
          SetScriptResult(GetEventArgument(0));
        }
        case(12) { SetScriptResult(GetEventType()); }
        others { SetScriptResult(GetEventType()+1); }
      }
    )");
    auto const& map    = target->subscribed_events();
    check(map.enabled && map.others && map.arms.size() == 5);
    check((map.system_mask.front() & 1u) && (map.system_mask.back() >> 63u));
    check(target->request_event(0).as_boolean() && target->request_event(2047).as_boolean());
    check(target->request_event(2057).as_string() == L"user" && target->request_event(-33).as_int() == -32);
    check(target->request_event(12).is_integer() == profile.semantics.typed_int64);
    auto arg = ScriptValue::integer(73);
    check(target->request_event(11, {&arg, 1}).as_int() == (profile.semantics.restore_event_args ? 73 : 9));
    auto dynamic = load(R"(
      let runs = 0;
      @Event {
        runs = runs + 1;
        alternative(GetEventType()) case(0) { SetScriptResult(0); }
        others { SetScriptResult(runs); }
      }
    )");
    check(dynamic->subscribed_events().dynamic_fallback && dynamic->accepts_wildcard_events());
    check(dynamic->request_event(44).as_int() == 1 && dynamic->request_event(44).as_int() == 2);
    if (!profile.semantics.typed_int64) {
      game::StgStageController stage{nullptr};
      auto                     info = std::make_unique<game::StgStageInformation>();
      info->set_stg_frame_rect({0, 0, 384, 448});
      stage.initialize_combat(std::move(info));
      auto world = stage.get_main_object_manager();
      world->set_max_object(16);
      world->create_player_object();
      auto                         player = stage.get_player_object();
      game::StgIntersectionManager hits{640, 480};
      hits.world = world.get();
      game::StgStageScript host{&stage};
      host.set_object_manager(world);
      auto const key = host.Func_CreateShotA1({20., 30., std::numeric_limits<double>::quiet_NaN(), 0., 1., 0.});
      check(key >= 0);
      game::ShotView bullet{*world, key};
      bullet.set_owner_type(game::ShotView::OWNER_ENEMY);
      auto const ticket  = world->slot_ticket(static_cast<unsigned>(key));
      auto const contact = [&] {
        std::shared_ptr<game::StgIntersectionTarget_Player> body{
          std::make_unique<game::StgIntersectionTarget_Player>(true)
        };
        body->set_object(player);
        game::DxCircle circle{20., 30., 2.};
        body->set_circle(circle);
        hits.add_target(body);
        hits.add_target(engine::collision::Circle{20., 30., 1.}, bullet.register_target());
        hits.run_frame_step();
        check(
          world->is_shot_slot(static_cast<unsigned>(key))
          && world->slot_ticket(static_cast<unsigned>(key)).generation == ticket.generation
        );
      };
      bullet.motion()->stage_move();
      check(std::isnan(bullet.motion()->speed_value()));
      contact();
      auto data = stage.get_stage_information();
      check(data->get_graze() == 0);
      bullet.motion()->set_speed_value(0.);
      contact();
      check(data->get_graze() == 1);
      bullet.motion()->set_speed_value(1.);
      bullet.motion()->stage_move();
      check(bullet.get_position_x() == 21.);
    }
    if (profile.semantics.typed_int64) {
      stage_preparation(path);
      stage_extensions(path);
      combat_events(path);
      auto                        peer   = load(R"(
        @Event {
          alternative(GetEventType())
          case(42) {
            PauseScript(GetEventArgument(0), true);
            prand_int(0, 0);
            SetScriptResult(8);
          }
        }
      )");
      auto                        caller = load(R"(
        let total = 0;
        @Event {
          alternative(GetEventType())
          case(40) {
            reset_count_prand();
            prand(0,1);
            let n = NotifyEvent(GetEventArgument(0), 42, GetOwnScriptID());
            total = n + count_prand();
          }
          case(41) { SetScriptResult(total); }
        }
      )");
      auto                        id     = ScriptValue::integer(peer->get_script_id());
      [[maybe_unused]] auto const event  = caller->request_event(40, {&id, 1});
      check(caller->paused() && !manager.is_error());
      caller->pause_script(false);
      check(caller->request_event(41).as_int() == 10);

      game::StgStageController stage{nullptr};
      auto                     info = std::make_unique<game::StgStageInformation>();
      info->set_stg_frame_rect({32, 16, 416, 464});
      stage.initialize_combat(std::move(info));
      auto world = stage.get_main_object_manager();
      world->set_max_object(16);
      auto* items    = stage.get_item_manager();
      items->clip    = game::StgItemManager::Clip{.left = 8., .top = 8., .right = 8., .bottom = 8.};
      auto  item     = items->spawn_item(game::StgItemManager::ITEM_POINT);
      auto* movement = world->movement_at(item);
      check(movement != nullptr);
      game::StgStageScript host{&stage};
      host.set_object_manager(world);
      host.Func_ObjMove_AddPatternA2({item, 0, -2., 90., .05, 1., 0.});
      for (int i{}; i < 70; ++i) movement->stage_move();
      check(movement->speed_value() == 1. && movement->get_direction_angle() == 90.);
      {
        auto const saved               = game::context().client.dialect;
        game::context().client.dialect = DialectProfile::ph3sx_130_default();
        auto const  falling            = items->spawn_item(game::StgItemManager::ITEM_POINT);
        auto* const body               = world->movement_at(falling);
        check(body != nullptr);
        host.Func_ObjMove_AddPatternA2({falling, 0, 0., 90., 1.5 / 80., 0., 1.5});
        for (int i{}; i < 90; ++i) body->stage_move();
        check(std::abs(body->speed_value() - 1.5) < 1e-9 && body->get_direction_angle() == 90.);
        game::ShotView aimed{*world, world->insert_shot(0, true, .5)};
        aimed.set_owner_type(game::ShotView::OWNER_ENEMY);
        aimed.set_shot_data_id(11);
        auto const target_enemy = items->spawn_item(game::StgItemManager::ITEM_POINT);
        world->movement_at(target_enemy)->set_position_x(100.);
        world->movement_at(target_enemy)->set_position_y(0.);
        aimed.motion()->set_position_x(0.);
        aimed.motion()->set_position_y(0.);
        host.Func_ObjMove_AddPatternA4({aimed.object_id, 0, 1., 0., .1, 0., 3., target_enemy, 42});
        aimed.motion()->stage_move();
        check(aimed.data.image[aimed.row] == 42 && std::abs(aimed.motion()->get_direction_angle()) < 1e-9);
        game::StgEnemyObject enemy{&stage};
        enemy.set_life(200.);
        game::ShotView player_shot{*world, world->insert_shot(0, true, .5)};
        player_shot.set_owner_type(game::ShotView::OWNER_PLAYER);
        player_shot.set_damage(10.);
        game::StgIntersectionTarget_Circle hit;
        hit.set_target_type(game::StgIntersectionTarget::TYPE_PLAYER_SHOT);
        hit.set_object(world->hit_target(player_shot.object_id, true));
        enemy.set_damage_rate({100., 100.});
        enemy.handle_intersection(nullptr, &hit);
        check(std::abs(enemy.get_life() - 190.) < 1e-9);
        enemy.set_damage_rate({12., 9.});
        enemy.handle_intersection(nullptr, &hit);
        player_shot.set_spell_factor(true);
        enemy.handle_intersection(nullptr, &hit);
        check(std::abs(enemy.get_life() - 187.9) < 1e-9);
        {
          // ph3sx v1.30: int / int truncates to integer; v1.33a+: always float.
          test_files::write(path, R"(
            @Initialize {
              let a = 3i / 4i;
              let b = 7i / 4i;
              assert(typeof(a) == VAR_INT && typeof(b) == VAR_INT, "v1.30 integer division");
              let c = (3i / 4i) * (64 / 128);
              SetScriptResult([typeof(a), a, b, c]);
            }
          )");
          std::shared_ptr<game::ManagedScript> script = std::make_unique<game::ManagedScript>(game::context().client);
          script->set_script_manager(&manager);
          auto const sid = manager.load_script_file(path.wstring(), script);
          check(sid >= 0);
          manager.start_loaded_script(sid);
          auto const s = manager.get_script(sid);
          check(s && !manager.is_error());
          auto const res = s->get_result_value();
          check(res.length_as_array() == 4);
          check(res.index_as_array(0).as_int() == 1);  // VAR_INT
          check(res.index_as_array(1).as_int() == 0);
          check(res.index_as_array(2).as_int() == 1);
          check(res.index_as_array(3).as_real() == 0.);
          manager.unload_script(sid);
        }
        game::context().client.dialect = saved;
      }
      {
        check(profile.active == Dialect::ph3sx || profile.active == Dialect::zlabel);
        check(game::context().client.dialect->fingerprint() == profile.fingerprint());
        auto const division = load(R"(
          @Initialize {
            let a = 3i / 4i;
            assert(typeof(a) == VAR_FLOAT, "modern division type");
            // The first element fixes the array type. Keep the unconverted quotient for the host.
            let ints = [typeof(a), a];
            assert(ints[0] == VAR_FLOAT && ints[1] == 0i, "integer array conversion");
            SetScriptResult(a);
          }
        )");
        auto const result   = division->get_result_value();
        check(result.numeric() && result.as_real() == 0.75);
        manager.unload_script(division->get_script_id());
      }
      movement->set_position_x(100);
      movement->set_position_y(-1000);
      items->apply_clip(item);
      check(world->is_existing_object(static_cast<unsigned>(item)));
      movement->set_position_x(393);
      items->apply_clip(item);
      check(!world->is_existing_object(static_cast<unsigned>(item)));

      test_files::write(path, R"(
        let last = 0;
        let count = 0;
        @Event {
          if (GetEventType() == 999) { SetScriptResult(last); }
          else if (GetEventType() == 998) { SetScriptResult(count); count = 0; }
          else {
            if (GetEventArgumentCount() == 4) {
              assert(GetEventArgument(3) == 73, "early sx image");
              last = GetEventArgument(2);
              return;
            }
            assert(GetEventArgumentCount() == 3 && GetEventArgument(2) == 73, "delete arguments");
            assert(length(GetEventArgument(1)) == 2, "delete coordinates");
            last = GetEventType();
            count += 1;
          }
        }
      )");
      auto* scripts     = stage.get_script_manager_p();
      auto  receiver_id = scripts->load_script_file(path.wstring(), game::StgStageScript::TYPE_ITEM);
      check(receiver_id >= 0);
      scripts->set_item_script_id(receiver_id);
      scripts->start_loaded_script(receiver_id);
      game::ShotView shot{*world, world->insert_shot(0, true, .5)};
      shot.set_owner_type(game::ShotView::OWNER_ENEMY);
      shot.set_shot_data_id(73);
      for (int bit = 1; bit <= 3; ++bit) {
        auto code = game::stage_event(17 + bit);
        stage.get_shot_manager()->set_delete_event_enable_by_type(code, true);
        shot.stage_send_delete_event(bit);
        check(scripts->get_script(receiver_id)->request_event(999).as_int() == code);
        check(scripts->get_script(receiver_id)->request_event(998).as_int() == 1);
      }
      {
        auto const to_item = game::stage_event(game::StgStageShotScript::EV_DELETE_SHOT_TO_ITEM);
        stage.get_shot_manager()->set_delete_event_enable_by_type(to_item, true);
        game::ShotView laser{*world, world->insert_shot(0, true, .5, engine::world::Beam::straight)};
        laser.set_owner_type(game::ShotView::OWNER_ENEMY);
        laser.set_shot_data_id(73);
        laser.data.lasers.length[laser.slot()]       = 72;
        laser.data.lasers.item_spacing[laser.slot()] = 24.;
        laser.set_item_change_enable(true);
        laser.convert_to_item();
        check(scripts->get_script(receiver_id)->request_event(999).as_int() == to_item);
        check(scripts->get_script(receiver_id)->request_event(998).as_int() == 3);
        stage.get_shot_manager()->set_delete_event_enable_by_type(to_item, false);
        game::ShotView muted{*world, world->insert_shot(0, true, .5, engine::world::Beam::straight)};
        muted.set_owner_type(game::ShotView::OWNER_ENEMY);
        muted.set_shot_data_id(73);
        muted.data.lasers.length[muted.slot()]       = 72;
        muted.data.lasers.item_spacing[muted.slot()] = 24.;
        muted.set_item_change_enable(true);
        muted.convert_to_item();
        check(scripts->get_script(receiver_id)->request_event(998).as_int() == 0);
        stage.get_shot_manager()->early_sx = true;
        for (bool contact: {true, false}) {
          game::ShotView bullet{*world, world->insert_shot(0, true, .5)};
          bullet.set_owner_type(game::ShotView::OWNER_ENEMY);
          bullet.set_shot_data_id(73);
          bullet.delete_immediate(contact);
          check(scripts->get_script(receiver_id)->request_event(999).as_boolean() == contact);
        }
      }
    }
  }
  check(fs::remove(path));
}

void reentrant() {
  fixture::script_type_manager types;
  fixture::function            reenter{"Reenter", [](fixture::script_machine* vm, int, fixture::value const*) {
    vm->call("Inner");
    return fixture::value{};
  }, 0};
  fixture::script_engine       code(
    &types,
    "let log=0; task First(){Reenter(); assert(log==2,\"wrong caller\"); log=log*10+1;yield;}"
    "task Second(){log=log*10+2;yield;log=log*10+3;yield;}"
    "@Inner {Second();} @Initialize {First();}"
    "@Verify {assert(log==213,\"resumed stale task\");}",
    1,
    &reenter
  );
  check(!code.get_error());
  fixture::script_machine vm(&code);
  vm.run();
  vm.call("Initialize");
  vm.call("Verify");
  check(!vm.get_error());
}

void math() {
  namespace m = engine::math;
  auto same   = [](double x, __float128 y) {
    check(std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(static_cast<double>(y)));
  };
  for (int k = 27; k <= 52; ++k) {
    auto d = std::ldexp(1., -k);
    same(dnc_round_product_sum(1. + d, 1. - d, -1.), -d * d);
    same(dnc_round_product_sum(-1. - d, 1. - d, 1.), d * d);
  }
  same(m::atan2(-0., -1.), atan2q(-0., -1.));
  same(m::asin(-0.), asinq(-0.));
  same(m::sin(-0.), sinq(-0.));
  same(m::tan(-0.), tanq(-0.));
  same(m::log(0.), logq(0.));
  same(m::pow(-2., 3.), -8.);
  check(std::isnan(m::log(-1.)) && std::isnan(m::acos(2.)));
  auto const tiny = std::numeric_limits<double>::denorm_min();
  same(dnc_round_product_sum(tiny, .5, tiny), 2 * tiny);
  same(dnc_round_product_sum(tiny, -.5, tiny), 0.);
  same(dnc_round_product_sum(-tiny, .5, -tiny), -2 * tiny);
  for (int i = -1022; i <= 1023; i += 17) {
    double const x = std::ldexp(1.125, i);
    same(m::log(x), logq(x));
    same(m::log10(x), log10q(x));
    same(m::atan(-x), atanq(-x));
    same(m::tan(x), tanq(x));
  }
  for (int i = 1; i <= 1024; ++i) {
    double const x = static_cast<double>(i) / 1024.;
    same(m::sin(x), sinq(x));
    same(m::cos(x), cosq(x));
    same(m::atan(x), atanq(x));
    same(m::tan(x), tanq(x));
    same(m::atan2(x, -.75), atan2q(x, -.75));
    same(m::asin(x), asinq(x));
    same(m::acos(x), acosq(x));
    same(m::log(x), logq(x));
    same(m::log10(x), log10q(x));
    same(m::pow(x, -.75), powq(x, -.75));
  }
}

struct HostProbe: fixture::ScriptClientBase {
  using ScriptClientBase::ScriptClientBase;

  auto registry() const { return registry_; }

  auto digest() const { return dependency_hash_; }

  auto slot(std::string_view name) const { return ranges::find(func_, name, &fixture::function::name) - func_.begin(); }
};

struct MaskProbe {
  [[= ScriptFn{.name = "Shared"}]] static int shared() { return 1; }

  [[= ScriptFn{.dialects = std::to_underlying(Dialect::overlay), .name = "Extra"}]] static int extra() { return 2; }
};

void host_profiles(fs::path const& root, fs::path const& main) {
  constexpr auto masked = collect_bindings<MaskProbe, fixture::BindingAdapter>(Dialect::core | Dialect::ph3_woo);
  static_assert(masked.size() == 1 && masked[0].name == "Shared");
  constexpr auto all         = collect_bindings<MaskProbe, fixture::BindingAdapter>();
  constexpr auto extra_index = binding_index(all, "Extra");
  static_assert(all.size() == 2 && extra_index < all.size() && matches(all[extra_index].dialects, Dialect::overlay));
  Runtime runtime;
  runtime.options.mode = Jit::off;
  auto dir             = root / "host-cache";
  runtime.directory    = dir.wstring();
  fixture::script_engine::Installation install(runtime);
  auto                                 profile = DialectProfile::ph3_woo_default();
  std::set<std::uint64_t>              fingerprints;
  std::vector<DialectProfile>          alternatives{profile};
  for (auto field:
       {&SyntaxFeatures::script_version_2,
        &SyntaxFeatures::slash_comments,
        &SyntaxFeatures::include_directive,
        &SyntaxFeatures::compound_assign,
        &SyntaxFeatures::bitwise_ops,
        &SyntaxFeatures::ternary_op,
        &SyntaxFeatures::case_fallthrough}) {
    auto copy          = profile;
    copy.syntax.*field = !(copy.syntax.*field);
    alternatives.push_back(copy);
  }
  alternatives.emplace_back().semantics.current_dir               = CurrentDirMode::root_script;
  alternatives.emplace_back().semantics.line_break                = LineBreakMode::backslash_n;
  alternatives.emplace_back().semantics.rng                       = RngMode::ph3_mt_u32;
  alternatives.emplace_back().semantics.strict_overlay_conflict   = false;
  alternatives.emplace_back().semantics.split_line_truncates_tail = false;
  alternatives.emplace_back().semantics.early_ph3sx_int_division  = true;
  alternatives.emplace_back().active                              = Dialect::overlay;
  alternatives.emplace_back().enabled                             = profile.enabled | Dialect::overlay;
  fixture::script_type_manager types;
  std::string                  code = "@Test { let x = 1; }";
  std::vector<char>            bytes(code.begin(), code.end());
  Cache                        ir{runtime.directory, 19};
  for (auto const& variant: alternatives) {
    check(fingerprints.insert(variant.fingerprint()).second);
    fixture::script_engine miss(&types, bytes, 0, nullptr, ir, variant);
    check(!miss.get_error() && !miss.need_source);
    ir.manifest = true;
    fixture::script_engine warm(&types, bytes, 0, nullptr, ir, variant);
    check(!warm.need_source && !warm.get_error());
    fixture::script_engine absent(&types, bytes, 0, nullptr, ir, DialectProfile{.enabled = 0});
    check(absent.need_source);
    ir.manifest = false;
  }
  check(ranges::count_if(fs::directory_iterator(dir), [](auto const& e) {
    return e.path().extension() == ".ir";
  }) == std::ptrdiff_t(fingerprints.size()));
  auto root_mode                                     = profile;
  root_mode.semantics.current_dir                    = CurrentDirMode::root_script;
  std::shared_ptr<fixture::ScriptEngineCache> memory = std::make_unique<fixture::ScriptEngineCache>();
  for (auto mode: {profile, root_mode}) {
    for (bool warm: {false, true}) {
      HostProbe host(mode);
      if (!warm) host.set_script_engine_cache(memory);
      check(host.set_source_from_file(main.wstring()) && host.compile_source_unit());
      check(host.compiled_engine()->manifest == warm);
      check(host.run_script("Child"));
      auto expected = mode.semantics.current_dir == CurrentDirMode::root_script ? main : root / "sub" / "child.txt";
      check(
        host.get_result_value().as_string()
        == fixture::PathProperty::get_file_directory(fixture::PathProperty::get_unique(expected.wstring()))
      );
    }
  }
  for (bool slash: {false, true}) {
    auto mode = profile;
    if (slash) mode.syntax.slash_comments = false;
    else mode.syntax.include_directive = false;
    HostProbe host(mode);
    host.set_script_engine_cache(memory);
    check(host.set_source_from_file(main.wstring()) && !host.compile_source_unit());
    auto message = slash ? L"Slash comments disabled" : L"#include disabled";
    check(host.error_message_text().contains(message));
    fixture::script_engine bad(&types, slash ? "/* test */" : "#include \"x\"", 0, nullptr, mode);
    check(bad.get_error() && bad.get_error_message().contains(message));
  }
  using Spec            = ApiOverlayEntry<fixture::function>;
  constexpr auto answer = [](fixture::script_machine*, int, fixture::value const*) -> fixture::value {
    return fixture::value(nullptr, 42.);
  };
  std::array const base{
    fixture::function{"Overload", answer, 1}
  };
  Spec overload{
    {"Overload", answer, 2}
  };
  auto slots = resolve_bindings<fixture::function>(base, {&overload, 1}, profile);
  check(slots && slots->size() == 2);
  overload.entry.arguments = 0;
  overload.entry.variadic  = true;
  check(!resolve_bindings<fixture::function>(base, {&overload, 1}, profile));
  Spec replace{
    {"GetScriptArgumentCount", answer, 0}
  };
  HostProbe host;
  auto      before = host.registry();
  auto      pos    = host.slot(replace.entry.name);
  auto      denied = host.register_overlay({&replace, 1});
  check(!denied && denied.error().contains(replace.entry.name) && host.registry() == before);
  replace.allow_override = true;
  Spec extra{
    {"Answer", answer, 0}
  };
  std::array specs{replace, extra};
  check(host.register_overlay(specs).has_value() && host.registry() != before && host.slot(replace.entry.name) == pos);
  check(
    host.set_source("@Test { SetScriptResult(GetScriptArgumentCount()+Answer()); }")
    && host.compile_source_unit()
    && host.run_script("Test")
  );
  check(host.get_result_value().as_real() == 84 && !host.register_overlay(specs));
  std::set<std::uint64_t> keys, registries;
  for (int i = 0; i < 5; ++i) {
    auto spec = extra;
    if (i == 1) spec.allow_override = true;
    if (i == 2) spec.dialects = profile.enabled;
    if (i == 3) spec.entry.name = "Other";
    if (i == 4)
      spec.entry.func = [](fixture::script_machine*, int, fixture::value const*) {
        return fixture::value(nullptr, 43.);
      };
    HostProbe test;
    check(test.register_overlay({&spec, 1}).has_value());
    check(test.set_source_from_file(main.wstring()) && test.compile_source_unit() && !test.compiled_engine()->manifest);
    check(keys.insert(test.digest()).second && registries.insert(test.registry()).second);
  }
  for (auto const& file: fs::directory_iterator(dir)) check(fs::remove(file));
  check(fs::remove(dir));
}

void host_expansion() {
  LineMap lines;
  check(lines.add(L"root", 1, 4) && lines.add(L"part", 2, 3) && lines.add(L"inner", 3, 2));
  check(lines.root_path() == L"root" && lines.path_at(4) == L"inner" && lines.lookup(5).line_start_original == 3);
  check(lines.lookup(6).line_start_original == 3 && !lines.add(L"invalid", 9, 1));
  lines.clear();
  check(lines.path_at(1).empty() && lines.root_path().empty());
  std::string                         root = "#include \"./sub/a\"\n#include \"./sub/a\"\nrest";
  std::map<std::wstring, std::string> files{
    {L"/sub/a", "// comment\n#include \"./b\""},
    {L"/sub/b",                         "body"}
  };
  unsigned reads{};
  auto read = [&](std::wstring const& path, std::optional<unsigned> size) -> std::expected<IncludeInput, ReadError> {
    auto it = files.find(path);
    if (it == files.end()) return std::unexpected(ReadError::missing);
    auto const&  data = it->second;
    IncludeInput file;
    file.size   = static_cast<unsigned>(data.size());
    file.digest = fingerprint(std::as_bytes(std::span(data)));
    if (!size) {
      ++reads;
      file.normalized = IncludeExpander::normalize(data);
    }
    return file;
  };
  auto identity = [](std::wstring path) { return path; };
  static_assert(std::is_empty_v<IncludeExpander>);
  auto first = IncludeExpander::expand({read, identity, identity, L"/"}, L"/main", root, lines, {}, {});
  check(first && reads == 2 && first->dependencies.inputs.size() == 2 && lines.path_at(2) == L"/sub/b");
  auto valid = [&] {
    return IncludeExpander::verify_expansion(
      {read, identity, identity, L"/"}, first->seed, first->dependencies, first->root_lines
    );
  };
  check(valid());
  files[L"/sub/b"] = "edit";
  check(!valid());
  auto next = IncludeExpander::expand({read, identity, identity, L"/"}, L"/main", root, lines, {}, {});
  check(next && next->dependencies.digest != first->dependencies.digest);
  files[L"/sub/b"] = "#include \"./a\"";
  check(
    IncludeExpander::expand({read, identity, identity, L"/"}, L"/main", root, lines, {}, {})->dependencies.inputs.size()
    == 2
  );
  files.erase(L"/sub/b");
  auto bad = IncludeExpander::expand({read, identity, identity, L"/"}, L"/main", root, lines, {}, {});
  check(!bad && bad.error().line == 2 && lines.path_at(2) == L"/sub/a" && bad.error().message.contains(L"/sub/b"));
}

void host_values() {
  CommonDataStore data;
  auto            area = data.get("");
  int             descriptor{};
  auto            value = Value::string(&descriptor, L"A\U0001f600");
  area->set("name", value);
  check(value.published());
  data.copy({"copy", ""});
  auto         copy = data.get("copy");
  std::jthread reader([&] {
    CommonDataStore::SharedAccessScope access(data);
    for (int i = 0; i < 1024; ++i) check(copy->get("name").points() == U"A\U0001f600");
  });
  value.replace(0, Value(U'B'));
  area->set("name", value);
  reader.join();
  check(copy->get("name").points() == U"A\U0001f600" && area->get("name").points() == U"B\U0001f600");
  auto                          bytes = encode_record(value);
  std::array<unsigned char, 26> gold{3, 0, 0, 0, 3, 0,  0,   0, 1, 0, 0, 0, 66,
                                     0, 1, 0, 0, 0, 61, 216, 1, 0, 0, 0, 0, 222};
  check(ranges::equal(bytes, std::as_bytes(std::span(gold))));
  auto        type = [&](Value const&) -> void* { return &descriptor; };
  RecordTypes types{&descriptor, type};
  check(encode_record(decode_record(bytes, types)) == bytes);
  auto flags = Value::sequence(&descriptor);
  flags.append(&descriptor, Value{true});
  check(flags.element_kind() == Kind::boolean);
  auto const                             number = Value{std::int64_t{0x0102030405060708}};
  constexpr std::array<unsigned char, 9> wire{1, 8, 7, 6, 5, 4, 3, 2, 1};
  check(ranges::equal(encode_record(number, true), std::as_bytes(std::span{wire})));
  for (auto const& item: {number, flags, value, Value::sequence(&descriptor), Value{3.5}}) {
    auto const encoded = encode_record(item, true);
    check(!encoded.empty() && encode_record(decode_record(encoded, types, true), true) == encoded);
  }
  bytes.pop_back();
  check(decode_record(bytes, types).kind() == Kind::empty);
  for (auto x: {Value(true), Value(4.25), Value(U'\U0001f600'), Value::numbers(&descriptor, std::array{1., 2.})}) {
    auto encoded = encode_record(x);
    check(!encoded.empty() && encode_record(decode_record(encoded, types)) == encoded);
  }
  data.erase("copy");
  check(!data.contains("copy"));
  data.clear();
  check(data.keys().empty());
}

struct RegistryHooks {
  struct State {
    std::int64_t id{};
    bool         loaded{}, starting{}, closed{};
    EventRouter  routes{};
    bool         ordered{};

    static auto ignore(std::int64_t, int) -> void {}

    engine::FunctionRef<void(std::int64_t, int)> receive{ignore};

    auto subscribed_events() const -> EventRouter const& { return routes; }

    bool accepts_wildcard_events() const { return routes.dynamic_fallback; }

    bool event_ordered() const { return ordered; }

    bool is_error() const { return false; }

    void request_event(int type, std::span<Value const>) { receive(id, type); }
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

  static Value result(Ref const& s) { return Value(static_cast<double>(s->id)); }

  static bool needs_cleanup(Ref const&) { return false; }

  static void defer_cleanup(Ref const&) { check(false); }
};

void indexed_events() {
  using Group = ScriptGroup<RegistryHooks::Ref, Value, RegistryHooks>;
  Group            group;
  std::vector<int> seen;
  auto&            registry = group.table();
  auto             record   = [&](std::int64_t id, int type) { seen.push_back(static_cast<int>(id) * 100 + type); };
  auto             add      = [&](int code) {
    RegistryHooks::Ref item = std::make_unique<RegistryHooks::State>(registry.issue());
    if (code == -1) item->routes.dynamic_fallback = true;
    else item->routes.arms.push_back({.code = code});
    item->receive = decltype(item->receive){record};
    registry.publish(item, true);
    registry.start(item->id, false, [](auto&&...) { check(false); }, [](auto const&) { return true; });
    return item;
  };
  auto first  = add(7);
  auto second = add(-1);
  auto third  = add(7);
  auto fourth = add(8);
  fourth->routes.arms.push_back({.code = 8});
  add(-1);
  auto nested = [&](std::int64_t, int type) {
    seen.push_back(100 + type);
    registry.close(first->id, true);
    registry.close(third->id, true);
    group.work(-1, [](auto const&, bool, auto) { return true; });
    add(7);
    group.notify(7);
  };
  first->receive = decltype(first->receive){nested};
  group.notify(7);
  check(seen == std::vector<int>{107, 207, 507, 607, 207, 507, 607});
  seen.clear();
  group.notify(8);
  check(seen == std::vector<int>{208, 408, 508});
  seen.clear();
  second->ordered = true;
  group.notify(9);
  check(seen == std::vector<int>{209, 409, 509, 609});
  check(!fourth->closed);
}

void host_registry() {
  Runtime runtime;
  using Registry = ScriptRegistry<RegistryHooks::Ref, Value, RegistryHooks>;
  Registry registry(&runtime.script_id), other(&runtime.script_id);
  check(other.issue() == 1);
  for (int i = 2; i <= 102; ++i) {
    RegistryHooks::Ref ref = std::make_unique<RegistryHooks::State>(registry.issue());
    check(ref->id == i);
    registry.enqueue(ref, L"child");
    check(!registry.closed(i) && registry.result(i).kind() == Kind::empty);
    registry.start(i, true, [&](std::wstring path, auto const& s) {
      check(path == L"child" && registry.claim(i).empty());
      registry.publish(s, true);
    }, [&](auto const& s) {
      check(s->starting && registry.find(i) == s);
      return true;
    });
    check(registry.running().empty());
    registry.work(-1, [&](auto const& s, bool ending) {
      check(s == ref && !ending);
      return true;
    });
    check(registry.running().size() == 1);
    registry.close(i, true);
    check(registry.closed(i));
    registry.work(4, [](auto const&, bool ending) {
      check(ending);
      return true;
    });
    check(!registry.find(i) && registry.result(i).real() == i);
  }
  check(registry.result(2).kind() == Kind::empty && registry.result(3).real() == 3);
  RegistryHooks::Ref queued = std::make_unique<RegistryHooks::State>(registry.issue());
  registry.enqueue(queued, L"queued");
  registry.unload(queued->id);
  check(queued->loaded && !registry.find(queued->id) && registry.claim(queued->id).empty());
  RegistryHooks::Ref loading = std::make_unique<RegistryHooks::State>(registry.issue());
  registry.enqueue(loading, L"loading");
  check(registry.claim(loading->id) == L"loading");
  registry.unload(loading->id);
  check(!loading->loaded && !registry.find(loading->id));
  registry.publish(loading, true);
  check(loading->loaded && !registry.find(loading->id));
  registry.set_error(L"error");
  check(registry.failed() && registry.error() == L"error");
}

void split_line_text(fs::path const& root) {
  constexpr auto woo = DialectProfile::ph3_woo_default();
  constexpr auto old = DialectProfile::dnh_012m_default();
  constexpr auto sx  = DialectProfile::ph3sx_default();
  check(woo.active == Dialect::ph3_woo && woo.enabled == (Dialect::core | Dialect::ph3_woo));
  check(old.active == Dialect::dnh_012m && old.enabled == (Dialect::core | Dialect::dnh_012m));
  check(sx.active == Dialect::ph3sx && sx.enabled == (Dialect::core | Dialect::ph3sx));
  check(woo.semantics.split_line_truncates_tail && old.semantics.split_line_truncates_tail);
  check(!sx.semantics.split_line_truncates_tail);
  auto unpadded                                = woo;
  unpadded.semantics.split_line_truncates_tail = false;
  check(unpadded.fingerprint() != woo.fingerprint());

  struct Client: engine::dx::DxScript {
    auto functions() const -> std::span<fixture::function const> { return func_; }
  };

  auto const path = root / "paths.txt";
  for (auto mode: {woo, old, sx, unpadded}) {
    bool const truncate = mode.semantics.split_line_truncates_tail;
    test_files::write(path, truncate ? "IMG/a.png |IMG/b.png |\nx|\n||" : "IMG/a.png|IMG/b.png\nx|\n||");
    Client     client;
    auto const id = client.Func_ObjFile_Create(Client::OBJ_FILE_TEXT);
    check(client.Func_ObjFile_Open(id, engine::io::utf8_path(path.wstring())));
    auto const             source    = "let id = " + std::to_string(id) + R"(;
      function FilterFileList(path) {
        let n = length(path);
        if (path[n-4 .. n] == ".png") { return [path]; }
        return [];
      }
      let paths = ObjFileT_SplitLineText(id, 1, "|");
      assert(length(paths) == 2, "path count");
      let arr1 = FilterFileList(paths[0]);
      let arr2 = FilterFileList(paths[1]);
      let loadArray = [];
      loadArray = arr1 ~ arr2;
      SetScriptResult(loadArray);
      let raw = SplitString("IMG/a.png |IMG/b.png |", "|");
      assert(length(raw) == 2 && raw[0] == "IMG/a.png " && raw[1] == "IMG/b.png ", "raw split");
    )";
    auto const             functions = client.functions();
    fixture::script_engine code(
      Client::get_default_script_type_manager(), source, static_cast<int>(functions.size()), functions.data(), mode
    );
    check(!code.get_error());
    fixture::script_machine vm(&code);
    vm.data = &client;
    vm.run();
    check(!vm.get_error());
    auto const paths = client.get_result_value();
    check(paths.length_as_array() == 2);
    check(paths.index_as_array(0).as_string() == L"IMG/a.png");
    check(paths.index_as_array(1).as_string() == L"IMG/b.png");
    if (!mode.semantics.typed_int64)
      check(
        client.Func_ObjFileT_SplitLineText({vm, -1, 2, L"|"}).get_type()
        == Client::get_default_script_type_manager()->get_string_type()
      );
    auto const single = client.Func_ObjFileT_SplitLineText({vm, id, 2, L"|"});
    check(single.length_as_array() == (mode.semantics.typed_int64 ? 2 : 1));
    check(single.index_as_array(0).as_string() == (truncate ? L"" : L"x"));
    auto const empty_sep = client.Func_ObjFileT_SplitLineText({vm, id, 3, L"|"});
    check(empty_sep.length_as_array() == (mode.semantics.typed_int64 ? 3 : 0));
  }
  check(fs::remove(path));

  using Dx = engine::dx::DxScript;
  using engine::text::to_codepage;
  auto const                  archive = engine::io::utf8_path((root / "unicode.dat").native());
  constexpr std::wstring_view title   = L"00|2|Super-Ancient Lifeblood|超古代の生き血";
  constexpr std::wstring_view note    = L"この曲を含め[r]全ての曲を";
  auto const                  music   = std::wstring(title) + L"\r\n" + std::wstring(note) + L"\n終\r曲";
  auto                        utf16   = [](std::wstring_view text, bool big) {
    auto units = engine::text::utf16_units(text);
    if (big)
      for (auto& unit: units) unit = std::byteswap(unit);
    return std::string(reinterpret_cast<char const*>(units.data()), units.size() * sizeof(char16_t));
  };
  auto const utf8    = engine::text::to_utf8(music).value();
  auto const samples = std::array{
    utf8,
    "\xef\xbb\xbf" + utf8,
    "\xff\xfe" + utf16(music, false),
    "\xfe\xff" + utf16(music, true),
    to_codepage(music, 932)
  };
  std::vector<engine::archive::PackInput> items;
  for (auto const& sample: samples) {
    auto name = std::format("music{}.txt", items.size());
    test_files::write(root / name, sample);
    items.push_back({engine::io::utf8_path((root / name).native()), "packed/", name, sample.size()});
  }
  check(engine::archive::pack(archive, items, {}).has_value());
  engine::runtime::VfsHost files(engine::io::utf8_path(root.native()));
  std::string              conflict;
  check(files.mount(archive, conflict).value_or(false));
  Dx                      reader({.files = &files, .hooks = fixture::script_hooks(), .dialect = sx});
  auto                    id = reader.Func_ObjFile_Create(Dx::SX_OBJ_FILE_TEXT);
  fixture::script_engine  code(Dx::get_default_script_type_manager(), "let i = 1;", 0, nullptr, sx);
  fixture::script_machine vm(&code);
  {
    engine::dx::Device            device;
    engine::audio::AudioSystem    audio{engine::audio::audio_output_mode::silent_virtual_clock};
    engine::runtime::SoundCatalog sounds{audio};
    device.services.sounds = &sounds;
    device.client.files    = &files;
    device.client.dialect  = sx;
    device.model.emplace([](engine::dx::Mesh& mesh, std::string const& file_name) {
      return mesh.skinned ? file_name.ends_with(".ELEM") : file_name.ends_with(".MQO");
    });
    Dx api{device};
    api.set_max_object(8);
    auto const mesh{api.Func_ObjMesh_Create()};
    auto*      types   = api.get_default_script_type_manager();
    auto const missing = api.Func_ObjFileT_SplitLineText({vm, -1, 2, L"|"});
    check(missing.get_type() == types->get_array_type(types->get_string_type()));
    auto const ints = api.ObjShader_GetIntArray(-1, "test");
    check(ints.length_as_array() == 0 && ints.get_type()->get_element() == types->get_int_type());
    check(api.Func_ObjText_GetTextLength(vm, -1).is_integer());
    check(api.Func_ObjText_GetTextLengthCU(vm, -1).is_integer());
    auto const lines = api.Func_ObjText_GetTextLengthCUL(-1);
    check(lines.length_as_array() == 0 && lines.get_type()->get_element() == types->get_int_type());
    check(api.Func_ObjText_GetTotalHeight(vm, -1).get_type() == types->get_real_type());
    check(api.Func_ObjText_GetTotalWidth(vm, -1).get_type() == types->get_real_type());
    check(api.Func_ObjSound_GetVolumeRate(vm, -1).get_type() == types->get_real_type());
    for (auto const& failure:
         {api.Func_ObjMesh_Load(vm, -1, "missing"),
          api.Func_ObjSound_Load(vm, -1, "missing"),
          api.Func_ObjSound_IsPlaying(vm, -1)}) {
      check(failure.get_type() == types->get_boolean_type() && !failure.as_boolean());
    }
    check(api.Func_ObjMesh_Load(vm, mesh, "sample.MQO").as_boolean());
    check(api.Func_ObjMesh_Load(vm, mesh, "sample.ELEM").as_boolean());
    auto const sound{api.Func_ObjSound_Create()};
    auto&      obj{static_cast<engine::dx::Sound&>(*api.get_object_pointer(sound))};
    auto const wav{fs::path(__FILE__).parent_path() / "packed.wav"};
    obj.player_ =
      sounds.acquire("reserved", true, [&] {
      return engine::ByteSource::file(wav.c_str(), {0, fs::file_size(wav)});
    }).value();
    check(!api.Func_ObjSound_IsPlaying(vm, sound).as_boolean());
    api.Func_ObjSound_Play(sound);
    check(!obj.player_->is_voice_playing() && api.Func_ObjSound_IsPlaying(vm, sound).as_boolean());
    api.Func_ObjSound_Stop(sound);
    check(!api.Func_ObjSound_IsPlaying(vm, sound).as_boolean());
    device.sound.emplace([&](std::string const& name, bool unique) {
      return sounds
        .acquire(name, unique, [&] { return engine::ByteSource::file(wav.c_str(), {0, fs::file_size(wav)}); }, true)
        .value();
    });
    auto const direct = engine::io::utf8_path(wav.native());
    auto const before = audio.output_status();
    check(api.Func_LoadSound(direct) && api.Func_LoadSound(direct));
    check(audio.output_status().voices_created == before.voices_created);
    api.Func_PlayBGM({.path = direct});
    api.Func_PlaySE(direct);
    api.Func_RemoveSound(direct);
    check(sounds.update(false).has_value());
    api.work_object();
    auto const key    = engine::utility::PathProperty::get_unique(direct);
    auto       oldest = sounds.first_player(key);
    check(oldest && oldest->is_voice_playing() && oldest->snapshot()->auto_delete);
    check(oldest->snapshot()->division == engine::audio::division::se);
    check(audio.output_status().voices_played == before.voices_played + 1);
    api.Func_PlayBGM({.path = direct});
    api.work_object();
    check(audio.output_status().voices_played == before.voices_played + 2);
    api.Func_PlaySE(direct);
    api.Func_StopSound(direct);
    api.work_object();
    check(!oldest->is_voice_playing() && audio.output_status().voices_played == before.voices_played + 2);
    auto newest = sounds.first_player(key);
    check(newest && newest->is_voice_playing() && newest->snapshot()->division == engine::audio::division::bgm);
    api.Func_StopSound(direct);
    check(!newest->is_voice_playing());
    check(api.Func_ObjSound_Load(vm, sound, "first").as_boolean());
    auto first_sound = obj.get_player();
    api.Func_ObjSound_Play(sound);
    check(api.Func_ObjSound_Load(vm, sound, "second").as_boolean());
    api.Func_ObjSound_Play(sound);
    api.work_object();
    check(first_sound->is_voice_playing() && obj.get_player()->is_voice_playing());
    check(api.Func_ObjSound_Load(vm, sound, "third").as_boolean() && first_sound->is_voice_playing());
    check(sounds.update(true, first_sound->snapshot()->stream.duration() + 1) && !first_sound->is_voice_playing());
    api.delete_object(sound);
  }
  for (std::size_t i{}; i < samples.size(); ++i) {
    auto name = std::format("music{}.txt", i);
    for (auto const& input: {root / name, root / "packed" / name}) {
      check(reader.Func_ObjFile_Open(id, engine::io::utf8_path(input.native())));
      check(reader.Func_ObjFileT_GetLineCount(id) == 3);
      check(reader.Func_ObjFileT_GetLineText({id, 3}) == L"終\r曲");
      check(reader.Func_ObjFile_GetSize(id) == 0);
      auto const filename = engine::io::utf8_path(input.native());
      check(reader.Func_ObjFile_OpenNW(id, filename));
      check(reader.Func_ObjFileT_GetLineText({id, 2}) == note);
      if (input.parent_path() == root) {
        check(reader.Func_ObjFile_GetSize(id) == static_cast<std::int64_t>(samples[i].size()));
        check(test_files::read(input) == samples[i]);
      } else {
        check(!reader.Func_ObjFile_Store(vm, id).as_boolean() && !fs::exists(input));
      }
      check(reader.Func_ObjFileT_GetLineText({id, 1}) == title);
      check(reader.Func_ObjFileT_GetLineText({id, 2}) == note);
      auto parts = reader.Func_ObjFileT_SplitLineText({vm, id, 1, L"|"});
      check(parts.length_as_array() == 4 && parts.index_as_array(3).as_string() == L"超古代の生き血");
      check(reader.Func_ObjFileT_SplitLineText({vm, id, 2, L"|"}).index_as_array(0).as_string() == note);
      reader.ObjFileT_SetLineText(id, 1, L"a::b:c::::d");
      auto pat = reader.Func_ObjFileT_SplitLineText({vm, id, 1, L"::"});
      check(
        pat.length_as_array() == 4
        && pat.index_as_array(0).as_string() == L"a"
        && pat.index_as_array(1).as_string() == L"b:c"
        && pat.index_as_array(2).as_string().empty()
        && pat.index_as_array(3).as_string() == L"d"
      );
      reader.ObjFileT_SetLineText(id, 1, L"音楽☆简体");
      reader.Func_ObjFileT_AddLine(id, L"尾声");
      check(reader.Func_ObjFileT_GetLineText({id, 1}) == L"音楽☆简体");
      check(reader.Func_ObjFileT_GetLineText({id, 4}) == L"尾声");
    }
    check(fs::remove(root / name));
  }
  files.clear();
  check(fs::remove(engine::io::native_path(archive)));
  auto       binary = reader.Func_ObjFile_Create(Dx::SX_OBJ_FILE_BINARY);
  auto       output{root / "dx_binary_roundtrip.tmp"};
  auto const label{engine::io::utf8_path(output.native())};
  check(reader.Func_ObjFile_OpenNW(binary, label));
  check(reader.ObjFileB_WriteBoolean(binary, true) == 1);
  check(reader.ObjFileB_WriteByte(binary, -7) == 1);
  check(reader.ObjFileB_WriteShort(binary, 1234) == 2);
  check(reader.ObjFileB_WriteInteger(binary, -4321) == 4);
  check(reader.ObjFileB_WriteLong(binary, 9007199254740993ll) == 8);
  check(reader.ObjFileB_WriteFloat(binary, 1.25) == 4);
  check(reader.ObjFileB_WriteDouble(binary, -7.75) == 8);
  auto stored{reader.Func_ObjFile_Store(vm, binary)};
  check(stored.get_type() == code.get_boolean_type() && stored.as_boolean());
  check(reader.Func_ObjFile_Open(binary, label));
  check(reader.Func_ObjFileB_ReadBoolean(vm, binary).as_boolean() && reader.Func_ObjFileB_ReadByte(binary) == -7);
  check(reader.Func_ObjFileB_ReadShort(binary) == 1234 && reader.Func_ObjFileB_ReadInteger(binary) == -4321);
  check(reader.Func_ObjFileB_ReadLong(binary) == 9007199254740993ll && reader.Func_ObjFileB_ReadFloat(binary) == 1.25);
  check(reader.Func_ObjFileB_ReadDouble(binary) == -7.75 && reader.ObjFileB_GetLastRead(binary) == 8);
  check(reader.Func_ObjFileB_ReadDouble(binary) == 0 && reader.ObjFileB_GetLastRead(binary) == 0);
  check(fs::remove(output));
  std::wstring const mixed = L"简体中文と音楽🌟";
  for (auto page: {Dx::CODE_UTF8, Dx::CODE_UTF16LE, Dx::CODE_UTF16BE}) {
    auto bytes = page == Dx::CODE_UTF8 ? engine::text::to_utf8(mixed).value() : utf16(mixed, page == Dx::CODE_UTF16BE);
    test_files::write(path, bytes);
    check(reader.Func_ObjFile_Open(binary, engine::io::utf8_path(path.native())));
    reader.Func_ObjFileB_SetCharacterCode({binary, static_cast<double>(page)});
    check(reader.Func_ObjFileB_ReadString({binary, static_cast<int>(bytes.size()) + 4}) == mixed);
    check(reader.ObjFileB_GetLastRead(binary) == static_cast<std::int64_t>(bytes.size()));
    check(reader.Func_ObjFileB_ReadString({binary, 4}).empty() && reader.ObjFileB_GetLastRead(binary) == 0);
    check(fs::remove(path));
  }
}

void multiline_literals() {
  fixture::script_type_manager types;
  for (bool wide: {false, true}) {
    for (std::string const newline: {"\n", "\r\n"}) {
      auto encode = [&](std::string const& source) {
        return wide ? IncludeExpander::normalize(source) : std::vector<char>(source.begin(), source.end());
      };
      auto const             start   = "@Test {" + newline + "let n = 1;" + newline + "let text = ";
      auto const             literal = start + "\"one" + newline + "two" + newline + "three";
      auto const             source  = encode(literal + "\";" + newline + "n = text;" + newline + "}");
      fixture::script_engine code(&types, source, 0, nullptr);
      check(!code.get_error());
      fixture::script_machine vm(&code);
      vm.run();
      vm.call("Test");
      check(vm.get_error() && vm.get_error_message().contains(L"changing") && vm.get_error_line() == 6);

      auto reject = [&](std::string const& text, std::wstring_view message) {
        fixture::script_engine bad(&types, encode(text), 0, nullptr);
        check(bad.get_error() && bad.get_error_line() == 3 && bad.get_error_message().contains(message));
      };
      reject(literal, L"Unterminated string literal");
      reject(start + "'a" + newline + "b';}", L"文字型");
      if (!wide) reject(literal + "\x81", L"Unterminated string literal");
    }
  }
}

void script_directories() {
  auto const root = fs::path(fixture::PathProperty::get_module_directory()) / "script_directory_test";
  auto const main = root / "main.txt", included = root / "sub" / "child.txt";
  fs::create_directories(included.parent_path());
  test_files::write(included, "@Child { SetScriptResult(GetCurrentScriptDirectory()); }\n");
  test_files::write(
    main,
    "/* #include ignored */ // test\n@First { SetScriptResult(GetCurrentScriptDirectory()); }\n"
    "#include \"./sub/child.txt\"\n"
    "@Last { SetScriptResult(GetCurrentScriptDirectory()); }\n"
  );
  {
    auto const archive = engine::io::utf8_path((root / "directory.dat").native());
    std::array items{
      engine::archive::PackInput{engine::io::utf8_path(main.native()), "packed/sub/", "file.txt", fs::file_size(main)}
    };
    check(engine::archive::pack(archive, items, {}).has_value());
    engine::runtime::VfsHost files(engine::io::utf8_path(root.native()));
    std::string              conflict;
    check(files.mount(archive, conflict).value_or(false));
    for (auto profile: {DialectProfile::ph3sx_default(), DialectProfile::zlabel_default()}) {
      engine::dx::DxScript reader({.files = &files, .hooks = fixture::script_hooks(), .dialect = profile});
      auto                 text_id = reader.Func_ObjFile_Create(
        profile.active == Dialect::zlabel ? engine::dx::DxScript::ZL_OBJ_FILE_TEXT
                                          : engine::dx::DxScript::SX_OBJ_FILE_TEXT
      );
      auto packed_path = engine::io::utf8_path((root / "packed" / "sub" / "file.txt").native());
      check(reader.Func_ObjFile_Open(text_id, packed_path));
      check(reader.Func_ObjFileT_GetLineCount(text_id) == 4);
      check(!reader.Func_ObjFile_Open(text_id, packed_path + ".missing"));
      check(reader.Func_ObjFileT_GetLineCount(text_id) == 0);
      engine::runtime::ScriptClientBase host({.files = &files, .hooks = fixture::script_hooks(), .dialect = profile});
      check(host.set_source(R"(@Test {
        SetScriptResult(IsDirectoryExists("packed/sub/") && IsDirectoryExists("packed")
                        && !IsDirectoryExists("packed/missing") && !IsDirectoryExists("packed/sub/file.txt"));
      })"));
      check(host.compile_source_unit() && host.run_script("Test") && host.get_result_value().as_boolean());
    }
    files.clear();
    check(fs::remove(root / "directory.dat"));
  }
  split_line_text(root);
  host_profiles(root, main);
  fixture::ScriptClientBase client;
  check(client.set_source_from_file(main.wstring()));
  check(client.compile_source_unit());
  auto directory = [&](std::string event, fs::path const& file) {
    check(client.run_script(event));
    auto result = client.get_result_value();
    check(
      result.as_string() == fixture::PathProperty::get_file_directory(fixture::PathProperty::get_unique(file.wstring()))
    );
    return result;
  };
  auto first = directory("First", main);
  check(first.shares(directory("First", main)));
  auto child = directory("Child", included);
  check(!child.shares(first) && child.shares(directory("Child", included)));
  directory("Last", main);
  directory("Child", included);
  directory("First", main);
  fixture::ScriptClientBase bad;
  bad.set_path(main.wstring());
  check(bad.set_source(std::string("@First {\n  MissingName();\n  AlsoMissing();\n}")));
  check(!bad.compile_source_unit() && bad.is_error());
  auto const diagnostic = bad.error_message_text();
  check(diagnostic.contains(L"main.txt") && diagnostic.contains(L"line(行)=2"));
  check(diagnostic.contains(L"MissingName();") && !diagnostic.contains(L"AlsoMissing"));
  check(!bad.run_script() && bad.error_message_text() == diagnostic);
  check(bad.set_source(std::string("@First {\n  let value = \"unfinished")));
  check(!bad.compile_source_unit() && bad.error_message_text().contains(L"line(行)=2"));
  check(bad.set_source(std::string("@First {\n  let a = (1 + );\n}")));
  check(!bad.compile_source_unit() && bad.error_message_text().contains(L"line(行)=2"));
  check(bad.set_source(std::string("@First {\n  RaiseError(\"explicit failure\");\n}")));
  check(bad.compile_source_unit() && !bad.run_script("First") && bad.is_error());
  check(bad.error_message_text().contains(L"explicit failure") && bad.error_message_text().contains(L"line(行)=2"));
  fixture::ScriptClientBase damaged_comment;
  check(damaged_comment.set_source(std::string("@First {} // broken comment: \x81")));
  check(damaged_comment.compile_source_unit() && damaged_comment.run_script("First"));
  std::vector<char> invalid{static_cast<char>(0xff), static_cast<char>(0xfe), 'a'};
  check(
    !bad.set_source(invalid)
    && !bad.compile_source_unit()
    && bad.error_message_text().contains(L"Invalid text encoding")
  );
  test_files::write(main, "let text = \"a\nb\nc\";\n#include \"./sub/child.txt\"\n");
  for (auto profile:
       {DialectProfile::ph3_woo_default(),
        DialectProfile::dnh_012m_default(),
        DialectProfile::ph3sx_default(),
        DialectProfile::zlabel_default()}) {
    bool const legacy = profile.active == Dialect::ph3_woo || profile.active == Dialect::dnh_012m;
    check(profile.semantics.legacy_multiline_string_line_offset == legacy);
    auto const fingerprint_before = profile.fingerprint();
    for (bool flipped: {false, true}) {
      profile.semantics.legacy_multiline_string_line_offset = legacy != flipped;
      check((profile.fingerprint() != fingerprint_before) == flipped);
      fixture::ScriptClientBase probe(profile);
      check(probe.set_source_from_file(main.wstring()) && probe.compile_source_unit() && probe.run_script("Child"));
      auto const& expected = legacy != flipped ? main : included;
      check(
        probe.get_result_value().as_string()
        == fixture::PathProperty::get_file_directory(fixture::PathProperty::get_unique(expected.wstring()))
      );
      fixture::ScriptClientBase diagnostic_probe(profile);
      diagnostic_probe.set_path(main.wstring());
      check(diagnostic_probe.set_source("@Test {\nlet text = \"a\nb\nc\";\nMissingName();\n}"));
      check(!diagnostic_probe.compile_source_unit() && diagnostic_probe.error_message_text().contains(L"line(行)=5"));
    }
  }
  check(fs::remove(included) && fs::remove(main) && fs::remove(included.parent_path()) && fs::remove(root));
}
}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view{argv[1]} == "--loading-bench") {
    using Clock   = chrono::steady_clock;
    auto const ms = [](Clock::time_point begin) {
      return chrono::duration<double, std::milli>{Clock::now() - begin}.count();
    };

    using namespace engine::stg::game;
    Services     device{};
    SessionScope scope{device};
    for (auto const queued: {false, true})
      for (auto const extended: {false, true}) {
        device.client = {.files = &fixture::files, .hooks = fixture::script_hooks()};
        engine::record::WriteQueue saves;
        if (queued) device.client.saves = &saves;
        if (extended) device.client.dialect = DialectProfile::ph3sx_default();
        StgSystemController controller;
        controller.initialize_state(std::make_unique<StgSystemInformation>());
        StgControlScript host{&controller};
        auto&            store{*host.get_common_data_manager()};
        store.create_area("wire");
        auto const             path{engine::io::utf8_path(
          (fs::temp_directory_path() / std::format("m3-{}.bin", Clock::now().time_since_epoch().count())).native()
        )};
        std::array<double, 50> times{};
        auto const             start{Clock::now()};
        int                    index{};
        for (auto& time: times) {
          store.get_data("wire")->set_value("n", host.create_real_value(++index));
          auto const begin{Clock::now()};
          check(host.Func_SaveCommonDataAreaA2({"wire", path}));
          time = ms(begin);
          if (index % 25 == 0) {
            store.get_data("wire")->clear_contents();
            check(
              host.Func_LoadCommonDataAreaA2({"wire", path})
              && store.get_data("wire")->get_value("n").as_real() == index
            );
          }
        }
        auto const total{ms(start)};
        saves.drain();
        if (queued) check(saves.writes() >= 2 && saves.writes() < 50);
        ranges::sort(times);
        std::println(
          "extended={} median={} total={} writes={}",
          extended,
          (times[24] + times[25]) / 2,
          total,
          queued ? saves.writes() : 50
        );
        check(fs::remove(engine::io::native_path(path)));
      }
    return 0;
  }
  if (argc >= 5 && argc % 2 == 1 && std::string_view(argv[1]) == "--check-script") {
    using namespace engine::stg::game;
    auto dialect = std::string_view(argv[2]);
    if (dialect != "zlabel" && dialect != "ph3sx") return 2;
    Services device{};
    device.client = {
      .files   = &fixture::files,
      .hooks   = fixture::script_hooks(),
      .dialect = dialect == "zlabel" ? DialectProfile::zlabel_default() : DialectProfile::ph3sx_default()
    };
    SessionScope scope{device};
    int          failed{};
    for (int i = 3; i < argc; i += 2) {
      std::string_view kind{argv[i]};
      auto             path    = fs::absolute(fs::path{argv[i + 1]});
      auto             compile = [&]<class Host>() {
        Host host{nullptr};
        if (host.set_source_from_file(engine::io::wide_path(path.native())) && host.compile_source_unit())
          std::println("PASS {}", argv[i + 1]);
        else {
          ++failed;
          std::println("FAIL {} {}", argv[i + 1], engine::text::to_utf8(host.error_message_text()).value_or(""));
        }
      };
      if (kind == "package") compile.template operator()<StgPackageScript>();
      else if (kind == "stage") compile.template operator()<StgStageScript>();
      else if (kind == "system") compile.template operator()<StgStageSystemScript>();
      else if (kind == "player") compile.template operator()<StgStagePlayerScript>();
      else if (kind == "item") compile.template operator()<StgStageItemScript>();
      else return 2;
    }
    return failed ? 1 : 0;
  }
  if (argc == 3 && std::string_view(argv[1]) == "--binding-names") {
    bool                             label = std::string_view(argv[2]) == "zlabel";
    engine::stg::game::ManagedScript host(
      engine::runtime::ClientServices{
        .files   = &fixture::files,
        .hooks   = fixture::script_hooks(),
        .dialect = label ? DialectProfile::zlabel_default() : DialectProfile::ph3sx_default()
      }
    );
    for (auto const& fn: host.registered_functions()) std::println("{}", fn.name);
    for (auto const& fn: engine::dx::dx_functions()) std::println("{}", fn.name);
    return 0;
  }
  if (argc == 2 && std::string_view(argv[1]) == "--binding-names") {
    for (auto const& fn: fixture::ScriptClientBase::bindings()) std::println("{}", fn.name);
    for (auto const& fn: engine::dx::dx_functions()) std::println("{}", fn.name);
    return 0;
  }
  auto common = fixture::ScriptClientBase::bindings();
  check(common.front().name == "GetScriptArgument" && common.back().name == "GetCommonDataValueKeyList");
  constexpr auto managed = engine::stg::game::ManagedScript::bindings;
  static_assert(
    managed[0].name == "LoadScript"
    && managed[6].name == "GetEventType"
    && managed[7].name == "GetEventArgument"
    && managed[12].name == "NotifyEventAll"
  );
  check_streams();
  standard_library();
  reflected_bindings();
  first_turn();
  pages();
  native_locals();
  cells();
  utf8_values();
  cache_cleanup_history();
  analysis();
  flow_graphs();
  math();
  local_frames();
  global_constants();
  portable_literals_and_switches();
  lex_blocks();
  parser_boundaries();
  syntax();
  failed_start();
  reentrant();
  nested_events();
  routed_events();
  native_bindings();
  guarded_paths();
  scheduler();
  host_expansion();
  host_values();
  host_registry();
  indexed_events();
  multiline_literals();
  script_directories();

  std::println("script passed");
}
