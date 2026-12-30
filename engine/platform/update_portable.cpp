module dnc.engine.platform.update;
import std;
import dnc.vendor.sdl;

namespace engine::update {
auto current_version() noexcept -> std::string_view { return DNC_ENGINE_VERSION; }

auto current_revision() noexcept -> std::uint32_t { return DNC_ENGINE_REVISION; }

auto enabled(std::span<std::string_view const>, bool) noexcept -> bool { return false; }

struct Check::State {};

Check::Check()  = default;
Check::~Check() = default;

auto Check::start(Options&, Save, Wake) -> void {}

auto Check::active() const noexcept -> bool { return false; }

auto Check::poll(SDL_Window*, bool, RestartHooks) -> bool { return false; }

struct ManualCheck::State {};

ManualCheck::ManualCheck()  = default;
ManualCheck::~ManualCheck() = default;

auto ManualCheck::begin(Wake) -> bool { return false; }

auto ManualCheck::state() const noexcept -> ManualState { return ManualState::idle; }

auto ManualCheck::execute(SDL_Window*, Options&, Save, RestartHooks) -> bool { return false; }
}  // namespace engine::update
