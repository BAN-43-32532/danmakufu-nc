module dnc.engine.graphics;
import std;
import dnc.engine.graphics.vk_instance;

namespace engine::graphics {
auto VulkanBackend::inspect_capabilities(DeviceConfig const&, bool inspect_gpus) -> BackendStatus {
  vk::Instance  runtime;
  BackendStatus result{backend_name, runtime.start(nullptr, false)};
  if (inspect_gpus && result.available) {
    result.high_performance = runtime.has_discrete;
    result.integrated       = runtime.has_integrated;
  }
  return result;
}

auto VulkanBackend::probe(DeviceConfig const& cfg) -> bool { return inspect_capabilities(cfg, false).available; }

auto VulkanBackend::supports_gpu(gpu_preference gpu) -> bool {
  auto const caps = inspect_capabilities({}, true);
  if (gpu == gpu_preference::integrated) return caps.integrated;
  if (gpu == gpu_preference::high_performance) return caps.high_performance;
  return caps.available;
}
}  // namespace engine::graphics
