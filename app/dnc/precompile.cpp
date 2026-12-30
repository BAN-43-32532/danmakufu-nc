module dnc.app;
import std;
import dnc.engine.core.directory;
import dnc.engine.platform.desktop;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.script.vm;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;
import dnc.engine.asset.unicode;
import dnc.engine.core.vfs;
import dnc.engine.graphics.shader;
import dnc.engine.core.diag;

namespace {
namespace fs = std::filesystem;
using engine::script::Isa;
using engine::script::Jit;
using engine::script::Runtime;
using namespace engine::diag;
template<class T = void>
using Result = std::expected<T, Diagnostic>;

auto failure(fs::path const& path, std::string code, std::string message) {
  return std::unexpected(
    Diagnostic{
      Severity::error,
      engine::io::utf8_path(path.native()),
      0,
      std::move(code),
      message.empty() ? "compilation failed" : std::move(message)
    }
  );
}

struct Compiler {
  Runtime runtime{
    {},
    engine::io::wide_path(
      (fs::path{engine::io::native_path(PathProperty::module_directory())} / engine::io::script_cache).native()
    )
  };
  engine::script::CompiledScript::Installation install{runtime};
  rt::VfsHost                                  files;
  engine::script::DialectProfile               dialect{};
  engine::stg::game::Services                  api;
  engine::stg::game::SessionScope              scope{api};
  engine::shader::Cache                        cache{
    .directory = PathProperty::module_directory() + engine::io::utf8_path(engine::io::shader_cache)
  };
  std::set<fs::path> paths;
  PrecompileSummary  summary;
  bool               both{};

  explicit Compiler(std::string root): files(std::move(root)) {}

  auto add(fs::path const& root, fs::path const& path, bool strict = false) -> void {
    auto const ext = engine::utility::ascii_case(engine::io::utf8_path(path.extension().native()), false);
    if (ext == ".dat") {
      auto archive = engine::vfs::index_archive(engine::io::utf8_path(path.native()));
      if (!archive || !mount(files, engine::io::utf8_path(path.native()))) {
        if (strict) report(failure(path, "archive", "cannot open archive").error());
        return;
      }
      for (auto const& entry: *archive) {
        auto relative =
          (fs::path(engine::io::native_path(entry.directory)) / engine::io::native_path(entry.name)).lexically_normal();
        if (!relative.empty() && !relative.has_root_path() && *relative.begin() != L"..")
          paths.emplace((entry.cipher != engine::vfs::Cipher::none ? path.parent_path() : root) / relative);
      }
    } else paths.insert(path);
  }

  auto read(fs::path const& path) -> Result<std::string> {
    auto file = files.resolve(PathProperty::get_unique(engine::io::utf8_path(path.native())));
    if (!file || !file->open() || file->size() < 0) return failure(path, "read", "cannot open input");
    if (!std::in_range<std::size_t>(file->size())) return failure(path, "read", "input too large");
    std::string bytes(static_cast<std::size_t>(file->size()), '\0');
    if (!bytes.empty() && file->read(std::as_writable_bytes(std::span(bytes))) != bytes.size())
      return failure(path, "read", "incomplete input");
    return bytes;
  }

  auto decode(fs::path const& path, std::string_view bytes) -> Result<engine::text::DecodedText> {
    auto text = engine::text::decode_text(std::as_bytes(std::span(bytes)), engine::text::script_codepage());
    if (!text) return failure(path, "decode", "invalid text encoding");
    return std::move(*text);
  }

  auto shader(fs::path const& path, std::string_view source) -> Result<> {
    auto program = cache.compile(source);
    if (!program) return failure(path, "shader", program.error());
    for (auto const& technique: program->techniques)
      for (auto const& pass: technique.passes)
        for (auto* code: {&pass.vertex, &pass.pixel}) {
          if (code->empty()) continue;
          auto module = cache.translate_dxbc(*code);
          if (!module) return failure(path, "spirv", module.error().message);
        }
    ++summary.shaders;
    return {};
  }

  template<class Script>
  auto compile(fs::path const& path) -> Result<> {
    api.client = client_services(files, dialect);
    Script unit(nullptr);
    if (!unit.set_source_from_file(engine::io::wide_path(path.native())) || !unit.compile_source_unit())
      return failure(path, "script", engine::text::to_utf8(unit.error_message_text()).value_or("script error"));
    auto  engine_data = unit.compiled_engine();
    auto* program     = engine_data ? engine_data->compiled_engine() : nullptr;
    if (!program) return failure(path, "script", "missing compiled program");
    auto const info   = program->native_stats();
    summary.traces   += info.traces;
    summary.compiled += info.compiled;
    summary.loaded   += info.loaded;
    return {};
  }

  auto probe(fs::path const& path, int type) -> Result<> {
    if (type == ScriptInformation::TYPE_PACKAGE) return compile<engine::stg::game::StgPackageScript>(path);
    if (type == ScriptInformation::TYPE_PLAYER) return compile<engine::stg::game::StgStagePlayerScript>(path);
    auto stage = compile<engine::stg::game::StgStageScript>(path);
    if (type != ScriptInformation::TYPE_UNKNOWN) {
      if (stage) { [[maybe_unused]] auto const ignored = compile<engine::stg::game::StgStageSystemScript>(path); }
      return stage;
    }
    // Cache every compatible registry, even after a successful probe.
    bool ok = stage.has_value();
    ok     |= compile<engine::stg::game::StgPackageScript>(path).has_value();
    ok     |= compile<engine::stg::game::StgStageSystemScript>(path).has_value();
    ok     |= compile<engine::stg::game::StgStageShotScript>(path).has_value();
    ok     |= compile<engine::stg::game::StgStageItemScript>(path).has_value();
    ok     |= compile<engine::stg::game::StgStagePlayerScript>(path).has_value();
    if (!ok) return stage;
    return {};
  }

  auto process(fs::path const& path, bool single) -> Result<> {
    auto const ext = engine::utility::ascii_case(engine::io::utf8_path(path.extension().native()), false);
    if (ext != ".dnh" && ext != ".txt" && ext != ".fx" && !single) return {};
    auto bytes = read(path);
    if (!bytes) return std::unexpected(std::move(bytes.error()));
    auto decoded = decode(path, *bytes);
    if (!decoded) return std::unexpected(std::move(decoded.error()));
    auto const& text = decoded->text;
    auto        kind = classify_script(text);
    if (
      ext == ".fx"
      || (ext == ".txt" && kind != Entry::declared && text.contains(L"technique") && text.contains(L"compile "))
    ) {
      auto source = engine::text::to_utf8(text);
      if (!source) return failure(path, "decode", "invalid shader text");
      return shader(path, *source);
    }
    if (!single && kind == Entry::fragment) {
      ++summary.fragments;
      return {};
    }
    auto info = ScriptInformation::create_script_information(
      engine::io::utf8_path(path.native()), "", *bytes, true, nullptr, dialect.semantics.typed_int64
    );
    auto const type = info != nullptr ? info->type_code() : ScriptInformation::TYPE_UNKNOWN;
    for (auto target: {Isa::sse2, Isa::avx2}) {
      if (target == Isa::avx2 && !both) break;
      runtime.options.mode   = Jit::offline;
      runtime.options.target = target;
      auto result            = probe(path, type);
      if (!result) {
        if (!single && kind == Entry::draft && type == ScriptInformation::TYPE_UNKNOWN) {
          ++summary.fragments;
          result.error().severity = Severity::warning;
          result.error().code     = "fragment";
        }
        return result;
      }
    }
    ++summary.scripts;
    return {};
  }

  auto report(Diagnostic diagnostic) -> void {
    if (diagnostic.severity == Severity::warning) ++summary.warnings;
    else ++summary.errors;
    engine::io::diagnostic(format_diagnostic_line(diagnostic) + "\n");
    summary.diagnostics.push_back(std::move(diagnostic));
  }
};
}  // namespace

auto precompile(std::string_view input, PrecompileOptions options) -> bool {
  auto const progress = options.progress;
  if (progress) output(format_progress_line({}) + "\n");
  auto            wide = engine::text::from_utf8(input);
  std::error_code ec;
  auto            target = wide && !wide->empty() ? fs::absolute(*wide, ec).lexically_normal() : fs::path{};
  bool const      single = !target.empty() && !ec && fs::is_regular_file(target, ec);
  auto            root   = PathProperty::module_directory();
  if (!target.empty() && !ec) {
    auto const norm_mod  = PathProperty::replace_yen_to_slash(root);
    auto const candidate = PathProperty::replace_yen_to_slash(engine::io::utf8_path(target.native()));
    auto const fold      = [](std::string_view s) { return engine::utility::ascii_case(s, false); };
    auto const mod_key   = fold(norm_mod);
    auto const targ_key  = fold(candidate);
    if (!targ_key.starts_with(mod_key)) {
      root = engine::io::utf8_path((single ? target.parent_path() : target).native());
      if (!root.empty() && !root.ends_with('/') && !root.ends_with('\\')) root += '\\';
    }
  }
  Configuration config(root, options.codepage);
  auto const    mode = options.game_mode.empty() ? config.graphics.at("game_mode") : options.game_mode;
  auto const    line_mode =
    options.multiline.empty() ? config.graphics.at("legacy_multiline_string_line_offset") : options.multiline;
  Compiler batch(std::move(root));
  batch.dialect =
    engine::script::resolve_dialect(engine::presentation::parse_game_mode(mode), config.detected_engine(), line_mode);
  batch.both = options.both;
  if (target.empty() || ec)
    batch.report({Severity::error, input.empty() ? "?" : std::string(input), 0, "input", "cannot open input"});
  else if (single) batch.add(target.parent_path(), target, true);
  else {
    for (fs::recursive_directory_iterator it(target, ec), end; !ec && it != end; it.increment(ec)) {
      if (!it->is_symlink(ec) && !ec && it->is_regular_file(ec)) batch.add(target, it->path());
      if (ec) break;
    }
    if (ec) batch.report(failure(target, "scan", "cannot enumerate directory").error());
  }
  auto const single_source =
    single && engine::utility::ascii_case(engine::io::utf8_path(target.extension().native()), false) != ".dat";
  std::vector<fs::path> work;
  for (auto const& file: batch.paths) {
    auto const ext = engine::utility::ascii_case(engine::io::utf8_path(file.extension().native()), false);
    if (ext == ".dnh" || ext == ".txt" || ext == ".fx" || (single_source)) work.push_back(file);
  }
  PrecompileProgress current{.total = static_cast<unsigned>(work.size())};
  if (progress) output(format_progress_line(current) + "\n");
  auto const target_root = single ? target.parent_path() : target;
  for (auto const& file: work) {
    if (auto result = batch.process(file, single_source); !result) batch.report(std::move(result.error()));
    ++current.done;
    current.scripts   = batch.summary.scripts;
    current.shaders   = batch.summary.shaders;
    current.fragments = batch.summary.fragments;
    current.errors    = batch.summary.errors;
    if (!progress) continue;
    auto relative = file.lexically_relative(target_root);
    if (relative.empty() || relative.has_root_path() || *relative.begin() == L"..") relative = file.filename();
    current.current_file = engine::io::utf8_path(relative.generic_wstring());
    output(format_progress_line(current) + "\n");
  }
  auto const& summary = batch.summary;
  output(format_summary_line(summary) + "\n");
  batch.files.shutdown();
  return !summary.errors && (summary.scripts || summary.shaders);
}
