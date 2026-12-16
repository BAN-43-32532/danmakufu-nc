#pragma once
#include <array>
#include <coroutine>
#include <expected>
#include <memory>
#include <span>
#include <vector>
import dnh.engine.core;

// Only the implementation files bridging Woo and the engine need the module graph.
namespace gstd {
struct EngineServices {
	engine::log::FileLog& log;
	engine::jobs::JobSystem& jobs;
	engine::audio::AudioSystem& audio;
};
}
