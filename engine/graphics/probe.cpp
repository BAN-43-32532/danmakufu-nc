module;
#include <initguid.h>

// The standalone probe must provide its own DXGI and D3D interface identifiers.
#include <cstdint>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>

#include "com.hpp"
#include "vk_instance.hpp"

module dnh.engine.graphics;

namespace engine::graphics {
using detail::Com;

auto VulkanBackend::probe(DeviceConfig const&) -> bool {
  vk::Instance runtime;
  return runtime.start(nullptr, false);
}

namespace {
[[nodiscard]] auto supports_hardware(IDXGIFactory4* factory, auto const& supported) -> bool {
  Com<IDXGIAdapter1> adapter;
  for (std::uint32_t i = 0; SUCCEEDED(IDXGIFactory4_EnumAdapters1(factory, i, adapter.put())); ++i) {
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(IDXGIAdapter1_GetDesc1(adapter.get(), &desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
    if (supported(adapter.get())) return true;
  }
  return false;
}
}  // namespace

auto D3d11Backend::probe(DeviceConfig const& config) -> bool {
  Com<IDXGIFactory4> factory;
  if (FAILED(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))) return false;
  auto const supported = [](IDXGIAdapter1* adapter) {
    D3D_FEATURE_LEVEL level    = D3D_FEATURE_LEVEL_11_0;
    constexpr auto    required = D3D_FEATURE_LEVEL_11_0;
    return SUCCEEDED(D3D11CreateDevice(
      reinterpret_cast<IDXGIAdapter*>(adapter),
      adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_WARP,
      nullptr,
      0,
      &required,
      1,
      D3D11_SDK_VERSION,
      nullptr,
      &level,
      nullptr
    ));
  };
  return (!config.prefer_warp && supports_hardware(factory.get(), supported)) || supported(nullptr);
}

auto D3d12Backend::probe(DeviceConfig const& config) -> bool {
  Com<IDXGIFactory4> factory;
  if (FAILED(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))) return false;
  auto const supported = [](IDXGIAdapter1* adapter) {
    return SUCCEEDED(
      D3D12CreateDevice(reinterpret_cast<IUnknown*>(adapter), D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device, nullptr)
    );
  };
  if (!config.prefer_warp && supports_hardware(factory.get(), supported)) return true;
  Com<IDXGIAdapter1> warp;
  return SUCCEEDED(IDXGIFactory4_EnumWarpAdapter(factory.get(), IID_IDXGIAdapter1, warp.address()))
      && supported(warp.get());
}
}  // namespace engine::graphics
