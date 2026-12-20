#include "DxScript.hpp"
import std;
#include "../gstd/Order.hpp"
#include "../gstd/BatchContext.hpp"
#include "DirectGraphics.hpp"
#include "DirectInput.hpp"
#include "DxUtility.hpp"
#include "ElfreinaMesh.hpp"
#include "MetasequoiaMesh.hpp"

import dnc.engine.unicode;
using namespace gstd;
using namespace directx;

/**********************************************************
//DxScriptObjectBase
**********************************************************/
DxScriptObjectBase::DxScriptObjectBase()
{
	bVisible_ = true;
	priRender_ = 0.5;
	bDeleted_ = false;
	bActive_ = false;
	manager_ = NULL;
	idObject_ = DxScript::ID_INVALID;
	idScript_ = ScriptClientBase::ID_SCRIPT_FREE;
	typeObject_ = DxScript::OBJ_INVALID;
}
DxScriptObjectBase::~DxScriptObjectBase()
{
  if (manager_ && idObject_ >= 0 && static_cast<std::size_t>(idObject_) < manager_->shells_.size()
      && manager_->shells_[idObject_] == this) {
    manager_->shells_[idObject_] = nullptr;
    manager_->world_.recycle(idObject_);
  }
}
int DxScriptObjectBase::GetRenderPriorityI()
{
	int res = (int)(priRender_ * (manager_->GetRenderBucketCapacity() - 1) + 0.5);
	return res;
}

/**********************************************************
//DxScriptRenderObject
**********************************************************/
DxScriptRenderObject* DxScriptObjectBase::RenderPart(){return render_part_?static_cast<DxScriptRenderObject*>(this):nullptr;}
DxScriptRenderObject::DxScriptRenderObject()
{
 render_part_=true;
	bZWrite_ = false;
	bZTest_ = false;
	bFogEnable_ = false;
	typeBlend_ = DirectGraphics::MODE_BLEND_ALPHA;
	modeCulling_ = D3DCULL_NONE;
	position_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	angle_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	scale_ = woo::Vec3(1.0f, 1.0f, 1.0f);
}

/**********************************************************
//DxScriptShaderObject
**********************************************************/
DxScriptShaderObject::DxScriptShaderObject()
{
	typeObject_ = DxScript::OBJ_SHADER;
}

/**********************************************************
//DxScriptPrimitiveObject
**********************************************************/
DxScriptPrimitiveObject* DxScriptObjectBase::PrimPart() noexcept {
    return primitive_part_ ? static_cast<DxScriptPrimitiveObject*>(this) : nullptr;
}
DxScriptPrimitiveObject::DxScriptPrimitiveObject()
{
    primitive_part_=true;
	idRelative_ = -1;
}
void DxScriptPrimitiveObject::SetPrimitiveType(D3DPRIMITIVETYPE type)
{
	objRender_->SetPrimitiveType(type);
}
void DxScriptPrimitiveObject::SetVertexCount(int count)
{
	objRender_->SetVertexCount(count);
}
int DxScriptPrimitiveObject::GetVertexCount()
{
	return objRender_->GetVertexCount();
}
gstd::ref_count_ptr<Texture> DxScriptPrimitiveObject::GetTexture()
{
	return objRender_->GetTexture();
}
void DxScriptPrimitiveObject::SetTexture(gstd::ref_count_ptr<Texture> texture)
{
	objRender_->SetTexture(texture);
}
gstd::ref_count_ptr<Shader> DxScriptPrimitiveObject::GetShader()
{
	return objRender_->GetShader();
}
void DxScriptPrimitiveObject::SetShader(gstd::ref_count_ptr<Shader> shader)
{
	objRender_->SetShader(shader);
}

/**********************************************************
//DxScriptPrimitiveObject2D
**********************************************************/
DxScriptPrimitiveObject2D::DxScriptPrimitiveObject2D(Shape shape)
{
	typeObject_ = DxScript::OBJ_PRIMITIVE_2D;

	switch(shape) {
    case Shape::primitive:objRender_=std::construct_at(&storage_.primitive); break;
    case Shape::sprite:actor_=true;objRender_=std::construct_at(&storage_.sprite); break;
    case Shape::list:objRender_=std::construct_at(&storage_.list); break;
    }
	bZWrite_ = false;
	bZTest_ = false;
}
void DxScriptPrimitiveObject2D::Render()
{
	RenderObjectTLX* obj = GetObjectPointer();

	//フォグを解除する
	DirectGraphics* graphics = DirectGraphics::GetBase();
	DWORD bEnableFog = FALSE;
	bEnableFog=graphics->IsFogEnable();
	if (bEnableFog)
		graphics->SetFogEnable(false);

	SetRenderState();
	obj->Render();

	if (bEnableFog)
		graphics->SetFogEnable(true);
}
void DxScriptPrimitiveObject2D::SetRenderState()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	RenderObjectTLX* obj = GetObjectPointer();
	obj->SetPosition(position_);
	obj->SetAngle(angle_);
	obj->SetScale(scale_);
	graphics->SetLightingEnable(false);
	graphics->SetZWriteEnalbe(false);
	graphics->SetZBufferEnable(false);
	graphics->SetBlendMode(typeBlend_);
	graphics->SetCullingMode(D3DCULL_NONE);
}
bool DxScriptPrimitiveObject2D::IsValidVertexIndex(int index)
{
	RenderObjectTLX* obj = GetObjectPointer();
	int count = obj->GetVertexCount();
	return index >= 0 && index < count;
}
void DxScriptPrimitiveObject2D::SetColor(int r, int g, int b)
{
	RenderObjectTLX* obj = GetObjectPointer();

	int count = obj->GetVertexCount();
	for (int iVert = 0; iVert < count; iVert++) {
		VERTEX_TLX* vert = obj->GetVertex(iVert);
		D3DCOLOR& color = vert->diffuse_color;
		color = ColorAccess::SetColorR(color, r);
		color = ColorAccess::SetColorG(color, g);
		color = ColorAccess::SetColorB(color, b);
	}
}
void DxScriptPrimitiveObject2D::SetAlpha(int alpha)
{
	RenderObjectTLX* obj = GetObjectPointer();

	int count = obj->GetVertexCount();
	for (int iVert = 0; iVert < count; iVert++) {
		VERTEX_TLX* vert = obj->GetVertex(iVert);
		D3DCOLOR& color = vert->diffuse_color;
		color = ColorAccess::SetColorA(color, alpha);
	}
}
void DxScriptPrimitiveObject2D::SetVertexPosition(int index, float x, float y, float z)
{
	if (!IsValidVertexIndex(index))
		return;
	RenderObjectTLX* obj = GetObjectPointer();
	obj->SetVertexPosition(index, x, y, z);
}
void DxScriptPrimitiveObject2D::SetVertexUV(int index, float u, float v)
{
	if (!IsValidVertexIndex(index))
		return;
	RenderObjectTLX* obj = GetObjectPointer();
	obj->SetVertexUV(index, u, v);
}
void DxScriptPrimitiveObject2D::SetVertexAlpha(int index, int alpha)
{
	if (!IsValidVertexIndex(index))
		return;
	RenderObjectTLX* obj = GetObjectPointer();
	VERTEX_TLX* vert = obj->GetVertex(index);
	D3DCOLOR& color = vert->diffuse_color;
	color = ColorAccess::SetColorA(color, alpha);
}
void DxScriptPrimitiveObject2D::SetVertexColor(int index, int r, int g, int b)
{
	if (!IsValidVertexIndex(index))
		return;
	RenderObjectTLX* obj = GetObjectPointer();
	VERTEX_TLX* vert = obj->GetVertex(index);
	D3DCOLOR& color = vert->diffuse_color;
	color = ColorAccess::SetColorR(color, r);
	color = ColorAccess::SetColorG(color, g);
	color = ColorAccess::SetColorB(color, b);
}
void DxScriptPrimitiveObject2D::SetPermitCamera(bool bPermit)
{
	RenderObjectTLX* obj = GetObjectPointer();
	obj->SetPermitCamera(bPermit);
}
woo::Vec3 DxScriptPrimitiveObject2D::GetVertexPosition(int index)
{
	woo::Vec3 res(0, 0, 0);
	if (!IsValidVertexIndex(index))
		return res;
	RenderObjectTLX* obj = GetObjectPointer();
	VERTEX_TLX* vert = obj->GetVertex(index);

	float bias = 0.5f;
	res.x = vert->position.x + bias;
	res.y = vert->position.y + bias;
	res.z = 0;

	return res;
}

/**********************************************************
//DxScriptSpriteListObject2D
**********************************************************/
DxScriptSpriteListObject2D::DxScriptSpriteListObject2D(): DxScriptPrimitiveObject2D(Shape::list)
{
	typeObject_ = DxScript::OBJ_SPRITE_LIST_2D;
}
void DxScriptSpriteListObject2D::SetColor(int r, int g, int b)
{
	D3DCOLOR color = GetSpritePointer()->GetColor();
	color = ColorAccess::SetColorR(color, r);
	color = ColorAccess::SetColorG(color, g);
	color = ColorAccess::SetColorB(color, b);
	GetSpritePointer()->SetColor(color);
}
void DxScriptSpriteListObject2D::SetAlpha(int alpha)
{
	D3DCOLOR color = GetSpritePointer()->GetColor();
	color = ColorAccess::SetColorA(color, alpha);
	GetSpritePointer()->SetColor(color);
}
void DxScriptSpriteListObject2D::AddVertex()
{
	SpriteList2D* obj = GetSpritePointer();
	obj->SetPosition(position_);
	obj->SetAngle(angle_);
	obj->SetScale(scale_);
	obj->AddVertex();
}
void DxScriptSpriteListObject2D::CloseVertex()
{
	SpriteList2D* obj = GetSpritePointer();
	obj->CloseVertex();

	position_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	angle_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	scale_ = woo::Vec3(1.0f, 1.0f, 1.0f);
}

/**********************************************************
//DxScriptPrimitiveObject3D
**********************************************************/
DxScriptPrimitiveObject3D::DxScriptPrimitiveObject3D()
{
	typeObject_ = DxScript::OBJ_PRIMITIVE_3D;
	model_=std::make_unique<RenderObjectLX>();
    objRender_=model_.get();
	bZWrite_ = false;
	bZTest_ = true;
	bFogEnable_ = true;
}
void DxScriptPrimitiveObject3D::Render()
{
	RenderObjectLX* obj = GetObjectPointer();
	DirectGraphics* graphics = DirectGraphics::GetBase();
	bool bEnvFogEnable = graphics->IsFogEnable();
	SetRenderState();
	obj->Render();

	//フォグの状態をリセット
	if (bEnvFogEnable)
		graphics->SetFogEnable(true);
}
void DxScriptPrimitiveObject3D::SetRenderState()
{
	if (idRelative_ >= 0) {
		ref_count_ptr<DxScriptObjectBase>::unsync objRelative = manager_->GetObject(idRelative_);
		if (objRelative != NULL) {
			objRelative->SetRenderState();
			DxScriptMeshObject* objMesh = dynamic_cast<DxScriptMeshObject*>(objRelative.GetPointer());
			if (objMesh != NULL) {
				int frameAnime = objMesh->GetAnimeFrame();
				std::wstring nameAnime = objMesh->GetAnimeName();
				ref_count_ptr<DxMesh> mesh = objMesh->GetMesh();
				woo::Mat4 mat = mesh->GetAnimationMatrix(nameAnime, frameAnime, nameRelativeBone_);
				objRender_->SetRalativeMatrix(mat);
			}
		}
	}

	DirectGraphics* graphics = DirectGraphics::GetBase();
	bool bEnvFogEnable = graphics->IsFogEnable();

	RenderObjectLX* obj = GetObjectPointer();
	obj->SetPosition(position_);
	obj->SetAngle(angle_);
	obj->SetScale(scale_);
	graphics->SetLightingEnable(false);
	graphics->SetZWriteEnalbe(bZWrite_);
	graphics->SetZBufferEnable(bZTest_);
	if (bEnvFogEnable)
		graphics->SetFogEnable(bFogEnable_);
	graphics->SetBlendMode(typeBlend_);
	graphics->SetCullingMode(modeCulling_);
}
bool DxScriptPrimitiveObject3D::IsValidVertexIndex(int index)
{
	RenderObjectLX* obj = GetObjectPointer();
	int count = obj->GetVertexCount();
	return index >= 0 && index < count;
}
void DxScriptPrimitiveObject3D::SetColor(int r, int g, int b)
{
	RenderObjectLX* obj = GetObjectPointer();
	int count = obj->GetVertexCount();
	for (int iVert = 0; iVert < count; iVert++) {
		VERTEX_LX* vert = obj->GetVertex(iVert);
		D3DCOLOR& color = vert->diffuse_color;
		color = ColorAccess::SetColorR(color, r);
		color = ColorAccess::SetColorG(color, g);
		color = ColorAccess::SetColorB(color, b);
	}
}
void DxScriptPrimitiveObject3D::SetAlpha(int alpha)
{
	RenderObjectLX* obj = GetObjectPointer();
	int count = obj->GetVertexCount();
	for (int iVert = 0; iVert < count; iVert++) {
		VERTEX_LX* vert = obj->GetVertex(iVert);
		D3DCOLOR& color = vert->diffuse_color;
		color = ColorAccess::SetColorA(color, alpha);
	}
}
void DxScriptPrimitiveObject3D::SetVertexPosition(int index, float x, float y, float z)
{
	if (!IsValidVertexIndex(index))
		return;
	RenderObjectLX* obj = GetObjectPointer();
	VERTEX_LX* vert = obj->GetVertex(index);
	vert->position.x = x;
	vert->position.y = y;
	vert->position.z = z;
}
void DxScriptPrimitiveObject3D::SetVertexUV(int index, float u, float v)
{
	if (!IsValidVertexIndex(index))
		return;
	RenderObjectLX* obj = GetObjectPointer();

	VERTEX_LX* vert = obj->GetVertex(index);
	vert->texcoord.x = u;
	vert->texcoord.y = v;
}
void DxScriptPrimitiveObject3D::SetVertexAlpha(int index, int alpha)
{
	if (!IsValidVertexIndex(index))
		return;
	RenderObjectLX* obj = GetObjectPointer();
	VERTEX_LX* vert = obj->GetVertex(index);
	D3DCOLOR& color = vert->diffuse_color;
	color = ColorAccess::SetColorA(color, alpha);
}
void DxScriptPrimitiveObject3D::SetVertexColor(int index, int r, int g, int b)
{
	if (!IsValidVertexIndex(index))
		return;
	RenderObjectLX* obj = GetObjectPointer();
	VERTEX_LX* vert = obj->GetVertex(index);
	D3DCOLOR& color = vert->diffuse_color;
	color = ColorAccess::SetColorR(color, r);
	color = ColorAccess::SetColorG(color, g);
	color = ColorAccess::SetColorB(color, b);
}
woo::Vec3 DxScriptPrimitiveObject3D::GetVertexPosition(int index)
{
	woo::Vec3 res(0, 0, 0);
	if (!IsValidVertexIndex(index))
		return res;
	RenderObjectLX* obj = GetObjectPointer();
	VERTEX_LX* vert = obj->GetVertex(index);

	res.x = vert->position.x;
	res.y = vert->position.y;
	res.z = vert->position.z;

	return res;
}
/**********************************************************
//DxScriptSpriteObject3D
**********************************************************/
DxScriptSpriteObject3D::DxScriptSpriteObject3D()
{
	typeObject_ = DxScript::OBJ_SPRITE_3D;
	model_=std::make_unique<Sprite3D>();
    objRender_=model_.get();
}
/**********************************************************
//DxScriptTrajectoryObject3D
**********************************************************/
DxScriptTrajectoryObject3D::DxScriptTrajectoryObject3D()
{
	typeObject_ = DxScript::OBJ_TRAJECTORY_3D;
	model_=std::make_unique<TrajectoryObject3D>();
    objRender_=model_.get();
}
void DxScriptTrajectoryObject3D::Work()
{
	if (idRelative_ >= 0) {
		ref_count_ptr<DxScriptObjectBase>::unsync objRelative = manager_->GetObject(idRelative_);
		if (objRelative != NULL) {
			objRelative->SetRenderState();
			DxScriptMeshObject* objMesh = dynamic_cast<DxScriptMeshObject*>(objRelative.GetPointer());
			if (objMesh != NULL) {
				int frameAnime = objMesh->GetAnimeFrame();
				std::wstring nameAnime = objMesh->GetAnimeName();
				ref_count_ptr<DxMesh> mesh = objMesh->GetMesh();
				woo::Mat4 matAnime = mesh->GetAnimationMatrix(nameAnime, frameAnime, nameRelativeBone_);

				TrajectoryObject3D* objRender = GetObjectPointer();
				objRender->AddPoint(matAnime);
			}
		}
	}
	TrajectoryObject3D* obj = GetObjectPointer();
	obj->Work();
}
void DxScriptTrajectoryObject3D::Render()
{
	TrajectoryObject3D* obj = GetObjectPointer();
	SetRenderState();
	obj->Render();
}
void DxScriptTrajectoryObject3D::SetRenderState()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	TrajectoryObject3D* obj = GetObjectPointer();
	graphics->SetLightingEnable(false);
	graphics->SetZWriteEnalbe(bZWrite_);
	graphics->SetZBufferEnable(bZTest_);
	graphics->SetBlendMode(typeBlend_);
	graphics->SetCullingMode(modeCulling_);
}
void DxScriptTrajectoryObject3D::SetColor(int r, int g, int b)
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	TrajectoryObject3D* obj = GetObjectPointer();
	obj->SetColor(D3DCOLOR_ARGB(255, r, g, b));
}

/**********************************************************
//DxScriptMeshObject
**********************************************************/
DxScriptMeshObject::DxScriptMeshObject()
{
	typeObject_ = DxScript::OBJ_MESH;
	bZWrite_ = true;
	bZTest_ = true;
	bFogEnable_ = true;
	time_ = 0;
	color_ = D3DCOLOR_ARGB(255, 255, 255, 255);
	bCoordinate2D_ = false;
}

void DxScriptMeshObject::Render()
{
	if (mesh_ == NULL)
		return;
	DirectGraphics* graphics = DirectGraphics::GetBase();
	bool bEnvFogEnable = graphics->IsFogEnable();
	SetRenderState();
	mesh_->Render(anime_, time_);

	//フォグの状態をリセット
	if (bEnvFogEnable)
		graphics->SetFogEnable(true);
}
void DxScriptMeshObject::SetRenderState()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	bool bEnvFogEnable = graphics->IsFogEnable();

	mesh_->SetPosition(position_);
	mesh_->SetAngle(angle_);
	mesh_->SetScale(scale_);
	mesh_->SetColor(color_);
	mesh_->SetCoordinate2D(bCoordinate2D_);

	graphics->SetLightingEnable(true);
	graphics->SetZWriteEnalbe(bZWrite_);
	graphics->SetZBufferEnable(bZTest_);
	if (bEnvFogEnable)
		graphics->SetFogEnable(bFogEnable_);
	graphics->SetBlendMode(typeBlend_);
	graphics->SetCullingMode(modeCulling_);
}
void DxScriptMeshObject::SetColor(int r, int g, int b)
{
	ColorAccess::SetColorR(color_, r);
	ColorAccess::SetColorG(color_, g);
	ColorAccess::SetColorB(color_, b);
}
void DxScriptMeshObject::SetAlpha(int alpha)
{
	ColorAccess::SetColorA(color_, alpha);
}
void DxScriptMeshObject::_UpdateMeshState()
{
	if (mesh_ == NULL)
		return;
	mesh_->SetPosition(position_);
	mesh_->SetAngle(angle_);
	mesh_->SetScale(scale_);
	mesh_->SetColor(color_);
}
void DxScriptMeshObject::SetShader(gstd::ref_count_ptr<Shader> shader)
{
	if (mesh_ == NULL)
		return;
	mesh_->SetShader(shader);
}

/**********************************************************
//DxScriptTextObject
**********************************************************/
DxScriptTextObject::DxScriptTextObject()
{
	typeObject_ = DxScript::OBJ_TEXT;
	bChange_ = true;
	bAutoCenter_ = true;
	center_ = woo::Vec2(0, 0);
}
void DxScriptTextObject::Render()
{
	//フォグを解除する
	DirectGraphics* graphics = DirectGraphics::GetBase();
	DWORD bEnableFog = FALSE;
	bEnableFog=graphics->IsFogEnable();
	if (bEnableFog)
		graphics->SetFogEnable(false);

	SetRenderState();
	text_.SetPosition(position_.x, position_.y);
	_UpdateRenderer();
	objRender_->SetPosition(position_.x, position_.y);
	objRender_->SetAngle(angle_);
	objRender_->SetScale(scale_);
	objRender_->SetVertexColor(text_.GetVertexColor());
	objRender_->SetTransCenter(center_);
	objRender_->SetAutoCenter(bAutoCenter_);
	objRender_->Render();
	bChange_ = false;

	if (bEnableFog)
		graphics->SetFogEnable(true);
}
void DxScriptTextObject::SetRenderState()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetLightingEnable(false);
	graphics->SetZWriteEnalbe(false);
	graphics->SetZBufferEnable(false);
	graphics->SetBlendMode(typeBlend_);
	graphics->SetCullingMode(D3DCULL_NONE);
}

void DxScriptTextObject::_UpdateRenderer() {
  auto& session = DirectGraphics::GetBase()->session;
  if (atlas_epoch != session.atlas.epoch() || raster_scale != session.raster_scale()) bChange_ = true;
  if (bChange_) {
    textInfo_    = text_.GetTextInfo();
    objRender_   = text_.CreateRenderObject(textInfo_);
    atlas_epoch  = session.atlas.epoch();
    raster_scale = session.raster_scale();
  }
  bChange_ = false;
}

std::vector<int> DxScriptTextObject::GetTextCountCU()
{
	_UpdateRenderer();
	int lineCount = textInfo_->GetLineCount();
	std::vector<int> listCount;
	for (int iLine = 0; iLine < lineCount; iLine++) {
		gstd::ref_count_ptr<DxTextLine> textLine = textInfo_->GetTextLine(iLine);
		int count = textLine->GetTextCodeCount();
		listCount.push_back(count);
	}
	return listCount;
}
void DxScriptTextObject::SetAlpha(int alpha)
{
	D3DCOLOR color = text_.GetVertexColor();
	int r = ColorAccess::GetColorR(color);
	int g = ColorAccess::GetColorG(color);
	int b = ColorAccess::GetColorB(color);

	alpha = max(alpha, 0);
	alpha = min(alpha, 255);

	SetVertexColor(D3DCOLOR_ARGB(alpha, r, g, b));
}
void DxScriptTextObject::SetColor(int r, int g, int b)
{
	D3DCOLOR color = text_.GetVertexColor();
	int a = ColorAccess::GetColorA(color);
	r = max(r, 0);
	r = min(r, 255);
	g = max(g, 0);
	g = min(g, 255);
	b = max(b, 0);
	b = min(b, 255);

	SetVertexColor(D3DCOLOR_ARGB(a, r, g, b));
}
int DxScriptTextObject::GetTotalWidth()
{
	_UpdateRenderer();
	int res = textInfo_->GetTotalWidth();
	return res;
}
int DxScriptTextObject::GetTotalHeight()
{
	_UpdateRenderer();
	int res = textInfo_->GetTotalHeight();
	return res;
}
void DxScriptTextObject::SetShader(gstd::ref_count_ptr<Shader> shader)
{
	text_.SetShader(shader);
	bChange_ = true;
}

DxSoundObject::DxSoundObject()
{
	requiresTick_=false;
	typeObject_ = DxScript::OBJ_SOUND;
}
DxSoundObject::~DxSoundObject()
{
	// Woo retires the cache entry at destruction. Existing owners keep playing.
	if (player_ != NULL) player_->reusable_ = false;
	ReleaseOwner();
}
bool DxSoundObject::Load(std::wstring path)
{
	DirectSoundManager* manager = DirectSoundManager::GetBase();
	if (player_ != NULL && !released_) --player_->owners_;
	released_ = false;
	player_ = manager->GetPlayer(path);
	if (player_ != NULL) ++player_->owners_;
	return player_ != NULL;
}
void DxSoundObject::Play()
{
	if (player_ != NULL) player_->Play(style_);
}

/**********************************************************
//DxFileObject
**********************************************************/
DxFileObject::DxFileObject()
{
    requiresTick_=false;
}
DxFileObject::~DxFileObject()
{
}
bool DxFileObject::OpenR(std::wstring path)
{
	file_ = new File(path);
	bool res = file_->Open();
	if (!res)
		file_ = NULL;
	return res;
}
bool DxFileObject::OpenW(std::wstring path)
{
	path = PathProperty::Canonicalize(path);
	path = PathProperty::ReplaceYenToSlash(path);

	std::wstring dir = PathProperty::GetFileDirectory(path);
	File fDir(dir);
	bool bDir = fDir.CreateDirectory();
	if (!bDir)
		return false;

	std::wstring dirModule = PathProperty::GetFileDirectory(path);
	if (dir.find(dirModule) == std::wstring::npos)
		return false;

	file_ = new File(path);
	bool res = file_->Create();
	if (!res)
		file_ = NULL;
	return res;
}
void DxFileObject::Close()
{
	if (file_ == NULL)
		return;
	file_->Close();
}

/**********************************************************
//DxTextFileObject
**********************************************************/
DxTextFileObject::DxTextFileObject()
{
	typeObject_ = DxScript::OBJ_FILE_TEXT;
}
DxTextFileObject::~DxTextFileObject()
{
}
bool DxTextFileObject::OpenR(std::wstring path)
{
	listLine_.clear();
	bool res = DxFileObject::OpenR(path);
	if (!res)
		return false;

	int size = file_->GetSize();
	if (size == 0)
		return true;

    if (size < 0) return false;
    std::string text(size, '\0');
    if (file_->Read(text.data(), size) != DWORD(size)) return false;
    std::size_t begin = 0;
    while (true) {
        auto end = text.find_first_of("\r\n", begin);
        listLine_.push_back(text.substr(begin, end - begin));
        if (end == text.npos) break;
        begin = end + 1;
        if (text[end] == '\r' && begin < text.size() && text[begin] == '\n') ++begin;
    }
	return true;
}
bool DxTextFileObject::OpenW(std::wstring path)
{
	bool res = DxFileObject::OpenW(path);
	return res;
}
bool DxTextFileObject::Store()
{
	if (file_ == NULL)
		return false;
	for (int iLine = 0; iLine < listLine_.size(); iLine++) {
		std::string str = listLine_[iLine];
		if (iLine < listLine_.size() - 1)
			str += "\r\n";

		const char* text = str.c_str();
		int length = str.size();
		file_->Write((void*)text, length);
	}
	return true;
}
std::string DxTextFileObject::GetLine(int line)
{
	line--; //行数は1開始
	if (line >= listLine_.size())
		return "";

	std::string res = listLine_[line];
	return res;
}

/**********************************************************
//DxBinaryFileObject
**********************************************************/
DxBinaryFileObject::DxBinaryFileObject()
{
	typeObject_ = DxScript::OBJ_FILE_BINARY;
	byteOrder_ = ByteOrder::ENDIAN_LITTLE;
	codePage_ = CP_ACP;
}
DxBinaryFileObject::~DxBinaryFileObject()
{
}
bool DxBinaryFileObject::OpenR(std::wstring path)
{
	bool res = DxFileObject::OpenR(path);
	if (!res)
		return false;

	int size = file_->GetSize();
	buffer_ = new gstd::ByteBuffer();
	buffer_->SetSize(size);

	file_->Read(buffer_->GetPointer(), size);

	return true;
}
bool DxBinaryFileObject::OpenW(std::wstring path)
{
	return false;
}
bool DxBinaryFileObject::Store()
{
	return false;
}
bool DxBinaryFileObject::IsReadableSize(int size)
{
	int pos = buffer_->GetOffset();
	bool res = pos + size <= buffer_->GetSize();
	return res;
}

/**********************************************************
//DxScriptObjectManager
**********************************************************/
DxScriptObjectManager::DxScriptObjectManager()
{
	SetMaxObject(256 * 256); //orig: 256*256 - hard limit is 256*256*16 without crashing, and going higher causes undefined behavior
	SetRenderBucketCapacity(101);
	totalObjectCreateCount_ = 0;

	bFogEnable_ = false;
	fogColor_ = D3DCOLOR_ARGB(255, 255, 255, 255);
	fogStart_ = 0;
	fogEnd_ = 0;
}
DxScriptObjectManager::~DxScriptObjectManager()
{
  for (auto* obj : shells_) if (obj) obj->manager_ = nullptr;
}
void DxScriptObjectManager::SetMaxObject(int max)
{
    if(max>0) { limit_=max; if(world_.capacity())Grow(max); }
}
void DxScriptObjectManager::SetRenderBucketCapacity(int capacity)
{
	objRender_.resize(capacity);
	listShader_.resize(capacity);
}
void DxScriptObjectManager::EnsureSpace()
{
    if(!world_.capacity())Grow(limit_);
    if(world_.unused()<=world_.capacity()/2){
        int old=GetMaxObject(), next=old+old/2;
        SetMaxObject(next);
        Logger::WriteTop(StringUtility::Format(L"DxScriptObjectManagerサイズ拡張[%d->%d]",old,next));
    }
}
int DxScriptObjectManager::AddSprite(_int64 owner){
    EnsureSpace();
    auto id=world_.insert(engine::world::Kind::sprite);
    if(id<shells_.size()&&shells_[id]){shells_[id]->manager_=nullptr;shells_[id]=nullptr;}
    legacy_[id]=NULL;
    world_.relocate(id,sprites_.append({id,owner,DirectGraphics::MODE_BLEND_ALPHA,D3DPT_TRIANGLESTRIP,SpriteRow::White()}));
    world_.activate(id,false);
    ++totalObjectCreateCount_;
    return id;
}
int DxScriptObjectManager::AddObject(Entry obj, bool active){
    EnsureSpace();
    auto id=world_.insert();
    legacy_[id]=obj;
    _SetObjectID(obj.GetPointer(),id);
    if(active){obj->bActive_=true;world_.activate(id,obj->requiresTick_);}
    ++totalObjectCreateCount_;
    return id;
}
void DxScriptObjectManager::AddObject(int id,Entry obj,bool active)
{
    if(!world_.capacity())Grow(limit_);
    if(unsigned(id)>=world_.capacity())return;
    properties_.release(Props(id));
    if(Sprite(id))sprites_.erase(Index(id));
    if(Shot(id))ReleaseShot(id);else if(Item(id))ReleaseItem(Index(id));
    if(world_.assign(id))++totalObjectCreateCount_;
    legacy_[id]=obj;
    _SetObjectID(obj.GetPointer(),id);
    if(active){obj->bActive_=true;world_.activate(id,obj->requiresTick_);}
}
void DxScriptObjectManager::ActivateObject(int id,bool active)
{
    if(Body(id)){
        auto& state=DrawData(id).flags[Index(id)];
        if(std::exchange(state.active,active)!=active){if(active)world_.activate(id,true);else world_.suspend(id);}
        return;
    }
    if(Sprite(id)){
        auto& on=sprites_.active[world_.row(id)];
        if(bool(on)!=active){
            on=active;
            if(active)world_.activate(id,false);else world_.suspend(id);
        }
        return;
    }
    auto* obj=GetObjectPointer(id);
    if(!obj||obj->IsDeleted()||obj->IsActive()==active)return;
    obj->bActive_=active;
    if(active)world_.activate(id,obj->requiresTick_);
    else world_.suspend(id);
}
std::vector<int> DxScriptObjectManager::GetValidObjectIdentifier()
{
    std::vector<int> result;
    for(int i=0;i<world_.capacity();++i)if(Exists(i))result.push_back(i);
    return result;
}
DxScriptObjectBase* DxScriptObjectManager::GetObjectPointer(int id)
{
    return world_.kind(id)==engine::world::Kind::legacy?legacy_[id].GetPointer():nullptr;
}
void DxScriptObjectManager::DeleteObject(int id)
{
    if(!Exists(id))return;
    woo::Order::mark(woo::Order::erase,id);
    properties_.release(Props(id));
    if(Sprite(id)||Body(id)){
        if(Shot(id))ReleaseShot(id);else if(Item(id))ReleaseItem(Index(id));else sprites_.erase(Index(id));
        if(world_.erase(id))world_.recycle(id);
    }else if(auto* obj=GetObjectPointer(id)){
        obj->bDeleted_=true;
        if (obj->GetObjectType() == DxScript::OBJ_SOUND) static_cast<DxSoundObject*>(obj)->ReleaseOwner();
        if(world_.erase(id))legacy_[id]=NULL;
    }
}
void DxScriptObjectManager::ClearObject()
{
    for(auto* obj:shells_)if(obj)obj->manager_=nullptr;
    shells_.clear();
    for(unsigned id=0;id<world_.capacity();++id)if(Shot(id))ReleaseShot(id);else if(Item(id))ReleaseItem(Index(id));
    legacy_.clear();
    CompactBodies(true);
    shots_={};
    items_={};
    sprites_=Columns{};
    properties_={};
    props_.assign(world_.capacity(),0);
    ClearRenderObject();
    world_.clear();
    legacy_.resize(world_.capacity());
}
gstd::ref_count_ptr<Shader> DxScriptObjectManager::GetShader(int index)
{
	if (index < 0 || index >= listShader_.size())
		return NULL;
	ref_count_ptr<Shader> shader = listShader_[index];
	return shader;
}
void DxScriptObjectManager::DeleteObjectByScriptID(_int64 idScript)
{
	if (idScript == ScriptClientBase::ID_SCRIPT_FREE)
		return;

    for(int i=0;i<world_.capacity();++i)
        if(Exists(i)&&(Sprite(i)?sprites_.owner[Index(i)]:Body(i)?DrawData(i).owner[Index(i)]:GetObjectPointer(i)->GetScriptID())==idScript)DeleteObject(i);
}
void DxScriptObjectManager::WorkActive()
{
 bool const trace=woo::Order::active()!=nullptr;
 for(std::size_t row=0;row<world_.count(trace);++row){
  auto i=world_.work(row,trace);
  if(trace)if(auto id=world_.ordered(i);Body(id))
    woo::Order::active()->body(id,world_.current(id).generation,BodyAxis(id,false),BodyAxis(id,true));
  if(trace&&Sprite(world_.ordered(i)))woo::Order::mark(woo::Order::work,world_.ordered(i),DxScript::OBJ_SPRITE_2D);
  if(auto id=world_.ordered(i);Shot(id)){
    if(trace)woo::Order::mark(woo::Order::work,id,shot_type(id));
    TickShot(id);
    continue;
  }
  if(auto id=world_.ordered(i);Item(id)){
    if(trace)woo::Order::mark(woo::Order::work,id,item_code);
    TickItem(id);
    continue;
  }
  auto obj=ActiveAt(i);
  if(obj!=NULL&&!obj->IsDeleted()){
    if(trace)woo::Order::mark(woo::Order::work,obj->GetObjectID(),obj->GetObjectType());
    obj->Work();
  }
 }
}
void DxScriptObjectManager::WorkObject()
{
 world_.compact([&](unsigned id){
   if(legacy_[id]!=NULL)legacy_[id]=NULL;
   else world_.recycle(id);
 });
 sprites_.compact(world_);
 CompactBodies();
 WorkActive();

	//音声再生
	DirectSoundManager* soundManager = DirectSoundManager::GetBase();
	std::map<std::wstring, ref_count_ptr<SoundInfo>>::iterator itrSound = mapReservedSound_.begin();
	for (; itrSound != mapReservedSound_.end(); itrSound++) {
		gstd::ref_count_ptr<SoundInfo> info = itrSound->second;
		gstd::ref_count_ptr<SoundPlayer> player = info->player_;
		SoundPlayer::PlayStyle style = info->style_;
		player->Play(style);
	}
	mapReservedSound_.clear();
}
void DxScriptObjectManager::RenderObject()
{
	PrepareRenderObject();

	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetVertexFog(bFogEnable_, fogColor_, fogStart_, fogEnd_);

	for (int iPri = 0; iPri < objRender_.size(); iPri++) {
		ref_count_ptr<Shader> shader = listShader_[iPri];
		if (shader != NULL) {
			shader->Begin();
		}

        DrawBucket(graphics,iPri);

		if (shader != NULL) {
			shader->End();
		}
	}
}
void DxScriptObjectManager::PrepareRenderObject() {
  ClearRenderObject();
  for (std::size_t i=0;i<world_.size();++i) {
    auto id=world_.ordered(i);
    if(!Exists(id))continue;
    auto sprite=Sprite(id);
    auto row=world_.row(id);
    if(!(sprite?sprites_.visible[row]:Body(id)?DrawData(id).flags[row].visible:legacy_[id]->IsVisible()))continue;
    auto pri=sprite?sprites_.priority[row]:Body(id)?DrawData(id).priority[row]:legacy_[id]->GetRenderPriority();
    if (!(pri >= 0 && pri <= 1)) return gstd::RuntimeFailure::report(StringUtility::Format(L"Render priority out of range [0,1]: %.9g", pri));
    if(!Body(id))objRender_[int(pri*(GetRenderBucketCapacity()-1)+.5)].push_back(id);
  }
  if (auto* profile = woo::Profile::get())
    for (auto const& bucket : objRender_) profile->sorted += bucket.size();
}
void DxScriptObjectManager::DrawSprite(DirectGraphics* graphics,int id){
    auto view=Row(id);
    auto row=view.row;
    auto src=view.vertices();
    int count=view.GetVertexCount();
    int type=sprites_.primitive[row];
    switch(type){
        case D3DPT_POINTLIST:break;
        case D3DPT_LINELIST:count/=2;break;
        case D3DPT_LINESTRIP:--count;break;
        case D3DPT_TRIANGLELIST:count/=3;break;
        case D3DPT_TRIANGLEFAN:case D3DPT_TRIANGLESTRIP:count-=2;break;
        default:return;
    }
    auto* camera=graphics->GetCamera2D().GetPointer();
    auto fog=graphics->IsFogEnable();
    if(fog)graphics->SetFogEnable(false);
    graphics->SetLightingEnable(false);
    graphics->SetZWriteEnalbe(false);
    graphics->SetZBufferEnable(false);
    graphics->SetBlendMode(sprites_.blend[row]);
    graphics->SetCullingMode(D3DCULL_NONE);
    woo::Mat4 mat,cam;
    auto permit=camera->IsEnable()&&sprites_.camera[row];
    if(permit)cam=camera->GetMatrix();
    std::array<VERTEX_TLX,4> local;
    std::vector<VERTEX_TLX> large;
    if(tlx_matrix(mat,sprites_.position[row],sprites_.angle[row],sprites_.scale[row],permit?&cam:nullptr)){
        if(src.size()>local.size())large.resize(src.size());
        auto* out=large.empty()?local.data():large.data();
        std::copy(src.begin(),src.end(),out);
        src={out,src.size()};
        for(auto& vertex:src){
            auto& p=vertex.position;
            woo::Vec3 v{p.x,p.y,p.z};
            woo::coord(&v,&v,&mat);
            p.x=v.x;p.y=v.y;p.z=v.z;
        }
    }
    auto* shader=sprites_.shader[row].GetPointer();
    if(shader)shader->Begin();
    graphics->session.draw_data(type, count, src.data(), {}, sprites_.texture[row].get(), 0, !shader);
    if(shader)shader->End();
    if(fog)graphics->SetFogEnable(true);
}
void DxScriptObjectManager::DrawBucket(DirectGraphics* graphics,int index,bool* cleared){
    if(unsigned(index)>=objRender_.size())return;
    graphics->session.break_sprites();
    for(auto id:objRender_[index]){
        if(Sprite(id)){DrawSprite(graphics,id);continue;}
        if(Body(id)){graphics->session.break_sprites();continue;}
        auto* obj=GetObjectPointer(id);
        if(!obj)continue;
        graphics->session.break_sprites();
        if(cleared&&!*cleared)if(auto* m=dynamic_cast<DxScriptMeshObject*>(obj)){
            auto mesh=m->GetMesh();
            if(mesh!=NULL&&mesh->IsCoordinate2D()){graphics->clear_depth();*cleared=true;}
        }
        obj->Render();
    }
    graphics->session.break_sprites();
    objRender_[index].clear();
}
void DxScriptObjectManager::ClearRenderObject()
{
	for (int iPri = 0; iPri < objRender_.size(); iPri++) {
		objRender_[iPri].clear();
	}
}
void DxScriptObjectManager::SetShader(gstd::ref_count_ptr<Shader> shader, double min, double max)
{
	int tPriMin = (int)(min * (listShader_.size() - 1) + 0.5);
	int tPriMax = (int)(max * (listShader_.size() - 1) + 0.5);
	for (int iPri = tPriMin; iPri <= tPriMax; iPri++) {
		if (iPri < 0 || iPri >= listShader_.size())
			break;
		listShader_[iPri] = shader;
	}
}
void DxScriptObjectManager::ResetShader()
{
	ResetShader(0, listShader_.size());
}
void DxScriptObjectManager::ResetShader(double min, double max)
{
	SetShader(NULL, min, max);
}

void DxScriptObjectManager::ReserveSound(ref_count_ptr<SoundPlayer> player, SoundPlayer::PlayStyle& style)
{
	ref_count_ptr<SoundInfo> info = new SoundInfo();
	info->player_ = player;
	info->style_ = style;

	std::wstring path = player->GetPath();
	mapReservedSound_[path] = info;
}
void DxScriptObjectManager::DeleteReservedSound(gstd::ref_count_ptr<SoundPlayer> player)
{
	std::wstring path = player->GetPath();
	mapReservedSound_.erase(path);
}
void DxScriptObjectManager::SetFogParam(bool bEnable, D3DCOLOR fogColor, float start, float end)
{
	bFogEnable_ = bEnable;
	fogColor_ = fogColor;
	fogStart_ = start;
	fogEnd_ = end;
}

/**********************************************************
//DxScript
**********************************************************/
namespace {
enum class DxConst : int {
  ID_INVALID = DxScript::ID_INVALID,
  OBJ_PRIMITIVE_2D = DxScript::OBJ_PRIMITIVE_2D,
  OBJ_SPRITE_2D = DxScript::OBJ_SPRITE_2D,
  OBJ_SPRITE_LIST_2D = DxScript::OBJ_SPRITE_LIST_2D,
  OBJ_PRIMITIVE_3D = DxScript::OBJ_PRIMITIVE_3D,
  OBJ_SPRITE_3D = DxScript::OBJ_SPRITE_3D,
  OBJ_TRAJECTORY_3D = DxScript::OBJ_TRAJECTORY_3D,
  OBJ_SHADER = DxScript::OBJ_SHADER,
  OBJ_MESH = DxScript::OBJ_MESH,
  OBJ_TEXT = DxScript::OBJ_TEXT,
  OBJ_SOUND = DxScript::OBJ_SOUND,
  OBJ_FILE_TEXT = DxScript::OBJ_FILE_TEXT,
  OBJ_FILE_BINARY = DxScript::OBJ_FILE_BINARY,
  BLEND_NONE = DirectGraphics::MODE_BLEND_NONE,
  BLEND_ALPHA = DirectGraphics::MODE_BLEND_ALPHA,
  BLEND_ADD_RGB = DirectGraphics::MODE_BLEND_ADD_RGB,
  BLEND_ADD_ARGB = DirectGraphics::MODE_BLEND_ADD_ARGB,
  BLEND_MULTIPLY = DirectGraphics::MODE_BLEND_MULTIPLY,
  BLEND_SUBTRACT = DirectGraphics::MODE_BLEND_SUBTRACT,
  BLEND_SHADOW = DirectGraphics::MODE_BLEND_SHADOW,
  BLEND_INV_DESTRGB = DirectGraphics::MODE_BLEND_INV_DESTRGB,
  CULL_NONE = D3DCULL_NONE,
  CULL_CW = D3DCULL_CW,
  CULL_CCW = D3DCULL_CCW,
  PRIMITIVE_POINT_LIST = D3DPT_POINTLIST,
  PRIMITIVE_LINELIST = D3DPT_LINELIST,
  PRIMITIVE_LINESTRIP = D3DPT_LINESTRIP,
  PRIMITIVE_TRIANGLELIST = D3DPT_TRIANGLELIST,
  PRIMITIVE_TRIANGLESTRIP = D3DPT_TRIANGLESTRIP,
  PRIMITIVE_TRIANGLEFAN = D3DPT_TRIANGLEFAN,
  BORDER_NONE = DxFont::BORDER_NONE,
  BORDER_FULL = DxFont::BORDER_FULL,
  BORDER_SHADOW = DxFont::BORDER_SHADOW,
  SOUND_BGM = SoundDivision::DIVISION_BGM,
  SOUND_SE = SoundDivision::DIVISION_SE,
  SOUND_VOICE = SoundDivision::DIVISION_VOICE,
  ALIGNMENT_LEFT = DxText::ALIGNMENT_LEFT,
  ALIGNMENT_RIGHT = DxText::ALIGNMENT_RIGHT,
  ALIGNMENT_CENTER = DxText::ALIGNMENT_CENTER,
  CODE_ACP = DxScript::CODE_ACP,
  CODE_UTF8 = DxScript::CODE_UTF8,
  CODE_UTF16LE = DxScript::CODE_UTF16LE,
  CODE_UTF16BE = DxScript::CODE_UTF16BE,
  ENDIAN_LITTLE = ByteOrder::ENDIAN_LITTLE,
  ENDIAN_BIG = ByteOrder::ENDIAN_BIG,
  KEY_FREE = KEY_FREE,
  KEY_PUSH = KEY_PUSH,
  KEY_PULL = KEY_PULL,
  KEY_HOLD = KEY_HOLD,
  MOUSE_LEFT = DI_MOUSE_LEFT,
  MOUSE_RIGHT = DI_MOUSE_RIGHT,
  MOUSE_MIDDLE = DI_MOUSE_MIDDLE,
  KEY_ESCAPE = DIK_ESCAPE,
  KEY_1 = DIK_1,
  KEY_2 = DIK_2,
  KEY_3 = DIK_3,
  KEY_4 = DIK_4,
  KEY_5 = DIK_5,
  KEY_6 = DIK_6,
  KEY_7 = DIK_7,
  KEY_8 = DIK_8,
  KEY_9 = DIK_9,
  KEY_0 = DIK_0,
  KEY_MINUS = DIK_MINUS,
  KEY_EQUALS = DIK_EQUALS,
  KEY_BACK = DIK_BACK,
  KEY_TAB = DIK_TAB,
  KEY_Q = DIK_Q,
  KEY_W = DIK_W,
  KEY_E = DIK_E,
  KEY_R = DIK_R,
  KEY_T = DIK_T,
  KEY_Y = DIK_Y,
  KEY_U = DIK_U,
  KEY_I = DIK_I,
  KEY_O = DIK_O,
  KEY_P = DIK_P,
  KEY_LBRACKET = DIK_LBRACKET,
  KEY_RBRACKET = DIK_RBRACKET,
  KEY_RETURN = DIK_RETURN,
  KEY_LCONTROL = DIK_LCONTROL,
  KEY_A = DIK_A,
  KEY_S = DIK_S,
  KEY_D = DIK_D,
  KEY_F = DIK_F,
  KEY_G = DIK_G,
  KEY_H = DIK_H,
  KEY_J = DIK_J,
  KEY_K = DIK_K,
  KEY_L = DIK_L,
  KEY_SEMICOLON = DIK_SEMICOLON,
  KEY_APOSTROPHE = DIK_APOSTROPHE,
  KEY_GRAVE = DIK_GRAVE,
  KEY_LSHIFT = DIK_LSHIFT,
  KEY_BACKSLASH = DIK_BACKSLASH,
  KEY_Z = DIK_Z,
  KEY_X = DIK_X,
  KEY_C = DIK_C,
  KEY_V = DIK_V,
  KEY_B = DIK_B,
  KEY_N = DIK_N,
  KEY_M = DIK_M,
  KEY_COMMA = DIK_COMMA,
  KEY_PERIOD = DIK_PERIOD,
  KEY_SLASH = DIK_SLASH,
  KEY_RSHIFT = DIK_RSHIFT,
  KEY_MULTIPLY = DIK_MULTIPLY,
  KEY_LMENU = DIK_LMENU,
  KEY_SPACE = DIK_SPACE,
  KEY_CAPITAL = DIK_CAPITAL,
  KEY_F1 = DIK_F1,
  KEY_F2 = DIK_F2,
  KEY_F3 = DIK_F3,
  KEY_F4 = DIK_F4,
  KEY_F5 = DIK_F5,
  KEY_F6 = DIK_F6,
  KEY_F7 = DIK_F7,
  KEY_F8 = DIK_F8,
  KEY_F9 = DIK_F9,
  KEY_F10 = DIK_F10,
  KEY_NUMLOCK = DIK_NUMLOCK,
  KEY_SCROLL = DIK_SCROLL,
  KEY_NUMPAD7 = DIK_NUMPAD7,
  KEY_NUMPAD8 = DIK_NUMPAD8,
  KEY_NUMPAD9 = DIK_NUMPAD9,
  KEY_SUBTRACT = DIK_SUBTRACT,
  KEY_NUMPAD4 = DIK_NUMPAD4,
  KEY_NUMPAD5 = DIK_NUMPAD5,
  KEY_NUMPAD6 = DIK_NUMPAD6,
  KEY_ADD = DIK_ADD,
  KEY_NUMPAD1 = DIK_NUMPAD1,
  KEY_NUMPAD2 = DIK_NUMPAD2,
  KEY_NUMPAD3 = DIK_NUMPAD3,
  KEY_NUMPAD0 = DIK_NUMPAD0,
  KEY_DECIMAL = DIK_DECIMAL,
  KEY_F11 = DIK_F11,
  KEY_F12 = DIK_F12,
  KEY_F13 = DIK_F13,
  KEY_F14 = DIK_F14,
  KEY_F15 = DIK_F15,
  KEY_KANA = DIK_KANA,
  KEY_CONVERT = DIK_CONVERT,
  KEY_NOCONVERT = DIK_NOCONVERT,
  KEY_YEN = DIK_YEN,
  KEY_NUMPADEQUALS = DIK_NUMPADEQUALS,
  KEY_CIRCUMFLEX = DIK_CIRCUMFLEX,
  KEY_AT = DIK_AT,
  KEY_COLON = DIK_COLON,
  KEY_UNDERLINE = DIK_UNDERLINE,
  KEY_KANJI = DIK_KANJI,
  KEY_STOP = DIK_STOP,
  KEY_AX = DIK_AX,
  KEY_UNLABELED = DIK_UNLABELED,
  KEY_NUMPADENTER = DIK_NUMPADENTER,
  KEY_RCONTROL = DIK_RCONTROL,
  KEY_NUMPADCOMMA = DIK_NUMPADCOMMA,
  KEY_DIVIDE = DIK_DIVIDE,
  KEY_SYSRQ = DIK_SYSRQ,
  KEY_RMENU = DIK_RMENU,
  KEY_PAUSE = DIK_PAUSE,
  KEY_HOME = DIK_HOME,
  KEY_UP = DIK_UP,
  KEY_PRIOR = DIK_PRIOR,
  KEY_LEFT = DIK_LEFT,
  KEY_RIGHT = DIK_RIGHT,
  KEY_END = DIK_END,
  KEY_DOWN = DIK_DOWN,
  KEY_NEXT = DIK_NEXT,
  KEY_INSERT = DIK_INSERT,
  KEY_DELETE = DIK_DELETE,
  KEY_LWIN = DIK_LWIN,
  KEY_RWIN = DIK_RWIN,
  KEY_APPS = DIK_APPS,
  KEY_POWER = DIK_POWER,
  KEY_SLEEP = DIK_SLEEP,
};
constexpr auto dxFunctions = ::engine::script::collect_bindings<DxScript, BindingAdapter>();
constexpr auto dxConstants = ::engine::script::collect_constants<DxConst, function,
  [](std::string_view name, auto n) { return function{name, constant<n.value>::func, 0}; }>();
static_assert(dxFunctions.size() == 222);
static_assert(dxConstants.size() == 175);
}  // namespace

DxScript::DxScript()
{
	_AddFunction<dxFunctions>();
	_AddFunction<dxConstants>();
	objManager_ = new DxScriptObjectManager();
}
DxScript::~DxScript()
{
	_ClearResource();
}
void DxScript::_ClearResource()
{
	mapTexture_.clear();
	++mapTextureVersion_;
    last_texture_path_ = nullptr;
    last_texture_key_ = {};
    texturePaths_.clear();
	mapMesh_.clear();

	std::map<std::wstring, gstd::ref_count_ptr<SoundPlayer>>::iterator itrSound;
	for (itrSound = mapSoundPlayer_.begin(); itrSound != mapSoundPlayer_.end(); itrSound++) {
		SoundPlayer* player = (itrSound->second).GetPointer();
		player->Delete();
	}
	mapSoundPlayer_.clear();
}
int DxScript::AddObject(gstd::ref_count_ptr<DxScriptObjectBase>::unsync obj, bool bActivate)
{
	obj->idScript_ = idScript_;
	return objManager_->AddObject(obj, bActivate);
}
gstd::ref_count_ptr<Texture> DxScript::_GetTexture(std::wstring name)
{
	gstd::ref_count_ptr<Texture> res;
	if (mapTexture_.find(name) != mapTexture_.end()) {
		res = mapTexture_[name];
	}
	return res;
}

//Dx関数：システム系系
bool DxScript::Func_InstallFont(std::wstring path) {
  DirectSoundManager* manager = DirectSoundManager::GetBase();

  path                     = PathProperty::GetUnique(path);
  DxTextRenderer* renderer = DxTextRenderer::GetBase();
  return renderer->AddFontFromFile(path);
}

// Dx関数：音声系
bool DxScript::Func_LoadSound(std::wstring path) {
  DirectSoundManager* manager = DirectSoundManager::GetBase();

  path = PathProperty::GetUnique(path);
  if (mapSoundPlayer_.find(path) != mapSoundPlayer_.end()) return true;

  ref_count_ptr<SoundPlayer> player = manager->GetPlayer(path, true);
  if (player != NULL) { mapSoundPlayer_[path] = player; }
  return player != NULL;
}

void DxScript::Func_RemoveSound(std::wstring path) {
  DirectSoundManager* manager = DirectSoundManager::GetBase();

  path = PathProperty::GetUnique(path);
  if (mapSoundPlayer_.find(path) == mapSoundPlayer_.end()) return;

  ref_count_ptr<SoundPlayer> player = mapSoundPlayer_[path];
  player->Delete();
  mapSoundPlayer_.erase(path);
}

void DxScript::Func_PlayBGM(std::wstring path, double loopStart, double loopEnd) {
  DirectSoundManager* manager = DirectSoundManager::GetBase();

  path = PathProperty::GetUnique(path);
  if (mapSoundPlayer_.find(path) == mapSoundPlayer_.end()) return;

  ref_count_ptr<SoundPlayer> player = mapSoundPlayer_[path];
  player->SetSoundDivision(SoundDivision::DIVISION_BGM);

  SoundPlayer::PlayStyle style;
  style.SetLoopEnable(true);
  style.SetLoopStartTime(loopStart);
  style.SetLoopEndTime(loopEnd);
  // player->Play(style);
  GetObjectManager()->ReserveSound(player, style);
}

void DxScript::Func_PlaySE(std::wstring path) {
  DirectSoundManager* manager = DirectSoundManager::GetBase();

  path = PathProperty::GetUnique(path);
  if (mapSoundPlayer_.find(path) == mapSoundPlayer_.end()) return;

  ref_count_ptr<SoundPlayer> player = mapSoundPlayer_[path];
  player->SetSoundDivision(SoundDivision::DIVISION_SE);

  SoundPlayer::PlayStyle style;
  style.SetLoopEnable(false);
  // player->Play(style);
  GetObjectManager()->ReserveSound(player, style);
}

void DxScript::Func_StopSound(std::wstring path) {
  DirectSoundManager* manager = DirectSoundManager::GetBase();

  path = PathProperty::GetUnique(path);
  if (mapSoundPlayer_.find(path) == mapSoundPlayer_.end()) return;

  ref_count_ptr<SoundPlayer> player = mapSoundPlayer_[path];
  player->Stop();
  GetObjectManager()->DeleteReservedSound(player);
}

// Dx関数：キー系
double DxScript::Func_GetKeyState(int key) {
  DirectInput* input = DirectInput::GetBase();
  double       res   = input->GetKeyState(key);
  return res;
}

double DxScript::Func_GetMouseX() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetMousePosition().x;
  return res;
}

double DxScript::Func_GetMouseY() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetMousePosition().y;
  return res;
}

double DxScript::Func_GetMouseMoveZ() {
  DirectInput* input = DirectInput::GetBase();
  double       res   = input->GetMouseMoveZ();
  return res;
}

double DxScript::Func_GetMouseState(double button) {
  DirectInput* input = DirectInput::GetBase();
  double       res   = input->GetMouseState(button);
  return res;
}

double DxScript::Func_GetVirtualKeyState(double key) {
  double             res   = KEY_FREE;
  VirtualKeyManager* input = dynamic_cast<VirtualKeyManager*>(DirectInput::GetBase());
  if (input != NULL) {
    int id = (int) (key);
    res    = input->GetVirtualKeyState(id);
  }
  return res;
}

void DxScript::Func_SetVirtualKeyState(double key, double input_state) {
  VirtualKeyManager* input = dynamic_cast<VirtualKeyManager*>(DirectInput::GetBase());
  if (input != NULL) {
    int                       id    = (int) (key);
    int                       state = (int) (input_state);
    ref_count_ptr<VirtualKey> vkey  = input->GetVirtualKey(id);
    if (vkey != NULL) { vkey->SetKeyState(state); }
  }
}

// Dx関数：描画系
int DxScript::Func_GetScreenWidth() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  int             res      = graphics->GetScreenWidth();
  return res;
}

int DxScript::Func_GetScreenHeight() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  int             res      = graphics->GetScreenHeight();
  return res;
}

bool DxScript::Func_LoadTexture(std::wstring path) {
  bool res = true;
  path     = PathProperty::GetUnique(path);

  if (mapTexture_.find(path) == mapTexture_.end()) {
    ref_count_ptr<Texture> texture = new Texture();
    res                            = texture->CreateFromFile(path);
    if (res) {
      Lock lock(criticalSection_);
      mapTexture_[path] = texture;
      ++mapTextureVersion_;
    }
  }
  return res;
}

bool DxScript::Func_LoadTextureInLoadThread(std::wstring path) {
  bool res = true;
  path     = PathProperty::GetUnique(path);

  if (mapTexture_.find(path) == mapTexture_.end()) {
    ref_count_ptr<Texture> texture = new Texture();
    bool                   res     = texture->CreateFromFileInLoadThread(path);
    if (res) {
      Lock lock(criticalSection_);
      mapTexture_[path] = texture;
      ++mapTextureVersion_;
    }
  }
  return res;
}

void DxScript::Func_RemoveTexture(std::wstring path) {
  path = PathProperty::GetUnique(path);
  {
    Lock lock(criticalSection_);
    if (mapTexture_.erase(path)) ++mapTextureVersion_;
  }
}

double DxScript::Func_GetTextureWidth(std::wstring path) {
  double res = 0;

  path                           = PathProperty::GetUnique(path);
  TextureManager* textureManager = TextureManager::GetBase();

  auto textureData = textureManager->GetTextureData(path);
  if (textureData != NULL) {
    ImageSize imageInfo = textureData->GetImageInfo();
    res                 = imageInfo.Width;
  }
  return res;
}

double DxScript::Func_GetTextureHeight(std::wstring path) {
  double res = 0;

  path                           = PathProperty::GetUnique(path);
  TextureManager* textureManager = TextureManager::GetBase();

  auto textureData = textureManager->GetTextureData(path);
  if (textureData != NULL) {
    ImageSize imageInfo = textureData->GetImageInfo();
    res                 = imageInfo.Height;
  }
  return res;
}

void DxScript::Func_SetFogEnable(bool bEnable) { GetObjectManager()->SetFogParam(bEnable, 0, 0, 0); }

void DxScript::Func_SetFogParam(double start, double end, int r, int g, int b) {
  D3DCOLOR color = D3DCOLOR_ARGB(255, r, g, b);
  GetObjectManager()->SetFogParam(true, color, start, end);
}

bool DxScript::Func_CreateRenderTarget(std::wstring name) {
  bool res = true;

  if (mapTexture_.find(name) == mapTexture_.end()) {
    ref_count_ptr<Texture> texture = new Texture();
    res                            = texture->CreateRenderTarget(name);
    if (res) {
      Lock lock(criticalSection_);
      mapTexture_[name] = texture;
      ++mapTextureVersion_;
    }
  }
  return res;
}

void DxScript::Func_SetRenderTarget(std::wstring name) {
  TextureManager* textureManager = TextureManager::GetBase();

  ref_count_ptr<Texture> texture = _GetTexture(name);
  if (texture == NULL) texture = textureManager->GetTexture(name);
  if (texture == NULL) return;

  DirectGraphics*        graphics = DirectGraphics::GetBase();
  ref_count_ptr<Texture> current  = graphics->GetRenderTarget();
  if (!graphics->rendering()) return;
  graphics->SetRenderTarget(texture);
  graphics->ClearRenderTarget();
  graphics->SetRenderTarget(current);
}

std::wstring DxScript::Func_GetTransitionRenderTargetName() {
  std::wstring res = TextureManager::TARGET_TRANSITION;
  return res;
}

void DxScript::Func_SaveRenderedTextureA1(std::wstring nameTexture, std::wstring path) {
  path = PathProperty::GetUnique(path);

  TextureManager* textureManager = TextureManager::GetBase();
  DirectGraphics* graphics       = DirectGraphics::GetBase();

  ref_count_ptr<Texture> texture = _GetTexture(nameTexture);
  if (texture == NULL) texture = textureManager->GetTexture(nameTexture);

  if (texture != NULL) {
    // フォルダ生成
    std::wstring dir = PathProperty::GetFileDirectory(path);
    File         fDir(dir);
    fDir.CreateDirectory();

    // 保存
    RECT rect = {0, 0, graphics->GetScreenWidth(), graphics->GetScreenHeight()};
    DirectGraphics::GetBase()->save_surface(texture.GetPointer(), path, &rect);
  }
}

void DxScript::Func_SaveRenderedTextureA2(
  std::wstring nameTexture,
  std::wstring path,
  int          rcLeft,
  int          rcTop,
  int          rcRight,
  int          rcBottom
) {
  path = PathProperty::GetUnique(path);

  TextureManager* textureManager = TextureManager::GetBase();
  DirectGraphics* graphics       = DirectGraphics::GetBase();

  ref_count_ptr<Texture> texture = _GetTexture(nameTexture);
  if (texture == NULL) texture = textureManager->GetTexture(nameTexture);
  if (texture != NULL) {
    // フォルダ生成
    std::wstring dir = PathProperty::GetFileDirectory(path);
    File         fDir(dir);
    fDir.CreateDirectory();

    // 保存
    RECT rect = {rcLeft, rcTop, rcRight, rcBottom};
    DirectGraphics::GetBase()->save_surface(texture.GetPointer(), path, &rect);
  }
}

bool DxScript::Func_IsPixelShaderSupported(double major_version, double minor_version) {
  ref_count_ptr<Shader> shader = NULL;

  int major = (int) (major_version + 0.5);
  int minor = (int) (minor_version + 0.5);

  DirectGraphics* graphics = DirectGraphics::GetBase();
  bool            res      = graphics->IsPixelShaderSupported(major, minor);
  return res;
}

void DxScript::Func_SetShader(int id, double min, double max) {
  if (!objManager_->Renderable(id)) return;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id);

  gstd::ref_count_ptr<DxScriptObjectManager> objectManager = GetObjectManager();
  objectManager->SetShader(shader, min, max);
}

void DxScript::Func_SetShaderI(int id, double first, double last) {
  if (!objManager_->Renderable(id)) return;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id);

  int size = GetObjectManager()->GetRenderBucketCapacity();
  int min  = (int) (first + 0.5);
  int max  = (int) (last + 0.5);

  double priMin = (double) min / (double) (size - 1);
  double priMax = (double) max / (double) (size - 1);

  gstd::ref_count_ptr<DxScriptObjectManager> objectManager = GetObjectManager();
  objectManager->SetShader(shader, priMin, priMax);
}

void DxScript::Func_ResetShader(double min, double max) {
  ref_count_ptr<Shader> shader = NULL;

  gstd::ref_count_ptr<DxScriptObjectManager> objectManager = GetObjectManager();
  objectManager->SetShader(shader, min, max);
}

void DxScript::Func_ResetShaderI(double first, double last) {
  ref_count_ptr<Shader> shader = NULL;

  int size = GetObjectManager()->GetRenderBucketCapacity();
  int min  = (int) (first + 0.5);
  int max  = (int) (last + 0.5);

  double priMin = (double) min / (double) (size - 1);
  double priMax = (double) max / (double) (size - 1);

  gstd::ref_count_ptr<DxScriptObjectManager> objectManager = GetObjectManager();
  objectManager->SetShader(shader, priMin, priMax);
}

// Dx関数：カメラ3D
void DxScript::Func_SetCameraFocusX(double setting) {
  float           x        = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetFocusX(x);
}

void DxScript::Func_SetCameraFocusY(double setting) {
  float           y        = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetFocusY(y);
}

void DxScript::Func_SetCameraFocusZ(double setting) {
  float           z        = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetFocusZ(z);
}

void DxScript::Func_SetCameraFocusXYZ(float x, float y, float z) {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetFocusX(x);
  graphics->GetCamera()->SetFocusY(y);
  graphics->GetCamera()->SetFocusZ(z);
}

void DxScript::Func_SetCameraRadius(double setting) {
  float           r        = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetRadius(r);
}

void DxScript::Func_SetCameraAzimuthAngle(double setting) {
  float           angle    = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetAzimuthAngle(angle);
}

void DxScript::Func_SetCameraElevationAngle(double setting) {
  float           angle    = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetElevationAngle(angle);
}

void DxScript::Func_SetCameraYaw(double setting) {
  float           angle    = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetYaw(angle);
}

void DxScript::Func_SetCameraPitch(double setting) {
  float           angle    = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetPitch(angle);
}

void DxScript::Func_SetCameraRoll(double setting) {
  float           angle    = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera()->SetRoll(angle);
}

double DxScript::Func_GetCameraX() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetCameraPosition().x;
  return res;
}

double DxScript::Func_GetCameraY() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetCameraPosition().y;
  return res;
}

double DxScript::Func_GetCameraZ() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetCameraPosition().z;
  return res;
}

double DxScript::Func_GetCameraFocusX() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetFocusPosition().x;
  return res;
}

double DxScript::Func_GetCameraFocusY() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetFocusPosition().y;
  return res;
}

double DxScript::Func_GetCameraFocusZ() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetFocusPosition().z;
  return res;
}

double DxScript::Func_GetCameraRadius() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetRadius();
  return res;
}

double DxScript::Func_GetCameraAzimuthAngle() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetAzimuthAngle();
  return res;
}

double DxScript::Func_GetCameraElevationAngle() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetElevationAngle();
  return res;
}

double DxScript::Func_GetCameraYaw() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetYaw();
  return res;
}

double DxScript::Func_GetCameraPitch() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetPitch();
  return res;
}

double DxScript::Func_GetCameraRoll() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera()->GetRoll();
  return res;
}

void DxScript::Func_SetCameraPerspectiveClip(double clipNear, double clipFar) {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  int             width    = graphics->GetScreenWidth();
  int             height   = graphics->GetScreenHeight();

  graphics->GetCamera()->SetProjectionMatrix(width, height, clipNear, clipFar);
}

// Dx関数：カメラ2D
void DxScript::Func_Set2DCameraFocusX(double setting) {
  float           x        = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera2D()->SetFocusX(x);
}

void DxScript::Func_Set2DCameraFocusY(double setting) {
  float           y        = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera2D()->SetFocusY(y);
}

void DxScript::Func_Set2DCameraAngleZ(double setting) {
  float           angle    = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera2D()->SetAngleZ(angle);
}

void DxScript::Func_Set2DCameraRatio(double setting) {
  float           ratio    = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera2D()->SetRatio(ratio);
}

void DxScript::Func_Set2DCameraRatioX(double setting) {
  float           ratio    = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera2D()->SetRatioX(ratio);
}

void DxScript::Func_Set2DCameraRatioY(double setting) {
  float           ratio    = setting;
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera2D()->SetRatioY(ratio);
}

void DxScript::Func_Reset2DCamera() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  graphics->GetCamera2D()->Reset();
}

double DxScript::Func_Get2DCameraX() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera2D()->GetFocusX();
  return res;
}

double DxScript::Func_Get2DCameraY() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera2D()->GetFocusY();
  return res;
}

double DxScript::Func_Get2DCameraAngleZ() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera2D()->GetAngleZ();
  return res;
}

double DxScript::Func_Get2DCameraRatio() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera2D()->GetRatio();
  return res;
}

double DxScript::Func_Get2DCameraRatioX() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera2D()->GetRatioX();
  return res;
}

double DxScript::Func_Get2DCameraRatioY() {
  DirectGraphics* graphics = DirectGraphics::GetBase();
  double          res      = graphics->GetCamera2D()->GetRatioY();
  return res;
}

// Dx関数：その他
double DxScript::Func_GetObjectDistance(int id1, int id2) {
  woo::Vec3 p1;
  if (!objManager_->Position(id1, p1)) return (double) -1;

  woo::Vec3 p2;
  if (!objManager_->Position(id2, p2)) return (double) -1;

  int tx = p1.x - p2.x;
  int ty = p1.y - p2.y;
  int tz = p1.z - p2.z;

  double res = std::sqrt(gstd::Math::Square(tx) + gstd::Math::Square(ty) + gstd::Math::Square(tz));
  return res;
}

std::vector<double> DxScript::Func_GetObject2dPosition(int id) {
  woo::Vec3 pos{};
  if (!objManager_->Position(id, pos)) { RaiseError(L"error invalid object"); return {}; }

  DirectGraphics*               graphics = DirectGraphics::GetBase();
  gstd::ref_count_ptr<DxCamera> camera   = graphics->GetCamera();

  woo::Vec2           point = camera->TransformCoordinateTo2D(pos);
  std::vector<double> listRes;
  listRes.push_back(point.x);
  listRes.push_back(point.y);

  return listRes;
}

std::vector<double> DxScript::Func_Get2dPosition(double px, double py, double pz) {
  woo::Vec3 pos(px, py, pz);

  DirectGraphics*               graphics = DirectGraphics::GetBase();
  gstd::ref_count_ptr<DxCamera> camera   = graphics->GetCamera();
  woo::Vec2                     point    = camera->TransformCoordinateTo2D(pos);
  std::vector<double>           listRes;
  listRes.push_back(point.x);
  listRes.push_back(point.y);

  return listRes;
}

// Dx関数：オブジェクト操作(共通)
void DxScript::Func_Obj_Delete(int id) {
  if (!CheckRunInMainThread()) return;
  DeleteObject(id);
}

bool DxScript::Func_Obj_IsDeleted(int id) {
  auto& manager = Objects();
  return bool(!manager.Exists(id));
}

void DxScript::Func_Obj_SetVisible(int id, bool visible) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.visible[manager.Index(id)] = visible;
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].visible = visible;
  else if (auto* obj = manager.GetObjectPointer(id)) obj->bVisible_ = visible;
}

bool DxScript::Func_Obj_IsVisible(int id) {
  auto& manager = Objects();
  return bool(
    manager.Sprite(id) ? manager.sprites_.visible[manager.Index(id)]
    : manager.Body(id) ? manager.DrawData(id).flags[manager.Index(id)].visible
                       : manager.Exists(id) && manager.GetObjectPointer(id)->IsVisible()
  );
}

void DxScript::Func_Obj_SetRenderPriority(int id, double priority) {
  auto& manager = Objects();
  auto  pri     = std::clamp(priority, 0., 1.);
  if (manager.Sprite(id)) manager.sprites_.priority[manager.Index(id)] = pri;
  else if (manager.Body(id)) manager.DrawData(id).priority[manager.Index(id)] = pri;
  else if (auto* obj = manager.GetObjectPointer(id)) obj->SetRenderPriority(pri);
}

void DxScript::Func_Obj_SetRenderPriorityI(int id, double priority) {
  auto& manager = Objects();
  auto  pri     = std::clamp(double(int(priority + .5)) / (manager.GetRenderBucketCapacity() - 1), 0., 1.);
  if (manager.Sprite(id)) manager.sprites_.priority[manager.Index(id)] = pri;
  else if (manager.Body(id)) manager.DrawData(id).priority[manager.Index(id)] = pri;
  else if (auto* obj = manager.GetObjectPointer(id)) obj->SetRenderPriority(pri);
}

double DxScript::Func_Obj_GetRenderPriority(int id) {
  auto& manager = Objects();
  auto  pri     = manager.Sprite(id) ? manager.sprites_.priority[manager.Index(id)]
                : manager.Body(id)   ? manager.DrawData(id).priority[manager.Index(id)]
                : manager.Exists(id) ? manager.GetObjectPointer(id)->GetRenderPriority()
                                     : 0.;
  return double(pri);
}

double DxScript::Func_Obj_GetRenderPriorityI(int id) {
  auto& manager = Objects();
  auto  pri     = manager.Sprite(id) ? manager.sprites_.priority[manager.Index(id)]
                : manager.Body(id)   ? manager.DrawData(id).priority[manager.Index(id)]
                : manager.Exists(id) ? manager.GetObjectPointer(id)->GetRenderPriority()
                                     : 0.;
  return double(int(pri * (manager.GetRenderBucketCapacity() - 1) + .5));
}

static auto property_key(script_machine& machine, DxScriptObjectManager& manager, value const& name) {
  auto& store = manager.properties_;
  return machine.data_sites()[0].property(name, store.epoch, [&] {
    auto view = name.points();
    if (!view.empty()) return store.intern(view);
    return store.intern(engine::text::to_utf32(name.as_string()).value_or(U""));
  });
}

namespace {
enum class PropertyOp { read, fallback, write, erase, exists };

value property(
  script_machine&        vm,
  DxScriptObjectManager& objects,
  int                    id,
  value const&           name,
  PropertyOp             op,
  value const*           data = nullptr
) {
  if (!objects.Exists(id)) return op == PropertyOp::fallback ? *data : value{};
  auto& head  = objects.Props(id);
  auto& store = objects.properties_;
  auto  key   = property_key(vm, objects, name);
  if (op == PropertyOp::erase) {
    store.erase({head, key});
    return {};
  }
  auto* found = store.locate(head, key, op == PropertyOp::write);
  if (op == PropertyOp::exists) return value(vm.get_engine()->get_boolean_type(), bool(found));
  if (op == PropertyOp::write) {
    *found = *data;
    return {};
  }
  return found ? *found : op == PropertyOp::fallback ? *data : value{};
}
}  // namespace

gstd::value DxScript::Func_Obj_GetValue(gstd::script_machine& vm, int id, gstd::value const& key) {
  return property(vm, Objects(), id, key, PropertyOp::read);
}

gstd::value
DxScript::Func_Obj_GetValueD(gstd::script_machine& vm, int id, gstd::value const& key, gstd::value const& data) {
  return property(vm, Objects(), id, key, PropertyOp::fallback, &data);
}

void DxScript::Func_Obj_SetValue(gstd::script_machine& vm, int id, gstd::value const& key, gstd::value const& data) {
  property(vm, Objects(), id, key, PropertyOp::write, &data);
}

void DxScript::Func_Obj_DeleteValue(gstd::script_machine& vm, int id, gstd::value const& key) {
  property(vm, Objects(), id, key, PropertyOp::erase);
}

gstd::value DxScript::Func_Obj_IsValueExists(gstd::script_machine& vm, int id, gstd::value const& key) {
  return property(vm, Objects(), id, key, PropertyOp::exists);
}

double DxScript::Func_Obj_GetType(int id) {
  auto& manager = Objects();
  return double(
    manager.Sprite(id)   ? OBJ_SPRITE_2D
    : manager.Shot(id)   ? manager.shot_type(id)
    : manager.Body(id)   ? manager.item_code
    : manager.Exists(id) ? manager.GetObjectPointer(id)->GetObjectType()
                         : OBJ_INVALID
  );
}

// Dx関数：オブジェクト操作(RenderObject)
void DxScript::Func_ObjRender_SetX(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)].x = setting;
  else if (manager.Body(id)) manager.BodyAxis(id, false, setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetX(setting); }
}

void DxScript::Func_ObjRender_SetY(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)].y = setting;
  else if (manager.Body(id)) manager.BodyAxis(id, true, setting);
  else if (auto* obj = manager.RenderAt(id)) { obj->SetY(setting); }
}

void DxScript::Func_ObjRender_SetZ(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)].z = setting;
  else if (manager.Body(id)) manager.DrawData(id).z[manager.Index(id)] = setting;
  else if (auto* obj = manager.RenderAt(id)) { obj->SetZ(setting); }
}

void DxScript::Func_ObjRender_SetPosition(int id, double x, double y, double z) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.position[manager.Index(id)] = woo::Vec3(x, y, z);
  else if (manager.Body(id)) {
    auto i = manager.Index(id);
    manager.BodyAxis(id, false, x);
    manager.BodyAxis(id, true, y);
    manager.DrawData(id).z[i] = z;
  } else if (auto* obj = manager.RenderAt(id)) {
    obj->SetX(x);
    obj->SetY(y);
    obj->SetZ(z);
  }
}

void DxScript::Func_ObjRender_SetAngleX(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)].x = setting;
  else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)].x = setting;
  else if (auto* obj = manager.RenderAt(id)) { obj->SetAngleX(setting); }
}

void DxScript::Func_ObjRender_SetAngleY(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)].y = setting;
  else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)].y = setting;
  else if (auto* obj = manager.RenderAt(id)) { obj->SetAngleY(setting); }
}

void DxScript::Func_ObjRender_SetAngleZ(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)].z = setting;
  else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)].z = setting;
  else if (auto* obj = manager.RenderAt(id)) { obj->SetAngleZ(setting); }
}

void DxScript::Func_ObjRender_SetAngleXYZ(int id, double x, double y, double z) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.angle[manager.Index(id)] = woo::Vec3(x, y, z);
  else if (manager.Body(id)) manager.DrawData(id).angle[manager.Index(id)] = woo::Vec3(x, y, z);
  else if (auto* obj = manager.RenderAt(id)) {
    obj->SetAngleX(x);
    obj->SetAngleY(y);
    obj->SetAngleZ(z);
  }
}

void DxScript::Func_ObjRender_SetScaleX(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)].x = setting;
  else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)].x = setting;
  else if (auto* obj = manager.RenderAt(id)) { obj->SetScaleX(setting); }
}

void DxScript::Func_ObjRender_SetScaleY(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)].y = setting;
  else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)].y = setting;
  else if (auto* obj = manager.RenderAt(id)) { obj->SetScaleY(setting); }
}

void DxScript::Func_ObjRender_SetScaleZ(int id, double setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)].z = setting;
  else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)].z = setting;
  else if (auto* obj = manager.RenderAt(id)) { obj->SetScaleZ(setting); }
}

void DxScript::Func_ObjRender_SetScaleXYZ(int id, double x, double y, double z) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.scale[manager.Index(id)] = woo::Vec3(x, y, z);
  else if (manager.Body(id)) manager.DrawData(id).scale[manager.Index(id)] = woo::Vec3(x, y, z);
  else if (auto* obj = manager.RenderAt(id)) {
    obj->SetScaleX(x);
    obj->SetScaleY(y);
    obj->SetScaleZ(z);
  }
}

void DxScript::Func_ObjRender_SetColor(int id, int red, int green, int blue) {
  auto& manager = Objects();
  auto const slot = manager.Resolve(id);
  if (slot.kind() == engine::world::Kind::sprite) manager.Row(slot).SetColor(red, green, blue);
  else if (slot.body()) {
    D3DCOLOR v = manager.BodyColor(slot);
    manager.BodyColor(slot) = ColorAccess::SetColorB(ColorAccess::SetColorG(ColorAccess::SetColorR(v,red),green),blue);
  } else if (auto* render = manager.RenderAt(id)) render->SetColor(red, green, blue);
}

void DxScript::Func_ObjRender_SetColorHSV(int id, int hue, int saturation, int brightness) {
  D3DCOLOR color = 0xffffffffu;
  ColorAccess::SetColorHSV(color, hue, saturation, brightness);
  Func_ObjRender_SetColor(id,ColorAccess::GetColorR(color),ColorAccess::GetColorG(color),ColorAccess::GetColorB(color));
}

void DxScript::Func_ObjRender_SetAlpha(int id, int alpha) {
  auto& manager = Objects();
  auto const slot = manager.Resolve(id);
  if (slot.kind() == engine::world::Kind::sprite) manager.Row(slot).SetAlpha(alpha);
  else if (slot.body()) manager.BodyAlpha(slot, alpha);
  else if (auto* render = manager.RenderAt(id)) render->SetAlpha(alpha);
}

void DxScript::Func_ObjRender_SetBlendType(int id, int blend) {
  auto& manager = Objects();
  auto const slot = manager.Resolve(id);
  if (slot.kind() == engine::world::Kind::sprite) manager.sprites_.blend[slot.row] = blend;
  else if (slot.body()) manager.DrawData(slot).blend[slot.row] = blend;
  else if (auto* render = manager.RenderAt(id)) render->typeBlend_ = blend;
}

void DxScript::Func_ObjRender_SetZWrite(int id, bool setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].z_write = setting;
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].z_write = setting;
  else if (auto* render = manager.RenderAt(id)) render->bZWrite_ = setting;
}

void DxScript::Func_ObjRender_SetZTest(int id, bool setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].z_test = setting;
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].z_test = setting;
  else if (auto* render = manager.RenderAt(id)) render->bZTest_ = setting;
}

void DxScript::Func_ObjRender_SetFogEnable(int id, bool setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].fog = setting;
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].fog = setting;
  else if (auto* render = manager.RenderAt(id)) render->bFogEnable_ = setting;
}

void DxScript::Func_ObjRender_SetCullingMode(int id, bool setting) {
  auto& manager = Objects();
  if (manager.Sprite(id)) manager.sprites_.flags[manager.Index(id)].cull = int(setting);
  else if (manager.Body(id)) manager.DrawData(id).flags[manager.Index(id)].cull = int(setting);
  else if (auto* render = manager.RenderAt(id)) render->modeCulling_ = int(setting);
}

void DxScript::Func_ObjRender_SetRalativeObject(int id, int idRelative, std::wstring nameBone) {
  DxScriptRenderObject* obj = dynamic_cast<DxScriptRenderObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->SetRelativeObject(idRelative, nameBone);
  DxScriptObjectBase* objRelative = dynamic_cast<DxScriptObjectBase*>(GetObjectPointer(idRelative));
  if (objRelative == NULL) return;
}

void DxScript::Func_ObjRender_SetPermitCamera(int id, bool bEnable) {
  DxScriptPrimitiveObject2D* obj2D   = dynamic_cast<DxScriptPrimitiveObject2D*>(GetObjectPointer(id));
  DxScriptTextObject*        objText = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (objManager_->Sprite(id)) objManager_->sprites_.camera[objManager_->Row(id).row] = bEnable;
  else if (obj2D != NULL) obj2D->SetPermitCamera(bEnable);
  else if (objText != NULL) objText->SetPermitCamera(bEnable);
}

double DxScript::Func_ObjRender_GetBlendType(int id) {
  auto& manager = Objects();
  auto* obj     = manager.Sprite(id) ? nullptr : manager.GetObjectPointer(id);
  return double(
    manager.Sprite(id)         ? manager.sprites_.blend[manager.Index(id)]
    : manager.Body(id)         ? manager.DrawData(id).blend[manager.Index(id)]
    : obj && obj->RenderPart() ? obj->RenderPart()->GetBlendType()
                               : 0
  );
}

// Dx関数：オブジェクト操作(ShaderObject)
int DxScript::Func_ObjShader_Create() {
  if (!CheckRunInMainThread()) return ID_INVALID;
  ref_count_ptr<DxScriptShaderObject>::unsync obj = new DxScriptShaderObject();
  obj->requiresTick_                              = false;

  int id = ID_INVALID;
  if (obj != NULL) {
    obj->Initialize();
    obj->manager_ = objManager_.GetPointer();
    id            = AddObject(obj);
  }
  return id;
}

bool DxScript::Func_ObjShader_SetShaderF(int id, std::wstring path) {
  if (!objManager_->Renderable(id)) return false;

  bool res = false;
  path     = PathProperty::GetUnique(path);
  {
    ref_count_ptr<Shader> shader = new Shader();
    res                          = shader->CreateFromFile(path);
    objManager_->SetObjectShader(id, shader);

    if (!res) {
      std::wstring error = ShaderManager::GetBase()->GetLastError();
      { RaiseError(error); return {}; }
    }
  }
  return res;
}

bool DxScript::Func_ObjShader_SetShaderO(int id1, int id2) {
  if (!objManager_->Renderable(id1)) return false;

  if (!objManager_->Renderable(id2)) return false;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id2);
  if (shader == NULL) return false;
  objManager_->SetObjectShader(id1, shader);
  return true;
}

void DxScript::Func_ObjShader_ResetShader(int id) {
  if (!objManager_->Renderable(id)) return;
  objManager_->SetObjectShader(id, NULL);
}

void DxScript::Func_ObjShader_SetTechnique(int id, std::wstring technique) {
  if (!objManager_->Renderable(id)) return;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id);
  if (shader == NULL) return;

  std::string aPath = StringUtility::ConvertWideToMulti(technique);
  shader->SetTechnique(aPath);
}

void DxScript::Func_ObjShader_SetMatrix(int id, std::wstring parameter, gstd::value const& matrix_arg) {
  if (!objManager_->Renderable(id)) return;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id);
  if (shader == NULL) return;

  std::string          name    = StringUtility::ConvertWideToMulti(parameter);
  auto const&          sMatrix = matrix_arg;
  type_data::type_kind kind    = sMatrix.get_type()->get_kind();
  if (kind != type_data::tk_array) return;
  int arrayLength = sMatrix.length_as_array();
  if (arrayLength != 16) return;

  woo::Mat4 matrix;
  for (int iRow = 0; iRow < 4; iRow++) {
    for (int iCol = 0; iCol < 4; iCol++) {
      int   index          = iRow * 4 + iCol;
      value arrayValue     = sMatrix.index_as_array(index);
      float fValue         = (float) arrayValue.as_real();
      matrix.m[iRow][iCol] = fValue;
    }
  }
  shader->SetMatrix(name, matrix);
}

void DxScript::Func_ObjShader_SetMatrixArray(int id, std::wstring parameter, gstd::value const& matrices) {
  if (!objManager_->Renderable(id)) return;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id);
  if (shader == NULL) return;

  std::string          name  = StringUtility::ConvertWideToMulti(parameter);
  auto const&          array = matrices;
  type_data::type_kind kind  = array.get_type()->get_kind();
  if (kind != type_data::tk_array) return;

  int                    dataLength = array.length_as_array();
  std::vector<woo::Mat4> listMatrix;
  for (int iArray = 0; iArray < dataLength; iArray++) {
    value                sMatrix = array.index_as_array(iArray);
    type_data::type_kind kind    = sMatrix.get_type()->get_kind();
    if (kind != type_data::tk_array) return;
    int arrayLength = sMatrix.length_as_array();
    if (arrayLength != 16) return;

    woo::Mat4 matrix;
    for (int iRow = 0; iRow < 4; iRow++) {
      for (int iCol = 0; iCol < 4; iCol++) {
        int   index          = iRow * 4 + iCol;
        value arrayValue     = sMatrix.index_as_array(index);
        float fValue         = (float) arrayValue.as_real();
        matrix.m[iRow][iCol] = fValue;
      }
    }
    listMatrix.push_back(matrix);
  }
  shader->SetMatrixArray(name, listMatrix);
}

void DxScript::Func_ObjShader_SetVector(int id, std::wstring parameter, double x, double y, double z, double w) {
  if (!objManager_->Renderable(id)) return;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id);
  if (shader == NULL) return;

  std::string name = StringUtility::ConvertWideToMulti(parameter);
  woo::Vec4   vect4;
  vect4.x = (float) x;
  vect4.y = (float) y;
  vect4.z = (float) z;
  vect4.w = (float) w;
  shader->SetVector(name, vect4);
}

void DxScript::Func_ObjShader_SetFloat(int id, std::wstring parameter, float vValue) {
  if (!objManager_->Renderable(id)) return;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id);
  if (shader == NULL) return;

  std::string name = StringUtility::ConvertWideToMulti(parameter);
  shader->SetFloat(name, vValue);
}

void DxScript::Func_ObjShader_SetFloatArray(int id, std::wstring parameter, gstd::value const& values) {
  if (!objManager_->Renderable(id)) return;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id);
  if (shader == NULL) return;

  std::string          name  = StringUtility::ConvertWideToMulti(parameter);
  auto const&          array = values;
  type_data::type_kind kind  = array.get_type()->get_kind();
  if (kind != type_data::tk_array) return;

  int                dataLength = array.length_as_array();
  std::vector<float> listFloat;
  for (int iArray = 0; iArray < dataLength; iArray++) {
    value aValue = array.index_as_array(iArray);
    float fValue = (float) aValue.as_real();
    listFloat.push_back(fValue);
  }
  shader->SetFloatArray(name, listFloat);
}

void DxScript::Func_ObjShader_SetTexture(int id, std::wstring parameter, std::wstring path) {
  if (!objManager_->Renderable(id)) return;

  ref_count_ptr<Shader> shader = objManager_->ShaderAt(id);
  if (shader == NULL) return;

  std::string name = StringUtility::ConvertWideToMulti(parameter);
  path             = PathProperty::GetUnique(path);

  if (mapTexture_.find(path) != mapTexture_.end()) {
    shader->SetTexture(name, mapTexture_[path]);
  } else {
    ref_count_ptr<Texture> texture = new Texture();
    texture->CreateFromFile(path);
    shader->SetTexture(name, texture);
  }
}

// Dx関数：オブジェクト操作(PrimitiveObject)
int DxScript::Func_ObjPrimitive_Create(int type) {
  if (!CheckRunInMainThread()) return ID_INVALID;
  ref_count_ptr<DxScriptPrimitiveObject>::unsync obj;
  auto                                           create = [&]<class Object>() { obj = new Object(); };
  if (type == OBJ_PRIMITIVE_2D) {
    create.operator()<DxScriptPrimitiveObject2D>();
  } else if (type == OBJ_SPRITE_2D) {
    return objManager_->AddSprite(idScript_);
  } else if (type == OBJ_SPRITE_LIST_2D) {
    create.operator()<DxScriptSpriteListObject2D>();
  } else if (type == OBJ_PRIMITIVE_3D) {
    obj = new DxScriptPrimitiveObject3D();
  } else if (type == OBJ_SPRITE_3D) {
    obj = new DxScriptSpriteObject3D();
  } else if (type == OBJ_TRAJECTORY_3D) {
    obj = new DxScriptTrajectoryObject3D();
  }

  int id = ID_INVALID;
  if (obj != NULL) {
    // Only the trajectory subclass implements Work. Spell primitives are
    // constructed elsewhere and retain their lifecycle callback.
    obj->requiresTick_ = type == OBJ_TRAJECTORY_3D;
    obj->Initialize();
    obj->manager_ = objManager_.GetPointer();
    id            = AddObject(obj);
  }
  return id;
}

void DxScript::Func_ObjPrimitive_SetPrimitiveType(int id, int primitive) {
  auto& manager = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetPrimitiveType(D3DPRIMITIVETYPE(primitive)); });
}

void DxScript::Func_ObjPrimitive_SetVertexCount(int id, int count) {
  auto& manager = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetVertexCount(count); });
}

void DxScript::Func_ObjPrimitive_SetTexture(int id, gstd::value const& path) {
  auto& manager = *objManager_.GetPointer();
  auto const slot = manager.Resolve(id);
  bool const sprite = slot.kind() == engine::world::Kind::sprite;
  auto* base = manager.Legacy(id,slot);
  auto* prim    = base ? base->PrimPart() : nullptr;
  if (!sprite && !prim) return;
  auto assign = [&](std::shared_ptr<TextureData> data) {
    if (sprite) manager.Row(slot).SetTextureData(std::move(data));
    else prim->SetTexture(new Texture(std::move(data)));
  };
  auto&      mgr     = *TextureManager::GetBase();
  auto const version = mgr.Version();
  auto       cached  = [&](TexturePathEntry const& entry) -> bool {
    if (entry.script_version != mapTextureVersion_ || entry.manager_version != version) return false;
    auto data = entry.cached.lock();
    if (!data) return false;
    assign(std::move(data));
    return true;
  };
  auto*& last = last_texture_path_;
  if (last && (last_texture_key_.shares(path) || last_texture_key_.points() == path.points()) && cached(*last)) return;

  auto& paths = texturePaths_;
  auto  text  = path.points();
  auto  it    = paths.find(text);
  // Non-string values also have an empty points() view. Reconvert them each time.
  if (text.empty() || it == paths.end()) {
    if (paths.size() >= kMaxTexturePathCache) {
      last = nullptr;
      paths.clear();
    }
    it = paths.insert_or_assign(std::u32string(text), TexturePathEntry{path.as_string()}).first;
  }
  auto& entry       = it->second;
  last              = text.empty() ? nullptr : &entry;
  last_texture_key_ = last ? path : value{};
  if (cached(entry)) return;

  auto& textures = mapTexture_;
  auto  found    = textures.find(entry.raw);
  if (found == textures.end()) {
    if (entry.canonical.empty()) entry.canonical = PathProperty::GetUnique(entry.raw);
    found = textures.find(entry.canonical);
  }
  auto data             = found != textures.end() ? found->second->SharedData() : mgr.AcquireCanonical(entry.canonical);
  entry.cached          = data;
  entry.script_version  = mapTextureVersion_;
  // A concurrent registry change during resolution must force another lookup.
  entry.manager_version = version;
  if (sprite && !data) data = TextureData::missing();
  assign(std::move(data));
}

int DxScript::Func_ObjPrimitive_GetVertexCount(int id) {
  auto& manager = Objects();
  int   count{};
  manager.Primitive(id, [&](auto* obj) { count = obj->GetVertexCount(); });
  return count;
}

void DxScript::Func_ObjPrimitive_SetVertexPosition(int id, int index, double x, double y, double z) {
  auto& manager = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetVertexPosition(index, x, y, z); });
}

void DxScript::Func_ObjPrimitive_SetVertexUV(int id, int index, double u, double v) {
  auto& manager = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetVertexUV(index, u, v); });
}

void DxScript::Func_ObjPrimitive_SetVertexUVT(int id, int index, double u, double v) {
  auto& manager = Objects();
  manager.Primitive(id, [&](auto* obj) {
    auto t = obj->GetTexture();
    if (t != NULL) obj->SetVertexUV(index, u / t->GetWidth(), v / t->GetHeight());
  });
}

void DxScript::Func_ObjPrimitive_SetVertexColor(int id, int index, int red, int green, int blue) {
  auto& manager = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetVertexColor(index, red, green, blue); });
}

void DxScript::Func_ObjPrimitive_SetVertexAlpha(int id, int index, int alpha) {
  auto& manager = Objects();
  manager.Primitive(id, [&](auto* obj) { obj->SetVertexAlpha(index, alpha); });
}

std::vector<double> DxScript::Func_ObjPrimitive_GetVertexPosition(int id, int index) {
  auto&     manager = Objects();
  woo::Vec3 pos{0, 0, 0};
  manager.Primitive(id, [&](auto* obj) { pos = obj->GetVertexPosition(index); });
  std::vector<double> result{pos.x, pos.y, pos.z};
  return result;
}

// Dx関数：オブジェクト操作(Sprite2D)
namespace {
void edit_sprite(DxScriptObjectManager& manager, int id, auto apply) {
  auto const slot = manager.Resolve(id);
  if (slot.kind() == engine::world::Kind::sprite) {
    auto sprite = manager.Row(slot);
    apply(sprite);
  } else if (auto* obj = dynamic_cast<DxScriptPrimitiveObject2D*>(manager.Legacy(id,slot)); obj && obj->ActorSprite())
    apply(*obj->ActorSprite());
}
}
void DxScript::Func_ObjSprite2D_SetSourceRect(int id, double left, double top, double right, double bottom) {
  edit_sprite(Objects(), id, [&](auto& sprite) { RECT_D rect{left, top, right, bottom}; sprite.SetSourceRect(rect); });
}
void DxScript::Func_ObjSprite2D_SetDestRect(int id, double left, double top, double right, double bottom) {
  edit_sprite(Objects(), id, [&](auto& sprite) { RECT_D rect{left, top, right, bottom}; sprite.SetDestinationRect(rect); });
}
void DxScript::Func_ObjSprite2D_SetDestCenter(int id) {
  edit_sprite(Objects(), id, [](auto& sprite) { sprite.SetDestinationCenter(); });
}

// Dx関数：オブジェクト操作(SpriteList2D)
void DxScript::Func_ObjSpriteList2D_SetSourceRect(int id, double left, double top, double right, double bottom) {
  DxScriptSpriteListObject2D* obj = dynamic_cast<DxScriptSpriteListObject2D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  RECT_D rcDest = {(double) left, (double) top, (double) right, (double) bottom};
  obj->GetSpritePointer()->SetSourceRect(rcDest);
}

void DxScript::Func_ObjSpriteList2D_SetDestRect(int id, double left, double top, double right, double bottom) {
  DxScriptSpriteListObject2D* obj = dynamic_cast<DxScriptSpriteListObject2D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  RECT_D rcDest = {(double) left, (double) top, (double) right, (double) bottom};
  obj->GetSpritePointer()->SetDestinationRect(rcDest);
}

void DxScript::Func_ObjSpriteList2D_SetDestCenter(int id) {
  DxScriptSpriteListObject2D* obj = dynamic_cast<DxScriptSpriteListObject2D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->GetSpritePointer()->SetDestinationCenter();
}

void DxScript::Func_ObjSpriteList2D_AddVertex(int id) {
  DxScriptSpriteListObject2D* obj = dynamic_cast<DxScriptSpriteListObject2D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->AddVertex();
}

void DxScript::Func_ObjSpriteList2D_CloseVertex(int id) {
  DxScriptSpriteListObject2D* obj = dynamic_cast<DxScriptSpriteListObject2D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->CloseVertex();
}

void DxScript::Func_ObjSpriteList2D_ClearVertexCount(int id) {
  DxScriptSpriteListObject2D* obj = dynamic_cast<DxScriptSpriteListObject2D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->GetSpritePointer()->ClearVertexCount();
}

// Dx関数：オブジェクト操作(Sprite3D)
void DxScript::Func_ObjSprite3D_SetSourceRect(int id, double left, double top, double right, double bottom) {
  DxScriptSpriteObject3D* obj = dynamic_cast<DxScriptSpriteObject3D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  RECT_D rcSrc = {(double) left, (double) top, (double) right, (double) bottom};
  obj->GetSpritePointer()->SetSourceRect(rcSrc);
}

void DxScript::Func_ObjSprite3D_SetDestRect(int id, double left, double top, double right, double bottom) {
  DxScriptSpriteObject3D* obj = dynamic_cast<DxScriptSpriteObject3D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  RECT_D rcDest = {(double) left, (double) top, (double) right, (double) bottom};
  obj->GetSpritePointer()->SetDestinationRect(rcDest);
}

void DxScript::Func_ObjSprite3D_SetSourceDestRect(int id, double left, double top, double right, double bottom) {
  DxScriptSpriteObject3D* obj = dynamic_cast<DxScriptSpriteObject3D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  RECT_D rcSrc = {(double) left, (double) top, (double) right, (double) bottom};
  obj->GetSpritePointer()->SetSourceDestRect(rcSrc);
}

void DxScript::Func_ObjSprite3D_SetBillboard(int id, bool bEnable) {
  DxScriptSpriteObject3D* obj = dynamic_cast<DxScriptSpriteObject3D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->GetSpritePointer()->SetBillboardEnable(bEnable);
}

// Dx関数：オブジェクト操作(TrajectoryObject3D)
void DxScript::Func_ObjTrajectory3D_SetInitialPoint(
  int    id,
  double x1,
  double y1,
  double z1,
  double x2,
  double y2,
  double z2
) {
  DxScriptTrajectoryObject3D* obj = dynamic_cast<DxScriptTrajectoryObject3D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  woo::Vec3 pos1(x1, y1, z1);
  woo::Vec3 pos2(x2, y2, z2);
  obj->GetObjectPointer()->SetInitialLine(pos1, pos2);
}

void DxScript::Func_ObjTrajectory3D_SetAlphaVariation(int id, double variation) {
  DxScriptTrajectoryObject3D* obj = dynamic_cast<DxScriptTrajectoryObject3D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->GetObjectPointer()->SetAlphaVariation(variation);
}

void DxScript::Func_ObjTrajectory3D_SetComplementCount(int id, double count) {
  DxScriptTrajectoryObject3D* obj = dynamic_cast<DxScriptTrajectoryObject3D*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->GetObjectPointer()->SetComplementCount((int) count);
}

// Dx関数：オブジェクト操作(DxMesh)
int DxScript::Func_ObjMesh_Create() {
  ref_count_ptr<DxScriptMeshObject>::unsync obj = new DxScriptMeshObject();
  obj->requiresTick_                            = false;
  int id                                        = ID_INVALID;
  if (obj != NULL) id = AddObject(obj);
  return id;
}

gstd::value DxScript::Func_ObjMesh_Load(gstd::script_machine& vm, int id, std::wstring path) {
  DxScriptMeshObject* obj = dynamic_cast<DxScriptMeshObject*>(GetObjectPointer(id));
  if (obj == NULL) return value();

  ref_count_ptr<DxMesh> mesh;
  path             = PathProperty::GetUnique(path);
  std::wstring ext = PathProperty::GetFileExtension(path);

  bool res = false;
  if (ext == L".mqo") {
    mesh = new MetasequoiaMesh();
    res  = mesh->CreateFromFile(path);
  } else if (ext == L".elem") {
    mesh = new ElfreinaMesh();
    res  = mesh->CreateFromFile(path);
  }
  if (res) {
    obj->mesh_ = mesh;
    // AddMeshResource(path, mesh);
  }
  return value(vm.get_engine()->get_boolean_type(), res);
}

void DxScript::Func_ObjMesh_SetColor(int id, double red, double green, double blue) {
  DxScriptMeshObject* obj = dynamic_cast<DxScriptMeshObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetColor((int) red, (int) green, (int) blue);
}

void DxScript::Func_ObjMesh_SetAlpha(int id, double alpha) {
  DxScriptMeshObject* obj = dynamic_cast<DxScriptMeshObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetAlpha((int) alpha);
}

void DxScript::Func_ObjMesh_SetAnimation(int id, std::wstring anime, double frame) {
  DxScriptMeshObject* obj = dynamic_cast<DxScriptMeshObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->anime_ = anime;
  obj->time_  = (int) frame;

  //	woo::Mat4 mat = obj->mesh_->GetAnimationMatrix(anime, obj->time_, "悠久前部");
  //	woo::Vec3 pos;
  //	woo::coord(&pos, &woo::Vec3(0,0,0), &mat);
}

void DxScript::Func_ObjMesh_SetCoordinate2D(int id, bool bEnable) {
  DxScriptMeshObject* obj = dynamic_cast<DxScriptMeshObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->bCoordinate2D_ = bEnable;
}

std::wstring DxScript::Func_ObjMesh_GetPath(int id) {
  std::wstring res;

  DxScriptMeshObject* obj = dynamic_cast<DxScriptMeshObject*>(GetObjectPointer(id));
  if (obj == NULL) return res;
  DxMesh* mesh = obj->mesh_.GetPointer();
  if (mesh == NULL) return res;
  res = mesh->GetPath();
  return res;
}

// Dx関数：オブジェクト操作(DxText)
int DxScript::Func_ObjText_Create() {
  ref_count_ptr<DxScriptTextObject>::unsync obj = new DxScriptTextObject();
  obj->requiresTick_                            = false;
  int id                                        = ID_INVALID;
  if (obj != NULL) id = AddObject(obj);
  return id;
}

void DxScript::Func_ObjText_SetText(int id, std::wstring wstr) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetText(wstr);
}

void DxScript::Func_ObjText_SetFontType(int id, std::wstring wstr) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetFontType(wstr);
}

void DxScript::Func_ObjText_SetFontSize(int id, int size) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetFontSize(size);
}

void DxScript::Func_ObjText_SetFontBold(int id, bool bBold) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetFontBold(bBold);
}

void DxScript::Func_ObjText_SetFontColorTop(int id, int r, int g, int b) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetFontColorTop(r, g, b);
}

void DxScript::Func_ObjText_SetFontColorBottom(int id, int r, int g, int b) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetFontColorBottom(r, g, b);
}

void DxScript::Func_ObjText_SetFontBorderWidth(int id, int width) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetFontBorderWidth(width);
}

void DxScript::Func_ObjText_SetFontBorderType(int id, int type) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetFontBorderType(type);
}

void DxScript::Func_ObjText_SetFontBorderColor(int id, int r, int g, int b) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetFontBorderColor(r, g, b);
}

void DxScript::Func_ObjText_SetMaxWidth(int id, int width) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetMaxWidth(width);
}

void DxScript::Func_ObjText_SetMaxHeight(int id, int height) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetMaxHeight(height);
}

void DxScript::Func_ObjText_SetLinePitch(int id, int pitch) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetLinePitch(pitch);
}

void DxScript::Func_ObjText_SetSidePitch(int id, int pitch) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetSidePitch(pitch);
}

void DxScript::Func_ObjText_SetVertexColor(int id, int a, int r, int g, int b) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  obj->SetVertexColor(D3DCOLOR_ARGB(a, r, g, b));
}

void DxScript::Func_ObjText_SetTransCenter(int id, double centerX, double centerY) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->center_ = woo::Vec2(centerX, centerY);
}

void DxScript::Func_ObjText_SetAutoTransCenter(int id, bool bAutoCenter) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->bAutoCenter_ = bAutoCenter;
}

void DxScript::Func_ObjText_SetHorizontalAlignment(int id, int align) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->SetHorizontalAlignment(align);
}

void DxScript::Func_ObjText_SetSyntacticAnalysis(int id, bool bEnable) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->SetSyntacticAnalysis(bEnable);
}

gstd::value DxScript::Func_ObjText_GetTextLength(gstd::script_machine& vm, int id) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return value();
  std::wstring text = obj->GetText();
  int          res  = StringUtility::CountAsciiSizeCharacter(text);
  return value(vm.get_engine()->get_real_type(), (double) res);
}

gstd::value DxScript::Func_ObjText_GetTextLengthCU(gstd::script_machine& vm, int id) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return value();
  std::vector<int> listCount = obj->GetTextCountCU();
  int              res       = 0;
  for (int iLine = 0; iLine < listCount.size(); iLine++) {
    int count = listCount[iLine];
    res      += count;
  }
  return value(vm.get_engine()->get_real_type(), (double) res);
}

gstd::value DxScript::Func_ObjText_GetTextLengthCUL(int id) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return value();
  std::vector<int>    listCount = obj->GetTextCountCU();
  std::vector<double> listCountD;
  for (int iLine = 0; iLine < listCount.size(); iLine++) {
    int count = listCount[iLine];
    listCountD.push_back(count);
  }

  gstd::value res = CreateRealArrayValue(listCountD);
  return res;
}

gstd::value DxScript::Func_ObjText_GetTotalWidth(gstd::script_machine& vm, int id) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return value();

  int res = obj->GetTotalWidth();
  return value(vm.get_engine()->get_real_type(), (double) res);
}

gstd::value DxScript::Func_ObjText_GetTotalHeight(gstd::script_machine& vm, int id) {
  DxScriptTextObject* obj = dynamic_cast<DxScriptTextObject*>(GetObjectPointer(id));
  if (obj == NULL) return value();

  int res = obj->GetTotalHeight();
  return value(vm.get_engine()->get_real_type(), (double) res);
}

// Dx関数：音声操作(DxSoundObject)
int DxScript::Func_ObjSound_Create() {
  DirectSoundManager* manager = DirectSoundManager::GetBase();

  ref_count_ptr<DxSoundObject>::unsync obj = new DxSoundObject();
  int                                  id  = AddObject(obj);
  return id;
}

gstd::value DxScript::Func_ObjSound_Load(gstd::script_machine& vm, int id, std::wstring path) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return value();

  bool bLoad = obj->Load(path);

  return value(vm.get_engine()->get_boolean_type(), bLoad);
}

void DxScript::Func_ObjSound_Play(int id) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  // obj->Play();
  GetObjectManager()->ReserveSound(player, obj->GetStyle());
}

void DxScript::Func_ObjSound_Stop(int id) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  player->Stop();
  GetObjectManager()->DeleteReservedSound(player);
}

void DxScript::Func_ObjSound_SetVolumeRate(int id, double rate) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  player->SetVolumeRate(rate);
}

void DxScript::Func_ObjSound_SetPanRate(int id, double rate) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  player->SetPanRate(rate);
}

void DxScript::Func_ObjSound_SetFade(int id, double fade) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  player->SetFade(fade);
}

void DxScript::Func_ObjSound_SetLoopEnable(int id, bool bLoop) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  SoundPlayer::PlayStyle& style = obj->GetStyle();
  style.SetLoopEnable(bLoop);
}

void DxScript::Func_ObjSound_SetLoopTime(int id, double startTime, double endTime) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  SoundPlayer::PlayStyle& style = obj->GetStyle();
  style.SetLoopStartTime(startTime);
  style.SetLoopEndTime(endTime);
}

void DxScript::Func_ObjSound_SetLoopSampleCount(int id, double startSample, double endSample) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  WAVEFORMATEX fmt       = obj->GetPlayer()->GetWaveFormat();
  double       startTime = startSample / (double) fmt.nSamplesPerSec;
  double       endTime   = endSample / (double) fmt.nSamplesPerSec;
  ;
  SoundPlayer::PlayStyle& style = obj->GetStyle();
  style.SetLoopStartTime(startTime);
  style.SetLoopEndTime(endTime);
}

void DxScript::Func_ObjSound_SetRestartEnable(int id, bool bRestart) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  SoundPlayer::PlayStyle& style = obj->GetStyle();
  style.SetRestart(bRestart);
}

void DxScript::Func_ObjSound_SetSoundDivision(int id, int div) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return;
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return;

  player->SetSoundDivision(div);
}

gstd::value DxScript::Func_ObjSound_IsPlaying(gstd::script_machine& vm, int id) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return value();
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return value(vm.get_engine()->get_boolean_type(), false);

  bool bPlay = player->IsPlaying();

  return value(vm.get_engine()->get_boolean_type(), bPlay);
}

gstd::value DxScript::Func_ObjSound_GetVolumeRate(gstd::script_machine& vm, int id) {
  DxSoundObject* obj = dynamic_cast<DxSoundObject*>(GetObjectPointer(id));
  if (obj == NULL) return value();
  ref_count_ptr<SoundPlayer> player = obj->GetPlayer();
  if (player == NULL) return value(vm.get_engine()->get_real_type(), (double) 0);

  double rate = player->GetVolumeRate();

  return value(vm.get_engine()->get_real_type(), (double) rate);
}

// Dx関数：ファイル操作(DxFileObject)
int DxScript::Func_ObjFile_Create(int type) {
  ref_count_ptr<DxFileObject>::unsync obj;
  if (type == OBJ_FILE_TEXT) {
    obj = new DxTextFileObject();
  } else if (type == OBJ_FILE_BINARY) {
    obj = new DxBinaryFileObject();
  }

  int id = ID_INVALID;
  if (obj != NULL) {
    obj->Initialize();
    obj->manager_ = objManager_.GetPointer();
    id            = AddObject(obj);
  }
  return id;
}

bool DxScript::Func_ObjFile_Open(int id, std::wstring path) {
  DxFileObject* obj = dynamic_cast<DxFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return false;

  path     = PathProperty::GetUnique(path);
  bool res = obj->OpenR(path);
  return res;
}

bool DxScript::Func_ObjFile_OpenNW(int id, std::wstring path) {
  DxFileObject* obj = dynamic_cast<DxFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return false;

  path     = PathProperty::GetUnique(path);
  bool res = obj->OpenW(path);
  return res;
}

gstd::value DxScript::Func_ObjFile_Store(gstd::script_machine& vm, int id) {
  DxFileObject* obj = dynamic_cast<DxFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return value(vm.get_engine()->get_boolean_type(), false);

  bool res = obj->Store();
  return value(vm.get_engine()->get_real_type(), (double) res);
}

double DxScript::Func_ObjFile_GetSize(int id) {
  DxFileObject* obj = dynamic_cast<DxFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return (double) 0;

  gstd::ref_count_ptr<File> file = obj->GetFile();
  int                       res  = file != NULL ? file->GetSize() : 0;
  return (double) res;
}

// Dx関数：ファイル操作(DxTextFileObject)
double DxScript::Func_ObjFileT_GetLineCount(int id) {
  DxTextFileObject* obj = dynamic_cast<DxTextFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return (double) 0;

  int res = obj->GetLineCount();
  return (double) res;
}

std::wstring DxScript::Func_ObjFileT_GetLineText(int id, int pos) {
  DxTextFileObject* obj = dynamic_cast<DxTextFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return std::wstring();

  std::string  line = obj->GetLine(pos);
  std::wstring res  = to_wide(line);
  return res;
}

gstd::value DxScript::Func_ObjFileT_SplitLineText(gstd::script_machine& vm, int id, int pos, std::wstring delimiter) {
  DxTextFileObject* obj = dynamic_cast<DxTextFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return value(vm.get_engine()->get_string_type(), std::wstring());

  std::string              delim = to_mbcs(delimiter);
  std::string              line  = obj->GetLine(pos);
  std::vector<std::string> list  = StringUtility::Split(line, delim);

  gstd::value res = CreateStringArrayValue(list);
  return res;
}

void DxScript::Func_ObjFileT_AddLine(int id, std::wstring line) {
  DxTextFileObject* obj = dynamic_cast<DxTextFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  std::string str = to_mbcs(line);
  obj->AddLine(str);
}

void DxScript::Func_ObjFileT_ClearLine(int id) {
  DxTextFileObject* obj = dynamic_cast<DxTextFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->ClearLine();
}

// Dx関数：ファイル操作(DxBinalyFileObject)
void DxScript::Func_ObjFileB_SetByteOrder(int id, int order) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  obj->SetByteOrder(order);
}

void DxScript::Func_ObjFileB_SetCharacterCode(int id, double encoding) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  unsigned int code = (unsigned int) encoding;
  obj->SetCodePage(code);
}

double DxScript::Func_ObjFileB_GetPointer(int id) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return (double) -1;

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  double                                res    = buffer->GetOffset();
  return res;
}

void DxScript::Func_ObjFileB_Seek(int id, int pos) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return;

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  buffer->Seek(pos);
}

gstd::value DxScript::Func_ObjFileB_ReadBoolean(gstd::script_machine& vm, int id) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return value(vm.get_engine()->get_real_type(), (double) -1);
  if (!obj->IsReadableSize(1)) { RaiseError(gstd::ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_END_OF_FILE)); return {}; }

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  bool                                  res    = buffer->ReadBoolean();
  return value(vm.get_engine()->get_boolean_type(), res);
}

double DxScript::Func_ObjFileB_ReadByte(int id) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return (double) -1;
  if (!obj->IsReadableSize(1)) { RaiseError(gstd::ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_END_OF_FILE)); return {}; }

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  double                                res    = buffer->ReadCharacter();
  return res;
}

double DxScript::Func_ObjFileB_ReadShort(int id) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return (double) 0;
  if (!obj->IsReadableSize(2)) { RaiseError(gstd::ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_END_OF_FILE)); return {}; }

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  short                                 bv     = buffer->ReadShort();
  if (obj->GetByteOrder() == ByteOrder::ENDIAN_BIG) ByteOrder::Reverse(&bv, sizeof(bv));

  double res = bv;
  return res;
}

double DxScript::Func_ObjFileB_ReadInteger(int id) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return (double) -1;
  if (!obj->IsReadableSize(4)) { RaiseError(gstd::ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_END_OF_FILE)); return {}; }

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  int                                   bv     = buffer->ReadInteger();
  if (obj->GetByteOrder() == ByteOrder::ENDIAN_BIG) ByteOrder::Reverse(&bv, sizeof(bv));

  double res = bv;
  return res;
}

double DxScript::Func_ObjFileB_ReadLong(int id) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return (double) -1;
  if (!obj->IsReadableSize(8)) { RaiseError(gstd::ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_END_OF_FILE)); return {}; }

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  _int64                                bv     = buffer->ReadInteger64();
  if (obj->GetByteOrder() == ByteOrder::ENDIAN_BIG) ByteOrder::Reverse(&bv, sizeof(bv));
  double res = bv;
  return res;
}

double DxScript::Func_ObjFileB_ReadFloat(int id) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return (double) -1;
  if (!obj->IsReadableSize(4)) { RaiseError(gstd::ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_END_OF_FILE)); return {}; }

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  double                                res    = 0;
  if (obj->GetByteOrder() == ByteOrder::ENDIAN_BIG) {
    int bv = buffer->ReadInteger();
    ByteOrder::Reverse(&bv, sizeof(bv));
    res = std::bit_cast<float>(bv);
  } else res = buffer->ReadFloat();
  return res;
}

double DxScript::Func_ObjFileB_ReadDouble(int id) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return (double) -1;
  if (!obj->IsReadableSize(8)) { RaiseError(gstd::ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_END_OF_FILE)); return {}; }

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  double                                res    = 0;
  if (obj->GetByteOrder() == ByteOrder::ENDIAN_BIG) {
    _int64 bv = buffer->ReadInteger64();
    ByteOrder::Reverse(&bv, sizeof(bv));
    res = std::bit_cast<double>(bv);
  } else res = buffer->ReadDouble();
  return res;
}

std::wstring DxScript::Func_ObjFileB_ReadString(int id, int readSize) {
  DxBinaryFileObject* obj = dynamic_cast<DxBinaryFileObject*>(GetObjectPointer(id));
  if (obj == NULL) return std::wstring();

  if (!obj->IsReadableSize(readSize)) { RaiseError(gstd::ErrorUtility::GetErrorMessage(ErrorUtility::ERROR_END_OF_FILE)); return {}; }

  ref_count_ptr<gstd::ByteBuffer> data = new gstd::ByteBuffer();
  data->SetSize(readSize);

  gstd::ref_count_ptr<gstd::ByteBuffer> buffer = obj->GetBuffer();
  buffer->Read(data->GetPointer(), readSize);

  std::wstring res;
  int          code = obj->GetCodePage();
  if (code == CODE_ACP || code == CODE_UTF8) {
    std::string str;
    str.resize(readSize);
    memcpy(&str[0], data->GetPointer(), readSize);

    if (code == CODE_UTF8) {
      std::wstring wstr = StringUtility::ConvertMultiToWide(str, code);
      str               = StringUtility::ConvertWideToMulti(wstr, CP_ACP);
    }
    res = to_wide(str);
  } else if (code == CODE_UTF16LE || code == CODE_UTF16BE) {
    int strSize = readSize / 2 * 2;
    int wsize   = strSize / 2;
    if (code == CODE_UTF16BE) {
      char* pt = data->GetPointer();
      for (int iChar = 0; iChar < wsize; iChar++) {
        int  pos    = iChar * 2;
        char temp   = pt[pos];
        pt[pos]     = pt[pos + 1];
        pt[pos + 1] = temp;
      }
    }
    res.resize(wsize);
    memcpy(&res[0], data->GetPointer(), readSize);

    std::string str = StringUtility::ConvertWideToMulti(res);
    res             = to_wide(str);
  }
  return res;
}
