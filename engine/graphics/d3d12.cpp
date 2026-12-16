module;
#include <initguid.h>

// Instantiate the SDK interface identifiers in this translation unit only.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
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
#include <map>
#include <memory>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include <windows.h>

module dnh.engine.graphics;
import dnh.engine.math;
import dnh.engine.shader;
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
  std::uint64_t              alignment{};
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
  std::unique_ptr<Surface> depth, multisample;
  unsigned                 samples{1}, levels{1};

  auto output() -> Surface& { return multisample ? *multisample : *this; }

  auto finish(ID3D12GraphicsCommandList* list) -> void {
    if (!multisample) return;
    multisample->transition(list, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
    transition(list, D3D12_RESOURCE_STATE_RESOLVE_DEST);
    ID3D12GraphicsCommandList_ResolveSubresource(
      list, resource.get(), 0, multisample->resource.get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM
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

constexpr char shader[] = R"(
cbuffer Scene : register(b0) {
 row_major float4x4 projection;
 row_major float4x4 model_view;
 uint4 control;
 float4 fog_color;
 float4 options;
};
Texture2D atlas : register(t0);
SamplerState point_clamp : register(s8);
SamplerState linear_clamp : register(s9);
SamplerState anisotropic_wrap : register(s10);
SamplerState point_wrap : register(s11);
SamplerState linear_wrap : register(s12);

struct Vertex {
 float4 position : SV_Position;
 float2 uv : TEXCOORD;
 float4 color : COLOR;
 nointerpolation uint mode : TEXCOORD1;
 float fog : TEXCOORD2;
};
Vertex vs_main(float3 pos:POSITION,float2 uv:TEXCOORD,float4 color:COLOR){
 Vertex v;
 v.position=mul(float4(pos,1),projection);
 v.uv=uv;
 v.color=color.bgra;
 v.mode=control.x;
 v.fog=0;
 if(options.w>0){float4 eye=mul(float4(pos,1),model_view);v.fog=saturate((eye.z-options.x)*options.y);}
 return v;
}
float2 corner(uint id){
 return float2(id==1 || id>=4,id==2 || id==3 || id==5);
}
Vertex vs_sprite(uint id:SV_VertexID,float3 pos:POSITION,float2 size:TEXCOORD0,float3 anchor:TEXCOORD1,
 float4 rect:TEXCOORD2,float4 color:COLOR0,uint mode:TEXCOORD3,float4 bottom:COLOR1){
 float2 t=corner(id);
 float2 d=t*size-anchor.xy;
 float s,c;
 sincos(anchor.z,s,c);
 pos.xy+=float2(c*d.x-s*d.y,s*d.x+c*d.y);
 Vertex v=vs_main(pos,lerp(rect.xy,rect.zw,t),mode==3?lerp(color,bottom,t.y):color);
 v.mode=mode;
 return v;
}
Vertex vs_mesh(float3 pos:POSITION,float2 uv:TEXCOORD,float4 color:COLOR){
 float4 eye=mul(float4(pos,1),model_view);
 Vertex v=vs_main(pos,uv,color);
 v.position=mul(eye,projection);
 v.fog=saturate((eye.z-options.x)*options.y);
 return v;
}
float4 sample_atlas(float2 uv) {
 if(control.y==0) return atlas.Sample(point_clamp,uv);
 if(control.y==1) return atlas.Sample(linear_clamp,uv);
 if(control.y==3) return atlas.Sample(point_wrap,uv);
 if(control.y==4) return atlas.Sample(linear_wrap,uv);
 return atlas.Sample(anisotropic_wrap,uv);
}
bool passes_alpha(float alpha) {
 uint op=control.w>>1;
 if(op==0 || op==8)return true;
 float a=round(saturate(alpha)*255), ref=round(options.z*255);
 if(op==2)return a<ref;
 if(op==3)return a==ref;
 if(op==4)return a<=ref;
 if(op==5)return a>ref;
 if(op==6)return a!=ref;
 if(op==7)return a>=ref;
 return false;
}
float4 ps_main(Vertex v):SV_Target{
 float4 result=v.color;
 if(v.mode!=0){
 float4 texel=sample_atlas(v.uv);
 if(v.mode>=2) result.a*=texel.r;
 else {
 if(control.z==2)result.a=1;
 if(control.z==1)texel.rgb=texel.a>0?texel.rgb/texel.a:0;
 result*=texel;
 }
 }
 result.rgb=lerp(result.rgb,fog_color.rgb,v.fog);
 if((control.w&1)!=0)result.rgb*=result.a;
 if(!passes_alpha(result.a))discard;
 return result;
}

struct SkinOutput {float4 position:SV_Position;float4 diffuse:COLOR;float2 uv:TEXCOORD0;float fog:FOG;};
float4 ps_skin(SkinOutput v):SV_Target{
 float4 result=v.diffuse;
 if(control.x!=0)result*=sample_atlas(v.uv);
 if(!passes_alpha(result.a))discard;
 result.rgb=lerp(result.rgb,fog_color.rgb,saturate(1-v.fog)*options.w);
 return result;
}
struct Screen {float4 position:SV_Position;float2 uv:TEXCOORD;};
Screen vs_present(uint id:SV_VertexID){
 Screen v;
 v.uv=corner(id);
 v.position=float4(v.uv*float2(2,-2)+float2(-1,1),0,1);
 return v;
}
float4 linear_sample(float2 uv){return atlas.SampleLevel(linear_clamp,uv,0);}
float4 cubic(float t){
 float t2=t*t,t3=t*t2;
 return float4(-t+2*t2-t3,2-5*t2+3*t3,t+4*t2-3*t3,-t2+t3)*0.5;
}
float4 resample(float2 uv,float2 size){
 if(control.x==0)return linear_sample(uv);
 if(control.x==1)return atlas.SampleLevel(point_clamp,uv,0);
 float2 p=uv*size;
 if(control.x==2){
 float2 delta=frac(p)-0.5;
 float2 scale=max(1,options.xy);
 float2 edge=0.5-0.5/scale;
 return linear_sample((floor(p)+0.5+(delta-clamp(delta,-edge,edge))*scale)/size);
 }
 p-=0.5;
 float4 wx=cubic(frac(p.x)),wy=cubic(frac(p.y)),sum=0;
 [unroll] for(int y=0;y<4;++y)
 [unroll] for(int x=0;x<4;++x)
 sum+=wx[x]*wy[y]*linear_sample((floor(p)+float2(x,y)-0.5)/size);
 return saturate(sum);
}
float luma(float3 c){return dot(c,float3(0.299,0.587,0.114));}
float3 antialias(float2 uv,float2 step_uv,float3 center){
 float nw=luma(linear_sample(uv-step_uv).rgb);
 float ne=luma(linear_sample(uv+step_uv*float2(1,-1)).rgb);
 float sw=luma(linear_sample(uv+step_uv*float2(-1,1)).rgb);
 float se=luma(linear_sample(uv+step_uv).rgb);
 float lo=min(luma(center),min(min(nw,ne),min(sw,se)));
 float hi=max(luma(center),max(max(nw,ne),max(sw,se)));
 if(hi-lo<max(0.0312,hi*0.125))return center;
 float2 dir=float2(sw+se-nw-ne,nw+sw-ne-se);
 float norm=min(abs(dir.x),abs(dir.y))+max((nw+ne+sw+se)/32,1.0/128);
 dir=clamp(dir/norm,-8,8)*step_uv;
 float3 a=(linear_sample(uv-dir/6).rgb+linear_sample(uv+dir/6).rgb)*0.5;
 float3 b=a*0.5+(linear_sample(uv-dir*0.5).rgb+linear_sample(uv+dir*0.5).rgb)*0.25;
 return luma(b)<lo || luma(b)>hi?a:b;
}
// FidelityFX CAS cross kernel, with a per-channel contrast limit.
float3 sharpen(float2 uv,float2 step_uv,float3 center){
 float3 n=linear_sample(uv-float2(0,step_uv.y)).rgb;
 float3 s=linear_sample(uv+float2(0,step_uv.y)).rgb;
 float3 e=linear_sample(uv+float2(step_uv.x,0)).rgb;
 float3 w=linear_sample(uv-float2(step_uv.x,0)).rgb;
 float3 lo=min(center,min(min(n,s),min(e,w)));
 float3 hi=max(center,max(max(n,s),max(e,w)));
 float3 amp=sqrt(saturate(min(lo,1-hi)/max(hi,0.00001)));
 float3 weight=-amp/lerp(8,5,options.z);
 return saturate((center+weight*(n+s+e+w))/(1+4*weight));
}
float4 ps_present(Screen v):SV_Target{
 uint w,h;
 atlas.GetDimensions(w,h);
 float2 size=float2(w,h);
 float4 color=resample(v.uv,size);
 if(control.y!=0)color.rgb=antialias(v.uv,1/size,color.rgb);
 if(control.z!=0)color.rgb=sharpen(v.uv,1/size,color.rgb);
 return color;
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
  constexpr D3D12_BLEND_OP operations[]{
    D3D12_BLEND_OP_ADD, D3D12_BLEND_OP_SUBTRACT, D3D12_BLEND_OP_REV_SUBTRACT, D3D12_BLEND_OP_MIN, D3D12_BLEND_OP_MAX
  };
  auto const spec = blend_spec(mode);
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

constexpr auto blends = []() consteval {
  std::array<D3D12_RENDER_TARGET_BLEND_DESC, blend_count> states;
  for (unsigned i = 0; i < blend_count; ++i) states[i] = blend_state(static_cast<blend_mode>(i));
  return states;
}();
enum class stream_kind : std::uint8_t { triangles, sprites, mesh, present };

struct PipelineKey {
  stream_kind kind{};
  blend_mode  blend{};
  unsigned    samples{1};
  bool        test{}, write{};
  cull_mode   cull{};
  unsigned    technique{}, pass{};
  topology    primitive{};
  bool        skin{}, legacy{};
  auto        operator<=>(PipelineKey const&) const = default;
};

struct Effect {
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
  Com<IDXGIFactory4>                              factory;
  Com<ID3D12Device>                               device;
  Com<ID3D12InfoQueue>                            info;
  Queue                                           graphics, copy;
  Com<IDXGISwapChain3>                            swap;
  HANDLE                                          latency{};
  bool                                            tearing{};
  std::array<Surface, back_count>                 buffers;
  Descriptors                                     srv, rtv, visible, dsv;
  std::vector<Effect>                             effects;
  std::vector<Mesh>                               meshes;
  Com<ID3D12RootSignature>                        root;
  std::map<PipelineKey, Com<ID3D12PipelineState>> pipelines;
  std::array<Com<ID3DBlob>, 4>                    vertex_code;
  Com<ID3DBlob>                                   pixel_code, present_code;
  std::vector<Page>                               pages;
  std::vector<Surface>                            surfaces;
  std::deque<Retirement>                          retired;
  clock_type::time_point                          previous{};
  std::array<std::int64_t, 120>                   intervals{}, sorted_intervals{};
  std::array<float, 4>                            clear_color{};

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
    if (
      (!config.enable_debug_layer
       || FAILED(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_IDXGIFactory4, factory.address())))
      && !check(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))
    )
      return false;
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
      auto const length = WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, nullptr, 0, nullptr, nullptr);
      if (length > 0) {
        stats.adapter_name.resize(static_cast<std::size_t>(length));
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, stats.adapter_name.data(), length, nullptr, nullptr);
        stats.adapter_name.pop_back();
      }
      stats.is_warp = warp;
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
      std::vector<D3D12_MESSAGE_SEVERITY> errors{D3D12_MESSAGE_SEVERITY_ERROR, D3D12_MESSAGE_SEVERITY_CORRUPTION};
      D3D12_INFO_QUEUE_FILTER             filter{};
      filter.AllowList.NumSeverities = 2;
      filter.AllowList.pSeverityList = errors.data();
      if (!check(ID3D12InfoQueue_PushStorageFilter(info.get(), &filter))) return false;
    }
    return true;
  }

  auto make_root(Com<ID3D12RootSignature>& output, shader::Program const* program = nullptr) -> bool {
    D3D12_DESCRIPTOR_RANGE            range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, program ? shader_slots : 1u, 0, 0, 0};
    std::vector<D3D12_ROOT_PARAMETER> params(program ? 3u : 2u);
    params[0].ParameterType                   = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants                       = {0, 0, 44};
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
    for (unsigned i = 0; i < 5; ++i) samplers[i].ShaderRegister = shader_slots + i;
    if (program) {
      samplers.insert(samplers.begin(), shader_slots, sampler);
      params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
      params[2].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_CBV;
      params[2].Descriptor       = {1, 0};
      constexpr auto address     = [](shader::address_mode mode) {
        if (mode == shader::address_mode::wrap) return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        if (mode == shader::address_mode::mirror) return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
        return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
      };
      for (unsigned i = 0; i < shader_slots; ++i) {
        auto const& state     = program->samplers[i];
        auto&       item      = samplers[i];
        item                  = sampler;
        item.ShaderRegister   = i;
        item.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        item.AddressU         = address(state.u);
        item.AddressV         = address(state.v);
        item.Filter           = static_cast<D3D12_FILTER>(
          (state.min_linear ? 16u : 0u) | (state.mag_linear ? 4u : 0u) | (state.mip_linear ? 1u : 0u)
        );
        if (!state.mip_enabled) item.MaxLOD = 0;
      }
    }
    D3D12_ROOT_SIGNATURE_DESC signature{
      program ? 3u : 2u,
      params.data(),
      program ? shader_slots + 5u : 5u,
      samplers.data(),
      D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
    };
    Com<ID3DBlob> blob;
    if (!check(D3D12SerializeRootSignature(&signature, D3D_ROOT_SIGNATURE_VERSION_1, blob.put(), nullptr)))
      return false;
    auto const data = binary(blob.get());
    return check(ID3D12Device_CreateRootSignature(
      device.get(), 0, data.pShaderBytecode, data.BytecodeLength, IID_ID3D12RootSignature, output.address()
    ));
  }

  Com<ID3DBlob> skin_code;

  auto pipeline() -> bool {
    if (!check(compile("ps_skin", "ps_5_0", skin_code))) return false;
    if (
      !make_root(root)
      || !check(compile("ps_main", "ps_5_0", pixel_code))
      || !check(compile("ps_present", "ps_5_0", present_code))
    )
      return false;
    constexpr char const* entries[]{"vs_main", "vs_sprite", "vs_mesh", "vs_present"};
    for (unsigned i = 0; i < vertex_code.size(); ++i)
      if (!check(compile(entries[i], "vs_5_0", vertex_code[i]))) return false;
    for (unsigned i = 0; i < blend_count; ++i)
      if (!prepare({stream_kind::triangles, static_cast<blend_mode>(i)})) return false;
    return true;
  }

  auto valid_shader(ShaderHandle h) const -> bool {
    return h.index < effects.size()
        && h.generation == effects[h.index].generation
        && !effects[h.index].retiring
        && effects[h.index].root.get();
  }

  auto prepare(PipelineKey key, ShaderBinding const& binding = {}) -> bool {
    if (static_cast<unsigned>(key.blend) >= blends.size() || key.cull > cull_mode::back) return false;
    auto* effect  = binding.shader.generation ? &effects[binding.shader.index] : nullptr;
    auto& cache   = effect ? effect->pipelines : pipelines;
    key.technique = binding.technique;
    key.pass      = binding.pass;
    if (cache.contains(key)) return true;
    constexpr auto                            instance = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
    static constexpr D3D12_INPUT_ELEMENT_DESC sprites[]{
      {"POSITION", 0,    DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, instance, 1},
      {"TEXCOORD", 0,       DXGI_FORMAT_R32G32_FLOAT, 0, 12, instance, 1},
      {"TEXCOORD", 1,    DXGI_FORMAT_R32G32B32_FLOAT, 0, 20, instance, 1},
      {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, instance, 1},
      {   "COLOR", 0,                   color_format, 0, 48, instance, 1},
      {"TEXCOORD", 3,            DXGI_FORMAT_R8_UINT, 0, 52, instance, 1},
      {   "COLOR", 1,                   color_format, 0, 56, instance, 1}
    };
    constexpr auto                            vertex = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
    static constexpr D3D12_INPUT_ELEMENT_DESC mesh[]{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, vertex, 0},
      {"TEXCOORD", 0,    DXGI_FORMAT_R32G32_FLOAT, 0, 24, vertex, 0},
      {   "COLOR", 0,                color_format, 0, 32, vertex, 0}
    };
    static constexpr D3D12_INPUT_ELEMENT_DESC layout[]{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0,    DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {   "COLOR", 0,                color_format, 0, 20, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}
    };
    constexpr D3D12_DEPTH_STENCILOP_DESC face{
      D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS
    };
    constexpr auto                     off = blends[0];
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{
      .pRootSignature = effect ? effect->root.get() : root.get(),
      .VS             = binary(vertex_code[static_cast<unsigned>(key.kind)].get()),
      .PS             = binary(key.kind == stream_kind::present ? present_code.get() : pixel_code.get()),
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
    if (key.kind == stream_kind::sprites) desc.InputLayout = {sprites, 7};
    static constexpr D3D12_INPUT_ELEMENT_DESC skin_layout[]{
      {    "POSITION", 0,    DXGI_FORMAT_R32G32B32_FLOAT, 0,  0, vertex, 0},
      { "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, vertex, 0},
      {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 28, vertex, 0},
      {      "NORMAL", 0,    DXGI_FORMAT_R32G32B32_FLOAT, 0, 44, vertex, 0},
      {    "TEXCOORD", 0,       DXGI_FORMAT_R32G32_FLOAT, 0, 56, vertex, 0}
    };
    if (key.skin) {
      desc.InputLayout = {skin_layout, 5};
      desc.PS          = binary(skin_code.get());
    }
    if (key.primitive == topology::lines) desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
    if (key.primitive == topology::points) desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    if (key.kind == stream_kind::mesh) desc.InputLayout = {mesh, 3};
    if (key.kind == stream_kind::present) desc.InputLayout = {};
    desc.BlendState.RenderTarget[0] = blends[static_cast<unsigned>(key.blend)];
    if (
      key.legacy
      && (key.blend == blend_mode::alpha || key.blend == blend_mode::add_argb || key.blend == blend_mode::subtract)
    )
      desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
    desc.SampleDesc.Count                  = key.samples;
    desc.RasterizerState.MultisampleEnable = key.samples > 1;
    constexpr D3D12_CULL_MODE modes[]{D3D12_CULL_MODE_NONE, D3D12_CULL_MODE_FRONT, D3D12_CULL_MODE_BACK};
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
    if (!check(ID3D12Device_CreateGraphicsPipelineState(device.get(), &desc, IID_ID3D12PipelineState, state.address())))
      return false;
    cache.emplace(key, std::move(state));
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
      || !check(dsv.create(device.get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, capacity))
      || !check(
        visible.create(device.get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, capacity * ring_size * shader_slots, true)
      )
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
    if (alloc.SizeInBytes == UINT64_MAX || !alloc.Alignment) return check(E_INVALIDARG);
    auto const alignment = s.samples > 1 ? std::uint64_t{D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT} : tile;
    s.tiles              = (alloc.SizeInBytes + alignment - 1) / alignment;
    for (s.page = 0; s.page < pages.size(); ++s.page) {
      auto const& page = pages[s.page];
      if (page.target != s.target || page.alignment != alignment) continue;
      s.offset = page.find(s.tiles);
      if (s.offset < page.used.size()) break;
    }
    if (s.page == pages.size()) {
      Page page;
      page.target    = s.target;
      page.alignment = alignment;
      page.used.resize(std::max<std::size_t>(16uz * 1024 * 1024 / alignment, s.tiles));
      D3D12_HEAP_DESC heap{
        page.used.size() * alignment,
        {D3D12_HEAP_TYPE_DEFAULT, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 1, 1},
        alignment,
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
          s.offset * alignment,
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

  auto free_range(Surface& s) -> void {
    if (!s.resource.get()) return;
    s.resource.reset();
    std::fill_n(pages[s.page].used.data() + s.offset, s.tiles, 0);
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

  static auto mesh_key(DrawMesh3d const& draw, unsigned samples) -> PipelineKey {
    return {stream_kind::mesh, draw.blend, samples, draw.depth_test, draw.depth_write, draw.cull};
  }

  static auto draw_key(Draw2d const& draw, unsigned samples) -> PipelineKey {
    return {
      stream_kind::triangles,
      draw.blend,
      samples,
      draw.depth_test,
      draw.depth_write,
      draw.cull,
      0,
      0,
      draw.primitive,
      !draw.skin.empty(),
      draw.legacy_blend
    };
  }

  // Resolve t0 identically when validating and when copying SRVs.
  static auto sampled_texture(ShaderBinding const& binding, TextureHandle fallback, unsigned slot) -> TextureHandle {
    auto t = binding.textures[slot];
    return slot == 0 && !t.generation ? fallback : t;
  }

  auto validate(RenderFrame const& frame) -> result<std::size_t> {
    std::size_t bytes{};
    unsigned    draws{};
    for (auto const& pass: frame.passes) {
      auto* surface = destination(pass.target);
      if (!surface) return bad_handle;
      auto const samples       = surface->output().samples;
      auto const valid_texture = [&](TextureHandle t) {
        if (t == TextureHandle{}) return true;
        auto* source = find(t);
        return source && source != surface;
      };
      auto const validate_binding = [&](ShaderBinding const& binding, TextureHandle fallback) -> status {
        if (binding.shader == ShaderHandle{}) {
          if (
            binding.technique
            || binding.pass
            || !binding.cbuffer_bytes.empty()
            || std::ranges::any_of(binding.textures, [](auto h) { return h != TextureHandle{}; })
          )
            return bad_argument;
          return {};
        }
        if (!valid_shader(binding.shader)) return bad_handle;
        for (unsigned i = 0; i < shader_slots; ++i)
          if (!valid_texture(sampled_texture(binding, fallback, i))) return bad_handle;
        auto const& techniques = effects[binding.shader.index].program.techniques;
        if (binding.technique >= techniques.size()) return bad_argument;
        auto const& passes = techniques[binding.technique].passes;
        if (binding.pass >= passes.size() || binding.cbuffer_bytes.size() != passes[binding.pass].cbuffer_size)
          return bad_argument;
        bytes += 255 + binding.cbuffer_bytes.size();
        return {};
      };
      auto const append = [&](auto const& data) {
        auto const size = data.size() * sizeof(data.front());
        if (!size || size > UINT_MAX || ++draws > capacity) return false;
        bytes += size;
        return true;
      };
      if (surface->depth && pass.clear_depth.enabled && !(pass.clear_depth.depth >= 0 && pass.clear_depth.depth <= 1))
        return bad_argument;
      for (auto const& draw: pass.meshes) {
        if (!valid_mesh(draw.mesh) || !valid_texture(draw.texture)) return bad_handle;
        if (
          ++draws > capacity
          || draw.sampler > sampler_mode::linear_wrap
          || ((draw.depth_test || draw.depth_write) && !surface->depth)
          || (draw.fog_enable && pass.fog.enabled && !(pass.fog.end > pass.fog.start))
        )
          return bad_argument;
        if (!prepare(mesh_key(draw, samples))) return unavailable;
      }
      for (auto const& draw: pass.draws) {
        if (!valid_texture(draw.texture)) return bad_handle;
        if (
          draw.comparison < alpha_compare::never
          || draw.comparison > alpha_compare::always
          || !std::isfinite(draw.alpha_threshold)
        )
          return bad_argument;
        if (
          draw.primitive > topology::points
          || draw.sampler > sampler_mode::linear_wrap
          || ((draw.depth_test || draw.depth_write) && !surface->depth)
        )
          return bad_argument;
        auto const group = draw.primitive == topology::triangles ? 3u : draw.primitive == topology::lines ? 2u : 1u;
        if (draw.skin.empty()) {
          if (draw.vertices.size() % group || !append(draw.vertices)) return bad_argument;
        } else if (draw.skin.size() % group || !draw.shader.shader.generation || !append(draw.skin))
          return bad_argument;
        if (auto ok = validate_binding(draw.shader, draw.texture); !ok) return std::unexpected(ok.error());
        if (!prepare(draw_key(draw, samples), draw.shader)) return unavailable;
      }
      for (auto const& draw: pass.sprites) {
        if (!valid_texture(draw.texture)) return bad_handle;
        if (
          !append(draw.instances) || draw.sampler > sampler_mode::linear_wrap || draw.scope > alpha_scope::premultiplied
        )
          return bad_argument;
        for (auto const& item: draw.instances)
          if (
            item.mode > sprite_mode::gradient_glyph
            || (item.mode != sprite_mode::solid && !draw.texture.generation && !draw.shader.shader.generation)
          )
            return bad_argument;
        if (auto ok = validate_binding(draw.shader, draw.texture); !ok) return std::unexpected(ok.error());
        if (!prepare({stream_kind::sprites, draw.blend, samples}, draw.shader)) return unavailable;
      }
    }
    for (auto const& pass: frame.presents) {
      auto* out = destination(pass.destination);
      if (!out || !find(pass.source) || pass.source == pass.destination) return bad_handle;
      if (
        ++draws > capacity
        || pass.config.filter > present_filter::bicubic_lanczos
        || pass.config.aa > present_aa::fxaa
        || !std::isfinite(pass.config.cas_sharpness)
      )
        return bad_argument;
      if (!prepare({stream_kind::present, blend_mode::opaque, out->output().samples})) return unavailable;
    }
    return bytes;
  }

  struct Cursor {
    std::size_t    offset;
    unsigned       descriptor;
    Surface const* active{};
  };

  struct Constants {
    math::Mat4              projection{}, model_view{};
    std::array<unsigned, 4> control{};
    math::Color             fog{};
    std::array<float, 4>    options{};
  };

  static_assert(sizeof(Constants) == 44 * sizeof(float));

  auto bind(
    Cursor&              cursor,
    PipelineKey          key,
    TextureHandle        texture,
    Constants const&     values,
    ShaderBinding const& binding = {}
  ) -> void {
    auto&      slot       = graphics.current();
    auto*      list       = slot.commands.get();
    auto*      effect     = binding.shader.generation ? &effects[binding.shader.index] : nullptr;
    auto const descriptor = cursor.descriptor;
    ID3D12GraphicsCommandList_SetGraphicsRootSignature(list, effect ? effect->root.get() : root.get());
    for (unsigned i = 0; i < (effect ? shader_slots : 1u); ++i) {
      auto const t = sampled_texture(binding, texture, i);
      assert(!t.generation || &surfaces[t.index] != cursor.active);
      if (t.generation)
        surfaces[t.index].transition(
          list, effect ? D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
        );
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
        std::memcpy(slot.mapped + cursor.offset, binding.cbuffer_bytes.data(), binding.cbuffer_bytes.size());
        ID3D12GraphicsCommandList_SetGraphicsRootConstantBufferView(
          list, 2, ID3D12Resource_GetGPUVirtualAddress(slot.upload.get()) + cursor.offset
        );
        cursor.offset += binding.cbuffer_bytes.size();
      }
    }
    ID3D12GraphicsCommandList_SetGraphicsRootDescriptorTable(list, 1, visible.gpu(descriptor));
    ID3D12GraphicsCommandList_SetGraphicsRoot32BitConstants(list, 0, 44, &values, 0);
    auto& cache = effect ? effect->pipelines : pipelines;
    ID3D12GraphicsCommandList_SetPipelineState(list, cache.at(key).get());
  }

  auto upload(Cursor& cursor, auto const& items) -> void {
    auto&          slot   = graphics.current();
    constexpr auto stride = sizeof(items.front());
    auto const     bytes  = items.size() * stride;
    std::memcpy(slot.mapped + cursor.offset, items.data(), bytes);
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
    D3D12_VIEWPORT const viewport{0, 0, static_cast<float>(target.width), static_cast<float>(target.height), 0, 1};
    D3D12_RECT const     rect{0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height)};
    ID3D12GraphicsCommandList_RSSetViewports(list, 1, &viewport);
    ID3D12GraphicsCommandList_RSSetScissorRects(list, 1, &rect);
    return view;
  }

  auto end_target(RenderTargetHandle handle) -> void {
    auto* list   = graphics.current().commands.get();
    auto& target = *destination(handle);
    if (handle.generation) target.finish(list);
    else target.transition(list, D3D12_RESOURCE_STATE_PRESENT);
  }

  auto record(RenderPass const& pass, Cursor& cursor) -> void {
    auto* list               = graphics.current().commands.get();
    auto& target             = *destination(pass.target);
    cursor.active            = &target;
    auto const       samples = target.output().samples;
    auto const&      r       = pass.clear_rect;
    D3D12_RECT const region{r.left, r.top, r.right, r.bottom};
    auto const*      area = r.right > r.left && r.bottom > r.top ? &region : nullptr;
    auto const       view = begin_target(pass.target, pass.clear, area);
    auto const&      rect = pass.viewport;
    D3D12_VIEWPORT   vp{0, 0, static_cast<float>(target.width), static_cast<float>(target.height), 0, 1};
    if (rect.right > rect.left && rect.bottom > rect.top) {
      vp = {
        static_cast<float>(rect.left),
        static_cast<float>(rect.top),
        static_cast<float>(rect.right - rect.left),
        static_cast<float>(rect.bottom - rect.top),
        0,
        1
      };
      D3D12_RECT const clip{rect.left, rect.top, rect.right, rect.bottom};
      ID3D12GraphicsCommandList_RSSetViewports(list, 1, &vp);
      ID3D12GraphicsCommandList_RSSetScissorRects(list, 1, &clip);
    }

    auto const depth = dsv.cpu(pass.target.index);
    if (target.depth) {
      target.depth->transition(list, D3D12_RESOURCE_STATE_DEPTH_WRITE);
      if (pass.clear_depth.enabled)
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
    for (auto const& draw: pass.meshes) {
      auto const& mesh = meshes[draw.mesh.index];
      attach_depth(draw.depth_test || draw.depth_write);
      Constants values{pass.camera.projection, math::mul(draw.world, pass.camera.view)};
      values.control = {
        draw.texture.generation != 0,
        static_cast<unsigned>(draw.sampler),
        0,
        draw.blend == blend_mode::premultiplied_alpha
      };
      if (draw.fog_enable && pass.fog.enabled) {
        values.fog     = pass.fog.color;
        values.options = {pass.fog.start, 1 / (pass.fog.end - pass.fog.start), 0, 0};
      }
      bind(cursor, mesh_key(draw, samples), draw.texture, values);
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
    for (auto const& draw: pass.draws) {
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
      values.control = {
        draw.glyph ? 2u : static_cast<unsigned>(draw.texture.generation != 0),
        static_cast<unsigned>(draw.sampler),
        draw.legacy_blend
            && (draw.blend == blend_mode::opaque || draw.blend == blend_mode::add_rgb || draw.blend == blend_mode::multiply || draw.blend == blend_mode::shadow)
          ? 2u
          : 0u,
        0
      };
      if (draw.projected && draw.fog.enabled && draw.fog.end != draw.fog.start) {
        values.fog     = draw.fog.color;
        values.options = {draw.fog.start, 1 / (draw.fog.end - draw.fog.start), 0, 1};
      }
      if (draw.alpha_threshold >= 0) {
        values.options[2] = draw.alpha_threshold;
        values.control[3] = static_cast<unsigned>(draw.comparison) << 1u;
      }
      bind(cursor, draw_key(draw, samples), draw.texture, values, draw.shader);
      if (draw.skin.empty()) upload(cursor, draw.vertices);
      else upload(cursor, draw.skin);
      auto const type = draw.primitive == topology::triangles ? D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST
                      : draw.primitive == topology::points    ? D3D_PRIMITIVE_TOPOLOGY_POINTLIST
                                                              : D3D_PRIMITIVE_TOPOLOGY_LINELIST;
      ID3D12GraphicsCommandList_IASetPrimitiveTopology(list, type);
      ID3D12GraphicsCommandList_DrawInstanced(
        list, static_cast<unsigned>(draw.skin.empty() ? draw.vertices.size() : draw.skin.size()), 1, 0, 0
      );
      if (far_plane) ID3D12GraphicsCommandList_RSSetViewports(list, 1, &vp);
    }
    ID3D12GraphicsCommandList_IASetPrimitiveTopology(list, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    attach_depth(false);
    for (auto const& draw: pass.sprites) {
      Constants values{projection};
      values.control = {
        0,
        static_cast<unsigned>(draw.sampler),
        draw.scope == alpha_scope::premultiplied,
        draw.blend == blend_mode::premultiplied_alpha
      };
      bind(cursor, {stream_kind::sprites, draw.blend, samples}, draw.texture, values, draw.shader);
      upload(cursor, draw.instances);
      ID3D12GraphicsCommandList_DrawInstanced(list, 6, static_cast<unsigned>(draw.instances.size()), 0, 0);
      ++stats.sprite_draws;
      stats.sprite_instances += draw.instances.size();
    }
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
    auto const w = static_cast<float>(source.width), h = static_cast<float>(source.height);
    auto const dw = static_cast<float>(target.width), dh = static_cast<float>(target.height);
    auto       scale   = std::min(dw / w, dh / h);
    auto const integer = pass.config.filter == present_filter::integer_nearest;
    if (integer && scale >= 1) scale = std::floor(scale);
    auto const           x = (dw - w * scale) * 0.5f, y = (dh - h * scale) * 0.5f;
    D3D12_VIEWPORT const viewport{integer ? std::floor(x) : x, integer ? std::floor(y) : y, w * scale, h * scale, 0, 1};
    auto*                list = graphics.current().commands.get();
    ID3D12GraphicsCommandList_RSSetViewports(list, 1, &viewport);
    Constants values;
    values.control = {
      static_cast<unsigned>(pass.config.filter), pass.config.aa == present_aa::fxaa, pass.config.enable_cas, 0
    };
    values.options = {scale, scale, std::clamp(pass.config.cas_sharpness, 0.f, 1.f), 0};
    bind(
      cursor,
      {stream_kind::present, blend_mode::opaque, target.output().samples},
      {pass.source.index, pass.source.generation},
      values
    );
    ID3D12GraphicsCommandList_DrawInstanced(list, 6, 1, 0, 0);
    end_target(pass.destination);
  }
};

D3d12Backend::D3d12Backend()                                           = default;
D3d12Backend::~D3d12Backend()                                          = default;
D3d12Backend::D3d12Backend(D3d12Backend&&) noexcept                    = default;
auto D3d12Backend::operator=(D3d12Backend&&) noexcept -> D3d12Backend& = default;

auto D3d12Backend::probe(DeviceConfig const& config) -> bool {
  Com<IDXGIFactory4> factory;
  if (FAILED(CreateDXGIFactory2(0, IID_IDXGIFactory4, factory.address()))) return false;
  Com<IDXGIAdapter1> adapter;
  auto const         supported = [&]() {
    return SUCCEEDED(
      D3D12CreateDevice(reinterpret_cast<IUnknown*>(adapter.get()), D3D_FEATURE_LEVEL_11_0, IID_ID3D12Device, nullptr)
    );
  };
  if (!config.prefer_warp) {
    for (unsigned i = 0; SUCCEEDED(IDXGIFactory4_EnumAdapters1(factory.get(), i, adapter.put())); ++i)
      if (supported()) return true;
  }
  return SUCCEEDED(IDXGIFactory4_EnumWarpAdapter(factory.get(), IID_IDXGIAdapter1, adapter.address())) && supported();
}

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
  std::span<std::byte const> rgba,
  TextureDesc                desc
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
  auto const channels = format == pixel_format::r8_unorm ? 1u : 4u;
  if (!width || !height || width > 16384 || height > 16384 || rgba.size() != std::size_t{width} * height * channels)
    return bad_argument;
  auto const levels = desc.generate_mipmaps ? std::bit_width(std::max(width, height)) : 1u;
  auto       handle = d.allocate(width, height, native, false, levels);
  if (!handle) return handle;
  auto&                                           surface = d.surfaces[handle->index];
  std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(levels);
  D3D12_RESOURCE_DESC const                       resource_desc = ID3D12Resource_GetDesc(surface.resource.get());
  UINT64                                          total{};
  ID3D12Device_GetCopyableFootprints(
    d.device.get(), &resource_desc, 0, levels, 0, layouts.data(), nullptr, nullptr, &total
  );
  if (!d.check(d.copy.begin(d.device.get(), total))) {
    d.release(handle->index);
    return unavailable;
  }
  auto& slot = d.copy.current();
  surface.activate(slot.commands.get());
  auto                   dst = subresource(surface);
  std::vector<std::byte> previous;
  for (unsigned level = 0; level < levels; ++level) {
    auto const& layout = layouts[level];
    auto const& fp     = layout.Footprint;
    if (level) {
      auto const&            parent = layouts[level - 1].Footprint;
      // Partition odd dimensions as well, so the last row and column contribute.
      std::vector<std::byte> filtered(std::size_t{fp.Width} * fp.Height * channels);
      for (unsigned y = 0; y < fp.Height; ++y)
        for (unsigned x = 0; x < fp.Width; ++x) {
          auto const left = x * parent.Width / fp.Width, right = (x + 1) * parent.Width / fp.Width;
          auto const top = y * parent.Height / fp.Height, bottom = (y + 1) * parent.Height / fp.Height;
          auto const count = (right - left) * (bottom - top);
          for (unsigned c = 0; c < channels; ++c) {
            unsigned sum{};
            for (auto j = top; j < bottom; ++j)
              for (auto i = left; i < right; ++i)
                sum += std::to_integer<unsigned>(rgba[(j * parent.Width + i) * channels + c]);
            filtered[(y * fp.Width + x) * channels + c] = static_cast<std::byte>((sum + count / 2) / count);
          }
        }
      previous = std::move(filtered);
      rgba     = previous;
    }
    auto const row = std::size_t{fp.Width} * channels;
    for (unsigned y = 0; y < fp.Height; ++y)
      std::memcpy(slot.mapped + layout.Offset + std::size_t{y} * fp.RowPitch, rgba.data() + row * y, row);
    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource        = slot.upload.get();
    src.Type             = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint  = layout;
    dst.SubresourceIndex = level;
    ID3D12GraphicsCommandList_CopyTextureRegion(slot.commands.get(), &dst, 0, 0, 0, &src, nullptr);
  }
  if (!d.check(d.copy.execute())) {
    d.release(handle->index);
    return unavailable;
  }
  return handle;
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
  if (!impl_->make_root(root, &program)) return unavailable;
  auto&    slots = impl_->effects;
  unsigned index = 0;
  while (index < slots.size() && slots[index].root.get()) ++index;
  if (index == slots.size()) slots.emplace_back();
  auto& effect   = slots[index];
  effect.program = program;
  effect.root    = std::move(root);
  return ShaderHandle{index, effect.generation};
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
    || vertices.size_bytes() > UINT_MAX
    || indices.size_bytes() > UINT_MAX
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
  std::memcpy(slot.mapped, vertices.data(), vertices.size_bytes());
  std::memcpy(slot.mapped + vertices.size_bytes(), indices.data(), indices.size_bytes());
  ID3D12GraphicsCommandList_CopyBufferRegion(slot.commands.get(), resource.get(), 0, slot.upload.get(), 0, total);
  if (!d.check(d.copy.execute())) return unavailable;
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
  if (!impl_ || !impl_->initialized || impl_->stats.device_removed) return unavailable;
  if (desc.sample_count != 1 && desc.sample_count != 4) return bad_argument;
  auto& d = *impl_;
  auto  h = d.allocate(desc.width, desc.height, color_format, true);
  if (!h) return std::unexpected(h.error());
  auto&      s      = d.surfaces[h->index];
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
    (desc.sample_count == 4 && !attach(s.multisample, color_format))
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

auto D3d12Backend::drain_retired_step() -> bool {
  if (!impl_ || !impl_->ready()) return false;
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
  Impl::Cursor cursor{0, static_cast<unsigned>(q.serial % ring_size) * capacity * shader_slots};
  for (auto const& pass: frame.passes) d.record(pass, cursor);
  for (auto const& pass: frame.presents) d.record(pass, cursor);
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
    auto& sorted                                  = d.sorted_intervals;
    sorted                                        = d.intervals;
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
