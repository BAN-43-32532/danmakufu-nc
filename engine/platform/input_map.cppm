export module dnc.engine.platform.input_map;
import std;
import dnc.engine.core.callback;
import dnc.engine.core.record;

export namespace engine::input {
struct Binding {
  int code{}, device{}, button{};
};

class VirtualKey {
  int keyboard_{}, pad_index_{}, pad_button_{}, state_{};

 public:
  VirtualKey() = default;

  explicit constexpr VirtualKey(Binding key) noexcept:
    keyboard_(key.code), pad_index_(key.device), pad_button_(key.button) {}

  [[nodiscard]] auto get_key_state() const noexcept -> int { return state_; }

  auto set_key_state(int state) -> void { state_ = state; }

  [[nodiscard]] auto get_key_code() const noexcept -> int { return keyboard_; }

  auto set_key_code(int code) -> void { keyboard_ = code; }

  [[nodiscard]] auto get_pad_index() const noexcept -> int { return pad_index_; }

  auto set_pad_index(int index) -> void { pad_index_ = index; }

  [[nodiscard]] auto get_pad_button() const noexcept -> int { return pad_button_; }

  auto set_pad_button(int button) -> void { pad_button_ = button; }
};

inline constexpr auto defaults = [] {
  constexpr auto                              bindings = std::to_array<Binding>({
    {203, 0,  0},
    {205, 0,  1},
    {200, 0,  2},
    {208, 0,  3},
    { 44, 0,  5},
    { 45, 0,  6},
    { 44, 0,  5},
    { 45, 0,  6},
    { 42, 0,  7},
    { 46, 0,  8},
    { 47, 0,  9},
    {  1, 0, 10}
  });
  std::array<VirtualKey, std::size(bindings)> result{};
  for (std::size_t i = 0; i < result.size(); ++i) result[i] = VirtualKey(bindings[i]);
  return result;
}();
inline constexpr int max_pads = 4;

enum class AxisPriority : std::uint8_t { none, neg, pos };

class SocdAxisResolver {
  struct Buttons {
    bool neg{}, pos{};
  };

  Buttons      physical_{}, output_{};
  AxisPriority priority_{};

  [[nodiscard]] static constexpr auto transition(bool previous, bool current) noexcept -> int {
    return current ? (previous ? 3 : 1) : (previous ? 2 : 0);
  }

 public:
  struct States {
    int neg{}, pos{};
  };

  constexpr auto reset() noexcept -> void { *this = {}; }

  [[nodiscard]] constexpr auto step(bool enabled, States raw) noexcept -> States {
    auto const    down = [](int state) { return state == 1 || state == 3; };
    Buttons const pressed{.neg = down(raw.neg), .pos = down(raw.pos)};
    if (!pressed.neg || !pressed.pos || (!physical_.neg && !physical_.pos)) priority_ = AxisPriority::none;
    else if (!physical_.neg) priority_ = AxisPriority::neg;
    else if (!physical_.pos) priority_ = AxisPriority::pos;
    physical_ = pressed;

    auto active = pressed;
    if (enabled && pressed.neg && pressed.pos) {
      active.neg = priority_ == AxisPriority::neg;
      active.pos = priority_ == AxisPriority::pos;
    }
    auto const previous = std::exchange(output_, active);
    if (!enabled) return raw;
    return {.neg = transition(previous.neg, active.neg), .pos = transition(previous.pos, active.pos)};
  }
};

class SocdResolver {
  SocdAxisResolver horizontal_, vertical_;

 public:
  using Directions = std::array<int, 4>;

  constexpr auto reset() noexcept -> void {
    horizontal_.reset();
    vertical_.reset();
  }

  [[nodiscard]] constexpr auto step(bool enabled, Directions raw) noexcept -> Directions {
    auto const x = horizontal_.step(enabled, {.neg = raw[0], .pos = raw[1]});
    auto const y = vertical_.step(enabled, {.neg = raw[2], .pos = raw[3]});
    return {x.neg, x.pos, y.neg, y.pos};
  }
};

class KeyReplayManager {
  struct Event {
    int id{}, frame{}, state{};
  };

  static_assert(sizeof(Event) == 12);
  std::vector<int>   targets_;
  std::map<int, int> states_;
  std::vector<Event> events_;
  std::size_t        cursor_{};
  int                frame_{};

 public:
  auto add(int id) -> void {
    if (states_.try_emplace(id, 0).second) targets_.push_back(id);
  }

  [[nodiscard]] auto targets() const noexcept -> std::span<int const> { return targets_; }

  [[nodiscard]] auto peek(int id) const noexcept -> std::optional<int>;
  auto update(bool playing, engine::FunctionRef<int(int)> sample, engine::FunctionRef<void(int, int)> apply) -> void;
  [[nodiscard]] static auto valid(record::RecordBuffer const& data) -> bool;
  [[nodiscard]] auto        read(record::RecordBuffer const& data) -> bool;
  [[nodiscard]] auto        write(record::RecordBuffer& data) const -> bool;
};
}  // namespace engine::input
