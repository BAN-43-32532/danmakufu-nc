export module dnc.engine.platform.input_map;
import std;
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
  constexpr auto bindings = std::to_array<Binding>({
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

  auto update(bool playing, std::function_ref<int(int)> sample, std::function_ref<void(int, int)> apply) -> void;
  [[nodiscard]] static auto valid(record::RecordBuffer const& data) -> bool;
  [[nodiscard]] auto        read(record::RecordBuffer const& data) -> bool;
  [[nodiscard]] auto        write(record::RecordBuffer& data) const -> bool;
};
}  // namespace engine::input
