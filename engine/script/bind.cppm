export module dnc.engine.script.bind;
import std;
import dnc.engine.script;
export import dnc.engine.script.dialect;

namespace ranges = std::ranges;
namespace meta   = std::meta;

export namespace engine::script {
[[noreturn]] auto binding_name_too_long() -> void;

struct NameBuffer {
  std::array<char, 64> chars{};
  std::uint8_t         size{};

  constexpr NameBuffer() = default;

  constexpr NameBuffer(std::string_view sv) noexcept {
    if (sv.size() > chars.size()) {
      if consteval {
        binding_name_too_long();
      } else {
        std::abort();
      }
    }
    size = static_cast<std::uint8_t>(sv.size());
    ranges::copy(sv, chars.begin());
  }

  constexpr NameBuffer(char const* s) noexcept: NameBuffer(std::string_view{s}) {}

  [[nodiscard]] constexpr auto view() const noexcept -> std::string_view { return {chars.data(), size}; }

  [[nodiscard]] constexpr auto empty() const noexcept -> bool { return size == 0; }
};

struct ExplicitEffects {
  Effects value{};
  bool    present{};

  constexpr ExplicitEffects() = default;

  constexpr ExplicitEffects(Effects effects) noexcept: value(effects), present(true) {}
};

struct ScriptFn {
  DialectMask     dialects{std::to_underlying(Dialect::core)};
  NameBuffer      name{};
  bool            leaf{};
  NumericBinding  numeric{NumericBinding::none};
  ExplicitEffects fx{};
  // Negative counts use the upstream convention -(minimum + 1) for variadic callbacks.
  int             arity{};

  [[nodiscard]] constexpr auto effects(std::string_view exported) const noexcept -> Effects {
    return fx.present ? fx.value : api_effects(exported, leaf, numeric);
  }
};

struct ScriptConst {
  DialectMask dialects{std::to_underlying(Dialect::core)};
  NameBuffer  name{};
};

struct ScriptScalarFn {
  NameBuffer name{};
};

static_assert(std::is_aggregate_v<ScriptFn> && std::is_aggregate_v<ScriptConst>);

struct BindingTrait {
  NameBuffer     member{};
  NameBuffer     alias{};
  bool           leaf{};
  NumericBinding numeric{NumericBinding::none};
  DialectMask    dialects{std::to_underlying(Dialect::core)};
};

struct EnumAlias {
  NameBuffer member{};
  NameBuffer alias{};
};

[[noreturn]] auto binding_trait_error() -> void;

template<class Entry>
constexpr auto binding_less(Entry const& left, Entry const& right) -> bool {
  if (left.name != right.name) return left.name < right.name;
  if (left.arguments != right.arguments) return left.arguments < right.arguments;
  return left.variadic < right.variadic;
}

template<class Entry>
consteval auto sort_bindings(std::span<Entry> entries) -> void {
  ranges::sort(entries, binding_less<Entry>);
  // Sorted by minimum arity, a variadic binding overlaps every following namesake.
  if (ranges::adjacent_find(entries, binding_conflict<Entry>) != entries.end()) binding_trait_error();
}
}  // namespace engine::script

namespace engine::script {
template<meta::info member, NameBuffer Alias>
consteval auto static_binding_name() -> std::string_view {
  constexpr NameBuffer buf = Alias.empty() ? NameBuffer(meta::identifier_of(member)) : Alias;
  return {std::define_static_string(buf.view()), buf.size};
}

// The typed reflection query has different names in GCC and P2996 Clang.
// Select it before qualified lookup, which precedes template substitution.
template<class Attribute>
consteval auto annotations_of_type(meta::info entity) -> std::vector<meta::info> {
#if defined(__clang__)
  return meta::annotations_of(entity, ^^Attribute);
#else
  return meta::annotations_of_with_type(entity, ^^Attribute);
#endif
}

#if defined(__clang__)
export struct ManagedAnnotation {
  NameBuffer member;
  ScriptFn   attribute;
};

export template<auto Entries>
struct ManagedMetadata {
  static consteval auto lookup(std::string_view name) -> std::optional<ScriptFn> {
    for (auto const& entry: Entries)
      if (entry.member.view() == name) return entry.attribute;
    return {};
  }
};

export template<class Host>
consteval auto capture_managed() {
  constexpr auto members = std::define_static_array([] {
    std::vector<meta::info> entries;
    for (auto fn: meta::members_of(^^Host, meta::access_context::unchecked()))
      if (meta::is_function(fn) && !annotations_of_type<ScriptFn>(fn).empty()) entries.push_back(fn);
    return entries;
  }());
  static_assert(!members.empty());
  std::array<ManagedAnnotation, members.size()> entries{};
  std::size_t                                   i{};
  for (auto fn: members)
    entries[i++] = {
      .member = meta::identifier_of(fn), .attribute = meta::extract<ScriptFn>(annotations_of_type<ScriptFn>(fn).front())
    };
  return entries;
}

template<class Host>
requires std::same_as<Host, typename Host::AnnotationOwner>
consteval auto binding_descriptor(std::type_identity<Host>, std::string_view name) -> std::optional<ScriptFn> {
  using Source = typename Host::AnnotationSource;
  using Data   = decltype(managed_metadata(static_cast<Source*>(nullptr)));
  return Data::lookup(name);
}
#endif

template<class Host, class Attribute = ScriptFn>
consteval auto annotated_functions() {
  std::vector<meta::info> functions;
  for (auto fn: meta::members_of(^^Host, meta::access_context::unchecked())) {
    if (!meta::is_function(fn)) continue;
    if constexpr (requires { binding_descriptor(std::type_identity<Host>{}, std::string_view{}); }) {
      if constexpr (std::same_as<Attribute, ScriptFn>) {
        if (meta::has_identifier(fn) && binding_descriptor(std::type_identity<Host>{}, meta::identifier_of(fn)))
          functions.push_back(fn);
      }
    } else if (!annotations_of_type<Attribute>(fn).empty()) functions.push_back(fn);
  }
  return std::define_static_array(functions);
}

// Clang serializes the annotation type but loses aggregate values when importing
// a PCM. Materialize those values as structural template arguments in their owner.
export template<auto Entries>
struct BindingMetadata {
  static consteval auto get(std::size_t i) { return Entries[i]; }
};

export template<class Host>
consteval auto capture_bindings() {
  constexpr auto                       members = annotated_functions<Host>();
  std::array<ScriptFn, members.size()> result{};
  std::size_t                          i{};
  for (auto fn: members) result[i++] = meta::extract<ScriptFn>(annotations_of_type<ScriptFn>(fn).front());
  return result;
}

template<class Host, class Attribute>
consteval auto function_attribute(meta::info fn) -> Attribute {
  if constexpr (std::same_as<Attribute, ScriptFn> && requires {
                  binding_descriptor(std::type_identity<Host>{}, std::string_view{});
                })
    return *binding_descriptor(std::type_identity<Host>{}, meta::identifier_of(fn));
  else if constexpr (std::same_as<Attribute, ScriptFn> && requires(Host* p) { binding_metadata(p); }) {
    static constexpr auto members = annotated_functions<Host>();
    using Data                    = decltype(binding_metadata(static_cast<Host*>(nullptr)));
    for (std::size_t i{}; i < members.size(); ++i)
      if (members[i] == fn) return Data::get(i);
    binding_trait_error();
  } else return meta::extract<Attribute>(annotations_of_type<Attribute>(fn).front());
}

template<class Host, meta::info fn, class R, class... Args>
consteval auto binding_pointer() {
  constexpr bool safe = meta::is_noexcept(fn);
  if constexpr (meta::is_static_member(fn)) {
    using Pointer = R (*)(Args...) noexcept(safe);
    return static_cast<Pointer>(&[:fn:]);
  } else if constexpr (meta::is_const(fn)) {
    using Pointer = R (Host::*)(Args...) const noexcept(safe);
    return static_cast<Pointer>(&[:fn:]);
  } else {
    using Pointer = R (Host::*)(Args...) noexcept(safe);
    return static_cast<Pointer>(&[:fn:]);
  }
}

template<class Host, class Adapter, meta::info fn, class Attribute = ScriptFn, std::size_t... I>
consteval auto binding_entry(std::index_sequence<I...>) {
  [[maybe_unused]] static constexpr auto params = std::define_static_array(meta::parameters_of(fn));
  constexpr auto                         attr   = function_attribute<Host, Attribute>(fn);
  using R                                       = typename[:meta::return_type_of(fn):];
  constexpr auto ptr  = binding_pointer<Host, fn, R, typename[:meta::type_of(params[I]):]...>();
  constexpr auto name = static_binding_name<fn, attr.name>();
  if constexpr (std::same_as<Attribute, ScriptScalarFn>) {
    static_assert(std::same_as<R, double>);
    return Adapter::template make<Host, ptr, R, typename[:meta::type_of(params[I]):]...>(
      name, ScriptFn{.leaf = true, .fx = Effects{}}
    );
  } else {
    auto entry = Adapter::template make<Host, ptr, R, typename[:meta::type_of(params[I]):]...>(name, attr);
    if constexpr (requires { entry.dialects; }) entry.dialects = attr.dialects;
    return entry;
  }
}

// GCC UBSan instruments function addresses even inside consteval comparisons.
// Template argument identity still distinguishes each thunk from a null pointer.
template<auto Fn>
inline constexpr bool bound_callback =
  !std::same_as<std::integral_constant<decltype(Fn), Fn>, std::integral_constant<decltype(Fn), nullptr>>;

// Resolve against the full table before dialect selection. A filtered-out
// primary also removes its scalar overload, but an orphan is always an error.
template<class Host, class Adapter>
consteval auto attach_scalars([[maybe_unused]] std::span<typename Adapter::Entry> entries) -> void {
  static constexpr auto functions = annotated_functions<Host, ScriptScalarFn>();
  template for (constexpr auto fn: functions) {
    constexpr auto count  = meta::parameters_of(fn).size();
    constexpr auto scalar = binding_entry<Host, Adapter, fn, ScriptScalarFn>(std::make_index_sequence<count>{});
    static_assert(bound_callback<scalar.direct> && bound_callback<scalar.direct_values>);
    auto match = ranges::find_if(entries, [&](auto const& entry) {
      return entry.name == scalar.name && entry.arguments == scalar.arguments;
    });
    if (
      match == entries.end()
      || !match->leaf
      || match->variadic
      || match->direct
      || match->direct_values
      || scalar.direct_vm
      || scalar.variadic
    )
      binding_trait_error();
    match->direct          = scalar.direct;
    match->direct_values   = scalar.direct_values;
    match->integral_input  = scalar.integral_input;
    match->scalar_overload = true;
  }
}

consteval auto constant_attribute(meta::info item) -> ScriptConst {
  auto const attrs = annotations_of_type<ScriptConst>(item);
  if (attrs.size() > 1) binding_trait_error();
  return attrs.empty() ? ScriptConst{} : meta::extract<ScriptConst>(attrs.front());
}

export template<class Enum>
consteval auto capture_constants() {
  constexpr auto                        items = std::define_static_array(meta::enumerators_of(^^Enum));
  std::array<ScriptConst, items.size()> result{};
  std::size_t                           i{};
  for (auto item: items) result[i++] = constant_attribute(item);
  return result;
}

template<class Enum>
consteval auto enum_attribute(meta::info item) -> ScriptConst {
  if constexpr (requires(Enum* p) { binding_metadata(p); }) {
    using Data                  = decltype(binding_metadata(static_cast<Enum*>(nullptr)));
    static constexpr auto items = std::define_static_array(meta::enumerators_of(^^Enum));
    for (std::size_t i{}; i < items.size(); ++i)
      if (items[i] == item) return Data::get(i);
    binding_trait_error();
  } else return constant_attribute(item);
}

export template<class Enum, class Entry, auto MakeFn>
consteval auto collect_constants() {
  static constexpr auto           items = std::define_static_array(meta::enumerators_of(^^Enum));
  std::array<Entry, items.size()> result{};
  std::size_t                     index{};
  template for (constexpr auto item: items) {
    constexpr auto attr = enum_attribute<Enum>(item);
    result[index++] =
      MakeFn(static_binding_name<item, attr.name>(), std::integral_constant<int, static_cast<int>([:item:])>{});
    if constexpr (requires(Entry e) { e.dialects; }) result[index - 1].dialects = attr.dialects;
  }
  return result;
}

export template<class Host, class Adapter>
consteval auto collect_bindings() {
  static constexpr auto                                 functions = annotated_functions<Host>();
  std::array<typename Adapter::Entry, functions.size()> result{};
  std::size_t                                           index{};
  template for (constexpr auto fn: functions) {
    constexpr auto count = meta::parameters_of(fn).size();
    result[index++]      = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
  }
  attach_scalars<Host, Adapter>(std::span{result.data(), result.size()});
  sort_bindings(std::span{result.data(), result.size()});
  return result;
}

export template<class Entry, std::size_t N>
struct BindingSet {
  std::array<Entry, N> storage{};
  std::size_t          count{};

  constexpr auto begin() const noexcept { return storage.begin(); }

  constexpr auto end() const noexcept { return begin() + static_cast<std::ptrdiff_t>(count); }

  constexpr auto size() const noexcept -> std::size_t { return count; }

  constexpr auto data() const noexcept { return storage.data(); }

  constexpr auto operator[](std::size_t i) const noexcept -> Entry const& { return storage[i]; }
};

export template<class Enum, class Entry, auto MakeFn>
consteval auto collect_constants(DialectMask enabled) {
  static constexpr auto           items = std::define_static_array(meta::enumerators_of(^^Enum));
  BindingSet<Entry, items.size()> result{};
  template for (constexpr auto item: items) {
    constexpr auto attr = enum_attribute<Enum>(item);
    if (enabled & attr.dialects) {
      auto& entry = result.storage[result.count++];
      entry = MakeFn(static_binding_name<item, attr.name>(), std::integral_constant<int, static_cast<int>([:item:])>{});
      if constexpr (requires(Entry e) { e.dialects; }) entry.dialects = attr.dialects;
    }
  }
  return result;
}

export template<class Host, class Adapter>
consteval auto collect_bindings(DialectMask enabled, std::string_view first = {}) {
  static constexpr auto                                 functions = annotated_functions<Host>();
  BindingSet<typename Adapter::Entry, functions.size()> result{};
  template for (constexpr auto fn: functions) {
    constexpr auto attr  = function_attribute<Host, ScriptFn>(fn);
    constexpr auto count = meta::parameters_of(fn).size();
    if ((enabled & attr.dialects) || !annotated_functions<Host, ScriptScalarFn>().empty())
      result.storage[result.count++] = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
  }
  if constexpr (!annotated_functions<Host, ScriptScalarFn>().empty()) {
    attach_scalars<Host, Adapter>(std::span{result.storage.data(), result.count});
    auto removed  = ranges::remove_if(std::span{result.storage.data(), result.count}, [enabled](auto const& e) {
      return !(enabled & e.dialects);
    });
    result.count -= removed.size();
  }
  if (!first.empty()) {
    // GCC enumerates the imported methods in reverse declaration order.
    // Orient the table by its historical first binding and validate a sorted copy.
    auto entries = std::span{result.storage.data(), result.count};
    if (entries.empty()) binding_trait_error();
    if (entries.back().name == first) ranges::reverse(entries);
    if (entries.front().name != first) binding_trait_error();
    auto checked = result;
    sort_bindings(std::span{checked.storage.data(), checked.count});
  } else sort_bindings(std::span{result.storage.data(), result.count});
  return result;
}

template<class Host, NameBuffer Prefix>
consteval auto prefixed_functions() {
  std::vector<meta::info> functions;
  constexpr auto          prefix = Prefix.view();
  for (auto fn: meta::members_of(^^Host, meta::access_context::unchecked())) {
    if (!meta::is_function(fn) || !meta::has_identifier(fn)) continue;
    if (!annotations_of_type<ScriptScalarFn>(fn).empty()) continue;
    if (meta::identifier_of(fn).starts_with(prefix) || !annotations_of_type<ScriptFn>(fn).empty())
      functions.push_back(fn);
  }
  return std::define_static_array(functions);
}

export template<class Host, class Adapter, NameBuffer Prefix, auto Traits>
consteval auto collect_prefixed_bindings() {
  static constexpr auto                                 functions = prefixed_functions<Host, Prefix>();
  std::array<typename Adapter::Entry, functions.size()> result{};
  std::size_t                                           matched_traits{};
  std::size_t                                           index{};
#if defined(__clang__)
  static constexpr auto annotated = annotated_functions<Host>();
#endif
  template for (constexpr auto fn: functions) {
    constexpr auto member_sv = meta::identifier_of(fn);
    constexpr auto trait     = [] consteval {
      for (auto const& t: Traits)
        if (t.member.view() == member_sv) return t;
      return BindingTrait{};
    }();
    if constexpr (!trait.member.empty()) ++matched_traits;
    // Annotated extensions share the host registry, including those named Func_*.
#if defined(__clang__)
    if constexpr (ranges::contains(annotated, fn)) {
#else
    if constexpr (!annotations_of_type<ScriptFn>(fn).empty()) {
#endif
      if constexpr (!trait.member.empty()) binding_trait_error();
      constexpr auto count = meta::parameters_of(fn).size();
      result[index]        = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
    } else {
      constexpr auto exported_buf = trait.alias.empty() ? NameBuffer(member_sv.substr(Prefix.size)) : trait.alias;
      constexpr std::string_view exported{std::define_static_string(exported_buf.view()), exported_buf.size};
      result[index] = Adapter::template bind<Host, &[:fn:]>(exported, & [:fn:], trait.leaf, trait.numeric);
      if constexpr (requires(typename Adapter::Entry e) { e.dialects; }) result[index].dialects = trait.dialects;
    }
    ++index;
  }
  if (matched_traits != Traits.size()) binding_trait_error();
  attach_scalars<Host, Adapter>(std::span{result.data(), result.size()});
  sort_bindings(std::span{result.data(), result.size()});
  return result;
}

export template<class Enum, class Entry, auto MakeFn, auto Aliases = std::array<EnumAlias, 0>{}>
consteval auto collect_enum_constants() {
  static constexpr auto           items = std::define_static_array(meta::enumerators_of(^^Enum));
  std::array<Entry, items.size()> result{};
  std::size_t                     matched{};
  std::size_t                     index{};
  template for (constexpr auto item: items) {
    constexpr auto member_sv = meta::identifier_of(item);
    constexpr auto alias     = [] consteval {
      for (auto const& a: Aliases)
        if (a.member.view() == member_sv) return a.alias;
      return NameBuffer{};
    }();
    if constexpr (!alias.empty()) ++matched;
    constexpr auto attr = enum_attribute<Enum>(item);
    if constexpr (!alias.empty() && !attr.name.empty()) binding_trait_error();
    constexpr auto exported = static_binding_name<item, alias.empty() ? attr.name : alias>();
    result[index]           = MakeFn(exported, std::integral_constant<int, static_cast<int>([:item:])>{});
    if constexpr (requires(Entry e) { e.dialects; }) result[index].dialects = attr.dialects;
    ++index;
  }
  if (matched != Aliases.size()) binding_trait_error();
  return result;
}
}  // namespace engine::script
