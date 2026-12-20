#pragma once
import dnc.engine.core;
import dnc.engine.content;
import dnc.engine.platform;

// Only the implementation files bridging Woo and the engine need the module graph.
namespace gstd {
class FileManager;
struct EngineServices {
	static engine::result<engine::ByteSource> OpenSource(FileManager& manager, std::wstring const& path);
	engine::log::FileLog& log;
	engine::jobs::JobSystem& jobs;
	engine::audio::AudioSystem& audio;
	engine::vfs::FileSystem& files;
  engine::content::Catalog* catalog{};
  engine::platform::FramePacer* clock{};
  engine::platform::InputState* input{};
  engine::platform::GamepadHub* pads{};
  static auto dependencies(FileManager& manager) -> engine::content::Catalog&;
};
}
