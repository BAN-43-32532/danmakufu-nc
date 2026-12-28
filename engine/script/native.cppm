export module dnc.engine.script.native;
import std;
import dnc.engine.script;
import dnc.engine.core.job;

export namespace engine::script {
enum class Jit : std::uint8_t { off, sync, async, offline, eager };
enum class Isa : std::uint8_t { sse2, avx2 };

struct SigningKey {
  std::wstring                  directory;
  std::mutex                    lock;
  std::array<unsigned char, 32> bytes{};
  bool                          ready{};
  ~SigningKey();
};

// The interpreter and native calls share the exact operations, including signed zero,
// negative multiples and Woo's asymmetric half rounding.
namespace scalar {
inline auto remainder(double x, double y) noexcept -> double {
  if (y < 0) return x < 0 ? -std::fmod(-x, -y) : std::fmod(x, -y) + y;
  return x < 0 ? -std::fmod(-x, y) + y : std::fmod(x, y);
}

inline auto modc(double x, double y) noexcept -> double { return std::fmod(x, y); }

inline auto truncate(double x) noexcept -> double { return x > 0 ? std::floor(x) : std::ceil(x); }

inline auto round(double x) noexcept -> double { return std::floor(x + 0.5); }

inline auto floor(double x) noexcept -> double { return std::floor(x); }

inline auto ceil(double x) noexcept -> double { return std::ceil(x); }

inline auto absolute(double x) noexcept -> double { return std::fabs(x); }
}  // namespace scalar

class ReadAhead;

struct Batch;
using NumericLeafFn = double        (*)(Batch*, unsigned, double const*, int) noexcept;
using DirectLeafFn  = double         (*)(Batch*, std::uint32_t, double const*, std::uint32_t) noexcept;
using GenericLeafFn = std::uint64_t (*)(Batch*, std::uint32_t, void const*, std::uint32_t) noexcept;
using ValueAssignFn = bool          (*)(Batch*, void*, std::uint64_t, std::uint32_t) noexcept;
using ArrayIndexFn  = bool           (*)(std::uint64_t, double, std::uint64_t*) noexcept;
using ValueToBoolFn = std::uint32_t (*)(std::uint64_t, std::uint32_t) noexcept;

struct NativeRuntimeSymbols {
  static constexpr unsigned             generic_id = static_cast<unsigned>(NumericBinding::player_y) + 1;
  static constexpr unsigned             assign_id = generic_id + 1, index_id = generic_id + 2, bool_id = generic_id + 3;
  static constexpr unsigned             direct_id = bool_id + 1, update_id = direct_id + 1;
  bool                                  (*array_update)(Batch*, void*, unsigned) noexcept {};
  DirectLeafFn                          direct_leaf{};
  NumericLeafFn                         numeric_bridge{};
  std::array<NumericLeafFn, generic_id> numeric_direct{};
  GenericLeafFn                         generic_leaf{};
  ValueAssignFn                         value_assign{};
  ArrayIndexFn                          array_index{};
  ValueToBoolFn                         value_to_bool{};
};

struct Options {
  Jit                         mode{};
  Isa                         target{};
  jobs::JobSystem*            jobs{};
  std::atomic<unsigned>*      builds{};
  NativeRuntimeSymbols        symbols{};
  std::shared_ptr<SigningKey> signing = std::make_unique<SigningKey>();
  ReadAhead*                  queue{};
  bool                        speculative{};

  auto symbol(unsigned ordinal) const noexcept -> std::uintptr_t {
    if (ordinal < symbols.numeric_direct.size()) {
      auto fn = symbols.numeric_direct[ordinal];
      return reinterpret_cast<std::uintptr_t>(fn ? fn : symbols.numeric_bridge);
    }
    switch (ordinal) {
    case NativeRuntimeSymbols::update_id : return reinterpret_cast<std::uintptr_t>(symbols.array_update);
    case NativeRuntimeSymbols::direct_id : return reinterpret_cast<std::uintptr_t>(symbols.direct_leaf);
    case NativeRuntimeSymbols::generic_id: return reinterpret_cast<std::uintptr_t>(symbols.generic_leaf);
    case NativeRuntimeSymbols::assign_id : return reinterpret_cast<std::uintptr_t>(symbols.value_assign);
    case NativeRuntimeSymbols::index_id  : return reinterpret_cast<std::uintptr_t>(symbols.array_index);
    case NativeRuntimeSymbols::bool_id   : return reinterpret_cast<std::uintptr_t>(symbols.value_to_bool);
    default                              : return 0;
    }
  }
};

struct Operand {
  static constexpr auto scalar = ~0u;
  unsigned              level{}, slot{}, index{scalar};
  bool                  written{};
  auto                  operator==(Operand const&) const -> bool = default;
};

// Win64 makes six XMM registers volatile. Reserve the last for destructive
// two-operand instructions when a destination aliases its right input.
struct Trace {
  static constexpr auto          registers = 5u;
  std::array<Operand, registers> inputs{};
  unsigned                       size{}, offset{};
  bool                           suspend{}, shared{true};
};

struct Site {
  unsigned pc{}, trips{};
};

// The low byte identifies a numeric binding. A nonzero upper field encodes
// a restartable statement PC plus one, only before the first observable call.
[[nodiscard]] constexpr auto binding_tag(unsigned ordinal, unsigned pc, bool restartable) noexcept -> unsigned {
  return ordinal | (restartable && pc < 0xffffffu ? ((pc + 1u) << 8u) : 0u);
}

struct Batch {
  void const*           locals{};
  void const*           globals{};
  unsigned              local_count{}, global_count{};
  // Volatile FP registers on Win64.
  std::array<double, 6> results;
  void const*           outer{};
  unsigned              outer_level{}, outer_count{};
  void const*           constants{};
  void*                 context{};
  bool                  failed{};
  unsigned              missing_level{}, local_capacity{};
  std::uint32_t         active_pc{};
  unsigned              restart{};

  auto reject_slot(unsigned tag) noexcept -> void {
    restart = tag >> 8u;
    failed  = true;
  }
};

struct Output {
  unsigned consumed{}, produced{}, resume{~0u};
};

inline constexpr unsigned expression_head = 128, leaf_first = 3, not_code = 127;

struct Counters {
  unsigned compiled{}, loaded{}, rejected{}, traces{};
};

using NativeEntry = unsigned (*)(void const*, void const*, Batch*, void const*);

struct SiteMeta {
  std::uintptr_t entry{};
  std::uint32_t  locals{}, globals{}, capture{}, extent{};
  std::uint32_t  flow_start{~0u};
  Output         expr_result{};

  [[nodiscard]] auto accepts(Batch& batch) const noexcept -> bool {
    if (
      batch.global_count < globals
      || (batch.local_count < locals && (flow_start == ~0u || batch.local_capacity < locals))
    )
      return false;
    if (capture && capture != batch.outer_level) {
      batch.missing_level = capture;
      return false;
    }
    return !capture || (batch.outer && batch.outer_count >= extent);
  }

  [[nodiscard]] auto finish(Batch& batch, unsigned result) const noexcept -> Output {
    if (flow_start == ~0u) return result ? expr_result : Output{};
    // Only publish cells actually assigned before a branch, side exit or failure.
    auto const* bytes = static_cast<std::byte const*>(batch.locals);
    for (auto n = locals; n > batch.local_count; --n) {
      std::uint64_t bits;
      std::memcpy(&bits, bytes + (n - 1) * sizeof(bits), sizeof(bits));
      if (bits != Value::empty_tag) {
        batch.local_count = n;
        break;
      }
    }
    if (batch.restart) {
      result       = std::exchange(batch.restart, 0u) - 1;
      batch.failed = false;
    }
    return result == flow_start ? Output{} : Output{0, 0, result};
  }
};

// Borrowed for the lifetime of the owning script's immutable Native state.
struct NativeView {
  std::uint32_t const* site_index{};
  SiteMeta const*      meta{};
  std::size_t          code_size{};

  [[nodiscard]] auto find(std::uint32_t pc) const noexcept -> SiteMeta const* {
    if (pc >= code_size) return nullptr;
    auto const id = site_index[pc];
    return id ? &meta[id - 1] : nullptr;
  }
};

class Native {
  struct State;
  // Detached compute work owns the immutable lowering plan until publication.
  // The final worker or script owner releases the code pages.
  std::shared_ptr<State> state_;

 public:
  auto               prepare(Program const&, Cache const&, Options const&) -> void;
  [[nodiscard]] auto stats() const noexcept -> Counters;
  [[nodiscard]] auto lookup(Site where, Program const* program = nullptr) -> Trace const*;
  [[nodiscard]] auto evaluate(unsigned pc, Batch& batch, void const* constants, Program const* program = nullptr)
    -> Output;
  [[nodiscard]] auto snapshot() const noexcept -> NativeView;
  auto               index(Program&) const -> void;

  auto mark(Program&) const noexcept -> void;
  auto execute(Trace const& trace, std::span<double, Trace::registers> cells, unsigned trips) const noexcept -> void;
  [[nodiscard]] auto executable() const noexcept -> bool;
};

// Session scoped, no dependency keys are derived from the hint file.
class ReadAhead {
  struct Item;
  std::mutex                                               mutex_;
  std::wstring                                             directory_;
  std::vector<std::uint64_t>                               forecast_, seen_;
  std::unordered_map<std::uint64_t, std::shared_ptr<Item>> inflight_;
  std::size_t                                              cursor_{}, budget_{};
  bool                                                     dirty_{};

 public:
  ~ReadAhead();
  auto take(Cache const&, Options const&, Program&, Native&, std::array<double, 16>*) -> bool;

  // Discard unpublished results. Workers only retain their private Item.
  auto invalidate() -> void {
    std::lock_guard guard(mutex_);
    inflight_.clear();
    cursor_ = 0;
  }

  auto missed() -> void;
  auto prime(Cache const&, Options const&) -> void;
};

struct RandomCounts {
  std::atomic<std::int64_t> shared{}, local{};
};

struct Runtime {
  Options                   options;
  std::wstring              directory;
  std::atomic<std::int64_t> script_id{};
  RandomCounts              draws{};
};
}  // namespace engine::script
