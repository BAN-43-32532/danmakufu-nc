module;
#include <version>
#include <initguid.h>

// Instantiate the SDK interface identifiers in this translation unit only.
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <unknwn.h>
#include <windows.h>

module dnc.engine.graphics;
import std;
import dnc.engine.core.pacing;
import dnc.engine.platform;
import dnc.vendor.sdl;
import dnc.engine.core.diag;
import dnc.engine.graphics.com;
import dnc.engine.graphics.builtin;
import dnc.engine.core.type;
import dnc.engine.core.math;
import dnc.engine.graphics.shader;
import dnc.engine.asset.unicode;

namespace engine::graphics {
using namespace detail;

namespace {
constexpr auto unavailable  = std::unexpected(error::platform_unavailable);
constexpr auto bad_argument = std::unexpected(error::invalid_argument);
constexpr auto bad_handle   = std::unexpected(error::invalid_handle);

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

constexpr unsigned      ring_size = 3, capacity = submission_capacity, back_count = 2;
constexpr std::uint64_t tile = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;

auto buffer(ID3D12Device* device, std::uint64_t size, D3D12_HEAP_TYPE type, Com<ID3D12Resource>& out) -> HRESULT {
  D3D12_HEAP_PROPERTIES props{type, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1};
  D3D12_RESOURCE_DESC   desc{};
  desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  desc.Width     = size;
  desc.Height = desc.MipLevels = desc.DepthOrArraySize = 1;
  desc.SampleDesc.Count                                = 1;
  desc.Layout                                          = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  auto const state = type == D3D12_HEAP_TYPE_UPLOAD  ? D3D12_RESOURCE_STATE_GENERIC_READ
                   : type == D3D12_HEAP_TYPE_DEFAULT ? D3D12_RESOURCE_STATE_COMMON
                                                     : D3D12_RESOURCE_STATE_COPY_DEST;
  return ID3D12Device_CreateCommittedResource(
    device, &props, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_ID3D12Resource, out.address()
  );
}

// A ring slice owns both the allocator and its mapped upload storage until its fence completes.
struct Slice {
  // Each query pair is owned by this allocator until Queue::begin retires its fence.
  Com<ID3D12QueryHeap> stamps;
  Com<ID3D12Resource>  ticks;
  GpuSample::Tag       tag{};
  std::uint64_t        frequency{};

  auto prepare_clock(ID3D12Device* device, ID3D12CommandQueue* queue) -> void {
    if (frequency) return;
    D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2, 0};
    if (
      FAILED(ID3D12Device_CreateQueryHeap(device, &desc, IID_ID3D12QueryHeap, stamps.address()))
      || FAILED(buffer(device, 2 * sizeof(std::uint64_t), D3D12_HEAP_TYPE_READBACK, ticks))
      || FAILED(ID3D12CommandQueue_GetTimestampFrequency(queue, &frequency))
    )
      frequency = 0;
  }

  auto read_clock(GpuSample& samples) -> void {
    if (!tag.serial || !frequency) return;
    void* data{};
    if (SUCCEEDED(ID3D12Resource_Map(ticks.get(), 0, nullptr, &data))) {
      auto const* pair = static_cast<std::uint64_t const*>(data);
      samples.receive(tag, static_cast<double>(pair[1] - pair[0]) * 1e9 / static_cast<double>(frequency));
      D3D12_RANGE const empty{};
      ID3D12Resource_Unmap(ticks.get(), 0, &empty);
    }
    tag = {};
  }

  Com<ID3D12CommandAllocator>    allocator;
  Com<ID3D12GraphicsCommandList> commands;
  Com<ID3D12Resource>            upload;
  std::byte*                     mapped{};
  std::size_t                    bytes{};
  std::uint64_t                  fence_value{};

  auto reserve(ID3D12Device* device, std::size_t required) -> HRESULT {
    if (required > std::numeric_limits<std::size_t>::max() - 511) return E_OUTOFMEMORY;
    auto const padded = (required + 256 + 255) & ~std::size_t{255};
    if (padded <= bytes) return S_OK;
    auto const          grown = bytes <= std::numeric_limits<std::size_t>::max() / 2 ? bytes * 2 : padded;
    auto const          size  = std::ranges::max({std::size_t{tile}, padded, grown});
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
    return ID3D12Fence_GetCompletedValue(fence.get()) == std::numeric_limits<std::uint64_t>::max()
           ? DXGI_ERROR_DEVICE_REMOVED
           : S_OK;
  }

  auto current() -> Slice& { return ring[serial % ring_size]; }

  auto begin(ID3D12Device* device, std::size_t bytes, SubmissionTimes* times = nullptr) -> HRESULT {
    auto& slot  = current();
    auto  start = times ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    auto  hr    = wait(slot.fence_value);
    if (times) {
      times->fence  += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
      times->growth += bytes > slot.bytes;
      times->bytes  += bytes;
    }
    if (FAILED(hr)) return hr;
    hr = slot.reserve(device, bytes);
    if (FAILED(hr)) return hr;
    hr = ID3D12CommandAllocator_Reset(slot.allocator.get());
    if (FAILED(hr)) return hr;
    return ID3D12GraphicsCommandList_Reset(slot.commands.get(), slot.allocator.get(), nullptr);
  }

  auto execute(ID3D12Device* device = nullptr) -> HRESULT {
    auto&      slot = current();
    auto const hr   = ID3D12GraphicsCommandList_Close(slot.commands.get());
    if (FAILED(hr)) return hr;
    auto* list = reinterpret_cast<ID3D12CommandList*>(slot.commands.get());
    ID3D12CommandQueue_ExecuteCommandLists(queue.get(), 1, &list);
    auto const result = ID3D12CommandQueue_Signal(queue.get(), fence.get(), serial + 1);
    if (SUCCEEDED(result)) {
      slot.fence_value = ++serial;
      return result;
    }
    Com<ID3D12Fence> drain;
    if (
      device
      && SUCCEEDED(ID3D12Device_CreateFence(device, 0, D3D12_FENCE_FLAG_NONE, IID_ID3D12Fence, drain.address()))
      && SUCCEEDED(ID3D12CommandQueue_Signal(queue.get(), drain.get(), 1))
      && SUCCEEDED(ID3D12Fence_SetEventOnCompletion(drain.get(), 1, event))
    ) {
      WaitForSingleObject(event, INFINITE);
    } else {
      static_cast<void>(wait(serial));
    }
    return result;
  }
};

struct Page {
  std::uint64_t              trim_after{};
  std::uint64_t              alignment{};
  Com<ID3D12Heap>            heap;
  bool                       target{};
  std::size_t                live_tiles{};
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

constexpr auto dx_format(pixel_format f) noexcept -> DXGI_FORMAT {
  return f == pixel_format::rgba16_float  ? DXGI_FORMAT_R16G16B16A16_FLOAT
       : f == pixel_format::rgb10a2_unorm ? DXGI_FORMAT_R10G10B10A2_UNORM
                                          : DXGI_FORMAT_R8G8B8A8_UNORM;
}

struct Surface {
  pixel_format             format{};
  std::unique_ptr<Surface> depth, multisample;
  unsigned                 samples{1}, levels{1};

  auto output() -> Surface& { return multisample ? *multisample : *this; }

  auto finish(ID3D12GraphicsCommandList* list) -> void {
    if (!multisample) return;
    multisample->transition(list, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
    transition(list, D3D12_RESOURCE_STATE_RESOLVE_DEST);
    ID3D12GraphicsCommandList_ResolveSubresource(
      list, resource.get(), 0, multisample->resource.get(), 0, dx_format(format)
    );
  }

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
    // Placed RT/DS resources require initialization before any read or resolve.
    auto const first = needs_activation;
    activate(list);
    if (first && target) {
      change_state(list, next == D3D12_RESOURCE_STATE_DEPTH_WRITE ? next : D3D12_RESOURCE_STATE_RENDER_TARGET);
      ID3D12GraphicsCommandList_DiscardResource(list, resource.get(), nullptr);
    }
    change_state(list, next);
  }

  auto change_state(ID3D12GraphicsCommandList* list, D3D12_RESOURCE_STATES next) -> void {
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
  bool          mesh{}, effect{};
};

struct Mesh {
  Com<ID3D12Resource>      resource;
  D3D12_VERTEX_BUFFER_VIEW vertices{};
  D3D12_INDEX_BUFFER_VIEW  indices{};
  unsigned                 generation{1};
  bool                     retiring{};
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

auto binary(ID3DBlob* blob) -> D3D12_SHADER_BYTECODE {
  return {ID3D10Blob_GetBufferPointer(blob), ID3D10Blob_GetBufferSize(blob)};
}

constexpr auto blend_state(blend_mode mode, blend_profile profile = {}, bool fused = false)
  -> D3D12_RENDER_TARGET_BLEND_DESC {
  constexpr auto factors = std::to_array<D3D12_BLEND>(
    {D3D12_BLEND_ZERO,
     D3D12_BLEND_ONE,
     D3D12_BLEND_SRC_ALPHA,
     D3D12_BLEND_INV_SRC_ALPHA,
     D3D12_BLEND_SRC_COLOR,
     D3D12_BLEND_INV_SRC_COLOR,
     D3D12_BLEND_INV_DEST_COLOR,
     D3D12_BLEND_DEST_ALPHA,
     D3D12_BLEND_INV_DEST_ALPHA}
  );
  constexpr auto operations = std::to_array<D3D12_BLEND_OP>(
    {D3D12_BLEND_OP_ADD, D3D12_BLEND_OP_SUBTRACT, D3D12_BLEND_OP_REV_SUBTRACT, D3D12_BLEND_OP_MIN, D3D12_BLEND_OP_MAX}
  );
  auto spec{blend_spec(mode, profile)};
  if (fused) spec.color_src = blend_factor::one;
  return {
    mode != blend_mode::opaque,
    false,
    factors[static_cast<unsigned>(spec.color_src)],
    factors[static_cast<unsigned>(spec.color_dst)],
    operations[static_cast<unsigned>(spec.color_op)],
    factors[static_cast<unsigned>(spec.alpha_src)],
    factors[static_cast<unsigned>(spec.alpha_dst)],
    operations[static_cast<unsigned>(spec.alpha_op)],
    D3D12_LOGIC_OP_NOOP,
    D3D12_COLOR_WRITE_ENABLE_ALL
  };
}

auto blob_hash(D3D12_SHADER_BYTECODE const& blob) noexcept -> std::uint64_t {
  return shader::PipelineStore::hash({static_cast<std::byte const*>(blob.pShaderBytecode), blob.BytecodeLength});
}

struct Effect {
  std::uint64_t                                   signature{};
  shader::Program                                 program;
  Com<ID3D12RootSignature>                        root;
  std::map<PipelineKey, Com<ID3D12PipelineState>> pipelines;
  unsigned                                        generation{1};
  bool                                            retiring{};
};

constexpr unsigned shader_slots = 8;
constexpr auto     depth_format = DXGI_FORMAT_D24_UNORM_S8_UINT;
constexpr auto     color_format = DXGI_FORMAT_R8G8B8A8_UNORM;
using clock_type                = std::chrono::steady_clock;
}  // namespace

struct D3d12Backend::Impl {
  bool                                            initialized{};
  FrameTelemetry                                  stats;
  SDL_Window*                                     target_window{};
  hdr_mode                                        requested_hdr{};
  bool                                            prewarm_enabled{true}, defer_effects{};
  Com<IDXGIFactory4>                              factory;
  Com<ID3D12Device>                               device;
  Com<ID3D12InfoQueue>                            info;
  Queue                                           graphics, copy;
  std::uint64_t                                   last_waited_copy_serial{};
  Com<IDXGISwapChain3>                            swap;
  HANDLE                                          latency{};
  bool                                            vsync_off{}, tearing{};
  std::array<Surface, back_count>                 buffers{};
  Descriptors                                     srv, rtv, visible, dsv;
  std::vector<Effect>                             effects;
  std::vector<Mesh>                               meshes;
  Com<ID3D12RootSignature>                        root;
  std::map<PipelineKey, Com<ID3D12PipelineState>> pipelines;
  std::vector<Page>                               pages;
  std::size_t                                     pending_heaps{};
  bool                                            flush_heaps{};
  std::vector<Surface>                            surfaces;
  std::deque<Retirement>                          retired;
  clock_type::time_point                          previous{};
  pacing::FrameIntervals                          intervals{};
  std::array<float, 4>                            clear_color{};

  std::uint64_t              root_digest{};
  std::string                adapter_key;
  shader::PipelineStore      store;
  // The D3D runtime borrows the initial blob until the library is released.
  shader::bytecode           initial;
  Com<ID3D12PipelineLibrary> library;
  bool                       dirty{};

  auto open_library(DeviceConfig const& config) -> void {
    if (config.shader_cache.directory.empty()) return;
    Com<ID3D12Device1> extended;
    if (FAILED(ID3D12Device_QueryInterface(device.get(), IID_ID3D12Device1, extended.address()))) return;
    store = {
      .directory = config.shader_cache.directory,
      .identity  = std::format(
        "dx12-{}-{}-{}-{}-{}",
        adapter_key,
        root_digest,
        static_cast<unsigned>(dx_format(pixel_format::rgba8_unorm)),
        static_cast<unsigned>(dx_format(pixel_format::rgba16_float)),
        shader::detail::effect_wrapper_revision
      )
    };
    initial = store.load();
    if (
      !initial.empty()
      && SUCCEEDED(ID3D12Device1_CreatePipelineLibrary(
        extended.get(), initial.data(), initial.size(), IID_ID3D12PipelineLibrary, library.address()
      ))
    ) {
      stats.pipeline_cache_bytes = initial.size();
      return;
    }
    initial.clear();
    if (
      FAILED(
        ID3D12Device1_CreatePipelineLibrary(extended.get(), nullptr, 0, IID_ID3D12PipelineLibrary, library.address())
      )
    )
      library.reset();
  }

  ~Impl() {
    if (dirty && library.get() && !stats.device_removed) {
      auto const size{ID3D12PipelineLibrary_GetSerializedSize(library.get())};
      if (size && size <= shader::PipelineStore::limit) {
        auto bytes = shader::bytecode(size);
        if (SUCCEEDED(ID3D12PipelineLibrary_Serialize(library.get(), bytes.data(), bytes.size()))) store.save(bytes);
      }
    }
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

  auto idle() -> bool {
    if (!check(graphics.wait(graphics.serial)) || !check(copy.wait(copy.serial))) return false;
    last_waited_copy_serial = copy.serial;
    return true;
  }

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
    if (
      (!config.enable_debug_layer
       || FAILED(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_IDXGIFactory4, factory.address())))
      && !check(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))
    )
      return false;
    bool       non_uma{};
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
      stats.luid = std::bit_cast<std::uint64_t>(desc.AdapterLuid);
      // Node zero owns this device. Only on unsupported drivers infer shared memory
      // from the absence of a non-local segment. Unknown budgets use the smaller cache.
      D3D12_FEATURE_DATA_ARCHITECTURE1 arch{};
      D3D12_FEATURE_DATA_ARCHITECTURE  legacy{};
      if (SUCCEEDED(ID3D12Device_CheckFeatureSupport(device.get(), D3D12_FEATURE_ARCHITECTURE1, &arch, sizeof(arch))))
        stats.uma = arch.UMA != 0;
      else if (
        SUCCEEDED(ID3D12Device_CheckFeatureSupport(device.get(), D3D12_FEATURE_ARCHITECTURE, &legacy, sizeof(legacy)))
      )
        stats.uma = legacy.UMA != 0;
      else stats.uma = memory_budget(stats.luid, false).shared == 0;
      non_uma = !stats.uma;
      if (!config.accepts(stats.uma)) {
        device.reset();
        return false;
      }
      stats.adapter_name = text::to_utf8(desc.Description).value_or(std::string{});
      LARGE_INTEGER driver{};
      if (FAILED(IDXGIAdapter1_CheckInterfaceSupport(adapter, IID_IDXGIDevice, &driver))) driver = {};
      adapter_key = std::format(
        "{}-{}-{}-{}-{}-{}", desc.VendorId, desc.DeviceId, desc.SubSysId, desc.Revision, stats.luid, driver.QuadPart
      );
      stats.is_warp = warp;
      return true;
    };
    Com<IDXGIAdapter1> adapter;
    if (!config.prefer_warp) {
      Com<IDXGIFactory6> preferred;
      IDXGIFactory4_QueryInterface(factory.get(), IID_IDXGIFactory6, preferred.address());
      for (unsigned i = 0;; ++i) {
        auto const hr = preferred.get()
                        ? IDXGIFactory6_EnumAdapterByGpuPreference(
                            preferred.get(),
                            i,
                            config.gpu == gpu_preference::integrated ? DXGI_GPU_PREFERENCE_MINIMUM_POWER
                                                                     : DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                            IID_IDXGIAdapter1,
                            adapter.address()
                          )
                        : IDXGIFactory4_EnumAdapters1(factory.get(), i, adapter.put());
        if (FAILED(hr)) break;
        bool const ordered = preferred.get() && config.gpu == gpu_preference::integrated;
        // A non-local memory segment identifies a discrete adapter before device creation.
        if (ordered && config.require_gpu) {
          DXGI_ADAPTER_DESC1 desc{};
          if (
            SUCCEEDED(IDXGIAdapter1_GetDesc1(adapter.get(), &desc))
            && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
            && memory_budget(std::bit_cast<std::uint64_t>(desc.AdapterLuid), false).shared > 0
          )
            break;
        }
        if (create(adapter.get(), false) || (ordered && non_uma)) break;
      }
    }
    if (!device.get() && config.require_gpu) return false;
    if (
      !device.get()
      && (!check(IDXGIFactory4_EnumWarpAdapter(factory.get(), IID_IDXGIAdapter1, adapter.address())) || !create(adapter.get(), true))
    )
      return false;
    if (stats.debug_layer_active) {
      if (!check(ID3D12Device_QueryInterface(device.get(), IID_ID3D12InfoQueue, info.address()))) return false;
      std::vector<D3D12_MESSAGE_SEVERITY> errors{D3D12_MESSAGE_SEVERITY_ERROR, D3D12_MESSAGE_SEVERITY_CORRUPTION};
      D3D12_INFO_QUEUE_FILTER             filter{};
      filter.AllowList.NumSeverities = 2;
      filter.AllowList.pSeverityList = errors.data();
      if (!check(ID3D12InfoQueue_PushStorageFilter(info.get(), &filter))) return false;
    }
    return true;
  }

  auto make_root(Com<ID3D12RootSignature>& output, std::uint64_t& digest, shader::Program const* program = nullptr)
    -> bool {
    D3D12_DESCRIPTOR_RANGE            range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, program ? shader_slots + 1 : 2u, 0, 0, 0};
    std::vector<D3D12_ROOT_PARAMETER> params(program ? 3u : 2u);
    params[0].ParameterType                   = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants                       = {0, 0, scene_words};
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
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers(shader_slots, sampler);
    samplers[1].Filter         = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    samplers[1].ShaderRegister = 1;
    auto& wrap                 = samplers[2];
    wrap.ShaderRegister        = 2;
    wrap.Filter                = D3D12_FILTER_ANISOTROPIC;
    wrap.MaxAnisotropy         = 16;
    wrap.AddressU = wrap.AddressV = wrap.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    for (unsigned i: {3u, 4u}) {
      auto& item          = samplers[i];
      item                = samplers[i - 3];
      item.ShaderRegister = i;
      item.AddressU = item.AddressV = item.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    }
    samplers[5]        = wrap;
    samplers[5].MaxLOD = 0;
    for (unsigned i = 0; i < 6; ++i) samplers[i].ShaderRegister = shader_slots + i;
    if (program) {
      samplers.insert(samplers.begin(), shader_slots, sampler);
      params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
      params[2].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_CBV;
      params[2].Descriptor       = {1, 0};
      constexpr auto address     = [](shader::address_mode mode) {
        if (mode == shader::address_mode::wrap) return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        if (mode == shader::address_mode::mirror) return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
        if (mode == shader::address_mode::border) return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        if (mode == shader::address_mode::mirror_once) return D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE;
        return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
      };
      for (unsigned i = 0; i < shader_slots; ++i) {
        auto const& state     = program->samplers[i];
        auto&       item      = samplers[i];
        item                  = sampler;
        item.ShaderRegister   = i;
        item.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        item.AddressW = item.AddressU = address(state.u);
        item.AddressV                 = address(state.v);
        item.Filter = state.anisotropic
                      ? D3D12_FILTER_ANISOTROPIC
                      : static_cast<D3D12_FILTER>(
                          (state.min_linear ? 16u : 0u) | (state.mag_linear ? 4u : 0u) | (state.mip_linear ? 1u : 0u)
                        );
        item.MaxAnisotropy = state.anisotropic ? 16u : 1u;
        item.BorderColor   = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
        if (!state.mip_enabled) item.MaxLOD = 0;
      }
    }
    D3D12_ROOT_SIGNATURE_DESC description{
      program ? 3u : 2u,
      params.data(),
      program ? shader_slots + 6u : 6u,
      samplers.data(),
      D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
    };
    Com<ID3DBlob> blob;
    if (!check(D3D12SerializeRootSignature(&description, D3D_ROOT_SIGNATURE_VERSION_1, blob.put(), nullptr)))
      return false;
    auto const data = binary(blob.get());
    digest          = blob_hash(data);
    return check(ID3D12Device_CreateRootSignature(
      device.get(), 0, data.pShaderBytecode, data.BytecodeLength, IID_ID3D12RootSignature, output.address()
    ));
  }

  auto warm_effect(
    ShaderHandle                          id,
    pixel_format                          format,
    std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max()
  ) -> bool {
    return prewarm_effect(id, effects[id.index].program, format, [&](PipelineKey key, ShaderBinding const& b) {
      if (deadline != std::chrono::steady_clock::time_point::max() && std::chrono::steady_clock::now() >= deadline)
        return false;
      bool const skin = effects[id.index].program.techniques[b.technique].passes[b.pass].skin;
      if (skin) {
        if (key.kind == stream_kind::sprites) return true;
        key.skin = true;
      }
      return prepare(key, b) || !stats.device_removed;
    });
  }

  auto prewarm_pipelines(pixel_format target_fmt) -> bool {
    if (target_fmt == pixel_format::rgba16_float) {
      for (auto blend: {blend_mode::subtract_rgb, blend_mode::source_minus_dest})
        for (auto kind: {stream_kind::sprites, stream_kind::triangles}) {
          auto key = PipelineKey{kind, blend}.for_target(target_fmt);
          key.path = sampling::solid_or_point_linear;
          if (!prepare(key)) return false;
        }
    }
    if (!prewarm_core(target_fmt, [&](PipelineKey key) { return static_cast<bool>(prepare(key)); })) return false;
    for (unsigned i = 0; i < effects.size(); ++i) {
      ShaderHandle id{i, effects[i].generation};
      if (valid_shader(id) && !warm_effect(id, target_fmt)) return false;
    }
    return static_cast<bool>(prepare(PipelineKey{stream_kind::present}.for_target(target_format(stats.active_hdr))));
  }

  auto pipeline(DeviceConfig const& config) -> bool {
    if (!check(builtin::optimized(config.shader_cache.directory).status) || !make_root(root, root_digest)) return false;
    open_library(config);
    return !prewarm_enabled || prewarm_pipelines(pixel_format::rgba8_unorm);
  }

  auto valid_shader(ShaderHandle h) const -> bool {
    return h.index < effects.size()
        && h.generation == effects[h.index].generation
        && !effects[h.index].retiring
        && effects[h.index].root.get();
  }

  auto prepare(PipelineKey key, ShaderBinding const& binding = {}) -> bool {
    if (static_cast<unsigned>(key.blend) >= blend_count || key.cull > cull_mode::back) return false;
    auto* effect  = binding.shader.generation ? &effects[binding.shader.index] : nullptr;
    auto& cache   = effect ? effect->pipelines : pipelines;
    key.technique = binding.technique;
    key.pass      = binding.pass;
    if (cache.contains(key)) return true;
    constexpr auto                       instance = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
    static constexpr auto                sprites  = std::to_array<D3D12_INPUT_ELEMENT_DESC>({
      {"POSITION", 0,    DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, instance, 1},
      {"TEXCOORD", 0,       DXGI_FORMAT_R32G32_FLOAT, 0, 12, instance, 1},
      {"TEXCOORD", 1,    DXGI_FORMAT_R32G32B32_FLOAT, 0, 20, instance, 1},
      {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, instance, 1},
      {   "COLOR", 0,     DXGI_FORMAT_B8G8R8A8_UNORM, 0, 48, instance, 1},
      {"TEXCOORD", 3,            DXGI_FORMAT_R8_UINT, 0, 52, instance, 1},
      {   "COLOR", 1,     DXGI_FORMAT_B8G8R8A8_UNORM, 0, 56, instance, 1}
    });
    constexpr auto                       vertex   = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
    static constexpr auto                mesh     = std::to_array<D3D12_INPUT_ELEMENT_DESC>({
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, vertex, 0},
      {"TEXCOORD", 0,    DXGI_FORMAT_R32G32_FLOAT, 0, 24, vertex, 0},
      {   "COLOR", 0,  DXGI_FORMAT_B8G8R8A8_UNORM, 0, 32, vertex, 0}
    });
    static constexpr auto                layout   = std::to_array<D3D12_INPUT_ELEMENT_DESC>({
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0,    DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {   "COLOR", 0,  DXGI_FORMAT_B8G8R8A8_UNORM, 0, 20, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}
    });
    constexpr D3D12_DEPTH_STENCILOP_DESC face{
      D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS
    };
    constexpr auto off           = blend_state(blend_mode::opaque);
    auto const&    code          = builtin::optimized();
    auto const     vertex_shader = code.vertices[static_cast<unsigned>(key.kind)];
    auto const     pixel_shader  = key.skin                         ? code.skin
                                 : key.kind == stream_kind::present ? code.present
                                                                    : code.select(std::to_underlying(key.path));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{
      .pRootSignature = effect ? effect->root.get() : root.get(),
      .VS             = {vertex_shader.data(), vertex_shader.size()},
      .PS             = {pixel_shader.data(), pixel_shader.size()},
      .DS             = {},
      .HS             = {},
      .GS             = {},
      .StreamOutput   = {},
      .BlendState     = {false, false, {off, off, off, off, off, off, off, off}},
      .SampleMask     = std::numeric_limits<unsigned>::max(),
      .RasterizerState =
        {D3D12_FILL_MODE_SOLID,
                         D3D12_CULL_MODE_NONE, false,
                         0, 0,
                         0, true,
                         false, false,
                         0, D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF},
      .DepthStencilState = {false, D3D12_DEPTH_WRITE_MASK_ZERO, D3D12_COMPARISON_FUNC_ALWAYS, false, 0, 0, face, face},
      .InputLayout       = {layout.data(), 3},
      .IBStripCutValue   = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED,
      .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
      .NumRenderTargets      = 1,
      .RTVFormats            = {dx_format(key.format)},
      .DSVFormat             = DXGI_FORMAT_UNKNOWN,
      .SampleDesc            = {1, 0},
      .NodeMask              = 0,
      .CachedPSO             = {},
      .Flags                 = D3D12_PIPELINE_STATE_FLAG_NONE
    };
    if (key.kind == stream_kind::sprites) desc.InputLayout = {sprites.data(), 7};
    static constexpr auto skin_layout = std::to_array<D3D12_INPUT_ELEMENT_DESC>({
      {    "POSITION", 0,    DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, vertex, 0},
      { "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, vertex, 0},
      {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 28, vertex, 0},
      {      "NORMAL", 0,    DXGI_FORMAT_R32G32B32_FLOAT, 0, 44, vertex, 0},
      {    "TEXCOORD", 0,       DXGI_FORMAT_R32G32_FLOAT, 0, 56, vertex, 0}
    });
    if (key.skin) desc.InputLayout = {skin_layout.data(), 5};
    if (key.primitive == topology::triangle_strip) desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    if (key.primitive == topology::lines) desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
    if (key.primitive == topology::points) desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    if (key.kind == stream_kind::mesh) desc.InputLayout = {mesh.data(), 3};
    if (key.kind == stream_kind::present) desc.InputLayout = {};
    desc.BlendState.RenderTarget[0] = blend_state(key.blend, key.profile, key.fused);
    desc.SampleDesc.Count           = key.samples;
    if (key.wireframe) desc.RasterizerState.FillMode = D3D12_FILL_MODE_WIREFRAME;
    desc.RasterizerState.DepthClipEnable   = key.depth_clip();
    desc.RasterizerState.MultisampleEnable = key.samples > 1;
    constexpr auto modes =
      std::to_array<D3D12_CULL_MODE>({D3D12_CULL_MODE_NONE, D3D12_CULL_MODE_FRONT, D3D12_CULL_MODE_BACK});
    desc.RasterizerState.CullMode = modes[static_cast<unsigned>(key.cull)];
    if (key.test || key.write) {
      desc.DSVFormat                        = depth_format;
      desc.DepthStencilState.DepthEnable    = true;
      desc.DepthStencilState.DepthWriteMask = key.write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
      desc.DepthStencilState.DepthFunc = key.test ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_ALWAYS;
    }
    if (effect) {
      auto const& pass = effect->program.techniques[key.technique].passes[key.pass];
      if (!pass.vertex.empty()) desc.VS = {pass.vertex.data(), pass.vertex.size()};
      if (!pass.pixel.empty()) desc.PS = {pass.pixel.data(), pass.pixel.size()};
    }
    Com<ID3D12PipelineState> state;
    std::wstring             name;
    if (library.get()) {
      auto const fields = std::to_array<unsigned>(
        {static_cast<unsigned>(key.kind),
         static_cast<unsigned>(key.blend),
         key.samples,
         key.test,
         key.write,
         static_cast<unsigned>(key.cull),
         static_cast<unsigned>(key.primitive),
         key.skin,
         static_cast<unsigned>(key.profile),
         key.projected,
         key.wireframe,
         static_cast<unsigned>(key.format),
         static_cast<unsigned>(key.path),
         key.fused}
      );
      name = std::format(
        L"{:x}-{:x}-{:x}-{:x}",
        effect ? effect->signature : root_digest,
        blob_hash(desc.VS),
        blob_hash(desc.PS),
        shader::PipelineStore::hash(std::as_bytes(std::span{fields}))
      );
      if (
        SUCCEEDED(ID3D12PipelineLibrary_LoadGraphicsPipeline(
          library.get(), name.c_str(), &desc, IID_ID3D12PipelineState, state.address()
        ))
      )
        ++stats.pipeline_hits;
    }
    if (!state.get()) {
      if (!check(
            ID3D12Device_CreateGraphicsPipelineState(device.get(), &desc, IID_ID3D12PipelineState, state.address())
          ))
        return false;
      if (library.get() && SUCCEEDED(ID3D12PipelineLibrary_StorePipeline(library.get(), name.c_str(), state.get())))
        dirty = true;
    }
    cache.emplace(key, std::move(state));
    ++stats.pipelines_created;
    return true;
  }

  auto swap_flags() const -> unsigned {
    return static_cast<unsigned>(DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)
         | (tearing ? static_cast<unsigned>(DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) : 0u);
  }

  auto acquire(Extent size) -> bool {
    for (unsigned i = 0; i < back_count; ++i) {
      auto& b  = buffers[i];
      b.format = target_format(stats.active_hdr);
      b.width  = size.width;
      b.height = size.height;
      b.state  = D3D12_RESOURCE_STATE_PRESENT;
      if (!check(IDXGISwapChain3_GetBuffer(swap.get(), i, IID_ID3D12Resource, b.resource.address()))) return false;
      ID3D12Device_CreateRenderTargetView(device.get(), b.resource.get(), nullptr, rtv.cpu(capacity + i));
    }
    return true;
  }

  auto window(DeviceConfig const& config) -> bool {
    Com<IDXGIFactory5> features;
    BOOL               supported{};
    vsync_off = config.allow_tearing;
    tearing   = vsync_off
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
    auto const           create_chain = [&] {
      return IDXGIFactory4_CreateSwapChainForHwnd(
        factory.get(),
        reinterpret_cast<IUnknown*>(graphics.queue.get()),
        static_cast<HWND>(platform::native_window_handle(config.window)),
        &desc,
        nullptr,
        nullptr,
        chain.put()
      );
    };
    auto hr = create_chain();
    // Some remote/window drivers advertise tearing but reject it for this HWND.
    if (FAILED(hr) && tearing) {
      tearing    = false;
      desc.Flags = swap_flags();
      hr         = create_chain();
    }
    if (
      !check(hr)
      || !check(IDXGISwapChain1_QueryInterface(chain.get(), IID_IDXGISwapChain3, swap.address()))
      || !check(IDXGISwapChain3_SetMaximumFrameLatency(swap.get(), 1))
    )
      return false;
    target_window = config.window;
    requested_hdr = config.hdr;
    if (
      requested_hdr != hdr_mode::off
      && !check(configure_swap(
        swap.get(), requested_hdr, target_window, back_count, config.width, config.height, swap_flags(), stats
      ))
    )
      return false;
    latency = IDXGISwapChain3_GetFrameLatencyWaitableObject(swap.get());
    return latency && acquire({config.width, config.height});
  }

  auto setup(DeviceConfig const& config) -> bool {
    defer_effects   = config.defer_effects;
    prewarm_enabled = config.prewarm;
    if (
      !select(config)
      || !check(graphics.create(device.get(), D3D12_COMMAND_LIST_TYPE_DIRECT))
      || !check(copy.create(device.get(), D3D12_COMMAND_LIST_TYPE_COPY))
      || !check(srv.create(device.get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, capacity + 1))
      || !check(rtv.create(device.get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, capacity + back_count))
      || !check(dsv.create(device.get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, capacity))
      || !check(visible.create(
        device.get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, capacity * ring_size * (shader_slots + 1), true
      ))
      || !pipeline(config)
    )
      return false;
    D3D12_SHADER_RESOURCE_VIEW_DESC null_view{};
    null_view.Format                  = color_format;
    null_view.ViewDimension           = D3D12_SRV_DIMENSION_TEXTURE2D;
    null_view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    null_view.Texture2D.MipLevels     = 1;
    ID3D12Device_CreateShaderResourceView(device.get(), nullptr, &null_view, srv.cpu(capacity));
    requested_hdr = config.hdr;
    if (config.window && !window(config)) return false;
    return !prewarm_enabled || requested_hdr == hdr_mode::off || prewarm_pipelines(pixel_format::rgba16_float);
  }

  auto place(Surface& s, DXGI_FORMAT format) -> bool {
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension        = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width            = s.width;
    desc.Height           = s.height;
    desc.MipLevels        = static_cast<UINT16>(s.levels);
    desc.DepthOrArraySize = 1;
    desc.Format           = format;
    desc.SampleDesc.Count = s.samples;
    if (s.target)
      desc.Flags =
        format == depth_format ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (s.samples > 1) {
      D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS query{
        format, s.samples, D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE, 0
      };
      if (
        !check(ID3D12Device_CheckFeatureSupport(
          device.get(), D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &query, sizeof(query)
        ))
        || !query.NumQualityLevels
      )
        return false;
    }
    auto const alloc = ID3D12Device_GetResourceAllocationInfo(device.get(), 0, 1, &desc);
    if (alloc.SizeInBytes == std::numeric_limits<std::uint64_t>::max() || !alloc.Alignment) return check(E_INVALIDARG);
    auto const fallback  = s.samples > 1 ? std::uint64_t{D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT} : tile;
    auto const alignment = std::ranges::max(fallback, alloc.Alignment);
    s.tiles              = (alloc.SizeInBytes + alignment - 1) / alignment;
    for (s.page = 0; s.page < pages.size(); ++s.page) {
      auto const& page = pages[s.page];
      if (!page.heap.get() || page.target != s.target || page.alignment != alignment) continue;
      s.offset = page.find(s.tiles);
      if (s.offset < page.used.size()) break;
    }
    if (s.page == pages.size()) {
      Page page;
      page.target    = s.target;
      page.alignment = alignment;
      page.used.resize(std::ranges::max(static_cast<std::size_t>(16uz * 1024 * 1024 / alignment), s.tiles));
      D3D12_HEAP_DESC heap{
        page.used.size() * alignment,
        {D3D12_HEAP_TYPE_DEFAULT, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1},
        alignment,
        s.target ? D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES : D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES
      };
      if (!check(ID3D12Device_CreateHeap(device.get(), &heap, IID_ID3D12Heap, page.heap.address()))) return false;
      s.offset        = 0;
      auto empty_slot = std::ranges::find_if(pages, [](auto const& p) { return !p.heap.get(); });
      if (empty_slot != pages.end()) {
        s.page      = static_cast<std::size_t>(empty_slot - pages.begin());
        *empty_slot = std::move(page);
      } else {
        pages.push_back(std::move(page));
      }
    }
    auto& page = pages[s.page];
    if (!check(ID3D12Device_CreatePlacedResource(
          device.get(),
          page.heap.get(),
          s.offset * alignment,
          &desc,
          D3D12_RESOURCE_STATE_COMMON,
          nullptr,
          IID_ID3D12Resource,
          s.resource.address()
        )))
      return false;
    std::ranges::fill_n(page.used.data() + s.offset, static_cast<std::ptrdiff_t>(s.tiles), 1);
    flush_heaps = false;
    if (page.trim_after != 0) {
      page.trim_after = {};
      --pending_heaps;
    }
    page.live_tiles += s.tiles;
    return true;
  }

  auto spare_count(bool target) const -> std::size_t {
    return static_cast<std::size_t>(std::ranges::count_if(pages, [target](auto const& p) {
      return p.heap.get() && !p.live_tiles && p.target == target;
    }));
  }

  auto cooling(Page const& page) const -> bool { return !flush_heaps && graphics.serial < page.trim_after; }

  auto free_range(Surface& s) -> void {
    if (!s.resource.get()) return;
    s.resource.reset();
    auto& page = pages[s.page];
    std::ranges::fill_n(page.used.data() + s.offset, static_cast<std::ptrdiff_t>(s.tiles), 0);
    page.live_tiles -= s.tiles;
    if (page.live_tiles == 0) {
      auto const spares = spare_count(page.target);
      if (spares > 1) {
        // A COPY burst can need the same page again on the next frame.
        // Never destroy a heap in the step that returns its last texture.
        page.trim_after = graphics.serial + graphics.ring.size();
        ++pending_heaps;
      }
    }
  }

  auto trim_one() -> bool {
    if (!pending_heaps) return false;
    for (auto& page: pages) {
      if (!page.trim_after || cooling(page)) continue;
      page.trim_after = 0;
      if (spare_count(page.target) > 1) page = Page{};
      --pending_heaps;
      return true;
    }
    return false;
  }

  auto release(unsigned index) -> void {
    auto& s = surfaces[index];
    if (s.depth) free_range(*s.depth);
    if (s.multisample) free_range(*s.multisample);
    s.depth.reset();
    s.multisample.reset();
    free_range(s);
    s.retiring = false;
    if (++s.generation == 0) ++s.generation;
  }

  auto allocate(unsigned width, unsigned height, DXGI_FORMAT format, bool target, unsigned levels = 1)
    -> result<TextureHandle> {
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
    s.levels           = levels;
    s.state            = D3D12_RESOURCE_STATE_COMMON;
    s.needs_activation = true;
    if (!place(s, format)) return unavailable;
    ID3D12Device_CreateShaderResourceView(device.get(), s.resource.get(), nullptr, srv.cpu(index));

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

  auto valid_mesh(MeshHandle h) const -> bool {
    return h.index < meshes.size()
        && meshes[h.index].resource.get()
        && !meshes[h.index].retiring
        && meshes[h.index].generation == h.generation;
  }

  auto ready() const -> bool {
    return !retired.empty() && graphics.complete(retired.front().graphics) && copy.complete(retired.front().copy);
  }

  auto destination(RenderTargetHandle handle) -> Surface* {
    if (handle != RenderTargetHandle{}) return find(handle);
    if (!swap.get()) return nullptr;
    auto& b = buffers[IDXGISwapChain3_GetCurrentBackBufferIndex(swap.get())];
    return b.resource.get() ? &b : nullptr;
  }

  struct Cursor {
    std::size_t              offset;
    unsigned                 descriptor;
    Surface const*           active{};
    ID3D12RootSignature*     signature{};
    ID3D12PipelineState*     pipeline{};
    Effect const*            effect{};
    TextureHandle            texture{}, snapshot{};
    PipelineKey              key{};
    Constants                constants{};
    D3D12_PRIMITIVE_TOPOLOGY topology{D3D_PRIMITIVE_TOPOLOGY_UNDEFINED};
  };

  auto set_topology(Cursor& cursor, ID3D12GraphicsCommandList* list, D3D12_PRIMITIVE_TOPOLOGY next) -> void {
    if (cursor.topology == next) return;
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(list, next);
    cursor.topology = next;
  }

  auto
  bind(Cursor& cursor, PipelineKey key, TextureHandle texture, Constants& values, ShaderBinding const& binding = {})
    -> void {
    bind_atlas(values, key, sampled_texture(binding, texture, 0), surfaces);
    auto&      slot       = graphics.current();
    auto*      list       = slot.commands.get();
    auto*      effect     = binding.shader.generation ? &effects[binding.shader.index] : nullptr;
    auto const descriptor = cursor.descriptor;
    // This cursor belongs to one command list. Even on a descriptor hit the
    // texture can have changed usage in the preceding render pass.
    auto*      signature  = effect ? effect->root.get() : root.get();
    bool const changed    = signature != cursor.signature;
    if (changed) {
      ID3D12GraphicsCommandList_SetGraphicsRootSignature(list, signature);
      cursor.signature = signature;
    }
    auto const first  = sampled_texture(binding, texture, 0);
    auto       second = values.hdr_balance[3] > 0 && key.kind != stream_kind::present ? backdrop : TextureHandle{};
    bool const update = changed || effect || cursor.texture != first || cursor.snapshot != second;
    cursor.snapshot   = second;
    bool const custom = effect && !effect->program.techniques[binding.technique].passes[binding.pass].pixel.empty();
    for (unsigned i = 0; i < (effect ? shader_slots + 1 : 2u); ++i) {
      auto const t = i == shader_slots                      ? second
                   : i == 1 && !custom && second.generation ? second
                                                            : sampled_texture(binding, texture, i);
      ::engine::diag::invariant(!t.generation || &surfaces[t.index] != cursor.active);
      if (t.generation)
        surfaces[t.index].transition(
          list, effect ? D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
        );
      if (!update) continue;
      ID3D12Device_CopyDescriptorsSimple(
        device.get(),
        1,
        visible.cpu(cursor.descriptor++),
        srv.cpu(t.generation ? t.index : capacity),
        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV
      );
    }
    if (effect) {
      key.technique = binding.technique;
      key.pass      = binding.pass;
      if (!binding.cbuffer_bytes.empty()) {
        cursor.offset = (cursor.offset + 255) & ~std::size_t{255};
        std::ranges::copy(binding.cbuffer_bytes, slot.mapped + cursor.offset);
        ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(
          list, 2, ID3D12Resource_GetGPUVirtualAddress(slot.upload.get()) + cursor.offset
        );
        cursor.offset += (binding.cbuffer_bytes.size() + 255) & ~std::size_t{255};
      }
    }
    if (update) {
      ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(list, 1, visible.gpu(descriptor));
      cursor.texture = first;
    }
    if (
      changed
      || std::bit_cast<std::array<unsigned, scene_words>>(values)
           != std::bit_cast<std::array<unsigned, scene_words>>(cursor.constants)
    ) {
      ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(list, 0, scene_words, &values, 0);
      cursor.constants = values;
    }
    if (changed || cursor.effect != effect || cursor.key != key) {
      auto& cache = effect ? effect->pipelines : pipelines;
      auto* next  = cache.at(key).get();
      if (cursor.pipeline != next) ID3D12GraphicsCommandList_SetPipelineState(list, next);
      cursor.pipeline = next;
      cursor.key      = key;
      cursor.effect   = effect;
    }
  }

  auto upload(Cursor& cursor, auto const& items) -> void {
    auto&          slot   = graphics.current();
    constexpr auto stride = sizeof(items.front());
    auto const     bytes  = items.size() * stride;
    std::ranges::copy(std::as_bytes(std::span(items)), slot.mapped + cursor.offset);
    D3D12_VERTEX_BUFFER_VIEW vertices{
      ID3D12Resource_GetGPUVirtualAddress(slot.upload.get()) + cursor.offset, static_cast<unsigned>(bytes), stride
    };
    ID3D12GraphicsCommandList_IASetVertexBuffers(slot.commands.get(), 0, 1, &vertices);
    cursor.offset += bytes;
  }

  auto begin_target(RenderTargetHandle handle, ClearTarget clear, D3D12_RECT const* area = nullptr)
    -> D3D12_CPU_DESCRIPTOR_HANDLE {
    auto*      list   = graphics.current().commands.get();
    auto&      target = destination(handle)->output();
    auto const index =
      handle.generation ? handle.index : capacity + IDXGISwapChain3_GetCurrentBackBufferIndex(swap.get());
    auto const view = rtv.cpu(index);
    target.transition(list, D3D12_RESOURCE_STATE_RENDER_TARGET);
    ID3D12GraphicsCommandList_OMSetRenderTargets(list, 1, &view, false, nullptr);
    if (clear.enabled) {
      auto const c = clear.color;
      clear_color  = {c.r, c.g, c.b, c.a};
      ID3D12GraphicsCommandList_ClearRenderTargetView(list, view, clear_color.data(), area ? 1u : 0u, area);
    }

    return view;
  }

  auto end_target(RenderTargetHandle handle) -> void {
    auto* list   = graphics.current().commands.get();
    auto& target = *destination(handle);
    if (handle.generation) target.finish(list);
    else target.transition(list, D3D12_RESOURCE_STATE_PRESENT);
  }

  TextureHandle backdrop{};

  auto record(RenderPass const& pass, Cursor& cursor) -> void {
    auto* list   = graphics.current().commands.get();
    auto& target = *destination(pass.target);
    backdrop     = pass.backdrop;
    if (pass.copy_source.generation) {
      auto& source = *destination(pass.copy_source);
      source.transition(list, D3D12_RESOURCE_STATE_COPY_SOURCE);
      target.transition(list, D3D12_RESOURCE_STATE_COPY_DEST);
      ID3D12GraphicsCommandList_CopyResource(list, target.resource.get(), source.resource.get());
      return;
    }
    cursor.active            = &target;
    auto const       samples = target.output().samples;
    auto const&      r       = pass.clear_rect;
    bool const       partial = r.right > r.left && r.bottom > r.top;
    auto const       clamped = clamp_region(r, {target.width, target.height});
    D3D12_RECT const region{clamped.left, clamped.top, clamped.right, clamped.bottom};
    bool const       empty_clear = partial && (clamped.right <= clamped.left || clamped.bottom <= clamped.top);
    auto const*      area        = partial && !empty_clear ? &region : nullptr;
    auto             clear       = pass.clear;
    if (empty_clear) clear.enabled = false;
    auto const     view = begin_target(pass.target, clear, area);
    auto const&    rect = pass.viewport;
    D3D12_VIEWPORT vp{0, 0, static_cast<float>(target.width), static_cast<float>(target.height), 0, 1};
    if (rect.right > rect.left && rect.bottom > rect.top) {
      vp = {
        static_cast<float>(rect.left),
        static_cast<float>(rect.top),
        static_cast<float>(rect.right - rect.left),
        static_cast<float>(rect.bottom - rect.top),
        0,
        1
      };
    }
    auto const       pass_clip{pass_scissor(pass.viewport, {target.width, target.height})};
    D3D12_RECT const clip_rect{pass_clip.left, pass_clip.top, pass_clip.right, pass_clip.bottom};
    ID3D12GraphicsCommandList_RSSetViewports(list, 1, &vp);
    ID3D12GraphicsCommandList_RSSetScissorRects(list, 1, &clip_rect);

    auto const depth = dsv.cpu(pass.target.index);
    if (target.depth) {
      target.depth->transition(list, D3D12_RESOURCE_STATE_DEPTH_WRITE);
      if (pass.clear_depth.enabled && !empty_clear)
        ID3D12GraphicsCommandList_ClearDepthStencilView(
          list, depth, D3D12_CLEAR_FLAG_DEPTH, pass.clear_depth.depth, 0, area ? 1u : 0u, area
        );
    }
    bool has_depth    = false;
    auto attach_depth = [&](bool enabled) {
      if (has_depth == enabled) return;
      ID3D12GraphicsCommandList_OMSetRenderTargets(list, 1, &view, false, enabled ? &depth : nullptr);
      has_depth = enabled;
    };
    auto active_clip = pass_clip;
    auto set_clip    = [&](Region desired) {
      if (desired == active_clip) return;
      active_clip = desired;
      D3D12_RECT const scissor{desired.left, desired.top, desired.right, desired.bottom};
      ID3D12GraphicsCommandList_RSSetScissorRects(list, 1, &scissor);
    };
    SubtractionRun run;
    auto           clamp_before = [&](blend_mode next) {
      if (target.format != pixel_format::rgba16_float || !run.finish_before(next)) return;
      active_clip = pass_clip;  // The full-surface clamp restores the pass scissor.
      Constants zero{};
      zero.pixel_scale[3] = -1;
      attach_depth(false);
      D3D12_VIEWPORT const full{0, 0, static_cast<float>(target.width), static_cast<float>(target.height), 0, 1};
      D3D12_RECT           clip{0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height)};
      ID3D12GraphicsCommandList_RSSetViewports(list, 1, &full);
      ID3D12GraphicsCommandList_RSSetScissorRects(list, 1, &clip);
      bind(cursor, floor_key(samples), {}, zero);
      set_topology(cursor, list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      ID3D12GraphicsCommandList_DrawInstanced(list, 6, 1, 0, 0);
      if (rect.right > rect.left && rect.bottom > rect.top) {
        auto c = clamp_region(rect, {target.width, target.height});
        clip   = {c.left, c.top, c.right, c.bottom};
        ID3D12GraphicsCommandList_RSSetViewports(list, 1, &vp);
        ID3D12GraphicsCommandList_RSSetScissorRects(list, 1, &clip);
      }
    };
    for (auto const& draw: pass.meshes) {
      clamp_before(draw.blend);
      auto const& mesh = meshes[draw.mesh.index];
      attach_depth(draw.depth_test || draw.depth_write);
      Constants values{pass.camera.projection, math::mul(draw.world, pass.camera.view)};
      set_draw_light(values, pass, target.format, draw.blend);
      values.control = {
        draw.texture.generation != 0,
        static_cast<unsigned>(draw.sampler),
        texture_alpha(draw.blend, draw.profile),
        draw.blend == blend_mode::premultiplied_alpha
      };
      if (draw.fog_enable && pass.fog.enabled) {
        values.fog     = pass.fog.color;
        values.options = pass.fog.options();
      }
      bind(cursor, mesh_key(draw, samples).for_target(target.format), draw.texture, values);
      set_topology(cursor, list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      ID3D12GraphicsCommandList_IASetVertexBuffers(list, 0, 1, &mesh.vertices);
      ID3D12GraphicsCommandList_IASetIndexBuffer(list, &mesh.indices);
      ID3D12GraphicsCommandList_DrawIndexedInstanced(list, mesh.indices.SizeInBytes / 4, 1, 0, 0, 0);
      ++stats.mesh_draws;
    }
    auto const projection = math::ortho_off_center_lh(
      0,
      pass.logical_width > 0 ? pass.logical_width : static_cast<float>(target.width),
      pass.logical_height > 0 ? pass.logical_height : static_cast<float>(target.height),
      0,
      0,
      1
    );
    VertexBinding binding;
    for (auto const& draw: pass.draws) {
      auto const desired = draw_scissor(pass_clip, draw.scissor);
      if (!nonempty(desired)) continue;
      clamp_before(draw.blend);
      set_clip(desired);
      bool const reuse = binding.reuse(draw);
      attach_depth(draw.depth_test || draw.depth_write);
      // At near = 0, z and w are identical. Force exact far depth so that
      // clipping different triangles cannot turn a tie into a failed LEQUAL.
      bool const far_plane =
        draw.projected
        && !draw.shader.shader.generation
        && (draw.depth_test || draw.depth_write)
        && std::ranges::all_of(draw.camera.projection.m, [](auto const& row) { return row[2] == row[3]; });
      if (far_plane) {
        auto fixed     = vp;
        fixed.MinDepth = 1;
        ID3D12GraphicsCommandList_RSSetViewports(list, 1, &fixed);
      }
      Constants values{draw.projected ? draw.camera.projection : projection, draw.camera.view};
      set_draw_light(values, pass, target.format, draw.blend, draw.pre_encoded);
      values.pixel_scale = logical_pixel_scale(pass, vp.Width, vp.Height);
      values.hdr_params  = vertex_bounds(draw);
      values.control     = {
        draw.glyph ? 2u : static_cast<unsigned>(draw.texture.generation != 0),
        static_cast<unsigned>(draw.sampler),
        texture_alpha(draw.blend, draw.profile, draw.scope),
        draw.blend == blend_mode::premultiplied_alpha ? 1u : 0u
      };
      if (draw.projected && draw.fog.enabled) {
        values.fog     = draw.fog.color;
        values.options = draw.fog.options();
      }
      if (draw.alpha_threshold >= 0) {
        values.options[2]  = draw.alpha_threshold;
        values.control[3] |= static_cast<unsigned>(draw.comparison) << 1u;
      }
      bind(cursor, draw_key(draw, samples).for_target(target.format), draw.texture, values, draw.shader);
      if (!draw.instances.empty()) {
        set_topology(cursor, list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        upload(cursor, draw.instances);
        ID3D12GraphicsCommandList_DrawInstanced(list, 6, static_cast<unsigned>(draw.instances.size()), 0, 0);
        ++stats.sprite_draws;
        stats.sprite_instances += draw.instances.size();
        continue;
      }
      if (!draw.skin.empty()) upload(cursor, draw.skin);
      else if (!reuse) upload(cursor, draw.stream());
      auto const type = draw.primitive == topology::triangles      ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST
                      : draw.primitive == topology::triangle_strip ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP
                      : draw.primitive == topology::points         ? D3D_PRIMITIVE_TOPOLOGY_POINTLIST
                                                                   : D3D_PRIMITIVE_TOPOLOGY_LINELIST;
      set_topology(cursor, list, type);
      if (!draw.indices.empty()) {
        auto&      slot  = graphics.current();
        auto const bytes = std::as_bytes(draw.indices);
        std::ranges::copy(bytes, slot.mapped + cursor.offset);
        D3D12_INDEX_BUFFER_VIEW const indices{
          ID3D12Resource_GetGPUVirtualAddress(slot.upload.get()) + cursor.offset,
          static_cast<unsigned>(bytes.size()),
          DXGI_FORMAT_R16_UINT
        };
        cursor.offset += (bytes.size() + 3) & ~std::size_t{3};
        ID3D12GraphicsCommandList_IASetIndexBuffer(list, &indices);
        ID3D12GraphicsCommandList_DrawIndexedInstanced(
          list, static_cast<unsigned>(draw.indices.size()), 1, 0, draw.base_vertex, 0
        );
      } else
        ID3D12GraphicsCommandList_DrawInstanced(
          list, static_cast<unsigned>(draw.skin.empty() ? draw.stream().size() : draw.skin.size()), 1, 0, 0
        );
      if (far_plane) ID3D12GraphicsCommandList_RSSetViewports(list, 1, &vp);
    }
    set_clip(pass_clip);
    attach_depth(false);
    for (auto const& draw: pass.sprites) {
      clamp_before(draw.blend);
      Constants values{projection};
      set_draw_light(values, pass, target.format, draw.blend);
      values.pixel_scale = logical_pixel_scale(pass, vp.Width, vp.Height);
      values.control     = {
        0,
        static_cast<unsigned>(draw.sampler),
        texture_alpha(draw.blend, draw.profile, draw.scope),
        draw.blend == blend_mode::premultiplied_alpha
      };
      if (draw.alpha_threshold >= 0) {
        values.options[2]  = draw.alpha_threshold;
        values.control[3] |= static_cast<unsigned>(draw.comparison) << 1u;
      }
      bind(cursor, sprite_key(draw, samples).for_target(target.format), draw.texture, values, draw.shader);
      set_topology(cursor, list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      upload(cursor, draw.instances);
      ID3D12GraphicsCommandList_DrawInstanced(list, 6, static_cast<unsigned>(draw.instances.size()), 0, 0);
      ++stats.sprite_draws;
      stats.sprite_instances += draw.instances.size();
    }
    clamp_before(blend_mode::opaque);
    backdrop = {};
    end_target(pass.target);
  }

  auto record(PresentPass const& pass, Cursor& cursor) -> void {
    auto& source  = *find(pass.source);
    auto& target  = *destination(pass.destination);
    cursor.active = &target;
    begin_target(
      pass.destination,
      {
        {0, 0, 0, 1}
    }
    );
    auto const           w = static_cast<float>(source.width), h = static_cast<float>(source.height);
    auto const           dw = static_cast<float>(target.width), dh = static_cast<float>(target.height);
    Constants            values;
    auto const           rect = present_viewport(pass.config, w, h, dw, dh, values);
    D3D12_VIEWPORT const viewport{rect.x, rect.y, rect.width, rect.height, 0.f, 1.f};
    auto*                list = graphics.current().commands.get();
    ID3D12GraphicsCommandList_RSSetViewports(list, 1, &viewport);
    D3D12_RECT const full_rect{0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height)};
    ID3D12GraphicsCommandList_RSSetScissorRects(list, 1, &full_rect);
    set_hdr(values, pass.config, target.format, stats.display_hdr);
    bind(
      cursor,
      PipelineKey{stream_kind::present, blend_mode::opaque, target.output().samples}.for_target(target.format),
      {pass.source.index, pass.source.generation},
      values
    );
    set_topology(cursor, list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12GraphicsCommandList_DrawInstanced(list, 6, 1, 0, 0);
    end_target(pass.destination);
  }
};

D3d12Backend::D3d12Backend()                                           = default;
D3d12Backend::~D3d12Backend()                                          = default;
D3d12Backend::D3d12Backend(D3d12Backend&&) noexcept                    = default;
auto D3d12Backend::operator=(D3d12Backend&&) noexcept -> D3d12Backend& = default;

auto D3d12Backend::initialize(DeviceConfig const& config) -> status {
  if (config.window && (!config.width || !config.height)) return bad_argument;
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
    !d.check(
      configure_swap(d.swap.get(), d.requested_hdr, d.target_window, back_count, width, height, d.swap_flags(), d.stats)
    )
    || !d.acquire({width, height})
    || (d.prewarm_enabled && d.stats.active_hdr != hdr_output::sdr && !d.prewarm_pipelines(pixel_format::rgba16_float))
  )
    return unavailable;
  return {};
}

auto D3d12Backend::create_texture(
  std::uint32_t              width,
  std::uint32_t              height,
  pixel_format               format,
  std::span<std::byte const> rgba,
  TextureDesc                desc
) -> result<TextureHandle> {
  TextureUpload const item{width, height, format, rgba, desc};
  auto                handles = create_textures({&item, 1});
  if (!handles) return std::unexpected(handles.error());
  return handles->front();
}

namespace {
constexpr auto sampled_format(pixel_format format) noexcept -> DXGI_FORMAT {
  switch (format) {
  case pixel_format::rgba8_unorm  : return DXGI_FORMAT_R8G8B8A8_UNORM;
  case pixel_format::bgra8_unorm  : return DXGI_FORMAT_B8G8R8A8_UNORM;
  case pixel_format::r8_unorm     : return DXGI_FORMAT_R8_UNORM;
  case pixel_format::rgba16_float : return DXGI_FORMAT_R16G16B16A16_FLOAT;
  case pixel_format::bc1          : return DXGI_FORMAT_BC1_UNORM;
  case pixel_format::bc1_srgb     : return DXGI_FORMAT_BC1_UNORM_SRGB;
  case pixel_format::bc2          : return DXGI_FORMAT_BC2_UNORM;
  case pixel_format::bc2_srgb     : return DXGI_FORMAT_BC2_UNORM_SRGB;
  case pixel_format::bc3          : return DXGI_FORMAT_BC3_UNORM;
  case pixel_format::bc3_srgb     : return DXGI_FORMAT_BC3_UNORM_SRGB;
  case pixel_format::bc4          : return DXGI_FORMAT_BC4_UNORM;
  case pixel_format::bc5          : return DXGI_FORMAT_BC5_UNORM;
  case pixel_format::bc6h_unsigned: return DXGI_FORMAT_BC6H_UF16;
  case pixel_format::bc6h_signed  : return DXGI_FORMAT_BC6H_SF16;
  case pixel_format::bc7          : return DXGI_FORMAT_BC7_UNORM;
  case pixel_format::bc7_srgb     : return DXGI_FORMAT_BC7_UNORM_SRGB;
  default                         : return {};
  }
}
}  // namespace

auto D3d12Backend::supports_texture(pixel_format format) const -> bool {
  auto const native = sampled_format(format);
  if (!impl_ || !impl_->initialized || !native) return false;
  D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
  support.Format = native;
  return SUCCEEDED(ID3D12Device_CheckFeatureSupport(
           impl_->device.get(), D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support)
         ))
      && (support.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D)
      && (support.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE);
}

auto D3d12Backend::create_textures(std::span<TextureUpload const> uploads) -> result<std::vector<TextureHandle>> {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto& d = *impl_;

  struct Copy {
    std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, 15> layouts{};
    UINT64                                             bytes{};
  };

  std::vector<TextureHandle> handles;
  handles.reserve(uploads.size());
  std::vector<Copy> entries(uploads.size());
  auto const        prepare = [&](TextureUpload const& item, Copy& entry) -> status {
    auto const& [width, height, format, rgba, desc] = item;
    auto const native                               = sampled_format(format);
    if (!native || ((compressed(format) || format == pixel_format::rgba16_float) && !supports_texture(format)))
      return std::unexpected(error::unsupported_format);
    if (!valid_chain(format, width, height, desc.levels, rgba.size(), desc.generate_mipmaps)) return bad_argument;
    // Direct3D requires a block-aligned base level. Tail levels may be smaller than a block.
    if (compressed(format) && (width % 4 || height % 4)) return std::unexpected(error::unsupported_format);
    auto const levels = desc.generate_mipmaps ? std::bit_width(std::ranges::max(width, height)) : desc.levels;
    auto       handle = d.allocate(width, height, native, false, levels);
    if (!handle) return std::unexpected(handle.error());
    d.surfaces[handle->index].format = format;
    handles.push_back(*handle);
    auto const resource = ID3D12Resource_GetDesc(d.surfaces[handle->index].resource.get());
    ID3D12Device_GetCopyableFootprints(
      d.device.get(), &resource, 0, levels, 0, entry.layouts.data(), nullptr, nullptr, &entry.bytes
    );
    entry.bytes = (entry.bytes + 511) & ~UINT64{511};
    return {};
  };
  for (auto const& item: uploads) {
    if (auto ok = prepare(item, entries[handles.size()]); !ok) {
      for (auto h: handles) d.release(h.index);
      return std::unexpected(ok.error());
    }
  }
  auto const rollback = [&] {
    for (auto h: handles)
      if (!d.retire(h)) d.stats.last_hresult = E_FAIL;
  };
  // Keep a single oversized texture intact. All other packets fit the staging budget.
  constexpr UINT64 block = 32u << 20u;
  for (std::size_t first = 0; first < uploads.size();) {
    auto   end = first;
    UINT64 total{};
    do { total += entries[end++].bytes; } while (end < uploads.size() && total + entries[end].bytes <= block);
    if (!d.check(d.copy.begin(d.device.get(), total))) {
      rollback();
      return unavailable;
    }
    auto&  slot = d.copy.current();
    UINT64 offset{};
    for (; first < end; ++first) {
      auto&      surface  = d.surfaces[handles[first].index];
      auto&      layouts  = entries[first].layouts;
      auto const levels   = surface.levels;
      auto       rgba     = uploads[first].data;
      auto const channels = uploads[first].format == pixel_format::r8_unorm ? 1u : 4u;
      surface.activate(slot.commands.get());
      auto                   dst = subresource(surface);
      std::vector<std::byte> previous;
      for (unsigned level = 0; level < levels; ++level) {
        auto& layout   = layouts[level];
        layout.Offset += offset;
        auto const& fp = layout.Footprint;
        if (level && uploads[first].desc.generate_mipmaps) {
          auto const& parent = layouts[level - 1].Footprint;
          previous           = next_level(rgba, {parent.Width, parent.Height}, channels);
          rgba               = previous;
        }
        auto const part = mip_layout(uploads[first].format, fp.Width, fp.Height);
        auto const row  = part.row_pitch;
        for (unsigned y = 0; y < part.slice_size / row; ++y)
          std::ranges::copy(rgba.subspan(row * y, row), slot.mapped + layout.Offset + std::size_t{y} * fp.RowPitch);
        if (!uploads[first].desc.generate_mipmaps) rgba = rgba.subspan(part.slice_size);
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource        = slot.upload.get();
        src.Type             = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint  = layout;
        dst.SubresourceIndex = level;
        ID3D12GraphicsCommandList_CopyTextureRegion(slot.commands.get(), &dst, 0, 0, 0, &src, nullptr);
      }
      offset += entries[first].bytes;
    }
    if (!d.check(d.copy.execute(d.device.get()))) {
      rollback();
      return unavailable;
    }
    ++d.stats.copy_batches;
  }
  d.stats.texture_uploads += handles.size();
  return handles;
}

auto D3d12Backend::create_shader(shader::Program const& program) -> result<ShaderHandle> {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (program.techniques.empty()) return bad_argument;
  for (auto const& tech: program.techniques) {
    if (tech.passes.empty()) return bad_argument;
    for (auto const& pass: tech.passes)
      if ((pass.vertex.empty() && pass.pixel.empty()) || pass.cbuffer_size > 65536 || pass.cbuffer_size % 16)
        return bad_argument;
  }
  Com<ID3D12RootSignature> root;
  std::uint64_t            digest{};
  if (!impl_->make_root(root, digest, &program)) return unavailable;
  auto&    slots = impl_->effects;
  unsigned index = 0;
  while (index < slots.size() && slots[index].root.get()) ++index;
  if (index == slots.size()) slots.emplace_back();
  auto& effect            = slots[index];
  effect.signature        = digest;
  effect.program          = program;
  effect.root             = std::move(root);
  auto       id           = ShaderHandle{index, effect.generation};
  auto const warm_formats = [&] {
    if (!impl_->warm_effect(id, pixel_format::rgba8_unorm)) return false;
    return impl_->stats.active_hdr == hdr_output::sdr || impl_->warm_effect(id, pixel_format::rgba16_float);
  };
  if (impl_->prewarm_enabled && !impl_->defer_effects && !warm_formats()) {
    if (auto cleanup = destroy_shader(id); !cleanup) return std::unexpected(cleanup.error());
    return unavailable;
  }
  return id;
}

auto D3d12Backend::warm_shader(ShaderHandle id, std::chrono::steady_clock::time_point deadline) -> bool {
  if (!impl_ || !impl_->valid_shader(id) || !impl_->defer_effects || !impl_->prewarm_enabled) return true;
  return impl_->warm_effect(id, pixel_format::rgba8_unorm, deadline)
      && (impl_->stats.active_hdr == hdr_output::sdr || impl_->warm_effect(id, pixel_format::rgba16_float, deadline));
}

auto D3d12Backend::destroy_shader(ShaderHandle handle) -> status {
  if (!impl_ || !impl_->valid_shader(handle)) return bad_handle;
  impl_->retired.push_back({handle.index, impl_->graphics.serial, impl_->copy.serial, false, true});
  impl_->effects[handle.index].retiring = true;
  return {};
}

auto D3d12Backend::create_mesh(std::span<Vertex3d const> vertices, std::span<std::uint32_t const> indices)
  -> result<MeshHandle> {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (
    vertices.empty()
    || indices.empty()
    || indices.size() % 3
    || vertices.size_bytes() > std::numeric_limits<unsigned>::max()
    || indices.size_bytes() > std::numeric_limits<unsigned>::max()
    || std::ranges::any_of(indices, [&](unsigned index) { return index >= vertices.size(); })
  )
    return bad_argument;
  auto&    d = *impl_;
  unsigned index{};
  while (index < d.meshes.size() && d.meshes[index].resource.get()) ++index;
  if (index == d.meshes.size()) d.meshes.emplace_back();
  auto&               mesh  = d.meshes[index];
  auto const          total = vertices.size_bytes() + indices.size_bytes();
  Com<ID3D12Resource> resource;
  if (
    !d.check(buffer(d.device.get(), total, D3D12_HEAP_TYPE_DEFAULT, resource))
    || !d.check(d.copy.begin(d.device.get(), total))
  )
    return unavailable;
  auto& slot = d.copy.current();
  std::ranges::copy(std::as_bytes(vertices), slot.mapped);
  std::ranges::copy(std::as_bytes(indices), slot.mapped + vertices.size_bytes());
  ID3D12GraphicsCommandList_CopyBufferRegion(slot.commands.get(), resource.get(), 0, slot.upload.get(), 0, total);
  if (!d.check(d.copy.execute(d.device.get()))) return unavailable;
  auto const address = ID3D12Resource_GetGPUVirtualAddress(resource.get());
  mesh.vertices      = {address, static_cast<unsigned>(vertices.size_bytes()), sizeof(Vertex3d)};
  mesh.indices  = {address + vertices.size_bytes(), static_cast<unsigned>(indices.size_bytes()), DXGI_FORMAT_R32_UINT};
  mesh.resource = std::move(resource);
  ++d.stats.mesh_uploads;
  return MeshHandle{index, mesh.generation};
}

auto D3d12Backend::destroy_mesh(MeshHandle handle) -> status {
  if (!impl_ || !impl_->valid_mesh(handle)) return bad_handle;
  impl_->retired.push_back({handle.index, impl_->graphics.serial, impl_->copy.serial, true});
  impl_->meshes[handle.index].retiring = true;
  return {};
}

auto D3d12Backend::create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle> {
  return create_render_target({width, height});
}

auto D3d12Backend::create_render_target(RenderTargetDesc desc) -> result<RenderTargetHandle> {
  if (target_format(encoding(desc.format)) != desc.format) return bad_argument;
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (desc.sample_count != 1 && desc.sample_count != 4) return bad_argument;
  auto& d = *impl_;
  auto  h = d.allocate(desc.width, desc.height, dx_format(desc.format), true);
  if (!h) return std::unexpected(h.error());
  auto& s           = d.surfaces[h->index];
  s.format          = desc.format;
  auto const attach = [&](std::unique_ptr<Surface>& attachment, DXGI_FORMAT format) {
    attachment                   = std::make_unique<Surface>();
    attachment->width            = desc.width;
    attachment->height           = desc.height;
    attachment->samples          = desc.sample_count;
    attachment->target           = true;
    attachment->needs_activation = true;
    return d.place(*attachment, format);
  };
  if (
    (desc.sample_count == 4 && !attach(s.multisample, dx_format(desc.format)))
    || (desc.with_depth && !attach(s.depth, depth_format))
  ) {
    d.release(h->index);
    return unavailable;
  }
  if (s.depth)
    ID3D12Device_CreateDepthStencilView(d.device.get(), s.depth->resource.get(), nullptr, d.dsv.cpu(h->index));
  ID3D12Device_CreateRenderTargetView(d.device.get(), s.output().resource.get(), nullptr, d.rtv.cpu(h->index));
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

auto D3d12Backend::retirement_backlog() -> RetirementBacklog {
  if (!impl_) return {};
  auto& d = *impl_;

  // Entries follow queue submission order. Probe only the completed prefix, without a flush or wait.
  auto const        first = std::ranges::partition_point(d.retired, [&](auto const& item) {
    return d.graphics.complete(item.graphics) && d.copy.complete(item.copy);
  });
  RetirementBacklog result{
    static_cast<std::size_t>(first - d.retired.begin()), static_cast<std::size_t>(d.retired.end() - first)
  };
  if (d.pending_heaps) {
    for (auto const& page: d.pages)
      if (page.trim_after && d.cooling(page)) ++result.cooling;
    result.ready += d.pending_heaps - result.cooling;
  }
  return result;
}

auto D3d12Backend::pending_retirements() const noexcept -> std::size_t {
  return impl_ ? impl_->retired.size() + impl_->pending_heaps : 0;
}

auto D3d12Backend::wait_idle() -> status {
  if (!impl_ || !impl_->idle()) return unavailable;
  impl_->flush_heaps = true;
  return {};
}

auto D3d12Backend::drain_retired_step() -> bool {
  if (!impl_) return false;
  if (!impl_->ready()) return impl_->trim_one();
  auto const item = impl_->retired.front();
  if (item.effect) {
    auto& effect      = impl_->effects[item.index];
    auto  generation  = effect.generation + 1;
    effect            = Effect{};
    effect.generation = generation ? generation : 1;
  } else if (item.mesh) {
    auto& m = impl_->meshes[item.index];
    m.resource.reset();
    m.retiring = false;
    if (++m.generation == 0) ++m.generation;
  } else impl_->release(item.index);
  impl_->retired.pop_front();
  ++impl_->stats.retired_resources;
  return true;
}

auto D3d12Backend::submit(RenderFrame const& frame) -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (auto result = submit_inverse(*this, *impl_, frame)) return *result;
  auto& d     = *impl_;
  auto* times = frame.timings;
  auto  start = times ? clock_type::now() : clock_type::time_point{};
  auto  split = [&](double& dest) {
    auto now = clock_type::now();
    dest    += std::chrono::duration<double, std::milli>(now - start).count();
    start    = now;
  };
  auto bytes = validate_frame(d, frame);
  if (times) {
    split(times->validate);
    ++times->submits;
    for (auto const& pass: frame.passes) times->draws += pass.draws.size();
  }
  if (!bytes) return std::unexpected(bytes.error());
  auto& q = d.graphics;
  if (d.copy.serial != d.last_waited_copy_serial) {
    if (!d.check(ID3D12CommandQueue_Wait(q.queue.get(), d.copy.fence.get(), d.copy.serial))) return unavailable;
    d.last_waited_copy_serial = d.copy.serial;
  }
  auto fence = times ? times->fence : 0.;
  if (!d.check(q.begin(d.device.get(), *bytes, times))) return unavailable;
  if (times) {
    split(times->prepare);
    times->prepare -= times->fence - fence;
  }
  auto* list  = q.current().commands.get();
  auto& slice = q.current();
  if (frame.samples) {
    if (!frame.tag.extra)
      for (auto& entry: q.ring) entry.prepare_clock(d.device.get(), q.queue.get());
    slice.read_clock(*frame.samples);
    if (slice.frequency) ID3D12GraphicsCommandList_EndQuery(list, slice.stamps.get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
  }
  auto* heap = d.visible.heap.get();
  ID3D12GraphicsCommandList_SetDescriptorHeaps(list, 1, &heap);
  Impl::Cursor cursor{0, static_cast<unsigned>(q.serial % ring_size) * capacity * (shader_slots + 1)};
  for (auto const& pass: frame.passes) d.record(pass, cursor);
  for (auto const& pass: frame.presents) d.record(pass, cursor);
  slice.tag = {};
  if (frame.samples && slice.frequency) {
    ID3D12GraphicsCommandList_EndQuery(list, slice.stamps.get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
    ID3D12GraphicsCommandList_ResolveQueryData(
      list, slice.stamps.get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, slice.ticks.get(), 0
    );
    slice.tag = frame.tag;
  }
  if (times) split(times->record);
  if (!d.check(q.execute(d.device.get()))) return unavailable;
  if (times) split(times->execute);
  return {};
}

auto D3d12Backend::extra_ready(bool pending, bool split) noexcept -> bool {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return false;
  auto&      d         = *impl_;
  // Every allocator owns its upload page and descriptor slice. Reserve the next
  // ring entry for Base as well, even when text requires two submissions.
  auto const completed = ID3D12Fence_GetCompletedValue(d.graphics.fence.get());
  auto const required  = split ? 2u : 1u;
  if (
    completed > d.graphics.serial
    || d.graphics.serial - completed + required >= ring_size
    || (d.copy.serial && ID3D12Fence_GetCompletedValue(d.copy.fence.get()) < d.copy.serial)
  )
    return false;
  return !pending || (d.latency && WaitForSingleObject(d.latency, 0) == WAIT_OBJECT_0);
}

auto D3d12Backend::present_extra() noexcept -> result<bool> {
  auto& d = *impl_;
  if (!d.swap.get()) return true;
  auto const flags = DXGI_PRESENT_DO_NOT_WAIT | (d.vsync_off && d.tearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
  auto const hr    = IDXGISwapChain3_Present(d.swap.get(), d.vsync_off ? 0 : 1, flags);
  if (hr == DXGI_ERROR_WAS_STILL_DRAWING || hr == DXGI_STATUS_OCCLUDED) return false;
  if (!d.check(hr)) return std::unexpected(error::platform_unavailable);
  return true;
}

auto D3d12Backend::wait_for_frame() -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (impl_->latency) {
    if (WaitForSingleObject(impl_->latency, INFINITE) != WAIT_OBJECT_0) return unavailable;
  } else return wait_idle();
  return {};
}

auto D3d12Backend::present() -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto& d = *impl_;
  if (
    d.swap.get()
    && !d.check(IDXGISwapChain3_Present(
      d.swap.get(), d.vsync_off ? 0 : 1, (d.vsync_off && d.tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0
    ))
  )
    return unavailable;
  auto const now   = clock_type::now();
  auto&      stats = d.stats;
  auto const count = stats.frames_presented++;
  if (count) {
    auto const ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now - d.previous).count();
    if (ns > 20'830'000) ++stats.present_spikes_over_20_83ms;
    d.intervals[(count - 1) % d.intervals.size()] = ns;
    stats.present_p99_ns                          = pacing::p99(d.intervals, count);
  }
  d.previous = now;
  return {};
}

auto D3d12Backend::read_pixels(RenderTargetHandle target, ReadbackSize size, std::vector<std::uint8_t>& out) -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto& d = *impl_;
  auto* s = d.find(target);
  if (!s) return bad_handle;
  auto const          row   = std::size_t{s->width} * (s->format == pixel_format::rgba16_float ? 8u : 4u);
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
  auto       dst = footprint(s->width, s->height, dx_format(s->format), pitch);
  dst.pResource  = readback.get();
  ID3D12GraphicsCommandList_CopyTextureRegion(list, &dst, 0, 0, 0, &src, nullptr);
  if (!d.check(q.execute(d.device.get())) || !d.check(q.wait(q.serial))) return unavailable;
  out.resize(row * s->height);
  void* data{};
  if (!d.check(ID3D12Resource_Map(readback.get(), 0, nullptr, &data))) return unavailable;
  for (unsigned y = 0; y < s->height; ++y)
    std::ranges::copy_n(
      static_cast<std::uint8_t const*>(data) + std::size_t{y} * pitch,
      static_cast<std::ptrdiff_t>(row),
      out.data() + y * row
    );
  D3D12_RANGE empty{};
  ID3D12Resource_Unmap(readback.get(), 0, &empty);
  size.width  = s->width;
  size.height = s->height;
  return {};
}

auto
D3d12Backend::readback_rgba16f(RenderTargetHandle target, unsigned& width, unsigned& height, std::vector<float>& out)
  -> status {
  auto* s = impl_ ? impl_->find(target) : nullptr;
  if (!s) return bad_handle;
  if (s->format != pixel_format::rgba16_float) return bad_argument;
  std::vector<std::uint8_t> bytes;
  if (auto ok = read_pixels(target, {.width = width, .height = height}, bytes); !ok) return ok;
  unpack_float(bytes, out);
  return {};
}

auto D3d12Backend::readback_rgba(
  RenderTargetHandle         target,
  unsigned&                  width,
  unsigned&                  height,
  std::vector<std::uint8_t>& out
) -> status {
  if (auto ok = read_pixels(target, {.width = width, .height = height}, out); !ok) return ok;
  convert_readback(impl_->find(target)->format, out);
  return {};
}

auto D3d12Backend::telemetry() const -> FrameTelemetry {
  if (!impl_) return {};
  auto stats                = impl_->stats;
  stats.spare_textures      = impl_->spare_count(false);
  stats.spare_targets       = impl_->spare_count(true);
  stats.pending_retirements = pending_retirements();
  if (auto* info = impl_->info.get()) stats.debug_error_count = ID3D12InfoQueue_GetNumStoredMessages(info);
  return stats;
}
}  // namespace engine::graphics
