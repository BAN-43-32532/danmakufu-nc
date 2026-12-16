#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../source/GcLib/Compatibility.hpp"
#include "../source/GcLib/gstd/File.hpp"
import dnh.engine.core.types;
import dnh.engine.image;
import dnh.engine.audio;
import dnh.engine.shader;
import dnh.engine.unicode;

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
  AudioSystem audio(audio_output_mode::auto_xaudio2);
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
    << " HRESULT="
    << status.hresult
    << std::endl;
  return status.mode == audio_output_mode::auto_xaudio2
      && !status.hresult
      && status.source_starts == expected
      && status.source_voices_created == 2
      && status.source_voices_destroyed == status.source_voices_created;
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

  bool text_only{};

  void inspect(fs::path const& name, gstd::FileReader& file, bool archived) {
    ++counts[archived ? "entries" : "loose"];
    if (!file.Open() || file.GetFileSize() < 0) return fail(name, "open");
    std::vector<std::byte> bytes(file.GetFileSize());
    if (!bytes.empty() && file.Read(bytes.data(), DWORD(bytes.size())) != bytes.size()) return fail(name, "short read");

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
      auto image = engine::image::decode(bytes);
      if (!image) return fail(name, "image " + std::to_string(int(image.error())));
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
    } else if (ext == L".fx" || ext == L".txt") {
      ++counts["fx_txt"];
      std::string lower(text);
      std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
      if (
        ext != L".fx"
        && !lower.contains("technique ")
        && !lower.contains("technique\t")
        && !lower.contains("pixelshader")
        && !lower.contains("vertexshader")
      )
        return;
      engine::shader::Diagnostics diag;
      auto                        program = engine::shader::compile(text, &diag);
      translated << "// " << name << "\n" << diag.translated << '\n';
      if (!program) return fail(name, program.error());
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
      inspect(path, *reader, false);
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
        gstd::ManagedFileReader member(new gstd::File(path.wstring()), entry);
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
  return audit.errors ? 1 : 0;
}
