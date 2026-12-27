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
inline TypeData int_descriptor(TypeData::tk_int);
inline TypeData real_descriptor(TypeData::tk_real);
inline TypeData char_descriptor(TypeData::tk_char);
inline TypeData bool_descriptor(TypeData::tk_boolean);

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

  void publish() const noexcept { cell_.publish(); }

  friend struct NativeCalls;

  auto pair(TypeData* type, double x, double y) -> ScriptValue { return ScriptValue(cell_.pair(type, x, y)); }

  static ScriptValue numbers(TypeData* type, std::span<double const> data) {
    return ScriptValue(Cell::numbers(type, data));
  }

  static ScriptValue integer(std::int64_t x) { return ScriptValue(Cell{x}); }
  bool is_integer() const noexcept { return cell_.is_integer(); }
  std::int64_t as_int() const;

  ScriptValue(TypeData*, double x): cell_(x) {}

  template<std::same_as<bool> Bool>
  ScriptValue(TypeData*, Bool x): cell_(x) {}

  ScriptValue(TypeData*, wchar_t const*) = delete;

  ScriptValue(TypeData*, char32_t x): cell_(x) {}

  ScriptValue(TypeData*, wchar_t x): cell_(static_cast<char32_t>(x)) {}

  ScriptValue(TypeData* t, std::wstring const& v);

  ScriptValue(TypeData* type, std::string_view v): cell_(Cell::string_utf8(type, v)) {}

  bool has_data() const { return cell_.kind() != Kind::empty; }

  bool owns_array() const { return cell_.is_array(); }

  bool is_heap() const { return cell_.is_heap(); }

  void clear() noexcept { cell_.clear(); }

  bool numeric() const { return cell_.is_real(); }

  double number() const { return cell_.real(); }

  void set(TypeData*, double x) { cell_ = Cell(x); }

  void set(TypeData*, bool x) { cell_ = Cell(x); }

  void append(TypeData* t, ScriptValue const& x) { cell_.append(t, x.cell_); }

  void concatenate(ScriptValue const& x) { cell_.concat(x.cell_); }

  auto as_real(bool typed = false) const -> double {
    if (numeric()) return number();
    if (is_integer()) return static_cast<double>(cell_.integer());
    return cell_.is_array() ? array_number(typed) : static_cast<double>(cell_.scalar());
  }

  auto array_number(bool typed) const -> double;
  char32_t as_char() const;

  bool as_boolean() const {
    if (numeric()) return number() != 0.;
    if (is_integer()) return cell_.integer() != 0;
    return cell_.is_array() ? cell_.size() != 0 : cell_.scalar() != 0;
  }

  std::wstring as_string() const;

  unsigned length_as_array() const { return static_cast<unsigned>(cell_.size()); }

  ScriptValue index_as_array(unsigned i) const { return ScriptValue(cell_.at(i)); }

  void write_index(unsigned i, ScriptValue const& x) { cell_.replace(i, x.cell_); }

  TypeData* get_type() const {
    if (numeric()) return &real_descriptor;
    switch (cell_.kind()) {
    case Kind::integer: return &int_descriptor;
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

  void remember(std::uint32_t slot) const { cell_.remember_name(slot); }

  bool numbers() const { return cell_.is_array() && cell_.element_kind() == Kind::real; }

  bool shares(ScriptValue const& other) const { return cell_.shares(other.cell_); }

  void unique() { cell_.detach(); }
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
// Sixteen function pointers replace sixteen optional owning wrappers (no allocation claimed).
// Round 3 P-core baseline, d38801c vs d04fb82 including this change: DLW run CIs cross zero.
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
  std::uint8_t            (*begin_binding)() noexcept {};
  void                    (*end_binding)(std::string const*, std::uint8_t) noexcept {};
  std::int64_t            (*begin_dispatch)() noexcept {};
  void                    (*end_dispatch)(unsigned, std::int64_t) noexcept {};
  void                    (*native_step)(unsigned) noexcept {};
  void                    (*native_hit)(unsigned) noexcept {};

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
  bool             variadic{}, integral_result{}, scalar_overload{}, direct_vm{};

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

  TypeData* get_int_type() { return &int_descriptor; }

  TypeData* get_real_type() { return real_type; }

  TypeData* get_char_type() { return char_type; }

  TypeData* get_boolean_type() { return boolean_type; }

  TypeData* get_string_type() { return string_type; }

  TypeData* get_array_type(TypeData* element);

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
  std::wstring error;
  int line{};
  bool lexical{};
};

[[nodiscard]] auto audit_source(std::span<char const> source, DialectProfile profile) -> SourceAudit;

struct EventArm {
  int           code{};
  std::uint32_t entry_pc{}, const_literal{~0u};
  bool          may_yield{}, spawns_task{};
};

struct EventRouter {
  static constexpr unsigned system_event_limit = 2048;
  std::array<std::uint64_t, system_event_limit / 64> system_mask{};
  std::vector<EventArm> arms;
  std::optional<EventArm> others;
  bool enabled{}, dynamic_fallback{};

  [[nodiscard]] auto find(int code) const noexcept -> EventArm const* {
    auto const key = static_cast<unsigned>(code);
    if (key >= system_event_limit || ((system_mask[key / 64] >> (key % 64)) & 1u)) {
      auto it = std::ranges::lower_bound(arms, code, {}, &EventArm::code);
      if (it != arms.end() && it->code == code) return &*it;
    }
    return others ? &*others : nullptr;
  }
};

enum class EventOp : std::uint8_t { none, type, argument, count, result, notify };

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

  [[nodiscard]] auto need_source() const noexcept -> bool { return need_source_; }

  [[nodiscard]] bool accepts_wildcard_events() const noexcept { return router_.dynamic_fallback || router_.others.has_value(); }
  [[nodiscard]] bool handles_event(int type) const noexcept {
    if (accepts_wildcard_events()) return true;
    auto const key = static_cast<unsigned>(type);
    if (key < EventRouter::system_event_limit) return (router_.system_mask[key / 64] >> (key % 64)) & 1u;
    return router_.find(type) != nullptr;
  }
  [[nodiscard]] auto subscribed_events() const noexcept -> EventRouter const& { return router_; }

  [[nodiscard]] auto bytecode() const noexcept -> Program const& { return program; }

  [[nodiscard]] auto dialect_profile() const noexcept -> DialectProfile const& { return dialect_; }

  void* data{};

  bool get_error() { return error_; }

  std::wstring& get_error_message() { return error_message_; }

  int get_error_line() { return error_line_; }

  TypeRegistry* get_type_manager() { return type_manager; }

  TypeData* get_int_type() { return &int_descriptor; }

  TypeData* get_real_type() { return type_manager->get_real_type(); }

  TypeData* get_char_type() { return type_manager->get_char_type(); }

  TypeData* get_boolean_type() { return type_manager->get_boolean_type(); }

  TypeData* get_array_type(TypeData* element) { return type_manager->get_array_type(element); }

  TypeData* get_string_type() { return type_manager->get_string_type(); }

 private:
  CompiledScript(CompiledScript const&)                    = delete;
  auto operator=(CompiledScript const&) -> CompiledScript& = delete;

  bool         error_{};
  std::wstring error_message_;
  int          error_line_{};

  TypeRegistry* type_manager{};

  using command_kind = Op;
  using enum Op;

 public:
  struct block;
  using Block = block;

 private:
  struct code {
    command_kind command;
    int          line;
    ScriptValue  data;

    union {
      struct {
        int      level;
        unsigned variable;
      };

      struct {
        block*   sub;
        unsigned arguments;
      };

      struct {
        int ip;
      };
    };

    code() = default;

    code(int the_line, command_kind the_command): command(the_command), line(the_line) {}

    struct VariableAddress {
      int      depth{};
      unsigned slot{};
    };

    code(int the_line, command_kind the_command, VariableAddress address):
      command(the_command), line(the_line), level(address.depth), variable(address.slot) {}

    code(int the_line, command_kind the_command, block* the_sub, unsigned the_arguments):
      command(the_command), line(the_line), sub(the_sub), arguments(the_arguments) {}

    code(int the_line, command_kind the_command, int the_ip): command(the_command), line(the_line), ip(the_ip) {}

    code(int the_line, command_kind the_command, ScriptValue const& the_data):
      command(the_command), line(the_line), data(the_data) {}
  };

  enum block_kind : std::uint8_t { bk_normal, bk_loop, bk_sub, bk_function, bk_microthread };

  using codes_t = std::vector<code>;

 public:
  struct block {
    unsigned                     level;
    block*                       lexical_parent{};
    int                          arguments;
    std::string                  name;
    callback                     func;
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
    block_kind                   kind;

    block(int the_level, block_kind the_kind):
      level(the_level), arguments(0), name(), func(nullptr), codes(), kind(the_kind) {}
  };

 private:
  EventRouter router_;
  void route_events();
  Program program;
  Native  native;

 public:
  // The owner outlives every loader using this installation.
  class Installation {
    friend class CompiledScript;
    static inline Installation* active_{};
    Runtime&                    runtime_;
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
  std::vector<block*>                        targets;
  // Built on the loading thread before publication. Never write another thread's Profile.
  std::vector<std::string>                   leaf_names;
  std::vector<ScriptValue>                   constants;
  void                                       lower();
  void                                       link(bool cached);
  std::vector<block>                         restored;  // IR supplies the exact capacity before any pointers escape.
  std::deque<block>                          blocks;    // Appending a block preserves earlier addresses.
  block*                                     main_block{};
  std::map<std::string, block*, std::less<>> events;

  block* new_block(int level, block_kind kind) {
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

  void        run();
  void        call(std::string_view event_name, CompiledScript::block* event = nullptr);
  ScriptValue coordinates_;

  bool listens() const noexcept { return listener_ != nullptr; }

  [[nodiscard]] bool handles_event(int code) const noexcept { return engine->handles_event(code); }
  [[nodiscard]] bool accepts_wildcard_events() const noexcept { return engine->accepts_wildcard_events(); }
  [[nodiscard]] auto subscribed_events() const noexcept -> EventRouter const& { return engine->subscribed_events(); }
  [[nodiscard]] bool ordered() const noexcept { return engine->hooks_.observer().ordered(); }
  void bind_events(world::Events<ScriptValue>& events, ScriptValue& result) noexcept {
    events_ = &events;
    result_ = &result;
  }
  bool notify_event(int type, ScriptValue& result);
  [[nodiscard]] bool synchronous_event() const noexcept { return synchronous_ != nullptr; }

  void notify() {
    if (listener_) call({}, listener_);
  }

  auto data_pc() -> std::size_t {
    if (native_pc_ != ~0u) return native_pc_;
    auto* frame = active_frame();
    return static_cast<std::size_t>(frame->sub->body.data() + frame->ip - engine->program.code.data());
  }

  auto& data_sites() { return sites_.at(data_pc()); }

  auto& data_field_site() { return sites_.field_at(data_pc()); }

  void resume();

  void stop() {
    finished = true;
    stopped  = true;
  }

  bool get_stopped() { return stopped; }

  bool get_resuming() { return resuming; }

  bool get_error() { return error; }

  std::wstring& get_error_message() { return error_message; }

  int get_error_line() { return error_line; }

  void raise_error(std::wstring const& message) {
    error         = true;
    error_message = message;
    finished      = true;
  }

  void terminate(std::wstring const& message) {
    b_terminate   = true;
    error         = true;
    error_message = message;
    finished      = true;
  }

  CompiledScript* get_engine() { return engine; }

  bool has_event(std::string_view event_name);

  int get_current_line();
  int get_directory_line();

  int get_thread_count() { return static_cast<int>(threads.size()); }

 private:
  VirtualMachine()                                         = delete;
  VirtualMachine(VirtualMachine const&)                    = delete;
  auto operator=(VirtualMachine const&) -> VirtualMachine& = delete;

  CompiledScript*                         engine;
  CompiledScript::block*                  listener_{};
  ::engine::world::CallSites<ScriptValue> sites_;
  friend struct NativeCalls;
  std::uint32_t native_pc_{~0u};

  bool         error;
  std::wstring error_message;
  int          error_line{};

  bool b_terminate;

  using variables_t = Slots<ScriptValue>;
  using stack_t     = variables_t;
  using environment = FlatTask<ScriptValue, CompiledScript::block>;
  FramePool<environment> arena;
  // A logical lvalue survives COW detachment but not a whole-slot assignment.
  struct PendingWrite {
    environment* frame{};
    environment* owner{};
    unsigned slot{};
    bool rebound{};
  };
  std::vector<PendingWrite> writes_;
  world::Events<ScriptValue>* events_{};
  ScriptValue* result_{};
  environment* synchronous_{};
  auto active_frame() -> environment* { return synchronous_ ? synchronous_ : threads[current_thread_index]; }
  auto event_value(EventOp op, ScriptValue const* args) -> ScriptValue;
  void interrupt(CompiledScript::block* event, unsigned pc);
  bool woo_broadcast();
  void run_sync(unsigned pc);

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
  void release_frame(environment* frame);
  environment*              first_using_environment{};
  environment*              new_environment(environment* parent, CompiledScript::block* b);

  using threads_t = TaskQueue<environment>;

  threads_t threads;
  unsigned  current_thread_index{};
  bool      finished{};
  bool      stopped = false;
  bool      resuming{};

  void yield() {
    current_thread_index = current_thread_index ? current_thread_index - 1 : static_cast<unsigned>(threads.size() - 1);
  }

  void advance(bool profiling, environment* suspended_scope = nullptr, environment* sync_entry = nullptr);
};

using Block = CompiledScript::Block;
}  // namespace engine::script

namespace engine::script {
auto builtins() noexcept -> std::span<NativeFunction const>;
auto zlabel_builtins() noexcept -> std::span<NativeFunction const>;
auto typed_builtins() noexcept -> std::span<NativeFunction const>;
}  // namespace engine::script
