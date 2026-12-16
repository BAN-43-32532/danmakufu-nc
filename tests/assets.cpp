#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "../source/GcLib/gstd/File.hpp"
import dnh.engine.core.types;
import dnh.engine.image;
import dnh.engine.audio;
import dnh.engine.shader;

namespace fs = std::filesystem;

namespace {
struct Audit {
  std::map<std::string, size_t> counts;
  std::ofstream                 translated;
  size_t                        errors{};

  void fail(fs::path const& name, std::string const& reason) {
    ++errors;
    std::cerr << name << " " << reason << '\n';
  }

  void inspect(fs::path const& name, gstd::FileReader& file, bool archived) {
    ++counts[archived ? "entries" : "loose"];
    if (!file.Open() || file.GetFileSize() < 0) return fail(name, "open");
    std::vector<std::byte> bytes(file.GetFileSize());
    if (!bytes.empty() && file.Read(bytes.data(), DWORD(bytes.size())) != bytes.size()) return fail(name, "short read");
    if (bytes.empty()) return;
    auto ext = name.extension().wstring();
    std::ranges::transform(ext, ext.begin(), [](wchar_t c) { return wchar_t(towlower(c)); });
    std::string_view text(reinterpret_cast<char const*>(bytes.data()), bytes.size());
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
      auto               info = decoder->info();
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
  audit.translated.open(argv[1]);
  if (!audit.translated) return 2;
  for (int i = 2; i < argc; ++i) audit.scan(fs::absolute(argv[i]), files);
  return audit.errors ? 1 : 0;
}
