#include <cctype>
#include <cstdio>
#include <cstring>
#include <libdeflate.h>
#include <windows.h>
// Windows scalar types must precede bcrypt.
#include <bcrypt.h>
#include <zlib.h>

#include "../source/GcLib/gstd/File.hpp"
import std;
#include "../source/GcLib/Compatibility.hpp"

import dnc.engine.mesh;
import dnc.engine.core.types;
import dnc.engine.image;
import dnc.engine.audio;
import dnc.engine.shader;
import dnc.engine.unicode;

namespace fs = std::filesystem;

namespace {
// Replay the recorded main-shot requests against the actual file, without emitting sound.
auto replay_shots(fs::path const& log, std::string const& name, std::span<std::byte const> bytes, unsigned expected)
  -> bool {
  using namespace engine::audio;
  using namespace std::chrono_literals;
  std::ifstream         trace(log);
  std::string           line;
  std::vector<unsigned> frames;
  while (std::getline(trace, line)) {
    constexpr std::string_view prefix{"audio_event frame="};
    if (!line.starts_with(prefix) || !line.ends_with(" file=" + name)) continue;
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
  auto const info = audio.voice_snapshot(*h)->stream;
  PlayParams params{.retrigger_if_playing = woo::retrigger(bytes.size(), info)};
  if (!params.retrigger_if_playing) return false;
  for (int i = 0; i < 500 && !audio.output_status().ready; ++i) std::this_thread::sleep_for(2ms);
  if (audio.output_mode() != audio_output_mode::auto_xaudio2) return false;
  auto previous = frames.front();
  for (auto frame: frames) {
    std::this_thread::sleep_for(std::chrono::duration<double>((frame - previous) / 60.0));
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
  std::cout
    << "XAudio2 "
    << log.filename()
    << " "
    << name
    << " starts="
    << status.source_starts
    << "/"
    << expected
    << " created="
    << status.source_voices_created
    << " destroyed="
    << status.source_voices_destroyed
    << " submix=" << status.submix_voices_created << "/" << status.submix_voices_destroyed
    << " limiter=" << status.limiter_active << " commits=" << status.commits
    << " HRESULT="
    << status.hresult
    << std::endl;
  return status.mode == audio_output_mode::auto_xaudio2
      && !status.hresult
      && status.limiter_active && status.commits && status.submix_voices_created == 4
      && status.submix_voices_created == status.submix_voices_destroyed
      && status.source_starts == expected
      && status.source_voices_created == 2
      && status.source_voices_destroyed == status.source_voices_created;
}

using Clock = std::chrono::steady_clock;

auto elapsed(Clock::time_point begin) -> size_t {
  return static_cast<size_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - begin).count());
}

auto digest(void const* data, size_t size) -> std::string {
  BCRYPT_ALG_HANDLE  alg{};
  unsigned char      hash[32]{};
  BCRYPT_HASH_HANDLE h{};
  if (
    BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)
    || BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0)
    || BCryptHashData(h, (PUCHAR) data, static_cast<ULONG>(size), 0)
    || BCryptFinishHash(h, hash, sizeof hash, 0)
  )
    std::abort();
  BCryptDestroyHash(h);
  BCryptCloseAlgorithmProvider(alg, 0);
  std::string result;
  for (auto b: hash) {
    result += "0123456789abcdef"[b >> 4];
    result += "0123456789abcdef"[b & 15];
  }
  return result;
}

struct Audit {
  fs::path                        traces;
  unsigned                        experiments{};
  std::map<std::string, size_t>   counts;
  std::map<std::uint32_t, size_t> opcodes;
  std::ofstream                   translated;
  size_t                          errors{};

  void fail(fs::path const& name, std::string const& reason) {
    ++errors;
    std::cerr << name << " " << reason << '\n';
  }

  bool     text_only{};
  fs::path cache_root;
  unsigned shader_id{};

  void benchmark_entry(fs::path const& path, gstd::ArchiveFileEntry& entry) {
    std::ifstream input(path, std::ios::binary);
    input.seekg(entry.GetOffset());
    std::vector<unsigned char> data(entry.GetCompressedDataSize()), a(entry.GetDataSize()), b(a.size());
    if (!input.read(reinterpret_cast<char*>(data.data()), data.size())) return fail(path, "compressed input");
    for (unsigned i = 0; i < 20; ++i) {
      auto const run = [&](bool fast) {
        auto const begin = Clock::now();
        bool       ok    = false;
        if (fast) {
          auto* decoder = libdeflate_alloc_decompressor();
          if (!decoder) return fail(path, "decoder");
          ok = libdeflate_zlib_decompress(decoder, data.data(), data.size(), b.data(), b.size(), nullptr)
            == LIBDEFLATE_SUCCESS;
          libdeflate_free_decompressor(decoder);
        } else {
          z_stream stream{};
          stream.next_in   = data.data();
          stream.avail_in  = static_cast<uInt>(data.size());
          stream.next_out  = a.data();
          stream.avail_out = static_cast<uInt>(a.size());
          if (inflateInit(&stream) != Z_OK) return fail(path, "zlib init");
          ok = inflate(&stream, Z_NO_FLUSH) == Z_STREAM_END && stream.total_out == a.size();
          inflateEnd(&stream);
        }
        auto const ns                               = elapsed(begin);
        counts[fast ? "libdeflate_ns" : "zlib_ns"] += ns;
        if (!ok) fail(path, "decompression");
      };
      run(i % 2 == 0);
      run(i % 2 != 0);
      if (a != b) fail(path, "decompression mismatch");
    }
  }

  void inspect(fs::path const& name, gstd::ref_count_ptr<gstd::FileReader> reader, bool archived) {
    auto& file = *reader;
    ++counts[archived ? "entries" : "loose"];
    auto const read_begin = Clock::now();
    if (!file.Open() || file.GetFileSize() < 0) return fail(name, "open");
    std::vector<std::byte> bytes(file.GetFileSize());
    if (!bytes.empty() && file.Read(bytes.data(), DWORD(bytes.size())) != bytes.size()) return fail(name, "short read");

    if (archived) {
      auto const read_ns   = elapsed(read_begin);
      counts["member_ns"] += read_ns;
      if (file.IsCompressed()) {
        ++counts["compressed"];
        counts["compressed_ns"] += read_ns;
      }
      std::cout << "member_sha " << digest(bytes.data(), bytes.size()) << '\n';
    }
    auto ext = name.extension().wstring();
    std::ranges::transform(ext, ext.begin(), [](wchar_t c) { return wchar_t(towlower(c)); });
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
        translated
          << label
          << ' '
          << bytes.size()
          << ' '
          << text.size()
          << ' '
          << *engine::text::to_utf8(name.generic_wstring())
          << '\n';
        translated.write(reinterpret_cast<char const*>(bytes.data()), bytes.size());
        translated.write(text.data(), text.size());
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
      || ext == L".gif"
      || text.starts_with("\x89PNG")
      || text.starts_with("\xff\xd8\xff")
      || text.starts_with("BM")
    ) {
      auto const begin    = Clock::now();
      auto       image    = engine::image::decode(bytes);
      auto const ns       = elapsed(begin);
      counts["image_ns"] += ns;
      if (text.starts_with("\x89PNG")) counts["png_ns"] += ns;
      if (!image) return fail(name, "image " + std::to_string(int(image.error())));
      std::cout
        << "image_sha "
        << image->width
        << " "
        << image->height
        << " "
        << digest(image->rgba.data(), image->rgba.size())
        << '\n';
      ++counts["image" + name.extension().string()];
    } else if (
      ext == L".ogg"
      || ext == L".mp3"
      || ext == L".wav"
      || text.starts_with("OggS")
      || text.starts_with("RIFF")
      || text.starts_with("ID3")
    ) {
      using namespace engine::audio;
      auto decoder = Decoder::open(engine::ByteSource::memory(bytes));
      if (!decoder) return fail(name, "audio open");
      if (!traces.empty()) {
        auto const file = name.filename().string();
        auto       run  = [&](char const* log, unsigned count) {
          if (!replay_shots(traces / log, file, bytes, count)) fail(name, log);
          ++experiments;
        };
        if (file == "se_plst00.ogg") run("hsob.log", 85);
        if (file == "se_plst00.wav") {
          run("dlw.log", 663);
          run("stage4.log", 514);
        }
      }
      auto       info   = decoder->info();
      auto const local  = info.uses_static_buffer(bytes.size());
      auto const format = info.codec == codec::ogg ? "ogg"
                        : info.codec == codec::wav ? "wav"
                        : text.starts_with("RIFF") ? "tag85"
                                                   : "mp3";
      ++counts[std::string(format) + (local ? "_resident" : "_stream")];
      std::cout
        << "audio "
        << name.filename()
        << " format="
        << format
        << " rate="
        << info.sample_rate
        << " frames="
        << info.frames
        << " seconds="
        << info.duration()
        << " resident="
        << local
        << '\n';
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
      std::cout << "mesh_vertices " << total << '\n';
      std::cout << "mesh_sha " << digest(audit_vertices.data(), audit_vertices.size()) << '\n';
    } else if (ext == L".fx" || ext == L".txt") {
      ++counts["fx_txt"];
      std::string lower(text);
      std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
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
      translated << "// " << name << "\n" << diag.translated << '\n';
      if (!program) return fail(name, program.error());
      engine::shader::Cache cache{(cache_root / std::to_string(shader_id++)).wstring()};
      auto                  verify_cache = [&](auto const& reference, auto load) {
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
        std::cerr << name << " " << diag.warnings;
      }
      ++counts[ext == L".fx" ? "fx" : "txt_shader"];
      if (lower.contains("vpos")) ++counts["vpos"];
    }
  }

  void scan(fs::path root, gstd::FileManager& files) {
    counts.clear();
    for (auto const& f: fs::recursive_directory_iterator(root)) {
      if (!f.is_regular_file()) continue;
      auto path = f.path();
      // The running game owns its log exclusively. Neither logs nor executables are game assets.
      if (_wcsicmp(path.extension().c_str(), L".log") == 0 || _wcsicmp(path.extension().c_str(), L".exe") == 0)
        continue;
      auto reader = files.GetFileReader(path.wstring());
      if (reader == NULL) {
        fail(path, "missing");
        continue;
      }
      inspect(path, reader, false);
      if (_wcsicmp(path.extension().c_str(), L".dat") != 0) continue;
      ++counts["dat"];
      auto header = gstd::HEADER_ARCHIVEFILE;
      if (
        !reader->SetFilePointerBegin()
        || reader->Read(header.data(), DWORD(header.size())) != header.size()
        || header != gstd::HEADER_ARCHIVEFILE
      )
        continue;
      gstd::ArchiveFile archive(path.wstring());
      if (!archive.Open()) {
        fail(path, "archive");
        continue;
      }
      ++counts["archives"];
      auto entries = archive.GetEntryMap();
      std::cout << path << " entries=" << entries.size() << std::endl;
      for (auto& [key, entry]: entries) {
        if (!text_only && entry->GetCompressType() == gstd::ArchiveFileEntry::CT_COMPRESS)
          benchmark_entry(path, *entry);
        gstd::ref_count_ptr<gstd::FileReader> member =
          new gstd::ManagedFileReader(new gstd::File(path.wstring()), entry);
        inspect(path / entry->GetDirectory() / entry->GetName(), member, true);
      }
    }
    std::cout << root;
    for (auto const& [key, n]: counts) std::cout << " " << key << "=" << n;
    std::cout << " cumulative_errors=" << errors << std::endl;
  }
};
}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  gstd::FileManager files;
  if (!files.Initialize()) return 2;
  Audit audit;
  audit.text_only = std::string_view(argv[2]) == "--text";
  if (!audit.text_only) {
    audit.cache_root = fs::absolute(argv[1]).parent_path()
                     / ("shader-audit-"
                        + std::to_string(GetCurrentProcessId())
                        + "-"
                        + std::to_string(Clock::now().time_since_epoch().count()));
    if (!fs::create_directory(audit.cache_root)) return 2;
  }
  audit.translated.open(argv[1], std::ios::binary);
  if (!audit.translated) return 2;
  int first = audit.text_only ? 3 : 2;
  if (first >= argc) return 2;
  if (std::string_view(argv[first]) == "--shot-traces") {
    if (argc < 5) return 2;
    audit.traces = argv[3];
    first        = 4;
  }
  for (int i = first; i < argc; ++i) audit.scan(fs::absolute(argv[i]), files);
  if (!audit.traces.empty() && audit.experiments != 3) return 1;
  std::cout << "DXBC opcodes=" << audit.opcodes.size();
  for (auto const& [op, count]: audit.opcodes) std::cout << " " << op << "=" << count;
  std::cout << '\n';
  if (!audit.text_only) fs::remove_all(audit.cache_root);
  return audit.errors ? 1 : 0;
}
