module;
#include <version>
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
import dnc.engine.platform;
import dnc.vendor.sdl;
import dnc.engine.graphics.com;
import dnc.engine.graphics.vk_instance;
import dnc.engine.core.type;

namespace ranges = std::ranges;

namespace engine::graphics {
using detail::Com;

namespace {
auto system_white(std::wstring_view device, std::string& id) noexcept -> float {
  UINT32 n{}, m{};
  if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &n, &m) != ERROR_SUCCESS) return 200;
  std::vector<DISPLAYCONFIG_PATH_INFO> paths(n);
  std::vector<DISPLAYCONFIG_MODE_INFO> modes(m);
  if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &n, paths.data(), &m, modes.data(), nullptr) != ERROR_SUCCESS)
    return 200;
  for (auto const& path: std::span(paths).first(n)) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME source{
      .header =
        {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source), path.sourceInfo.adapterId, path.sourceInfo.id},
      .viewGdiDeviceName = {}
    };
    if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || device != source.viewGdiDeviceName) continue;
    DISPLAYCONFIG_TARGET_DEVICE_NAME target{
      .header =
        {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(target), path.targetInfo.adapterId, path.targetInfo.id},
      .flags                     = {},
      .outputTechnology          = DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER,
      .edidManufactureId         = {},
      .edidProductCodeId         = {},
      .connectorInstance         = {},
      .monitorFriendlyDeviceName = {},
      .monitorDevicePath         = {}
    };
    if (DisplayConfigGetDeviceInfo(&target.header) == ERROR_SUCCESS) {
      id       = "0000:0000:00000000";
      auto hex = [&](unsigned end, unsigned value) {
        while (value) {
          id[--end] = "0123456789abcdef"[value & 15u];
          value   >>= 4u;
        }
      };
      hex(4, target.edidManufactureId);
      hex(9, target.edidProductCodeId);
      hex(18, target.connectorInstance);
    }
    DISPLAYCONFIG_SDR_WHITE_LEVEL white{
      .header =
        {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof(white), path.targetInfo.adapterId, path.targetInfo.id},
      .SDRWhiteLevel = {}
    };
    if (DisplayConfigGetDeviceInfo(&white.header) == ERROR_SUCCESS && white.SDRWhiteLevel)
      return ranges::clamp(static_cast<float>(white.SDRWhiteLevel) * 80.f / 1000.f, 80.f, 500.f);
  }
  return 200;
}
}  // namespace

auto query_display_hdr(SDL_Window* window) noexcept -> DisplayHdrInfo {
  DisplayHdrInfo info{};
  auto monitor = MonitorFromWindow(static_cast<HWND>(platform::native_window_handle(window)), MONITOR_DEFAULTTOPRIMARY);
  Com<IDXGIFactory4> factory;
  if (FAILED(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))) return info;
  Com<IDXGIAdapter1> adapter;
  for (unsigned i = 0; SUCCEEDED(IDXGIFactory4_EnumAdapters1(factory.get(), i, adapter.put())); ++i) {
    Com<IDXGIOutput> output;
    for (unsigned j = 0; SUCCEEDED(IDXGIAdapter1_EnumOutputs(adapter.get(), j, output.put())); ++j) {
      Com<IDXGIOutput6> display;
      DXGI_OUTPUT_DESC1 d{};
      if (
        FAILED(IDXGIOutput_QueryInterface(output.get(), IID_IDXGIOutput6, display.address()))
        || FAILED(IDXGIOutput6_GetDesc1(display.get(), &d))
        || d.Monitor != monitor
      )
        continue;
      info.hdr_active      = d.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
      info.scrgb_supported = info.hdr10_supported = info.hdr_active;
      info.max_nits                               = d.MaxLuminance >= 80 && d.MaxLuminance <= 10000 ? d.MaxLuminance
                                                  : info.hdr_active                                 ? 1000.f
                                                                                                    : 400.f;
      if (d.MinLuminance >= 0 && d.MinLuminance < info.max_nits) info.min_nits = d.MinLuminance;
      if (d.MaxFullFrameLuminance > 0 && d.MaxFullFrameLuminance <= info.max_nits)
        info.max_full_frame_nits = d.MaxFullFrameLuminance;
      info.sdr_white_nits = system_white(d.DeviceName, info.display_id);
      return info;
    }
  }
  return info;
}

auto detail::configure_swap(
  void*           swap,
  hdr_mode        mode,
  SDL_Window*     window,
  unsigned        count,
  unsigned        width,
  unsigned        height,
  unsigned        flags,
  FrameTelemetry& stats
) -> HRESULT {
  auto* chain   = static_cast<IDXGISwapChain3*>(swap);
  auto& display = stats.display_hdr;
  display       = query_display_hdr(window);
  HRESULT hr{S_OK};
  auto    resize = [&](DXGI_FORMAT format) {
    hr = IDXGISwapChain3_ResizeBuffers(chain, count, width, height, format, flags);
    return SUCCEEDED(hr);
  };
  auto enable = [&](DXGI_FORMAT format, DXGI_COLOR_SPACE_TYPE space) {
    UINT support{};
    return resize(format)
        && SUCCEEDED(hr = IDXGISwapChain3_CheckColorSpaceSupport(chain, space, &support))
        && (support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)
        && SUCCEEDED(hr = IDXGISwapChain3_SetColorSpace1(chain, space));
  };
  auto previous    = stats.active_hdr;
  stats.active_hdr = hdr_output::sdr;
  if (mode != hdr_mode::off && display.hdr_active) {
    display.scrgb_supported = enable(DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709);
    if (display.scrgb_supported) {
      stats.active_hdr = hdr_output::scrgb;
      return S_OK;
    }
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) return hr;
    display.hdr10_supported = enable(DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);
    if (display.hdr10_supported) {
      stats.active_hdr = hdr_output::hdr10_pq;
      return S_OK;
    }
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) return hr;
  }
  if (!resize(DXGI_FORMAT_R8G8B8A8_UNORM) || previous == hdr_output::sdr) return hr;
  return IDXGISwapChain3_SetColorSpace1(chain, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
}

namespace {
auto adapter_budget(IDXGIAdapter3* adapter, bool uma) noexcept -> MemoryBudget {
  MemoryBudget                 result{.uma = uma};
  DXGI_QUERY_VIDEO_MEMORY_INFO info{};
  if (SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(adapter, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
    result.local = info.Budget;
    result.used  = info.CurrentUsage;
  }
  if (SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(adapter, 0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &info))) {
    result.shared      = info.Budget;
    result.shared_used = info.CurrentUsage;
  }
  return result;
}
}  // namespace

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
  return adapter_budget(adapter.get(), uma);
}

auto VulkanBackend::inspect_capabilities(DeviceConfig const&, bool inspect_gpus) -> BackendStatus {
  vk::Instance  runtime;
  BackendStatus result{backend_name, runtime.start(nullptr, false)};
  if (inspect_gpus && result.available) {
    result.high_performance = runtime.has_discrete;
    result.integrated       = runtime.has_integrated;
  }
  return result;
}

namespace {
auto inspect_dxgi(
  std::string_view    name,
  DeviceConfig const& config,
  bool                inspect_gpus,
  auto const&         supported,
  auto const&         fallback
) -> BackendStatus {
  BackendStatus      result{name};
  Com<IDXGIFactory4> factory;
  if (FAILED(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))) return result;
  if (!config.prefer_warp) {
    Com<IDXGIAdapter1> adapter;
    for (unsigned i = 0; SUCCEEDED(IDXGIFactory4_EnumAdapters1(factory.get(), i, adapter.put())); ++i) {
      DXGI_ADAPTER_DESC1 desc{};
      if (
        FAILED(IDXGIAdapter1_GetDesc1(adapter.get(), &desc))
        || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
        || !supported(adapter.get())
      )
        continue;
      result.available = true;
      if (!inspect_gpus) break;
      // Query the same adapter directly, without constructing another factory for its LUID.
      Com<IDXGIAdapter3> memory;
      if (
        SUCCEEDED(IDXGIAdapter1_QueryInterface(adapter.get(), IID_IDXGIAdapter3, memory.address()))
        && adapter_budget(memory.get(), false).shared > 0
      )
        result.high_performance = true;
      else result.integrated = true;
    }
  }
  if (!result.available) result.available = fallback(factory.get());
  return result;
}

auto supports(BackendStatus const& caps, gpu_preference gpu) -> bool {
  if (gpu == gpu_preference::integrated) return caps.integrated;
  if (gpu == gpu_preference::high_performance) return caps.high_performance;
  return caps.available;
}
}  // namespace

auto D3d11Backend::inspect_capabilities(DeviceConfig const& config, bool inspect_gpus) -> BackendStatus {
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
  return inspect_dxgi(backend_name, config, inspect_gpus, supported, [&](IDXGIFactory4*) {
    return supported(nullptr);
  });
}

auto D3d12Backend::inspect_capabilities(DeviceConfig const& config, bool inspect_gpus) -> BackendStatus {
  auto const supported = [](IDXGIAdapter1* adapter) {
    return SUCCEEDED(
      D3D12CreateDevice(reinterpret_cast<IUnknown*>(adapter), D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device, nullptr)
    );
  };
  return inspect_dxgi(backend_name, config, inspect_gpus, supported, [&](IDXGIFactory4* factory) {
    Com<IDXGIAdapter1> warp;
    return SUCCEEDED(IDXGIFactory4_EnumWarpAdapter(factory, IID_IDXGIAdapter1, warp.address()))
        && supported(warp.get());
  });
}

auto D3d11Backend::probe(DeviceConfig const& config) -> bool { return inspect_capabilities(config, false).available; }

auto D3d11Backend::supports_gpu(gpu_preference gpu) -> bool { return supports(inspect_capabilities({}, true), gpu); }

auto D3d12Backend::probe(DeviceConfig const& config) -> bool { return inspect_capabilities(config, false).available; }

auto D3d12Backend::supports_gpu(gpu_preference gpu) -> bool { return supports(inspect_capabilities({}, true), gpu); }

auto VulkanBackend::probe(DeviceConfig const& config) -> bool { return inspect_capabilities(config, false).available; }

auto VulkanBackend::supports_gpu(gpu_preference gpu) -> bool { return supports(inspect_capabilities({}, true), gpu); }
}  // namespace engine::graphics
