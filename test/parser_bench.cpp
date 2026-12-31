// Run the executable from an isolated game root. No VM execution, cache or audio.
import std;
import dnc.app;
import dnc.engine.core.config;
import dnc.engine.core.directory;
import dnc.engine.core.utility;
import dnc.engine.core.vfs;
import dnc.engine.session.vfs_host;
import dnc.engine.session.presentation;
import dnc.engine.session.render_session;
import dnc.engine.script;
import dnc.engine.script.host;
import dnc.engine.script.vm;
import dnc.engine.script.client;
import dnc.engine.stg.game;

namespace ranges = std::ranges;

namespace fs     = std::filesystem;
namespace chrono = std::chrono;
namespace game   = engine::stg::game;
namespace script = engine::script;

namespace {
using Clock = chrono::steady_clock;

struct Sample {
  Clock::time_point start;
  std::int64_t      ns{};
};

struct Metrics {
  std::array<Sample, 3> phases{};
  std::size_t           calls{}, live{}, peak{};
  bool                  active{};
};

thread_local Metrics     metrics;
thread_local std::size_t generation{};

struct alignas(std::max_align_t) Header {
  std::size_t bytes, epoch;
};

auto release(void* pointer) noexcept -> void {
  if (!pointer) return;
  auto* header = static_cast<Header*>(pointer) - 1;
  if (generation && header->epoch == generation) metrics.live -= header->bytes;
  ::operator delete(header, std::align_val_t{alignof(Header)});
}

struct Digest {
  std::uint64_t hash{};

  auto add(auto const& value) noexcept -> void {
    hash = script::fingerprint(std::as_bytes(std::span{&value, 1}), hash);
  }

  auto sequence(auto const& items) noexcept -> void {
    add(items.size());
    hash = script::fingerprint(std::as_bytes(std::span{items}), hash);
  }
};

auto report(std::string_view path, std::string_view registry, script::Program const* program, std::wstring_view error)
  -> void {
  Digest code, constants, blocks;
  if (program) {
    constants.add(program->literals.size());
    blocks.add(program->blocks.size());
    code.add(program->switch_arms.size());
    code.sequence(program->code);
    code.sequence(program->heads);
    code.sequence(program->leaves);
    code.sequence(program->counters);
    code.sequence(program->switches);
    code.sequence(program->switch_dense);
    code.sequence(program->literal_newlines);
    code.add(program->indexed);
    code.add(program->inferred);
    code.add(program->expressions);
    code.add(program->folded);
    code.add(program->invariants);
    for (auto const& arm: program->switch_arms) {
      code.add(arm.key);
      code.add(arm.target);
    }
    for (auto const& x: program->literals) {
      constants.add(x.kind);
      constants.add(x.form);
      constants.add(x.number);
      constants.add(x.integer);
      constants.sequence(x.text);
      constants.sequence(x.numbers);
      constants.sequence(x.integers);
    }
    for (auto const& r: program->blocks) {
      blocks.add(r.begin);
      blocks.add(r.length);
      blocks.add(r.level);
      blocks.add(r.arguments);
      blocks.add(r.local_slots);
      blocks.add(r.kind);
      blocks.add(r.primitive);
      blocks.add(r.escapes);
      blocks.add(r.may_yield);
      blocks.add(r.effect);
      blocks.add(r.event);
      blocks.add(r.may_reenter);
      blocks.add(r.leaf);
      blocks.add(r.variadic);
      blocks.sequence(r.name);
      blocks.add(r.return_kind);
      blocks.add(r.direct_numeric);
      blocks.add(r.scalar_overload);
      blocks.add(r.effects.bits());
      blocks.add(r.lexical_parent);
    }
  } else code.sequence(error);
  auto const& [include, front, lex] = metrics.phases;
  std::println(
    "{}\t{}\t{}\t{:016x}\t{:016x}\t{:016x}\t{}\t{}\t{}\t{}\t{}",
    path,
    registry,
    program ? "ok" : "error",
    code.hash,
    constants.hash,
    blocks.hash,
    include.ns,
    front.ns,
    lex.ns,
    metrics.calls,
    metrics.peak
  );
}

auto collect(fs::path const& root, engine::runtime::VfsHost& files) -> std::set<fs::path> {
  std::set<fs::path> paths;
  auto               add = [&](fs::path const& path) {
    auto const ext = engine::utility::ascii_case(engine::io::utf8_path(path.extension().native()), false);
    if (ext == ".dnh" || ext == ".txt") paths.insert(path);
  };
  for (auto const& entry: fs::recursive_directory_iterator{root}) {
    if (!entry.is_regular_file()) continue;
    auto const& path = entry.path();
    add(path);
    if (engine::utility::ascii_case(engine::io::utf8_path(path.extension().native()), false) != ".dat") continue;
    auto const name    = engine::io::utf8_path(path.native());
    auto       archive = engine::vfs::index_archive(name);
    if (!archive) continue;
    std::string conflict;
    if (!files.mount(name, conflict)) std::terminate();
    for (auto const& item: *archive) {
      auto const relative =
        (fs::path{engine::io::native_path(item.directory)} / engine::io::native_path(item.name)).lexically_normal();
      if (!relative.empty() && !relative.has_root_path() && *relative.begin() != L"..")
        add((item.cipher != engine::vfs::Cipher::none ? path.parent_path() : root) / relative);
    }
  }
  return paths;
}
}  // namespace

// Delegate to the distinct aligned overload so ordinary operator new can be measured without a C allocator.
[[gnu::noipa]] auto operator new(std::size_t n) -> void* {
  if (n > std::numeric_limits<std::size_t>::max() - sizeof(Header)) std::terminate();
  auto* h = static_cast<Header*>(::operator new(n + sizeof(Header), std::align_val_t{alignof(Header)}));
  std::construct_at(h, Header{n, metrics.active ? generation : 0});
  if (metrics.active) {
    ++metrics.calls;
    metrics.live += n;
    metrics.peak  = ranges::max(metrics.live, metrics.peak);
  }
  return h + 1;
}

[[gnu::noipa]] auto operator delete(void* p) noexcept -> void { release(p); }

[[gnu::noipa]] auto operator delete(void* p, std::size_t) noexcept -> void { release(p); }

auto parser_mark(unsigned index, bool start) noexcept -> void {
  auto& timer = metrics.phases[index];
  if (index != 2) metrics.active = start;
  if (start) timer.start = Clock::now();
  else timer.ns += chrono::duration_cast<chrono::nanoseconds>(Clock::now() - timer.start).count();
}

auto main(int argc, char** argv) -> int {
  if (argc != 2 || std::string_view{argv[1]} != "--bench") return 2;
  auto const                    root = engine::utility::PathProperty::module_directory();
  engine::config::Configuration config{root};
  auto const                    profile = script::resolve_dialect(
    engine::presentation::parse_game_mode(config.graphics.at("game_mode")),
    config.detected_engine(),
    config.graphics.at("legacy_multiline_string_line_offset")
  );
  script::Runtime                      runtime{};
  script::CompiledScript::Installation install{runtime};
  engine::runtime::VfsHost             files{root};
  game::Services                       api;
  game::SessionScope                   scope{api};
  api.client        = client_services(files, profile);
  auto const folder = fs::path{engine::io::native_path(root)}.parent_path();
  for (auto const& path: collect(folder, files)) {
    auto const label   = engine::io::utf8_path(path.lexically_relative(folder).native());
    auto       attempt = [&]<class Script>(std::string_view name) {
      Script unit{nullptr};
      ++generation;
      metrics       = {};
      bool const ok = unit.set_source_from_file(engine::io::wide_path(path.native())) && unit.compile_source_unit();
      report(
        label, name, ok ? &unit.compiled_engine()->compiled_engine()->bytecode() : nullptr, unit.error_message_text()
      );
      return ok;
    };
    if (attempt.operator()<game::StgStageScript>("stage")) continue;
    if (attempt.operator()<game::StgPackageScript>("package")) continue;
    if (attempt.operator()<game::StgStageSystemScript>("system")) continue;
    if (attempt.operator()<game::StgStageShotScript>("shot")) continue;
    if (attempt.operator()<game::StgStageItemScript>("item")) continue;
    attempt.operator()<game::StgStagePlayerScript>("player");
  }
  files.shutdown();
}
