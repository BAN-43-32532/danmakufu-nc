export module dnh.engine.native;
import std;
import dnh.engine.script;
import dnh.engine.jobs;

export namespace engine::script {
enum class Jit : std::uint8_t { off, sync, async, offline };
enum class Isa : std::uint8_t { sse2, avx2 };

struct SigningKey {
  std::mutex                    lock;
  std::array<unsigned char, 32> bytes{};
  bool                          ready{};
  ~SigningKey();
};

class ReadAhead;

struct Options {
  Jit                    mode{};
  Isa                    target{};
  jobs::JobSystem*       jobs{};
  std::atomic<unsigned>* builds{};
  std::uintptr_t         bridge{};
  // Link-time symbols, never used for runtime dispatch.
  std::uintptr_t bind_min{}, bind_max{}, bind_log{}, bind_log10{}, bind_sin{}, bind_cos{}, bind_tan{}, bind_asin{},
    bind_acos{}, bind_atan{}, bind_power{}, bind_atan2{}, bind_get_x{}, bind_get_y{}, bind_get_speed{},
    bind_get_angle{}, bind_set_x{}, bind_set_y{}, bind_set_speed{}, bind_set_angle{}, bind_shot_a1{}, bind_deleted{},
    bind_render_z{}, bind_alpha{}, bind_scale{}, bind_position{}, bind_priority{}, bind_vertex{}, bind_render_x_set{},
    bind_render_y_set{}, bind_player_x{}, bind_player_y{};

  // Options is owned by the executor session and copied into background jobs.
  std::shared_ptr<SigningKey> signing = std::make_shared<SigningKey>();

  ReadAhead* queue{};
  bool       speculative{};

  auto symbol(unsigned ordinal) const noexcept -> std::uintptr_t {
    switch (static_cast<NumericBinding>(ordinal)) {
    case NumericBinding::min         : return bind_min ? bind_min : bridge;
    case NumericBinding::max         : return bind_max ? bind_max : bridge;
    case NumericBinding::log         : return bind_log ? bind_log : bridge;
    case NumericBinding::log10       : return bind_log10 ? bind_log10 : bridge;
    case NumericBinding::sin         : return bind_sin ? bind_sin : bridge;
    case NumericBinding::cos         : return bind_cos ? bind_cos : bridge;
    case NumericBinding::tan         : return bind_tan ? bind_tan : bridge;
    case NumericBinding::asin        : return bind_asin ? bind_asin : bridge;
    case NumericBinding::acos        : return bind_acos ? bind_acos : bridge;
    case NumericBinding::atan        : return bind_atan ? bind_atan : bridge;
    case NumericBinding::power       : return bind_power ? bind_power : bridge;
    case NumericBinding::atan2       : return bind_atan2 ? bind_atan2 : bridge;
    case NumericBinding::get_x       : return bind_get_x ? bind_get_x : bridge;
    case NumericBinding::get_y       : return bind_get_y ? bind_get_y : bridge;
    case NumericBinding::get_speed   : return bind_get_speed ? bind_get_speed : bridge;
    case NumericBinding::get_angle   : return bind_get_angle ? bind_get_angle : bridge;
    case NumericBinding::set_x       : return bind_set_x ? bind_set_x : bridge;
    case NumericBinding::set_y       : return bind_set_y ? bind_set_y : bridge;
    case NumericBinding::set_speed   : return bind_set_speed ? bind_set_speed : bridge;
    case NumericBinding::set_angle   : return bind_set_angle ? bind_set_angle : bridge;
    case NumericBinding::shot_a1     : return bind_shot_a1 ? bind_shot_a1 : bridge;
    case NumericBinding::deleted     : return bind_deleted ? bind_deleted : bridge;
    case NumericBinding::render_z    : return bind_render_z ? bind_render_z : bridge;
    case NumericBinding::alpha       : return bind_alpha ? bind_alpha : bridge;
    case NumericBinding::scale       : return bind_scale ? bind_scale : bridge;
    case NumericBinding::position    : return bind_position ? bind_position : bridge;
    case NumericBinding::priority    : return bind_priority ? bind_priority : bridge;
    case NumericBinding::vertex      : return bind_vertex ? bind_vertex : bridge;
    case NumericBinding::render_x_set: return bind_render_x_set ? bind_render_x_set : bridge;
    case NumericBinding::render_y_set: return bind_render_y_set ? bind_render_y_set : bridge;
    case NumericBinding::player_x    : return bind_player_x ? bind_player_x : bridge;
    case NumericBinding::player_y    : return bind_player_y ? bind_player_y : bridge;
    default                          : return bridge;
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
  unsigned              missing_level{};
};

struct Output {
  unsigned consumed{}, produced{}, resume{~0u};
};

inline constexpr unsigned expression_head = 128, leaf_first = 3, not_code = 127;

struct Counters {
  unsigned compiled{}, loaded{}, rejected{}, traces{};
};

class Native {
  struct State;
  // Detached compute work owns the immutable lowering plan until publication.
  // The final worker or script owner releases the code pages.
  std::shared_ptr<State> state_;
  bool                   deferred_{};

 public:
  void               prepare(Program const&, Cache const&, Options const&);
  [[nodiscard]] auto stats() const noexcept -> Counters;
  [[nodiscard]] auto lookup(Site where) -> Trace const*;
  [[nodiscard]] auto evaluate(unsigned pc, Batch& batch, void const* constants) -> Output;
  void               index(Program&) const;

  bool pending() const noexcept { return deferred_; }

  void activate(Program&, unsigned pc, bool loop);
  void mark(std::span<Instruction>) const noexcept;
  void execute(Trace const& trace, std::span<double, Trace::registers> cells, unsigned trips) const noexcept;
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
  void invalidate() {
    std::lock_guard guard(mutex_);
    inflight_.clear();
    cursor_ = 0;
  }

  void missed();
  void prime(Cache const&, Options const&);
};

struct Runtime {
  Options                   options;
  std::wstring              directory;
  std::atomic<std::int64_t> script_id{};
};
}  // namespace engine::script
