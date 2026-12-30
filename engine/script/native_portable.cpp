module dnc.engine.script.native;
import std;
import dnc.engine.script;

namespace engine::script {
// No executable pages or persistent native cache. An empty view makes the VM
// take its ordinary interpreter branch without consuming any instructions.
SigningKey::~SigningKey() = default;
ReadAhead::~ReadAhead()   = default;

auto ReadAhead::missed() -> void {}

auto ReadAhead::prime(Cache const&, Options const&) -> void {}

auto ReadAhead::take(Cache const&, Options const&, Program&, Native&, std::array<double, 16>*) -> bool { return false; }

auto Native::prepare(Program const&, Cache const&, Options const&) -> void {}

auto Native::stats() const noexcept -> Counters { return {}; }

auto Native::lookup(Site, Program const*) -> Trace const* { return nullptr; }

auto Native::evaluate(unsigned, Batch&, void const*, Program const*) -> Output { return {}; }

auto Native::snapshot() const noexcept -> NativeView { return {}; }

auto Native::index(Program&) const -> void {}

auto Native::mark(Program&) const noexcept -> void {}

auto Native::execute(Trace const&, std::span<double, Trace::registers>, unsigned) const noexcept -> void {}

auto Native::executable() const noexcept -> bool { return false; }
}  // namespace engine::script
