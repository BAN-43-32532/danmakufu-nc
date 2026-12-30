module dnc.engine.script.client;
import std;
import dnc.engine.core.callback;
import dnc.engine.script.host;
import dnc.engine.script.vm;
import dnc.engine.asset.unicode;

namespace engine::script {
auto Compilation::verify(SourceStamp const& saved, IncludeCallbacks callbacks, std::uint64_t hash) const -> bool {
  return (hash ^ saved.root_size) == saved.root_digest
      && IncludeExpander::verify_expansion(callbacks, saved.seed, saved.dependencies, saved.root_lines);
}

auto Compilation::compile(
  SourceStamp&                    unit,
  std::uint64_t                   bindings,
  engine::FunctionRef<bool(bool)> expand,
  engine::FunctionRef<bool()>     build
) -> bool {
  unit.root_digest = digest;
  unit.bindings    = bindings;
  hit = force_text = false;
  if (!expand(false)) return false;
  if (!build()) {
    digest     = unit.root_digest;
    hit        = false;
    force_text = true;
    if (!expand(true) || !build()) return false;
  }
  unit.manifest = hit;
  return true;
}

auto Execution::attach(CompiledScript* code, void* context) -> bool {
  reset();
  if (!code) return false;
  machine_       = std::make_unique<VirtualMachine>(code);
  machine_->data = context;
  return !machine_->get_error();
}

auto Execution::run(std::optional<std::string_view> event) -> bool {
  if (!machine_) return false;
  machine_->run();
  if (event && !machine_->get_error()) machine_->call(*event);
  return !machine_->get_error();
}

auto Execution::pause(bool paused) -> void {
  if (!machine_) return;
  if (paused) machine_->stop();
  else machine_->resume();
}

auto error_source(std::span<char const> bytes, int line) -> std::wstring {
  if (line <= 0 || bytes.size() < 2) return {};
  std::wstring text((bytes.size() - 2) / sizeof(wchar_t), L'\0');
  auto         target = std::as_writable_bytes(std::span{text});
  std::ranges::copy(std::as_bytes(bytes.subspan(2, target.size())), target.begin());
  std::wstring_view rest(text);
  while (--line) {
    auto next = rest.find(L'\n');
    if (next == rest.npos) return {};
    rest.remove_prefix(next + 1);
  }
  std::wstring result;
  while (!rest.empty() && rest.front() && rest.front() != L'\r' && rest.front() != L'\n' && result.size() < 256)
    text::append_point(result, text::take_point(rest));
  return result;
}
}  // namespace engine::script
