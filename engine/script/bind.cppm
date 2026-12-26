export module dnc.engine.script.bind;
import std;
import dnc.engine.script;
export import dnc.engine.script.dialect;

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
    std::ranges::copy(sv, chars.begin());
  }

  constexpr NameBuffer(char const* s) noexcept: NameBuffer(std::string_view{s}) {}

  [[nodiscard]] constexpr auto view() const noexcept -> std::string_view { return {chars.data(), size}; }

  [[nodiscard]] constexpr auto empty() const noexcept -> bool { return size == 0; }
};

struct ScriptFn {
  DialectMask    dialects{std::to_underlying(Dialect::core)};
  NameBuffer     name{};
  bool           leaf{};
  NumericBinding numeric{NumericBinding::none};

  bool           has_effects{};
  Effects        explicit_effects{};

  [[nodiscard]] constexpr auto effects(std::string_view exported) const noexcept -> Effects {
    return has_effects ? explicit_effects : api_effects(exported, leaf, numeric);
  }

  // Negative counts use the upstream convention -(minimum + 1) for variadic callbacks.
  int arity{};
  constexpr ScriptFn() = default;

  constexpr ScriptFn(
    std::string_view alias,
    bool             is_leaf = false,
    NumericBinding   id      = NumericBinding::none,
    DialectMask      mask    = std::to_underlying(Dialect::core),
    int count = 0
  ) noexcept:
    dialects(mask), name(alias), leaf(is_leaf), numeric(id), arity(count) {}

  constexpr ScriptFn(std::string_view alias, bool is_leaf, NumericBinding id, DialectMask mask,
                     Effects fx, int count = 0) noexcept:
    dialects(mask), name(alias), leaf(is_leaf), numeric(id), has_effects(true), explicit_effects(fx), arity(count) {}
};

struct ScriptConst {
  DialectMask dialects{std::to_underlying(Dialect::core)};
  NameBuffer  name{};
  constexpr ScriptConst() = default;

  constexpr ScriptConst(std::string_view alias, DialectMask mask = std::to_underlying(Dialect::core)) noexcept:
    dialects(mask), name(alias) {}
};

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
constexpr auto binding_conflict(Entry const& left, Entry const& right) -> bool {
  return left.name == right.name
      && (left.arguments == right.arguments || (left.variadic && left.arguments < right.arguments)
          || (right.variadic && right.arguments < left.arguments));
}

template<class Entry>
consteval void sort_bindings(std::span<Entry> entries) {
  std::ranges::sort(entries, binding_less<Entry>);
  // Sorted by minimum arity, a variadic binding overlaps every following namesake.
  if (std::ranges::adjacent_find(entries, binding_conflict<Entry>) != entries.end()) binding_trait_error();
}
}  // namespace engine::script

namespace engine::script {
template<std::meta::info member, NameBuffer Alias>
consteval auto static_binding_name() -> std::string_view {
  constexpr NameBuffer buf = Alias.empty() ? NameBuffer(std::meta::identifier_of(member)) : Alias;
  return {std::define_static_string(buf.view()), buf.size};
}

template<class Host>
consteval auto annotated_functions() {
  std::vector<std::meta::info> functions;
  for (auto fn: std::meta::members_of(^^Host, std::meta::access_context::unchecked()))
    if (std::meta::is_function(fn) && !std::meta::annotations_of_with_type(fn, ^^ScriptFn).empty())
      functions.push_back(fn);
  return std::define_static_array(functions);
}

template<class Host, class Adapter, std::meta::info fn, std::size_t... I>
consteval auto binding_entry(std::index_sequence<I...>) {
  [[maybe_unused]] static constexpr auto params = std::define_static_array(std::meta::parameters_of(fn));
  constexpr auto attr  = std::meta::extract<ScriptFn>(std::meta::annotations_of_with_type(fn, ^^ScriptFn).front());
  auto           entry = Adapter::template make<
    Host,
    &[:fn:], typename
     [:std::meta::return_type_of(fn):], typename
     [:std::meta::type_of(params[I]):]...>(static_binding_name<fn, attr.name>(), attr);
  if constexpr (requires { entry.dialects; }) entry.dialects = attr.dialects;
  return entry;
}

consteval auto constant_attribute(std::meta::info item) -> ScriptConst {
  auto const attrs = std::meta::annotations_of_with_type(item, ^^ScriptConst);
  if (attrs.size() > 1) binding_trait_error();
  return attrs.empty() ? ScriptConst{} : std::meta::extract<ScriptConst>(attrs.front());
}

export template<class Enum, class Entry, auto MakeFn>
consteval auto collect_constants() {
  static constexpr auto           items = std::define_static_array(std::meta::enumerators_of(^^Enum));
  std::array<Entry, items.size()> result{};
  std::size_t                     index{};
  template for (constexpr auto item: items) {
    constexpr auto attr = constant_attribute(item);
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
    constexpr auto count = std::meta::parameters_of(fn).size();
    result[index++]      = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
  }
  sort_bindings(std::span{result.data(), result.size()});
  return result;
}

export template<class Entry, std::size_t N>
struct BindingSet {
  std::array<Entry, N> storage{};
  std::size_t          count{};

  constexpr auto begin() const noexcept { return storage.begin(); }

  constexpr auto end() const noexcept { return begin() + count; }

  constexpr auto size() const noexcept -> std::size_t { return count; }

  constexpr auto data() const noexcept { return storage.data(); }

  constexpr auto operator[](std::size_t i) const noexcept -> Entry const& { return storage[i]; }
};

export template<class Enum, class Entry, auto MakeFn>
consteval auto collect_constants(DialectMask enabled) {
  static constexpr auto items = std::define_static_array(std::meta::enumerators_of(^^Enum));
  BindingSet<Entry, items.size()> result{};
  template for (constexpr auto item: items) {
    constexpr auto attr = constant_attribute(item);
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
    constexpr auto attr  = std::meta::extract<ScriptFn>(std::meta::annotations_of_with_type(fn, ^^ScriptFn).front());
    constexpr auto count = std::meta::parameters_of(fn).size();
    if (enabled & attr.dialects)
      result.storage[result.count++] = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
  }
  if (!first.empty()) {
    // GCC enumerates the imported methods in reverse declaration order.
    // Orient the table by its historical first binding and validate a sorted copy.
    auto entries = std::span{result.storage.data(), result.count};
    if (entries.empty()) binding_trait_error();
    if (entries.back().name == first) std::ranges::reverse(entries);
    if (entries.front().name != first) binding_trait_error();
    auto checked = result;
    sort_bindings(std::span{checked.storage.data(), checked.count});
  } else sort_bindings(std::span{result.storage.data(), result.count});
  return result;
}

template<class Host, NameBuffer Prefix>
consteval auto prefixed_functions() {
  std::vector<std::meta::info> functions;
  constexpr auto               prefix = Prefix.view();
  for (auto fn: std::meta::members_of(^^Host, std::meta::access_context::unchecked())) {
    if (!std::meta::is_function(fn) || !std::meta::has_identifier(fn)) continue;
    if (std::meta::identifier_of(fn).starts_with(prefix)
        || !std::meta::annotations_of_with_type(fn, ^^ScriptFn).empty()) functions.push_back(fn);
  }
  return std::define_static_array(functions);
}

export template<class Host, class Adapter, NameBuffer Prefix, auto Traits>
consteval auto collect_prefixed_bindings() {
  static constexpr auto                                 functions = prefixed_functions<Host, Prefix>();
  std::array<typename Adapter::Entry, functions.size()> result{};
  std::size_t                                           matched_traits{};
  std::size_t                                           index{};
  template for (constexpr auto fn: functions) {
    constexpr auto member_sv = std::meta::identifier_of(fn);
    constexpr auto trait     = [] consteval {
      for (auto const& t: Traits)
        if (t.member.view() == member_sv) return t;
      return BindingTrait{};
    }();
    if constexpr (!trait.member.empty()) ++matched_traits;
    // Annotated extensions share the host registry, including those named Func_*.
    if constexpr (!std::meta::annotations_of_with_type(fn, ^^ScriptFn).empty()) {
      if constexpr (!trait.member.empty()) binding_trait_error();
      constexpr auto count = std::meta::parameters_of(fn).size();
      result[index] = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
    } else {
      constexpr auto exported_buf = trait.alias.empty() ? NameBuffer(member_sv.substr(Prefix.size)) : trait.alias;
      constexpr std::string_view exported{std::define_static_string(exported_buf.view()), exported_buf.size};
      result[index] = Adapter::template bind<Host, &[:fn:]>(exported, & [:fn:], trait.leaf, trait.numeric);
      if constexpr (requires(typename Adapter::Entry e) { e.dialects; }) result[index].dialects = trait.dialects;
    }
    ++index;
  }
  if (matched_traits != Traits.size()) binding_trait_error();
  sort_bindings(std::span{result.data(), result.size()});
  return result;
}

export template<class Enum, class Entry, auto MakeFn, auto Aliases = std::array<EnumAlias, 0>{}>
consteval auto collect_enum_constants() {
  static constexpr auto           items = std::define_static_array(std::meta::enumerators_of(^^Enum));
  std::array<Entry, items.size()> result{};
  std::size_t                     matched{};
  std::size_t                     index{};
  template for (constexpr auto item: items) {
    constexpr auto member_sv = std::meta::identifier_of(item);
    constexpr auto alias     = [] consteval {
      for (auto const& a: Aliases)
        if (a.member.view() == member_sv) return a.alias;
      return NameBuffer{};
    }();
    if constexpr (!alias.empty()) ++matched;
    constexpr auto attr = constant_attribute(item);
    if constexpr (!alias.empty() && !attr.name.empty()) binding_trait_error();
    constexpr auto exported = static_binding_name<item, alias.empty() ? attr.name : alias>();
    result[index] = MakeFn(exported, std::integral_constant<int, static_cast<int>([:item:])>{});
    if constexpr (requires(Entry e) { e.dialects; }) result[index].dialects = attr.dialects;
    ++index;
  }
  if (matched != Aliases.size()) binding_trait_error();
  return result;
}
}  // namespace engine::script
