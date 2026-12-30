module dnc.app;
import std;
import dnc.engine.platform.desktop;
import dnc.app.diagnostic;
import dnc.engine.stg.game;
import dnc.engine.session;
import dnc.engine.session.render_session;
import dnc.engine.core.utility;
import dnc.engine.script;
import dnc.engine.script.vm;
import dnc.engine.audio.sound;

namespace chrono = std::chrono;
namespace ranges = std::ranges;
namespace views  = std::views;

namespace {
using Request = engine::dx::ImageRequest;

// UTF-8 batch 2: layout and script callbacks still exchange UTF-16.
auto legacy_units(std::wstring_view text) -> int {
  return engine::platform::desktop::units(engine::text::to_utf8(text).value_or(""));
}
}  // namespace

struct Application::StageAssets {
  std::mutex                                                        gate;
  std::map<std::string, std::shared_ptr<engine::preload::GpuImage>> packed;
  std::size_t                                                       packed_bytes{};

  // This is a read-only probe. Only the script's AddArchiveFile can change the live namespace.
  auto prime_archive(std::string const& path) -> void {
    auto entries = engine::vfs::index_archive(path);
    if (!entries) return;
    constexpr auto capacity = 48uz << 20;
    for (auto const& entry: *entries) {
      auto const ext = engine::utility::ascii_case(PathProperty::get_file_extension(entry.name), false);
      if (ext != ".png" && ext != ".bmp" && ext != ".jpg" && ext != ".jpeg" && ext != ".webp" && ext != ".dds")
        continue;
      if (!entry.size || entry.size > capacity) continue;
      {
        std::scoped_lock lock{gate};
        if (packed_bytes >= capacity || packed.size() >= 128) break;
      }
      auto item = std::make_unique<engine::preload::GpuImage>();
      item->encoded.resize(static_cast<std::size_t>(entry.size));
      if (!entry.read(item->encoded)) continue;
      auto const header = engine::image::probe(item->encoded);
      if (!header || std::uint64_t{header->width} * header->height > (capacity - entry.size) / 4) continue;
      auto pixels = engine::image::prepare_texture(item->encoded, engine::preload::bmp_color_key(entry.name));
      if (!pixels) continue;
      item->keyed = engine::preload::bmp_color_key(entry.name);

      item->pixels = std::move(*pixels);
      item->remember_alpha();
      auto const       footprint = item->pixels.rgba.size() + item->encoded.size();
      std::scoped_lock lock{gate};
      if (footprint <= capacity - packed_bytes && packed.try_emplace(entry.name, std::move(item)).second)
        packed_bytes += footprint;
    }
  }

  std::atomic<unsigned>                               pending{};
  std::map<std::string, engine::session::MeshObjects> meshes;
  std::map<std::string, std::string>                  text;
  std::set<std::string>                               scheduled, used;
  std::string                                         manifest;
  std::size_t                                         bytes{};
  std::uint64_t                                       epoch{};

  auto observe(std::string const& name) -> void {
    std::scoped_lock lock{gate};
    if (!manifest.empty() && used.size() < 256 && name.size() < 4096 && !name.contains('\n')) used.insert(name);
  }
};

auto Application::flush_manifest() -> void {
  if (!stage_assets) return;
  auto&       state = *stage_assets;
  std::string file, body;
  {
    std::scoped_lock lock{state.gate};
    file = std::exchange(state.manifest, {});
    for (auto const& name: state.used) body += name + '\n';
    state.used.clear();
  }
  if (file.empty() || body.empty()) return;
  auto save = [file = std::move(file), body = std::move(body)] {
    if (engine::io::directories(engine::io::native_path(PathProperty::get_file_directory(file))))
      static_cast<void>(engine::io::atomic_write(engine::io::native_path(file), std::as_bytes(std::span{body}), false));
  };
  if (!core.context.jobs.post_loading(save)) save();
}

auto Application::connect_preload() -> void {
  api.async_stage =
    !headless && (!sampling || loading_bench) && !telemetry::Order::active() && core.context.jobs.compute_workers() > 0;
  if (!api.async_stage) return;
  stage_assets = std::make_unique<StageAssets>();
  api.client.stage_fence.emplace([this](
                                   engine::script::ScriptValue const*        key,
                                   engine::script::ScriptValue const*        area,
                                   engine::runtime::ScriptCommonDataManager* manager
                                 ) {
    if (std::this_thread::get_id() != render_thread || !system || !system->preparing) return;
    if (key && (area || manager)) {
      auto const name = area ? engine::script::common_key(area->as_string()) : manager->get_default_area_name();
      system->commit_stage(true, engine::script::common_key(key->as_string()), name);
    } else system->commit_stage(true);
  });
  api.client.preload.emplace([this](engine::script::AssetIndex const& assets) {
    // The preparation jobs have already traversed this graph. Do not start a second
    // wave of speculative decoding if an initializer mounts a new archive.
    if (std::this_thread::get_id() == render_thread && system) {
      auto const& cache = system->get_script_engine_cache();
      if (cache && cache->committing) return;
    }
    for (auto const& [path, role]: assets.paths) {
      if (
        role == engine::script::AssetRole::candidate
        && std::this_thread::get_id() == render_thread
        && system
        && !system->preparing
        && !system->get_stage_controller()
      )
        system->prime_script(path, -1);
      else if (role == engine::script::AssetRole::file) api.prime_asset(path);
    }
  });
  api.assets_ready.emplace([this](bool wait) {
    while (stage_assets->pending.load() || graphics.warmup.pending()) {
      if (!wait) return false;
      std::this_thread::sleep_for(chrono::microseconds{100});
    }
    if (wait) return true;
    // A fast/uncapped run need not have a post-present wait.
    if (!graphics.active()) return true;
    if (shaders_pending.load()) return false;
    return !graphics.warmup.has_work() || timing.fast || graphics.retirement.slack_ns < 1'000'000;
  });
  api.stage_text.emplace([this](std::string const& path, bool reload) -> std::string {
    auto const id    = PathProperty::get_unique(path);
    auto&      state = *stage_assets;
    state.observe(id);
    std::scoped_lock lock{state.gate};
    auto             node = state.text.extract(id);
    if (!reload && node && state.epoch == files.epoch()) return std::move(node.mapped());
    return {};
  });
  api.prime_asset.emplace([this](std::string const& name) {
    if (name.empty() || name.size() > 4096) return;
    auto const id  = PathProperty::get_unique(name);
    auto const ext = engine::utility::ascii_case(PathProperty::get_file_extension(id), false);
    if (ext == ".png" || ext == ".bmp" || ext == ".jpg" || ext == ".jpeg" || ext == ".dds" || ext == ".webp") {
      graphics.warmup.enqueue(id);
      return;
    }
    if (
      ext != ".mqo"
      && ext != ".fx"
      && ext != ".hlsl"
      && ext != ".wav"
      && ext != ".ogg"
      && ext != ".opus"
      && ext != ".flac"
      && ext != ".txt"
      && ext != ".dat"
      && ext != ".dnh"
    )
      return;
    auto       state = stage_assets;
    auto const epoch = files.epoch();
    {
      std::scoped_lock lock{state->gate};
      if (state->epoch != epoch) {
        state->epoch = epoch;
        state->scheduled.clear();
        state->meshes.clear();
        state->text.clear();
        state->bytes = 0;
      }
      if (state->scheduled.size() >= 384 || !state->scheduled.insert(id).second) return;
      ++state->pending;
    }
    if (!core.context.jobs.post_compute([this, state, id, ext, epoch] {
      struct Done {
        StageAssets& state;
        ~Done() { --state.pending; }
      } done{*state};
      if (files.epoch() != epoch) return;
      if (ext == ".wav" || ext == ".ogg" || ext == ".opus" || ext == ".flac") {
        if (auto bytes = files.open(id)) sounds->prime(id, std::move(*bytes));
        return;
      }
      if (ext == ".fx" || ext == ".hlsl") {
        auto program = rt::compile_shader(graphics, &files, {.key = id, .label = id});
        if (!program || files.epoch() != epoch) return;
        auto item     = std::make_unique<engine::preload::GpuEffect>();
        item->program = std::move(*program);
        std::scoped_lock lock{shader_gate};
        if (effects.try_emplace(id, std::move(item)).second) shaders_pending = true;
        return;
      }
      if (ext == ".dat") {
        state->prime_archive(id);
        return;
      }
      auto source = files.open(id);
      if (!source || !source->size() || source->size() > (16u << 20)) return;
      {
        std::scoped_lock lock{state->gate};
        if (state->epoch != epoch || state->bytes + source->size() > (64u << 20)) return;
        state->bytes += source->size();
      }
      std::string data(static_cast<std::size_t>(source->size()), '\0');
      auto        bytes = std::as_writable_bytes(std::span{data});
      if (source->read(bytes) != bytes.size()) return;
      if (ext == ".mqo") {
        auto parsed = engine::session::metasequoia(bytes, PathProperty::get_file_directory(id));
        if (!parsed) return;
        for (auto const& material: parsed->materials)
          if (!material.path.empty()) graphics.warmup.enqueue(PathProperty::get_unique(material.path));
        std::scoped_lock lock{state->gate};
        if (state->epoch == epoch) state->meshes.emplace(id, std::move(*parsed));
      } else {
        std::scoped_lock lock{state->gate};
        if (state->epoch == epoch) state->text.emplace(id, std::move(data));
      }
    }))
      --state->pending;
  });
  api.stage_manifest.emplace([this](std::string const& main, std::string const& player, int index) {
    flush_manifest();
    if (core.config.scripts.empty()) return;
    auto const key   = std::format("{}\n{}\n{}", main, player, index);
    auto const file  = core.config.scripts
                     + std::format("/stage-{:016x}.hot", engine::script::fingerprint(std::as_bytes(std::span{key})));
    auto       state = stage_assets;
    {
      std::scoped_lock lock{state->gate};
      state->manifest = file;
      ++state->pending;
    }
    if (!core.context.jobs.post_loading([this, state, file] {
      if (auto stream = engine::io::File::reader(engine::io::native_path(file))) {
        auto const size = stream->size().value_or(0);
        if (size && size <= (1u << 20)) {
          std::string data(static_cast<std::size_t>(size), '\0');
          if (stream->read_exact(0, std::as_writable_bytes(std::span{data}))) {
            auto const root = PathProperty::module_directory();
            for (auto line: data | views::split('\n') | views::take(256)) {
              auto const path = std::string{line.begin(), line.end()};
              if (path.starts_with(root) && !path.contains("..")) api.prime_asset(path);
            }
          }
        }
      }
      --state->pending;
    }))
      --state->pending;
  });
}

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
    mapped = engine::platform::desktop::resolve_font_face(font, font_context);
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
    batch.sprites.append_range(ruby.batch.sprites | views::as_rvalue);
  };
  engine::platform::desktop::with_metrics(
    effective.font, [&](engine::text::Measure run, engine::platform::desktop::MeasureGlyph glyph) {
    result.info =
      engine::text::layout_text(engine::text::from_utf8(text).value_or(std::wstring{}), effective, run, legacy_units);
    if (!result.info.diagnostic.empty()) journal.report(engine::text::to_utf8(result.info.diagnostic).value_or(""));
    result.batch = glyphs.build(graphics, result.info, effective, glyph, append_ruby);
  }, font_context
  );
  return result;
}

auto Application::read(std::string const& path, bool dimensions) -> rt::ImageBytes {
  auto f = files.resolve(path);
  if (!f || !f->open()) return std::unexpected("Cannot open file");
  if (f->size() <= 0) return std::unexpected("Empty image");
  auto                   n      = static_cast<std::size_t>(f->size());
  auto                   prefix = dimensions ? ranges::min(33uz, n) : n;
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
  auto handle = engine::platform::desktop::install_font(bytes, font_context);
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
  if (stage_assets) stage_assets->observe(data->name);
  auto load = [this, data](bool async) {
    std::shared_ptr<engine::preload::GpuImage> packed;
    if (stage_assets) {
      auto&            state = *stage_assets;
      std::scoped_lock lock{state.gate};
      if (!state.packed.empty()) {
        auto node = state.packed.extract(PathProperty::get_file_name(data->name));
        if (node) {
          packed              = std::move(node.mapped());
          state.packed_bytes -= packed->pixels.rgba.size() + packed->encoded.size();
        }
      }
    }
    // TextureCatalog still opens the real file and compares all encoded bytes before promotion.
    if (packed) {
      std::scoped_lock lock{graphics.published_mutex};
      graphics.published[data->name] = packed;
    }
    auto result = textures.complete(data, !headless || warp ? &graphics : nullptr, [&](bool probe) {
      return read(data->name, probe);
    });
    auto name   = PathProperty::reduce_module_directory(data->name);
    if (!result) {
      warn("TextureManager: Failed to load texture [" + name + "]\n\t" + std::string(result.error()));
      return false;
    }
    if (!result->empty()) journal.write("TextureManager: Recovered [" + name + "] " + *result);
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
  auto id = text ? name : PathProperty::get_unique(name);
  if (stage_assets && !text) stage_assets->observe(id);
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
  shaders_pending = true;
  return prepare(std::move(effect));
}

// Loader threads only publish programs. Create pipelines on the render thread outside the cache lock.
auto Application::warm_shaders() -> void {
  if (!shaders_pending.exchange(false)) return;
  auto const deadline = chrono::steady_clock::now() + chrono::microseconds{1800};
  for (;;) {
    decltype(effects)::mapped_type effect;
    {
      std::scoped_lock lock{shader_gate};
      for (auto const& item: effects | views::values)
        if (!item->handle.generation || !item->warmed) {
          effect = item;
          break;
        }
    }
    if (!effect) return;
    if (!graphics.resolve(effect).generation) {
      std::scoped_lock lock{shader_gate};
      std::erase_if(effects, [&](auto const& entry) { return entry.second == effect; });
    } else effect->warmed = core.output.visit([&](auto& gpu) { return gpu.warm_shader(effect->handle, deadline); });
    if (chrono::steady_clock::now() >= deadline || !effect->warmed) {
      shaders_pending = true;
      return;
    }
  }
}

auto Application::connect_assets() -> void {
  api.units.emplace(engine::platform::desktop::units);
  api.image.emplace([this](auto const& path, Request request) { return image(path, request); });
  api.sound.emplace([this](auto const& name, bool create) -> rt::Player {
    if (name.empty()) return {};
    auto path = PathProperty::get_unique(name);
    if (stage_assets) stage_assets->observe(path);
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
    auto id = PathProperty::get_unique(path);
    if (stage_assets) stage_assets->observe(id);
    auto parsed = meshes.acquire(id, [&]() -> rt::MeshResult {
      if (stage_assets && !mesh.skinned) {
        auto&            state = *stage_assets;
        std::unique_lock lock{state.gate};
        auto             node = state.meshes.extract(id);
        if (node && state.epoch == files.epoch()) {
          lock.unlock();
          auto asset = std::make_unique<rt::MeshAsset>();
          for (auto const& mat: node.mapped().materials)
            asset->surfaces.emplace_back(
              mat.material, mat.path.empty() ? rt::TextureRef{} : image(mat.path, Request::file)
            );
          for (auto& part: node.mapped().parts) {
            auto& out    = asset->parts.emplace_back();
            out.material = part.material;
            out.vertices = std::move(part.vertices);
          }
          return rt::MeshRef{std::move(asset)};
        }
      }
      auto data = read(id);
      if (!data) return std::unexpected(engine::mesh::ParseError{0, L"Cannot read mesh"});
      auto const dir    = PathProperty::get_file_directory(id);
      auto const ext    = engine::utility::ascii_case(PathProperty::get_file_extension(id), false);
      auto const modern = ext == ".glb" || ext == ".gltf" || engine::mesh::is_gltf(*data);
      auto       result = rt::parse_mesh(
        {*data,
         dir,
         modern         ? rt::MeshKind::gltf
         : mesh.skinned ? rt::MeshKind::skinned
                        : rt::MeshKind::plain},
        [this](auto const& name) { return image(name, Request::file); },
        [this, &dir](std::string const& name) { return read(PathProperty::get_unique(dir + name)); }
      );
      if (result) {
        auto const kind = modern ? "glTF" : mesh.skinned ? "ElfreinaMesh" : "MetasequoiaMesh";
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
    if (mesh.skinned && !mesh.asset->gltf) {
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
