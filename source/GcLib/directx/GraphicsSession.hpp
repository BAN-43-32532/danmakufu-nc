#pragma once

#include "DxConstant.hpp"
#include "../Compatibility.hpp"
import dnc.engine.render_session;
import dnc.engine.runtime.graphics;
import dnc.engine.runtime.texture;

namespace directx {
namespace gfx = engine::graphics;
class Texture;
using TextureData=engine::runtime::TextureEntry;

using engine::preload::GpuImage;
using engine::preload::GpuEffect;

using graphics_backends = gfx::BackendList<gfx::D3d12Backend, gfx::D3d11Backend, gfx::VulkanBackend>;

using BackendRequest = engine::presentation::BackendRequest;

struct GraphicsSession : engine::runtime::GraphicsHost {
  GraphicsSession();
  static auto region(RECT r) -> gfx::Region { return {int(r.left),int(r.top),int(r.right),int(r.bottom)}; }
  auto area(RECT rect) const -> gfx::Region {return RenderSession::area(region(rect));}
  auto draw(int type, int count, void const* vertices, std::span<short const> indices, Texture* texture, int format,bool sprite=false)
    -> void;
  auto draw_data(int type, int count, void const* vertices, std::span<short const> indices,
                 TextureData const* texture, int format, bool sprite) -> void;
  auto capture(gfx::RenderTargetHandle target, std::wstring const& path, RECT const* rect, bool report = false) -> bool;
};
}  // namespace directx
