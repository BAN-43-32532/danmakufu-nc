#include "DirectGraphics.hpp"
#include <chrono>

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
	Logger::WriteTop(L"DirectGraphics：終了開始");


	thisBase_ = NULL;
	Logger::WriteTop(L"DirectGraphics：終了完了");
}

bool DirectGraphics::Initialize(HWND hWnd) { return this->Initialize(hWnd, config_); }

bool DirectGraphics::Initialize(HWND hWnd, DirectGraphicsConfig& config) {
  if (thisBase_) return false;
  config_                      = config;
  hAttachedWindow_             = hWnd;
  modeScreen_                  = SCREENMODE_WINDOW;
  session.width                = config.GetScreenWidth();
  session.height               = config.GetScreenHeight();
  session.device.native_window = hWnd;
  RECT r{0, 0, session.width, session.height};
  if (hWnd) GetClientRect(hWnd, &r);
  session.device.width  = r.right;
  session.device.height = r.bottom;
  if (hWnd || session.request.offscreen || session.device.prefer_warp) session.start();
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
  _ReleaseDxResource();
  ++session.recoveries;
  session.start();
  session.failed = false;
  _RestoreDxResource();
}

void DirectGraphics::_InitializeDeviceState() {
  camera_->UpdateDeviceWorldViewMatrix();
  woo::perspective(
    &session.projection, float(woo::m::to_radians(45)), float(GetScreenWidth()) / GetScreenHeight(), 10, 2000
  );
  SetCullingMode(D3DCULL_NONE);
  SetLightingEnable(true);
  session.light = Light{};
  SetBlendMode(MODE_BLEND_ALPHA);
  SetAlphaTest(true);
  SetZBufferEnable(false);
  SetZWriteEnalbe(false);
  SetTextureFilter(MODE_TEXTURE_FILTER_LINEAR);
  ResetViewPort();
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
  auto const slot = std::chrono::steady_clock::now();
  if (present) {
    session.wait_for_slot();
    session.frame.presents.push_back({session.canvas, session.output, session.present});
  }
  auto const waited = std::chrono::steady_clock::now() - slot;
  if(session.drill)session.times.slot+=std::chrono::duration<double,std::milli>(waited).count();
  session.flush();
  auto const begin = std::chrono::steady_clock::now();
  auto const ok = !session.failed && (!present || session.present_frame());
  session.present_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - begin + waited).count();
  auto cleanup=session.drill?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
  if(session.drill) session.times.present=std::chrono::duration<double,std::milli>(cleanup-begin).count();
  if (present && ok && session.device.native_window) session.slot.submitted();
  if (!ok) _Restore();
  else {
    session.collect();
    // Headless replay has no pacing callback. Only retire already completed work.
    if (!session.device.native_window)
      while (session.drain_retired_step()) {}
    ++session.frames;
  }
  if(session.drill)session.times.cleanup=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-cleanup).count();
}

void DirectGraphics::ClearRenderTarget() {
  ClearRenderTarget(
    {session.viewport.X,
     session.viewport.Y,
     session.viewport.X + session.viewport.Width,
     session.viewport.Y + session.viewport.Height}
  );
}

void DirectGraphics::ClearRenderTarget(RECT r) {
  if (IsRectEmpty(&r)) return;
  auto& p = session.pass();
  p.clear = {
    {0, 0, 0, textureTarget_ != NULL ? 0.f : 1.f},
    true
  };
  p.clear_depth.enabled = true;
  p.clear_rect          = session.area(r);
}

auto DirectGraphics::clear_depth() -> void {
  auto& p               = session.pass();
  p.clear_depth.enabled = true;
  p.clear_rect          = p.viewport;
}

void DirectGraphics::SetRenderTarget(ref_count_ptr<Texture> texture) {
  if (texture != NULL) {
    auto image = texture->asset();
    if (!image || !image->target) throw gstd::wexception(L"Invalid render target");
    session.resolve(image);
    session.current = image->rt;
    ++session.targets;
  } else session.current = session.canvas;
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
  if (mode <= MODE_BLEND_INV_DESTRGB) session.blend = mode;
}

void DirectGraphics::SetFillMode(DWORD mode) { session.fill = mode; }

void DirectGraphics::SetFogEnable(bool b) { session.fog.enabled = b; }

bool DirectGraphics::IsFogEnable() { return session.fog.enabled; }

void DirectGraphics::SetVertexFog(bool b, D3DCOLOR color, float start, float end) {
  session.fog = {b, start, end, woo::m::Color::from_argb_u32(color)};
}

void DirectGraphics::SetPixelFog(bool, D3DCOLOR, float, float) {}

void DirectGraphics::SetTextureFilter(DWORD mode, int) {
  if (mode >= MODE_TEXTURE_FILTER_NONE && mode <= MODE_TEXTURE_FILTER_LINEAR) session.filter = mode;
}

DWORD DirectGraphics::GetTextureFilter(int) { return session.filter; }

void DirectGraphics::SetDirectionalLight(D3DVECTOR& dir) { session.light.direction = dir; }

void DirectGraphics::SetViewPort(int x, int y, int width, int height) { session.viewport = {x, y, width, height}; }

void DirectGraphics::ResetViewPort() { SetViewPort(0, 0, GetScreenWidth(), GetScreenHeight()); }

int DirectGraphics::GetScreenWidth() { return config_.GetScreenWidth(); }

int DirectGraphics::GetScreenHeight() { return config_.GetScreenHeight(); }

// Keep the logical backbuffer and the client-space mouse transform in sync.
RECT DirectGraphics::GetPresentationRect() {
  RECT client{};
  if (!hAttachedWindow_ || !GetClientRect(hAttachedWindow_, &client)) return {};
  int    w = config_.GetScreenWidth(), h = config_.GetScreenHeight();
  double scale = min(double(client.right) / w, double(client.bottom) / h);
  int    width = int(w * scale + 0.5), height = int(h * scale + 0.5);
  int    x = (client.right - width) / 2, y = (client.bottom - height) / 2;
  return {x, y, x + width, y + height};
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
  pos.x = int(double(pos.x - r.left) * config_.GetScreenWidth() / (r.right - r.left));
  pos.y = int(double(pos.y - r.top) * config_.GetScreenHeight() / (r.bottom - r.top));
  return pos;
}

auto DirectGraphics::save_surface(Texture* target, std::wstring const& path, RECT const* rect) -> bool {
  if (!rendering()) return false;
  auto image = target->asset();
  session.resolve(image);
  return image && image->target && session.capture(image->rt, path, rect);
}

void DirectGraphics::SaveBackSurfaceToFile(std::wstring path) {
  if (rendering() && !session.capture(session.canvas, path, nullptr)) Logger::WriteTop(L"Screenshot failed");
}

bool DirectGraphics::IsPixelShaderSupported(int major, int minor) {
  return rendering() && (major < 3 || (major == 3 && minor == 0));
}

/**********************************************************
//DxCamera
**********************************************************/
DxCamera::DxCamera()
{
	Reset();
}
DxCamera::~DxCamera()
{
}
void DxCamera::Reset()
{
	radius_ = 500;
	angleAzimuth_ = 15;
	angleElevation_ = 45;
	pos_.x = 0;
	pos_.y = 0;
	pos_.z = 0;

	yaw_ = 0;
	pitch_ = 0;
	roll_ = 0;

	clipNear_ = 10;
	clipFar_ = 2000;
}

woo::Vec3 DxCamera::GetCameraPosition()
{
  woo::Vec3 res;
  res.x =
    pos_.x
    + (float) (radius_ * cos(woo::degrees_to_radians(angleElevation_)) * cos(woo::degrees_to_radians(angleAzimuth_)));
  res.y = pos_.y + (float) (radius_ * sin(woo::degrees_to_radians(angleElevation_)));
  res.z =
    pos_.z
    + (float) (radius_ * cos(woo::degrees_to_radians(angleElevation_)) * sin(woo::degrees_to_radians(angleAzimuth_)));
  return res;
}
woo::Mat4 DxCamera::GetMatrixLookAtLH()
{
	woo::Mat4 res;
	woo::Vec3 posCamera = GetCameraPosition();

	woo::Vec3 vCameraUp(0, 1, 0);
	{
		woo::Vec4 qRot(0, 0, 0, 1.0f);
		woo::quaternion(&qRot,
			Math::DegreeToRadian(yaw_), Math::DegreeToRadian(pitch_), Math::DegreeToRadian(roll_));
		woo::Mat4 matRot;
		woo::rotation_matrix(&matRot, &qRot);
		woo::coord(&vCameraUp, &vCameraUp, &matRot);
	}

	woo::Vec3 posTo = pos_;
	{
		woo::Mat4 matTrans1;
		woo::translation(&matTrans1, -posCamera.x, -posCamera.y, -posCamera.z);
		woo::Mat4 matTrans2;
		woo::translation(&matTrans2, posCamera.x, posCamera.y, posCamera.z);

		float pitch = pitch_;

		woo::Vec4 qRot(0, 0, 0, 1.0f);
		woo::quaternion(&qRot,
			Math::DegreeToRadian(yaw_), Math::DegreeToRadian(pitch_), Math::DegreeToRadian(0));
		woo::Mat4 matRot;
		woo::rotation_matrix(&matRot, &qRot);

		woo::Mat4 mat;
		mat = matTrans1 * matRot * matTrans2;
		woo::coord(&posTo, &posTo, &mat);
	}

	woo::look_at(&res, &posCamera, &posTo, &vCameraUp);
	return res;
}
void DxCamera::UpdateDeviceWorldViewMatrix()
{
	DirectGraphics* graph = DirectGraphics::GetBase();
	if (graph == NULL)
		return;
	auto* device = &graph->session;

	woo::Mat4 matView = GetMatrixLookAtLH();
	if (device) device->view = matView;
}
void DxCamera::SetProjectionMatrix(float width, float height, float posNear, float posFar)
{
	DirectGraphics* graph = DirectGraphics::GetBase();
	if (graph == NULL)
		return;
	auto* device = &graph->session;

	woo::perspective(&matProjection_, woo::degrees_to_radians(45.0),
		width / height, posNear, posFar);

	if (clipNear_ < 1)
		clipNear_ = 1;
	if (clipFar_ < 1)
		clipFar_ = 1;
	clipNear_ = posNear;
	clipFar_ = posFar;

	/*
	ref_count_ptr<DxCamera2D> camera2D = graph->GetCamera2D();
	woo::Vec2 pos = camera2D->GetLeftTopPosition();
	double ratio = camera2D->GetRatio();
	woo::Mat4 matScale;
	woo::scale(&matScale, ratio, ratio, 1.0);
	woo::Mat4 matTrans;
	woo::translation(&matTrans, pos.x / width, pos.y / height, 0);

	persMat = persMat * matScale;
	persMat = persMat * matTrans;
	*/
}
void DxCamera::UpdateDeviceProjectionMatrix()
{
	DirectGraphics* graph = DirectGraphics::GetBase();
	if (graph == NULL)
		return;
	auto* device = &graph->session;
	if (device) device->projection = matProjection_;
}
woo::Vec2 DxCamera::TransformCoordinateTo2D(woo::Vec3 pos)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	auto* device = &graphics->session;
	int width = graphics->GetConfigData().GetScreenWidth();
	int height = graphics->GetConfigData().GetScreenHeight();

	woo::Mat4 matView;
	if (graphics->rendering()) matView = device->view;
	else matView = GetMatrixLookAtLH();
	woo::Mat4 matPers;
	if (graphics->rendering()) matPers = device->projection;
	else matPers = matProjection_;

	woo::Mat4 mat = matView * matPers;
	woo::Vec4 vect;
	vect.x = pos.x;
	vect.y = pos.y;
	vect.z = pos.z;
	vect.w = 1;

	float vx = vect.x;
	float vy = vect.y;
	float vz = vect.z;

	vect.x = (vx * mat.m[0][0]) + (vy * mat.m[1][0]) + (vz * mat.m[2][0]) + mat.m[3][0];
	vect.y = (vx * mat.m[0][1]) + (vy * mat.m[1][1]) + (vz * mat.m[2][1]) + mat.m[3][1];
	vect.z = (vx * mat.m[0][2]) + (vy * mat.m[1][2]) + (vz * mat.m[2][2]) + mat.m[3][2];
	vect.w = (vx * mat.m[0][3]) + (vy * mat.m[1][3]) + (vz * mat.m[2][3]) + mat.m[3][3];

	if (vect.w > 0) {
		vect.x = width / 2 + (vect.x / vect.w) * width / 2;
		vect.y = height / 2 - (vect.y / vect.w) * height / 2; // Ｙ方向は上が正となるため
	}

	woo::Vec2 res(vect.x, vect.y);
	return res;
}

/**********************************************************
//DxCamera2D
**********************************************************/
DxCamera2D::DxCamera2D()
{
	pos_.x = 400;
	pos_.y = 300;
	ratioX_ = 1.0;
	ratioY_ = 1.0;
	angleZ_ = 0;
	bEnable_ = false;
}
DxCamera2D::~DxCamera2D()
{
}
void DxCamera2D::Reset()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	int width = graphics->GetScreenWidth();
	int height = graphics->GetScreenHeight();
	if (posReset_ == NULL) {
		pos_.x = width / 2;
		pos_.y = height / 2;
	} else {
		pos_.x = posReset_->x;
		pos_.y = posReset_->y;
	}
	ratioX_ = 1.0;
	ratioY_ = 1.0;
	SetRect(&rcClip_, 0, 0, width, height);

	angleZ_ = 0;
}
woo::Vec2 DxCamera2D::GetLeftTopPosition()
{
	return GetLeftTopPosition(pos_, ratioX_, ratioY_, rcClip_);
}
woo::Vec2 DxCamera2D::GetLeftTopPosition(woo::Vec2 focus, double ratio)
{
	return GetLeftTopPosition(focus, ratio, ratio);
}
woo::Vec2 DxCamera2D::GetLeftTopPosition(woo::Vec2 focus, double ratioX, double ratioY)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	int width = graphics->GetScreenWidth();
	int height = graphics->GetScreenHeight();
	RECT rcClip;
	ZeroMemory(&rcClip, sizeof(RECT));
	rcClip.right = width;
	rcClip.bottom = height;
	return GetLeftTopPosition(focus, ratioX, ratioY, rcClip);
}
woo::Vec2 DxCamera2D::GetLeftTopPosition(woo::Vec2 focus, double ratioX, double ratioY, RECT rcClip)
{
	int width = rcClip.right - rcClip.left;
	int height = rcClip.bottom - rcClip.top;

	int cx = rcClip.left + width / 2; //画面の中心座標x
	int cy = rcClip.top + height / 2; //画面の中心座標y

	int dx = focus.x - cx; //現フォーカスでの画面左端位置
	int dy = focus.y - cy; //現フォーカスでの画面上端位置

	woo::Vec2 res;
	res.x = cx - dx * ratioX; //現フォーカスでの画面中心の位置(x座標変換量)
	res.y = cy - dy * ratioY; //現フォーカスでの画面中心の位置(y座標変換量)

	res.x -= (width / 2) * ratioX; //現フォーカスでの画面左の位置(x座標変換量)
	res.y -= (height / 2) * ratioY; //現フォーカスでの画面中心の位置(x座標変換量)

	return res;
}

woo::Mat4 DxCamera2D::GetMatrix()
{
	woo::Vec2 pos = GetLeftTopPosition();
	woo::Mat4 matScale;
	woo::scale(&matScale, ratioX_, ratioY_, 1.0);
	woo::Mat4 matTrans;
	woo::translation(&matTrans, pos.x, pos.y, 0);

	woo::Mat4 matAngleZ;
	woo::identity(&matAngleZ);
	if (angleZ_ != 0) {
		woo::Mat4 matTransRot1;
		woo::translation(&matTransRot1, -GetFocusX() + pos.x, -GetFocusY() + pos.y, 0);
		woo::Mat4 matRot;
		woo::rotate(&matRot, 0, 0, woo::degrees_to_radians(angleZ_));
		woo::Mat4 matTransRot2;
		woo::translation(&matTransRot2, GetFocusX() - pos.x, GetFocusY() - pos.y, 0);
		matAngleZ = matTransRot1 * matRot * matTransRot2;
	}

	woo::Mat4 mat;
	woo::identity(&mat);
	mat = mat * matScale;
	mat = mat * matAngleZ;
	mat = mat * matTrans;
	return mat;
}
