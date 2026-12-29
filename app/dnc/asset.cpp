module dnc.app;
import std;
import dnc.engine.platform.desktop;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;

namespace {
using Request = engine::dx::ImageRequest;

// UTF-8 batch 2: layout and script callbacks still exchange UTF-16.
auto legacy_units(std::wstring_view text) -> int {
  return engine::platform::desktop::units(engine::text::to_utf8(text).value_or(""));
}
}  // namespace

auto Application::resolve_layout_font(engine::text::FontStyle& font) -> void {
  // Empty cached substitution means no available replacement family.
  if (auto const it = layout_faces.find(font); it != layout_faces.end()) {
    if (!it->second.empty()) font.family = it->second;
    return;
  }
  auto const available = [&](std::wstring_view name) {
    return !name.empty() && graphics.atlas.has_family(engine::text::to_utf8(name).value_or(""));
  };
  std::wstring mapped;
  if (!available(font.family)) {
    mapped = engine::platform::desktop::resolve_font_face(font);
    if (!available(mapped)) mapped.clear();
  }
  if (layout_faces.size() >= engine::limit::max_layout_font_cache_entries) layout_faces.clear();
  layout_faces.emplace(font, mapped);
  if (!mapped.empty()) font.family = std::move(mapped);
}

auto Application::layout(std::string const& text, engine::text::LayoutOptions const& spec, unsigned depth)
  -> engine::dx::TextGeometry {
  // Ruby recursively builds glyphs in the same atlas under the outer layout lock.
  std::unique_lock lock{font_gate, std::defer_lock};
  if (!depth) lock.lock();
  auto effective = spec;
  resolve_layout_font(effective.font);
  engine::dx::TextGeometry result;
  auto                     append_ruby = [&](engine::text::Placement glyph, rt::TextBatch& batch) {
    if (depth >= engine::limit::max_ruby_depth) {
      journal.report("Ruby nesting limit exceeded");
      return;
    }
    engine::text::LayoutOptions opt;
    opt.font        = effective.font;
    opt.width       = effective.width;
    opt.spacing     = glyph.pitch;
    opt.leading     = glyph.leading;
    opt.extended    = effective.extended;
    opt.font.weight = glyph.weight;
    opt.font.italic = opt.font.underline = 0;
    opt.font.height                      = glyph.size;
    opt.font.thickness                  /= 2;
    opt.left                             = glyph.x;
    opt.top                              = glyph.y;
    auto ruby                            = layout(engine::text::to_utf8(glyph.ruby).value_or(""), opt, depth + 1);
    batch.sprites.append_range(ruby.batch.sprites | std::views::as_rvalue);
  };
  engine::platform::desktop::with_metrics(
    effective.font, [&](engine::text::Measure run, engine::platform::desktop::MeasureGlyph glyph) {
    result.info =
      engine::text::layout_text(engine::text::from_utf8(text).value_or(std::wstring{}), effective, run, legacy_units);
    if (!result.info.diagnostic.empty()) journal.report(engine::text::to_utf8(result.info.diagnostic).value_or(""));
    result.batch = glyphs.build(graphics, result.info, effective, glyph, append_ruby);
  }
  );
  return result;
}

auto Application::read(std::string const& path, bool dimensions) -> rt::ImageBytes {
  auto f = files.resolve(path);
  if (!f || !f->open()) return std::unexpected("Cannot open file");
  if (f->size() <= 0) return std::unexpected("Empty image");
  auto                   n      = static_cast<std::size_t>(f->size());
  auto                   prefix = dimensions ? std::ranges::min(33uz, n) : n;
  std::vector<std::byte> data(prefix);
  if (f->read(data) != prefix) return std::unexpected("Short image read");
  if (n == prefix) return data;
  auto info = engine::image::probe(data);
  if (info && info->format == engine::image::image_format::png) return data;
  data.resize(n);
  if (f->read(std::span(data).subspan(prefix)) != n - prefix) return std::unexpected("Short image read");
  return data;
}

auto Application::install(std::string const& name) -> bool {
  if (name.empty()) return false;
  auto             path = PathProperty::get_unique(name);
  std::scoped_lock lock{font_gate};
  if (fonts.contains(path)) return true;
  auto source = files.resolve(path);
  if (!source || !source->open() || source->size() <= 0 || source->size() > 128 * 1024 * 1024) {
    warn(game::ErrorUtility::get_file_not_found_error_message(path));
    return false;
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(source->size()));
  if (source->read(bytes) != bytes.size()) return false;
  auto handle = engine::platform::desktop::install_font(bytes);
  if (!handle || !graphics.atlas.install_font(bytes)) {
    warn("Cannot register font " + path);
    return false;
  }
  fonts.emplace(path, std::move(handle));
  ++graphics.fonts;
  layout_faces.clear();
  glyphs.clear();
  journal.write("AddFontFromFile: Font loaded. [" + PathProperty::reduce_module_directory(path) + "]");
  return true;
}

auto Application::image(std::string const& path, Request request) -> rt::TextureRef {
  if (request == Request::named) return textures.named(path);
  if (request == Request::target) {
    auto [data, fresh] = textures.target(
      path, {graphics.width, graphics.height}, false, dialect.active == engine::script::Dialect::ph3_woo
    );
    if (fresh)
      journal.write("TextureManager: Render target created. [" + PathProperty::reduce_module_directory(path) + "]");
    return data;
  }
  if (path.empty()) return {};
  auto [data, fresh] = request == Request::canonical ? textures.reserve(path) : textures.request(path);
  if (!fresh || !data) return data;
  auto load = [this, data](bool async) {
    auto result = textures.complete(data, !headless || warp ? &graphics : nullptr, [&](bool probe) {
      return read(data->name, probe);
    });
    auto name   = PathProperty::reduce_module_directory(data->name);
    if (!result) {
      warn("TextureManager: Failed to load texture [" + name + "]\n\t" + std::string(result.error()));
      return false;
    }
    journal.write((async ? "TextureManager(LT): Texture loaded. [" : "TextureManager: Texture loaded. [") + name + "]");
    return true;
  };
  if (request != Request::background) return load(false) ? data : nullptr;
  if (!files.post(&textures, engine::Callback<void()>{[load, data] {
    if (!data->loaded()) load(true);
  }})) {
    textures.cancel(data);
    warn("File loader unavailable");
  }
  return data;
}

auto Application::shader(std::string const& name, std::string const* text)
  -> std::shared_ptr<engine::preload::GpuEffect> {
  auto id      = text ? name : PathProperty::get_unique(name);
  auto prepare = [&](decltype(effects)::mapped_type item) -> decltype(effects)::mapped_type {
    if (std::this_thread::get_id() != render_thread) return item;
    if (!graphics.active() || graphics.resolve(item).generation) return item;
    std::scoped_lock lock{shader_gate};
    if (auto it = effects.find(id); it != effects.end() && it->second == item) effects.erase(it);
    return {};
  };
  {
    std::unique_lock lock{shader_gate};
    if (auto it = effects.find(id); it != effects.end()) {
      auto item = it->second;
      lock.unlock();
      return prepare(std::move(item));
    }
  }
  auto result = programs.load(id, [&] {
    auto label = text ? text->substr(0, 128) : PathProperty::reduce_module_directory(id);
    if (text && text->size() > label.size()) {
      while (!label.empty() && (static_cast<unsigned char>((*text)[label.size()]) & 0xc0) == 0x80) label.pop_back();
    }
    auto compiled = rt::compile_shader(graphics, &files, {.key = id, .label = label, .text = text});
    if (compiled)
      journal.write(text ? "ShaderManager: Shader loaded. " + label : "ShaderManager: Shader loaded [" + label + "]");
    return compiled;
  });
  if (!result) {
    journal.write(programs.last_error(), Level::error);
    return {};
  }
  auto fresh     = std::make_unique<engine::preload::GpuEffect>();
  fresh->program = *result;
  auto effect    = [&] {
    std::scoped_lock lock{shader_gate};
    return effects.try_emplace(id, std::move(fresh)).first->second;
  }();
  if (std::this_thread::get_id() != render_thread) shaders_pending = true;
  return prepare(std::move(effect));
}

// Loader threads only publish programs. Create pipelines on the render thread outside the cache lock.
auto Application::warm_shaders() -> void {
  if (!shaders_pending.exchange(false)) return;
  std::vector<decltype(effects)::mapped_type> pending;
  {
    std::scoped_lock lock{shader_gate};
    for (auto const& effect: effects | std::views::values)
      if (!effect->handle.generation) pending.push_back(effect);
  }
  for (auto const& effect: pending)
    if (!graphics.resolve(effect).generation) {
      std::scoped_lock lock{shader_gate};
      std::erase_if(effects, [&](auto const& entry) { return entry.second == effect; });
    }
}

auto Application::connect_assets() -> void {
  api.units.emplace(engine::platform::desktop::units);
  api.image.emplace([this](auto const& path, Request request) { return image(path, request); });
  api.sound.emplace([this](auto const& name, bool create) -> rt::Player {
    if (name.empty()) return {};
    auto path   = PathProperty::get_unique(name);
    auto result = sounds->acquire(path, create, [&]() -> engine::result<engine::ByteSource> {
      auto source = files.open(path);
      if (source && source->size() <= 64) return std::unexpected{engine::error::invalid_stream};
      return source;
    }, dialect.semantics.typed_int64);
    if (result) return *result;
    if (result.error() == engine::error::read_failed) warn(game::ErrorUtility::get_file_not_found_error_message(path));
    else journal.write("Audio decode failed: " + PathProperty::reduce_module_directory(path), Level::error);
    return {};
  });
  api.program.emplace([this](auto& dest, auto const& path) {
    dest.effect = shader(path);
    return static_cast<bool>(dest.effect);
  });
  api.model.emplace([this](auto& mesh, auto const& path) {
    auto id     = PathProperty::get_unique(path);
    auto parsed = meshes.acquire(id, [&]() -> rt::MeshResult {
      auto data = read(id);
      if (!data) return std::unexpected(engine::mesh::ParseError{0, L"Cannot read mesh"});
      auto result = rt::parse_mesh(
        {*data, PathProperty::get_file_directory(id), mesh.skinned ? rt::MeshKind::skinned : rt::MeshKind::plain},
        [this](auto const& name) { return image(name, Request::file); }
      );
      if (result) {
        auto const kind = mesh.skinned ? "ElfreinaMesh" : "MetasequoiaMesh";
        journal.write(std::format("{}: Mesh loaded. [{}]", kind, PathProperty::reduce_module_directory(id)));
      }
      return result;
    });
    if (!parsed) {
      journal.write(
        std::format(
          "DxMesh: Failed to load mesh [{}] {} [Line={}]",
          PathProperty::reduce_module_directory(id),
          engine::text::to_utf8(parsed.error().message).value_or(""),
          parsed.error().line
        ),
        Level::error
      );
      return false;
    }
    mesh.asset = *parsed;
    mesh.path_ = id;
    if (mesh.skinned) {
      std::scoped_lock lock{shader_gate};
      if (auto it = effects.find("__NAME_DEFAULT_SKINNED_MESH__"); it != effects.end()) {
        mesh.skin         = std::make_unique<engine::dx::Shader>();
        mesh.skin->device = &api;
        mesh.skin->effect = it->second;
      }
    }
    return true;
  });
  // UTF-8 batch 2: the script host still expects UTF-16 diagnostics.
  api.last_error.emplace([this] { return programs.last_error(); });
  api.font.emplace([this](auto const& path) { return install(path); });
  api.layout.emplace([this](auto const& text, auto spec) {
    spec.extended = dialect.semantics.typed_int64;
    return layout(text, spec);
  });
  api.save.emplace([this](auto* img, auto const& path, auto const& area) {
    auto asset = img && img->data ? img->data->asset() : nullptr;
    if (asset && graphics.active()) {
      graphics.resolve(asset);
      if (asset->target && capture(asset->rt, path, gfx::Region{area.left, area.top, area.right, area.bottom})) return;
    }
    journal.write("Cannot save snapshot", Level::error);
  });
}
