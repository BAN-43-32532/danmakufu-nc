#pragma once
struct SDL_Window;
import dnc.engine.core.config;

namespace desktop {
[[nodiscard]] auto native_handle(SDL_Window* window) -> void*;
[[nodiscard]] auto high_contrast() noexcept -> bool;
void               title_bar(void* owner, bool dark) noexcept;
[[nodiscard]] auto launch() -> bool;
[[nodiscard]] auto cli(engine::config::Configuration& config, std::span<std::wstring const> tokens) -> int;
[[nodiscard]] auto run(engine::config::Configuration& config) -> int;
}  // namespace desktop
