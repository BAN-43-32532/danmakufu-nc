export module dnh.engine.presentation;
import std;
import dnh.engine.core.types;
export import dnh.engine.graphics;

export namespace engine::presentation {
enum class Backend : std::uint8_t { d3d12, d3d11, vulkan };

struct BackendRequest {
  std::string              name{"auto"};
  bool                     strict{}, gpu_boost{true};
  bool                     vsync{}, offscreen{};
  graphics::gpu_preference gpu{};
};

class Output {
  std::unique_ptr<graphics::Renderer<graphics::D3d12Backend>>  dx12_;
  std::unique_ptr<graphics::Renderer<graphics::D3d11Backend>>  dx11_;
  std::unique_ptr<graphics::Renderer<graphics::VulkanBackend>> vk_;

 public:
  void reset() noexcept {
    dx12_.reset();
    dx11_.reset();
    vk_.reset();
  }

  auto active() const noexcept -> bool { return dx12_ || dx11_ || vk_; }

  auto backend() const noexcept -> Backend { return vk_ ? Backend::vulkan : dx11_ ? Backend::d3d11 : Backend::d3d12; }

  void install(std::unique_ptr<graphics::Renderer<graphics::D3d12Backend>> next) {
    reset();
    dx12_ = std::move(next);
  }

  void install(std::unique_ptr<graphics::Renderer<graphics::D3d11Backend>> next) {
    reset();
    dx11_ = std::move(next);
  }

  void install(std::unique_ptr<graphics::Renderer<graphics::VulkanBackend>> next) {
    reset();
    vk_ = std::move(next);
  }

  auto visit(auto&& fn) -> decltype(auto) {
    if (dx12_) return fn(*dx12_);
    if (dx11_) return fn(*dx11_);
    if (!vk_) std::terminate();
    return fn(*vk_);
  }

  auto present() -> status {
    if (!active()) return std::unexpected(error::invalid_handle);
    return visit([](auto& renderer) { return renderer.present(); });
  }
};
}  // namespace engine::presentation
