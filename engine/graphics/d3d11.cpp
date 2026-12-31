module;
#include <version>
#include <initguid.h>

// Instantiate the SDK interface identifiers in this translation unit only.
#include <d3d11_1.h>
#include <d3d11sdklayers.h>
#include <dxgi1_6.h>
#include <unknwn.h>
#include <windows.h>

module dnc.engine.graphics;
import std;
import dnc.engine.core.pacing;
import dnc.engine.platform;
import dnc.vendor.sdl;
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

constexpr auto blend_state(blend_mode mode, blend_profile profile = {}, bool fused = false)
  -> D3D11_RENDER_TARGET_BLEND_DESC {
  static constexpr auto factors = std::to_array<D3D11_BLEND>(
    {D3D11_BLEND_ZERO,
     D3D11_BLEND_ONE,
     D3D11_BLEND_SRC_ALPHA,
     D3D11_BLEND_INV_SRC_ALPHA,
     D3D11_BLEND_SRC_COLOR,
     D3D11_BLEND_INV_SRC_COLOR,
     D3D11_BLEND_INV_DEST_COLOR,
     D3D11_BLEND_DEST_ALPHA,
     D3D11_BLEND_INV_DEST_ALPHA}
  );
  static constexpr auto operations = std::to_array<D3D11_BLEND_OP>(
    {D3D11_BLEND_OP_ADD, D3D11_BLEND_OP_SUBTRACT, D3D11_BLEND_OP_REV_SUBTRACT, D3D11_BLEND_OP_MIN, D3D11_BLEND_OP_MAX}
  );
  auto spec{blend_spec(mode, profile)};
  if (fused) spec.color_src = blend_factor::one;
  return {
    mode != blend_mode::opaque,
    factors[static_cast<unsigned>(spec.color_src)],
    factors[static_cast<unsigned>(spec.color_dst)],
    operations[static_cast<unsigned>(spec.color_op)],
    factors[static_cast<unsigned>(spec.alpha_src)],
    factors[static_cast<unsigned>(spec.alpha_dst)],
    operations[static_cast<unsigned>(spec.alpha_op)],
    D3D11_COLOR_WRITE_ENABLE_ALL
  };
}

constexpr unsigned shader_slots = 8;
constexpr auto     depth_format = DXGI_FORMAT_D24_UNORM_S8_UINT;
constexpr auto     color_format = DXGI_FORMAT_R8G8B8A8_UNORM;
using clock_type                = std::chrono::steady_clock;

constexpr unsigned back_count = 2;

constexpr D3D11_SAMPLER_DESC default_sampler{
  D3D11_FILTER_MIN_MAG_MIP_POINT,
  D3D11_TEXTURE_ADDRESS_CLAMP,
  D3D11_TEXTURE_ADDRESS_CLAMP,
  D3D11_TEXTURE_ADDRESS_CLAMP,
  0,
  1,
  D3D11_COMPARISON_ALWAYS,
  {},
  0,
  D3D11_FLOAT32_MAX
};

constexpr auto dx_format(pixel_format f) noexcept -> DXGI_FORMAT {
  return f == pixel_format::rgba16_float  ? DXGI_FORMAT_R16G16B16A16_FLOAT
       : f == pixel_format::rgb10a2_unorm ? DXGI_FORMAT_R10G10B10A2_UNORM
                                          : DXGI_FORMAT_R8G8B8A8_UNORM;
}

struct Surface {
  pixel_format                  format{};
  unsigned                      width{}, height{}, generation{1}, samples{1};
  bool                          target{}, retiring{};
  Com<ID3D11Texture2D>          resource, multisample;
  Com<ID3D11ShaderResourceView> srv;
  Com<ID3D11RenderTargetView>   view;
  Com<ID3D11DepthStencilView>   depth;

  auto output() -> Surface& { return *this; }
};

struct Mesh {
  unsigned          generation{1}, count{};
  bool              retiring{};
  Com<ID3D11Buffer> resource, indices;
};

struct Pipeline {
  ID3D11VertexShader*      vs{};
  ID3D11PixelShader*       ps{};
  ID3D11InputLayout*       layout{};
  ID3D11RasterizerState*   raster{};
  ID3D11DepthStencilState* depth{};
  ID3D11BlendState*        blend{};
};

struct StageShaders {
  Com<ID3D11VertexShader>               vs;
  Com<ID3D11PixelShader>                ps;
  std::array<Com<ID3D11InputLayout>, 4> layouts{};
};

struct Effect {
  unsigned                                          generation{1};
  bool                                              retiring{};
  shader::Program                                   program;
  std::vector<std::vector<StageShaders>>            stages;
  std::map<PipelineKey, Pipeline>                   pipelines;
  std::array<Com<ID3D11SamplerState>, shader_slots> samplers{};
};

struct BlendKey {
  blend_mode    blend{};
  blend_profile profile{};
  bool          fused{};
  auto          operator<=>(BlendKey const&) const = default;
};

struct RasterKey {
  cull_mode cull{};
  bool      wireframe{};
  bool      depth_clip{};
  bool      multisample{};
  auto      operator<=>(RasterKey const&) const = default;
};

struct DepthKey {
  bool test{};
  bool write{};
  auto operator<=>(DepthKey const&) const = default;
};

struct ParameterBuffer {
  Com<ID3D11Buffer> buffer;
  unsigned          refs{};
};
enum class resource_kind : std::uint8_t { surface, mesh, effect };

struct Retirement {
  resource_kind    kind;
  unsigned         index;
  Com<ID3D11Query> fence;
};

auto recycle(auto& slot) -> void {
  auto const generation = slot.generation + 1;
  slot                  = {};
  slot.generation       = generation ? generation : 1;
}

auto insert(auto& slots, auto item) -> unsigned {
  unsigned index{};
  while (index < slots.size() && slots[index].resource.get()) ++index;
  if (index == slots.size()) slots.emplace_back();
  item.generation = slots[index].generation;
  slots[index]    = std::move(item);
  return index;
}

auto make_device(IDXGIAdapter1* adapter, bool debug, ID3D11Device** device, ID3D11DeviceContext** context) -> HRESULT {
  constexpr auto level = D3D_FEATURE_LEVEL_11_0;
  return D3D11CreateDevice(
    reinterpret_cast<IDXGIAdapter*>(adapter),
    adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_WARP,
    nullptr,
    debug ? D3D11_CREATE_DEVICE_DEBUG : 0,
    &level,
    1,
    D3D11_SDK_VERSION,
    device,
    nullptr,
    context
  );
}
}  // namespace

struct D3d11Backend::Impl {
  bool                     initialized{}, vsync_off{}, tearing{}, fail_queries_for_test{};
  FrameTelemetry           stats;
  SDL_Window*              target_window{};
  hdr_mode                 requested_hdr{};
  Com<IDXGIFactory4>       factory;
  Com<ID3D11Device>        device;
  Com<ID3D11DeviceContext> context;

  struct Timer {
    Com<ID3D11Query> range, start, finish;
    GpuSample::Tag   tag{};

    static auto async(Com<ID3D11Query> const& query) noexcept -> ID3D11Asynchronous* {
      return reinterpret_cast<ID3D11Asynchronous*>(query.get());
    }

    auto prepare(ID3D11Device* dev) -> void {
      auto create = [&](auto& q, D3D11_QUERY kind) {
        D3D11_QUERY_DESC const desc{kind, 0};
        if (!q.get()) static_cast<void>(ID3D11Device_CreateQuery(dev, &desc, q.put()));
      };
      create(range, D3D11_QUERY_TIMESTAMP_DISJOINT);
      create(start, D3D11_QUERY_TIMESTAMP);
      create(finish, D3D11_QUERY_TIMESTAMP);
    }

    auto begin(ID3D11DeviceContext* ctx, GpuSample& samples) -> bool {
      if (!range.get() || !start.get() || !finish.get()) return false;
      if (tag.serial) {
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT info{};
        std::uint64_t                       a{}, b{};
        auto                                read = [&](auto& query, auto& value) {
          return ID3D11DeviceContext_GetData(ctx, async(query), &value, sizeof(value), D3D11_ASYNC_GETDATA_DONOTFLUSH)
              == S_OK;
        };
        if (!read(range, info) || !read(start, a) || !read(finish, b)) return false;
        if (!info.Disjoint && info.Frequency)
          samples.receive(tag, static_cast<double>(b - a) * 1e9 / static_cast<double>(info.Frequency));
      }
      ID3D11DeviceContext_Begin(ctx, async(range));
      ID3D11DeviceContext_End(ctx, async(start));
      return true;
    }

    auto end(ID3D11DeviceContext* ctx, GpuSample::Tag stamp) -> void {
      ID3D11DeviceContext_End(ctx, async(finish));
      ID3D11DeviceContext_End(ctx, async(range));
      tag = stamp;
    }
  };

  // Two submissions per image for separate text, plus the next frame.
  std::array<Timer, 2 * (back_count + 1)>                               timers{};
  std::size_t                                                           timer_index{};
  Com<ID3D11DeviceContext1>                                             extended;
  Com<ID3D11InfoQueue>                                                  info;
  Com<IDXGISwapChain3>                                                  swap;
  HANDLE                                                                latency{};
  Surface                                                               back;
  std::vector<Surface>                                                  surfaces;
  std::vector<Mesh>                                                     meshes;
  std::vector<Effect>                                                   effects;
  std::deque<Retirement>                                                retired;
  std::map<PipelineKey, Pipeline>                                       pipelines;
  std::array<Com<ID3D11VertexShader>, 4>                                builtin_vs{};
  std::array<Com<ID3D11PixelShader>, 3 + builtin::Bytecode::path_count> builtin_ps{};
  std::array<Com<ID3D11InputLayout>, 4>                                 builtin_layouts{};
  std::map<BlendKey, Com<ID3D11BlendState>>                             blend_states;
  std::map<RasterKey, Com<ID3D11RasterizerState>>                       raster_states;
  std::map<DepthKey, Com<ID3D11DepthStencilState>>                      depth_states;
  Com<ID3D11Buffer>                                                     vertices, index_buffer, scene;
  unsigned                                                              vertex_capacity{}, index_capacity{};
  std::map<unsigned, ParameterBuffer>                                   parameters;
  std::array<Com<ID3D11SamplerState>, 6>                                samplers{};
  std::array<ID3D11ShaderResourceView*, shader_slots + 1>               views{};
  std::array<ID3D11SamplerState*, shader_slots>                         states{};
  bool                   has_pipeline{}, has_scene_constants{}, has_sampler_shader{};
  PipelineKey            cached_key{};
  ShaderHandle           cached_shader{}, cached_sampler_shader{};
  Pipeline               cached_pipeline{};
  Constants              cached_constants{};
  ID3D11Buffer*          cached_cb1{};
  std::array<float, 4>   clear_color{};
  clock_type::time_point previous{};
  pacing::FrameIntervals intervals{};

  ~Impl() {
    if (context.get()) {
      ID3D11DeviceContext_ClearState(context.get());
      ID3D11DeviceContext_Flush(context.get());
    }
    if (latency) CloseHandle(latency);
  }

  auto check(HRESULT hr) -> bool {
    if (SUCCEEDED(hr)) return true;
    stats.last_hresult = hr;
    if (
      hr == DXGI_ERROR_DEVICE_REMOVED
      || hr == DXGI_ERROR_DEVICE_RESET
      || (device.get() && FAILED(ID3D11Device_GetDeviceRemovedReason(device.get())))
    )
      stats.device_removed = true;
    return false;
  }

  using Timeline = std::chrono::steady_clock;

  static auto duration(Timeline::time_point start) -> double {
    return std::chrono::duration<double, std::milli>(Timeline::now() - start).count();
  }

  auto select(DeviceConfig const& config) -> bool {
    auto start = Timeline::now();
    if (
      (!config.enable_debug_layer
       || FAILED(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_IDXGIFactory4, factory.address())))
      && !check(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))
    )
      return false;
    stats.factory_ms = duration(start);
    bool       non_uma{};
    auto const create = [&](IDXGIAdapter1* adapter) {
      DXGI_ADAPTER_DESC1 desc{};
      if (adapter && (FAILED(IDXGIAdapter1_GetDesc1(adapter, &desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)))
        return false;
      bool const debug =
        config.enable_debug_layer && SUCCEEDED(make_device(adapter, true, device.put(), context.put()));
      if (!debug) {
        auto const hr = make_device(adapter, false, device.put(), context.put());
        if (FAILED(hr)) {
          if (!adapter) check(hr);
          return false;
        }
      }
      stats.debug_layer_active = debug;
      stats.is_warp            = !adapter;
      if (!adapter) {
        Com<IDXGIDevice>   dxgi;
        Com<IDXGIAdapter>  actual;
        Com<IDXGIAdapter1> selected;
        if (
          !check(ID3D11Device_QueryInterface(device.get(), IID_IDXGIDevice, dxgi.address()))
          || !check(IDXGIDevice_GetAdapter(dxgi.get(), actual.put()))
          || !check(IDXGIAdapter_QueryInterface(actual.get(), IID_IDXGIAdapter1, selected.address()))
          || !check(IDXGIAdapter1_GetDesc1(selected.get(), &desc))
        )
          return false;
      }
      stats.luid = std::bit_cast<std::uint64_t>(desc.AdapterLuid);
      // Node zero owns this device. Only on unsupported drivers infer shared memory
      // from the absence of a non-local segment. Unknown budgets use the smaller cache.
      D3D11_FEATURE_DATA_D3D11_OPTIONS2 options{};
      stats.uma = SUCCEEDED(ID3D11Device_CheckFeatureSupport(
                    device.get(), D3D11_FEATURE_D3D11_OPTIONS2, &options, sizeof(options)
                  ))
                  ? options.UnifiedMemoryArchitecture != 0
                  : memory_budget(stats.luid, false).shared == 0;
      non_uma   = !stats.uma;
      if (!config.accepts(stats.uma)) {
        context.reset();
        device.reset();
        return false;
      }
      stats.adapter_name = text::to_utf8(desc.Description).value_or(std::string{});

      return true;
    };
    if (!config.prefer_warp) {
      Com<IDXGIAdapter1> adapter;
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
        if (create(adapter.get()) || (ordered && non_uma)) break;
      }
    }
    if (!device.get() && config.require_gpu) return false;
    if (!device.get() && !create(nullptr)) return false;
    if (!check(ID3D11DeviceContext_QueryInterface(context.get(), IID_ID3D11DeviceContext1, extended.address())))
      return false;
    if (stats.debug_layer_active) {
      if (!check(ID3D11Device_QueryInterface(device.get(), IID_ID3D11InfoQueue, info.address()))) return false;
      std::vector<D3D11_MESSAGE_SEVERITY> errors{D3D11_MESSAGE_SEVERITY_ERROR, D3D11_MESSAGE_SEVERITY_CORRUPTION};
      D3D11_INFO_QUEUE_FILTER             filter{};
      filter.AllowList.NumSeverities = 2;
      filter.AllowList.pSeverityList = errors.data();
      if (!check(ID3D11InfoQueue_PushStorageFilter(info.get(), &filter))) return false;
    }
    return true;
  }

  auto swap_flags() const -> unsigned {
    return static_cast<unsigned>(DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)
         | (tearing ? static_cast<unsigned>(DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) : 0u);
  }

  auto acquire(Extent size) -> bool {
    back.format = target_format(stats.active_hdr);
    back.width  = size.width;
    back.height = size.height;
    return check(IDXGISwapChain3_GetBuffer(swap.get(), 0, IID_ID3D11Texture2D, back.resource.address()))
        && check(ID3D11Device_CreateRenderTargetView(
          device.get(), reinterpret_cast<ID3D11Resource*>(back.resource.get()), nullptr, back.view.put()
        ));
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
        reinterpret_cast<IUnknown*>(device.get()),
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

  auto buffer(Com<ID3D11Buffer>& out, unsigned bytes, D3D11_BIND_FLAG flags, void const* data = nullptr) -> bool {
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = bytes;
    desc.BindFlags = flags;
    desc.Usage     = data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
    D3D11_SUBRESOURCE_DATA initial{data, 0, 0};
    return check(ID3D11Device_CreateBuffer(device.get(), &desc, data ? &initial : nullptr, out.put()));
  }

  auto setup(DeviceConfig const& config) -> bool {
    auto start = Timeline::now();
    if (!select(config)) return false;
    stats.device_ms = duration(start) - stats.factory_ms;
    start           = Timeline::now();
    if (
      !buffer(scene, sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER)
      || !check(builtin::optimized(config.shader_cache.directory).status)
    )
      return false;
    stats.builtin_ms = duration(start);
    start            = Timeline::now();
    for (unsigned i = 0; i < blend_count; ++i)
      if (!prepare({stream_kind::triangles, static_cast<blend_mode>(i)})) return false;

    for (unsigned i = 0; i < samplers.size(); ++i) {
      auto desc     = default_sampler;
      desc.Filter   = i == 2 || i == 5 ? D3D11_FILTER_ANISOTROPIC
                    : i == 1 || i == 4 ? D3D11_FILTER_MIN_MAG_MIP_LINEAR
                                       : D3D11_FILTER_MIN_MAG_MIP_POINT;
      desc.AddressU = desc.AddressV = desc.AddressW = i >= 2 ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
      desc.MaxAnisotropy                            = i == 2 || i == 5 ? 16 : 1;
      desc.ComparisonFunc                           = D3D11_COMPARISON_ALWAYS;
      desc.MaxLOD                                   = i == 5 ? 0 : D3D11_FLOAT32_MAX;
      if (!check(ID3D11Device_CreateSamplerState(device.get(), &desc, samplers[i].put()))) return false;
      auto* state = samplers[i].get();
      ID3D11DeviceContext_PSSetSamplers(context.get(), shader_slots + i, 1, &state);
    }
    stats.states_ms = duration(start);
    return !config.window || window(config);
  }

  auto valid_shader(ShaderHandle h) const -> bool {
    return h.index < effects.size()
        && effects[h.index].generation == h.generation
        && !effects[h.index].retiring
        && !effects[h.index].program.techniques.empty();
  }

  auto prepare(PipelineKey key, ShaderBinding const& binding = {}) -> bool {
    if (static_cast<unsigned>(key.blend) >= blend_count || key.cull > cull_mode::back) return false;
    auto* effect  = binding.shader.generation ? &effects[binding.shader.index] : nullptr;
    auto& cache   = effect ? effect->pipelines : pipelines;
    key.technique = binding.technique;
    key.pass      = binding.pass;
    if (cache.contains(key)) return true;
    constexpr auto        instance    = D3D11_INPUT_PER_INSTANCE_DATA;
    static constexpr auto sprites     = std::to_array<D3D11_INPUT_ELEMENT_DESC>({
      {"POSITION", 0,    DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, instance, 1},
      {"TEXCOORD", 0,       DXGI_FORMAT_R32G32_FLOAT, 0, 12, instance, 1},
      {"TEXCOORD", 1,    DXGI_FORMAT_R32G32B32_FLOAT, 0, 20, instance, 1},
      {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, instance, 1},
      {   "COLOR", 0,     DXGI_FORMAT_B8G8R8A8_UNORM, 0, 48, instance, 1},
      {"TEXCOORD", 3,            DXGI_FORMAT_R8_UINT, 0, 52, instance, 1},
      {   "COLOR", 1,     DXGI_FORMAT_B8G8R8A8_UNORM, 0, 56, instance, 1}
    });
    constexpr auto        vertex      = D3D11_INPUT_PER_VERTEX_DATA;
    static constexpr auto mesh        = std::to_array<D3D11_INPUT_ELEMENT_DESC>({
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, vertex, 0},
      {"TEXCOORD", 0,    DXGI_FORMAT_R32G32_FLOAT, 0, 24, vertex, 0},
      {   "COLOR", 0,  DXGI_FORMAT_B8G8R8A8_UNORM, 0, 32, vertex, 0}
    });
    static constexpr auto layout      = std::to_array<D3D11_INPUT_ELEMENT_DESC>({
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0,    DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {   "COLOR", 0,  DXGI_FORMAT_B8G8R8A8_UNORM, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0}
    });
    static constexpr auto skin_layout = std::to_array<D3D11_INPUT_ELEMENT_DESC>({
      {    "POSITION", 0,    DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, vertex, 0},
      { "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, vertex, 0},
      {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 28, vertex, 0},
      {      "NORMAL", 0,    DXGI_FORMAT_R32G32B32_FLOAT, 0, 44, vertex, 0},
      {    "TEXCOORD", 0,       DXGI_FORMAT_R32G32_FLOAT, 0, 56, vertex, 0}
    });

    auto const& builtins = builtin::optimized();
    auto const  code     = builtins.vertices[static_cast<unsigned>(key.kind)];
    auto const  ps_index = key.skin                         ? 2u
                         : key.kind == stream_kind::present ? 1u
                         : key.path == sampling::generic    ? 0u
                                                            : 2u + std::to_underlying(key.path);
    auto const  pixel    = key.skin                         ? builtins.skin
                         : key.kind == stream_kind::present ? builtins.present
                                                            : builtins.select(std::to_underlying(key.path));
    void const* vs       = code.data();
    void const* ps       = pixel.data();
    auto        vs_size = code.size(), ps_size = pixel.size();
    bool        custom_vs = false, custom_ps = false;
    if (effect) {
      auto const& pass = effect->program.techniques[key.technique].passes[key.pass];
      if (!pass.vertex.empty()) {
        vs        = pass.vertex.data();
        vs_size   = pass.vertex.size();
        custom_vs = true;
      }
      if (!pass.pixel.empty()) {
        ps        = pass.pixel.data();
        ps_size   = pass.pixel.size();
        custom_ps = true;
      }
    }
    Pipeline item;
    auto*    dev = device.get();
    auto&    vs_slot =
      custom_vs ? effect->stages[key.technique][key.pass].vs : builtin_vs[static_cast<unsigned>(key.kind)];
    if (!vs_slot.get() && !check(ID3D11Device_CreateVertexShader(dev, vs, vs_size, nullptr, vs_slot.put())))
      return false;
    auto& ps_slot = custom_ps ? effect->stages[key.technique][key.pass].ps : builtin_ps[ps_index];
    if (!ps_slot.get() && !check(ID3D11Device_CreatePixelShader(dev, ps, ps_size, nullptr, ps_slot.put())))
      return false;
    item.vs = vs_slot.get();
    item.ps = ps_slot.get();

    std::span<D3D11_INPUT_ELEMENT_DESC const> elements    = layout;
    unsigned                                  layout_kind = 0;
    if (key.skin) {
      elements    = skin_layout;
      layout_kind = 3;
    } else if (key.kind == stream_kind::sprites) {
      elements    = sprites;
      layout_kind = 1;
    } else if (key.kind == stream_kind::mesh) {
      elements    = mesh;
      layout_kind = 2;
    } else if (key.kind == stream_kind::present) {
      elements    = {};
      layout_kind = 4;
    }
    if (!elements.empty()) {
      auto& layout_slot =
        custom_vs ? effect->stages[key.technique][key.pass].layouts[layout_kind] : builtin_layouts[layout_kind];
      if (
        !layout_slot.get()
        && !check(ID3D11Device_CreateInputLayout(
          dev, elements.data(), static_cast<unsigned>(elements.size()), vs, vs_size, layout_slot.put()
        ))
      )
        return false;
      item.layout = layout_slot.get();
    }

    auto& blend_slot = blend_states[{key.blend, key.profile, key.fused}];
    if (!blend_slot.get()) {
      constexpr auto   off = blend_state(blend_mode::opaque);
      D3D11_BLEND_DESC desc{
        false, false, {off, off, off, off, off, off, off, off}
      };
      desc.RenderTarget[0] = blend_state(key.blend, key.profile, key.fused);
      if (!check(ID3D11Device_CreateBlendState(dev, &desc, blend_slot.put()))) return false;
    }
    item.blend = blend_slot.get();

    auto& raster_slot = raster_states[{key.cull, key.wireframe, key.depth_clip(), key.samples > 1}];
    if (!raster_slot.get()) {
      auto const            cull = key.cull == cull_mode::front ? D3D11_CULL_FRONT
                                 : key.cull == cull_mode::back  ? D3D11_CULL_BACK
                                                                : D3D11_CULL_NONE;
      D3D11_RASTERIZER_DESC rs{
        key.wireframe ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID,
        cull,
        false,
        0,
        0,
        0,
        key.depth_clip(),
        true,
        key.samples > 1,
        false
      };
      if (!check(ID3D11Device_CreateRasterizerState(dev, &rs, raster_slot.put()))) return false;
    }
    item.raster = raster_slot.get();

    auto& depth_slot = depth_states[{key.test, key.write}];
    if (!depth_slot.get()) {
      constexpr D3D11_DEPTH_STENCILOP_DESC face{
        D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS
      };
      D3D11_DEPTH_STENCIL_DESC ds{
        key.test || key.write,
        key.write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO,
        key.test ? D3D11_COMPARISON_LESS_EQUAL : D3D11_COMPARISON_ALWAYS,
        false,
        0,
        0,
        face,
        face
      };
      if (!check(ID3D11Device_CreateDepthStencilState(dev, &ds, depth_slot.put()))) return false;
    }
    item.depth = depth_slot.get();

    cache.emplace(key, item);
    ++stats.pipelines_created;
    return true;
  }

  auto mark(Com<ID3D11Query>& fence) -> bool {
    if (fail_queries_for_test) return false;
    D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
    if (!check(ID3D11Device_CreateQuery(device.get(), &desc, fence.put()))) return false;
    ID3D11DeviceContext_End(context.get(), reinterpret_cast<ID3D11Asynchronous*>(fence.get()));
    return true;
  }

  auto ready() -> bool { return !retired.empty() && signalled(retired.front()); }

  auto signalled(Retirement const& item) -> bool {
    auto const hr = ID3D11DeviceContext_GetData(
      context.get(), reinterpret_cast<ID3D11Asynchronous*>(item.fence.get()), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH
    );
    return check(hr) && hr == S_OK;
  }

  auto idle() -> bool {
    Com<ID3D11Query> fence;
    if (!mark(fence)) return false;
    ID3D11DeviceContext_Flush(context.get());
    for (;;) {
      auto const hr =
        ID3D11DeviceContext_GetData(context.get(), reinterpret_cast<ID3D11Asynchronous*>(fence.get()), nullptr, 0, 0);
      if (hr != S_FALSE) return check(hr);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }

  auto release_parameters(Effect const& effect) -> void {
    for (auto const& tech: effect.program.techniques)
      for (auto const& pass: tech.passes) {
        if (!pass.cbuffer_size) continue;
        auto it = parameters.find(pass.cbuffer_size);
        if (it != parameters.end() && --it->second.refs == 0) {
          if (cached_cb1 == it->second.buffer.get()) cached_cb1 = nullptr;
          parameters.erase(it);
        }
      }
  }

  auto release_resource(resource_kind kind, unsigned index) -> void {
    switch (kind) {
    case resource_kind::surface: recycle(surfaces[index]); break;
    case resource_kind::mesh   : recycle(meshes[index]); break;
    case resource_kind::effect:
      if (has_pipeline && cached_shader.index == index) {
        has_pipeline    = false;
        cached_pipeline = {};
        cached_shader   = {};
      }
      if (has_sampler_shader && cached_sampler_shader.index == index) {
        has_sampler_shader    = false;
        cached_sampler_shader = {};
      }
      release_parameters(effects[index]);
      recycle(effects[index]);
      break;
    }
  }

  auto enqueue(resource_kind kind, unsigned index, bool& retiring) -> status {
    Retirement entry{kind, index, {}};
    if (stats.device_removed || !mark(entry.fence)) {
      release_resource(kind, index);
      ++stats.retired_resources;
      return {};
    }
    retired.push_back(std::move(entry));
    retiring = true;
    return {};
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
    return enqueue(resource_kind::surface, handle.index, s->retiring);
  }

  auto valid_mesh(MeshHandle h) const -> bool {
    return h.index < meshes.size()
        && meshes[h.index].resource.get()
        && !meshes[h.index].retiring
        && meshes[h.index].generation == h.generation;
  }

  auto destination(RenderTargetHandle handle) -> Surface* {
    if (handle != RenderTargetHandle{}) return find(handle);
    return back.view.get() ? &back : nullptr;
  }

  auto set_resources() -> void {
    ID3D11DeviceContext_VSSetShaderResources(context.get(), 0, shader_slots + 1, views.data());
    ID3D11DeviceContext_PSSetShaderResources(context.get(), 0, shader_slots + 1, views.data());
  }

  auto bind(PipelineKey key, TextureHandle texture, Constants& values, ShaderBinding const& binding = {}) -> void {
    bind_atlas(values, key, sampled_texture(binding, texture, 0), surfaces);
    auto* list    = context.get();
    auto* effect  = binding.shader.generation ? &effects[binding.shader.index] : nullptr;
    key.technique = binding.technique;
    key.pass      = binding.pass;
    if (!has_pipeline || cached_key != key || cached_shader != binding.shader) {
      auto const& state = (effect ? effect->pipelines : pipelines).at(key);
      if (!has_pipeline || state.layout != cached_pipeline.layout)
        ID3D11DeviceContext_IASetInputLayout(list, state.layout);
      if (!has_pipeline || state.vs != cached_pipeline.vs) ID3D11DeviceContext_VSSetShader(list, state.vs, nullptr, 0);
      if (!has_pipeline || state.ps != cached_pipeline.ps) ID3D11DeviceContext_PSSetShader(list, state.ps, nullptr, 0);
      if (!has_pipeline || state.blend != cached_pipeline.blend)
        ID3D11DeviceContext_OMSetBlendState(list, state.blend, nullptr, std::numeric_limits<unsigned>::max());
      if (!has_pipeline || state.raster != cached_pipeline.raster) ID3D11DeviceContext_RSSetState(list, state.raster);
      if (!has_pipeline || state.depth != cached_pipeline.depth)
        ID3D11DeviceContext_OMSetDepthStencilState(list, state.depth, 0);
      cached_pipeline = state;
      cached_key      = key;
      cached_shader   = binding.shader;
      has_pipeline    = true;
    }
    std::array<ID3D11ShaderResourceView*, shader_slots + 1> next_views{};
    bool const inverse = values.hdr_balance[3] > 0 && key.kind != stream_kind::present;
    bool const custom  = effect && !effect->program.techniques[key.technique].passes[key.pass].pixel.empty();
    if (inverse && custom) next_views[shader_slots] = surfaces[backdrop.index].srv.get();
    for (unsigned i = 0; i < (effect ? shader_slots : 2u); ++i) {
      auto const t  = i == 1 && inverse && !custom ? backdrop : sampled_texture(binding, texture, i);
      next_views[i] = t.generation ? surfaces[t.index].srv.get() : nullptr;
    }
    if (next_views != views) {
      views = next_views;
      set_resources();
    }
    if (effect && (!has_sampler_shader || cached_sampler_shader != binding.shader)) {
      for (unsigned i = 0; i < shader_slots; ++i) states[i] = effect->samplers[i].get();
      ID3D11DeviceContext_VSSetSamplers(list, 0, shader_slots, states.data());
      ID3D11DeviceContext_PSSetSamplers(list, 0, shader_slots, states.data());
      cached_sampler_shader = binding.shader;
      has_sampler_shader    = true;
    }
    if (
      !has_scene_constants
      || std::bit_cast<std::array<unsigned, scene_words>>(values)
           != std::bit_cast<std::array<unsigned, scene_words>>(cached_constants)
    ) {
      auto* cb = scene.get();
      ID3D11DeviceContext_UpdateSubresource(list, reinterpret_cast<ID3D11Resource*>(cb), 0, nullptr, &values, 0, 0);
      if (!has_scene_constants) {
        ID3D11DeviceContext_VSSetConstantBuffers(list, 0, 1, &cb);
        ID3D11DeviceContext_PSSetConstantBuffers(list, 0, 1, &cb);
      }
      cached_constants    = values;
      has_scene_constants = true;
    }
    if (!binding.cbuffer_bytes.empty()) {
      auto* cb = parameters.at(static_cast<unsigned>(binding.cbuffer_bytes.size())).buffer.get();
      ID3D11DeviceContext_UpdateSubresource(
        list, reinterpret_cast<ID3D11Resource*>(cb), 0, nullptr, binding.cbuffer_bytes.data(), 0, 0
      );
      if (cached_cb1 != cb) {
        ID3D11DeviceContext_VSSetConstantBuffers(list, 1, 1, &cb);
        ID3D11DeviceContext_PSSetConstantBuffers(list, 1, 1, &cb);
        cached_cb1 = cb;
      }
    }
  }

  // Pack dynamic geometry once per submission. Static meshes stay in immutable buffers.
  auto upload_buffer(Com<ID3D11Buffer>& buffer, unsigned& capacity, D3D11_BIND_FLAG usage, std::size_t bytes, auto fill)
    -> bool {
    if (!bytes) return true;
    if (bytes > std::numeric_limits<unsigned>::max()) return false;
    if (bytes > capacity) {
      D3D11_BUFFER_DESC desc{};
      desc.BindFlags = usage;
      auto const grown =
        capacity <= std::numeric_limits<unsigned>::max() / 2 ? capacity * 2 : static_cast<unsigned>(bytes);
      desc.ByteWidth      = std::ranges::max({65536u, static_cast<unsigned>(bytes), grown});
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
      desc.Usage          = D3D11_USAGE_DYNAMIC;
      Com<ID3D11Buffer> fresh;
      if (!check(ID3D11Device_CreateBuffer(device.get(), &desc, nullptr, fresh.put()))) return false;
      buffer   = std::move(fresh);
      capacity = desc.ByteWidth;
    }
    D3D11_MAPPED_SUBRESOURCE mapped{};
    auto*                    resource = reinterpret_cast<ID3D11Resource*>(buffer.get());
    if (!check(ID3D11DeviceContext_Map(context.get(), resource, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return false;
    fill(static_cast<std::byte*>(mapped.pData));
    ID3D11DeviceContext_Unmap(context.get(), resource, 0);
    return true;
  }

  struct UploadSize {
    std::size_t vertex, index;
  };

  auto upload(RenderFrame const& frame, UploadSize sizes) -> bool {
    auto const [bytes, index_bytes] = sizes;
    auto pack                       = [&](std::byte* dst, bool indices) {
      auto append = [&](auto const& items) { dst = std::ranges::copy(std::as_bytes(std::span(items)), dst).out; };
      for (auto const& pass: frame.passes) {
        auto const&   target = *destination(pass.target);
        auto const    clip   = pass_scissor(pass.viewport, {target.width, target.height});
        VertexBinding binding;
        for (auto const& draw: pass.draws) {
          if (!nonempty(draw_scissor(clip, draw.scissor))) continue;
          if (indices) {
            if (!draw.indices.empty()) append(draw.indices);
          } else if (!binding.reuse(draw)) {
            if (!draw.instances.empty()) append(draw.instances);
            else if (draw.skin.empty()) append(draw.stream());
            else append(draw.skin);
          }
        }
        if (!indices)
          for (auto const& draw: pass.sprites) append(draw.instances);
      }
    };
    return upload_buffer(vertices, vertex_capacity, D3D11_BIND_VERTEX_BUFFER, bytes, [&](auto dst) {
      pack(dst, false);
    }) && upload_buffer(index_buffer, index_capacity, D3D11_BIND_INDEX_BUFFER, index_bytes, [&](auto dst) {
      pack(dst, true);
    });
  }

  auto stream(unsigned& offset, auto const& items) -> void {
    auto*              vb     = vertices.get();
    constexpr unsigned stride = sizeof(items.front());
    ID3D11DeviceContext_IASetVertexBuffers(context.get(), 0, 1, &vb, &stride, &offset);
    offset += static_cast<unsigned>(items.size()) * stride;
  }

  auto begin_target(RenderTargetHandle handle, ClearTarget clear, D3D11_RECT const* area = nullptr) -> void {
    auto* list   = context.get();
    auto& target = *destination(handle);
    auto* view   = target.view.get();
    ID3D11DeviceContext_OMSetRenderTargets(list, 1, &view, target.depth.get());
    ID3D11DeviceContext_IASetPrimitiveTopology(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if (clear.enabled) {
      auto const c = clear.color;
      clear_color  = {c.r, c.g, c.b, c.a};
      if (area)
        ID3D11DeviceContext1_ClearView(
          extended.get(), reinterpret_cast<ID3D11View*>(view), clear_color.data(), area, 1
        );
      else ID3D11DeviceContext_ClearRenderTargetView(list, view, clear_color.data());
    }
  }

  auto end_target(RenderTargetHandle handle) -> void {
    auto& target = *destination(handle);
    if (std::ranges::any_of(views, [](auto* p) { return p != nullptr; })) {
      views.fill(nullptr);
      set_resources();
    }
    ID3D11DeviceContext_OMSetRenderTargets(context.get(), 0, nullptr, nullptr);
    if (target.samples > 1)
      ID3D11DeviceContext_ResolveSubresource(
        context.get(),
        reinterpret_cast<ID3D11Resource*>(target.resource.get()),
        0,
        reinterpret_cast<ID3D11Resource*>(target.multisample.get()),
        0,
        dx_format(target.format)
      );
  }

  TextureHandle backdrop{};

  struct StreamOffsets {
    unsigned vertex{}, index{};
  };

  auto record(RenderPass const& pass, StreamOffsets& offsets) -> void {
    auto& [cursor, index_offset] = offsets;
    auto* list                   = context.get();
    auto& target                 = *destination(pass.target);
    backdrop                     = pass.backdrop;
    if (pass.copy_source.generation) {
      auto const& source = *destination(pass.copy_source);
      ID3D11DeviceContext_CopyResource(
        list,
        reinterpret_cast<ID3D11Resource*>(target.resource.get()),
        reinterpret_cast<ID3D11Resource*>(source.resource.get())
      );
      return;
    }
    auto const       samples = target.samples;
    auto const&      r       = pass.clear_rect;
    bool const       partial = r.right > r.left && r.bottom > r.top;
    auto const       clamped = clamp_region(r, {target.width, target.height});
    D3D11_RECT const region{clamped.left, clamped.top, clamped.right, clamped.bottom};
    bool const       empty_clear = partial && (clamped.right <= clamped.left || clamped.bottom <= clamped.top);
    auto const*      area        = partial && !empty_clear ? &region : nullptr;
    auto             clear       = pass.clear;
    if (empty_clear) clear.enabled = false;
    begin_target(pass.target, clear, area);
    if (target.depth.get() && pass.clear_depth.enabled && !empty_clear) {
      if (!area)
        ID3D11DeviceContext_ClearDepthStencilView(
          list, target.depth.get(), D3D11_CLEAR_DEPTH, pass.clear_depth.depth, 0
        );
      else {
        // Clear just the selected depth rectangle without touching color or stencil.
        Constants zero{};
        bind({stream_kind::present, blend_mode::opaque, samples, false, true}, {}, zero);
        ID3D11DeviceContext_PSSetShader(list, nullptr, nullptr, 0);
        cached_pipeline.ps = nullptr;
        has_pipeline       = false;
        ID3D11DeviceContext_OMSetRenderTargets(list, 0, nullptr, target.depth.get());
        D3D11_VIEWPORT const plane{
          0,
          0,
          static_cast<float>(target.width),
          static_cast<float>(target.height),
          pass.clear_depth.depth,
          pass.clear_depth.depth
        };
        ID3D11DeviceContext_RSSetViewports(list, 1, &plane);
        ID3D11DeviceContext_RSSetScissorRects(list, 1, area);
        ID3D11DeviceContext_Draw(list, 6, 0);
        begin_target(pass.target, {{}, false});
      }
    }
    auto const&    rect = pass.viewport;
    D3D11_VIEWPORT vp{0, 0, static_cast<float>(target.width), static_cast<float>(target.height), 0, 1};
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
    D3D11_RECT const clip_rect{pass_clip.left, pass_clip.top, pass_clip.right, pass_clip.bottom};
    ID3D11DeviceContext_RSSetViewports(list, 1, &vp);
    ID3D11DeviceContext_RSSetScissorRects(list, 1, &clip_rect);
    auto active_clip = pass_clip;
    auto set_clip    = [&](Region desired) {
      if (desired == active_clip) return;
      active_clip = desired;
      D3D11_RECT const scissor{desired.left, desired.top, desired.right, desired.bottom};
      ID3D11DeviceContext_RSSetScissorRects(list, 1, &scissor);
    };
    SubtractionRun run;
    auto           clamp_before = [&](blend_mode next) {
      if (target.format != pixel_format::rgba16_float || !run.finish_before(next)) return;
      active_clip = pass_clip;  // The full-surface clamp restores the pass scissor.
      Constants zero{};
      zero.pixel_scale[3] = -1;
      D3D11_VIEWPORT const full{0, 0, static_cast<float>(target.width), static_cast<float>(target.height), 0, 1};
      D3D11_RECT           clip{0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height)};
      ID3D11DeviceContext_RSSetViewports(list, 1, &full);
      ID3D11DeviceContext_RSSetScissorRects(list, 1, &clip);
      ID3D11DeviceContext_IASetPrimitiveTopology(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      bind(floor_key(samples), {}, zero);
      ID3D11DeviceContext_DrawInstanced(list, 6, 1, 0, 0);
      if (rect.right > rect.left && rect.bottom > rect.top) {
        auto c = clamp_region(rect, {target.width, target.height});
        clip   = {c.left, c.top, c.right, c.bottom};
        ID3D11DeviceContext_RSSetViewports(list, 1, &vp);
        ID3D11DeviceContext_RSSetScissorRects(list, 1, &clip);
      }
    };
    for (auto const& draw: pass.meshes) {
      clamp_before(draw.blend);
      auto const& mesh = meshes[draw.mesh.index];
      Constants   values{pass.camera.projection, math::mul(draw.world, pass.camera.view)};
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
      bind(mesh_key(draw, samples).for_target(target.format), draw.texture, values);
      auto*              vb     = mesh.resource.get();
      constexpr unsigned stride = sizeof(Vertex3d), offset = 0;
      ID3D11DeviceContext_IASetVertexBuffers(list, 0, 1, &vb, &stride, &offset);
      ID3D11DeviceContext_IASetIndexBuffer(list, mesh.indices.get(), DXGI_FORMAT_R32_UINT, 0);
      ID3D11DeviceContext_DrawIndexed(list, mesh.count, 0, 0);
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
        ID3D11DeviceContext_RSSetViewports(list, 1, &fixed);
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
      bind(draw_key(draw, samples).for_target(target.format), draw.texture, values, draw.shader);
      if (!draw.instances.empty()) {
        ID3D11DeviceContext_IASetPrimitiveTopology(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        stream(cursor, draw.instances);
        ID3D11DeviceContext_DrawInstanced(list, 6, static_cast<unsigned>(draw.instances.size()), 0, 0);
        ++stats.sprite_draws;
        stats.sprite_instances += draw.instances.size();
        continue;
      }
      if (!draw.skin.empty()) stream(cursor, draw.skin);
      else if (!reuse) stream(cursor, draw.stream());
      auto const type = draw.primitive == topology::triangles      ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST
                      : draw.primitive == topology::triangle_strip ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP
                      : draw.primitive == topology::points         ? D3D_PRIMITIVE_TOPOLOGY_POINTLIST
                                                                   : D3D_PRIMITIVE_TOPOLOGY_LINELIST;
      ID3D11DeviceContext_IASetPrimitiveTopology(list, type);
      if (!draw.indices.empty()) {
        ID3D11DeviceContext_IASetIndexBuffer(list, index_buffer.get(), DXGI_FORMAT_R16_UINT, index_offset);
        ID3D11DeviceContext_DrawIndexed(list, static_cast<unsigned>(draw.indices.size()), 0, draw.base_vertex);
        index_offset += static_cast<unsigned>(draw.indices.size_bytes());
      } else
        ID3D11DeviceContext_DrawInstanced(
          list, static_cast<unsigned>(draw.skin.empty() ? draw.stream().size() : draw.skin.size()), 1, 0, 0
        );
      if (far_plane) ID3D11DeviceContext_RSSetViewports(list, 1, &vp);
    }
    set_clip(pass_clip);
    ID3D11DeviceContext_IASetPrimitiveTopology(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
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
      bind(sprite_key(draw, samples).for_target(target.format), draw.texture, values, draw.shader);
      stream(cursor, draw.instances);
      ID3D11DeviceContext_DrawInstanced(list, 6, static_cast<unsigned>(draw.instances.size()), 0, 0);
      ++stats.sprite_draws;
      stats.sprite_instances += draw.instances.size();
    }
    clamp_before(blend_mode::opaque);
    backdrop = {};
    end_target(pass.target);
  }

  auto record(PresentPass const& pass) -> void {
    auto& source = *find(pass.source);
    auto& target = *destination(pass.destination);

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
    D3D11_VIEWPORT const viewport{rect.x, rect.y, rect.width, rect.height, 0.f, 1.f};
    auto*                list = context.get();
    ID3D11DeviceContext_RSSetViewports(list, 1, &viewport);
    D3D11_RECT const full_rect{0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height)};
    ID3D11DeviceContext_RSSetScissorRects(list, 1, &full_rect);
    set_hdr(values, pass.config, target.format, stats.display_hdr);
    bind(
      PipelineKey{stream_kind::present, blend_mode::opaque, target.output().samples}.for_target(target.format),
      {pass.source.index, pass.source.generation},
      values
    );
    ID3D11DeviceContext_DrawInstanced(list, 6, 1, 0, 0);
    end_target(pass.destination);
  }
};

D3d11Backend::D3d11Backend()                                           = default;
D3d11Backend::~D3d11Backend()                                          = default;
D3d11Backend::D3d11Backend(D3d11Backend&&) noexcept                    = default;
auto D3d11Backend::operator=(D3d11Backend&&) noexcept -> D3d11Backend& = default;

auto D3d11Backend::initialize(DeviceConfig const& config) -> status {
  if (config.window && (!config.width || !config.height)) return bad_argument;
  if (impl_ && impl_->initialized) return bad_argument;
  impl_ = std::make_unique<Impl>();
  if (!impl_->setup(config)) return unavailable;
  impl_->initialized = true;
  return {};
}

auto D3d11Backend::resize(std::uint32_t width, std::uint32_t height) -> status {
  if (!impl_ || !impl_->initialized || !width || !height) return bad_argument;
  auto& d = *impl_;
  if (!d.swap.get()) return {};
  if (!d.idle()) return unavailable;
  d.back = {};
  if (
    !d.check(
      configure_swap(d.swap.get(), d.requested_hdr, d.target_window, back_count, width, height, d.swap_flags(), d.stats)
    )
    || !d.acquire({width, height})
  )
    return unavailable;
  return {};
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

auto D3d11Backend::supports_texture(pixel_format format) const -> bool {
  auto const native = sampled_format(format);
  if (!impl_ || !impl_->initialized || !native) return false;
  UINT flags{};
  return SUCCEEDED(ID3D11Device_CheckFormatSupport(impl_->device.get(), native, &flags))
      && (flags & D3D11_FORMAT_SUPPORT_TEXTURE2D)
      && (flags & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE);
}

auto D3d11Backend::create_textures(std::span<TextureUpload const> uploads) -> result<std::vector<TextureHandle>> {
  return upload_sequence(*this, uploads);
}

auto D3d11Backend::create_texture(
  std::uint32_t              width,
  std::uint32_t              height,
  pixel_format               format,
  std::span<std::byte const> rgba,
  TextureDesc                desc
) -> result<TextureHandle> {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto&      d      = *impl_;
  auto const native = sampled_format(format);
  if (!native || ((compressed(format) || format == pixel_format::rgba16_float) && !supports_texture(format)))
    return std::unexpected(error::unsupported_format);
  if (!valid_chain(format, width, height, desc.levels, rgba.size(), desc.generate_mipmaps)) return bad_argument;
  // Direct3D requires a block-aligned base level. Tail levels may be smaller than a block.
  if (compressed(format) && (width % 4 || height % 4)) return std::unexpected(error::unsupported_format);
  auto const           levels = desc.generate_mipmaps ? std::bit_width(std::ranges::max(width, height)) : desc.levels;
  D3D11_TEXTURE2D_DESC info{
    width, height, levels, 1, native, {1, 0},
         D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0
  };
  std::vector<D3D11_SUBRESOURCE_DATA> data(levels);
  std::vector<std::vector<std::byte>> chain(levels);
  for (unsigned i = 0; i < levels; ++i) {
    if (!desc.generate_mipmaps) {
      auto const level = mip_layout(format, width, height);
      data[i]          = {rgba.data(), level.row_pitch, static_cast<UINT>(level.slice_size)};
      rgba             = rgba.subspan(level.slice_size);
      width            = std::ranges::max(1u, width / 2);
      height           = std::ranges::max(1u, height / 2);
      continue;
    }
    auto const channels = format == pixel_format::r8_unorm ? 1u : 4u;
    if (i) {
      chain[i] = next_level(rgba, {width, height}, channels);
      rgba     = chain[i];
      width    = std::ranges::max(1u, width / 2);
      height   = std::ranges::max(1u, height / 2);
    }
    data[i] = {rgba.data(), width * channels, 0};
  }
  Surface item;
  item.format = format;
  item.width  = info.Width;
  item.height = info.Height;
  if (
    !d.check(ID3D11Device_CreateTexture2D(d.device.get(), &info, data.data(), item.resource.put()))
    || !d.check(ID3D11Device_CreateShaderResourceView(
      d.device.get(), reinterpret_cast<ID3D11Resource*>(item.resource.get()), nullptr, item.srv.put()
    ))
  )
    return unavailable;
  auto const index = insert(d.surfaces, std::move(item));
  ++d.stats.texture_uploads;
  return TextureHandle{index, d.surfaces[index].generation};
}

auto D3d11Backend::create_shader(shader::Program const& program) -> result<ShaderHandle> {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (program.techniques.empty()) return bad_argument;
  for (auto const& tech: program.techniques) {
    if (tech.passes.empty()) return bad_argument;
    for (auto const& pass: tech.passes)
      if ((pass.vertex.empty() && pass.pixel.empty()) || pass.cbuffer_size > 65536 || pass.cbuffer_size % 16)
        return bad_argument;
  }

  auto&  d = *impl_;
  Effect item;
  item.program = program;
  item.stages.resize(program.techniques.size());
  for (std::size_t t = 0; t < program.techniques.size(); ++t)
    item.stages[t].resize(program.techniques[t].passes.size());
  auto const cleanup_unused_parameters = [&] {
    std::erase_if(d.parameters, [](auto const& entry) { return entry.second.refs == 0; });
  };
  for (auto const& tech: program.techniques)
    for (auto const& pass: tech.passes) {
      if (pass.cbuffer_size) {
        auto& cb = d.parameters[pass.cbuffer_size];
        if (!cb.buffer.get() && !d.buffer(cb.buffer, pass.cbuffer_size, D3D11_BIND_CONSTANT_BUFFER)) {
          cleanup_unused_parameters();
          return unavailable;
        }
      }
    }
  auto address = [](shader::address_mode mode) {
    if (mode == shader::address_mode::wrap) return D3D11_TEXTURE_ADDRESS_WRAP;
    if (mode == shader::address_mode::mirror) return D3D11_TEXTURE_ADDRESS_MIRROR;
    if (mode == shader::address_mode::border) return D3D11_TEXTURE_ADDRESS_BORDER;
    if (mode == shader::address_mode::mirror_once) return D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
    return D3D11_TEXTURE_ADDRESS_CLAMP;
  };
  for (unsigned i = 0; i < shader_slots; ++i) {
    auto const& state = program.samplers[i];
    auto        desc  = default_sampler;
    desc.AddressU     = address(state.u);
    desc.AddressV     = address(state.v);
    desc.AddressW     = desc.AddressU;
    desc.Filter       = state.anisotropic
                        ? D3D11_FILTER_ANISOTROPIC
                        : static_cast<D3D11_FILTER>(
                            (state.min_linear ? 16u : 0u) | (state.mag_linear ? 4u : 0u) | (state.mip_linear ? 1u : 0u)
                          );
    desc.ComparisonFunc = D3D11_COMPARISON_ALWAYS;
    desc.MaxAnisotropy  = state.anisotropic ? 16u : 1u;
    desc.MaxLOD         = state.mip_enabled ? D3D11_FLOAT32_MAX : 0;
    if (!d.check(ID3D11Device_CreateSamplerState(d.device.get(), &desc, item.samplers[i].put()))) {
      cleanup_unused_parameters();
      return unavailable;
    }
  }
  for (auto const& tech: program.techniques)
    for (auto const& pass: tech.passes)
      if (pass.cbuffer_size) ++d.parameters[pass.cbuffer_size].refs;
  unsigned index{};
  while (index < d.effects.size() && !d.effects[index].program.techniques.empty()) ++index;
  if (index == d.effects.size()) d.effects.emplace_back();
  item.generation  = d.effects[index].generation;
  d.effects[index] = std::move(item);
  return ShaderHandle{index, d.effects[index].generation};
}

auto D3d11Backend::destroy_shader(ShaderHandle handle) -> status {
  if (!impl_ || !impl_->valid_shader(handle)) return bad_handle;
  return impl_->enqueue(resource_kind::effect, handle.index, impl_->effects[handle.index].retiring);
}

auto D3d11Backend::create_mesh(std::span<Vertex3d const> vertices, std::span<std::uint32_t const> indices)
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
  auto& d = *impl_;

  Mesh item;
  item.count = static_cast<unsigned>(indices.size());
  if (
    !d.buffer(item.resource, static_cast<unsigned>(vertices.size_bytes()), D3D11_BIND_VERTEX_BUFFER, vertices.data())
    || !d.buffer(item.indices, static_cast<unsigned>(indices.size_bytes()), D3D11_BIND_INDEX_BUFFER, indices.data())
  )
    return unavailable;
  auto const index = insert(d.meshes, std::move(item));
  ++d.stats.mesh_uploads;
  return MeshHandle{index, d.meshes[index].generation};
}

auto D3d11Backend::destroy_mesh(MeshHandle handle) -> status {
  if (!impl_ || !impl_->valid_mesh(handle)) return bad_handle;
  return impl_->enqueue(resource_kind::mesh, handle.index, impl_->meshes[handle.index].retiring);
}

auto D3d11Backend::create_render_target(std::uint32_t width, std::uint32_t height) -> result<RenderTargetHandle> {
  return create_render_target({width, height});
}

auto D3d11Backend::create_render_target(RenderTargetDesc desc) -> result<RenderTargetHandle> {
  if (target_format(encoding(desc.format)) != desc.format) return bad_argument;
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (desc.sample_count != 1 && desc.sample_count != 4) return bad_argument;
  auto& d = *impl_;

  if (!desc.width || !desc.height || desc.width > 16384 || desc.height > 16384) return bad_argument;
  Surface item;
  item.width   = desc.width;
  item.height  = desc.height;
  item.format  = desc.format;
  item.samples = desc.sample_count;
  item.target  = true;
  D3D11_TEXTURE2D_DESC info{
    desc.width,
    desc.height,
    1,
    1,
    dx_format(desc.format),
    {1, 0},
    D3D11_USAGE_DEFAULT,
    D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
    0,
    0
  };
  auto* dev = d.device.get();
  if (!d.check(ID3D11Device_CreateTexture2D(dev, &info, nullptr, item.resource.put()))) return unavailable;
  auto* color = reinterpret_cast<ID3D11Resource*>(item.resource.get());
  if (!d.check(ID3D11Device_CreateShaderResourceView(dev, color, nullptr, item.srv.put()))) return unavailable;
  info.SampleDesc.Count = item.samples;
  if (item.samples == 4) {
    info.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (!d.check(ID3D11Device_CreateTexture2D(dev, &info, nullptr, item.multisample.put()))) return unavailable;
    color = reinterpret_cast<ID3D11Resource*>(item.multisample.get());
  }
  if (!d.check(ID3D11Device_CreateRenderTargetView(dev, color, nullptr, item.view.put()))) return unavailable;
  if (desc.with_depth) {
    Com<ID3D11Texture2D> depth;
    info.Format    = depth_format;
    info.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (
      !d.check(ID3D11Device_CreateTexture2D(dev, &info, nullptr, depth.put()))
      || !d.check(ID3D11Device_CreateDepthStencilView(
        dev, reinterpret_cast<ID3D11Resource*>(depth.get()), nullptr, item.depth.put()
      ))
    )
      return unavailable;
  }
  auto const index = insert(d.surfaces, std::move(item));
  return RenderTargetHandle{index, d.surfaces[index].generation};
}

auto D3d11Backend::render_target_texture(RenderTargetHandle target) const -> result<TextureHandle> {
  if (!impl_ || !impl_->find(target)) return bad_handle;
  return TextureHandle{target.index, target.generation};
}

auto D3d11Backend::destroy_texture(TextureHandle texture) -> status {
  if (!impl_) return bad_handle;
  return impl_->retire(texture);
}

auto D3d11Backend::destroy_render_target(RenderTargetHandle target) -> status {
  if (!impl_) return bad_handle;
  return impl_->retire(target);
}

auto D3d11Backend::retirement_backlog() -> RetirementBacklog {
  if (!impl_) return {};
  auto& d = *impl_;

  // Entries follow queue submission order. Probe only the completed prefix, without a flush or wait.
  auto const first = std::ranges::partition_point(d.retired, [&](auto const& item) { return d.signalled(item); });
  RetirementBacklog result{
    static_cast<std::size_t>(first - d.retired.begin()), static_cast<std::size_t>(d.retired.end() - first)
  };

  return result;
}

auto D3d11Backend::pending_retirements() const noexcept -> std::size_t { return impl_ ? impl_->retired.size() : 0; }

auto D3d11Backend::wait_idle() -> status {
  if (!impl_ || !impl_->initialized || !impl_->idle()) return unavailable;
  return {};
}

auto D3d11Backend::drain_retired_step() -> bool {
  if (!impl_ || !impl_->ready()) return false;

  auto const& entry = impl_->retired.front();
  impl_->release_resource(entry.kind, entry.index);
  impl_->retired.pop_front();
  ++impl_->stats.retired_resources;
  return true;
}

auto D3d11Backend::submit(RenderFrame const& frame) -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (auto result = submit_inverse(*this, *impl_, frame)) return *result;
  auto&       d = *impl_;
  std::size_t index_bytes{};
  auto        bytes = validate_frame(d, frame, &index_bytes);
  if (!bytes) return std::unexpected(bytes.error());
  for (auto const& pass: frame.passes) {
    auto& target = *d.destination(pass.target);
    if (
      target.depth.get()
      && pass.clear_depth.enabled
      && pass.clear_rect != Region{}
      && !d.prepare({stream_kind::present, blend_mode::opaque, target.samples, false, true})
    )
      return unavailable;
  }
  if (!d.upload(frame, {.vertex = *bytes, .index = index_bytes})) return unavailable;
  auto& timer = d.timers[d.timer_index];
  if (frame.samples && !frame.tag.extra)
    for (auto& entry: d.timers) entry.prepare(d.device.get());
  auto const          measuring = frame.samples && timer.begin(d.context.get(), *frame.samples);
  Impl::StreamOffsets offsets{};
  for (auto const& pass: frame.passes) d.record(pass, offsets);
  for (auto const& pass: frame.presents) d.record(pass);
  if (measuring) {
    timer.end(d.context.get(), frame.tag);
    d.timer_index = (d.timer_index + 1) % d.timers.size();
  }
  if (!d.check(ID3D11Device_GetDeviceRemovedReason(d.device.get()))) return unavailable;
  return {};
}

auto D3d11Backend::extra_ready(bool pending, bool) noexcept -> bool {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return false;
  auto& d = *impl_;

  return !pending || (d.latency && WaitForSingleObject(d.latency, 0) == WAIT_OBJECT_0);
}

auto D3d11Backend::present_extra() noexcept -> result<bool> {
  auto& d = *impl_;
  if (!d.swap.get()) return true;
  auto const flags = DXGI_PRESENT_DO_NOT_WAIT | (d.vsync_off && d.tearing ? DXGI_PRESENT_ALLOW_TEARING : 0);
  auto const hr    = IDXGISwapChain3_Present(d.swap.get(), d.vsync_off ? 0 : 1, flags);
  if (hr == DXGI_ERROR_WAS_STILL_DRAWING || hr == DXGI_STATUS_OCCLUDED) return false;
  if (!d.check(hr)) return std::unexpected(error::platform_unavailable);
  return true;
}

auto D3d11Backend::wait_for_frame() -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (impl_->latency) {
    if (WaitForSingleObject(impl_->latency, INFINITE) != WAIT_OBJECT_0) return unavailable;
  } else if (!impl_->idle()) return unavailable;
  return {};
}

auto D3d11Backend::present() -> status {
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

auto D3d11Backend::read_pixels(RenderTargetHandle target, ReadbackSize size, std::vector<std::uint8_t>& out) -> status {
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  auto& d = *impl_;
  auto* s = d.find(target);
  if (!s) return bad_handle;

  D3D11_TEXTURE2D_DESC info{
    s->width, s->height, 1, 1, dx_format(s->format), {1, 0},
         D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0
  };
  Com<ID3D11Texture2D> staging;
  if (!d.check(ID3D11Device_CreateTexture2D(d.device.get(), &info, nullptr, staging.put()))) return unavailable;
  auto* dst  = reinterpret_cast<ID3D11Resource*>(staging.get());
  auto* list = d.context.get();
  ID3D11DeviceContext_CopyResource(list, dst, reinterpret_cast<ID3D11Resource*>(s->resource.get()));
  D3D11_MAPPED_SUBRESOURCE mapped{};
  auto const               stride = std::size_t{s->width} * (s->format == pixel_format::rgba16_float ? 8u : 4u);
  out.resize(stride * s->height);
  if (!d.check(ID3D11DeviceContext_Map(list, dst, 0, D3D11_MAP_READ, 0, &mapped))) return unavailable;
  for (unsigned y = 0; y < s->height; ++y)
    std::ranges::copy_n(
      static_cast<std::uint8_t const*>(mapped.pData) + std::size_t{mapped.RowPitch} * y,
      static_cast<std::ptrdiff_t>(stride),
      out.data() + stride * y
    );
  ID3D11DeviceContext_Unmap(list, dst, 0);
  size.width  = s->width;
  size.height = s->height;
  return {};
}

auto
D3d11Backend::readback_rgba16f(RenderTargetHandle target, unsigned& width, unsigned& height, std::vector<float>& out)
  -> status {
  auto* s = impl_ ? impl_->find(target) : nullptr;
  if (!s) return bad_handle;
  if (s->format != pixel_format::rgba16_float) return bad_argument;
  std::vector<std::uint8_t> bytes;
  if (auto ok = read_pixels(target, {.width = width, .height = height}, bytes); !ok) return ok;
  unpack_float(bytes, out);
  return {};
}

auto D3d11Backend::readback_rgba(
  RenderTargetHandle         target,
  unsigned&                  width,
  unsigned&                  height,
  std::vector<std::uint8_t>& out
) -> status {
  if (auto ok = read_pixels(target, {.width = width, .height = height}, out); !ok) return ok;
  convert_readback(impl_->find(target)->format, out);
  return {};
}

auto D3d11Backend::telemetry() const -> FrameTelemetry {
  if (!impl_) return {};
  auto stats                = impl_->stats;
  stats.pending_retirements = impl_->retired.size();
  if (auto* info = impl_->info.get()) stats.debug_error_count = ID3D11InfoQueue_GetNumStoredMessages(info);
  return stats;
}

auto simulate_d3d11_query_failure_for_test(D3d11Backend& backend) noexcept -> void {
  if (backend.impl_) backend.impl_->fail_queries_for_test = true;
}
}  // namespace engine::graphics
