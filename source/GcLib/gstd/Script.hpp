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

#pragma warning(disable : 4786) //STL Warning抑止
#pragma warning(disable : 4018) //signed と unsigned の数値を比較
#pragma warning(disable : 4244) //double' から 'float' に変換

//重複宣言チェックをしない
//#define __SCRIPT_H__NO_CHECK_DUPLICATED

//-------- 汎用
import dnc.engine.world;
import dnc.engine.script;
import dnc.engine.script.bind;
import dnc.engine.native;
namespace gstd {
class parser;

std::string to_mbcs(std::wstring const& s);
std::wstring to_wide(std::string const& s);

template <typename T>
class lightweight_vector {
public:
	unsigned length;
	unsigned capacity;
	T* at;

	lightweight_vector()
		: length(0)
		, capacity(0)
		, at(NULL)
	{
	}

	lightweight_vector(lightweight_vector const& source);

	~lightweight_vector()
	{
		if (at != NULL) {
			delete[] at;
		}
	}

	lightweight_vector& operator=(lightweight_vector const& source);

	void expand();

	void push_back(T value)
	{
		if (length == capacity)
			expand();
		at[length] = std::move(value);
		++length;
	}

	void pop_back()
	{
		--length;

		T temp;
		at[length] = temp;
	}

	void clear()
	{
		length = 0;
	}

	void release()
	{
		length = 0;
		if (at != NULL) {
			delete[] at;
			at = NULL;
			capacity = 0;
		}
	}

	unsigned size() const
	{
		return length;
	}

	T& operator[](unsigned i)
	{
		return at[i];
	}

	T const& operator[](unsigned i) const
	{
		return at[i];
	}

	T& back()
	{
		return at[length - 1];
	}

	T* begin()
	{
		return at;
	}

	void erase(T* pos);
	void insert(T* pos, T const& value);
};

template <typename T>
lightweight_vector<T>::lightweight_vector(lightweight_vector const& source)
{
	length = source.length;
	capacity = source.capacity;
	if (source.capacity > 0) {
		at = new T[source.capacity];
		for (int i = length - 1; i >= 0; --i)
			at[i] = source.at[i];
	} else {
		at = NULL;
	}
}

template <typename T>
lightweight_vector<T>& lightweight_vector<T>::operator=(lightweight_vector<T> const& source)
{
	if (at != NULL)
		delete[] at;
	length = source.length;
	capacity = source.capacity;
	if (source.capacity > 0) {
		at = new T[source.capacity];
		for (int i = length - 1; i >= 0; --i)
			at[i] = source.at[i];
	} else {
		at = NULL;
	}
	return *this;
}

template <typename T>
void lightweight_vector<T>::expand()
{
	if (capacity == 0) {
		// delete[] at;
		capacity = 4;
		at = new T[4];
	} else {
		capacity *= 2;
		T* n = new T[capacity];
		for (int i = length - 1; i >= 0; --i)
			n[i] = at[i];
		delete[] at;
		at = n;
	}
}

template <typename T>
void lightweight_vector<T>::erase(T* pos)
{
	--length;
	for (T* i = pos; i < at + length; ++i) {
		*i = *(i + 1);
	}
}

template <typename T>
void lightweight_vector<T>::insert(T* pos, T const& value)
{
	if (length == capacity) {
		unsigned pos_index = at ? static_cast<unsigned>(pos - at) : 0;
		expand();
		pos = at + pos_index;
	}
	for (T* i = at + length; i > pos; --i) {
		*i = *(i - 1);
	}
	*pos = value;
	++length;
}

//-------- ここから

class type_data {
public:
	enum type_kind {
		tk_real,
		tk_char,
		tk_boolean,
		tk_array
	};

	type_data(type_kind k, type_data* t = NULL)
		: kind(k)
		, element(t)
	{
	}

	type_data(type_data const& source)
		: kind(source.kind)
		, element(source.element)
	{
	}

	//デストラクタはデフォルトに任せる

	type_kind get_kind()
	{
		return kind;
	}

	type_data* get_element()
	{
		return element;
	}

private:
	type_kind kind;
	type_data* element;

	type_data& operator=(type_data const& source);
};

// Primitive descriptors have stable identity across all script type managers.
inline type_data real_descriptor(type_data::tk_real);
inline type_data char_descriptor(type_data::tk_char);
inline type_data bool_descriptor(type_data::tk_boolean);

class value {
  using Kind = ::engine::script::Kind;
  using Cell = ::engine::script::Value;
  Cell cell_;

  explicit value(Cell data): cell_(std::move(data)) {}

 public:
  value() = default;
  static auto from_cell(Cell data) {return value(std::move(data));}
  auto const& cell() const noexcept {return cell_;}
  void publish() const noexcept { cell_.publish(); }
  friend class ScriptClientBase;
  friend struct NativeCalls;
  auto pair(type_data* type,double x,double y) -> value { return value(cell_.pair(type,x,y)); }
  static value numbers(type_data* type, std::span<double const> data) {
    return value(Cell::numbers(type,data));
  }

  value(type_data*, double x): cell_(x) {}

  value(type_data*, bool x): cell_(x) {}

  value(type_data*, char32_t x): cell_(x) {}

  value(type_data*, wchar_t x): cell_(static_cast<char32_t>(x)) {}

  value(type_data* t, std::wstring const& v);

  bool has_data() const { return cell_.kind() != Kind::empty; }

  bool owns_array() const { return cell_.is_array(); }

  bool numeric() const { return cell_.is_real(); }

  double number() const { return cell_.real(); }

  void set(type_data*, double x) { cell_ = Cell(x); }

  void set(type_data*, bool x) { cell_ = Cell(x); }

  void append(type_data* t, value const& x) { cell_.append(t, x.cell_); }

  void concatenate(value const& x) { cell_.concat(x.cell_); }

  double as_real() const {
    if (numeric()) return number();
    return cell_.is_array() ? array_number() : static_cast<double>(cell_.scalar());
  }

  double   array_number() const;
  char32_t as_char() const;

  bool as_boolean() const {
    if (numeric()) return number() != 0.;
    return cell_.is_array() ? cell_.size() != 0 : cell_.scalar() != 0;
  }

  std::wstring as_string() const;

  unsigned length_as_array() const { return static_cast<unsigned>(cell_.size()); }

  value index_as_array(unsigned i) const { return value(cell_.at(i)); }

  void write_index(unsigned i, value const& x) { cell_.replace(i, x.cell_); }

  type_data* get_type() const {
    if (numeric()) return &real_descriptor;
    switch (cell_.kind()) {
    case Kind::character: return &char_descriptor;
    case Kind::boolean  : return &bool_descriptor;
    case Kind::array    : return static_cast<type_data*>(cell_.descriptor());
    default             : return nullptr;
    }
  }

  auto points() const { return cell_.points(); }
  auto hint() const { return cell_.name_hint(); }
  void remember(std::uint32_t slot) const {cell_.remember_name(slot);}

  bool numbers() const { return cell_.is_array() && cell_.element_kind() == Kind::real; }

  bool shares(value const& other) const { return cell_.shares(other.cell_); }

  void unique() { cell_.detach(); }
};

static_assert(sizeof(value) == 8);

class script_engine;
class script_machine;

typedef value (*callback)(script_machine* machine, int argc, value const* argv);

using ::engine::script::NumericBinding;

double object_leaf(NumericBinding,void*,double const*,::engine::world::SlotGuard* guard=nullptr,unsigned tag=0);

double evaluate(NumericBinding id, double x, double y);

struct LiteralBinding {
  callback fn;
  int      number;
};

// A leaf may mutate engine state but cannot suspend or enter another script.
struct Leaf {};
struct function {
  std::string_view name{};
  callback    func{};
  unsigned    arguments{};
  NumericBinding numeric{};
  bool        literal{}, leaf{};
	::engine::script::Effects effects{::engine::script::Effects::unknown()};
  int         number{};

  ::engine::script::Kind return_kind{::engine::script::Kind::empty};
  ::engine::script::DirectNumericFn direct{};

  ::engine::script::DialectMask dialects{std::to_underlying(::engine::script::Dialect::core)};
  constexpr function() = default;

  constexpr function(std::string_view key, callback fn, unsigned count, NumericBinding id = {}):
    name(key), func(fn), arguments(count), numeric(id), leaf(id!=NumericBinding::none && id!=NumericBinding::shot_a1), effects(::engine::script::api_effects(key,leaf,id)) {}

  constexpr function(std::string_view key, callback fn, unsigned count, Leaf):
    name(key), func(fn), arguments(count), leaf(true), effects(::engine::script::api_effects(key,true,{})) {}

  constexpr function(std::string_view key, LiteralBinding binding, unsigned count):
    name(key), func(binding.fn), arguments(count), literal(true), number(binding.number) {}
};

class script_type_manager {
public:
	script_type_manager();

	type_data* get_real_type()
	{
		return real_type;
	}

	type_data* get_char_type()
	{
		return char_type;
	}

	type_data* get_boolean_type()
	{
		return boolean_type;
	}

	type_data* get_string_type()
	{
		return string_type;
	}

	type_data* get_array_type(type_data* element);

private:
	script_type_manager(script_type_manager const&);
	script_type_manager& operator=(script_type_manager const& source);

	std::unordered_map<type_data*, type_data*> arrays_;
    std::mutex types_lock_;
	std::list<type_data> types; //中身のポインタを使うのでアドレスが変わらないようにlist
	type_data* real_type;
	type_data* char_type;
	type_data* boolean_type;
	type_data* string_type;
    type_data *reals_, *booleans_, *strings_;
};

class script_engine {
public:
	script_engine(script_type_manager* a_type_manager, std::string const& source, int funcc, function const* funcv, ::engine::script::DialectProfile profile={});
	script_engine(script_type_manager* a_type_manager, std::vector<char> const& source, int funcc, function const* funcv, ::engine::script::Cache cache={}, ::engine::script::DialectProfile profile={});
	virtual ~script_engine();

	void* data; //クライアント用空間

	bool get_error()
	{
		return error;
	}

	std::wstring& get_error_message()
	{
		return error_message;
	}

	int get_error_line()
	{
		return error_line;
	}

	script_type_manager* get_type_manager()
	{
		return type_manager;
	}

	//compatibility
	type_data* get_real_type()
	{
		return type_manager->get_real_type();
	}

	type_data* get_char_type()
	{
		return type_manager->get_char_type();
	}

	type_data* get_boolean_type()
	{
		return type_manager->get_boolean_type();
	}

	type_data* get_array_type(type_data* element)
	{
		return type_manager->get_array_type(element);
	}

	type_data* get_string_type()
	{
		return type_manager->get_string_type();
	}

#ifndef _MSC_VER
private:
#endif

	//コピー、代入演算子の自動生成を無効に
	script_engine(script_engine const& source);
	script_engine& operator=(script_engine const& source);

	//エラー
	bool error;
	std::wstring error_message;
	int error_line;

	//型
	script_type_manager* type_manager;

	//中間コード
	using command_kind=::engine::script::Op;
 using enum ::engine::script::Op;
 struct block;

	struct code {
		command_kind command;
		int line; //ソースコード上の行
		value data; //pc_push_valueでpushするデータ

		union {
			struct
			{
				int level; //assign/push_variableの変数の環境位置
				unsigned variable; //assign/push_variableの変数のインデックス
			};
			struct
			{
				block* sub; //call/call_and_push_resultの飛び先
				unsigned arguments; //call/call_and_push_resultの引数の数
			};
			struct
			{
				int ip; //loop_backの戻り先
			};
		};

		code()
		{
		}

		code(int the_line, command_kind the_command)
			: line(the_line)
			, command(the_command)
		{
		}

		code(int the_line, command_kind the_command, int the_level, unsigned the_variable)
			: line(the_line)
			, command(the_command)
			, level(the_level)
			, variable(the_variable)
		{
		}

		code(int the_line, command_kind the_command, block* the_sub, int the_arguments)
			: line(the_line)
			, command(the_command)
			, sub(the_sub)
			, arguments(the_arguments)
		{
		}

		code(int the_line, command_kind the_command, int the_ip)
			: line(the_line)
			, command(the_command)
			, ip(the_ip)
		{
		}

		code(int the_line, command_kind the_command, value const& the_data)
			: line(the_line)
			, command(the_command)
			, data(the_data)
		{
		}
	};

	enum block_kind {
		bk_normal,
		bk_loop,
		bk_sub,
		bk_function,
		bk_microthread
	};

	friend struct block;

	typedef lightweight_vector<code> codes_t;

	struct block {
		int level;
		int arguments;
		std::string name;
		callback func;
		bool externalBinding{}, leaf{};
		::engine::script::Effects effects{};
		NumericBinding numeric{};
        ::engine::script::Kind return_kind{::engine::script::Kind::empty};
        ::engine::script::DirectNumericFn direct{};
 bool literal{};
 int number{};
		codes_t codes;
 unsigned id{};
 std::uint16_t local_slots{};
 bool fast{}, borrowed{}, scalar_task{};
 std::span<::engine::script::Instruction const> body;
		block_kind kind;

		block(int the_level, block_kind the_kind)
			: level(the_level)
			, arguments(0)
			, name()
			, func(NULL)
			, codes()
			, kind(the_kind)
		{
		}
	};

	::engine::script::Program program;
 ::engine::script::Native native;
public:
 // One compatibility installation, borrowed by the loader until it joins.
 class Installation {
   friend class script_engine;
   static inline ::engine::script::Runtime* active{};
   ::engine::script::Runtime* previous;
 public:
   explicit Installation(::engine::script::Runtime& runtime):previous(std::exchange(active,&runtime)){}
   Installation(Installation const&)=delete;
   ~Installation(){ active=previous; }
 };
 static auto* script_sequence() noexcept {
   return Installation::active ? &Installation::active->script_id : nullptr;
 }
 static std::wstring_view directory(){
   return Installation::active ? std::wstring_view(Installation::active->directory) : std::wstring_view{};
 }
 ::engine::script::Jit jit{};
 bool need_source{};
 static void prime_cache();
 auto native_stats() const { return native.stats(); }
private:
 std::vector<block*> targets;
 // Built on the loading thread before publication. Never write another thread's Profile.
 std::vector<std::string> leaf_names;
 std::vector<value> constants;
 void lower();
 void link(bool cached);
 std::vector<block> restored; // IR supplies the exact capacity before any pointers escape.
 std::deque<block> blocks; // Appending a block preserves earlier addresses.
	block* main_block;
	std::map<std::string, block*, std::less<>> events;

	block* new_block(int level, block_kind kind)
	{
		if (restored.capacity()) return &restored.emplace_back(level,kind);
		return &blocks.emplace_back(level,kind);
	}

	friend class parser;
	friend class script_machine;
    friend struct RegionCall;
    friend struct NativeCalls;
};

class script_machine {
public:
	script_machine(script_engine* the_engine);
	virtual ~script_machine();

	void* data; //クライアント用空間

	void run();
	void call(std::string_view event_name, script_engine::block* event = nullptr);
    value coordinates_;
    bool listens() const noexcept {return listener_!=nullptr;}
    void notify(){if(listener_)call({},listener_);}
    auto data_pc() -> std::size_t {
        if (native_pc_ != ~0u) return native_pc_;
        auto* frame = threads[current_thread_index];
        return static_cast<std::size_t>(frame->sub->body.data() + frame->ip - engine->program.code.data());
    }
    auto& data_sites() { return sites_.at(data_pc()); }
    auto& data_field_site() { return sites_.field_at(data_pc()); }
	void resume();

	void stop()
	{
		finished = true;
		stopped = true;
	}

	bool get_stopped()
	{
		return stopped;
	}

	bool get_resuming()
	{
		return resuming;
	}

	bool get_error()
	{
		return error;
	}

	std::wstring& get_error_message()
	{
		return error_message;
	}

	int get_error_line()
	{
		return error_line;
	}

	void raise_error(std::wstring const& message)
	{
		error = true;
		error_message = message;
		finished = true;
	}
	void terminate(std::wstring const& message)
	{
		bTerminate = true;
		error = true;
		error_message = message;
		finished = true;
	}

	script_engine* get_engine()
	{
		return engine;
	}

	bool has_event(std::string event_name);

	int get_current_line();

	int get_thread_count() { return threads.size(); }

private:
	script_machine();
	script_machine(script_machine const& source);
	script_machine& operator=(script_machine const& source);

	script_engine* engine;
    script_engine::block* listener_{};
    ::engine::world::CallSites<value> sites_;
    friend struct NativeCalls;
    std::uint32_t native_pc_{~0u};

	bool error;
	std::wstring error_message;
	int error_line;

	bool bTerminate;

 using variables_t=::engine::script::Slots<value>;
 using stack_t=variables_t;
 using environment=::engine::script::FlatTask<value,script_engine::block>;
 ::engine::script::FramePool<environment> arena;
public:
 using RetiredFrames=::engine::script::FramePool<environment>::Retired;
 // Only the window thread owns a post-present budget. Loading and
 // headless machines tear down synchronously on their owning threads.
 static inline thread_local RetiredFrames* retirement{};
private:
 std::vector<environment*> call_start_parent_environment_list;
 environment* first_using_environment{};
	environment* new_environment(environment* parent, script_engine::block* b);

	using threads_t = ::engine::script::TaskQueue<environment>;

	threads_t threads;
	unsigned current_thread_index;
	bool finished;
	bool stopped = false;
	bool resuming;

    void yield() {
      current_thread_index = current_thread_index ? current_thread_index - 1 : threads.size() - 1;
    }

    void advance(bool profiling);
};

struct ScriptString {
  value cell;
};

struct BindingAdapter {
  static constexpr unsigned max_direct_args = 9;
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
