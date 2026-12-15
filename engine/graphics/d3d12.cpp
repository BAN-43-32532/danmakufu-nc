module;
#include <initguid.h>

// Instantiate the SDK interface identifiers in this translation unit only.
#include <algorithm>
#include <array>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3dcompiler.h>
#include <deque>
#include <dxgi1_6.h>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include <windows.h>

module dnh.engine.graphics;
import dnh.engine.math;
import dnh.engine.core.types;

namespace engine::graphics {
namespace {
constexpr auto unavailable  = std::unexpected(error::platform_unavailable);
constexpr auto bad_argument = std::unexpected(error::invalid_argument);
constexpr auto bad_handle   = std::unexpected(error::invalid_handle);

template<class object_type>
class Com {
 public:
  Com() = default;

  ~Com() { reset(); }

  Com(Com&& other) noexcept: ptr_(std::exchange(other.ptr_, nullptr)) {}

  auto operator=(Com&& other) noexcept -> Com& {
    if (this != &other) {
      reset();
      ptr_ = std::exchange(other.ptr_, nullptr);
    }
    return *this;
  }

  auto reset() -> void {
    if (ptr_) IUnknown_Release(reinterpret_cast<IUnknown*>(ptr_));
    ptr_ = nullptr;
  }

  auto get() const -> object_type* { return ptr_; }

  auto put() -> object_type** {
    reset();
    return &ptr_;
  }

  auto address() -> void** { return reinterpret_cast<void**>(put()); }

 private:
  object_type* ptr_{};
};

struct Descriptors {
  Com<ID3D12DescriptorHeap> heap;
  unsigned                  stride{};

  auto create(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE kind, unsigned count, bool visible = false) -> HRESULT {
    D3D12_DESCRIPTOR_HEAP_DESC desc{
      kind, count, visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0
    };
    stride = ID3D12Device_GetDescriptorHandleIncrementSize(device, kind);
    return ID3D12Device_CreateDescriptorHeap(device, &desc, IID_ID3D12DescriptorHeap, heap.address());
  }

  auto cpu(unsigned index) const -> D3D12_CPU_DESCRIPTOR_HANDLE {
    return {ID3D12DescriptorHeap_GetCPUDescriptorHandleForHeapStart(heap.get()).ptr + std::size_t{index} * stride};
  }

  auto gpu(unsigned index) const -> D3D12_GPU_DESCRIPTOR_HANDLE {
    return {ID3D12DescriptorHeap_GetGPUDescriptorHandleForHeapStart(heap.get()).ptr + std::size_t{index} * stride};
  }
};

constexpr unsigned      ring_size = 3, capacity = 4096, back_count = 2;
constexpr std::uint64_t tile = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;

auto buffer(ID3D12Device* device, std::uint64_t size, D3D12_HEAP_TYPE type, Com<ID3D12Resource>& out) -> HRESULT {
  D3D12_HEAP_PROPERTIES props{type, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1};
  D3D12_RESOURCE_DESC   desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  desc.Width     = size;
  desc.Height = desc.MipLevels = desc.DepthOrArraySize = 1;
  desc.SampleDesc.Count                                = 1;
  desc.Layout                                          = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  auto const state =
    type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST;
  return ID3D12Device_CreateCommittedResource(
    device, &props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_ID3D12Resource, out.address()
  );
}

// A ring slice owns both the allocator and its mapped upload storage until its fence completes.
struct Slice {
  Com<ID3D12CommandAllocator>    allocator;
  Com<ID3D12GraphicsCommandList> commands;
  Com<ID3D12Resource>            upload;
  std::byte*                     mapped{};
  std::size_t                    bytes{};
  std::uint64_t                  fence_value{};

  auto reserve(ID3D12Device* device, std::size_t required) -> HRESULT {
    if (required <= bytes) return S_OK;
    auto const          size = std::max<std::size_t>(tile, required);
    Com<ID3D12Resource> next;
    auto                hr = buffer(device, size, D3D12_HEAP_TYPE_UPLOAD, next);
    if (FAILED(hr)) return hr;
    D3D12_RANGE empty{};
    void*       ptr{};
    hr = ID3D12Resource_Map(next.get(), 0, &empty, &ptr);
    if (FAILED(hr)) return hr;
    upload = std::move(next);
    mapped = static_cast<std::byte*>(ptr);
    bytes  = size;
    return S_OK;
  }
};

struct Queue {
  Com<ID3D12CommandQueue>      queue;
  Com<ID3D12Fence>             fence;
  std::array<Slice, ring_size> ring{};
  HANDLE                       event{};
  std::uint64_t                serial{};

  ~Queue() {
    if (event) CloseHandle(event);
  }

  auto create(ID3D12Device* device, D3D12_COMMAND_LIST_TYPE type) -> HRESULT {
    D3D12_COMMAND_QUEUE_DESC desc{};
    desc.Type = type;
    auto hr   = ID3D12Device_CreateCommandQueue(device, &desc, IID_ID3D12CommandQueue, queue.address());
    if (FAILED(hr)) return hr;
    hr = ID3D12Device_CreateFence(device, 0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence, fence.address());
    if (FAILED(hr)) return hr;
    event = CreateEventW(nullptr, false, false, nullptr);
    if (!event) return HRESULT_FROM_WIN32(GetLastError());
    for (auto& slot: ring) {
      hr = ID3D12Device_CreateCommandAllocator(device, type, IID_ID3D12CommandAllocator, slot.allocator.address());
      if (FAILED(hr)) return hr;
      hr = ID3D12Device_CreateCommandList(
        device, 0, type, slot.allocator.get(), nullptr, IID_ID3D12GraphicsCommandList, slot.commands.address()
      );
      if (FAILED(hr)) return hr;
      hr = ID3D12GraphicsCommandList_Close(slot.commands.get());
      if (FAILED(hr)) return hr;
    }
    return S_OK;
  }

  auto complete(std::uint64_t value) const -> bool {
    return !value || ID3D12Fence_GetCompletedValue(fence.get()) >= value;
  }

  auto wait(std::uint64_t value) const -> HRESULT {
    if (!value) return S_OK;
    if (!complete(value)) {
      auto const hr = ID3D12Fence_SetEventOnCompletion(fence.get(), value, event);
      if (FAILED(hr)) return hr;
      if (WaitForSingleObject(event, INFINITE) != WAIT_OBJECT_0) return E_FAIL;
    }
    return ID3D12Fence_GetCompletedValue(fence.get()) == UINT64_MAX ? DXGI_ERROR_DEVICE_REMOVED : S_OK;
  }

  auto current() -> Slice& { return ring[serial % ring_size]; }

  auto begin(ID3D12Device* device, std::size_t bytes) -> HRESULT {
    auto& slot = current();
    auto  hr   = wait(slot.fence_value);
    if (FAILED(hr)) return hr;
    hr = slot.reserve(device, bytes);
    if (FAILED(hr)) return hr;
    hr = ID3D12CommandAllocator_Reset(slot.allocator.get());
    if (FAILED(hr)) return hr;
    return ID3D12GraphicsCommandList_Reset(slot.commands.get(), slot.allocator.get(), nullptr);
  }

  auto execute() -> HRESULT {
    auto&      slot = current();
    auto const hr   = ID3D12GraphicsCommandList_Close(slot.commands.get());
    if (FAILED(hr)) return hr;
    auto* list = reinterpret_cast<ID3D12CommandList*>(slot.commands.get());
    ID3D12CommandQueue_ExecuteCommandLists(queue.get(), 1, &list);
    auto const result = ID3D12CommandQueue_Signal(queue.get(), fence.get(), serial + 1);
    if (SUCCEEDED(result)) slot.fence_value = ++serial;
    return result;
  }
};

struct Page {
  Com<ID3D12Heap>            heap;
  bool                       target{};
  std::vector<unsigned char> used;

  auto find(std::size_t count) const -> std::size_t {
    std::size_t run{};
    for (std::size_t i = 0; i < used.size(); ++i) {
      run = used[i] ? 0 : run + 1;
      if (run == count) return i + 1 - run;
    }
    return used.size();
  }
};

struct Surface {
  Com<ID3D12Resource>   resource;
  std::size_t           page{}, offset{}, tiles{};
  unsigned              width{}, height{}, generation{1};
  bool                  target{}, retiring{}, needs_activation{};
  D3D12_RESOURCE_STATES state{D3D12_RESOURCE_STATE_COMMON};

  // Newly placed resources may reuse a range previously occupied by a different texture.
  auto activate(ID3D12GraphicsCommandList* list) -> void {
    if (!needs_activation) return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type     = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
    barrier.Aliasing = {nullptr, resource.get()};
    ID3D12GraphicsCommandList_ResourceBarrier(list, 1, &barrier);
    needs_activation = false;
  }

  auto transition(ID3D12GraphicsCommandList* list, D3D12_RESOURCE_STATES next) -> void {
    activate(list);
    if (state == next) return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type       = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource.get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, state, next};
    ID3D12GraphicsCommandList_ResourceBarrier(list, 1, &barrier);
    state = next;
  }
};

struct Retirement {
  unsigned      index;
  std::uint64_t graphics, copy;
};

auto footprint(unsigned width, unsigned height, DXGI_FORMAT format, unsigned pitch) -> D3D12_TEXTURE_COPY_LOCATION {
  D3D12_TEXTURE_COPY_LOCATION location{};
  location.Type                      = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  location.PlacedFootprint.Footprint = {format, width, height, 1, pitch};
  return location;
}

auto subresource(Surface const& surface) -> D3D12_TEXTURE_COPY_LOCATION {
  D3D12_TEXTURE_COPY_LOCATION location{};
  location.pResource = surface.resource.get();
  location.Type      = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  return location;
}

constexpr char shader[] = R"(
cbuffer Scene : register(b0) { row_major float4x4 projection; uint textured; };
Texture2D atlas : register(t0);
SamplerState point_clamp : register(s0);
struct Vertex {float4 position : SV_Position; float2 uv : TEXCOORD; float4 color : COLOR;};
Vertex vs_main(float3 position : POSITION,float2 uv : TEXCOORD,float4 color : COLOR) {
 Vertex v;
 v.position=mul(float4(position,1),projection);
 v.uv=uv;
 v.color=color.bgra;
 return v;
}
float4 ps_main(Vertex v) : SV_Target {
 return textured ? atlas.Sample(point_clamp,v.uv)*v.color : v.color;
}
)";

auto binary(ID3DBlob* blob) -> D3D12_SHADER_BYTECODE {
  return {ID3D10Blob_GetBufferPointer(blob), ID3D10Blob_GetBufferSize(blob)};
}

auto compile(char const* entry, char const* profile, Com<ID3DBlob>& code) -> HRESULT {
  Com<ID3DBlob> diagnostics;
  auto const    hr = D3DCompile(
    shader,
    sizeof(shader) - 1,
    nullptr,
    nullptr,
    nullptr,
    entry,
    profile,
    D3DCOMPILE_ENABLE_STRICTNESS,
    0,
    code.put(),
    diagnostics.put()
  );
  if (FAILED(hr) && diagnostics.get())
    std::fputs(static_cast<char const*>(ID3D10Blob_GetBufferPointer(diagnostics.get())), stderr);
  return hr;
}

consteval auto blend_state(blend_mode mode) -> D3D12_RENDER_TARGET_BLEND_DESC {
  constexpr D3D12_BLEND factors[]{
    D3D12_BLEND_ZERO,
    D3D12_BLEND_ONE,
    D3D12_BLEND_SRC_ALPHA,
    D3D12_BLEND_INV_SRC_ALPHA,
    D3D12_BLEND_SRC_COLOR,
    D3D12_BLEND_INV_SRC_COLOR,
    D3D12_BLEND_INV_DEST_COLOR,
    D3D12_BLEND_DEST_ALPHA,
    D3D12_BLEND_INV_DEST_ALPHA
  };
  auto const                     spec = blend_spec(mode);
  auto const                     dest = factors[static_cast<unsigned>(spec.destination)];
  D3D12_RENDER_TARGET_BLEND_DESC desc{
    mode != blend_mode::opaque,
    false,
    factors[static_cast<unsigned>(spec.source)],
    dest,
    D3D12_BLEND_OP_ADD,
    D3D12_BLEND_ONE,
    mode == blend_mode::alpha ? D3D12_BLEND_INV_SRC_ALPHA : dest,
    D3D12_BLEND_OP_ADD,
    D3D12_LOGIC_OP_NOOP,
    D3D12_COLOR_WRITE_ENABLE_ALL
  };
  return desc;
}

constexpr std::array blends{
  blend_state(blend_mode::opaque),
  blend_state(blend_mode::alpha),
  blend_state(blend_mode::add_rgb),
  blend_state(blend_mode::add_argb)
};
constexpr auto color_format = DXGI_FORMAT_R8G8B8A8_UNORM;
using clock_type            = std::chrono::steady_clock;
}  // namespace

struct D3d12Backend::Impl {
  bool                                                initialized{};
  FrameTelemetry                                      stats;
  Com<IDXGIFactory4>                                  factory;
  Com<ID3D12Device>                                   device;
  Com<ID3D12InfoQueue>                                info;
  Queue                                               graphics, copy;
  Com<IDXGISwapChain3>                                swap;
  HANDLE                                              latency{};
  bool                                                tearing{};
  std::array<Surface, back_count>                     buffers;
  Descriptors                                         srv, rtv, visible;
  Com<ID3D12RootSignature>                            root;
  std::array<Com<ID3D12PipelineState>, blends.size()> pipelines;
  std::vector<Page>                                   pages;
  std::vector<Surface>                                surfaces;
  std::deque<Retirement>                              retired;
  clock_type::time_point                              previous{};
  std::array<std::int64_t, 120>                       intervals{};

  ~Impl() {
    graphics.wait(graphics.serial);
    copy.wait(copy.serial);
    if (latency) CloseHandle(latency);
  }

  auto check(HRESULT hr) -> bool {
    if (SUCCEEDED(hr)) return true;
    stats.last_hresult = hr;
    if (
      hr == DXGI_ERROR_DEVICE_REMOVED
      || hr == DXGI_ERROR_DEVICE_RESET
      || (device.get() && FAILED(ID3D12Device_GetDeviceRemovedReason(device.get())))
    )
      stats.device_removed = true;
    return false;
  }

  auto idle() -> bool { return check(graphics.wait(graphics.serial)) && check(copy.wait(copy.serial)); }

  auto select(DeviceConfig const& config) -> bool {
    if (config.enable_debug_layer) {
      Com<ID3D12Debug> debug;
      if (SUCCEEDED(D3D12GetDebugInterface(IID_ID3D12Debug, debug.address()))) {
        ID3D12Debug_EnableDebugLayer(debug.get());
        stats.debug_layer_active = true;
        Com<ID3D12Debug1> validation;
        if (
          config.enable_gbv
          && SUCCEEDED(ID3D12Debug_QueryInterface(debug.get(), IID_ID3D12Debug1, validation.address()))
        ) {
          ID3D12Debug1_SetEnableGPUBasedValidation(validation.get(), true);
          stats.gbv_active = true;
        }
      }
    }
    if (!check(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))) return false;
    auto const create = [&](IDXGIAdapter1* adapter, bool warp) {
      DXGI_ADAPTER_DESC1 desc{};
      if (FAILED(IDXGIAdapter1_GetDesc1(adapter, &desc)) || (!warp && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)))
        return false;
      auto const hr = D3D12CreateDevice(
        reinterpret_cast<IUnknown*>(adapter), D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device, device.address()
      );
      if (FAILED(hr)) {
        if (warp) check(hr);
        return false;
      }
      char name[512]{};
      WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr);
      stats.adapter_name = name;
      stats.is_warp      = warp;
      return true;
    };
    Com<IDXGIAdapter1> adapter;
    if (!config.prefer_warp) {
      Com<IDXGIFactory6> preferred;
      IDXGIFactory4_QueryInterface(factory.get(), IID_IDXGIFactory6, preferred.address());
      for (unsigned i = 0;; ++i) {
        auto const hr =
          preferred.get()
            ? IDXGIFactory6_EnumAdapterByGpuPreference(
                preferred.get(), i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_IDXGIAdapter1, adapter.address()
              )
            : IDXGIFactory4_EnumAdapters1(factory.get(), i, adapter.put());
        if (FAILED(hr) || create(adapter.get(), false)) break;
      }
    }
    if (
      !device.get()
      && (!check(IDXGIFactory4_EnumWarpAdapter(factory.get(), IID_IDXGIAdapter1, adapter.address())) || !create(adapter.get(), true))
    )
      return false;
    if (stats.debug_layer_active) {
      if (!check(ID3D12Device_QueryInterface(device.get(), IID_ID3D12InfoQueue, info.address()))) return false;
      D3D12_MESSAGE_SEVERITY  errors[]{D3D12_MESSAGE_SEVERITY_ERROR, D3D12_MESSAGE_SEVERITY_CORRUPTION};
      D3D12_INFO_QUEUE_FILTER filter{};
      filter.AllowList.NumSeverities = 2;
      filter.AllowList.pSeverityList = errors;
      if (!check(ID3D12InfoQueue_PushStorageFilter(info.get(), &filter))) return false;
    }
    return true;
  }

  auto pipeline() -> bool {
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER   params[2]{};
    params[0].ParameterType                   = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants                       = {0, 0, 17};
    params[1].ParameterType                   = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable                 = {1, &range};
    params[1].ShaderVisibility                = D3D12_SHADER_VISIBILITY_PIXEL;
    constexpr auto                      clamp = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    constexpr D3D12_STATIC_SAMPLER_DESC sampler{
      D3D12_FILTER_MIN_MAG_MIP_POINT,
      clamp,
      clamp,
      clamp,
      0,
      1,
      D3D12_COMPARISON_FUNC_ALWAYS,
      D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK,
      0,
      D3D12_FLOAT32_MAX,
      0,
      0,
      D3D12_SHADER_VISIBILITY_PIXEL
    };
    D3D12_ROOT_SIGNATURE_DESC signature{
      2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
    };
    Com<ID3DBlob> blob, vs, ps;
    if (!check(D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, blob.put(), nullptr)))
      return false;
    auto const data = binary(blob.get());
    if (
      !check(ID3D12Device_CreateRootSignature(
        device.get(), 0, data.pShaderBytecode, data.BytecodeLength, IID_ID3D12RootSignature, root.address()
      ))
      || !check(compile("vs_main", "vs_5_0", vs))
      || !check(compile("ps_main", "ps_5_0", ps))
    )
      return false;
    constexpr D3D12_INPUT_ELEMENT_DESC layout[]{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0,    DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {   "COLOR", 0,                color_format, 0, 20, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}
    };
    constexpr D3D12_DEPTH_STENCILOP_DESC face{
      D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS
    };
    constexpr auto                     off = blends[0];
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{
      .pRootSignature = root.get(),
      .VS             = binary(vs.get()),
      .PS             = binary(ps.get()),
      .DS             = {},
      .HS             = {},
      .GS             = {},
      .StreamOutput   = {},
      .BlendState     = {false, false, {off, off, off, off, off, off, off, off}},
      .SampleMask     = UINT_MAX,
      .RasterizerState =
        {D3D12_FILL_MODE_SOLID,
                         D3D12_CULL_MODE_NONE, false,
                         0, 0,
                         0, true,
                         false, false,
                         0, D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF},
      .DepthStencilState = {false, D3D12_DEPTH_WRITE_MASK_ZERO, D3D12_COMPARISON_FUNC_ALWAYS, false, 0, 0, face, face},
      .InputLayout       = {layout, 3},
      .IBStripCutValue   = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED,
      .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
      .NumRenderTargets      = 1,
      .RTVFormats            = {color_format},
      .DSVFormat             = DXGI_FORMAT_UNKNOWN,
      .SampleDesc            = {1, 0},
      .NodeMask              = 0,
      .CachedPSO             = {},
      .Flags                 = D3D12_PIPELINE_STATE_FLAG_NONE
    };
    for (unsigned i = 0; i < blends.size(); ++i) {
      desc.BlendState.RenderTarget[0] = blends[i];
      if (!check(ID3D12Device_CreateGraphicsPipelineState(
            device.get(), &desc, IID_ID3D12PipelineState, pipelines[i].address()
          )))
        return false;
    }
    return true;
  }

  auto swap_flags() const -> unsigned {
    return static_cast<unsigned>(DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)
         | (tearing ? static_cast<unsigned>(DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) : 0u);
  }

  auto acquire(unsigned width, unsigned height) -> bool {
    for (unsigned i = 0; i < back_count; ++i) {
      auto& b                     = buffers[i];
      std::tie(b.width, b.height) = std::pair{width, height};
      b.state                     = D3D12_RESOURCE_STATE_PRESENT;
      if (!check(IDXGISwapChain3_GetBuffer(swap.get(), i, IID_ID3D12Resource, b.resource.address()))) return false;
      ID3D12Device_CreateRenderTargetView(device.get(), b.resource.get(), nullptr, rtv.cpu(capacity + i));
    }
    return true;
  }

  auto window(DeviceConfig const& config) -> bool {
    Com<IDXGIFactory5> features;
    BOOL               supported{};
    tearing = config.allow_tearing
           && SUCCEEDED(IDXGIFactory4_QueryInterface(factory.get(), IID_IDXGIFactory5, features.address()))
           && SUCCEEDED(IDXGIFactory5_CheckFeatureSupport(
             features.get(), DXGI_FEATURE_PRESENT_ALLOW_TEARING, &supported, sizeof(supported)
           ))
           && supported;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width            = config.width;
    desc.Height           = config.height;
    desc.Format           = color_format;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage      = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount      = back_count;
    desc.SwapEffect       = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.Flags            = swap_flags();
    Com<IDXGISwapChain1> chain;
    if (
      !check(IDXGIFactory4_CreateSwapChainForHwnd(
        factory.get(),
        reinterpret_cast<IUnknown*>(graphics.queue.get()),
        static_cast<HWND>(config.native_window),
        &desc,
        nullptr,
        nullptr,
        chain.put()
      ))
      || !check(IDXGISwapChain1_QueryInterface(chain.get(), IID_IDXGISwapChain3, swap.address()))
      || !check(IDXGISwapChain3_SetMaximumFrameLatency(swap.get(), 1))
    )
      return false;
    latency = IDXGISwapChain3_GetFrameLatencyWaitableObject(swap.get());
    return latency && acquire(config.width, config.height);
  }

  auto setup(DeviceConfig const& config) -> bool {
    if (
      !select(config)
      || !check(graphics.create(device.get(), D3D12_COMMAND_LIST_TYPE_DIRECT))
      || !check(copy.create(device.get(), D3D12_COMMAND_LIST_TYPE_COPY))
      || !check(srv.create(device.get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, capacity + 1))
      || !check(rtv.create(device.get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, capacity + back_count))
      || !check(visible.create(device.get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, capacity * ring_size, true))
      || !pipeline()
    )
      return false;
    D3D12_SHADER_RESOURCE_VIEW_DESC null_view{};
    null_view.Format                  = color_format;
    null_view.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
    null_view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    null_view.Texture2D.MipLevels     = 1;
    ID3D12Device_CreateShaderResourceView(device.get(), nullptr, &null_view, srv.cpu(capacity));
    return !config.native_window || window(config);
  }

  auto place(Surface& s, DXGI_FORMAT format) -> bool {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width     = s.width;
    desc.Height    = s.height;
    desc.MipLevels = desc.DepthOrArraySize = 1;
    desc.Format                            = format;
    desc.SampleDesc.Count                  = 1;
    if (s.target) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    auto const alloc = ID3D12Device_GetResourceAllocationInfo(device.get(), 0, 1, &desc);
    if (alloc.SizeInBytes == UINT64_MAX || alloc.Alignment > tile) return check(E_INVALIDARG);
    s.tiles = (alloc.SizeInBytes + tile - 1) / tile;
    for (s.page = 0; s.page < pages.size(); ++s.page) {
      auto const& page = pages[s.page];
      if (page.target != s.target) continue;
      s.offset = page.find(s.tiles);
      if (s.offset < page.used.size()) break;
    }
    if (s.page == pages.size()) {
      Page page;
      page.target = s.target;
      page.used.resize(std::max<std::size_t>(256, s.tiles));
      D3D12_HEAP_DESC heap{
        page.used.size() * tile,
        {D3D12_HEAP_TYPE_DEFAULT, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1},
        0,
        s.target ? D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES : D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES
      };
      if (!check(ID3D12Device_CreateHeap(device.get(), &heap, IID_ID3D12Heap, page.heap.address()))) return false;
      s.offset = 0;
      pages.push_back(std::move(page));
    }
    auto& page = pages[s.page];
    if (!check(ID3D12Device_CreatePlacedResource(
          device.get(),
          page.heap.get(),
          s.offset * tile,
          &desc,
          D3D12_RESOURCE_STATE_COMMON,
          nullptr,
          IID_ID3D12Resource,
          s.resource.address()
        )))
      return false;
    std::fill_n(page.used.data() + s.offset, s.tiles, 1);
    return true;
  }

  auto release(unsigned index) -> void {
    auto& s = surfaces[index];
    s.resource.reset();
    std::fill_n(pages[s.page].used.data() + s.offset, s.tiles, 0);
    s.retiring = false;
    if (++s.generation == 0) ++s.generation;
  }

  auto allocate(unsigned width, unsigned height, DXGI_FORMAT format, bool target) -> result<TextureHandle> {
    if (
      !width || !height || width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION
    )
      return bad_argument;
    unsigned index{};
    while (index < surfaces.size() && surfaces[index].resource.get()) ++index;
    if (index == capacity) return unavailable;
    if (index == surfaces.size()) surfaces.emplace_back();
    auto& s            = surfaces[index];
    s.width            = width;
    s.height           = height;
    s.target           = target;
    s.state            = D3D12_RESOURCE_STATE_COMMON;
    s.needs_activation = true;
    if (!place(s, format)) return unavailable;
    ID3D12Device_CreateShaderResourceView(device.get(), s.resource.get(), nullptr, srv.cpu(index));
    if (target) ID3D12Device_CreateRenderTargetView(device.get(), s.resource.get(), nullptr, rtv.cpu(index));
    return TextureHandle{index, s.generation};
  }

  template<class handle_type>
  auto find(handle_type handle) -> Surface* {
    if (handle.index >= surfaces.size()) return nullptr;
    auto& s = surfaces[handle.index];
    if (
      !s.resource.get()
      || s.retiring
      || s.generation != handle.generation
      || (std::same_as<handle_type, RenderTargetHandle> && !s.target)
    )
      return nullptr;
    return &s;
  }

  template<class handle_type>
  auto retire(handle_type handle) -> status {
    auto* s = find(handle);
    if (!s || s->target != std::same_as<handle_type, RenderTargetHandle>) return bad_handle;
    retired.push_back({handle.index, graphics.serial, copy.serial});
    s->retiring = true;
    return {};
  }

  auto ready() const -> bool {
    return !retired.empty() && graphics.complete(retired.front().graphics) && copy.complete(retired.front().copy);
  }

  auto validate(RenderFrame const& frame) -> result<std::size_t> {
    std::size_t bytes{};
    unsigned    draws{};
    for (auto const& pass: frame.passes) {
      if (pass.target == RenderTargetHandle{}) {
        if (!swap.get() || !buffers[IDXGISwapChain3_GetCurrentBackBufferIndex(swap.get())].resource.get())
          return bad_handle;
      } else if (!find(pass.target)) return bad_handle;
      for (auto const& draw: pass.draws) {
        if (
          draw.texture != TextureHandle{}
          && (!find(draw.texture) || (pass.target.generation && draw.texture.index == pass.target.index))
        )
          return bad_handle;
        if (
          draw.vertices.empty()
          || draw.vertices.size() % 3
          || draw.vertices.size() > UINT_MAX / sizeof(Vertex2d)
          || ++draws > capacity
          || static_cast<unsigned>(draw.blend) >= blends.size()
        )
          return bad_argument;
        bytes += draw.vertices.size() * sizeof(Vertex2d);
      }
    }
    return bytes;
  }

  struct Cursor {
    std::size_t offset;
    unsigned    descriptor;
  };

  auto record(RenderPass const& pass, Cursor& cursor) -> void {
    auto& [offset, descriptor] = cursor;
    auto&      slot            = graphics.current();
    auto*      list            = slot.commands.get();
    auto const windowed        = pass.target == RenderTargetHandle{};
    auto const index           = windowed ? IDXGISwapChain3_GetCurrentBackBufferIndex(swap.get()) : pass.target.index;
    auto&      target          = windowed ? buffers[index] : surfaces[index];
    auto const handle          = rtv.cpu(windowed ? capacity + index : index);
    target.transition(list, D3D12_RESOURCE_STATE_RENDER_TARGET);
    ID3D12GraphicsCommandList_OMSetRenderTargets(list, 1, &handle, false, nullptr);
    if (pass.clear.enabled) {
      auto const  c = pass.clear.color;
      float const color[]{c.r, c.g, c.b, c.a};
      ID3D12GraphicsCommandList_ClearRenderTargetView(list, handle, color, 0, nullptr);
    }
    auto const           w = static_cast<float>(target.width), h = static_cast<float>(target.height);
    D3D12_VIEWPORT const viewport{0, 0, w, h, 0, 1};
    D3D12_RECT const     rect{0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height)};
    ID3D12GraphicsCommandList_RSSetViewports(list, 1, &viewport);
    ID3D12GraphicsCommandList_RSSetScissorRects(list, 1, &rect);
    auto const projection = math::ortho_off_center_lh(0, w, h, 0, 0, 1);
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(list, 0, 16, &projection, 0);
    for (auto const& draw: pass.draws) {
      bool const textured = draw.texture.generation != 0;
      if (textured) surfaces[draw.texture.index].transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
      ID3D12Device_CopyDescriptorsSimple(
        device.get(),
        1,
        visible.cpu(descriptor),
        srv.cpu(textured ? draw.texture.index : capacity),
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV
      );
      ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(list, 1, visible.gpu(descriptor++));
      ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstant(list, 0, textured, 16);
      ID3D12GraphicsCommandList_SetPipelineState(list, pipelines[static_cast<unsigned>(draw.blend)].get());
      auto const bytes = draw.vertices.size() * sizeof(Vertex2d);
      std::memcpy(slot.mapped + offset, draw.vertices.data(), bytes);
      D3D12_VERTEX_BUFFER_VIEW const vertices{
        ID3D12Resource_GetGPUVirtualAddress(slot.upload.get()) + offset, static_cast<unsigned>(bytes), sizeof(Vertex2d)
      };
      ID3D12GraphicsCommandList_IASetVertexBuffers(list, 0, 1, &vertices);
      ID3D12GraphicsCommandList_DrawInstanced(list, static_cast<unsigned>(draw.vertices.size()), 1, 0, 0);
      offset += bytes;
    }
    if (windowed) target.transition(list, D3D12_RESOURCE_STATE_PRESENT);
  }
};

D3d12Backend::D3d12Backend()                                           = default;
D3d12Backend::~D3d12Backend()                                          = default;
D3d12Backend::D3d12Backend(D3d12Backend&&) noexcept                    = default;
auto D3d12Backend::operator=(D3d12Backend&&) noexcept -> D3d12Backend& = default;

auto D3d12Backend::initialize(DeviceConfig const& config) -> status {
  if (config.native_window && (!config.width || !config.height)) return bad_argument;
  if (impl_ && impl_->initialized) return bad_argument;
  impl_ = std::make_unique<Impl>();
  if (!impl_->setup(config)) return unavailable;
  impl_->initialized = true;
  return {};
}

auto D3d12Backend::resize(std::uint32_t width, std::uint32_t height) -> status {
  if (!impl_ || !impl_->initialized || !width || !height) return bad_argument;
  auto& d = *impl_;
  if (!d.swap.get()) return {};
  if (!d.idle()) return unavailable;
  for (auto& b: d.buffers) b.resource.reset();
  if (
    !d.check(IDXGISwapChain3_ResizeBuffers(d.swap.get(), back_count, width, height, color_format, d.swap_flags()))
    || !d.acquire(width, height)
  )
    return unavailable;
  return {};
}

auto D3d12Backend::create_texture(
  std::uint32_t              width,
  std::uint32_t              height,
  pixel_format               format,
  std::span<std::byte const> rgba
) -> result<TextureHandle> {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto&       d = *impl_;
  DXGI_FORMAT native{};
  switch (format) {
  case pixel_format::rgba8_unorm: native = color_format; break;
  case pixel_format::bgra8_unorm: native = DXGI_FORMAT_B8G8R8A8_UNORM; break;
  case pixel_format::r8_unorm   : native = DXGI_FORMAT_R8_UNORM; break;
  default                       : return std::unexpected(error::unsupported_format);
  }
  auto const row = std::size_t{width} * (format == pixel_format::r8_unorm ? 1 : 4);
  if (width > 16384 || height > 16384 || rgba.size() != row * height) return bad_argument;
  auto handle = d.allocate(width, height, native, false);
  if (!handle) return handle;
  auto const pitch = static_cast<unsigned>((row + 255) & ~255ull);
  if (!d.check(d.copy.begin(d.device.get(), std::size_t{pitch} * height))) {
    d.release(handle->index);
    return unavailable;
  }
  auto& slot = d.copy.current();
  for (unsigned y = 0; y < height; ++y) std::memcpy(slot.mapped + std::size_t{y} * pitch, rgba.data() + row * y, row);
  auto src      = footprint(width, height, native, pitch);
  src.pResource = slot.upload.get();
  d.surfaces[handle->index].activate(slot.commands.get());
  auto const dst = subresource(d.surfaces[handle->index]);
  // COPY promotes COMMON to COPY_DEST and decays it back to COMMON at ExecuteCommandLists.
  ID3D12GraphicsCommandList_CopyTextureRegion(slot.commands.get(), &dst, 0, 0, 0, &src, nullptr);
  if (!d.check(d.copy.execute())) {
    d.release(handle->index);
    return unavailable;
  }
  return handle;
}

auto D3d12Backend::create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle> {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto h = impl_->allocate(width, height, color_format, true);
  if (!h) return std::unexpected(h.error());
  return RenderTargetHandle{h->index, h->generation};
}

auto D3d12Backend::render_target_texture(RenderTargetHandle target) const -> result<TextureHandle> {
  if (!impl_ || !impl_->find(target)) return bad_handle;
  return TextureHandle{target.index, target.generation};
}

auto D3d12Backend::destroy_texture(TextureHandle texture) -> status {
  if (!impl_) return bad_handle;
  return impl_->retire(texture);
}

auto D3d12Backend::destroy_render_target(RenderTargetHandle target) -> status {
  if (!impl_) return bad_handle;
  return impl_->retire(target);
}

auto D3d12Backend::drain_retired_step() -> bool {
  if (!impl_ || !impl_->ready()) return false;
  impl_->release(impl_->retired.front().index);
  impl_->retired.pop_front();
  ++impl_->stats.retired_resources;
  return impl_->ready();
}

auto D3d12Backend::submit(RenderFrame const& frame) -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto& d     = *impl_;
  auto  bytes = d.validate(frame);
  if (!bytes) return std::unexpected(bytes.error());
  auto& q = d.graphics;
  if (d.copy.serial && !d.check(ID3D12CommandQueue_Wait(q.queue.get(), d.copy.fence.get(), d.copy.serial)))
    return unavailable;
  if (!d.check(q.begin(d.device.get(), *bytes))) return unavailable;
  auto* list = q.current().commands.get();
  auto* heap = d.visible.heap.get();
  ID3D12GraphicsCommandList_SetDescriptorHeaps(list, 1, &heap);
  ID3D12GraphicsCommandList_SetGraphicsRootSignature(list, d.root.get());
  ID3D12GraphicsCommandList_IASetPrimitiveTopology(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  Impl::Cursor cursor{0, static_cast<unsigned>(q.serial % ring_size) * capacity};
  for (auto const& pass: frame.passes) d.record(pass, cursor);
  if (!d.check(q.execute())) return unavailable;
  return {};
}

auto D3d12Backend::wait_for_frame() -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (impl_->latency) {
    if (WaitForSingleObject(impl_->latency, INFINITE) != WAIT_OBJECT_0) return unavailable;
  } else if (!impl_->idle()) return unavailable;
  return {};
}

auto D3d12Backend::present() -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto& d = *impl_;
  if (
    d.swap.get()
    && !d.check(IDXGISwapChain3_Present(d.swap.get(), d.tearing ? 0 : 1, d.tearing ? DXGI_PRESENT_ALLOW_TEARING : 0))
  )
    return unavailable;
  auto const now   = clock_type::now();
  auto&      stats = d.stats;
  auto const count = stats.frames_presented++;
  if (count) {
    auto const ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now - d.previous).count();
    if (ns > 20'830'000) ++stats.present_spikes_over_20_83ms;
    d.intervals[(count - 1) % d.intervals.size()] = ns;
    auto       sorted                             = d.intervals;
    auto const n   = static_cast<std::ptrdiff_t>(std::min<std::uint64_t>(count, sorted.size()));
    auto const nth = sorted.begin() + (99 * n - 1) / 100;
    std::nth_element(sorted.begin(), nth, sorted.begin() + n);
    stats.present_p99_ns = *nth;
  }
  d.previous = now;
  return {};
}

auto D3d12Backend::readback_rgba(
  RenderTargetHandle         target,
  std::uint32_t&             width,
  std::uint32_t&             height,
  std::vector<std::uint8_t>& out
) -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto& d = *impl_;
  auto* s = d.find(target);
  if (!s) return bad_handle;
  auto const          row   = std::size_t{s->width} * 4;
  auto const          pitch = static_cast<unsigned>((row + 255) & ~255ull);
  Com<ID3D12Resource> readback;
  auto&               q = d.graphics;
  if (
    !d.check(buffer(d.device.get(), std::size_t{pitch} * s->height, D3D12_HEAP_TYPE_READBACK, readback))
    || !d.check(q.begin(d.device.get(), 0))
  )
    return unavailable;
  auto* list = q.current().commands.get();
  s->transition(list, D3D12_RESOURCE_STATE_COPY_SOURCE);
  auto const src = subresource(*s);
  auto       dst = footprint(s->width, s->height, color_format, pitch);
  dst.pResource  = readback.get();
  ID3D12GraphicsCommandList_CopyTextureRegion(list, &dst, 0, 0, 0, &src, nullptr);
  if (!d.check(q.execute()) || !d.check(q.wait(q.serial))) return unavailable;
  out.resize(row * s->height);
  void* data{};
  if (!d.check(ID3D12Resource_Map(readback.get(), 0, nullptr, &data))) return unavailable;
  for (unsigned y = 0; y < s->height; ++y)
    std::memcpy(out.data() + y * row, static_cast<std::byte const*>(data) + std::size_t{y} * pitch, row);
  D3D12_RANGE empty{};
  ID3D12Resource_Unmap(readback.get(), 0, &empty);
  std::tie(width, height) = std::pair{s->width, s->height};
  return {};
}

auto D3d12Backend::telemetry() const -> FrameTelemetry {
  if (!impl_) return {};
  auto stats                = impl_->stats;
  stats.pending_retirements = impl_->retired.size();
  if (auto* info = impl_->info.get()) stats.debug_error_count = ID3D12InfoQueue_GetNumStoredMessages(info);
  return stats;
}
}  // namespace engine::graphics
