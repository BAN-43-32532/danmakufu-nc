#include <cstdio>
#include "RenderObject.hpp"
import std;
#include "../gstd/Order.hpp"
#include "../gstd/FrameProfile.hpp"
#include "Texture.hpp"
using namespace directx;

namespace {
// Only inspect driver availability. Power policy remains under driver control.
auto probe_nvapi() -> void {
  auto module = LoadLibraryExW(L"nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!module) return;
  using query_type               = void* (*)(unsigned);
  using call_type                = int    (*)();
  auto                     query = std::bit_cast<query_type>(GetProcAddress(module, "nvapi_QueryInterface"));
  if (query) {
    auto init   = std::bit_cast<call_type>(query(0x0150e828u));
    auto unload = std::bit_cast<call_type>(query(0xd22bdd7eu));
    if (init && unload && init() == 0) unload();
  }
  FreeLibrary(module);
}

} // namespace

GraphicsSession::GraphicsSession():GraphicsHost({
  [](std::wstring const& text){gstd::RuntimeFailure::report(text);},
  [](std::string const& text,bool warn){
    auto message=gstd::StringUtility::ConvertMultiToWide(text,CP_UTF8);
    if(warn)gstd::Logger::WriteWarn(message);
    else gstd::Logger::WriteTop(message);
  },
  [](std::size_t passes){woo::Order::mark(woo::Order::submit,passes);},
  []{return woo::Profile::get()!=nullptr;},probe_nvapi,
  std::getenv("DNH_RENDER_DRILL")!=nullptr,std::getenv("DNH_PROFILE_PROBE")!=nullptr}){}

auto GraphicsSession::capture(gfx::RenderTargetHandle handle,std::wstring const& path,RECT const* rect,bool report) -> bool {
  flush();
  engine::image::Image image;
  {
    woo::Part part(woo::Profile::readback);
    if(!readback(handle,image,rect?std::optional{region(*rect)}:std::nullopt))return false;
  }
  if(!path.empty()){
    woo::Part part(woo::Profile::write_bmp);
    if(!save_bitmap(path,image))return false;
  }
  if(!report)return true;
  std::string summary;
  bool ok=report_capture(image,summary);
  std::fputs(summary.c_str(), stdout);
  std::fflush(stdout);
  return ok;
}

auto GraphicsSession::draw(
  int                    type,
  int                    count,
  void const*            vertices,
  std::span<short const> indices,
  Texture*               texture,
  int                    format,
  bool                   sprite
) -> void {
  draw_data(type, count, vertices, indices, texture ? texture->SharedData().get() : nullptr, format, sprite);
}

auto GraphicsSession::draw_data(int type, int count, void const* vertices, std::span<short const> indices,
                                TextureData const* texture, int format, bool sprite) -> void {
  if (!active() || count <= 0) return;
  auto delayed = texture && !texture->loaded() ? texture->asset() : nullptr;
  auto const& owner = !texture || delayed || !texture->loaded() ? delayed : texture->image;
  woo::Order::mark(woo::Order::draw,type,count);
  engine::session::submit(*this,{static_cast<engine::session::Primitive>(type),count,vertices,indices,format,sprite,
                   filter==DirectGraphics::MODE_TEXTURE_FILTER_LINEAR},owner);
}
