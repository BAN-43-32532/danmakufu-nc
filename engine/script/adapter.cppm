export module dnc.engine.script.adapter;
import std;
import dnc.engine.script;
import dnc.engine.script.vm;

export namespace engine::script {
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

template<int Number>
constexpr auto dx_constant(std::string_view name) -> NativeFunction {
  return {
    name,
    LiteralBinding{[](VirtualMachine* vm, int, ScriptValue const*) {
    return ScriptValue(vm->get_engine()->get_real_type(), static_cast<double>(Number));
  }, Number},
    0
  };
}

template<class... Args>
struct Parameters {};

struct ScriptString {
  ScriptValue cell;
};

struct DxAdapter {
  [[nodiscard]] static bool has_objects(auto& host) noexcept { return host.objManager_ != nullptr; }

  static constexpr unsigned max_direct_args = ::engine::script::max_direct_args;
  using Entry                               = NativeFunction;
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
    if constexpr (std::is_same_v<T, bool>) return Kind::boolean;
    else if constexpr (scalar<T>) return Kind::real;
    else if constexpr (std::is_void_v<T> || std::is_same_v<T, ScriptValue>) return Kind::empty;
    else return Kind::array;
  }

  template<class T>
  static decltype(auto) decode(ScriptValue const& arg) {
    if constexpr (std::is_same_v<T, ScriptValue const&>) return (arg);
    else if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::wstring>) return arg.as_string();
    else if constexpr (std::is_same_v<T, bool>) return arg.as_boolean();
    else {
      static_assert(scalar<T>);
      return number<T>(arg.as_real());
    }
  }

  template<class Host, class T>
  static auto encode(VirtualMachine& vm, T result) -> ScriptValue {
    if constexpr (std::is_same_v<T, ScriptString>) return std::move(result.cell);
    else if constexpr (std::is_same_v<T, ScriptValue>) return result;
    else if constexpr (std::is_same_v<T, bool>) return ScriptValue(vm.get_engine()->get_boolean_type(), result);
    else if constexpr (scalar<T>) return ScriptValue(vm.get_engine()->get_real_type(), static_cast<double>(result));
    else if constexpr (std::is_same_v<T, std::wstring>) return ScriptValue(vm.get_engine()->get_string_type(), result);
    else if constexpr (std::is_same_v<T, std::vector<double>>)
      return static_cast<Host*>(vm.data)->CreateRealArrayValue(result);
    else if constexpr (std::is_same_v<T, std::vector<ScriptValue>>)
      return static_cast<Host*>(vm.data)->CreateValueArrayValue(result);
    else return static_cast<Host*>(vm.data)->CreateStringArrayValue(result);
  }

  template<class Host, auto fn, class Owner, class R, class... Args>
  struct Thunk {
    template<class T>
    static constexpr bool     context  = std::is_same_v<T, Host&> || std::is_same_v<T, VirtualMachine&>;
    static constexpr unsigned contexts = (0u + ... + unsigned(context<Args>));
    static constexpr unsigned arity    = sizeof...(Args) - contexts;

    template<class T, std::size_t I, class Input>
    static decltype(auto) argument(void* owner, VirtualMachine* vm, Input const* args) {
      static_assert(context<T> == (I < contexts), "Context parameters must precede script arguments");
      if constexpr (std::is_same_v<T, Host&>) return *static_cast<Host*>(owner);
      else if constexpr (std::is_same_v<T, VirtualMachine&>) {
        if constexpr (std::is_same_v<Input, ScriptValue>) return *vm;
        else return *static_cast<Host*>(owner)->machine_;
      } else if constexpr (std::is_same_v<Input, ScriptValue>) return decode<T>(args[I - contexts]);
      else return number<T>(args[I - contexts]);
    }

    template<class Input, std::size_t... I>
    static auto invoke(void* owner, VirtualMachine* vm, Input const* args, std::index_sequence<I...>) -> R {
      if constexpr (requires {
                      (static_cast<Owner*>(static_cast<Host*>(owner))->*fn)(argument<Args, I>(owner, vm, args)...);
                    })
        return (static_cast<Owner*>(static_cast<Host*>(owner))->*fn)(argument<Args, I>(owner, vm, args)...);
      else return (static_cast<Owner*>(static_cast<Host*>(owner))->*fn)({argument<Args, I>(owner, vm, args)...});
    }

    static auto boxed(VirtualMachine* vm, int, ScriptValue const* args) -> ScriptValue {
      if constexpr (std::is_void_v<R>) {
        invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
        return {};
      } else if constexpr (std::is_same_v<R, ScriptValue>) {
        return invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
      } else {
        auto result = invoke(vm->data, vm, args, std::index_sequence_for<Args...>{});
        if (vm->get_error()) return {};
        if constexpr (std::is_trivially_copyable_v<R>) return encode<Host>(*vm, result);
        else return encode<Host>(*vm, std::move(result));
      }
    }

    static auto direct(void* owner, double const* args) -> double {
      if constexpr (std::is_void_v<R>) {
        invoke(owner, nullptr, args, std::index_sequence_for<Args...>{});
        return 0.;
      } else return static_cast<double>(invoke(owner, nullptr, args, std::index_sequence_for<Args...>{}));
    }
  };

  template<class Host, auto fn, class Owner, class R, class... Inputs>
  static consteval auto
  bind(std::string_view name, R (Owner::*)(Inputs...), bool leaf = false, NumericBinding numeric = NumericBinding::none)
    -> Entry {
    if constexpr (sizeof...(Inputs) == 1 && (requires { typename std::remove_cvref_t<Inputs>::Signature; } && ...))
      return describe<Host, fn, Owner, R>(name, leaf, numeric, typename std::remove_cvref_t<Inputs>::Signature{}...);
    else return describe<Host, fn, Owner, R>(name, leaf, numeric, Parameters<Inputs...>{});
  }

  template<class Host, auto fn, class Owner, class R, class... Args>
  static consteval auto describe(std::string_view name, bool leaf, NumericBinding numeric, Parameters<Args...>)
    -> Entry {
    using Call = Thunk<Host, fn, Owner, R, Args...>;
    Entry entry(name, Call::boxed, Call::arity, numeric);
    entry.leaf        = leaf;
    entry.effects     = api_effects(name, leaf, numeric);
    entry.return_kind = kind<R>();
    if constexpr (
      Call::arity <= max_direct_args
      && ((Call::template context<Args> || scalar<Args>) && ...)
      && (std::is_void_v<R> || scalar<R>)
    )
      if (leaf && numeric == NumericBinding::none) entry.direct = Call::direct;
    return entry;
  }
};
}  // namespace engine::script
