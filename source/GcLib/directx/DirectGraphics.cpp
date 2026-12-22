#include "DirectGraphics.hpp"
import std;

#include "Texture.hpp"

using namespace gstd;
using namespace directx;

/**********************************************************
//DirectGraphicsConfig
**********************************************************/
DirectGraphicsConfig::DirectGraphicsConfig()
{
	bShowWindow_ = true;
	widthScreen_ = 800;
	heightScreen_ = 600;
	bWindowed_ = true;
	bUseRef_ = false;
	colorMode_ = COLOR_MODE_32BIT;
	bUseTripleBuffer_ = true;
	bUseWaitTimer_ = false;
}
DirectGraphicsConfig::~DirectGraphicsConfig()
{
}

/**********************************************************
//DirectGraphics
**********************************************************/
DirectGraphics* DirectGraphics::thisBase_ = NULL;

DirectGraphics::DirectGraphics()
{
hAttachedWindow_=nullptr;
	camera_ = new DxCamera();
	camera2D_ = new DxCamera2D();
}
DirectGraphics::~DirectGraphics()
{
	Logger::WriteTop(L"DirectGraphics: Finalizing.");


	thisBase_ = NULL;
	Logger::WriteTop(L"DirectGraphics: Finalized.");
}

bool DirectGraphics::Initialize(HWND hWnd) { return this->Initialize(hWnd, config_); }

bool DirectGraphics::Initialize(HWND hWnd, DirectGraphicsConfig& config) {
  if (thisBase_) return false;
  config_                      = config;
  hAttachedWindow_             = hWnd;
  modeScreen_                  = SCREENMODE_WINDOW;
  engine::session::Extent logical{config.GetScreenWidth(),config.GetScreenHeight()};
 RECT r{0,0,logical.width,logical.height};
 if(hWnd&&!GetClientRect(hWnd,&r))return false;
 if(!session.open(hWnd,logical,{int(r.right),int(r.bottom)}))return false;
  thisBase_ = this;
  camera2D_->Reset();
  if (rendering()) _InitializeDeviceState();
  return true;
}

void DirectGraphics::_ReleaseDxResource() {
  for (auto l: listListener_) l->ReleaseDirectGraphics();
}

void DirectGraphics::_RestoreDxResource() {
  for (auto l: listListener_) l->RestoreDirectGraphics();
  _InitializeDeviceState();
}

void DirectGraphics::_Restore() {
  textureTarget_ = NULL;
  session.reset_targets();
  _ReleaseDxResource();
  ++session.recoveries;
  if (!session.start()) return;
  _RestoreDxResource();
}

void DirectGraphics::_InitializeDeviceState() {
  session.reset_state(camera_->GetMatrixLookAtLH());
}
auto DirectGraphics::resize(unsigned w, unsigned h, float dpi) -> void {
  session.dpi = dpi;
  session.resize(w, h);
  if (session.failed) _Restore();
}

void DirectGraphics::AddDirectGraphicsListener(DirectGraphicsListener* listener) {
  std::list<DirectGraphicsListener*>::iterator itr;
  for (itr = listListener_.begin(); itr != listListener_.end(); itr++) {
    if ((*itr) == listener) return;
  }
  listListener_.push_back(listener);
}

void DirectGraphics::RemoveDirectGraphicsListener(DirectGraphicsListener* listener) {
  std::list<DirectGraphicsListener*>::iterator itr;
  for (itr = listListener_.begin(); itr != listListener_.end(); itr++) {
    if ((*itr) != listener) continue;
    listListener_.erase(itr);
    break;
  }
}

void DirectGraphics::BeginScene(bool bClear) {
  if (bClear) ClearRenderTarget();

  camera_->UpdateDeviceWorldViewMatrix();
}

void DirectGraphics::EndScene(bool screenshot, bool present) {
  // Offscreen passes stay ordered in the current frame. A snapshot flushes its own readback.
  if (textureTarget_ != NULL) return;

  if (screenshot) {
    SYSTEMTIME stamp{};
    GetLocalTime(&stamp);
    auto name = StringUtility::Format(
      L"screenshot-%04d%02d%02d-%02d%02d%02d-%03d.bmp",
      stamp.wYear,
      stamp.wMonth,
      stamp.wDay,
      stamp.wHour,
      stamp.wMinute,
      stamp.wSecond,
      stamp.wMilliseconds
    );
    SaveBackSurfaceToFile(PathProperty::GetModuleDirectory() + name);
  }
  if(!session.finish(present))_Restore();
}
void DirectGraphics::ClearRenderTarget(){
 auto r=session.viewport;session.clear_area({r.X,r.Y,r.X+r.Width,r.Y+r.Height});
}
void DirectGraphics::ClearRenderTarget(RECT r){session.clear_area(session.region(r));}
auto DirectGraphics::clear_depth() -> void {
  auto& p               = session.pass();
  p.clear_depth.enabled = true;
  p.clear_rect          = p.viewport;
}

void DirectGraphics::SetRenderTarget(ref_count_ptr<Texture> texture) {
  auto image=texture!=NULL?texture->asset():nullptr;
 if((texture!=NULL&&!image)||!session.select_target(image))return gstd::RuntimeFailure::report(L"Invalid render target");
  textureTarget_ = texture;
  _InitializeDeviceState();
}

void DirectGraphics::SetLightingEnable(bool b) { session.lighting = b; }

void DirectGraphics::SetSpecularEnable(bool b) { session.specular = b; }

void DirectGraphics::SetCullingMode(DWORD mode) { session.cull = mode; }

void DirectGraphics::SetShadingMode(DWORD mode) { session.shade = mode; }

void DirectGraphics::SetZBufferEnable(bool b) { session.depth = b; }

void DirectGraphics::SetZWriteEnalbe(bool b) { session.write_depth = b; }

void DirectGraphics::SetAlphaTest(bool enabled, DWORD ref, D3DCMPFUNC func) {
  session.threshold = enabled ? (ref & 0xffu) / 255.f : -1.f;
  if (enabled) session.comparison = static_cast<gfx::alpha_compare>(func);
}

void DirectGraphics::SetBlendMode(DWORD mode, int) {
  session.set_blend(mode);
}

void DirectGraphics::SetFillMode(DWORD mode) { session.fill = mode; }

void DirectGraphics::SetFogEnable(bool b) { session.fog.enabled = b; }

bool DirectGraphics::IsFogEnable() { return session.fog.enabled; }

void DirectGraphics::SetVertexFog(bool b, D3DCOLOR color, float start, float end) {
  session.set_fog(b,color,{start,end});
}

void DirectGraphics::SetPixelFog(bool, D3DCOLOR, float, float) {}

void DirectGraphics::SetTextureFilter(DWORD mode, int) {
  session.set_filter(mode);
}

DWORD DirectGraphics::GetTextureFilter(int) { return session.filter; }

void DirectGraphics::SetDirectionalLight(D3DVECTOR& dir) { session.light.direction = dir; }

void DirectGraphics::SetViewPort(int x, int y, int width, int height) { session.set_viewport({x,y,width,height}); }

void DirectGraphics::ResetViewPort() { SetViewPort(0, 0, GetScreenWidth(), GetScreenHeight()); }

int DirectGraphics::GetScreenWidth() { return config_.GetScreenWidth(); }

int DirectGraphics::GetScreenHeight() { return config_.GetScreenHeight(); }

// Keep the logical backbuffer and the client-space mouse transform in sync.
RECT DirectGraphics::GetPresentationRect() {
  RECT client{};
  if (!hAttachedWindow_ || !GetClientRect(hAttachedWindow_, &client)) return {};
  auto r=session.presentation_rect({int(client.right),int(client.bottom)});
 return {r.left,r.top,r.right,r.bottom};
}
double DirectGraphics::GetScreenWidthRatio() {
  auto r = GetPresentationRect();
  return hAttachedWindow_ ? double(r.right - r.left) / config_.GetScreenWidth() : 1;
}

double DirectGraphics::GetScreenHeightRatio() {
  auto r = GetPresentationRect();
  return hAttachedWindow_ ? double(r.bottom - r.top) / config_.GetScreenHeight() : 1;
}

POINT DirectGraphics::GetMousePosition() {
  auto  r = GetPresentationRect();
  POINT pos{};
  if (IsRectEmpty(&r) || !GetCursorPos(&pos) || !ScreenToClient(hAttachedWindow_, &pos)) return {};
  auto point=session.screen_point(session.region(r),{float(pos.x),float(pos.y)});
 return {point[0],point[1]};
}
auto DirectGraphics::save_surface(Texture* target, std::wstring const& path, RECT const* rect) -> bool {
  if (!rendering()) return false;
  auto image = target->asset();
  session.resolve(image);
  return image && image->target && session.capture(image->rt, path, rect);
}

void DirectGraphics::SaveBackSurfaceToFile(std::wstring path) {
  if (rendering() && !session.capture(session.canvas, path, nullptr)) Logger::WriteWarn(L"Screenshot failed");
}

bool DirectGraphics::IsPixelShaderSupported(int major, int minor) {
  return rendering() && (major < 3 || (major == 3 && minor == 0));
}

/**********************************************************
//DxCamera
**********************************************************/
DxCamera::DxCamera()=default;
DxCamera::~DxCamera()=default;
void DxCamera::Reset(){reset();}
woo::Vec3 DxCamera::GetCameraPosition(){return position();}
woo::Mat4 DxCamera::GetMatrixLookAtLH(){return view();}
void DxCamera::UpdateDeviceWorldViewMatrix(){
    if(auto* g=DirectGraphics::GetBase())g->session.view=view();
}
void DxCamera::SetProjectionMatrix(float w,float h,float n,float f){
    if(DirectGraphics::GetBase())set_projection(w,h,n,f);
}
void DxCamera::UpdateDeviceProjectionMatrix(){
    if(auto* g=DirectGraphics::GetBase())g->session.projection=matProjection_;
}
woo::Vec2 DxCamera::TransformCoordinateTo2D(woo::Vec3 pos){
    auto* g=DirectGraphics::GetBase();
    auto& s=g->session;
    engine::session::Extent size{g->GetConfigData().GetScreenWidth(),g->GetConfigData().GetScreenHeight()};
    return g->rendering()?world_to_screen(pos,size,s.view,s.projection):world_to_screen(pos,size,view(),matProjection_);
}
DxCamera2D::DxCamera2D()=default;
DxCamera2D::~DxCamera2D()=default;
void DxCamera2D::Reset(){
    auto* g=DirectGraphics::GetBase();
    reset({g->GetScreenWidth(),g->GetScreenHeight()},posReset_==NULL?std::nullopt:std::optional{*posReset_.GetPointer()});
}
woo::Vec2 DxCamera2D::GetLeftTopPosition(){return origin();}
woo::Vec2 DxCamera2D::GetLeftTopPosition(woo::Vec2 p,double r){return GetLeftTopPosition(p,r,r);}
woo::Vec2 DxCamera2D::GetLeftTopPosition(woo::Vec2 p,double x,double y){
    auto* g=DirectGraphics::GetBase();
    return left_top(p,x,y,{0,0,g->GetScreenWidth(),g->GetScreenHeight()});
}
woo::Vec2 DxCamera2D::GetLeftTopPosition(woo::Vec2 p,double x,double y,RECT r){
    return left_top(p,x,y,{int(r.left),int(r.top),int(r.right-r.left),int(r.bottom-r.top)});
}
woo::Mat4 DxCamera2D::GetMatrix(){return matrix();}
