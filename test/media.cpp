import std;
import dnc.engine.core.type;
import dnc.engine.core.vfs;
import dnc.engine.asset.image;
import dnc.engine.asset.gltf;
import dnc.engine.core.math;
import dnc.engine.audio;
import dnc.engine.graphics;
import dnc.engine.session.render_session;
import dnc.test.texture;

namespace {
namespace fs     = std::filesystem;
namespace ranges = std::ranges;
namespace chrono = std::chrono;
using namespace engine;
using namespace engine::audio;
using namespace engine::graphics;
using Bytes = std::vector<std::byte>;

auto read(fs::path const& path) -> Bytes {
  auto file = io::File::reader(path);
  if (!file) return {};
  Bytes result(static_cast<std::size_t>(file->size().value_or(0)));
  if (!file->read_exact(0, result)) return {};
  return result;
}

auto micros(auto run) -> double {
  auto const start = chrono::steady_clock::now();
  run();
  return chrono::duration<double, std::micro>{chrono::steady_clock::now() - start}.count();
}

auto verify_audio(fs::path const& dir) -> bool {
  constexpr auto     count = 4800uz;
  std::vector<float> ref(count), decoded(count), other(count);
  for (auto codec_name: {"wav", "flac", "opus"}) {
    auto const file   = read(dir / (std::string{"short."} + codec_name));
    auto       cached = Decoder::open(ByteSource::memory(file));
    auto       stream = Decoder::open(ByteSource::memory(file), false);
    if (
      !cached
      || !stream
      || !cached->resident()
      || stream->resident()
      || stream->info().sample_rate != 48000
      || stream->info().channels != 1
      || stream->info().frames != count
    )
      return false;
    if (cached->read(decoded) != count || stream->read(other) != count || decoded != other) return false;
    if (stream->info().codec == codec::wav) ref = decoded;
    auto const opus = stream->info().codec == codec::opus;
    double     error_sum{};
    for (auto i = 0uz; i < count; ++i) {
      auto const delta = ref[i] - decoded[i];
      error_sum       += delta * delta;
    }
    auto const rms = std::sqrt(error_sum / count);
    std::println("{} frames={} rms={}", codec_name, count, rms);
    if (opus ? rms > 0.03 : rms != 0) return false;
    if (!stream->seek(777) || stream->tell() != 777 || stream->read(std::span{other}.first(128)) != 128) return false;
    for (auto i = 0uz; i < 128; ++i)
      if (std::abs(other[i] - decoded[777 + i]) > (opus ? 0.001f : 0.f)) return false;
    if (!stream->seek(900) || stream->read(other, {800, 1000}) != count) return false;
    for (auto i = 0uz; i < count; ++i)
      if (std::abs(other[i] - decoded[800 + (100 + i) % 200]) > (opus ? 0.001f : 0.f)) return false;
    AudioSystem system{audio_output_mode::offline_pcm, {}, true, 48000};
    auto        voice = system.create_voice(ByteSource::memory(file));
    if (!voice || !system.play(*voice) || !system.render_offline(*voice, other)) return false;
  }
  return true;
}

auto verify_channels(fs::path const& dir) -> bool {
  for (auto bits: {24, 32}) {
    auto                   file = read(dir / std::format("stereo{}.flac", bits));
    auto                   data = Decoder::open(ByteSource::memory(file), false);
    std::array<float, 128> samples{};
    if (
      !data
      || data->info().channels != 2
      || data->info().frames != 64
      || std::cmp_not_equal(data->info().bits_per_sample, bits)
      || data->read(samples) != 64
    )
      return false;
    for (auto i = 0uz; i < 64; ++i) {
      auto const expected = (static_cast<float>(i) - 32.f) / 64.f + std::ldexp(1.f, 1 - bits);
      if (samples[i * 2] != expected || samples[i * 2 + 1] != -expected) return false;
    }
    std::array<float, 2> one{};
    if (!data->seek(32) || data->read(one) != 1 || one[0] != samples[64] || one[1] != samples[65]) return false;
    std::println("FLAC {}-bit stereo and seek passed", bits);
  }
  for (auto channels: {2u, 6u}) {
    auto file = read(dir / std::format("ch{}.opus", channels));
    // Single-segment BOS page. OpusHead pre-skip is a little-endian uint16 at offset 10.
    if (file.size() < 40 || (file[38] == std::byte{} && file[39] == std::byte{})) return false;
    auto               data = Decoder::open(ByteSource::memory(file), false);
    std::vector<float> signal(4800 * channels);
    if (
      !data
      || data->info().channels != channels
      || data->info().frames != 4800
      || data->read(signal) != 4800
      || !ranges::all_of(signal, [](float v) { return std::isfinite(v); })
      || !ranges::any_of(signal, [](float v) { return std::abs(v) > .05f; })
    )
      return false;
    std::vector<float> part(256 * channels);
    if (!data->seek(555) || data->read(part) != 256) return false;
    for (auto i = 0uz; i < part.size(); ++i)
      if (std::abs(part[i] - signal[555 * channels + i]) > .001f) return false;
    std::println("Opus {} channels, pre-skip and seek passed", channels);
  }
  return true;
}

auto verify_archive(fs::path const& dir) -> bool {
  auto const entries = vfs::index_archive((dir / "scene.dat").generic_string());
  if (!entries || entries->size() != 5) return false;
  auto const lookup = [&](std::string const& name) -> runtime::ImageBytes {
    auto const it = ranges::find(*entries, name, &vfs::Entry::name);
    if (it == entries->end()) return std::unexpected("missing");
    Bytes data(static_cast<std::size_t>(it->size));
    if (!it->read(data)) return std::unexpected("short read");
    return data;
  };
  auto source = lookup("model.gltf");
  if (!source) return false;
  auto model = mesh::parse_gltf(*source, lookup);
  if (!model || model->materials.front().texture != L"orange.webp") return false;
  auto image_data = lookup("orange.webp");
  if (!image_data || !image::decode(*image_data)) return false;
  for (auto const& entry: *entries) {
    if (entry.name != "short.flac" && entry.name != "short.opus") continue;
    auto input = entry.open();
    if (!input) return false;
    auto                  stream = Decoder::open(std::move(*input), false);
    std::array<float, 64> buffer{};
    if (!stream || !stream->seek(321) || stream->read(buffer) != buffer.size()) return false;
  }
  std::println("Archive mesh buffers, WebP and seekable audio passed");
  return true;
}

auto verify_mesh(fs::path const& dir) -> bool {
  auto const read_buffer = [&](std::string const& path) -> runtime::ImageBytes { return read(dir / path); };
  for (auto file: {"model.gltf", "inline.gltf", "static.glb", "skin.glb"}) {
    auto bytes = read(dir / file);
    auto model = mesh::parse_gltf(bytes, read_buffer);
    if (!model || model->parts.size() != 1 || model->parts[0].vertices.size() != 3) return false;
    auto const& v = model->parts[0].vertices[1];
    if (v.position.y != 1 || v.uv.x != 0.5f || v.color.y != 0.5f) return false;
    auto const& m = model->materials.front();
    if (!m.double_sided || m.alpha != mesh::AlphaMode::mask || m.diffuse.y != .5f) return false;
    if (m.texture.empty()) {
      auto decoded = image::decode(m.embedded);
      if (!decoded || decoded->rgba[1] != 64) return false;
    } else if (m.texture != L"orange.webp") return false;
    auto asset =
      runtime::parse_mesh({bytes, "", runtime::MeshKind::gltf}, [](std::string const&) -> runtime::TextureRef {
      return std::make_unique<runtime::TextureEntry>();
    }, read_buffer);
    if (!asset || !(*asset)->parts.front().skin.valid()) return false;
    if (model->bones.size() > 1) {
      auto const move  = model->bone_matrix({L"move", 30}, L"tip", {});
      auto const curve = model->bone_matrix({L"curve", 30}, L"tip", {});
      auto const end   = model->bone_matrix({L"move", 60}, L"tip", {});
      if (
        !move
        || !curve
        || !end
        || std::abs(move->m[3][2] + 1) > 1e-5f
        || std::abs(move->m[0][1] - 1) > 1e-5f
        || std::abs(curve->m[3][0] - 1.5f) > 1e-5f
        || std::abs(end->m[0][0] + 2) > 1e-5f
      )
        return false;
    }
    std::println("{} vertices=3 bones={} animations={}", file, model->bones.size(), model->animations.size());
    bytes.resize(bytes.size() / 2);
    if (mesh::parse_gltf(bytes, read_buffer)) return false;
  }
  return true;
}

auto audio_bench(fs::path const& dir) -> bool {
  for (auto ext: {"wav", "flac", "ogg", "opus", "mp3"}) {
    auto file   = read(dir / (std::string{"long."} + ext));
    auto open   = [&] { return Decoder::open(ByteSource::memory(file), false); };
    auto stream = open();
    if (!stream || stream->info().uses_static_buffer(file.size())) return false;
    auto const     info    = stream->info();
    constexpr auto repeats = 20;
    unsigned       success{};
    auto const     probe = micros([&] {
      for (int i{}; i < repeats; ++i) success += open().has_value();
    }) / repeats;
    if (success != repeats) return false;
    auto const         count = static_cast<std::size_t>(info.frames);
    std::vector<float> samples(count * info.channels);
    bool               valid{};
    auto const         full = micros([&] { valid = stream->read(samples) == count; });
    if (!valid || !stream->seek(0)) return false;
    auto const chunk = micros([&] {
      for (auto start = 0uz; start < count;) {
        auto const n = ranges::min(1024uz, count - start);
        if (stream->read(std::span{samples}.subspan(start * info.channels, n * info.channels)) != n) {
          valid = false;
          break;
        }
        start += n;
      }
    });
    if (!valid || !stream->seek(48000)) return false;
    auto const loop = micros([&] {
      for (int i{}; i < repeats; ++i)
        if (stream->read(std::span{samples}.first(256 * info.channels), {48000 - 256, 48000}) != 256) valid = false;
    }) / repeats;
    if (!valid) return false;
    std::println(
      "{} bytes={} probe_us={:.2f} full_Mframes_s={:.3f} chunk_Mframes_s={:.3f} loop_us={:.2f}",
      ext,
      file.size(),
      probe,
      static_cast<double>(count) / full,
      static_cast<double>(count) / chunk,
      loop
    );
  }
  return true;
}

auto texture_bench(auto& api, fs::path const& dir, std::string_view only = {}) -> bool {
  for (auto ext: {"dds", "png", "webp"}) {
    if (!only.empty() && only != ext) continue;
    auto       file   = read(dir / (std::string{"white."} + ext));
    auto const header = image::probe(file);
    if (!header) return false;
    constexpr auto repeats = 10;
    std::size_t    cpu{}, gpu{};
    double         total{};
    for (int i{}; i <= repeats; ++i) {
      TextureHandle handle{};
      auto const    elapsed = micros([&] {
        auto ready = image::prepare_texture(file, false);
        if (!ready) return;
        auto const data   = ready->native_levels ? std::span<std::byte const>{file}.subspan(ready->payload_offset)
                                                 : std::as_bytes(std::span{ready->rgba});
        auto const format = ready->native_levels ? ready->native_format : pixel_format::rgba8_unorm;
        auto       result = api.create_texture(ready->width, ready->height, format, data);
        if (!result || !api.wait_idle()) return;
        handle = *result;
        cpu    = file.capacity() + ready->rgba.capacity();
        gpu    = data.size();
      });
      if (!handle.generation) return false;
      if (!i && media::sample(api, handle) != std::array{255u, 255u, 255u, 255u}) return false;
      if (!api.destroy_texture(handle)) return false;
      if (i) total += elapsed;
    }
    std::println(
      "{} bytes={} load_us={:.1f} owned_cpu_bytes={} gpu_payload_bytes={}", ext, file.size(), total / repeats, cpu, gpu
    );
  }
  return true;
}

auto triangle(auto& gpu, fs::path const& dir) -> bool {
  auto bytes = read(dir / "static.glb");
  auto asset = runtime::parse_mesh({bytes, "", runtime::MeshKind::gltf}, [](std::string const&) -> runtime::TextureRef {
    return {};
  });
  if (!asset) return false;
  auto const& surface = (*asset)->surfaces[0];
  if (!surface.texture) return false;
  auto const u       = surface.texture->image->upload_view();
  auto       texture = gpu.create_texture(u.width, u.height, u.format, u.data, u.desc);
  auto       target  = gpu.create_render_target(32, 32);
  if (!texture || !target) return false;
  RenderPass pass{*target};
  auto&      draw = pass.draws.emplace_back();
  draw.texture    = *texture;
  draw.blend      = blend_mode::opaque;
  runtime::GraphicsHost host{session::RenderHooks{}};
  runtime::MeshInstance instance{};
  instance.asset = *asset;
  instance.draw({{host}, {}, nullptr}, [&](session::VertexStream stream, runtime::TextureEntry const* entry) {
    if (entry != surface.texture.get() || stream.count != 1 || stream.format != 1 || host.cull != 1) return;
    auto const vertices = std::span{static_cast<session::LitVertex const*>(stream.vertices), 3uz};
    for (auto const& v: vertices)
      draw.vertices.push_back(
        {16 + v.position.x * 16, 16 - v.position.y * 16, 0, v.texcoord.x, v.texcoord.y, v.diffuse_color}
      );
  });
  if (draw.vertices.size() != 3) return false;
  unsigned                  w{}, h{};
  std::vector<std::uint8_t> out;
  if (
    !gpu.submit({{pass}})
    || !gpu.readback_rgba(*target, w, h, out)
    || !gpu.destroy_render_target(*target)
    || !gpu.destroy_texture(*texture)
  )
    return false;
  auto const center = 4uz * (16 * 32 + 16);
  return out.size() == 32 * 32 * 4
      && out[center] == 255
      && out[center + 1] == 16
      && out[center + 2] == 0
      && !gpu.telemetry().debug_error_count;
}
}  // namespace

auto main(int argc, char** argv) -> int {
  auto const dir = argc > 1 ? fs::path{argv[1]} : fs::path{"media"};
  if (!verify_audio(dir)) return 11;
  if (!verify_channels(dir)) return 20;
  if (!verify_mesh(dir)) return 12;
  if (!verify_archive(dir)) return 17;
  auto row = image::decode(read(dir / "row.png"));
  if (!row || row->rgba.size() != 37 * 7 * 4 || row->rgba.back() != 255 || row->rgba[37 * 7 * 4 - 4] != 23) return 18;
#if defined(DNC_MEDIA_WINDOWS)
  Renderer<D3d12Backend> api;
#else
  GlBackend api;
#endif
  if (!api.initialize({.width = 64, .height = 48, .prefer_warp = true, .enable_debug_layer = true, .prewarm = false}))
    return 13;
  if (argc == 4) return texture_bench(api, argv[2], argv[3]) ? 0 : 19;
  if (!media::blocks(api)) return 14;
  if (!triangle(api, dir)) return 15;
  if (argc > 2 && (!texture_bench(api, argv[2]) || !audio_bench(argv[2]))) return 16;
  std::println("Media checks passed");
}
