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

#ifndef __SCRIPT_H__
#define __SCRIPT_H__
import dnc.engine.world;
import dnc.engine.script;
import dnc.engine.script.bind;
import dnc.engine.native;
import dnc.engine.script.vm;
namespace gstd {

using type_data=::engine::script::TypeData;
using value=::engine::script::ScriptValue;
using function=::engine::script::NativeFunction;
using script_type_manager=::engine::script::TypeRegistry;
using script_machine=::engine::script::VirtualMachine;
using ::engine::script::callback;
using ::engine::script::LiteralBinding;
using ::engine::script::Leaf;
using ::engine::script::real_descriptor;
using ::engine::script::char_descriptor;
using ::engine::script::bool_descriptor;
using ::engine::script::to_mbcs;
using ::engine::script::to_wide;
using ::engine::script::NumericBinding;

double object_leaf(NumericBinding,void*,double const*,::engine::world::SlotGuard* guard=nullptr,unsigned tag=0);

double evaluate(NumericBinding id, double x, double y);


auto script_hooks() noexcept -> ::engine::script::VmRuntimeHooks;

class script_engine : public ::engine::script::CompiledScript {
public:
  class Installation : public CompiledScript::Installation {
  public:
    explicit Installation(::engine::script::Runtime& runtime): CompiledScript::Installation(runtime,script_hooks()) {}
  };
  script_engine(script_type_manager* types,std::string const& source,int count,function const* functions,
                ::engine::script::DialectProfile profile={}):CompiledScript(script_hooks()){
    (void)compile(*types,source,{functions,static_cast<std::size_t>(count)},{},profile);
  }
  script_engine(script_type_manager* types,std::vector<char> const& source,int count,function const* functions,
                ::engine::script::Cache cache={},::engine::script::DialectProfile profile={}):CompiledScript(script_hooks()){
    (void)compile(*types,source,{functions,static_cast<std::size_t>(count)},std::move(cache),profile);
    need_source=CompiledScript::need_source();
  }
  bool need_source{};
};

struct ScriptString {
  value cell;
};

struct BindingAdapter {
  static constexpr unsigned max_direct_args = ::engine::script::max_direct_args;
  using Entry = function;
  using Kind = ::engine::script::Kind;

  template<class T>
  static constexpr bool scalar = std::is_same_v<T, double> || std::is_same_v<T, float> ||
    std::is_same_v<T, int> || std::is_same_v<T, unsigned> || std::is_same_v<T, std::int64_t> ||
    std::is_same_v<T, bool>;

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
      return static_cast<Host*>(vm.data)->CreateRealArrayValue(result);
    else if constexpr (std::is_same_v<T, std::vector<value>>)
      return static_cast<Host*>(vm.data)->CreateValueArrayValue(result);
    else return static_cast<Host*>(vm.data)->CreateStringArrayValue(result);
  }

  template<class Host, auto fn, class R, class... Args>
  struct Thunk {
    template<class T>
    static constexpr bool context = std::is_same_v<T, Host&> || std::is_same_v<T, script_machine&>;
    static constexpr unsigned contexts = (0u + ... + unsigned(context<Args>));
    static constexpr unsigned arity = sizeof...(Args) - contexts;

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
    entry.leaf = attr.leaf;
        entry.effects = attr.effects(name);
    entry.return_kind = kind<R>();
    if constexpr (Call::arity <= max_direct_args && ((Call::template context<Args> || scalar<Args>) && ...) &&
                  (std::is_void_v<R> || scalar<R>))
      if (attr.leaf && attr.numeric == NumericBinding::none) entry.direct = Call::direct;
    return entry;
  }
};

template <int num>
class constant {
public:
	static value invoke(script_machine* machine, int argc, value const* argv)
	{
		return value(machine->get_engine()->get_real_type(), (double)num);
	}
 static constexpr LiteralBinding func{invoke,num};
};

} // namespace gstd

#endif
