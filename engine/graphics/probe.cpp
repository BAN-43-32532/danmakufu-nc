module;
#include <initguid.h>

// Include the C++ runtime before the SDK's C linkage declarations.
#include <cstdint>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

module dnh.engine.graphics;

namespace engine::graphics {
using Microsoft::WRL::ComPtr;

auto D3d11Backend::probe(DeviceConfig const& config) -> bool {
  ComPtr<IDXGIFactory4> factory;
  if (FAILED(CreateDXGIFactory2(0, IID_IDXGIFactory4, reinterpret_cast<void**>(factory.GetAddressOf())))) return false;
  auto supported = [](IDXGIAdapter1* adapter) {
    D3D_FEATURE_LEVEL level    = D3D_FEATURE_LEVEL_11_0;
    constexpr auto    required = D3D_FEATURE_LEVEL_11_0;
    return SUCCEEDED(D3D11CreateDevice(
      adapter,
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
  if (!config.prefer_warp) {
    ComPtr<IDXGIAdapter1> adapter;
    for (unsigned i = 0; SUCCEEDED(factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf())); ++i) {
      DXGI_ADAPTER_DESC1 desc{};
      if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && supported(adapter.Get()))
        return true;
    }
  }
  return supported(nullptr);
}

auto D3d12Backend::probe(DeviceConfig const& config) -> bool {
  ComPtr<IDXGIFactory4> factory;
  if (FAILED(CreateDXGIFactory2(0, IID_IDXGIFactory4, reinterpret_cast<void**>(factory.GetAddressOf())))) return false;
  ComPtr<IDXGIAdapter1> adapter;
  auto const            supported = [&]() {
    return SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device, nullptr));
  };
  if (!config.prefer_warp) {
    for (unsigned i = 0; SUCCEEDED(factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf())); ++i)
      if (supported()) return true;
  }
  return SUCCEEDED(
           factory->EnumWarpAdapter(IID_IDXGIAdapter1, reinterpret_cast<void**>(adapter.ReleaseAndGetAddressOf()))
         )
      && supported();
}
}  // namespace engine::graphics
