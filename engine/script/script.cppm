export module dnc.engine.script;
import std;
import dnc.engine.core.callback;

namespace chrono = std::chrono;
namespace ranges = std::ranges;

export namespace engine::script {
static_assert(
  std::numeric_limits<double>::is_iec559 && sizeof(double) == 8 && std::numeric_limits<double>::digits == 53
);

// Spill pages stay with the frame pool until retirement. A recycled
// frame keeps its high-water capacity, and each growth moves its live cells.
template<class Cell>
struct SlotPages {
  static constexpr auto          capacity = std::size_t{16} * 1024 / sizeof(Cell);
  std::vector<std::vector<Cell>> pages;
  std::size_t                    used{capacity};

  auto take(std::size_t count) -> Cell* {
    if (!count) return nullptr;
    if (count > capacity - used) {
      pages.emplace_back(ranges::max(capacity, count));
      used = 0;
    }
    auto* result = pages.back().data() + used;
    used         = ranges::min(capacity, used + count);
    return result;
  }

  auto retire(SlotPages& target) -> void {
    for (auto& page: pages) target.pages.push_back(std::move(page));
    pages.clear();
    used = capacity;
  }
};

// One cache line of slots per operand stack and local frame before spill.
// Keeping the spill area on the free list amortizes repeated script calls.
template<class Cell>
class Slots {
  static constexpr unsigned    local_size = 64 / sizeof(Cell);
  std::array<Cell, local_size> local_{};
  SlotPages<Cell>*             spill_{};

 public:
  unsigned length{}, capacity{local_size};
  Cell*    at{local_.data()};
  Slots() = default;

  auto bind(SlotPages<Cell>& pool) noexcept -> void { spill_ = &pool; }

  using Element                          = Cell;
  Slots(Slots const&)                    = delete;
  auto operator=(Slots const&) -> Slots& = delete;

  auto expand(unsigned need = 0) -> void {
    auto const size = ranges::max(need, capacity * 2);
    auto*      next = spill_->take(size);
    for (unsigned i = 0; i < length; ++i) next[i] = std::move(at[i]);
    capacity = size;
    at       = next;
  }

  auto push_back(Cell x) -> void {
    if (length == capacity) expand();
    at[length++] = std::move(x);
  }

  auto pop_back() -> void {
    auto& cell = at[--length];
    if constexpr (requires {
                    cell.clear();
                    cell.is_heap();
                  })
      cell.clear();
    else cell = Cell{};
  }

  auto clear() -> void {
    while (length) pop_back();
  }

  auto back() noexcept -> Cell& { return at[length - 1]; }

  auto operator[](unsigned i) noexcept -> Cell& { return at[i]; }
};

// Nested notifications repeatedly insert at the same logical position.
// Keep the unused capacity at that cursor so a burst moves each displaced
// task once. No task frame moves, and logical indices survive reallocation.
template<class T>
class TaskQueue {
  std::vector<T*> rows_;
  std::size_t     gap_{}, length_{};

  auto seek(std::size_t at) -> void {
    auto spare = rows_.size() - length_;
    if (!spare) {
      gap_ = at;
      return;
    }
    if (gap_ > at)
      ranges::move_backward(
        std::span{rows_}.subspan(at, gap_ - at), std::span{rows_}.subspan(gap_ + spare).begin()
      );
    else if (gap_ < at)
      ranges::move(std::span{rows_}.subspan(gap_ + spare, at - gap_), std::span{rows_}.subspan(gap_).begin());
    gap_ = at;
  }

 public:
  auto size() const noexcept -> std::size_t { return length_; }

  auto capacity() const noexcept -> std::size_t { return rows_.size(); }

  auto operator[](this auto& queue, std::size_t i) noexcept -> decltype(auto) {
    return queue.rows_[i < queue.gap_ ? i : i + queue.rows_.size() - queue.length_];
  }

  auto clear() noexcept -> void { gap_ = length_ = 0; }

  auto insert(std::size_t index, T* task) -> void {
    if (rows_.size() == length_) {
      // Reserve the first child positions together with the root. A short
      // first turn needs neither a second queue allocation nor a frame copy.
      rows_.resize(length_ ? length_ * 2 : 8);
      gap_ = length_;
    }
    seek(index);
    rows_[gap_++] = task;
    ++length_;
  }

  auto erase(std::size_t index) -> void {
    if (length_ == rows_.size()) gap_ = index;
    else seek(index);
    --length_;
  }
};

// A child keeps its lexical parent alive, including across suspension. Never
// relocate a live frame: upvalues and reentrant native calls borrow its slots.
template<class Cell, class Block>
struct FlatTask {
  FlatTask *       parent{}, *next{};
  Block*           sub{};
  int              ref_count{};
  unsigned         ip{};
  bool             has_result{}, awaiting_result{};
  Slots<Cell>      variables, stack;
  Slots<FlatTask*> display;

  auto reserve_locals(unsigned need) -> void {
    if (need > variables.capacity) variables.expand(need);
  }

  // The prologue only consumes consecutive fresh parameters. A duplicate
  // name, nonlocal assignment or different prologue resumes at its own PC.
  auto take(Slots<Cell>& source, unsigned count, auto assign, bool function = false) -> void {
    // The result slot also exists in a zero-argument function with no return statement.
    if (function && !variables.length) variables.push_back(Cell{});
    if (!count) return;
    auto     callee = sub->body;
    auto*    args   = source.at + source.length - count;
    unsigned k      = 0;
    while (k < count
           && variables.length < variables.capacity
           && k < callee.size()
           && callee[k].command == assign
           && callee[k].operand == sub->level
           && callee[k].arg == variables.length) {
      variables.push_back(std::move(args[k]));
      ++k;
    }
    ip = k;
    for (unsigned i = count; i > k; --i) stack.push_back(std::move(args[i - 1]));
    source.length -= count;
  }

  auto inherit(FlatTask* caller, unsigned callee_level, FlatTask* root) -> void {
    parent         = caller;
    display.length = 0;
    if (!caller) return;
    if (callee_level == 1) {
      display.at[0]  = root;
      display.length = 1;
      return;
    }
    auto const level = caller->sub->level;
    auto const n     = caller->display.length;
    while (display.capacity <= level || display.capacity < n) display.expand();
    ranges::copy_n(caller->display.at, static_cast<std::ptrdiff_t>(n), display.at);
    if (n < level) ranges::fill(display.at + n, display.at + level, nullptr);
    display.at[level] = caller;
    display.length    = ranges::max(static_cast<unsigned>(n), static_cast<unsigned>(level + 1));
  }

  auto owner(unsigned level) noexcept -> FlatTask* {
    if (level == sub->level) return this;
    return level < display.length ? display[level] : nullptr;
  }
};

template<class Frame>
class FramePool {
  static constexpr auto per_page = std::size_t{16} * 1024 / sizeof(Frame);
  static_assert(per_page > 0);
  using Page = std::array<Frame, per_page>;
  std::vector<std::unique_ptr<Page>> pages_;
  std::size_t                        next_{per_page};
  Frame*                             free_{};
  using Cells = SlotPages<typename decltype(Frame::variables)::Element>;
  Cells             cells_;
  SlotPages<Frame*> displays_;

 public:
  class Retired {
    friend class FramePool;
    Cells                              cells_;
    SlotPages<Frame*>                  displays_;
    std::vector<std::unique_ptr<Page>> pages_;

   public:
    auto drain_one() noexcept -> bool {
      if (!pages_.empty()) pages_.pop_back();
      else if (!cells_.pages.empty()) cells_.pages.pop_back();
      else if (!displays_.pages.empty()) displays_.pages.pop_back();
      else return false;
      return true;
    }
  };

  auto retire(Retired& queue) -> void {
    cells_.retire(queue.cells_);
    displays_.retire(queue.displays_);
    for (auto& page: pages_) queue.pages_.push_back(std::move(page));
    pages_.clear();
    next_ = per_page;
    free_ = nullptr;
  }

  auto acquire() -> Frame* {
    if (free_) {
      auto* f = free_;
      free_   = f->next;
      return f;
    }
    if (next_ == per_page) {
      pages_.push_back(std::make_unique<Page>());
      next_ = 0;
    }
    auto* f = &(*pages_.back())[next_++];
    f->variables.bind(cells_);
    f->stack.bind(cells_);
    f->display.bind(displays_);
    return f;
  }

  auto pages() const noexcept -> std::size_t { return pages_.size() + cells_.pages.size() + displays_.pages.size(); }

  auto recycle(Frame* f) -> void {
    f->variables.clear();
    f->stack.clear();
    f->next = free_;
    free_   = f;
  }
};

// Shared native leaf ABI: target [0,24), argument count [24,30), flags [30,32).
inline constexpr unsigned max_direct_args     = 9;
inline constexpr unsigned max_generic_args    = 8;
inline constexpr unsigned max_arithmetic_args = 2;

struct LeafMeta {
  static constexpr unsigned target_bits    = 24;
  static constexpr unsigned argc_bits      = 6;
  static constexpr unsigned target_mask    = (1u << target_bits) - 1;
  static constexpr unsigned argc_mask      = (1u << argc_bits) - 1;
  static constexpr unsigned arithmetic_bit = 1u << (target_bits + argc_bits);
  static constexpr unsigned discard_bit    = arithmetic_bit << 1u;

  static constexpr auto encode(unsigned target, unsigned argc, bool arithmetic, bool discard) noexcept -> unsigned {
    return target | (argc << target_bits) | (arithmetic ? arithmetic_bit : 0u) | (discard ? discard_bit : 0u);
  }

  static constexpr auto arguments(unsigned meta) noexcept -> unsigned { return (meta >> target_bits) & argc_mask; }
};

enum class NumericBinding : unsigned char {
  none,
  min,
  max,
  log,
  log10,
  sin,
  cos,
  tan,
  asin,
  acos,
  atan,
  power,
  atan2,
  get_x,
  get_y,
  get_speed,
  get_angle,
  set_x,
  set_y,
  set_speed,
  set_angle,
  shot_a1,
  deleted,
  render_z,
  alpha,
  scale,
  position,
  priority,
  vertex,
  render_x_set,
  render_y_set,
  player_x,
  player_y
};

enum class Kind : std::uint8_t { real, boolean, character, array, empty, integer };
struct ArrayStorage;

class Value {
 public:
  // Tagged values reserve the high 16 bits. Win64 user addresses fit in 48 bits.
  static constexpr std::uint64_t integer_tag      = 0xfff9000000000000ULL;
  static constexpr std::uint64_t wide_integer_tag = 0xfffa000000000000ULL;
  static constexpr std::uint64_t empty_tag        = 0xfffb000000000000ULL;
  static constexpr std::uint64_t boolean_tag      = 0xfffc000000000000ULL;
  static constexpr std::uint64_t character_tag    = 0xfffd000000000000ULL;
  static constexpr std::uint64_t inline_array_tag = 0xfffe000000000000ULL;
  static constexpr std::uint64_t heap_array_tag   = 0xffff000000000000ULL;

 private:
  // Numeric NaNs overlapping tags are normalised only on ingress.
  static constexpr std::uint64_t payload = (1ULL << 48u) - 1ULL;
  std::uint64_t                  bits_   = empty_tag;

  [[nodiscard]] auto storage() const noexcept -> ArrayStorage* {
    return std::bit_cast<ArrayStorage*>(static_cast<std::uintptr_t>(bits_ & payload));
  }

  [[nodiscard]] auto inline_empty() const noexcept -> bool { return is_array() && !is_heap(); }

  struct WideInteger {
    std::int64_t         value;
    std::atomic_uint32_t references{1};
  };

  [[nodiscard]] auto wide() const noexcept -> WideInteger* {
    return std::bit_cast<WideInteger*>(static_cast<std::uintptr_t>(bits_ & payload));
  }

  auto retain() const noexcept -> void;
  auto release() const noexcept -> void;
  explicit Value(std::unique_ptr<ArrayStorage> data) noexcept;

 public:
  Value() noexcept = default;

  // Native transfers use valid, normalized cells. A borrowed cell must be
  // disarmed with into_raw() before the scoped wrapper is destroyed.
  static auto from_raw(std::uint64_t bits) noexcept -> Value {
    Value cell;
    cell.bits_ = bits;
    return cell;
  }

  auto into_raw() noexcept -> std::uint64_t { return std::exchange(bits_, empty_tag); }

  static auto release_raw(std::uint64_t bits) noexcept -> void { [[maybe_unused]] auto const released{from_raw(bits)}; }

  explicit Value(double x) noexcept: bits_(std::bit_cast<std::uint64_t>(x)) {
    if (bits_ >= integer_tag) bits_ = 0x7ff8000000000000ULL;
  }

  explicit Value(std::int64_t x) {
    constexpr std::int64_t bound{1ULL << 47u};
    if (x >= -bound && x < bound) {
      bits_ = integer_tag | (static_cast<std::uint64_t>(x) & payload);
    } else {
      auto const address = std::uint64_t{std::bit_cast<std::uintptr_t>(new WideInteger{x})};
      if (address > payload) std::terminate();
      bits_ = wide_integer_tag | address;
    }
  }

  explicit Value(bool x) noexcept: bits_(boolean_tag | static_cast<std::uint64_t>(x)) {}

  explicit Value(char32_t x) noexcept: bits_(character_tag | x) {}

  Value(Value const& x) noexcept: bits_(x.bits_) {
    if (is_heap()) retain();
  }

  Value(Value&& x) noexcept: bits_(std::exchange(x.bits_, empty_tag)) {}

  ~Value() {
    if (is_heap()) release();
  }

  auto operator=(Value const& other) noexcept -> Value& {
    if (this == &other) return *this;
    if (!is_heap() && !other.is_heap()) {
      bits_ = other.bits_;
      return *this;
    }
    auto const next = other.bits_;
    if (other.is_heap()) other.retain();
    if (is_heap()) release();
    bits_ = next;
    return *this;
  }

  auto operator=(Value&& other) noexcept -> Value& {
    if (this == &other) return *this;
    auto const next = std::exchange(other.bits_, empty_tag);
    if (is_heap()) release();
    bits_ = next;
    return *this;
  }

  auto clear() noexcept -> void {
    if (is_heap()) release();
    bits_ = empty_tag;
  }

  [[nodiscard]] auto shares(Value const& other) const noexcept -> bool { return bits_ == other.bits_; }

  [[nodiscard]] auto is_array() const noexcept -> bool { return bits_ >= inline_array_tag; }

  [[nodiscard]] auto is_integer() const noexcept -> bool { return bits_ >= integer_tag && bits_ < empty_tag; }

  [[nodiscard]] auto boxed_integer() const noexcept -> bool { return (bits_ & ~payload) == wide_integer_tag; }

  [[nodiscard]] auto is_heap() const noexcept -> bool { return bits_ >= heap_array_tag || boxed_integer(); }

  [[nodiscard]] auto integer() const noexcept -> std::int64_t {
    if (boxed_integer()) return wide()->value;
    // Sign-extend the 48-bit payload without shifting a signed value.
    constexpr auto sign = 1ULL << 47u;
    return static_cast<std::int64_t>((bits_ & payload) ^ sign) - static_cast<std::int64_t>(sign);
  }

  [[nodiscard]] auto is_real() const noexcept -> bool { return bits_ < integer_tag; }

  [[nodiscard]] auto kind() const noexcept -> Kind {
    if (is_real()) return Kind::real;
    if (is_integer()) return Kind::integer;
    if (is_array()) return Kind::array;
    if (bits_ >= character_tag) return Kind::character;
    return bits_ >= boolean_tag ? Kind::boolean : Kind::empty;
  }

  [[nodiscard]] auto real() const noexcept -> double { return std::bit_cast<double>(bits_); }

  [[nodiscard]] auto scalar() const noexcept -> std::uint32_t { return static_cast<std::uint32_t>(bits_); }

  [[nodiscard]] static auto sequence(void* descriptor) -> Value;
  [[nodiscard]] static auto numbers(void* descriptor, std::span<double const> data) -> Value;
  [[nodiscard]] static auto string(void* descriptor, std::wstring_view text) -> Value;
  [[nodiscard]] static auto string_utf8(void* descriptor, std::string_view text) -> Value;
  [[nodiscard]] auto        utf8() const -> std::string;
  [[nodiscard]] auto        utf8(std::span<char> buffer, std::string& overflow) const -> std::string_view;
  [[nodiscard]] auto        descriptor() const noexcept -> void*;
  auto                      pair(void* descriptor, double x, double y) -> Value;
  [[nodiscard]] auto        size() const noexcept -> std::size_t;
  [[nodiscard]] auto        element_kind() const noexcept -> Kind;
  [[nodiscard]] auto        at(std::size_t index) const noexcept -> Value;
  [[nodiscard]] auto        name_hint() const noexcept -> std::uint32_t;
  auto                      remember_name(std::uint32_t id) const noexcept -> void;
  [[nodiscard]] auto        points() const noexcept -> std::u32string_view;
  // Publish recursively on the sole owning thread before handing a value
  // across a synchronized boundary. All later mutations detach.
  auto                      publish() const noexcept -> void;
  [[nodiscard]] auto        published() const noexcept -> bool;
  [[nodiscard]] auto        writable() const noexcept -> bool;
  auto                      detach() -> void;
  auto                      append(void* descriptor, Value const& x) -> void;
  auto                      concat(Value const& x) -> void;
  auto                      replace(std::size_t index, Value const& x) -> void;
};

static_assert(sizeof(Value) == 8);
enum class Op : std::uint8_t {
  pc_assign,
  pc_assign_writable,
  pc_check_index,
  pc_break_loop,
  pc_break_routine,
  pc_call,
  pc_call_and_push_result,
  pc_case_begin,
  pc_case_end,
  pc_case_if,
  pc_case_if_not,
  pc_case_next,
  pc_compare_e,
  pc_compare_g,
  pc_compare_ge,
  pc_compare_l,
  pc_compare_le,
  pc_compare_ne,
  pc_dup,
  pc_dup2,
  pc_loop_ascent,
  pc_loop_back,
  pc_loop_count,
  pc_loop_descent,
  pc_loop_if,
  pc_pop,
  pc_push_value,
  pc_push_variable,
  pc_push_variable_writable,
  pc_swap,
  pc_yield,
  pc_skip,
  pc_continue
};
enum class Primitive : std::uint8_t {
  none,
  add,
  sub,
  mul,
  div,
  compare,
  negate,
  length,
  index,
  successor,
  predecessor,
  array_append
};

inline constexpr unsigned expression_head{128};

struct Instruction {
  Op            command{};
  Primitive     primitive{};
  Kind          inferred{Kind::empty};
  std::uint8_t  numeric{};
  std::int32_t  line{};
  std::uint32_t operand{}, arg{};
};

static_assert(sizeof(Instruction) == 16);

// Forward a scalar argument into a single outer-slot update. The specializer
// marks the load only for a builtin arithmetic operation storing to the same
// slot. There is no observable frame or callback between argument and store.
[[nodiscard]] constexpr auto scalar_update(std::span<Instruction const> body, unsigned level) noexcept -> bool {
  using enum Op;
  return body.size() == 5
      && body[0].command == pc_assign
      && body[0].operand == level
      && !body[0].arg
      && body[1].command == pc_push_variable
      && body[1].operand < level
      && body[1].primitive >= Primitive::add
      && body[1].primitive <= Primitive::div
      && body[2].command == pc_push_variable
      && body[2].operand == level
      && !body[2].arg
      && body[3].command == pc_call_and_push_result
      && body[3].arg == 2
      && body[3].primitive == body[1].primitive
      && body[4].command == pc_assign
      && body[4].operand == body[1].operand
      && body[4].arg == body[1].arg;
}
enum class Routine : std::uint8_t { normal, loop, sub, function, task, builtin, binding };

using DirectNumericFn = double (*)(void*, double const*);

enum class Domain : std::uint16_t {
  none,
  motion     = 1,
  color      = 2,
  blend      = 4,
  texture    = 8,
  geometry   = 16,
  shader     = 32,
  properties = 64,
  state      = 128,
  identity   = 256,
  all        = 511
};

struct Effects {
  Domain reads{}, writes{};
  bool   allocates{}, structural{}, reenters{}, suspends{};

  [[nodiscard]] static constexpr auto unknown() noexcept -> Effects {
    return {Domain::all, Domain::all, true, true, true, true};
  }

  [[nodiscard]] constexpr auto barrier() const noexcept -> bool { return structural || reenters || suspends; }

  [[nodiscard]] constexpr auto observable() const noexcept -> bool {
    return barrier() || allocates || writes != Domain::none;
  }

  [[nodiscard]] constexpr auto objects() const noexcept -> bool {
    return (static_cast<std::uint32_t>(reads) | static_cast<std::uint32_t>(writes))
         & ~static_cast<std::uint32_t>(Domain::state);
  }

  [[nodiscard]] constexpr auto bits() const noexcept -> std::uint32_t {
    return static_cast<std::uint32_t>(reads)
         | (static_cast<std::uint32_t>(writes) << 9u)
         | (static_cast<unsigned>(allocates) << 18u)
         | (static_cast<unsigned>(structural) << 19u)
         | (static_cast<unsigned>(reenters) << 20u)
         | (static_cast<unsigned>(suspends) << 21u);
  }

  static constexpr auto decode(std::uint32_t bits) noexcept -> Effects {
    return {
      Domain(bits & 511u),
      Domain((bits >> 9u) & 511u),
      static_cast<bool>(bits & (1u << 18u)),
      static_cast<bool>(bits & (1u << 19u)),
      static_cast<bool>(bits & (1u << 20u)),
      static_cast<bool>(bits & (1u << 21u))
    };
  }

  constexpr auto merge(Effects other) noexcept -> bool {
    auto const before = bits();
    *this             = decode(before | other.bits());
    return before != bits();
  }
};

struct Region {
  std::uint32_t begin{}, length{}, level{}, arguments{};
  std::uint16_t local_slots{};
  Routine       kind{};
  Primitive     primitive{};
  bool          escapes{}, may_yield{}, effect{}, event{}, may_reenter{}, leaf{}, variadic{};

  auto synchronous() const noexcept -> bool { return kind == Routine::task && !may_yield && !may_reenter; }

  std::string name;
  Kind        return_kind{Kind::empty};
  bool        direct_numeric{}, scalar_overload{};
  Effects     effects{};
  unsigned    lexical_parent{};
};

struct Literal {
  enum class Form : std::uint8_t { scalar, string, real_array, bool_array, char_array, null_array, integer_array };
  Kind                      kind{};
  Form                      form{Form::scalar};
  double                    number{};
  std::int64_t              integer{};
  std::wstring              text;
  std::vector<double>       numbers;
  std::vector<std::int64_t> integers;

  Literal() = default;

  // Existing portable IR producers supply just kind, number and text.
  Literal(Kind k, double v, std::wstring s):
    kind(k), form(k == Kind::array ? Form::string : Form::scalar), number(v), text(std::move(s)) {}

  Literal(Kind k, Form f, double v, std::wstring s, std::vector<double> elements):
    kind(k), form(f), number(v), text(std::move(s)), numbers(std::move(elements)) {}
};

struct SwitchArm {
  double        key{};
  std::uint32_t target{};
};

struct SwitchTable {
  std::uint32_t site_pc{}, default_pc{};
  std::int32_t  dense_base{};
  std::uint32_t dense_count{}, dense_begin{}, arms_begin{}, arms_count{};
};

struct Program {
  std::vector<Instruction>   code;
  std::vector<int>           literal_newlines;
  std::vector<Region>        blocks;
  std::vector<Literal>       literals;
  std::vector<SwitchTable>   switches;
  std::vector<SwitchArm>     switch_arms;
  std::vector<std::uint32_t> switch_dense;
  // Portable IR side indices. No process addresses or native code.
  std::vector<unsigned>      leaves, heads, counters;
  bool                       indexed{};
  std::uint64_t              inferred{}, expressions{}, folded{}, invariants{};
};

// Derived from the final immutable IR. Never serialize VM addresses, task pointers or locals.
struct PreviewProgram {
  // One yield interval, with the loop prologue and the terminal position write stripped.
  // The analysis budget is per anchor and shared by all display slots.
  static constexpr auto instruction_limit = 64uz, slot_limit = 16uz;

  struct Write {
    unsigned id{};
    double   x{}, y{};
    auto     operator==(Write const&) const noexcept -> bool = default;
  };

  Program const*               ir{};
  std::span<Instruction const> body{};
  unsigned                     level{};
  double                       current{}, step{};

  struct Constant {
    unsigned scope{}, slot{};
    double   value{};
  };

  std::array<Constant, slot_limit> constants{};
  std::size_t                      constant_count{};
  std::optional<Write>             source{};

  [[nodiscard]] auto        evaluate(double u) const noexcept -> std::optional<Write>;
  [[nodiscard]] static auto induction(
    Program const&               program,
    unsigned                     block,
    unsigned                     resume,
    std::span<Instruction const> caller,
    unsigned                     return_pc,
    double                       i,
    double                       bound
  ) noexcept -> std::optional<PreviewProgram>;
};

struct PreviewQuery {
  std::optional<PreviewProgram::Write> target{};
  std::optional<PreviewProgram>        result{};
  bool                                 conflict{};

  [[nodiscard]] auto unique() const noexcept -> std::optional<PreviewProgram> {
    return conflict ? std::nullopt : result;
  }
};

enum class AssetRole : std::uint8_t { file, script, item, shot, candidate };

struct AssetPath {
  std::string name;
  AssetRole   role{};
};

struct AssetIndex {
  std::vector<AssetPath>   paths;
  std::vector<std::string> writes, dynamic_areas;
  bool                     dynamic_write{}, hit{};
};

[[nodiscard]] auto analyze_assets(Program const& program, engine::FunctionRef<std::string(int)> directory)
  -> AssetIndex;

struct Diagnostic {
  std::int32_t     line;
  std::string_view message;
};

[[nodiscard]] auto analyze(Program& program, bool diagnostics = false, bool early_int_division = false)
  -> std::expected<void, Diagnostic>;
[[nodiscard]] auto fingerprint(std::span<std::byte const> bytes, std::uint64_t seed = 14695981039346656037ULL) noexcept
  -> std::uint64_t;

struct Include {
  std::wstring  path;
  std::uint32_t line{}, count{}, size{};
};

struct Expansion {
  std::vector<Include> inputs;
  std::vector<char>    source;
  std::uint64_t        digest{};
};

// Borrowed only during synchronous loading. No profiling accesses on worker threads.
struct CacheTimer {
  using Clock = chrono::steady_clock;
  double*           output;
  Clock::time_point start{};

  CacheTimer(std::array<double, 16>* counters, unsigned index): output(counters ? &(*counters)[index] : nullptr) {
    if (output) start = Clock::now();
  }

  ~CacheTimer() {
    if (output) *output += chrono::duration<double, std::milli>(Clock::now() - start).count();
  }
};

struct Cache {
  std::wstring            directory;
  std::uint64_t           key{};
  std::array<double, 16>* times{};
  bool                    manifest{};
  std::size_t             max_bytes{2147483647u};
  auto                    forecast() const -> std::vector<std::uint64_t>;
  auto                    remember(std::span<std::uint64_t const> keys) const -> void;
  [[nodiscard]] auto      read(Program& program) const -> bool;
  auto                    write(Program const& program) const -> void;
  [[nodiscard]] auto      read(Expansion& expansion) const -> bool;
  auto                    write(Expansion const& expansion) const -> void;
  [[nodiscard]] auto      read_native(bool wide) const -> std::vector<std::byte>;
  auto                    write_native(bool wide, std::span<std::byte const> data) const -> void;

 private:
  struct CleanupHistory;
  static CleanupHistory cleanup_;
};
}  // namespace engine::script
