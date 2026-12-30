module dnc.engine.graphics;
import std;
import dnc.vendor.sdl;

namespace engine::graphics {
auto query_display_hdr(SDL_Window*) noexcept -> DisplayHdrInfo { return {}; }

auto memory_budget(std::uint64_t, bool) noexcept -> MemoryBudget { return {}; }
}  // namespace engine::graphics
