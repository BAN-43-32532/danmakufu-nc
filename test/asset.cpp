#include <cctype>
#include <cstring>
#include <libdeflate.h>
#include <windows.h>
// Windows scalar types must precede bcrypt.
#include <bcrypt.h>

import std;
import dnc.engine.core.directory;
import dnc.engine.platform;
import dnc.test.fixture;
import dnc.engine.core;
import dnc.engine.session.vfs_host;
import dnc.engine.core.callback;

import dnc.engine.asset.mesh;
import dnc.engine.core.type;
import dnc.engine.asset.image;
import dnc.engine.audio;
import dnc.engine.graphics.shader;
import dnc.engine.asset.unicode;

namespace chrono = std::chrono;
namespace ranges = std::ranges;
namespace views  = std::views;

namespace fs = std::filesystem;

namespace {
// Replay the recorded main-shot requests against the actual file, without emitting sound.
auto replay_shots(fs::path const& log, std::string const& name, std::span<std::byte const> bytes, unsigned expected)
  -> bool {
  using namespace engine::audio;
  using namespace std::chrono_literals;
  auto const trace = test_files::try_read(log);
  if (!trace || !expected) return false;
  std::vector<unsigned> frames;
  auto const            suffix = " file=" + name;
  for (auto row: *trace | views::split('\n')) {
    std::string_view line(row);
    if (line.ends_with('\r')) line.remove_suffix(1);
    constexpr std::string_view prefix{"audio_event frame="};
    if (!line.starts_with(prefix) || !line.ends_with(suffix)) continue;
    unsigned   frame{};
    auto const parsed = std::from_chars(line.data() + prefix.size(), line.data() + line.size(), frame);
    if (
      parsed.ec != std::errc{}
      || !line.contains(" local=1 started=1 ")
      || frame > 4000
      || (!frames.empty() && frame <= frames.back())
    )
      return false;
    frames.push_back(frame);
  }
  if (frames.size() != expected) return false;
  AudioSystem audio(audio_output_mode::auto_xaudio2, {}, true);
  auto const  h = audio.create_voice(engine::ByteSource::memory(bytes));
  if (!h || !audio.set_volume(*h, 0)) return false;
  auto const snapshot = audio.voice_snapshot(*h);
  if (!snapshot) return false;
  auto const info = snapshot->stream;
  PlayParams params{.retrigger_if_playing = info.uses_static_buffer(bytes.size())};
  if (!params.retrigger_if_playing) return false;
  for (int i = 0; i < 500 && !audio.output_status().ready; ++i) std::this_thread::sleep_for(2ms);
  if (audio.output_mode() != audio_output_mode::auto_xaudio2) return false;
  auto previous = frames.front();
  for (auto frame: frames) {
    std::this_thread::sleep_for(chrono::duration<double>((frame - previous) / 60.0));
    if (!audio.play(*h, params)) return false;
    previous = frame;
  }
  for (int i = 0; i < 200 && audio.output_status().source_starts < expected; ++i) std::this_thread::sleep_for(2ms);
  if (!audio.destroy_voice(*h)) return false;
  for (int i = 0; i < 500; ++i) {
    auto const status = audio.output_status();
    if (status.source_voices_created == status.source_voices_destroyed) break;
    std::this_thread::sleep_for(2ms);
  }
  audio.quiesce();
  auto const status = audio.output_status();
  std::println(
    "XAudio2 {:?} {} starts={}/{} created={} destroyed={} submix={}/{} limiter={} commits={} HRESULT={}",
    log.filename().string(),
    name,
    status.source_starts,
    expected,
    status.source_voices_created,
    status.source_voices_destroyed,
    status.submix_voices_created,
    status.submix_voices_destroyed,
    static_cast<int>(status.limiter_active),
    status.commits,
    status.hresult
  );
  return status.mode == audio_output_mode::auto_xaudio2
      && !status.hresult
      && status.limiter_active
      && status.commits
      && status.submix_voices_created == 4
      && status.submix_voices_created == status.submix_voices_destroyed
      && status.source_starts == expected
      && status.source_voices_created == 2
      && status.source_voices_destroyed == status.source_voices_created;
}

using Clock = chrono::steady_clock;

auto elapsed(Clock::time_point begin) -> size_t {
  return static_cast<size_t>(chrono::duration_cast<chrono::nanoseconds>(Clock::now() - begin).count());
}

auto digest(void const* data, size_t size) -> std::string {
  BCRYPT_ALG_HANDLE             alg{};
  std::array<unsigned char, 32> hash{};
  BCRYPT_HASH_HANDLE            h{};
  if (
    BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)
    || BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0)
    || BCryptHashData(h, (PUCHAR) data, static_cast<ULONG>(size), 0)
    || BCryptFinishHash(h, hash.data(), static_cast<ULONG>(hash.size()), 0)
  )
    std::terminate();
  BCryptDestroyHash(h);
  BCryptCloseAlgorithmProvider(alg, 0);
  std::string result;
  for (auto b: hash) {
    result += "0123456789abcdef"[b >> 4];
    result += "0123456789abcdef"[b & 15];
  }
  return result;
}

auto extension(fs::path const& path) -> std::wstring {
  auto ext = path.extension().wstring();
  for (auto& c: ext)
    if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
  return ext;
}

struct Audit {
  explicit Audit(fs::path const& output): translated(output) {}

  fs::path                        traces;
  unsigned                        experiments{};
  unsigned                        stage_shots{514};
  std::map<std::string, size_t>   counts;
  std::map<std::uint32_t, size_t> opcodes;
  test_files::Writer              translated;
  size_t                          errors{};

  void fail(fs::path const& name, std::string const& reason) {
    ++errors;
    std::println(std::cerr, "{:?} {}", name.string(), reason);
  }

  bool     text_only{};
  fs::path cache_root;
  unsigned shader_id{};

  void benchmark_entry(fs::path const& path, engine::vfs::Entry const& entry) {
    std::vector<unsigned char> data(entry.packed), a(entry.size), b(a.size());
    if (!test_files::read_at(path, entry.offset, std::as_writable_bytes(std::span(data))))
      return fail(path, "compressed input");
    for (unsigned i = 0; i < 20; ++i) {
      auto const begin   = Clock::now();
      auto*      decoder = libdeflate_alloc_decompressor();
      if (!decoder) return fail(path, "decoder");
      std::size_t actual{};
      bool const  ok =
        libdeflate_zlib_decompress(decoder, data.data(), data.size(), b.data(), b.size(), &actual) == LIBDEFLATE_SUCCESS
        && actual == a.size();
      libdeflate_free_decompressor(decoder);
      counts["libdeflate_ns"] += elapsed(begin);
      if (!ok) fail(path, "decompression");
      if (i == 0) a = b;
      if (a != b) fail(path, "decompression mismatch");
    }
  }

  void inspect(fs::path const& name, engine::runtime::ResourceReader& file, bool archived) {
    ++counts[archived ? "entries" : "loose"];
    auto const read_begin = Clock::now();
    if (!file.open() || file.size() < 0) return fail(name, "open");
    std::vector<std::byte> bytes(file.size());
    if (!bytes.empty() && file.read(bytes) != bytes.size()) return fail(name, "short read");

    if (archived) {
      auto const read_ns   = elapsed(read_begin);
      counts["member_ns"] += read_ns;
      if (file.compressed()) {
        ++counts["compressed"];
        counts["compressed_ns"] += read_ns;
      }
      std::println("member_sha {}", digest(bytes.data(), bytes.size()));
    }
    auto const       ext = extension(name);
    std::string_view text(reinterpret_cast<char const*>(bytes.data()), bytes.size());
    std::string      normalized;
    if (
      ext == L".txt"
      || ext == L".dnh"
      || ext == L".def"
      || ext == L".fx"
      || ext == L".hlsl"
      || ext == L".ini"
      || ext == L".csv"
      || ext == L".mqo"
      || ext == L".fxh"
    ) {
      auto decoded = engine::text::decode_text(bytes);
      if (!decoded) return fail(name, "text decode");
      auto encoded = engine::text::to_utf8(decoded->text);
      if (!encoded) return fail(name, "text encode");
      normalized = std::move(*encoded);
      text       = normalized;
      using enum engine::text::Encoding;
      auto const encoding = decoded->encoding;
      auto const label    = encoding == cp932        ? "cp932"
                          : encoding == utf16_le     ? "utf16le"
                          : encoding == utf16_le_bom ? "utf16le-bom"
                          : encoding == utf16_be_bom ? "utf16be-bom"
                          : encoding == utf8_bom     ? "utf8-bom"
                                                     : "utf8";
      ++counts[label];
      if (text_only) {
        // Length-prefixed source and output allow an independent codec to check archive members too.
        auto const filename = engine::text::to_utf8(name.generic_wstring());
        if (!filename) return fail(name, "file name encoding");
        translated.append(std::format("{} {} {} {}\n", label, bytes.size(), text.size(), *filename));
        translated.append(bytes);
        translated.append(text);
      }
    }
    if (text_only || bytes.empty()) return;
    if (
      ext == L".png"
      || ext == L".bmp"
      || ext == L".jpg"
      || ext == L".jpeg"
      || ext == L".tga"
      || ext == L".dds"
      || ext == L".webp"
      || ext == L".gif"
      || text.starts_with("\x89PNG")
      || text.starts_with("\xff\xd8\xff")
      || text.starts_with("BM")
    ) {
      auto const begin = Clock::now();
      if (auto surface = engine::image::dds_surface(bytes)) {
        counts["dds_levels"] += surface->levels;
        ++counts["image.dds"];
        return;
      }
      auto       image    = engine::image::decode(bytes);
      auto const ns       = elapsed(begin);
      counts["image_ns"] += ns;
      if (text.starts_with("\x89PNG")) counts["png_ns"] += ns;
      if (!image) return fail(name, "image " + std::to_string(static_cast<int>(image.error())));
      std::println("image_sha {} {} {}", image->width, image->height, digest(image->rgba.data(), image->rgba.size()));
      ++counts["image" + name.extension().string()];
    } else if (
      ext == L".ogg"
      || ext == L".mp3"
      || ext == L".opus"
      || ext == L".flac"
      || ext == L".wav"
      || text.starts_with("OggS")
      || text.starts_with("RIFF")
      || text.starts_with("ID3")
    ) {
      using namespace engine::audio;
      auto decoder = Decoder::open(engine::ByteSource::memory(bytes));
      if (!decoder) return fail(name, "audio open");
      if (!traces.empty()) {
        auto const filename = name.filename().string();
        auto       run      = [&](char const* log, unsigned count) {
          if (!replay_shots(traces / log, filename, bytes, count)) fail(name, log);
          ++experiments;
        };
        if (filename == "se_plst00.ogg") run("hsob.log", 85);
        if (filename == "se_plst00.wav") {
          run("dlw.log", 663);
          run("stage4.log", stage_shots);
        }
      }
      auto       info   = decoder->info();
      auto const local  = info.uses_static_buffer(bytes.size());
      auto const format = info.codec == codec::ogg ? "ogg"
                        : info.codec == codec::wav ? "wav"
                        : text.starts_with("RIFF") ? "tag85"
                                                   : "mp3";
      ++counts[std::string(format) + (local ? "_resident" : "_stream")];
      std::println(
        "audio {:?} format={} rate={} frames={} seconds={:.6g} resident={}",
        name.filename().string(),
        format,
        info.sample_rate,
        info.frames,
        info.duration(),
        static_cast<int>(local)
      );
      std::vector<float> samples(8192 * info.channels);
      while (decoder->tell() < info.frames) {
        auto n = decoder->read(samples);
        if (!n || !*n)
          return fail(
            name, "audio truncated at " + std::to_string(decoder->tell()) + "/" + std::to_string(info.frames)
          );
      }
      counts["pcm_frames"] += info.frames;
      ++counts
        [info.codec == codec::ogg   ? "ogg"
         : info.codec == codec::mp3 ? (text.starts_with("RIFF") ? "tag85" : "mp3")
                                    : (bytes.size() < 1048576 ? "wav_small" : "wav_large")];
    } else if (ext == L".mqo") {
      ++counts["mqo"];
      auto const begin   = Clock::now();
      auto       model   = engine::mesh::parse_mqo(bytes);
      counts["mesh_ns"] += elapsed(begin);
      if (!model) return fail(name, "mqo");
      std::vector<unsigned char> audit_vertices;
      auto                       append = [&](void const* p, size_t n) {
        auto a = static_cast<unsigned char const*>(p);
        audit_vertices.insert(audit_vertices.end(), a, a + n);
      };
      for (auto const& m: model->materials)
        if (!m.texture.empty()) append(m.texture.c_str(), 2 * (m.texture.size() + 1));
      for (auto const& m: model->materials) {
        append(m.name.c_str(), 2 * (m.name.size() + 1));
        append(&m.surface, sizeof(m.surface));
      }
      int total = 0;
      for (auto const& o: model->batches) {
        int n  = static_cast<int>(o.vertices.size());
        total += n;
        append(&n, 4);
        if (n) append(o.vertices.data(), sizeof(engine::mesh::Vertex) * n);
      }
      std::println("mesh_vertices {}", total);
      std::println("mesh_sha {}", digest(audit_vertices.data(), audit_vertices.size()));
    } else if (ext == L".fx" || ext == L".txt") {
      ++counts["fx_txt"];
      std::string lower(text);
      ranges::transform(lower, lower.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
      });
      if (
        ext != L".fx"
        && !(
          lower.contains("technique") && lower.contains("pass ") && lower.contains("compile ") && lower.contains("{")
        )
        && !lower.contains("pixelshader")
        && !lower.contains("vertexshader")
      )
        return;
      engine::shader::Diagnostics diag;
      auto                        program = engine::shader::compile(text, &diag);
      translated.append(std::format("// {:?}\n{}\n", name.string(), diag.translated));
      if (!program) return fail(name, program.error());
      engine::shader::Cache cache{
        .directory = engine::io::utf8_path((cache_root / std::to_string(shader_id++)).native())
      };
      auto verify_cache = [&](auto const& reference, auto load) {
        for (bool hot: {false, true}) {
          bool       hit                      = false;
          auto const begin                    = Clock::now();
          auto       value                    = load(&hit);
          auto const ns                       = elapsed(begin);
          counts[hot ? "hot_ns" : "cold_ns"] += ns;
          if (!value || hit != hot || *value != reference) return false;
        }
        return true;
      };
      if (!verify_cache(*program, [&](bool* hit) { return cache.compile(text, hit); })) return fail(name, "DXBC cache");
      auto modules = 0u;
      for (auto const& technique: program->techniques)
        for (auto const& pass: technique.passes) {
          for (auto const* code: {&pass.vertex, &pass.pixel}) {
            if (code->empty()) continue;
            auto const module = engine::shader::translate_dxbc(*code);
            if (!module) {
              auto const& problem = module.error();
              return fail(
                name,
                problem.message
                  + " word="
                  + std::to_string(problem.word_offset)
                  + " opcode="
                  + std::to_string(problem.opcode)
              );
            }
            if (!verify_cache(*module, [&](bool* hit) { return cache.translate_dxbc(*code, hit); }))
              return fail(name, "SPIR-V cache");
            for (auto const op: module->opcodes) ++opcodes[op];
            ++modules;
          }
        }
      if (!modules) return fail(name, "no shader bytecode");
      counts["spirv_modules"] += modules;
      ++counts["spirv_files"];
      if (!diag.warnings.empty()) {
        ++counts["warnings"];
        std::print(std::cerr, "{:?} {}", name.string(), diag.warnings);
      }
      ++counts[ext == L".fx" ? "fx" : "txt_shader"];
      if (lower.contains("vpos")) ++counts["vpos"];
    }
  }

  void scan(fs::path root, engine::runtime::VfsHost& files) {
    counts.clear();
    for (auto const& f: fs::recursive_directory_iterator(root)) {
      if (!f.is_regular_file()) continue;
      auto path = f.path();
      // The running game owns its log exclusively. Neither logs nor executables are game assets.
      if (auto const ext = extension(path); ext == L".log" || ext == L".exe") continue;
      auto reader = files.resolve(engine::io::utf8_path(path.wstring()));
      if (!reader) {
        fail(path, "missing");
        continue;
      }
      inspect(path, *reader, false);
      if (extension(path) != L".dat") continue;
      ++counts["dat"];
      std::string header(11, ' ');
      if (!reader->seek(0) || reader->read(std::as_writable_bytes(std::span(header))) != 11 || header != "ArchiveFile")
        continue;
      auto entries = engine::vfs::index_archive(engine::io::utf8_path(path.native()));
      if (!entries) {
        fail(path, "archive");
        continue;
      }
      ++counts["archives"];
      std::println("{:?} entries={}", path.string(), entries->size());
      ranges::stable_sort(*entries, {}, &engine::vfs::Entry::name);
      for (auto const& entry: *entries) {
        if (!text_only && entry.compressed) benchmark_entry(path, entry);
        engine::runtime::ResourceReader member(entry);
        inspect(path / engine::io::native_path(entry.directory) / engine::io::native_path(entry.name), member, true);
      }
    }
    std::print("{:?}", root.string());
    for (auto const& [key, n]: counts) std::print(" {}={}", key, n);
    std::println(" cumulative_errors={}", errors);
  }
};

auto jpeg_layout() -> bool {
  using namespace engine::image;
  // Odd width exposes both channel and scanline stride mistakes.
  Image stripes{49, 17, std::vector<std::uint8_t>(49 * 17 * 4, 0)};
  for (unsigned y{}; y < stripes.height; ++y)
    for (unsigned x{}; x < stripes.width; ++x) {
      auto const offset                              = 4 * (y * stripes.width + x);
      stripes.rgba[offset + ranges::min(x / 16, 2u)] = 255;
      stripes.rgba[offset + 3]                       = 255;
    }
  for (int format: {1, 3}) {
    auto data = encode_image(stripes, format);
    if (!data) return false;
    auto decoded = decode(*data);
    if (!decoded || decoded->width != stripes.width || decoded->height != stripes.height) return false;
    if (format == 3 && stripes.rgba != decoded->rgba) return false;
    for (unsigned y{}; y < stripes.height; ++y)
      for (unsigned x: {8u, 24u, 40u})
        for (unsigned channel{}; channel < 4; ++channel) {
          auto const index = 4 * (y * stripes.width + x) + channel;
          if (std::abs(decoded->rgba[index] - stripes.rgba[index]) > 12) return false;
        }
  }
  return true;
}

auto alpha_metadata() -> bool {
  using namespace engine::image;
  Image pixels{6, 5, std::vector<std::uint8_t>(6 * 5 * 4)};
  auto  roundtrip{[&]() -> bool {
    auto data{encode_image(pixels, 2)};
    if (!data) return false;
    auto decoded{decode(*data)};
    if (!decoded || decoded->rgba != pixels.rgba) return false;
    pixels = std::move(*decoded);
    return true;
  }};
  if (!roundtrip() || !pixels.analyzed || pixels.opaque_bounds.valid || pixels.opaque || pixels.has_semi_alpha)
    return false;
  ranges::fill(pixels.rgba, 255);
  if (
    !roundtrip() || !pixels.opaque || pixels.has_semi_alpha || pixels.opaque_bounds != Image::Bounds{0, 0, 6, 5, true}
  )
    return false;
  ranges::fill(pixels.rgba, 0);
  pixels.rgba[4 * (1 * 6 + 2) + 3] = 255;
  pixels.rgba[4 * (3 * 6 + 4)]     = 42;
  pixels.rgba[4 * (3 * 6 + 4) + 3] = 128;
  if (
    !roundtrip() || pixels.opaque || !pixels.has_semi_alpha || pixels.opaque_bounds != Image::Bounds{2, 1, 5, 4, true}
  )
    return false;
  apply_color_key(pixels, true);
  if (pixels.opaque_bounds != Image::Bounds{4, 3, 5, 4, true}) return false;
  dilate_alpha_edges(pixels);
  if (pixels.opaque_bounds != Image::Bounds{4, 3, 5, 4, true}) return false;
  Image const src{
    3, 1, {255, 10, 20, 0, 255, 127, 1, 128, 42, 11, 222, 255}
  };
  auto const original{src.rgba};
  auto const copy{premultiply_rgba(src)};
  return copy
      && src.rgba == original
      && copy->rgba == std::vector<std::uint8_t>{0, 0, 0, 0, 128, 64, 1, 128, 42, 11, 222, 255}
      && copy->has_semi_alpha
      && !premultiply_rgba({});
}
}  // namespace

auto main(int argc, char** argv) -> int {
  auto const                              arguments = engine::platform::normalize_arguments(argc, argv);
  std::span<std::string_view const> const options{arguments};
  if (!alpha_metadata() || !jpeg_layout()) return 1;
  if (options.size() == 2 && options[1] == "--alpha") {
    std::println("Alpha bounds, color key, dilation, premultiplication and JPEG/PNG scanlines passed");
    return 0;
  }
  if (options.size() < 3) return 2;
  engine::runtime::VfsHost files;

  Audit audit(options[1]);
  audit.text_only = options[2] == "--text";
  if (!audit.text_only) {
    audit.cache_root = fs::absolute(options[1]).parent_path()
                     / ("shader-audit-"
                        + std::to_string(GetCurrentProcessId())
                        + "-"
                        + std::to_string(Clock::now().time_since_epoch().count()));
    if (!fs::create_directory(audit.cache_root)) return 2;
  }
  if (!audit.translated) return 2;
  std::size_t first = audit.text_only ? 3 : 2;
  if (first >= options.size()) return 2;
  if (options[first] == "--shot-traces") {
    if (options.size() < 5) return 2;
    audit.traces = options[3];
    first        = 4;
    if (options[first] == "--stage-shots") {
      if (options.size() < 7) return 2;
      auto const value  = options[first + 1];
      auto const end    = value.data() + value.size();
      auto const parsed = std::from_chars(value.data(), end, audit.stage_shots);
      if (parsed.ec != std::errc{} || parsed.ptr != end || !audit.stage_shots) return 2;
      first += 2;
    }
  }
  for (std::size_t i{first}; i < options.size(); ++i) audit.scan(fs::absolute(options[i]), files);
  if (!audit.traces.empty() && audit.experiments != 3) return 1;
  std::print("DXBC opcodes={}", audit.opcodes.size());
  for (auto const& [op, count]: audit.opcodes) std::print(" {}={}", op, count);
  std::println();
  if (!audit.text_only) fs::remove_all(audit.cache_root);
  return audit.errors ? 1 : 0;
}
