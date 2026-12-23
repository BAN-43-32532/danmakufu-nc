module;
#include <cstdlib>  // GCC 16 GMF: keep libstdc++ outside SDK extern C before import std;
#include <initguid.h>

// The standalone probe must provide its own DXGI and D3D interface identifiers.
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <unknwn.h>
#include <windows.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <vulkan/vulkan_win32.h>

module dnc.engine.graphics;
import std;
import dnc.engine.graphics.com;
import dnc.engine.graphics.vk_instance;
import dnc.engine.core.types;

namespace engine::graphics {
using detail::Com;

auto memory_budget(std::uint64_t luid, bool uma) noexcept -> MemoryBudget {
  MemoryBudget       result{.uma = uma};
  Com<IDXGIFactory4> factory;
  Com<IDXGIAdapter3> adapter;
  if (
    !luid
    || FAILED(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))
    || FAILED(
      IDXGIFactory4_EnumAdapterByLuid(factory.get(), std::bit_cast<LUID>(luid), IID_IDXGIAdapter3, adapter.address())
    )
  )
    return result;
  DXGI_QUERY_VIDEO_MEMORY_INFO info{};
  if (SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(adapter.get(), 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
    result.local = info.Budget;
    result.used  = info.CurrentUsage;
  }
  if (SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(adapter.get(), 0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &info))) {
    result.shared      = info.Budget;
    result.shared_used = info.CurrentUsage;
  }
  return result;
}

auto VulkanBackend::supports_gpu(gpu_preference gpu) -> bool {
  vk::Instance runtime;
  bool const   integrated = gpu == gpu_preference::integrated;
  return runtime.start(nullptr, false, integrated ? vk::Preference::integrated : vk::Preference::high_performance)
      && runtime.properties.deviceType
           == (integrated ? VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU : VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU);
}

auto VulkanBackend::probe(DeviceConfig const& config) -> bool {
  vk::Instance runtime;
  auto const   preference = config.gpu == gpu_preference::integrated       ? vk::Preference::integrated
                          : config.gpu == gpu_preference::high_performance ? vk::Preference::high_performance
                                                                           : vk::Preference::automatic;
  return runtime.start(nullptr, false, preference);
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
