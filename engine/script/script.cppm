module;
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
export module dnh.engine.script;

export namespace engine::script {
static_assert(
  std::numeric_limits<double>::is_iec559 && sizeof(double) == 8 && std::numeric_limits<double>::digits == 53
);

// One cache line of slots per operand stack and local frame before spill.
// Keeping the spill area on the free list amortizes repeated script calls.
template<class Cell>
class Slots {
  static constexpr unsigned local_size = 64 / sizeof(Cell);
  Cell                      local_[local_size]{};
  std::unique_ptr<Cell[]>   spill_;

 public:
  unsigned length{}, capacity{local_size};
  Cell*    at{local_};
  Slots()                                = default;
  Slots(Slots const&)                    = delete;
  auto operator=(Slots const&) -> Slots& = delete;

  void expand() {
    auto next = std::make_unique<Cell[]>(capacity * 2);
    for (unsigned i = 0; i < length; ++i) next[i] = std::move(at[i]);
    capacity *= 2;
    spill_    = std::move(next);
    at        = spill_.get();
  }

  void push_back(Cell x) {
    if (length == capacity) expand();
    at[length++] = std::move(x);
  }

  void pop_back() { at[--length] = Cell{}; }

  void clear() {
    while (length) pop_back();
  }

  auto back() noexcept -> Cell& { return at[length - 1]; }

  auto operator[](unsigned i) noexcept -> Cell& { return at[i]; }
};

// A child keeps its lexical parent alive, including across suspension. Never
// relocate a live frame: upvalues and reentrant native calls borrow its slots.
template<class Cell, class Block>
struct FlatTask {
  FlatTask *  parent{}, *next{};
  Block*      sub{};
  int         ref_count{};
  unsigned    ip{};
  bool        has_result{};
  Slots<Cell> variables, stack;
};

template<class Frame>
class FramePool {
  static constexpr auto per_page = std::size_t{16} * 1024 / sizeof(Frame);
  static_assert(per_page > 0);
  std::vector<std::unique_ptr<Frame[]>> pages_;
  std::size_t                           next_{per_page};
  Frame*                                free_{};

 public:
  class Retired {
    friend class FramePool;
    std::vector<std::unique_ptr<Frame[]>> pages_;

   public:
    auto drain_one() noexcept -> bool {
      if (pages_.empty()) return false;
      pages_.pop_back();
      return true;
    }
  };

  void retire(Retired& queue) {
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
      pages_.push_back(std::make_unique<Frame[]>(per_page));
      next_ = 0;
    }
    return &pages_.back()[next_++];
  }

  void recycle(Frame* f) {
    f->variables.clear();
    f->stack.clear();
    f->next = free_;
    free_   = f;
  }
};

enum class Kind : std::uint8_t { real, boolean, character, array, empty };
struct ArrayStorage;

class Value {
  // Four negative quiet-NaN prefixes. Win64 user addresses fit in 48 bits.
  // Numeric NaNs overlapping tags are normalised only on ingress.
  static constexpr std::uint64_t empty     = 0xfffc000000000000ULL;
  static constexpr std::uint64_t boolean   = 0xfffd000000000000ULL;
  static constexpr std::uint64_t character = 0xfffe000000000000ULL;
  static constexpr std::uint64_t array     = 0xffff000000000000ULL;
  static constexpr std::uint64_t payload   = (1ULL << 48u) - 1ULL;
  std::uint64_t                  bits_     = empty;

  [[nodiscard]] auto storage() const noexcept -> ArrayStorage* {
    return std::bit_cast<ArrayStorage*>(static_cast<std::uintptr_t>(bits_ & payload));
  }

  void retain() const noexcept;
  void release() const noexcept;
  explicit Value(ArrayStorage* data) noexcept;

 public:
  Value() noexcept = default;

  explicit Value(double x) noexcept: bits_(std::bit_cast<std::uint64_t>(x)) {
    if (bits_ >= empty) bits_ = 0x7ff8000000000000ULL;
  }

  explicit Value(bool x) noexcept: bits_(boolean | static_cast<std::uint64_t>(x)) {}

  explicit Value(char32_t x) noexcept: bits_(character | x) {}

  Value(Value const& x) noexcept: bits_(x.bits_) {
    if (is_array()) retain();
  }

  Value(Value&& x) noexcept: bits_(std::exchange(x.bits_, empty)) {}

  ~Value() {
    if (is_array()) release();
  }

  auto operator=(Value x) noexcept -> Value& {
    std::swap(bits_, x.bits_);
    return *this;
  }

  [[nodiscard]] auto shares(Value const& other) const noexcept -> bool { return bits_ == other.bits_; }

  [[nodiscard]] auto is_array() const noexcept -> bool { return bits_ >= array; }

  [[nodiscard]] auto is_real() const noexcept -> bool { return bits_ < empty; }

  [[nodiscard]] auto kind() const noexcept -> Kind {
    if (is_real()) return Kind::real;
    if (is_array()) return Kind::array;
    if (bits_ >= character) return Kind::character;
    return bits_ >= boolean ? Kind::boolean : Kind::empty;
  }

  [[nodiscard]] auto real() const noexcept -> double { return std::bit_cast<double>(bits_); }

  [[nodiscard]] auto scalar() const noexcept -> std::uint32_t { return static_cast<std::uint32_t>(bits_); }

  [[nodiscard]] static auto sequence(void* descriptor) -> Value;
  [[nodiscard]] static auto string(void* descriptor, std::wstring_view text) -> Value;
  [[nodiscard]] auto        descriptor() const noexcept -> void*;
  [[nodiscard]] auto        size() const noexcept -> std::size_t;
  [[nodiscard]] auto        element_kind() const noexcept -> Kind;
  [[nodiscard]] auto        at(std::size_t index) const noexcept -> Value;
  [[nodiscard]] auto        points() const noexcept -> std::u32string_view;
  void                      detach();
  void                      append(void* descriptor, Value const& x);
  void                      concat(Value const& x);
  void                      replace(std::size_t index, Value const& x);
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
  pc_skip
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
  predecessor
};

struct Instruction {
  Op            command{};
  Primitive     primitive{};
  Kind          inferred{Kind::empty};
  std::uint8_t  numeric{};
  std::int32_t  line{};
  std::uint32_t operand{}, arg{};
};

static_assert(sizeof(Instruction) == 16);
enum class Routine : std::uint8_t { normal, loop, sub, function, task, builtin, binding };

struct Region {
  std::uint32_t begin{}, length{}, level{}, arguments{};
  Routine       kind{};
  Primitive     primitive{};
  bool          escapes{}, may_yield{}, effect{}, event{};
  std::string   name;
};

struct Literal {
  Kind         kind{};
  double       number{};
  std::wstring text;
};

struct Program {
  std::vector<Instruction> code;
  std::vector<Region>      blocks;
  std::vector<Literal>     literals;
  std::uint64_t            inferred{}, expressions{}, folded{}, invariants{};
};

struct Diagnostic {
  std::int32_t     line;
  std::string_view message;
};

[[nodiscard]] auto analyze(Program& program) -> std::expected<void, Diagnostic>;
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

struct Cache {
  std::wstring       directory;
  std::uint64_t      key{};
  [[nodiscard]] auto read(Program& program) const -> bool;
  void               write(Program const& program) const;
  [[nodiscard]] auto read(Expansion& expansion) const -> bool;
  void               write(Expansion const& expansion) const;
};
}  // namespace engine::script
