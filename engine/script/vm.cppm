/* ---------------------------------- */
/* 2004..2005 YT、mkm(本体担当ですよ)*/
/* このソースコードは煮るなり焼くなり好きにしろライセンスの元で配布します。*/
/* A-3、A-4に従い、このソースを組み込んだ.exeにはライセンスは適用されません。*/
/* ---------------------------------- */
/* NYSL Version 0.9982 */
/* A. 本ソフトウェアは Everyone'sWare です。このソフトを手にした一人一人が、*/
/*    ご自分の作ったものを扱うのと同じように、自由に利用することが出来ます。*/
/* A-1. フリーウェアです。作者からは使用料等を要求しません。*/
/* A-2. 有料無料や媒体の如何を問わず、自由に転載・再配布できます。*/
/* A-3. いかなる種類の 改変・他プログラムでの利用 を行っても構いません。*/
/* A-4. 変更したものや部分的に使用したものは、あなたのものになります。*/
/*      公開する場合は、あなたの名前の下で行って下さい。*/
/* B. このソフトを利用することによって生じた損害等について、作者は */
/*    責任を負わないものとします。各自の責任においてご利用下さい。*/
/* C. 著作者人格権は ○○○○ に帰属します。著作権は放棄します。*/
/* D. 以上の３項は、ソース・実行バイナリの双方に適用されます。 */
/* ---------------------------------- */
export module dnc.engine.script.vm;
import std;
export import dnc.engine.script;
export import dnc.engine.script.dialect;
export import dnc.engine.script.native;
import dnc.engine.sim.world;

namespace ranges = std::ranges;

export namespace engine::script {
class TypeData {
 public:
  enum type_kind : std::uint8_t { tk_real, tk_char, tk_boolean, tk_array, tk_int };

  explicit constexpr TypeData(type_kind k, TypeData* element = nullptr) noexcept: kind_(k), element_(element) {}

  [[nodiscard]] auto get_kind() const noexcept -> type_kind { return kind_; }

  [[nodiscard]] auto get_element() const noexcept -> TypeData* { return element_; }

 private:
  type_kind kind_;
  TypeData* element_;
};

// Primitive descriptors have stable identity across all script type managers.
inline TypeData int_descriptor{TypeData::tk_int};
inline TypeData real_descriptor{TypeData::tk_real};
inline TypeData char_descriptor{TypeData::tk_char};
inline TypeData bool_descriptor{TypeData::tk_boolean};

[[nodiscard]] auto parse_script_real(std::string_view input, bool allow_nonfinite) -> double;

class ScriptValue {
  using Cell = Value;
  Cell cell_;

  explicit ScriptValue(Cell data): cell_(std::move(data)) {}

 public:
  ScriptValue() = default;

  ScriptValue(ScriptValue const& other) noexcept: cell_(other.cell_) {}

  ScriptValue(ScriptValue&& other) noexcept: cell_(std::move(other.cell_)) {}

  ~ScriptValue() = default;

  auto operator=(ScriptValue const& other) noexcept -> ScriptValue& {
    cell_ = other.cell_;
    return *this;
  }

  auto operator=(ScriptValue&& other) noexcept -> ScriptValue& {
    cell_ = std::move(other.cell_);
    return *this;
  }

  static auto from_cell(Cell data) { return ScriptValue(std::move(data)); }

  auto const& cell() const noexcept { return cell_; }

  auto publish() const noexcept -> void { cell_.publish(); }

  friend struct NativeCalls;

  auto pair(TypeData* type, double x, double y) -> ScriptValue { return ScriptValue(cell_.pair(type, x, y)); }

  static auto numbers(TypeData* type, std::span<double const> data) -> ScriptValue {
    return ScriptValue(Cell::numbers(type, data));
  }

  static auto integer(std::int64_t x) -> ScriptValue { return ScriptValue(Cell{x}); }

  auto is_integer() const noexcept -> bool { return cell_.is_integer(); }

  auto as_int() const -> std::int64_t;

  ScriptValue(TypeData*, double x): cell_(x) {}

  template<std::same_as<bool> Bool>
  ScriptValue(TypeData*, Bool x): cell_(x) {}

  ScriptValue(TypeData*, wchar_t const*) = delete;

  ScriptValue(TypeData*, char32_t x): cell_(x) {}

  ScriptValue(TypeData*, wchar_t x): cell_(static_cast<char32_t>(x)) {}

  ScriptValue(TypeData* t, std::wstring const& v);

  ScriptValue(TypeData* type, std::string_view v): cell_(Cell::string_utf8(type, v)) {}

  auto has_data() const -> bool { return cell_.kind() != Kind::empty; }

  auto owns_array() const -> bool { return cell_.is_array(); }

  auto is_heap() const -> bool { return cell_.is_heap(); }

  auto clear() noexcept -> void { cell_.clear(); }

  auto numeric() const -> bool { return cell_.is_real(); }

  auto number() const -> double { return cell_.real(); }

  auto set(TypeData*, double x) -> void { cell_ = Cell(x); }

  auto set(TypeData*, bool x) -> void { cell_ = Cell(x); }

  auto append(TypeData* t, ScriptValue const& x) -> void { cell_.append(t, x.cell_); }

  auto concatenate(ScriptValue const& x) -> void { cell_.concat(x.cell_); }

  auto as_real(bool typed = false) const -> double {
    if (numeric()) return number();
    if (is_integer()) return static_cast<double>(cell_.integer());
    return cell_.is_array() ? array_number(typed) : static_cast<double>(cell_.scalar());
  }

  auto array_number(bool typed) const -> double;
  auto as_char() const -> char32_t;

  auto as_boolean() const -> bool {
    if (numeric()) return number() != 0.;
    if (is_integer()) return cell_.integer() != 0;
    return cell_.is_array() ? cell_.size() != 0 : cell_.scalar() != 0;
  }

  auto as_string() const -> std::wstring;

  auto length_as_array() const -> unsigned { return static_cast<unsigned>(cell_.size()); }

  auto index_as_array(unsigned i) const -> ScriptValue { return ScriptValue(cell_.at(i)); }

  auto write_index(unsigned i, ScriptValue const& x) -> void { cell_.replace(i, x.cell_); }

  auto get_type() const -> TypeData* {
    if (numeric()) return &real_descriptor;
    switch (cell_.kind()) {
    case Kind::integer  : return &int_descriptor;
    case Kind::character: return &char_descriptor;
    case Kind::boolean  : return &bool_descriptor;
    case Kind::array    : return static_cast<TypeData*>(cell_.descriptor());
    default             : return nullptr;
    }
  }

  auto points() const { return cell_.points(); }

  auto utf8() const -> std::string;

  auto utf8(std::span<char> buffer, std::string& overflow) const -> std::string_view;

  auto hint() const { return cell_.name_hint(); }

  auto remember(std::uint32_t slot) const -> void { cell_.remember_name(slot); }

  auto numbers() const -> bool { return cell_.is_array() && cell_.element_kind() == Kind::real; }

  auto shares(ScriptValue const& other) const -> bool { return cell_.shares(other.cell_); }

  auto unique() -> void { cell_.detach(); }
};

static_assert(sizeof(ScriptValue) == 8);
using DirectValueFn = bool (*)(void*, ScriptValue const*, double&);

class CompiledScript;
class VirtualMachine;

using callback = ScriptValue (*)(VirtualMachine* machine, int argc, ScriptValue const* argv);

[[nodiscard]] auto evaluate_numeric(NumericBinding id, double x, double y = 0.) noexcept -> double;
auto               to_wide(std::string const& text) -> std::wstring;
[[nodiscard]] auto common_key(std::wstring_view name) -> std::string;
[[nodiscard]] auto common_name(std::string_view key) -> std::wstring;
auto               to_mbcs(std::wstring const& text) -> std::string;

using ObjectLeafFn = double (*)(NumericBinding, void*, double const*, world::SlotGuard*, unsigned);
enum class VmPhase : std::uint8_t { bytecode, cache };

// Process-lifetime, noncapturing hooks. Absent hooks leave the unobserved specialization intact.
struct VmObserver {
  bool                    (*order_active)() noexcept {};
  void                    (*order_mark_task)(std::size_t, std::size_t) noexcept {};
  bool                    (*profiling_active)() noexcept {};
  bool                    (*detail_enabled)() noexcept {};
  std::uint8_t            (*enter_phase)(VmPhase) noexcept {};
  void                    (*leave_phase)(std::uint8_t) noexcept {};
  void                    (*startup)(bool) noexcept {};
  std::array<double, 16>* (*cache_times)(bool) noexcept {};
  void                    (*record_compile_stats)(Program const&, bool) noexcept {};
  void                    (*record_native)(Counters) noexcept {};
  void*                   context{};
  void*                   (*current_context)() noexcept {};
  bool                    (*op_enabled)(void*) noexcept {};
  unsigned                (*binding_id)(std::string const&){};
  std::uint8_t            (*begin_binding)(void*) noexcept {};
  void                    (*end_binding)(void*, unsigned, std::uint8_t) noexcept {};
  std::int64_t            (*begin_dispatch)(void*) noexcept {};
  void                    (*end_dispatch)(void*, unsigned, std::int64_t) noexcept {};
  void                    (*native_step)(void*, unsigned) noexcept {};
  void                    (*native_hit)(void*, unsigned) noexcept {};

  [[nodiscard]] auto ordered() const noexcept -> bool { return order_active && (*order_active)() && order_mark_task; }

  [[nodiscard]] auto profiling() const noexcept -> bool { return profiling_active && (*profiling_active)(); }

  [[nodiscard]] auto detail() const noexcept -> bool { return detail_enabled && (*detail_enabled)(); }

  auto times(bool workers = false) const noexcept -> std::array<double, 16>* {
    return cache_times ? (*cache_times)(workers) : nullptr;
  }
};

struct VmRuntimeHooks {
  ObjectLeafFn object_leaf{};

 private:
  VmObserver const* telemetry{};

 public:
  // Only static observers can be installed. Each hook reads the caller's thread-local state.
  template<VmObserver const& Events>
  [[nodiscard]] static constexpr auto observing(ObjectLeafFn leaf) noexcept -> VmRuntimeHooks {
    VmRuntimeHooks hooks;
    hooks.object_leaf = leaf;
    hooks.telemetry   = &Events;
    return hooks;
  }

  [[nodiscard]] auto observer() const noexcept -> VmObserver const& {
    static VmObserver const disabled{};
    return telemetry ? *telemetry : disabled;
  }
};

struct LiteralBinding {
  callback fn;
  int      number;
};

// A leaf may mutate engine state but cannot suspend or enter another script.
struct Leaf {};

struct NativeFunction {
  std::string_view name{};
  callback         func{};
  unsigned         arguments{};
  NumericBinding   numeric{};
  bool             literal{}, leaf{};
  Kind             return_kind{Kind::empty};
  DirectNumericFn  direct{};
  DirectValueFn    direct_values{};
  Effects          effects{Effects::unknown()};
  int              number{};
  bool             variadic{}, integral_result{}, scalar_overload{}, direct_vm{}, integral_input{};

  DialectMask dialects{std::to_underlying(Dialect::core)};
  constexpr NativeFunction() = default;

  constexpr NativeFunction(std::string_view key, callback fn, unsigned count, NumericBinding id = {}):
    name(key),
    func(fn),
    arguments(count),
    numeric(id),
    leaf(id != NumericBinding::none && id != NumericBinding::shot_a1),
    effects(api_effects(key, leaf, id)) {}

  constexpr NativeFunction(std::string_view key, callback fn, unsigned count, Leaf):
    name(key), func(fn), arguments(count), leaf(true), effects(api_effects(key, true, {})) {}

  constexpr NativeFunction(std::string_view key, LiteralBinding binding, unsigned count):
    name(key), func(binding.fn), arguments(count), literal(true), number(binding.number) {}
};

class TypeRegistry {
 public:
  TypeRegistry();

  auto get_int_type() -> TypeData* { return &int_descriptor; }

  auto get_real_type() -> TypeData* { return real_type; }

  auto get_char_type() -> TypeData* { return char_type; }

  auto get_boolean_type() -> TypeData* { return boolean_type; }

  auto get_string_type() -> TypeData* { return string_type; }

  auto get_array_type(TypeData* element) -> TypeData*;

 private:
  TypeRegistry(TypeRegistry const&)                    = delete;
  auto operator=(TypeRegistry const&) -> TypeRegistry& = delete;

  std::unordered_map<TypeData*, TypeData*> arrays_;
  std::mutex                               types_lock_;
  std::list<TypeData>                      types;
  TypeData*                                real_type;
  TypeData*                                char_type;
  TypeData*                                boolean_type;
  TypeData*                                string_type;
  TypeData *                               reals_, *booleans_, *strings_;
};

// Parse an individual source unit without executing or linking host APIs.
// Unresolved names may be defined in other include units in the same package.
struct SourceAudit {
  std::set<std::string> declarations, calls, reads, writes;
  std::wstring          error;
  int                   line{};
  bool                  lexical{};
  std::uint32_t         offset{};
};

[[nodiscard]] auto audit_source(std::span<char const> source, DialectProfile profile) -> SourceAudit;

struct EventArm {
  int           code{};
  std::uint32_t entry_pc{}, const_literal{~0u};
  bool          may_yield{}, spawns_task{};
};

struct EventRouter {
  static constexpr unsigned                          system_event_limit = 2048;
  std::array<std::uint64_t, system_event_limit / 64> system_mask{};
  std::vector<EventArm>                              arms;
  std::optional<EventArm>                            others;
  bool                                               enabled{}, dynamic_fallback{}, woo_sender{};

  [[nodiscard]] auto find(int code) const noexcept -> EventArm const* {
    auto const key = static_cast<unsigned>(code);
    if (key >= system_event_limit || ((system_mask[key / 64] >> (key % 64)) & 1u)) {
      auto it = ranges::lower_bound(arms, code, {}, &EventArm::code);
      if (it != arms.end() && it->code == code) return &*it;
    }
    return others ? &*others : nullptr;
  }
};

enum class EventOp : std::uint8_t { none, type, argument, count, result, notify };

// Owned by the installation, shared by its loading workers. Published
// registries keep stable addresses until all those workers have joined.
struct ParserPool {
  struct State;

  struct Delete {
    auto operator()(State*) const noexcept -> void;
  };

  std::mutex                     gate;
  std::unique_ptr<State, Delete> state;
};

class CompiledScript {
 public:
  CompiledScript();
  ~CompiledScript();
  [[nodiscard]] auto compile(
    TypeRegistry&                   registry,
    std::span<char const>           source,
    std::span<NativeFunction const> functions,
    Cache                           cache   = {},
    DialectProfile                  dialect = {}
  ) -> bool;

  [[nodiscard]] auto error() const noexcept -> bool { return error_; }

  [[nodiscard]] auto error_message() const noexcept -> std::wstring const& { return error_message_; }

  [[nodiscard]] auto error_line() const noexcept -> int { return error_line_; }

  // Byte offset in the expanded source, including its encoding marker.
  [[nodiscard]] auto error_offset() const noexcept -> std::uint32_t { return error_offset_; }

  [[nodiscard]] auto need_source() const noexcept -> bool { return need_source_; }

  [[nodiscard]] auto accepts_wildcard_events() const noexcept -> bool {
    return router_.dynamic_fallback || router_.others.has_value();
  }

  [[nodiscard]] auto handles_event(int type) const noexcept -> bool {
    if (accepts_wildcard_events()) return true;
    auto const key = static_cast<unsigned>(type);
    if (key < EventRouter::system_event_limit) return (router_.system_mask[key / 64] >> (key % 64)) & 1u;
    return router_.find(type) != nullptr;
  }

  [[nodiscard]] auto subscribed_events() const noexcept -> EventRouter const& { return router_; }

  [[nodiscard]] auto bytecode() const noexcept -> Program const& { return program; }

  [[nodiscard]] auto dialect_profile() const noexcept -> DialectProfile const& { return dialect_; }

  void* data{};

  auto get_error() -> bool { return error_; }

  auto get_error_message() -> std::wstring& { return error_message_; }

  auto get_error_line() -> int { return error_line_; }

  auto get_type_manager() -> TypeRegistry* { return type_manager; }

  auto get_int_type() -> TypeData* { return &int_descriptor; }

  auto get_real_type() -> TypeData* { return type_manager->get_real_type(); }

  auto get_char_type() -> TypeData* { return type_manager->get_char_type(); }

  auto get_boolean_type() -> TypeData* { return type_manager->get_boolean_type(); }

  auto get_array_type(TypeData* element) -> TypeData* { return type_manager->get_array_type(element); }

  auto get_string_type() -> TypeData* { return type_manager->get_string_type(); }

 private:
  CompiledScript(CompiledScript const&)                    = delete;
  auto operator=(CompiledScript const&) -> CompiledScript& = delete;

  bool          error_{};
  std::wstring  error_message_;
  int           error_line_{};
  std::uint32_t error_offset_{};

  TypeRegistry* type_manager{};

  using command_kind = Op;
  using enum Op;

 public:
  struct Block;

 private:
  struct Code {
    command_kind command{};
    int          line{};
    ScriptValue  data;
    Block*       sub{};
    int          operand{};
    unsigned     arg{};

    Code() = default;

    Code(int the_line, command_kind the_command): command(the_command), line(the_line) {}

    struct VariableAddress {
      int      depth{};
      unsigned slot{};
    };

    Code(int the_line, command_kind the_command, VariableAddress address):
      command(the_command), line(the_line), operand(address.depth), arg(address.slot) {}

    Code(int the_line, command_kind the_command, Block* the_sub, unsigned the_arguments):
      command(the_command), line(the_line), sub(the_sub), arg(the_arguments) {}

    Code(int the_line, command_kind the_command, int the_ip): command(the_command), line(the_line), operand(the_ip) {}

    Code(int the_line, command_kind the_command, ScriptValue const& the_data):
      command(the_command), line(the_line), data(the_data) {}
  };

  enum BlockKind : std::uint8_t { bk_normal, bk_loop, bk_sub, bk_function, bk_microthread };

  using codes_t = std::vector<Code>;

 public:
  struct Block {
    unsigned                     level;
    Block*                       lexical_parent{};
    int                          arguments;
    std::string                  name;
    callback                     func;
    unsigned                     binding_id{};
    bool                         external_binding{}, leaf{}, variadic{}, scalar_overload{}, direct_vm{};
    Effects                      effects{};
    NumericBinding               numeric{};
    Kind                         return_kind{Kind::empty};
    DirectNumericFn              direct{};
    DirectValueFn                direct_values{};
    bool                         literal{};
    int                          number{};
    codes_t                      codes;
    unsigned                     id{};
    std::uint16_t                local_slots{};
    bool                         fast{}, borrowed{}, scalar_task{}, woo_broadcast{};
    EventOp                      event_op{};
    std::span<Instruction const> body;
    BlockKind                    kind;

    Block(int the_level, BlockKind the_kind):
      level(static_cast<unsigned>(the_level)), arguments(0), name(), func(nullptr), codes(), kind(the_kind) {}
  };

 private:
  EventRouter router_;
  auto        route_events() -> void;
  Program     program;
  Native      native;

 public:
  // The owner outlives every loader using this installation.
  class Installation {
    friend class CompiledScript;
    static inline Installation* active_{};
    Runtime&                    runtime_;
    ParserPool                  parser_{};
    VmRuntimeHooks              hooks_;
    Installation*               previous_;

   public:
    explicit Installation(Runtime& runtime, VmRuntimeHooks const& hooks = {}):
      runtime_(runtime), hooks_(hooks), previous_(std::exchange(active_, this)) {}

    Installation(Installation const&)                    = delete;
    auto operator=(Installation const&) -> Installation& = delete;

    ~Installation() { active_ = previous_; }
  };

  static auto random_counts() noexcept -> RandomCounts* {
    return Installation::active_ ? &Installation::active_->runtime_.draws : nullptr;
  }

  static auto script_sequence() noexcept -> std::atomic<std::int64_t>* {
    return Installation::active_ ? &Installation::active_->runtime_.script_id : nullptr;
  }

  static auto directory() noexcept -> std::wstring_view {
    return Installation::active_ ? std::wstring_view(Installation::active_->runtime_.directory) : std::wstring_view{};
  }

  Jit         jit{};
  static auto prime_cache() -> void;

  auto native_stats() const { return native.stats(); }

 protected:
  explicit CompiledScript(VmRuntimeHooks const& hooks): hooks_(hooks) {}

 private:
  VmRuntimeHooks hooks_;
  DialectProfile dialect_;
  bool           need_source_{};
  auto           parse(std::span<char const> source, std::span<NativeFunction const> functions, bool cached) -> void;
  auto           build(std::span<char const> source, std::span<NativeFunction const> functions, Cache cache) -> void;
  std::vector<Block*>                        targets;
  // Built on the loading thread before publication. Never write another thread's Profile.
  std::vector<unsigned>                      leaf_ids;
  std::vector<ScriptValue>                   constants;
  auto                                       lower() -> void;
  auto                                       link(bool cached) -> void;
  std::vector<Block>                         restored;  // IR supplies the exact capacity before any pointers escape.
  std::deque<Block>                          blocks;    // Appending a block preserves earlier addresses.
  Block*                                     main_block{};
  std::map<std::string, Block*, std::less<>> events;

  auto new_block(int level, BlockKind kind) -> Block* {
    if (restored.capacity()) return &restored.emplace_back(level, kind);
    return &blocks.emplace_back(level, kind);
  }

  friend class Parser;
  friend class VirtualMachine;
  friend struct RegionCall;
  friend struct NativeCalls;
};

class VirtualMachine {
 public:
  VirtualMachine(CompiledScript* the_engine);
  ~VirtualMachine();

  void* data{};

  auto        run() -> void;
  auto        call(std::string_view event_name, CompiledScript::Block* event = nullptr) -> void;
  ScriptValue coordinates;

  auto listens() const noexcept -> bool { return listener_ != nullptr; }

  [[nodiscard]] auto handles_event(int code) const noexcept -> bool {
    return engine->handles_event(code) || (subscribed_events().woo_sender && woo_broadcast());
  }

  [[nodiscard]] auto accepts_wildcard_events() const noexcept -> bool {
    return engine->accepts_wildcard_events() || subscribed_events().woo_sender;
  }

  [[nodiscard]] auto subscribed_events() const noexcept -> EventRouter const& { return engine->subscribed_events(); }

  [[nodiscard]] auto ordered() const noexcept -> bool { return engine->hooks_.observer().ordered(); }

  auto bind_events(world::Events<ScriptValue>& events, ScriptValue& result) noexcept -> void {
    events_ = &events;
    result_ = &result;
  }

  auto notify_event(int type, ScriptValue& result) -> bool;

  [[nodiscard]] auto synchronous_event() const noexcept -> bool { return synchronous_ != nullptr; }

  auto notify() -> void {
    if (listener_) call({}, listener_);
  }

  auto data_pc() -> std::size_t {
    if (native_pc_ != ~0u) return native_pc_;
    auto* frame = active_frame();
    return static_cast<std::size_t>(frame->sub->body.data() + frame->ip - engine->program.code.data());
  }

  auto& data_sites() { return sites_.at(data_pc()); }

  auto& data_field_site() { return sites_.field_at(data_pc()); }

  auto resume() -> void;

  auto stop() -> void {
    finished = true;
    stopped  = true;
  }

  auto get_stopped() -> bool { return stopped; }

  auto get_resuming() -> bool { return resuming; }

  auto get_error() -> bool { return error; }

  auto get_error_message() -> std::wstring& { return error_message; }

  auto get_error_line() -> int { return error_line; }

  auto raise_error(std::wstring const& message) -> void {
    error         = true;
    error_message = message;
    finished      = true;
  }

  auto terminate(std::wstring const& message) -> void {
    termination_requested = true;
    error                 = true;
    error_message         = message;
    finished              = true;
  }

  auto get_engine() -> CompiledScript* { return engine; }

  auto has_event(std::string_view event_name) -> bool;

  auto get_current_line() -> int;
  auto get_directory_line() -> int;

  auto collect_preview(PreviewQuery& query) const noexcept -> void;

  [[nodiscard]] auto preview_program(std::optional<PreviewProgram::Write> target = {}) const noexcept
    -> std::optional<PreviewProgram> {
    PreviewQuery query{.target = target};
    collect_preview(query);
    return query.unique();
  }

  auto get_thread_count() -> int { return static_cast<int>(threads.size()); }

 private:
  VirtualMachine()                                         = delete;
  VirtualMachine(VirtualMachine const&)                    = delete;
  auto operator=(VirtualMachine const&) -> VirtualMachine& = delete;

  CompiledScript*                         engine;
  CompiledScript::Block*                  listener_{};
  ::engine::world::CallSites<ScriptValue> sites_;
  friend struct NativeCalls;
  std::uint32_t native_pc_{~0u};

  bool         error;
  std::wstring error_message;
  int          error_line{};

  bool termination_requested;

  using variables_t = Slots<ScriptValue>;
  using stack_t     = variables_t;
  using environment = FlatTask<ScriptValue, CompiledScript::Block>;
  FramePool<environment> arena;

  // A logical lvalue survives COW detachment but not a whole-slot assignment.
  struct PendingWrite {
    environment* frame{};
    environment* owner{};
    unsigned     slot{};
    bool         rebound{};
  };

  std::vector<PendingWrite>   writes_;
  world::Events<ScriptValue>* events_{};
  ScriptValue*                result_{};
  environment*                synchronous_{};

  auto active_frame() -> environment* { return synchronous_ ? synchronous_ : threads[current_thread_index]; }

  auto event_value(EventOp op, ScriptValue const* args) -> ScriptValue;
  auto interrupt(CompiledScript::Block* event, unsigned pc) -> void;
  auto woo_broadcast() const noexcept -> bool;
  auto run_sync(unsigned pc) -> void;

 public:
  using RetiredFrames = FramePool<environment>::Retired;
  // Only the window thread owns a post-present budget. Loading and
  // headless machines tear down synchronously on their owning threads.
  static inline thread_local RetiredFrames* retirement{};

 private:
  struct CallFrame {
    environment* entry{};
    unsigned     caller{};
  };

  std::vector<CallFrame> call_frames_;
  auto                   release_frame(environment* frame) -> void;
  environment*           first_using_environment{};
  auto                   new_environment(environment* parent, CompiledScript::Block* b) -> environment*;

  using threads_t = TaskQueue<environment>;

  threads_t threads;
  unsigned  current_thread_index{};
  bool      finished{};
  bool      stopped = false;
  bool      resuming{};

  auto yield() -> void {
    current_thread_index = current_thread_index ? current_thread_index - 1 : static_cast<unsigned>(threads.size() - 1);
  }

  auto advance(bool profiling, environment* suspended_scope = nullptr, environment* sync_entry = nullptr) -> void;
};

using Block = CompiledScript::Block;
}  // namespace engine::script

namespace engine::script {
auto builtins() noexcept -> std::span<NativeFunction const>;
auto zlabel_builtins() noexcept -> std::span<NativeFunction const>;
auto typed_builtins() noexcept -> std::span<NativeFunction const>;
}  // namespace engine::script
