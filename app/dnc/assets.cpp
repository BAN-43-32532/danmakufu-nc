#include "app.hpp"

namespace {
using Request = engine::dx::ImageRequest;

int units(std::wstring_view text) {
  if (text.empty() || text.size() > INT_MAX / 2) return 0;
  std::vector<WORD> flags(text.size());
  if (!GetStringTypeExW(0, CT_CTYPE3, text.data(), static_cast<int>(text.size()), flags.data())) return 0;
  return static_cast<int>(text.size() * 2)
       - static_cast<int>(std::ranges::count_if(flags, [](WORD w) { return (w & C3_HALFWIDTH) != 0; }));
}

struct ReleaseFace {
  void operator()(HFONT h) const noexcept { DeleteObject(h); }
};

struct ReleaseDCHandle {
  void operator()(HDC dc) const noexcept { ReleaseDC(nullptr, dc); }
};

struct Metrics {
  LOGFONTW                                                     spec{};
  std::unique_ptr<std::remove_pointer_t<HDC>, ReleaseDCHandle> dc{GetDC(nullptr)};
  std::unique_ptr<std::remove_pointer_t<HFONT>, ReleaseFace>   face;

  explicit Metrics(engine::text::FontStyle const& f):
    spec{
      f.height,
      f.width,
      f.escapement,
      f.orientation,
      f.weight,
      f.italic,
      f.underline,
      f.strike,
      f.charset,
      f.output,
      f.clip,
      f.quality,
      f.pitch,
      {}
    } {
    std::ranges::copy(f.family | std::views::take(LF_FACESIZE - 1), spec.lfFaceName);
  }

  HGDIOBJ select(int height) {
    if (!dc) return nullptr;
    if (!face || height != spec.lfHeight) {
      spec.lfHeight = height;
      face.reset(CreateFontIndirectW(&spec));
    }
    return face ? SelectObject(dc.get(), face.get()) : nullptr;
  }

  engine::text::Extent run(std::wstring_view s, int height) {
    SIZE extent{};
    if (auto old = select(height)) {
      if (
        s.size() <= INT_MAX
        && !s.empty()
        && !GetTextExtentPoint32W(dc.get(), s.data(), static_cast<int>(s.size()), &extent)
      )
        extent = {};
      SelectObject(dc.get(), old);
    }
    return {static_cast<int>(extent.cx), static_cast<int>(extent.cy)};
  }

  std::optional<rt::GlyphMetrics> glyph(engine::text::GlyphCacheKey const& k) {
    auto old = select(k.font.height);
    if (!old) return {};
    TEXTMETRICW  tm{};
    GLYPHMETRICS gm{};
    MAT2         mat{
      {0, 1},
      {0, 0},
      {0, 0},
      {0, 1}
    };
    auto ok = GetTextMetricsW(dc.get(), &tm);
    auto n  = k.code > 0xffff ? GDI_ERROR : GetGlyphOutlineW(dc.get(), k.code, GGO_METRICS, &gm, 0, nullptr, &mat);
    if (n == GDI_ERROR) n = GetGlyphOutlineW(dc.get(), 0, GGO_METRICS | GGO_GLYPH_INDEX, &gm, 0, nullptr, &mat);
    SelectObject(dc.get(), old);
    if (!ok || n == GDI_ERROR) return {};
    return rt::GlyphMetrics{
      engine::text::clamp_pixel(static_cast<std::int64_t>(tm.tmHeight) - tm.tmInternalLeading), gm.gmCellIncX
    };
  }
};
}  // namespace

engine::dx::TextGeometry
Application::layout(std::wstring const& text, engine::text::LayoutOptions const& spec, unsigned depth) {
  engine::dx::TextGeometry result;
  Metrics                  metrics(spec.font);
  result.info =
    engine::text::layout_text(text, spec, [&](auto run, int height) { return metrics.run(run, height); }, units);
  if (!result.info.diagnostic.empty()) journal.report(result.info.diagnostic);
  result.batch = glyphs.build(graphics, result.info, spec, [&](auto const& k) {
    return metrics.glyph(k);
  }, [&](engine::text::Placement glyph, rt::TextBatch& batch) {
    if (depth >= 32) {
      journal.report(L"Ruby nesting limit exceeded");
      return;
    }
    engine::text::LayoutOptions opt;
    opt.font        = spec.font;
    opt.width       = spec.width;
    opt.spacing     = glyph.pitch;
    opt.leading     = glyph.leading;
    opt.font.weight = FW_BOLD;
    opt.font.italic = opt.font.underline = 0;
    opt.font.height                      = glyph.size;
    opt.font.thickness                  /= 2;
    opt.left                             = glyph.x;
    opt.top                              = glyph.y;
    auto ruby                            = layout(std::wstring(glyph.ruby), opt, depth + 1);
    batch.sprites.append_range(ruby.batch.sprites | std::views::as_rvalue);
  });
  return result;
}

rt::ImageBytes Application::read(std::wstring const& path, bool dimensions) {
  auto f = files.resolve(path);
  if (!f || !f->open()) return std::unexpected(L"Cannot open file");
  if (f->size() <= 0) return std::unexpected(L"Empty image");
  auto                   n      = static_cast<std::size_t>(f->size());
  auto                   prefix = dimensions ? std::min<std::size_t>(33, n) : n;
  std::vector<std::byte> data(prefix);
  if (f->read(data) != prefix) return std::unexpected(L"Short image read");
  if (n == prefix) return data;
  auto info = engine::image::probe(data);
  if (info && info->format == engine::image::image_format::png) return data;
  data.resize(n);
  if (f->read(std::span(data).subspan(prefix)) != n - prefix) return std::unexpected(L"Short image read");
  return data;
}

bool Application::install(std::wstring const& name) {
  if (name.empty()) return false;
  auto path = PathProperty::get_unique(name);
  if (fonts.contains(path)) return true;
  auto source = files.resolve(path);
  if (!source || !source->open() || source->size() <= 0 || source->size() > 128 * 1024 * 1024) {
    warn(game::ErrorUtility::get_file_not_found_error_message(path));
    return false;
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(source->size()));
  if (source->read(bytes) != bytes.size()) return false;
  DWORD                             count{};
  std::unique_ptr<void, RemoveFont> handle(
    AddFontMemResourceEx(bytes.data(), static_cast<DWORD>(bytes.size()), nullptr, &count)
  );
  if (!handle || !graphics.atlas.install_font(bytes)) {
    warn(L"Cannot register font " + path);
    return false;
  }
  fonts.emplace(path, std::move(handle));
  ++graphics.fonts;
  glyphs.clear();
  journal.write(L"AddFontFromFile: Font loaded. [" + PathProperty::reduce_module_directory(path) + L"]");
  return true;
}

rt::TextureRef Application::image(std::wstring const& path, Request request) {
  if (request == Request::named) return textures.named(path);
  if (request == Request::target) {
    auto [data, fresh] = textures.target(path, {graphics.width, graphics.height});
    if (fresh)
      journal.write(L"TextureManager: Render target created. [" + PathProperty::reduce_module_directory(path) + L"]");
    return data;
  }
  if (path.empty()) return {};
  auto [data, fresh] = request == Request::canonical ? textures.reserve(path) : textures.request(path);
  if (!fresh || !data) return data;
  auto load = [this, data](bool async) {
    auto result = textures.complete(data, graphics.active() ? &graphics : nullptr, [&](bool probe) {
      return read(data->name, probe);
    });
    auto name   = PathProperty::reduce_module_directory(data->name);
    if (!result) {
      warn(L"TextureManager: Failed to load texture [" + name + L"]\n\t" + std::wstring(result.error()));
      return false;
    }
    journal.write(
      (async ? L"TextureManager(LT): Texture loaded. [" : L"TextureManager: Texture loaded. [") + name + L"]"
    );
    return true;
  };
  if (request != Request::background) return load(false) ? data : nullptr;
  if (!files.post(&textures, engine::Callback<void()>{[load, data] {
    if (!data->loaded()) load(true);
  }})) {
    textures.cancel(data);
    warn(L"File loader unavailable");
  }
  return data;
}

std::shared_ptr<engine::preload::GpuEffect> Application::shader(std::wstring const& name, std::string const* text) {
  auto id = text ? name : PathProperty::get_unique(name);
  {
    std::scoped_lock lock(shader_gate);
    if (auto it = effects.find(id); it != effects.end()) return it->second;
  }
  auto result = programs.load(id, [&] {
    auto label =
      text ? engine::text::from_utf8(text->substr(0, 128)).value_or(L"") : PathProperty::reduce_module_directory(id);
    auto compiled = rt::compile_shader(graphics, &files, {id, label, text});
    if (compiled)
      journal.write(
        text ? L"ShaderManager: Shader loaded. " + label : L"ShaderManager: Shader loaded [" + label + L"]"
      );
    return compiled;
  });
  if (!result) {
    journal.write(programs.last_error(), Level::error);
    return {};
  }
  auto fresh     = std::make_unique<engine::preload::GpuEffect>();
  fresh->program = *result;
  std::scoped_lock lock(shader_gate);
  return effects.try_emplace(id, std::move(fresh)).first->second;
}

void Application::connect_assets() {
  api.units.emplace(units);
  api.image.emplace([this](auto const& path, Request request) { return image(path, request); });
  api.sound.emplace([this](auto const& name, bool create) -> rt::Player {
    if (name.empty()) return {};
    auto path   = PathProperty::get_unique(name);
    auto result = sounds->acquire(path, create, [&] { return files.open(path); });
    if (result) return *result;
    if (result.error() == engine::error::read_failed) warn(game::ErrorUtility::get_file_not_found_error_message(path));
    else journal.write(L"Audio decode failed: " + PathProperty::reduce_module_directory(path), Level::error);
    return {};
  });
  api.program.emplace([this](auto& dest, auto const& path) {
    dest.effect = shader(path);
    return bool(dest.effect);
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
        auto const kind = mesh.skinned ? L"ElfreinaMesh" : L"MetasequoiaMesh";
        journal.write(std::format(L"{}: Mesh loaded. [{}]", kind, PathProperty::reduce_module_directory(id)));
      }
      return result;
    });
    if (!parsed) {
      journal.write(
        std::format(
          L"DxMesh: Failed to load mesh [{}] {} [Line={}]",
          PathProperty::reduce_module_directory(id),
          parsed.error().message,
          parsed.error().line
        ),
        Level::error
      );
      return false;
    }
    mesh.asset = *parsed;
    mesh.path_ = id;
    if (mesh.skinned) {
      std::scoped_lock lock(shader_gate);
      if (auto it = effects.find(L"__NAME_DEFAULT_SKINNED_MESH__"); it != effects.end()) {
        mesh.skin         = std::make_unique<engine::dx::Shader>();
        mesh.skin->device = &api;
        mesh.skin->effect = it->second;
      }
    }
    return true;
  });
  api.last_error.emplace([this] { return programs.last_error(); });
  api.font.emplace([this](auto const& path) { return install(path); });
  api.layout.emplace([this](auto const& text, auto const& spec) { return layout(text, spec); });
  api.save.emplace([this](auto* img, auto const& path, auto const& area) {
    auto asset = img && img->data ? img->data->asset() : nullptr;
    if (asset && graphics.active()) {
      graphics.resolve(asset);
      if (asset->target && capture(asset->rt, path, gfx::Region{area.left, area.top, area.right, area.bottom})) return;
    }
    journal.write(L"Cannot save snapshot", Level::error);
  });
}
