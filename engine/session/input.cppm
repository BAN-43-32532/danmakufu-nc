export module dnc.engine.session.input;
import std;
import dnc.engine.platform;

export namespace engine::runtime {
struct PadButton {
  int slot{}, code{};
};

struct InputHost {
  struct Local {
    platform::InputState state;
    platform::GamepadHub pads;
  };

  std::unique_ptr<Local>             local;
  platform::InputState*              state{};
  platform::GamepadHub*              pads{};
  std::array<int, 256>               keys{};
  std::array<int, 4>                 mouse{};
  std::array<std::array<int, 32>, 4> pads_state{};
  bool                               woo_reset{};
  [[nodiscard]] auto                 initialize(bool window) -> bool;
  auto                               update() -> void;
  [[nodiscard]] auto                 peek(int code, PadButton button, bool last_input) const noexcept -> int;
  auto                               reset_pads() -> void;
  [[nodiscard]] auto                 key(int code) const noexcept -> int;
  [[nodiscard]] auto                 button(int code) const noexcept -> int;
  [[nodiscard]] auto                 pad(PadButton button) const noexcept -> int;
  [[nodiscard]] static auto          motion(double axis) noexcept -> int;
};
}  // namespace engine::runtime
