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

  [[nodiscard]] constexpr auto view() const noexcept -> std::string_view { return {chars.data(), size}; }

  [[nodiscard]] constexpr auto empty() const noexcept -> bool { return size == 0; }
};

struct ScriptFn {
  DialectMask    dialects{std::to_underlying(Dialect::core)};
  NameBuffer     name{};
  bool           leaf{};
  NumericBinding numeric{NumericBinding::none};

  [[nodiscard]] constexpr auto effects(std::string_view exported) const noexcept -> Effects {
    return api_effects(exported, leaf, numeric);
  }

  constexpr ScriptFn() = default;

  constexpr ScriptFn(
    std::string_view alias,
    bool             is_leaf = false,
    NumericBinding   id      = NumericBinding::none,
    DialectMask      mask    = std::to_underlying(Dialect::core)
  ) noexcept:
    dialects(mask), name(alias), leaf(is_leaf), numeric(id) {}
};

struct ScriptConst {
  DialectMask dialects{std::to_underlying(Dialect::core)};
  NameBuffer  name{};
  constexpr ScriptConst() = default;

  constexpr ScriptConst(std::string_view alias, DialectMask mask = std::to_underlying(Dialect::core)) noexcept:
    dialects(mask), name(alias) {}
};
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

export template<class Enum, class Entry, auto MakeFn>
consteval auto collect_constants() {
  static constexpr auto           items = std::define_static_array(std::meta::enumerators_of(^^Enum));
  std::array<Entry, items.size()> result{};
  std::size_t                     index{};
  template for (constexpr auto item: items) {
    constexpr ScriptConst attr = [] consteval {
      auto const attrs = std::meta::annotations_of_with_type(item, ^^ScriptConst);
      return attrs.empty() ? ScriptConst{} : std::meta::extract<ScriptConst>(attrs.front());
    }();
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

export template<class Host, class Adapter>
consteval auto collect_bindings(DialectMask enabled) {
  static constexpr auto                                 functions = annotated_functions<Host>();
  BindingSet<typename Adapter::Entry, functions.size()> result{};
  template for (constexpr auto fn: functions) {
    constexpr auto attr  = std::meta::extract<ScriptFn>(std::meta::annotations_of_with_type(fn, ^^ScriptFn).front());
    constexpr auto count = std::meta::parameters_of(fn).size();
    if (enabled & attr.dialects)
      result.storage[result.count++] = binding_entry<Host, Adapter, fn>(std::make_index_sequence<count>{});
  }
  return result;
}
}  // namespace engine::script
