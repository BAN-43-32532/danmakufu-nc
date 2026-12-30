export module dnc.engine.script.client;
import std;
import dnc.engine.script.bind;
import dnc.engine.core.directory;
import dnc.engine.asset.unicode;
import dnc.engine.script;
import dnc.engine.script.vm;
import dnc.engine.script.host;
import dnc.engine.core.callback;
import dnc.engine.script.dialect;
import dnc.engine.core.record;
import dnc.engine.sim.world;
import dnc.engine.session.vfs_host;
import dnc.engine.script.native;
import dnc.engine.core.type;
import dnc.engine.core.runtime;

namespace ranges = std::ranges;
namespace views  = std::views;
namespace meta   = std::meta;

// --- merged from engine/script/adapter.cppm ---

export namespace engine::script {
// Script strings may contain embedded NULs, unlike native paths.
[[nodiscard]] inline auto to_script_text(std::string_view value) -> std::wstring {
  return text::from_utf8(value).value_or(std::wstring{});
}

[[nodiscard]] inline auto from_script_text(std::wstring_view value) -> std::string {
  return text::to_utf8(value).value_or(std::string{});
}

template<class T>
[[nodiscard]] constexpr auto number(double v) noexcept -> T {
  if constexpr (std::same_as<T, bool>) return v != 0;
  else if constexpr (std::is_arithmetic_v<T>) {
    if (
      !std::isfinite(v)
      || v < static_cast<long double>(std::numeric_limits<T>::lowest())
      || v > static_cast<long double>(std::numeric_limits<T>::max())
    )
      return {};
  }
  return static_cast<T>(v);
}

inline auto dx_constant_callback(VirtualMachine* vm, int value, ScriptValue const*) -> ScriptValue {
  return ScriptValue(vm->get_engine()->get_real_type(), static_cast<double>(value));
}

template<int Number>
constexpr auto dx_constant(std::string_view name) -> NativeFunction {
  return {
    name, LiteralBinding{dx_constant_callback, Number},
     0
  };
}

template<class... Args>
struct Parameters {};

struct ScriptString {
  ScriptValue cell;
};

struct DxAdapter {
  [[nodiscard]] static auto has_objects(auto& host) noexcept -> bool { return host.obj_manager_ != nullptr; }

  static constexpr unsigned max_direct_args = ::engine::script::max_direct_args;
  using Entry                               = NativeFunction;
  using Kind                                = ::engine::script::Kind;

  template<class T>
  static constexpr bool scalar = std::is_same_v<T, double>
                              || std::is_same_v<T, float>
                              || std::is_same_v<T, int>
                              || std::is_same_v<T, unsigned>
                              || std::is_same_v<T, std::int64_t>
                              || std::is_same_v<T, std::uint64_t>
                              || std::is_same_v<T, bool>;

  template<class T>
  static consteval auto kind() -> Kind {
    if constexpr (std::is_same_v<T, bool>) return Kind::boolean;
    else if constexpr (scalar<T>) return Kind::real;
    else if constexpr (std::is_void_v<T> || std::is_same_v<T, ScriptValue>) return Kind::empty;
    else return Kind::array;
  }

  template<class T>
  static auto decode(ScriptValue const& arg, bool typed = false) -> decltype(auto) {
    if constexpr (std::is_same_v<T, ScriptValue const&>) return (arg);
    else if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::wstring>) return arg.as_string();
    else if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::string>) return arg.utf8();
    else if constexpr (std::is_same_v<T, bool>) return arg.as_boolean();
    else {
      static_assert(scalar<T>);
      if constexpr (std::integral<T>)
        if (typed || arg.is_integer()) return static_cast<T>(arg.as_int());
      if constexpr (std::floating_point<T>)
        if (typed || std::same_as<T, double>) return static_cast<T>(arg.as_real(typed));
      return number<T>(arg.as_real(typed));
    }
  }

  template<class Host, class T>
  static auto encode(VirtualMachine& vm, T result) -> ScriptValue {
    if constexpr (std::is_same_v<T, ScriptString>) return std::move(result.cell);
    else if constexpr (std::is_same_v<T, ScriptValue>) return result;
    else if constexpr (std::is_same_v<T, bool>) return ScriptValue(vm.get_engine()->get_boolean_type(), result);
    else if constexpr (scalar<T>) {
      if constexpr (std::integral<T>)
        if (vm.get_engine()->dialect_profile().semantics.typed_int64)
          return ScriptValue::integer(static_cast<std::int64_t>(result));
      return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(result));
    } else if constexpr (std::is_same_v<T, std::wstring>)
      return ScriptValue(vm.get_engine()->get_string_type(), result);
    else if constexpr (std::is_same_v<T, std::string>) return ScriptValue(vm.get_engine()->get_string_type(), result);
    else if constexpr (std::is_same_v<T, std::vector<std::string>>) {
      auto strings = result | views::transform(to_script_text) | ranges::to<std::vector>();
      return static_cast<Host*>(vm.data)->create_string_array_value(strings);
    } else if constexpr (std::is_same_v<T, std::vector<int>>)
      return static_cast<Host*>(vm.data)->create_integer_array(result);
    else if constexpr (std::is_same_v<T, std::vector<double>>)
      return static_cast<Host*>(vm.data)->create_real_array_value(result);
    else if constexpr (std::is_same_v<T, std::vector<ScriptValue>>)
      return static_cast<Host*>(vm.data)->create_value_array_value(result);
    else return static_cast<Host*>(vm.data)->create_string_array_value(result);
  }

  template<class Host, auto fn, class Owner, class R, class... Args>
  struct Thunk {
    template<class T>
    static constexpr bool     context  = std::is_same_v<T, Host&> || std::is_same_v<T, VirtualMachine&>;
    static constexpr unsigned contexts = (0u + ... + static_cast<unsigned>(context<Args>));
    static constexpr bool     variadic = [] {
      if constexpr (sizeof...(Args) == 0) return false;
      else return std::is_same_v<Args...[sizeof...(Args) - 1], std::span<ScriptValue const>>;
    }();
    static constexpr unsigned arity = sizeof...(Args) - contexts - static_cast<unsigned>(variadic);

    // A stateless API view borrows the active client for just this invocation.
    static constexpr bool api_view = requires(void* p) { Host::script_receiver(p); };

    static constexpr bool direct_vm = api_view && (std::same_as<Args, VirtualMachine&> || ...);

    static auto receiver(void* owner) -> decltype(auto) {
      if constexpr (api_view) return Host::script_receiver(owner);
      else return *static_cast<Owner*>(static_cast<Host*>(owner));
    }

    static constexpr std::array<bool, sizeof...(Args)> views{std::same_as<Args, std::string_view>...};
    using Scratch = std::array<std::string, ranges::count(views, true)>;

    template<bool Numeric, class T, std::size_t I, class Input>
    static auto argument(void* owner, VirtualMachine* vm, Input const* args, std::size_t count, Scratch& scratch)
      -> decltype(auto) {
      static_assert(context<T> == (I < contexts), "Context parameters must precede script arguments");
      if constexpr (std::is_same_v<T, Host&>) return *static_cast<Host*>(owner);
      else if constexpr (std::is_same_v<T, VirtualMachine&>) {
        if constexpr (api_view) return *vm;
        else {
          if (vm) return *vm;
          return *static_cast<Host*>(owner)->machine_;
        }
      } else if constexpr (std::is_same_v<T, std::span<ScriptValue const>>) {
        static_assert(I + 1 == sizeof...(Args), "Only the final argument can be variadic");
        return std::span<ScriptValue const>{args, count}.subspan(arity);
      } else if constexpr (std::is_same_v<T, std::string_view>) {
        constexpr auto slot = [] {
          std::size_t n{};
          for (std::size_t k{}; k < I; ++k) n += static_cast<std::size_t>(views[k]);
          return n;
        }();
        return args[I - contexts].utf8({}, scratch[slot]);
      } else if constexpr (api_view && (std::same_as<T, double> || std::same_as<T, std::int64_t>) ) {
        // Script conversions preserve nonfinite doubles and the VM's integer rounding rules.
        auto const& arg = args[I - contexts];
        if constexpr (std::same_as<Input, ScriptValue>) {
          if constexpr (std::same_as<T, double>) return arg.as_real(true);
          else return arg.as_int();
        } else if constexpr (std::same_as<T, double>) return static_cast<double>(arg);
        else return ScriptValue(&real_descriptor, arg).as_int();
      } else if constexpr (Numeric) {
        auto const& arg = args[I - contexts];
        if constexpr (std::integral<T>)
          if (arg.is_integer()) return static_cast<T>(arg.as_int());
        return number<T>(arg.number());
      } else if constexpr (std::is_same_v<Input, ScriptValue>)
        return decode<T>(args[I - contexts], vm && vm->get_engine()->dialect_profile().semantics.typed_int64);
      else return number<T>(args[I - contexts]);
    }

    template<bool Numeric = false, class Input, std::size_t... I>
    static auto invoke(void* owner, VirtualMachine* vm, Input const* args, std::size_t count, std::index_sequence<I...>)
      -> R {
      // A direct standard-library call that needs a machine receives the
      // current VM as context, even for a separately instantiated script.
      if constexpr (direct_vm) {
        if (!vm) {
          vm    = static_cast<VirtualMachine*>(owner);
          owner = vm->data;
        }
      }
      Scratch scratch;
      if constexpr (requires { (receiver(owner).*fn)(argument<Numeric, Args, I>(owner, vm, args, count, scratch)...); })
        return (receiver(owner).*fn)(argument<Numeric, Args, I>(owner, vm, args, count, scratch)...);
      else return (receiver(owner).*fn)({argument<Numeric, Args, I>(owner, vm, args, count, scratch)...});
    }

    static auto boxed(VirtualMachine* vm, int count, ScriptValue const* args) -> ScriptValue {
      if (count < static_cast<int>(arity) || (!variadic && count != static_cast<int>(arity))) return {};
      if constexpr (std::is_void_v<R>) {
        invoke(vm->data, vm, args, static_cast<std::size_t>(count), std::index_sequence_for<Args...>{});
        return {};
      } else if constexpr (std::is_same_v<R, ScriptValue>) {
        return invoke(vm->data, vm, args, static_cast<std::size_t>(count), std::index_sequence_for<Args...>{});
      } else {
        auto result = invoke(vm->data, vm, args, static_cast<std::size_t>(count), std::index_sequence_for<Args...>{});
        if (vm->get_error()) return {};
        if constexpr (std::is_trivially_copyable_v<R>) return encode<Host>(*vm, result);
        else return encode<Host>(*vm, std::move(result));
      }
    }

    static auto direct(void* owner, double const* args) -> double {
      if constexpr (std::is_void_v<R>) {
        invoke(owner, nullptr, args, arity, std::index_sequence_for<Args...>{});
        return 0.;
      } else return static_cast<double>(invoke(owner, nullptr, args, arity, std::index_sequence_for<Args...>{}));
    }

    template<std::size_t... I>
    static auto numeric_values([[maybe_unused]] ScriptValue const* args, std::index_sequence<I...>) -> bool {
      return (args[I].numeric() && ...);
    }

    static auto direct_values(void* owner, ScriptValue const* args, double& result) -> bool {
      if (!numeric_values(args, std::make_index_sequence<arity>{})) return false;
      if constexpr (std::is_void_v<R>) {
        invoke<true>(owner, nullptr, args, arity, std::index_sequence_for<Args...>{});
        result = 0.;
      } else
        result = static_cast<double>(invoke<true>(owner, nullptr, args, arity, std::index_sequence_for<Args...>{}));
      return true;
    }
  };

  template<class Host, auto fn, class R, class... Inputs>
  static consteval auto make(std::string_view name, auto attr) -> Entry {
    if constexpr (std::same_as<decltype(fn), callback>) {
      auto  count = attr.arity;
      Entry entry{name, fn, static_cast<unsigned>(count < 0 ? -count - 1 : count)};
      entry.variadic = count < 0;
      entry.leaf     = attr.leaf;
      entry.effects  = attr.effects(name);
      return entry;
    } else {
      auto entry    = bind<Host, fn>(name, fn, attr.leaf, attr.numeric);
      entry.effects = attr.effects(name);
      return entry;
    }
  }

  template<class Host, auto fn, class Owner, class R, class... Inputs>
  static consteval auto
  bind(std::string_view name, R (Owner::*)(Inputs...), bool leaf = false, NumericBinding numeric = NumericBinding::none)
    -> Entry {
    if constexpr (sizeof...(Inputs) == 1 && (requires { typename std::remove_cvref_t<Inputs>::Signature; } && ...))
      return describe<Host, fn, Owner, R>(name, leaf, numeric, typename std::remove_cvref_t<Inputs>::Signature{}...);
    else if constexpr (
      sizeof...(Inputs) == 1
      && (std::is_aggregate_v<std::remove_cvref_t<Inputs>> && ...)
      && !(std::same_as<Inputs, Host&> || ...)
    )
      return describe_aggregate<Host, fn, Owner, R, std::remove_cvref_t<Inputs>...>(name, leaf, numeric);
    else return describe<Host, fn, Owner, R>(name, leaf, numeric, Parameters<Inputs...>{});
  }

  template<class Host, auto fn, class Owner, class R, class... Inputs>
  static consteval auto bind(
    std::string_view name,
    R                (Owner::*)(Inputs...) const,
    bool             leaf    = false,
    NumericBinding   numeric = NumericBinding::none
  ) -> Entry {
    return bind<Host, fn>(name, static_cast<R (Owner::*)(Inputs...)>(nullptr), leaf, numeric);
  }

  template<class Host, auto fn, class Owner, class R, class Aggregate>
  static consteval auto describe_aggregate(std::string_view name, bool leaf, NumericBinding numeric) -> Entry {
    static constexpr auto members =
      std::define_static_array(meta::nonstatic_data_members_of(^^Aggregate, meta::access_context::unchecked()));
    constexpr auto field_types = [&]<std::size_t... I>(std::index_sequence<I...>) {
      return std::array<meta::info, sizeof...(I)>{meta::type_of(members[I])...};
    }(std::make_index_sequence<members.size()>{});
    using Fields = [:meta::substitute(^^Parameters, field_types):];
    return describe<Host, fn, Owner, R>(name, leaf, numeric, Fields{});
  }

  template<class Host, auto fn, class Owner, class R, class... Args>
  static consteval auto describe(std::string_view name, bool leaf, NumericBinding numeric, Parameters<Args...>)
    -> Entry {
    using Call = Thunk<Host, fn, Owner, R, Args...>;
    Entry entry(name, Call::boxed, Call::arity, numeric);
    entry.leaf            = leaf;
    entry.effects         = api_effects(name, leaf, numeric);
    entry.return_kind     = kind<R>();
    entry.variadic        = Call::variadic;
    entry.integral_input  = !Call::api_view && (std::integral<Args> || ...);
    entry.integral_result = std::integral<R> && !std::same_as<R, bool>;
    if constexpr (
      Call::arity <= max_direct_args
      && ((Call::template context<Args> || scalar<Args>) && ...)
      && (std::is_void_v<R> || scalar<R>)
      && !(std::integral<R> && (std::same_as<R, std::int64_t> || std::same_as<R, std::uint64_t>) )
    ) {
      entry.direct_vm = Call::direct_vm;
      if constexpr (Call::api_view || !(std::same_as<Args, VirtualMachine&> || ...))
        if (leaf) entry.direct_values = Call::direct_values;
      if (leaf && numeric == NumericBinding::none) entry.direct = Call::direct;
    }
    return entry;
  }
};
}  // namespace engine::script

// --- merged from engine/script/client.cppm ---

export namespace engine::script {
struct SourceStamp {
  bool          manifest{};
  bool          used_fallback{};
  bool          converted_root{};
  std::uint64_t root_digest{}, bindings{}, seed{};
  unsigned      root_size{};
  int           root_lines{};
  Expansion     dependencies;
};

template<class Handle>
class CompilationCache {
  std::mutex                                  mutex_;
  std::map<std::wstring, Handle, std::less<>> compiled_;

 public:
  auto clear() -> void {
    decltype(compiled_) retired;
    std::scoped_lock    lock(mutex_);
    compiled_.swap(retired);
  }

  auto unload(std::string_view name) -> void {
    std::lock_guard lock(mutex_);
    compiled_.erase(to_script_text(name));
  }

  auto publish(std::wstring name, Handle data) -> void {
    std::scoped_lock lock(mutex_);
    std::swap(compiled_[std::move(name)], data);
  }

  [[nodiscard]] auto find(std::wstring_view name, std::uint64_t signature) -> Handle {
    std::scoped_lock lock(mutex_);
    auto             it = compiled_.find(name);
    if (it == compiled_.end() || it->second == Handle{} || it->second->bindings != signature) return {};
    return it->second;
  }
};

struct Compilation {
  std::uint64_t      digest{};
  bool               hit{}, force_text{};
  [[nodiscard]] auto verify(SourceStamp const& saved, IncludeCallbacks callbacks, std::uint64_t hash) const -> bool;
  [[nodiscard]] auto compile(
    SourceStamp&                    unit,
    std::uint64_t                   bindings,
    engine::FunctionRef<bool(bool)> expand,
    engine::FunctionRef<bool()>     build
  ) -> bool;
};

class Execution {
  std::unique_ptr<VirtualMachine> machine_;

 public:
  auto reset() noexcept -> void { machine_.reset(); }

  [[nodiscard]] auto get() const noexcept -> VirtualMachine* { return machine_.get(); }

  [[nodiscard]] auto attach(CompiledScript* code, void* context) -> bool;
  [[nodiscard]] auto run(std::optional<std::string_view> event = {}) -> bool;
  auto               pause(bool paused) -> void;
};

[[nodiscard]] auto error_source(std::span<char const> bytes, int line) -> std::wstring;

// The registry outlives an in-flight notification, but links never own managers.
template<class Owner, class Cell, class Hooks, class Run = std::vector<Owner>>
class ScriptGroup {
  using Registry = ScriptRegistry<Owner, Cell, Hooks, Run>;

  struct Node;

  struct Batch {
    std::vector<Owner>               owners, refresh;
    std::vector<std::weak_ptr<Node>> links;
  };

  struct Subscription {
    std::size_t                                 ordinal{};
    std::weak_ptr<typename Owner::element_type> owner;
  };

  using Bucket = std::vector<Subscription>;

  struct Node {
    Registry                        table;
    std::atomic<bool>               attached{true}, paused{};
    std::deque<Batch>               batches;
    std::size_t                     depth{}, indexed_size{};
    std::uint64_t                   version{~std::uint64_t{}};
    Bucket                          wildcard;
    std::unordered_map<int, Bucket> by_event;

    explicit Node(std::atomic<std::int64_t>* ids): table(ids) {}

    auto index() -> void {
      auto const& live = table.running();
      if (version == table.running_version() && indexed_size == live.size()) return;
      wildcard.clear();
      by_event.clear();
      std::size_t ordinal{};
      for (auto const& owner: live) {
        Subscription sub{.ordinal = ordinal++, .owner = owner};
        if (owner->accepts_wildcard_events() || owner->event_ordered()) wildcard.push_back(sub);
        else
          for (auto const& arm: owner->subscribed_events().arms) {
            auto& bucket = by_event[arm.code];
            if (bucket.empty() || bucket.back().ordinal != sub.ordinal) bucket.push_back(sub);
          }
      }
      indexed_size = live.size();
      version      = table.running_version();
    }

    auto snapshot(std::vector<Owner>& out, std::optional<int> type) -> void {
      auto const& live = table.running();
      if (live.empty()) return;
      if constexpr (requires(Owner const& o) {
                      o->subscribed_events();
                      o->event_ordered();
                    }) {
        if (type && !live.front()->event_ordered()) {
          index();
          std::span<Subscription const> exact;
          if (auto it = by_event.find(*type); it != by_event.end()) exact = it->second;
          std::span<Subscription const> all = wildcard;
          out.reserve(exact.size() + all.size());
          while (!exact.empty() || !all.empty()) {
            auto& next = all.empty() || (!exact.empty() && exact.front().ordinal < all.front().ordinal) ? exact : all;
            if (auto owner = next.front().owner.lock()) out.push_back(std::move(owner));
            next = next.subspan(1);
          }
          return;
        }
      }
      out.assign(live.begin(), live.end());
    }
  };

  std::shared_ptr<Node>            node_;
  std::vector<std::weak_ptr<Node>> links_;

  static auto deliver(std::shared_ptr<Node> const& node, Batch& batch, std::optional<int> type, auto& send) -> void {
    if (!node || !node->attached || node->paused) return;
    node->snapshot(batch.owners, type);
    auto version = node->table.running_version();
    auto append  = false;
    for (std::size_t i{}; i < batch.owners.size();) {
      auto const& owner = batch.owners[i++];
      if (!node->attached || node->paused) break;
      if (!Hooks::ended(owner) && !send(owner)) break;
      append |= version != node->table.running_version();
      if (!append || i != batch.owners.size()) continue;
      // RequestEventAll visits scripts started by a handler in this broadcast.
      // Nested sends may also have erased earlier listeners from the live list.
      version = node->table.running_version();
      append  = false;
      node->snapshot(batch.refresh, type);
      for (auto const& item: batch.refresh)
        if (ranges::find(batch.owners, item) == batch.owners.end()) batch.owners.push_back(item);
      batch.refresh.clear();
    }
    batch.owners.clear();
  }

 public:
  explicit ScriptGroup(std::atomic<std::int64_t>* ids = nullptr): node_(std::make_unique<Node>(ids)) {}

  ScriptGroup(ScriptGroup const&)                    = delete;
  ScriptGroup(ScriptGroup&&)                         = delete;
  auto operator=(ScriptGroup const&) -> ScriptGroup& = delete;
  auto operator=(ScriptGroup&&) -> ScriptGroup&      = delete;

  ~ScriptGroup() { detach(); }

  auto detach() noexcept -> void { node_->attached = false; }

  [[nodiscard]] auto pin_registry() const noexcept -> std::shared_ptr<Registry> { return {node_, &node_->table}; }

  [[nodiscard]] auto table() noexcept -> Registry& { return node_->table; }

  auto search(bool relative, auto query) const {
    auto result = query(node_->table);
    if (!result && relative) {
      for (auto const& link: links_) {
        auto other = link.lock();
        if (!other || !other->attached) continue;
        result = query(other->table);
        if (result) break;
      }
    }
    return result;
  }

  auto get_script(std::int64_t id, bool search_load, bool search_relative) const -> Owner {
    return search(search_relative, [&](auto& registry) {
      return registry.find(id, search_load && &registry == &node_->table);
    });
  }

  auto get_script_result(std::int64_t id, bool search_load, bool search_relative) const -> Cell {
    return search(search_relative, [&](auto& registry) {
      auto const local = &registry == &node_->table;
      return registry.saved_result(id, search_load && local, local);
    }).value_or(Cell{});
  }

  auto link(ScriptGroup& other) -> void { links_.emplace_back(other.node_); }

  static auto mutual(ScriptGroup& a, ScriptGroup& b) -> void {
    a.link(b);
    b.link(a);
  }

  auto pause(bool paused) noexcept -> void { node_->paused = paused; }

  auto broadcast(auto send, std::optional<int> type = {}) -> void {
    auto local = node_;
    // deque preserves the outer snapshot while an inner send grows the pool.
    if (local->depth == local->batches.size()) local->batches.emplace_back();
    auto& batch = local->batches[local->depth++];

    struct Release {
      Node&  node;
      Batch& batch;

      ~Release() {
        batch.owners.clear();
        batch.links.clear();
        --node.depth;
      }
    } release{.node = *local, .batch = batch};

    std::erase_if(links_, [](auto const& weak) {
      auto n = weak.lock();
      return !n || !n->attached;
    });
    batch.links.assign(links_.begin(), links_.end());
    deliver(local, batch, type, send);
    for (auto const& weak: batch.links) {
      if (!local->attached) break;
      deliver(weak.lock(), batch, type, send);
    }
  }

  auto notify(int type, std::span<Cell const> args = {}) -> void {
    broadcast([&](Owner const& item) {
      item->request_event(type, args);
      return !item->is_error();
    }, type);
  }

  auto work(int type, auto dispatch) -> void {
    auto node = node_;
    if (!node->attached || node->paused) return;
    node->table.work(type, [&](Owner const& owner, bool ending) {
      if (!node->attached) return false;
      return dispatch(owner, ending, ending ? "Finalize" : "MainLoop");
    });
  }

  [[nodiscard]] auto threads(auto count) -> int {
    int total{};
    for (auto const& owner: table().running()) {
      int n  = ranges::max(0, count(owner));
      total += ranges::min(n, std::numeric_limits<int>::max() - total);
    }
    return total;
  }

  auto terminate(auto stop) -> void {
    auto run = std::vector<Owner>(std::from_range, table().running());
    for (auto const& owner: run) stop(owner);
  }
};
}  // namespace engine::script

// --- merged from engine/runtime/script_host.cppm ---

export namespace engine::runtime {
[[nodiscard]] auto client_thread_id() noexcept -> std::uint64_t;
[[nodiscard]] auto local_datetime() -> std::wstring;
[[nodiscard]] auto script_listing(std::wstring const& dir, bool directories) -> std::vector<std::wstring>;

struct ScriptBuild {
  script::TypeRegistry&                   types;
  std::span<script::NativeFunction const> functions;
  script::VmRuntimeHooks                  hooks{};
  script::DialectProfile                  dialect{};
  std::uint64_t                           digest{};
  bool                                    manifest{};
  std::array<double, 16>*                 times{};
};

class ScriptUnit: public script::SourceStamp {
  struct Code final: script::CompiledScript {
    explicit Code(script::VmRuntimeHooks const& hooks): CompiledScript(hooks) {}
  };

  std::unique_ptr<Code> program_;
  std::wstring          path_;
  std::vector<char>     source_;

 public:
  script::AssetIndex               assets;
  std::shared_ptr<script::LineMap> lines = std::make_unique<script::LineMap>();

  [[nodiscard]] auto get_path() const noexcept -> std::wstring const& { return path_; }

  auto set_path(std::wstring path) -> void { path_ = std::move(path); }

  [[nodiscard]] auto get_source() noexcept -> std::vector<char>& { return source_; }

  auto set_source(std::vector<char> source) -> void { source_ = std::move(source); }

  [[nodiscard]] auto compiled_engine() const noexcept -> script::CompiledScript* { return program_.get(); }

  [[nodiscard]] auto build(ScriptBuild request) -> bool;
};

using ScriptUnits = script::CompilationCache<std::shared_ptr<ScriptUnit>>;

class ScriptHost {
  VfsHost*     files_{};
  IncludeBatch batch_;
  std::wstring root_;

 public:
  explicit ScriptHost(VfsHost* files);
  [[nodiscard]] auto operator()(std::wstring const& path, std::optional<unsigned> size)
    -> std::expected<script::IncludeInput, script::ReadError>;
  [[nodiscard]] auto callbacks() & -> script::IncludeCallbacks;
  [[nodiscard]] auto
  verify(script::Compilation const& compilation, script::SourceStamp const& stamp, std::wstring const& path) -> bool;
  [[nodiscard]] auto expand(
    script::SourceStamp&           stamp,
    script::Compilation&           compilation,
    script::LineMap&               lines,
    struct ExpansionRequest const& request
  ) -> std::expected<std::vector<char>, script::IncludeError>;
};

struct ExpansionRequest {
  std::wstring const&    path;
  std::span<char const>  source;
  script::Cache          cache;
  script::DialectProfile profile;
  bool                   retain{};
  script::IncludeScope   scope{};
};

[[nodiscard]] auto
source_error(script::LineMap const& lines, int line, std::wstring_view message, std::wstring_view source)
  -> std::wstring;
using CommonFields = world::Slots<script::ScriptValue>::Map;
[[nodiscard]] auto
read_common(record::RecordBuffer const& record, script::TypeRegistry& types, bool replay, bool typed = false)
  -> result<CommonFields>;

[[nodiscard]] auto write_common(record::RecordBuffer& record, auto const& rows, bool typed = false) -> bool {
  ::engine::record::RecordBuffer next;
  for (auto const& [key, item]: rows) {
    if (next.is_exists(key)) return false;
    auto bytes = script::encode_record(item.cell(), typed);
    if (bytes.empty() || bytes.size() > std::numeric_limits<int>::max()) return false;
    if (!typed) {
      auto size_key = std::string(key) + "_size";
      if (next.is_exists(size_key) || !next.set_record_as_integer(std::move(size_key), static_cast<int>(bytes.size())))
        return false;
    }
    if (!next.set_record(key, bytes.data(), bytes.size())) return false;
  }
  record = std::move(next);
  return true;
}

template<class Owner, class Hooks, class Run = std::vector<Owner>>
class ScriptManagerHost: public script::ScriptGroup<Owner, script::ScriptValue, Hooks, Run> {
 public:
  using script::ScriptGroup<Owner, script::ScriptValue, Hooks, Run>::ScriptGroup;
  Callback<void()> cancel;

  auto stop_loading() -> void {
    if (auto action = std::exchange(cancel, {})) action();
  }

  auto running() -> Run& { return this->table().running(); }

  auto dispatch(int type, auto&& fail) -> void {
    this->work(type, [&](Owner const& item, bool ending, char const* event) {
      if (ending && item->take_object_delete()) cleanup(item);
      if (!item->is_event_exists(event) || item->run_script(event)) return true;
      fail(item->error_message_text());
      return false;
    });
  }

  static auto cleanup(Owner const& item) -> void {
    if (item != nullptr && item->get_object_manager() != nullptr)
      item->get_object_manager()->delete_object_by_script_id(item->get_script_id());
  }

  auto start_script(std::int64_t id, bool worker, auto&& load, auto&& fail, bool unload = true) -> void {
    this->table().start(id, worker, load, [&](Owner const& item) {
      if (item->typed_script() && (!item->reset() || !item->run_script())) {
        fail(item->error_message_text());
        return false;
      }
      if (item->is_event_exists("Initialize") && !item->run_script("Initialize")) fail(item->error_message_text());
      return !item->is_error();
    }, unload);
  }

  [[nodiscard]] auto load_script(std::wstring const& path, Owner const& item, auto&& fail) -> std::int64_t {
    if (item == nullptr) return -1;
    auto const id = item->get_script_id();
    bool const ok = item->set_source_from_file(path)
                 && item->compile_source_unit()
                 && (!item->is_event_exists("Loading") || item->run_script("Loading"));
    if (!ok) fail(item->error_message_text());
    this->table().publish(item, ok);
    return ok ? id : -1;
  }
};
}  // namespace engine::runtime

// --- merged from engine/runtime/client.cppm ---

export namespace engine::runtime {
using script_type_manager = script::TypeRegistry;
using script_machine      = script::VirtualMachine;
using value               = script::ScriptValue;
using function            = script::NativeFunction;
using record::RecordBuffer;
using script::callback;
using script::NumericBinding;
using script::ScriptString;

class ScriptCommonDataManager;

struct ClientServices {
  Callback<void(value const*, value const*, ScriptCommonDataManager*)> stage_fence{};
  Callback<void(script::AssetIndex const&)>                            preload{};
  record::WriteQueue*                                                  saves{};
  Callback<void(int, std::size_t)>                                     event{};
  Callback<void(std::wstring const&)>                                  error{};
  VfsHost*                                                             files{};
  script::VmRuntimeHooks                                               hooks{};
  std::uint32_t                                                        seed{};
  Random::Observe                                                      observe{};
  Callback<void(std::wstring const&)>                                  log{};
  Callback<std::uint8_t(bool)>                                         enter{};
  Callback<void(std::uint8_t)>                                         leave{};
  Callback<void(std::wstring const&)>                                  warn{};
  std::optional<script::DialectProfile>                                dialect{};
  std::string                                                          parent_directory{};
  Callback<int(std::string_view, std::string_view, std::uint32_t)>     message{};
};

class ScriptRandom {
  Random          random_;
  Random::Observe observe_{};
  using Mode = ::engine::script::RngMode;
  Mode mode_{Mode::woo_std_uniform};

 public:
  explicit ScriptRandom(std::uint32_t seed = 0, Random::Observe trace = {}): random_(seed), observe_(trace) {}

  auto initialize_state(std::uint32_t seed) -> void {
    if (mode_ == Mode::ph3sx_xoshiro256ss) random_.initialize_xoshiro(seed);
    else random_.initialize(seed);
  }

  auto set_mode(Mode mode) -> void {
    if (mode_ == mode) return;
    mode_ = mode;
    initialize_state(std::bit_cast<std::uint32_t>(get_seed()));
  }

  [[nodiscard]] auto get_seed() const noexcept -> int { return random_.seed(); }

  auto seed_rng() -> int { return mode_ == Mode::woo_std_uniform ? random_.reseed(observe_) : get_seed(); }

  auto get_int() -> int {
    if (mode_ == Mode::ph3_mt_u32) return random_.ph3_word(observe_);
    if (mode_ == Mode::woo_std_uniform) return get_int(0, std::numeric_limits<int>::max());
    auto const word = random_.next_u64();
    if (observe_) {
      observe_(static_cast<std::uint32_t>(word));
      observe_(static_cast<std::uint32_t>(word >> 32));
    }
    return std::bit_cast<int>(static_cast<std::uint32_t>(word >> 1));
  }

  auto get_int(int low, int high) -> int {
    if (mode_ == Mode::ph3sx_xoshiro256ss) return static_cast<int>(get_real(low, high));
    if (mode_ == Mode::ph3_mt_u32) return random_.ph3_int(low, high, observe_);
    return random_.integer(low, high, observe_);
  }

  auto get_int64() -> std::int64_t {
    if (mode_ == Mode::woo_std_uniform) return get_int64(0, std::numeric_limits<std::int64_t>::max());
    return static_cast<std::int64_t>(get_real());
  }

  auto get_int64(std::int64_t low, std::int64_t high) -> std::int64_t {
    if (mode_ == Mode::ph3sx_xoshiro256ss) {
      double const n = get_real(static_cast<double>(low), static_cast<double>(high));
      if (n >= 0x1p63) return std::numeric_limits<std::int64_t>::max();
      return static_cast<std::int64_t>(n);
    }
    if (mode_ == Mode::ph3_mt_u32) return random_.ph3_int64(low, high, observe_);
    return random_.integer64(low, high, observe_);
  }

  auto use_ph3_real(bool enabled) noexcept -> void { set_mode(enabled ? Mode::ph3_mt_u32 : Mode::woo_std_uniform); }

  auto get_real() -> double { return get_real(0, mode_ == Mode::woo_std_uniform ? 3.402822e38 : 1.); }

  auto get_real(double low, double high) -> double {
    if (mode_ == Mode::ph3sx_xoshiro256ss) return random_.xoshiro_real(low, high, observe_);
    return mode_ == Mode::ph3_mt_u32 ? random_.ph3_real(low, high, observe_) : random_.real(low, high, observe_);
  }
};

using ScriptEngineData = engine::runtime::ScriptUnit;

class ScriptEngineCache: public engine::runtime::ScriptUnits {
  std::uint64_t const owner_ = client_thread_id();

 public:
  // Main-thread-only view valid for the synchronous duration of enter(). Workers still verify every source.
  struct Prepared {
    std::uint64_t                                                    ticket{};
    std::map<std::wstring, std::shared_ptr<ScriptUnit>, std::less<>> units;
  };

  Prepared const* committing{};

  [[nodiscard]] auto prepared(std::wstring const& path, std::uint64_t signature, std::uint64_t ticket) const
    -> std::shared_ptr<ScriptUnit> {
    if (client_thread_id() != owner_ || !committing || committing->ticket != ticket) return {};
    auto const it = committing->units.find(path);
    if (it == committing->units.end() || it->second->bindings != signature) return {};
    return it->second;
  }

  auto clear_contents() -> void;
};

class ScriptClientBase {
  friend struct script::DxAdapter;
  ClientServices       services_;
  std::atomic<bool>    paused_{};
  ScriptRandom         private_random_{};
  script::RandomCounts standalone_counts_{};

  auto counts() noexcept -> script::RandomCounts& {
    if (auto shared = script::CompiledScript::random_counts()) return *shared;
    return standalone_counts_;
  }

  static inline script_type_manager default_types_{};

 public:
  static constexpr std::int64_t ID_SCRIPT_FREE = -1;

  static auto get_default_script_type_manager() -> script_type_manager* { return &default_types_; }

  explicit ScriptClientBase(ClientServices const& services = {}, script::DialectProfile profile = {});
  ScriptClientBase(ScriptClientBase const&)                    = delete;
  ScriptClientBase(ScriptClientBase&&)                         = delete;
  auto operator=(ScriptClientBase const&) -> ScriptClientBase& = delete;
  auto operator=(ScriptClientBase&&) -> ScriptClientBase&      = delete;

  auto fence_stage(value const* key = nullptr, value const* area = nullptr) const -> void {
    if (services_.stage_fence) services_.stage_fence(key, area, common_data_manager_.get());
  }

  [[nodiscard]] auto client_ports() const noexcept -> ClientServices const& { return services_; }

  [[nodiscard]] static auto bindings() -> std::span<function const>;

  // Entries borrow static names and executable callbacks for the lifetime of the program.
  auto register_overlay(std::span<::engine::script::ApiOverlayEntry<function> const> entries)
    -> std::expected<void, std::string> {
    if (machine_ || engine_->compiled_engine() != nullptr || !engine_->get_source().empty())
      return std::unexpected("Script registration is closed");
    auto resolved = ::engine::script::resolve_bindings<function>(func_, entries, profile_);
    if (!resolved) return std::unexpected(std::move(resolved.error()));
    for (auto const& spec: entries) {
      std::array<std::uint64_t, 3> fields{spec.allow_override, spec.dialects, signature({&spec.entry, 1})};
      overlay_key_ = ::engine::script::fingerprint(std::as_bytes(std::span(fields)), overlay_key_);
    }
    func_     = std::move(*resolved);
    registry_ = profile_.fingerprint(signature(func_) ^ overlay_key_);
    return {};
  }

  ~ScriptClientBase();

  [[nodiscard]] auto registered_functions() const -> std::span<function const> { return func_; }
  friend struct ScriptApi;
  auto register_standard() -> void;
  auto common_file(std::string_view area, std::string_view path, bool save) -> bool;

  auto pause_script(bool pause) -> void { paused_ = pause; }

  auto paused() const -> bool { return paused_; }

  auto set_script_engine_cache(std::shared_ptr<ScriptEngineCache> cache) -> void { cache_ = std::move(cache); }

  auto compiled_engine() -> std::shared_ptr<ScriptEngineData> { return engine_; }

  auto set_source_from_file(std::wstring path) -> bool;
  auto set_source(std::vector<char>& source) -> bool;
  auto set_source(std::string source) -> bool;

  auto get_path() -> std::wstring { return engine_->get_path(); }

  auto set_path(std::wstring path) -> void { engine_->set_path(std::move(path)); }

  auto compile_source_unit() -> bool;

  [[nodiscard]] auto typed_script() const noexcept -> bool { return profile_.semantics.typed_int64; }

  auto reset() -> bool;
  auto run_script() -> bool;
  auto run_script(std::string target) -> bool;
  auto is_event_exists(std::string const& name) -> bool;

  auto is_error() const noexcept -> bool { return has_error_; }

  auto error_message_text() const noexcept -> std::wstring const& { return client_error_; }

  auto report_script_error(std::wstring error) -> void {
    if (machine_) machine_->raise_error(error);
    else fail(std::move(error));
  }

  auto terminate_execution(std::wstring const& error) -> void {
    if (machine_) machine_->terminate(error);
  }

  auto get_script_id() -> std::int64_t { return id_script_; }

  auto thread_count_now() -> int;

  auto add_argument_value(value v) -> void {
    std::scoped_lock guard(argument_lock_);
    if (argument_count_ < std::numeric_limits<int>::max()) {
      v.publish();
      arguments_[argument_count_++] = std::move(v);
    }
  }

  auto set_argument_value(value v, int index = 0) -> bool;

  auto get_result_value() -> value { return value_res_; }

  auto create_real_value(double r) -> value;
  auto create_boolean_value(bool b) -> value;
  auto create_string_value(std::string const& s) -> value;
  auto create_string_value(std::wstring const& s) -> value;
  auto create_real_array_value(std::span<double const> list) -> value;

  auto create_integer_array(auto const& list) -> value {
    if (!typed_script()) return create_real_array_value(list | ranges::to<std::vector<double>>());
    auto* types  = get_default_script_type_manager();
    auto* array  = types->get_array_type(types->get_int_type());
    auto  result = value::from_cell(script::Value::sequence(array));
    for (auto n: list) result.append(array, value::integer(n));
    return result;
  }

  auto create_string_array_value(std::vector<std::string>& list) -> value;
  auto create_string_array_value(std::vector<std::wstring>& list) -> value;
  auto create_value_array_value(std::vector<value>& list) -> value;
  auto is_real_value(value& v) -> bool;
  auto is_boolean_value(value& v) -> bool;
  auto is_string_value(value& v) -> bool;
  auto is_real_array_value(value& v) -> bool;

  [[nodiscard]] auto check_run_in_main_thread() -> bool;

  auto get_common_data_manager() -> ScriptCommonDataManager* { return common_data_manager_.get(); }

  // 共通関数：スクリプト引数結果
  [[= script::ScriptFn{.name = "GetScriptArgument"}]] auto      Func_GetScriptArgument(double raw) -> value;
  [[= script::ScriptFn{.name = "GetScriptArgumentCount"}]] auto Func_GetScriptArgumentCount() -> int;
  [[= script::ScriptFn{.name = "SetScriptResult"}]] auto        Func_SetScriptResult(value const& result) -> void;
  [[= script::ScriptFn{.name = "min", .leaf = true, .numeric = NumericBinding::min}]] auto Func_Min(double x, double y)
    -> double;
  [[= script::ScriptFn{.name = "max", .leaf = true, .numeric = NumericBinding::max}]] auto Func_Max(double x, double y)
    -> double;
  [[= script::ScriptFn{.name = "log", .leaf = true, .numeric = NumericBinding::log}]] auto Func_Log(double x) -> double;
  [[= script::ScriptFn{.name = "log10", .leaf = true, .numeric = NumericBinding::log10}]] auto Func_Log10(double x)
    -> double;
  [[= script::ScriptFn{.name = "cos", .leaf = true, .numeric = NumericBinding::cos}]] auto Func_Cos(double x) -> double;
  [[= script::ScriptFn{.name = "sin", .leaf = true, .numeric = NumericBinding::sin}]] auto Func_Sin(double x) -> double;
  [[= script::ScriptFn{.name = "tan", .leaf = true, .numeric = NumericBinding::tan}]] auto Func_Tan(double x) -> double;
  [[= script::ScriptFn{.name = "acos", .leaf = true, .numeric = NumericBinding::acos}]] auto Func_Acos(double x)
    -> double;
  [[= script::ScriptFn{.name = "asin", .leaf = true, .numeric = NumericBinding::asin}]] auto Func_Asin(double x)
    -> double;
  [[= script::ScriptFn{.name = "atan", .leaf = true, .numeric = NumericBinding::atan}]] auto Func_Atan(double x)
    -> double;
  [[= script::ScriptFn{.name = "atan2", .leaf = true, .numeric = NumericBinding::atan2}]] auto
                                                                Func_Atan2(double x, double y) -> double;
  [[= script::ScriptFn{.name = "rand", .leaf = true}]] auto     api_rand(double low, double high) -> double;
  [[= script::ScriptFn{.name = "ToString", .leaf = true}]] auto Func_ToString(script_machine& vm, value const& input)
    -> ScriptString;
  [[= script::ScriptFn{.name = "IntToString", .leaf = true}]] auto Func_IntToString(int number) -> std::wstring;
  [[= script::ScriptFn{.name = "itoa", .leaf = true}]] auto        Func_ItoA(int number) -> std::wstring;
  [[= script::ScriptFn{.name = "rtoa", .leaf = true}]] auto        Func_RtoA(double number) -> std::wstring;
  [[= script::ScriptFn{.name = "rtos", .leaf = true}]] auto        Func_RtoS(std::wstring const& format, double num)
    -> std::wstring;
  [[= script::ScriptFn{.name = "vtos", .leaf = true}]] auto Func_VtoS(std::wstring const& format, value const& input)
    -> std::wstring;
  [[= script::ScriptFn{.name = "atoi", .leaf = true}]] auto Func_AtoI(std::wstring const& text) -> int;
  [[= script::ScriptFn{.name = "ator", .leaf = true}]] auto Func_AtoR(std::wstring const& text) -> double;
  [[= script::ScriptFn{.name = "TrimString"}]] auto         Func_TrimString(std::wstring const& text) -> std::wstring;
  [[= script::ScriptFn{
    .name = "SplitString"
  }]] auto Func_SplitString(std::wstring const& text, std::wstring const& delimiter) -> std::vector<std::wstring>;
  [[= script::ScriptFn{.name = "GetModuleDirectory"}]] auto        Func_GetModuleDirectory() -> std::wstring;
  [[= script::ScriptFn{.name = "GetMainScriptDirectory"}]] auto    Func_GetMainScriptDirectory() -> std::wstring;
  [[= script::ScriptFn{.name = "GetCurrentScriptDirectory"}]] auto Func_GetCurrentScriptDirectory(script_machine& vm)
    -> ScriptString;
  [[= script::ScriptFn{.name = "GetFileDirectory"}]] auto Func_GetFileDirectory(std::wstring const& path)
    -> std::wstring;
  [[= script::ScriptFn{.name = "GetFilePathList"}]] auto Func_GetFilePathList(std::wstring const& path)
    -> std::vector<std::wstring>;
  [[= script::ScriptFn{.name = "GetDirectoryList"}]] auto Func_GetDirectoryList(std::wstring const& path)
    -> std::vector<std::wstring>;
  [[= script::ScriptFn{.name = "GetCurrentDateTimeS"}]] auto Func_GetCurrentDateTimeS() -> std::wstring;
  [[= script::ScriptFn{.name = "WriteLog"}]] auto            Func_WriteLog(std::wstring const& message) -> void;
  [[= script::ScriptFn{.name = "RaiseError"}]] auto          Func_RaiseError(std::wstring const& message) -> void;
  [[= script::ScriptFn{
    .name = "SetDefaultCommonDataArea"
  }]] auto Func_SetDefaultCommonDataArea(std::wstring const& area) -> void;
  [[= script::ScriptFn{.name = "SetCommonData", .leaf = true}]] auto
    Func_SetCommonData(script_machine& vm, value const& key, value const& input) -> void;
  [[= script::ScriptFn{.name = "GetCommonData", .leaf = true}]] auto
    Func_GetCommonData(script_machine& vm, value const& key, value const& input) -> value;
  [[= script::ScriptFn{.name = "ClearCommonData"}]] auto                Func_ClearCommonData() -> void;
  [[= script::ScriptFn{.name = "DeleteCommonData", .leaf = true}]] auto Func_DeleteCommonData(value const& key) -> void;
  [[= script::ScriptFn{.name = "SetAreaCommonData", .leaf = true}]] auto
    api_set_area_common_data(script_machine& vm, value const& area, value const& key, value const& input) -> void;
  [[= script::ScriptFn{.name = "GetAreaCommonData", .leaf = true}]] auto
    api_get_area_common_data(script_machine& vm, value const& area, value const& key, value const& input) -> value;
  [[= script::ScriptFn{.name = "ClearAreaCommonData"}]] auto Func_ClearAreaCommonData(std::wstring const& area) -> void;
  [[= script::ScriptFn{.name = "DeleteAreaCommonData", .leaf = true}]] auto
    Func_DeleteAreaCommonData(std::wstring const& area, value const& key) -> void;
  [[= script::ScriptFn{.name = "CreateCommonDataArea", .leaf = true}]] auto Func_CreateCommonDataArea(
    std::wstring const& area
  ) -> void;
  [[= script::ScriptFn{
    .name = "CopyCommonDataArea"
  }]] auto Func_CopyCommonDataArea(std::wstring const& dst, std::wstring const& src) -> void;
  [[= script::ScriptFn{.name = "IsCommonDataAreaExists", .leaf = true}]] auto Func_IsCommonDataAreaExists(
    std::wstring const& area
  ) -> bool;
  [[= script::ScriptFn{.name = "GetCommonDataAreaKeyList"}]] auto Func_GetCommonDataAreaKeyList()
    -> std::vector<std::wstring>;
  [[= script::ScriptFn{
    .name = "GetCommonDataValueKeyList"
  }]] auto Func_GetCommonDataValueKeyList(std::wstring const& area) -> std::vector<std::wstring>;

  // Compatibility callbacks for callers registering these bindings separately.
  static auto Func_Rand(script_machine* vm, int, value const* args) -> value {
    auto& self   = *static_cast<ScriptClientBase*>(vm->data);
    auto  result = self.api_rand(args[0].as_real(), args[1].as_real());
    return vm->get_error() ? value{} : value(vm->get_engine()->get_real_type(), result);
  }

  static auto Func_GetAreaCommonData(script_machine* vm, int, value const* args) -> value {
    return static_cast<ScriptClientBase*>(vm->data)->api_get_area_common_data(*vm, args[0], args[1], args[2]);
  }

  static auto Func_SetAreaCommonData(script_machine* vm, int, value const* args) -> value {
    static_cast<ScriptClientBase*>(vm->data)->api_set_area_common_data(*vm, args[0], args[1], args[2]);
    return {};
  }

 protected:
  bool         has_error_{};
  std::wstring client_error_;

  auto fail(std::wstring message) -> bool {
    if (!has_error_) client_error_ = std::move(message);
    has_error_ = true;
    return false;
  }

  std::shared_ptr<ScriptEngineCache> cache_;
  engine::script::Compilation        compilation_;
  std::uint64_t&                     dependency_hash_ = compilation_.digest;
  std::shared_ptr<ScriptEngineData>  engine_;

  struct DirectoryCache {
    std::shared_ptr<engine::script::LineMap> map;
    int                                      first{}, last{};
    value                                    directory;
  } directory_cache_;

  engine::script::Execution execution_;
  script_machine*           machine_{};

  std::vector<function>                  func_;
  ::engine::script::DialectProfile const profile_;
  std::uint64_t                          registry_{}, overlay_key_{};
  using IncludeScope = ::engine::script::IncludeScope;
  IncludeScope include_scope_{};

  auto set_include_scope(IncludeScope scope) -> void {
    if (!script::matches(profile_.enabled, script::Dialect::ph3sx)) return;
    include_scope_   = scope;
    auto const bytes = std::as_bytes(std::span{&scope, 1});
    registry_        = ::engine::script::fingerprint(bytes, registry_);
    overlay_key_     = ::engine::script::fingerprint(bytes, overlay_key_);
  }

  static auto signature(std::span<function const> table) -> std::uint64_t {
    auto key = static_cast<std::uint64_t>(table.size());
    for (auto const& fn: table) {
      key = ::engine::script::fingerprint(std::as_bytes(std::span(std::string_view(fn.name))), key);
      std::array<std::uint64_t, 14> fields{
        fn.variadic,
        static_cast<unsigned>(fn.direct_values != nullptr)
          | (static_cast<unsigned>(fn.scalar_overload) << 1)
          | (static_cast<unsigned>(fn.direct_vm) << 2)
          | (static_cast<unsigned>(fn.integral_input) << 3),
        fn.effects.bits(),
        std::bit_cast<std::uintptr_t>(fn.func) - std::bit_cast<std::uintptr_t>(&signature),
        fn.arguments,
        static_cast<unsigned>(fn.numeric),
        fn.literal,
        fn.leaf,
        static_cast<unsigned>(fn.number),
        static_cast<unsigned>(fn.return_kind),
        fn.direct ? std::bit_cast<std::uintptr_t>(fn.direct) - std::bit_cast<std::uintptr_t>(&signature) : 0,
        fn.dialects,
        fn.integral_result,
        fn.direct_values ? std::bit_cast<std::uintptr_t>(fn.direct_values) - std::bit_cast<std::uintptr_t>(&signature)
                         : 0
      };
      key = ::engine::script::fingerprint(std::as_bytes(std::span(fields)), key);
    }
    return key;
  }

  std::shared_ptr<ScriptRandom>            mt_;
  std::shared_ptr<ScriptCommonDataManager> common_data_manager_;
  std::uint64_t                            client_thread_id_{};
  std::int64_t                             id_script_{ID_SCRIPT_FREE};

  std::mutex            argument_lock_;
  std::map<int, value>  arguments_;
  int                   argument_count_{};
  value                 value_res_;
  world::Events<value>* event_context_{};

  auto add_function(std::string_view name, callback f, unsigned arguments) -> void;

  // Only immutable, static-lifetime tables can share a process-local signature.
  template<auto& Table>
  auto add_function() -> void {
    static_assert(std::is_const_v<std::remove_reference_t<decltype(Table)>>);
    static auto const key  = signature(Table);
    static bool const core = ranges::all_of(Table, [](auto const& f) {
      return f.dialects == std::to_underlying(::engine::script::Dialect::core);
    });
    if (script::matches(profile_.enabled, script::Dialect::ph3sx)) {
      // Host tables are added after the standard library. Keep a dialect-specific
      // overload ahead of legacy bindings of the same name and arity.
      for (auto const& f: Table) {
        if (!(f.dialects & profile_.enabled)) continue;
        auto existing = ranges::find_if(func_, [&](auto const& item) {
          return item.name == f.name
              && (item.arguments == f.arguments
                  || (f.variadic && item.arguments >= f.arguments)
                  || (item.variadic && f.arguments >= item.arguments));
        });
        if (existing == func_.end()) func_.push_back(f);
        else if (!script::matches(f.dialects, script::Dialect::core)) *existing = f;
      }
    } else if (core && ::engine::script::matches(profile_.enabled, ::engine::script::Dialect::core))
      func_.append_range(Table);
    else
      for (auto const& f: Table)
        if (f.dialects & profile_.enabled) func_.push_back(f);
    registry_ = ::engine::script::fingerprint(std::as_bytes(std::span(&key, 1)), registry_);
  }

  auto report_compile_error() -> void;
  auto report_machine_error() -> void;
  auto report_error(int line, std::wstring const& message) -> void;
  auto error_line_source(int line) -> std::wstring;
  auto expand_source(std::vector<char>& source) -> std::vector<char>;
  auto create_engine() -> bool;
  auto extend_path(std::wstring path) -> std::wstring;
};

class ScriptCommonData;
using InternedKey = engine::world::Key;
using CommonMutex = std::recursive_mutex;

class ScriptCommonData: public engine::script::CommonArea<value, CommonMutex> {
  friend class ScriptCommonDataManager;

 public:
  using CommonArea::CommonArea;
  ~ScriptCommonData();
  ScriptCommonData(ScriptCommonData const&)                    = delete;
  ScriptCommonData(ScriptCommonData&&)                         = delete;
  auto operator=(ScriptCommonData const&) -> ScriptCommonData& = delete;
  auto operator=(ScriptCommonData&&) -> ScriptCommonData&      = delete;

  auto clear_contents() -> void { clear(); }

  auto is_exists(std::string const& name) -> bool { return contains(name); }

  auto get_value(std::string const& name, value const& fallback = {}) -> value { return get(name, fallback); }

  auto set_value(std::string const& name, value item) -> void { set(name, std::move(item)); }

  auto delete_value(std::string const& name) -> void { erase(name); }

  auto copy_from(std::shared_ptr<ScriptCommonData> const& src) -> void {
    if (src != nullptr) copy(*src.get());
  }

  auto get_key_list() { return keys(); }

  auto typed_value(std::string const& key, record::CommonWriter& out) -> bool;
  auto read_typed_value(std::string const& key, record::Bytes payload, unsigned& budget) -> bool;
  auto read_record(RecordBuffer& record, bool replay = false) -> bool;
  auto write_record(RecordBuffer& record) -> bool;
};

class ScriptCommonDataManager:
  public engine::script::BasicCommonDataStore<value, ScriptCommonData, std::shared_ptr<ScriptCommonData>> {
  std::uint64_t main_thread_id_;

 public:
  explicit ScriptCommonDataManager(std::uint64_t main_thread_id = 0);
  ~ScriptCommonDataManager();
  ScriptCommonDataManager(ScriptCommonDataManager const&)                    = delete;
  ScriptCommonDataManager(ScriptCommonDataManager&&)                         = delete;
  auto operator=(ScriptCommonDataManager const&) -> ScriptCommonDataManager& = delete;
  auto operator=(ScriptCommonDataManager&&) -> ScriptCommonDataManager&      = delete;

  auto load_handle(std::string const& area, std::string const& key, value const* initial) -> std::int64_t;
  auto access_handle(std::int64_t id, value* read, value const* write) -> bool;

 private:
  struct Slot {
    std::weak_ptr<ScriptCommonData> area;
    std::string                     name, key;
  };

  // Handles belong to the key, but each manager admits them separately.
  std::unordered_map<std::uint64_t, Slot> slots_;
  std::size_t                             next_sweep_{};
  auto                                    sweep_handles() -> void;

 public:
  auto structure_epoch() const noexcept { return epoch(); }

  auto exclusive_main_thread() const noexcept -> bool {
    return main_thread_id_ && client_thread_id() == main_thread_id_ && exclusive();
  }

  auto intern_key(value const& key) -> InternedKey const&;

  auto intern_name(value const& key) -> std::string const& { return intern_key(key).name; }

  struct Access {
    value const* area;
    value const& key;
    value const& input;
  };

  template<bool named, bool write>
  auto access(script_machine& vm, Access request) -> value {
    auto const& [area, key, input] = request;
    return BasicCommonDataStore::access<named, write>(
      main_thread_id_ && client_thread_id() == main_thread_id_,
      vm.data_field_site(),
      vm.data_sites(),
      area,
      key,
      [&](value const& k) -> auto& { return intern_key(k); },
      input
    );
  }

  auto default_area() { return current(); }

  auto get_default_area_name() { return default_name(); }

  auto set_default_area_name(std::string name) -> void { select(std::move(name)); }

  auto is_exists(std::string const& name) -> bool { return contains(name); }

  auto clear_contents() -> void;

  auto create_area(std::string const& name) -> void;

  auto copy_area(std::string const& dest, std::string const& src) -> void;

  auto get_data(std::string const& name) { return get(name); }

  auto set_data(std::string const& name, std::shared_ptr<ScriptCommonData> data) -> void { set(name, std::move(data)); }

  auto get_key_list() { return keys(); }

  auto& get_lock() { return gate(); }
};
#if defined(__clang__)
auto binding_metadata(ScriptClientBase*) -> script::BindingMetadata<script::capture_bindings<ScriptClientBase>()>;
#endif
}  // namespace engine::runtime

// --- merged from engine/runtime/manager.cppm ---

export namespace engine::runtime {
template<class Script>
struct ScriptHooks {
  using Ref = std::shared_ptr<Script>;

  static auto id(Ref const& s) { return s->get_script_id(); }

  static auto type(Ref const& s) { return s->get_script_type(); }

  static auto loaded(Ref const& s) { return s->is_load(); }

  static auto ended(Ref const& s) { return s->is_end_script(); }

  static auto result(Ref const& s) { return s->get_result_value(); }

  static auto end(Ref const& s) -> void { s->set_end_script(); }

  static auto wait(Ref const& s) -> void { s->loaded_.wait(false, std::memory_order_acquire); }

  static auto publish(Ref const& s) -> void { s->publish_values(); }

  static auto starting(Ref const& s, bool active) -> void { s->starting_.store(active, std::memory_order_release); }

  static auto initializing(Ref const& s) -> bool { return s->starting_.load(std::memory_order_acquire); }

  static auto needs_cleanup(Ref const& s) -> bool {
    return s->is_auto_delete_object() && s->get_object_manager() != nullptr;
  }

  static auto defer_cleanup(Ref const& s) -> void { s->request_object_delete(); }
};

template<class Script, class Host>
class ScriptManagerCore {
 protected:
  using Owner = std::shared_ptr<Script>;
  ScriptManagerHost<Owner, ScriptHooks<Script>, std::list<Owner>> group_{script::CompiledScript::script_sequence()};
  decltype(group_.table())                                        registry_ = group_.table();

 private:
  struct PendingLoad {
    std::shared_ptr<std::remove_reference_t<decltype(registry_)>> table;
    Owner                                                         owner;
    std::uint64_t                                                 ticket{};

    PendingLoad(ScriptManagerCore& manager, Owner const& script, std::wstring const& path):
      table(manager.group_.pin_registry()), owner(script), ticket(table->enqueue(owner, path)) {}

    PendingLoad(PendingLoad const&)                    = delete;
    PendingLoad(PendingLoad&&)                         = delete;
    auto operator=(PendingLoad const&) -> PendingLoad& = delete;
    auto operator=(PendingLoad&&) -> PendingLoad&      = delete;

    ~PendingLoad() {
      if (ticket) table->cancel_pending(owner, ticket);
    }
  };

  VfsHost*                            files_{};
  Callback<void(std::wstring const&)> error_{};
  std::uint64_t                       thread_ = client_thread_id();

  auto host() noexcept -> Host& { return static_cast<Host&>(*this); }

 public:
  static constexpr int ID_INVALID = -1;

  explicit ScriptManagerCore(ClientServices const& services): files_(services.files), error_(services.error) {
    if (files_) {
      files_->subscribe(this);
      group_.cancel.emplace([this] {
        files_->unsubscribe(this);
        files_->wait();
      });
    }
  }

  ~ScriptManagerCore() {
    group_.stop_loading();
    group_.detach();
  }

  ScriptManagerCore(ScriptManagerCore const&)                    = delete;
  ScriptManagerCore(ScriptManagerCore&&)                         = delete;
  auto operator=(ScriptManagerCore const&) -> ScriptManagerCore& = delete;
  auto operator=(ScriptManagerCore&&) -> ScriptManagerCore&      = delete;

  [[nodiscard]] auto get_main_thread_id() const noexcept -> std::uint64_t { return thread_; }

  [[nodiscard]] auto issue_script_id() { return registry_.issue(); }

  [[nodiscard]] auto get_script(std::int64_t id, bool search_load = true, bool search_relative = false) -> Owner {
    return group_.get_script(id, search_load, search_relative);
  }

  auto run_frame_step(int type) -> void {
    group_.dispatch(type, [&](std::wstring message) { host().record_error(std::move(message)); });
  }

  [[nodiscard]] auto await_script(std::int64_t id) {
    return registry_.await_load(id, client_thread_id() != thread_, [&](std::wstring const& path, Owner const& script) {
      load_script_file(path, script);
    });
  }

  auto running_script(std::int64_t id, bool relative = false) -> bool {
    return group_.search(relative, [&](auto& registry) { return registry.running(id); });
  }

  auto unload_script(std::int64_t id) -> void { registry_.unload(id); }

  auto start_loaded_script(std::int64_t id, bool unload = true) -> void {
    group_.start_script(id, client_thread_id() != thread_, [&](std::wstring const& path, Owner const& script) {
      load_script_file(path, script);
    }, [&](auto message) { host().record_error(std::move(message)); }, unload);
  }

  auto close_script(std::int64_t id) -> void {
    for (auto const& item: registry_.close(id, thread_ == client_thread_id())) group_.cleanup(item);
  }

  auto close_script_on_type(int type) -> void {
    for (auto const& item: registry_.close_type(type, thread_ == client_thread_id())) group_.cleanup(item);
  }

  [[nodiscard]] auto is_close_script(std::int64_t id) -> bool { return registry_.closed(id); }

  [[nodiscard]] auto has_closing_scripts() -> bool { return registry_.has_closing(); }

  [[nodiscard]] auto load_error() { return registry_.error(); }

  [[nodiscard]] auto get_all_script_thread_count() {
    return group_.threads([](Owner const& item) { return item->thread_count_now(); });
  }

  auto terminate_script_all(std::wstring const& message) -> void {
    group_.terminate([&](Owner const& item) { item->terminate_execution(message); });
  }

  auto load_script_file(std::wstring const& path, Owner const& script) {
    return group_.load_script(path, script, [&](std::wstring error) {
      if (error_) error_(error);
      host().record_error(std::move(error));
    });
  }

  auto load_script_file(std::wstring const& path, int type) { return load_script_file(path, host().make_script(type)); }

  auto load_script_in_thread(std::wstring const& path, Owner const& script) -> std::int64_t {
    if (!script || !script->get_common_data_manager()) return -1;
    if (path.empty()) {
      host().record_error(L"Empty script path");
      return -1;
    }
    auto id      = script->get_script_id();
    auto pending = std::make_unique<PendingLoad>(*this, script, path);
    auto scope   = std::make_unique<ScriptCommonDataManager::SharedAccessScope>(*script->get_common_data_manager());
    if (
      !files_
      || !files_->post(this, Callback<void()>{[this, script, scope = std::move(scope), load = std::move(pending)] {
      auto source = load->table->claim(script->get_script_id(), {std::exchange(load->ticket, 0)});
      if (!source.empty()) load_script_file(source, script);
    }})
    ) {
      host().record_error(L"File loader unavailable");
      return -1;
    }
    return id;
  }

  auto load_script_in_thread(std::wstring const& path, int type) {
    return load_script_in_thread(path, host().make_script(type));
  }

  auto request_event_all(int type, std::span<value const> args = {}) -> void { group_.notify(type, args); }

  [[nodiscard]] auto get_script_result(std::int64_t id, bool search_load = true, bool search_relative = false)
    -> value {
    return group_.get_script_result(id, search_load, search_relative);
  }

  static auto add_relative_script_manager_mutual(auto const& first, auto const& second) -> void {
    if (first != nullptr && second != nullptr) first->group_.mutual(first->group_, second->group_);
  }
};

template<class Base, class Manager>
class ManagedClient: public Base {
  friend struct ScriptHooks<ManagedClient>;

 protected:
  Manager*             script_manager_{};
  int                  type_script_{};
  std::atomic<bool>    loaded_{}, starting_{}, ended_{}, pending_object_delete_{}, auto_delete_object_{};
  world::Events<value> event_{};

  auto publish_values() -> void {
    loaded_.store(true, std::memory_order_release);
    loaded_.notify_all();
  }

 public:
  static constexpr int TYPE_ALL = -1;

  ManagedClient() { register_managed(); }

  explicit ManagedClient(runtime::ClientServices const& services): Base(services) { register_managed(); }

  auto set_script_manager(Manager* manager) -> void {
    script_manager_ = manager;
    if (!manager) return;
    this->client_thread_id_ = manager->get_main_thread_id();
    this->id_script_        = manager->issue_script_id();
  }

  auto get_script_type() -> int { return type_script_; }

  auto reset() -> bool {
    ended_                 = false;
    pending_object_delete_ = false;
    event_.type            = this->typed_script() ? -1 : 0;
    event_.args            = {};
    return Base::reset();
  }

  auto is_load() -> bool { return loaded_; }

  auto is_end_script() -> bool { return ended_.load(std::memory_order_acquire); }

  auto set_end_script() -> void { ended_.store(true, std::memory_order_release); }

  auto is_auto_delete_object() -> bool { return auto_delete_object_.load(std::memory_order_acquire); }

  auto set_auto_delete_object(bool enable_flag) -> void {
    auto_delete_object_.store(enable_flag, std::memory_order_release);
  }

  auto request_object_delete() -> void { pending_object_delete_.store(true, std::memory_order_release); }

  auto take_object_delete() -> bool { return pending_object_delete_.exchange(false, std::memory_order_acq_rel); }

  [[nodiscard]] auto event_ordered() const noexcept -> bool {
    return this->client_ports().event || (this->machine_ && this->machine_->ordered());
  }

  [[nodiscard]] auto accepts_wildcard_events() const noexcept -> bool {
    return this->machine_ && this->machine_->accepts_wildcard_events();
  }

  [[nodiscard]] auto subscribed_events() const noexcept -> script::EventRouter const& {
    static script::EventRouter const empty{};
    return this->machine_ ? this->machine_->subscribed_events() : empty;
  }

  auto request_event(int type, std::span<value const> args = {}) -> value {
    return request_event_lazy(type, [args] { return args; }, args.size());
  }

  template<class Build>
  auto request_event_lazy(int type, Build&& build_args, std::size_t count = 0) -> value {
    if (
      !is_load()
      || starting_.load(std::memory_order_acquire)
      || !this->machine_
      || (this->client_thread_id_ != 0 && this->client_thread_id_ != client_thread_id())
    )
      return {};
    auto const& mark = this->client_ports().event;
    if (
      this->has_error_
      || !this->machine_->listens()
      || (!this->machine_->ordered() && !this->machine_->handles_event(type))
    ) {
      if (mark) mark(type, count);
      return {};
    }
    auto&& args = std::forward<Build>(build_args)();
    if (mark) mark(type, args.size());
    return event_.send(type, args, this->value_res_, [&] {
      this->machine_->notify_event(type, this->value_res_);
      if (this->machine_->get_error()) {
        this->report_machine_error();
        if (script_manager_) script_manager_->record_error(this->error_message_text());
      }
    }, this->profile_.semantics.restore_event_args);
  }

 private:
  auto load(std::wstring const& path, bool worker) -> std::int64_t {
    if (!script_manager_) return -1;
    auto target = script_manager_->make_script(get_script_type());
    if (!target) return -1;
    auto const id =
      worker ? script_manager_->load_script_in_thread(path, target) : script_manager_->load_script_file(path, target);
    if (id < 0) this->report_script_error(script_manager_->load_error());
    return id;
  }

 public:
  auto Func_LoadScript(std::wstring path) -> std::int64_t { return load(path, false); }

  auto Func_LoadScriptInThread(std::wstring path) -> std::int64_t { return load(path, true); }

  auto Func_StartScript(std::int64_t id) -> void {
    if (script_manager_) {
      if (script::matches(this->profile_.enabled, script::Dialect::ph3sx) && script_manager_->running_script(id))
        return;
      script_manager_->start_loaded_script(id);
      if (script_manager_->is_error()) this->report_script_error(script_manager_->load_error());
    }
  }

  auto Func_CloseScript(std::int64_t id) -> void {
    if (script_manager_) script_manager_->close_script(id);
  }

  auto Func_IsCloseScript(std::int64_t id) -> bool {
    if (!script_manager_ || !this->typed_script()) return !script_manager_ || script_manager_->is_close_script(id);
    auto target = script_manager_->get_script(id, true, true);
    return !target || target->is_end_script();
  }

  auto Func_GetOwnScriptID() -> std::int64_t { return this->get_script_id(); }

  auto Func_GetEventType() -> int { return event_.type; }

  auto Func_GetEventArgument(int index) -> value {
    if (index < 0 || static_cast<std::size_t>(index) >= event_.args.size()) {
      this->report_script_error(L"Invalid script argument index");
      return {};
    }
    return event_.args[static_cast<std::size_t>(index)];
  }

  struct SetScriptArgumentArgs {
    using Signature = script::Parameters<std::int64_t, double, value const&>;
    std::int64_t id{};
    double       index{};
    value const& argument;
  };

  auto Func_SetScriptArgument(SetScriptArgumentArgs params) -> void {
    auto const& [id, index, argument] = params;
    if (!script_manager_) return;
    auto target = script_manager_->get_script(id, true, this->typed_script());
    if (!target) return;
    if (!(index >= 0 && index < std::numeric_limits<int>::max()))
      return this->report_script_error(L"Invalid script argument index.");
    target->set_argument_value(argument, static_cast<int>(index));
  }

  auto Func_GetScriptResult(std::int64_t id) -> value {
    return script_manager_ ? script_manager_->get_script_result(id, !this->typed_script(), this->typed_script())
                           : value{};
  }

  auto Func_SetAutoDeleteObject(bool enable) -> void { set_auto_delete_object(enable); }

  struct NotifyEventArgs {
    using Signature = script::Parameters<std::int64_t, int, value const&>;
    std::int64_t id{};
    int          type{};
    value const& argument;
  };

  auto Func_NotifyEvent(NotifyEventArgs params) -> value {
    auto const& [id, type, argument] = params;
    if (!script_manager_ || !this->check_run_in_main_thread()) return {};
    this->fence_stage();
    auto target = script_manager_->get_script(id, !this->typed_script(), this->typed_script());
    if (!target) return {};
    return target->request_event(type, {&argument, 1});
  }

  auto Func_NotifyEventAll(int type, value const& argument) -> void {
    if (!script_manager_ || !this->check_run_in_main_thread()) return;
    this->fence_stage();
    script_manager_->request_event_all(type, {&argument, 1});
  }

  auto event_count() -> int { return static_cast<int>(event_.args.size()); }

  auto pause_target(std::int64_t id, bool pause) -> void {
    if (!this->check_run_in_main_thread()) return;
    if (id == this->get_script_id()) return this->report_script_error(L"A script cannot pause itself");
    if (script_manager_)
      if (auto target = script_manager_->get_script(id, false, true)) target->pause_script(pause);
  }

  auto unload_cache(std::string_view name) -> void {
    if (this->cache_) this->cache_->unload(name);
  }

  auto unload_script(std::int64_t id) -> void {
    if (script_manager_) script_manager_->unload_script(id);
  }

  auto script_status(std::int64_t id) -> int {
    if (!script_manager_) return 0;
    auto target = script_manager_->get_script(id, true, true);
    if (!target) return 0;
    if (target->is_end_script()) return 5;
    if (!target->is_load()) return 1;
    if (!script_manager_->running_script(id, true)) return 2;
    return target->paused() ? 4 : 3;
  }

  auto start_with_policy(std::int64_t id, bool unload) -> void {
    if (script_manager_ && !script_manager_->running_script(id)) {
      script_manager_->start_loaded_script(id, unload);
      if (script_manager_->is_error()) this->report_script_error(script_manager_->load_error());
    }
  }

  auto object_ids(script_machine& vm, bool filter_owner, std::int64_t owner = 0) -> value {
    auto* type   = vm.get_engine()->get_array_type(vm.get_engine()->get_int_type());
    auto  result = value::from_cell(script::Value::sequence(type));
    if constexpr (requires { this->get_object_manager()->get_valid_object_identifier(); }) {
      if (auto objects = this->get_object_manager()) {
        if (filter_owner && owner == -1) return result;
        for (auto id: objects->get_valid_object_identifier())
          if (!filter_owner || this->Obj_GetParentScriptID(id) == owner) result.append(type, value::integer(id));
      }
    }
    return result;
  }

  auto owned(script_machine& vm) -> value { return object_ids(vm, true, this->get_script_id()); }

  auto owned_by(script_machine& vm, std::int64_t id) -> value { return object_ids(vm, true, id); }

  auto pooled(script_machine& vm) -> value { return object_ids(vm, false); }

  // The P2996 Clang snapshot drops annotations on imported class template
  // specializations. Keep the reflected member and its descriptor in the same instantiation.
  friend consteval auto binding_descriptor(std::type_identity<ManagedClient>, std::string_view name)
    -> std::optional<script::ScriptFn> {
    if (name == "Func_LoadScript") return script::ScriptFn{.name = "LoadScript"};
    if (name == "Func_LoadScriptInThread") return script::ScriptFn{.name = "LoadScriptInThread"};
    if (name == "Func_StartScript") return script::ScriptFn{.name = "StartScript"};
    if (name == "Func_CloseScript") return script::ScriptFn{.name = "CloseScript"};
    if (name == "Func_IsCloseScript") return script::ScriptFn{.name = "IsCloseScript", .leaf = true};
    if (name == "Func_GetOwnScriptID") return script::ScriptFn{.name = "GetOwnScriptID", .leaf = true};
    if (name == "Func_GetEventType") return script::ScriptFn{.name = "GetEventType", .leaf = true};
    if (name == "Func_GetEventArgument") return script::ScriptFn{.name = "GetEventArgument", .leaf = true};
    if (name == "Func_SetScriptArgument") return script::ScriptFn{.name = "SetScriptArgument"};
    if (name == "Func_GetScriptResult") return script::ScriptFn{.name = "GetScriptResult"};
    if (name == "Func_SetAutoDeleteObject") return script::ScriptFn{.name = "SetAutoDeleteObject", .leaf = true};
    if (name == "Func_NotifyEvent") return script::ScriptFn{.name = "NotifyEvent"};
    if (name == "Func_NotifyEventAll") return script::ScriptFn{.name = "NotifyEventAll"};
    if (name == "event_count")
      return script::ScriptFn{
        .dialects = std::to_underlying(script::Dialect::ph3sx), .name = "GetEventArgumentCount", .leaf = true
      };
    if (name == "pause_target")
      return script::ScriptFn{.dialects = std::to_underlying(script::Dialect::ph3sx), .name = "PauseScript"};
    if (name == "unload_cache")
      return script::ScriptFn{.dialects = std::to_underlying(script::Dialect::ph3sx), .name = "UnloadScriptFromCache"};
    if (name == "unload_script")
      return script::ScriptFn{.dialects = std::to_underlying(script::Dialect::ph3sx), .name = "UnloadScript"};
    if (name == "script_status")
      return script::ScriptFn{.dialects = std::to_underlying(script::Dialect::ph3sx), .name = "GetScriptStatus"};
    if (name == "start_with_policy")
      return script::ScriptFn{.dialects = std::to_underlying(script::Dialect::ph3sx), .name = "StartScript"};
    if (name == "owned")
      return script::ScriptFn{.dialects = std::to_underlying(script::Dialect::ph3sx), .name = "GetAllObjectIdInScript"};
    if (name == "owned_by")
      return script::ScriptFn{.dialects = std::to_underlying(script::Dialect::ph3sx), .name = "GetAllObjectIdInScript"};
    if (name == "pooled")
      return script::ScriptFn{.dialects = std::to_underlying(script::Dialect::ph3sx), .name = "GetAllObjectIdInPool"};
    return {};
  }

  struct EventBinding {
    static constexpr auto mask = std::to_underlying(script::Dialect::ph3sx);

    static auto notify(script_machine* vm, int n, value const* args) -> value {
      auto& self = *static_cast<ManagedClient*>(vm->data);
      if (!self.script_manager_ || !self.check_run_in_main_thread()) return {};
      self.fence_stage();
      auto target = self.script_manager_->get_script(args[0].as_int(), false, true);
      if (!target) return {};
      return target->request_event(static_cast<int>(args[1].as_int()), {args + 2, static_cast<std::size_t>(n - 2)});
    }

    static auto own(script_machine* vm, int n, value const* args) -> value {
      auto& self = *static_cast<ManagedClient*>(vm->data);
      if (!self.check_run_in_main_thread()) return {};
      return self.request_event(static_cast<int>(args[0].as_int()), {args + 1, static_cast<std::size_t>(n - 1)});
    }

    static auto broadcast(script_machine* vm, int n, value const* args) -> value {
      auto& self = *static_cast<ManagedClient*>(vm->data);
      if (!self.script_manager_ || !self.check_run_in_main_thread()) return {};
      self.fence_stage();
      self.script_manager_->request_event_all(
        static_cast<int>(args[0].as_int()), {args + 1, static_cast<std::size_t>(n - 1)}
      );
      return {};
    }

    // The P2996 Clang snapshot drops annotations on imported class template
    // specializations. Keep the reflected member and its descriptor in the same instantiation.
    friend consteval auto binding_descriptor(std::type_identity<EventBinding>, std::string_view name)
      -> std::optional<script::ScriptFn> {
      if (name == "notify") return script::ScriptFn{.dialects = mask, .name = "NotifyEvent", .arity = -3};
      if (name == "own") return script::ScriptFn{.dialects = mask, .name = "NotifyEventOwn", .arity = -2};
      if (name == "broadcast") return script::ScriptFn{.dialects = mask, .name = "NotifyEventAll", .arity = -2};
      return {};
    }
  };

  // Delay reflection until this specialization is complete. Existing consumers
  // inspect the original declaration order and the corresponding direct thunks.
  struct ClassicBindings {
    static constexpr auto const& table() {
      static constexpr auto entries = script::collect_bindings<ManagedClient, script::DxAdapter>(
        std::to_underlying(script::Dialect::core), "LoadScript"
      );
      return entries;
    }

    constexpr auto size() const { return table().size(); }

    constexpr auto begin() const { return table().begin(); }

    constexpr auto end() const { return table().end(); }

    constexpr auto data() const { return table().data(); }

    constexpr auto operator[](std::size_t i) const -> function const& { return table()[i]; }
  };

  static constexpr ClassicBindings bindings{};

  auto register_managed() -> void {
    this->event_context_        = &event_;
    static constexpr auto table = ClassicBindings::table();
    this->template add_function<table>();
    if (script::matches(this->profile_.enabled, script::Dialect::ph3sx)) {
      static constexpr auto extended =
        script::collect_bindings<ManagedClient, script::DxAdapter>(std::to_underlying(script::Dialect::ph3sx));
      this->template add_function<extended>();
      static constexpr auto events = script::collect_bindings<EventBinding, script::DxAdapter>(EventBinding::mask);
      this->template add_function<events>();
    }
  }
};
}  // namespace engine::runtime

namespace engine::runtime {
// Common keys still use the legacy CP932 or escaped Unicode key scheme.
inline auto area_key(std::string_view key) -> std::string { return script::common_key(script::to_script_text(key)); }

auto point_string(auto& types, std::u32string_view input) -> value {
  auto* type   = types.get_string_type();
  auto  result = value::from_cell(script::Value::sequence(type));
  for (auto ch: input) result.append(type, value{types.get_char_type(), ch});
  return result;
}
}  // namespace engine::runtime
