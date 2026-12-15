#include "RenderObject.hpp"

#include "DirectGraphics.hpp"
#include "Shader.hpp"

#include "ElfreinaMesh.hpp"
#include "MetasequoiaMesh.hpp"

using namespace gstd;
using namespace directx;

/**********************************************************
//RenderBlock
**********************************************************/
RenderBlock::RenderBlock()
{
	posSortKey_ = 0;
}
RenderBlock::~RenderBlock()
{
	func_ = NULL;
	obj_ = NULL;
}
void RenderBlock::Render()
{
	RenderObject* obj = (RenderObject*)obj_.GetPointer();
	obj->SetPosition(position_);
	obj->SetAngle(angle_);
	obj->SetScale(scale_);
	if (func_ != NULL)
		func_->CallRenderStateFunction();
	obj->Render();
}

/**********************************************************
//RenderManager
**********************************************************/
RenderManager::RenderManager()
{
}
RenderManager::~RenderManager()
{
}
void RenderManager::Render()
{
	DirectGraphics* graph = DirectGraphics::GetBase();

	//不透明
	graph->SetZBufferEnable(true);
	graph->SetZWriteEnalbe(true);
	std::list<gstd::ref_count_ptr<RenderBlock>>::iterator itrOpaque;
	for (itrOpaque = listBlockOpaque_.begin(); itrOpaque != listBlockOpaque_.end(); itrOpaque++) {
		(*itrOpaque)->Render();
	}

	//半透明
	graph->SetZBufferEnable(true);
	graph->SetZWriteEnalbe(false);
	std::list<gstd::ref_count_ptr<RenderBlock>>::iterator itrTrans;
	for (itrTrans = listBlockTranslucent_.begin(); itrTrans != listBlockTranslucent_.end(); itrTrans++) {
		(*itrTrans)->CalculateZValue();
	}
	SortUtility::CombSort(listBlockTranslucent_.begin(), listBlockTranslucent_.end(), ComparatorRenderBlockTranslucent());
	for (itrTrans = listBlockTranslucent_.begin(); itrTrans != listBlockTranslucent_.end(); itrTrans++) {
		(*itrTrans)->Render();
	}

	listBlockOpaque_.clear();
	listBlockTranslucent_.clear();
}
void RenderManager::AddBlock(gstd::ref_count_ptr<RenderBlock> block)
{
	if (block == NULL)
		return;
	if (block->IsTranslucent()) {
		listBlockTranslucent_.push_back(block);
	} else {
		listBlockOpaque_.push_back(block);
	}
}
void RenderManager::AddBlock(gstd::ref_count_ptr<RenderBlocks> blocks)
{
	std::list<gstd::ref_count_ptr<RenderBlock>>& listBlock = blocks->GetList();
	int size = listBlock.size();
	std::list<gstd::ref_count_ptr<RenderBlock>>::iterator itr;
	for (itr = listBlock.begin(); itr != listBlock.end(); itr++) {
		AddBlock(*itr);
	}
}

/**********************************************************
//RenderStateFunction
**********************************************************/
RenderStateFunction::RenderStateFunction()
{
}
RenderStateFunction::~RenderStateFunction()
{
}
void RenderStateFunction::CallRenderStateFunction()
{
	std::map<RenderStateFunction::FUNC_TYPE, gstd::ref_count_ptr<gstd::ByteBuffer>>::iterator itr;
	for (itr = mapFuncRenderState_.begin(); itr != mapFuncRenderState_.end(); itr++) {
		RenderStateFunction::FUNC_TYPE type = (*itr).first;
		gstd::ByteBuffer* args = (*itr).second.GetPointer();
		args->Seek(0);
		if (type == RenderStateFunction::FUNC_LIGHTING) {
			bool bEnable = args->ReadBoolean();
			DirectGraphics::GetBase()->SetLightingEnable(bEnable);
		}
		//TODO
	}
	mapFuncRenderState_.clear();
}

void RenderStateFunction::SetLightingEnable(bool bEnable)
{
	int sizeArgs = sizeof(bEnable);
	gstd::ByteBuffer* args = new gstd::ByteBuffer();
	args->SetSize(sizeArgs);
	args->WriteBoolean(bEnable);
	mapFuncRenderState_[RenderStateFunction::FUNC_LIGHTING] = args;
}
void RenderStateFunction::SetCullingMode(DWORD mode)
{
	int sizeArgs = sizeof(mode);
	gstd::ByteBuffer* args = new gstd::ByteBuffer();
	args->SetSize(sizeArgs);
	args->WriteInteger(mode);
	mapFuncRenderState_[RenderStateFunction::FUNC_CULLING] = args;
}
void RenderStateFunction::SetZBufferEnable(bool bEnable)
{
	int sizeArgs = sizeof(bEnable);
	gstd::ByteBuffer* args = new gstd::ByteBuffer();
	args->SetSize(sizeArgs);
	args->WriteBoolean(bEnable);
	mapFuncRenderState_[RenderStateFunction::FUNC_ZBUFFER_ENABLE] = args;
}
void RenderStateFunction::SetZWriteEnalbe(bool bEnable)
{
	int sizeArgs = sizeof(bEnable);
	gstd::ByteBuffer* args = new gstd::ByteBuffer();
	args->SetSize(sizeArgs);
	args->WriteBoolean(bEnable);
	mapFuncRenderState_[RenderStateFunction::FUNC_ZBUFFER_WRITE_ENABLE] = args;
}
void RenderStateFunction::SetBlendMode(DWORD mode, int stage)
{
	int sizeArgs = sizeof(mode) + sizeof(stage);
	gstd::ByteBuffer* args = new gstd::ByteBuffer();
	args->SetSize(sizeArgs);
	args->WriteInteger(mode);
	args->WriteInteger(stage);
	mapFuncRenderState_[RenderStateFunction::FUNC_BLEND] = args;
}
void RenderStateFunction::SetTextureFilter(DWORD mode, int stage)
{
	int sizeArgs = sizeof(mode) + sizeof(stage);
	gstd::ByteBuffer* args = new gstd::ByteBuffer();
	args->SetSize(sizeArgs);
	args->WriteInteger(mode);
	args->WriteInteger(stage);
	mapFuncRenderState_[RenderStateFunction::FUNC_TEXTURE_FILTER] = args;
}

/**********************************************************
//RenderObject
**********************************************************/
RenderObject::RenderObject()
{
	typePrimitive_ = D3DPT_TRIANGLELIST;
	position_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	angle_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	scale_ = woo::Vec3(1.0f, 1.0f, 1.0f);
	posWeightCenter_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	woo::identity(&matRelative_);


	bCoordinate2D_ = false;
}
RenderObject::~RenderObject()
{
}
int RenderObject::_GetPrimitiveCount()
{
	int res = 0;
	int count = GetVertexCount();
	if (vertexIndices_.size() != 0)
		count = vertexIndices_.size();
	switch (typePrimitive_) {
	case D3DPT_POINTLIST: //ポイントリスト
		res = count;
		break;
	case D3DPT_LINELIST: //ラインリスト
		res = count / 2;
		break;
	case D3DPT_LINESTRIP: //ラインストリップ
		res = count - 1;
		break;
	case D3DPT_TRIANGLELIST: //トライアングルリスト
		res = count / 3;
		break;
	case D3DPT_TRIANGLESTRIP: //トライアングルストリップ
		res = count - 2;
		break;
	case D3DPT_TRIANGLEFAN: //トライアングルファン
		res = count - 2;
		break;
	}

	return res;
}
woo::Mat4 RenderObject::_CreateWorldTransformMaxtrix()
{
	woo::Mat4 mat;
	woo::identity(&mat);
	bool bPos = position_.x != 0.0f || position_.y != 0.0f || position_.z != 0.0f;
	bool bAngle = angle_.x != 0.0f || angle_.y != 0.0f || angle_.z != 0.0f;
	bool bScale = scale_.x != 1.0f || scale_.y != 1.0f || scale_.z != 1.0f;
	if (bPos || bAngle || bScale) {
		if (bScale) {
			woo::Mat4 matScale;
			woo::scale(&matScale, scale_.x, scale_.y, scale_.z);
			mat = mat * matScale;
		}
		if (bAngle) {
      woo::Mat4 matRot;
      woo::rotate(
        &matRot, woo::degrees_to_radians(angle_.y), woo::degrees_to_radians(angle_.x), woo::degrees_to_radians(angle_.z)
      );
      mat = mat * matRot;
		}

		if (bPos) {
			woo::Mat4 matTrans;
			woo::translation(&matTrans, position_.x, position_.y, position_.z);
			mat = mat * matTrans;
		}
	}
	mat = mat * matRelative_;

	if (bCoordinate2D_) {
		DirectGraphics* graphics = DirectGraphics::GetBase();
		auto* device = &graphics->session;

		Viewport viewPort;
		viewPort=device->viewport;
		float width = viewPort.Width;
		float height = viewPort.Height;

		DxCamera2D* camera2D = graphics->GetCamera2D().GetPointer();
		if (camera2D->IsEnable()) {
			woo::Mat4 matCamera = camera2D->GetMatrix();
			mat = mat * matCamera;
		}

		woo::Mat4 matViewPort;
		woo::identity(&matViewPort);
		matViewPort.m[0][0] = width / 2.0f;
		matViewPort.m[3][0] = width / 2.0f;
		matViewPort.m[1][1] = -height / 2.0f;
		matViewPort.m[3][1] = height / 2.0f;

		woo::Mat4 matView;
		matView = device->view;
		woo::Mat4 matProj;
		matProj = device->projection;

		woo::Mat4 matTrans;
		woo::identity(&matTrans);
		woo::translation(&matTrans, -width / 2.0f, -height / 2.0f, 0);

		woo::Mat4 matScale;
		woo::identity(&matScale);
		woo::scale(&matScale, 200.0f, 200.0f, -0.002f);

		woo::Mat4 matInvView;
		woo::Mat4 matInvProj;
		woo::Mat4 matInvViewPort;
		woo::inverse(&matInvView, NULL, &matView);
		woo::inverse(&matInvProj, NULL, &matProj);
		woo::inverse(&matInvViewPort, NULL, &matViewPort);

		mat = mat * matTrans * matScale * matInvViewPort * matInvProj * matInvView;
		mat.m[3][2] *= -1;
	}
	return mat;
}
void RenderObject::_SetCoordinate2dDeviceMatrix()
{
	if (!bCoordinate2D_)
		return;

	DirectGraphics* graphics = DirectGraphics::GetBase();
	auto* device = &graphics->session;
	float width = graphics->GetScreenWidth();
	float height = graphics->GetScreenHeight();

	Viewport viewPort;
	viewPort=device->viewport;

	woo::Mat4 viewMat;
	woo::Mat4 persMat;
	D3DVECTOR viewFrom = woo::Vec3(0, 0, -100);
	const woo::Vec3 origin(0, 0, 0), up(0, 1, 0);
	woo::look_at(&viewMat, (woo::Vec3*)&viewFrom, &origin, &up);
	woo::perspective(&persMat, woo::degrees_to_radians(180),
		(float)viewPort.Width / (float)viewPort.Height, 1, 2000);

	device->view = viewMat;
	device->projection = persMat;
}
void RenderObject::SetTexture(Texture* texture, int stage)
{
	if (texture == NULL)
		texture_[stage] = NULL;
	else {
		if (stage >= texture_.size())
			return;
		texture_[stage] = new Texture(texture);
	}
}
void RenderObject::SetTexture(ref_count_ptr<Texture> texture, int stage)
{
	if (texture == NULL)
		texture_[stage] = NULL;
	else {
		if (stage >= texture_.size())
			return;
		texture_[stage] = texture;
	}
}
void RenderObject::BeginShader()
{
	if (shader_ == NULL)
		return;

  shader_->Begin();
}
void RenderObject::EndShader()
{
	if (shader_ == NULL)
		return;
	shader_->End();


}

/**********************************************************
//RenderObjectTLX
//座標3D変換済み、ライティング済み、テクスチャ有り
**********************************************************/
RenderObjectTLX::RenderObjectTLX()
{
	_SetTextureStageCount(1);
	strideVertexStreamZero_ = sizeof(VERTEX_TLX);
	bPermitCamera_ = true;
}
RenderObjectTLX::~RenderObjectTLX()
{
}

void RenderObjectTLX::Render()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	DxCamera2D* camera = graphics->GetCamera2D().GetPointer();
	auto* device = &graphics->session;
	ref_count_ptr<Texture>& texture = texture_[0];



	//座標変換
	bool bPos = position_.x != 0.0f || position_.y != 0.0f || position_.z != 0.0f;
	bool bAngle = angle_.x != 0.0f || angle_.y != 0.0f || angle_.z != 0.0f;
	bool bScale = scale_.x != 1.0f || scale_.y != 1.0f || scale_.z != 1.0f;
	bool bCamera = camera->IsEnable() && bPermitCamera_;
	if (bPos || bAngle || bScale || bCamera) {
		//座標変換有りなら、座標3D変換済みなため自前で変換をかける
		woo::Mat4 mat;
		woo::identity(&mat);
		if (bScale) {
			woo::Mat4 matScale;
			woo::scale(&matScale, scale_.x, scale_.y, scale_.z);
			mat = mat * matScale;
		}
		if (bAngle) {
      woo::Mat4 matRot;
      woo::rotate(
        &matRot, woo::degrees_to_radians(angle_.y), woo::degrees_to_radians(angle_.x), woo::degrees_to_radians(angle_.z)
      );
      mat = mat * matRot;
		}
		if (bPos) {
			woo::Mat4 matTrans;
			woo::translation(&matTrans, position_.x, position_.y, position_.z);
			mat = mat * matTrans;
		}

		if (bCamera) {
			woo::Mat4 matCamera = camera->GetMatrix();
			mat = mat * matCamera;
		}

		//頂点情報のコピーをとる
		vertCopy_.Copy(vertex_);

		//各頂点と行列の積を計算する
		int countVertex = GetVertexCount();
		for (int iVert = 0; iVert < countVertex; iVert++) {
			int pos = iVert * strideVertexStreamZero_;
			VERTEX_TLX* vert = (VERTEX_TLX*)vertCopy_.GetPointer(pos);
			woo::coord((woo::Vec3*)&vert->position, (woo::Vec3*)&vert->position, &mat);
		}

		//描画
		BeginShader();
		int oldSamplerState = 0;
    device->draw(typePrimitive_, _GetPrimitiveCount(), vertCopy_.GetPointer(), vertexIndices_, texture.GetPointer(), 0);
    EndShader();

		//頂点情報を元に戻す
		// memcpy(vertex_.GetPointer(), vertCopy_.GetPointer(), vertex_.GetSize());
	} else {
		//座標変換無しならそのまま描画
		BeginShader();
    device->draw(typePrimitive_, _GetPrimitiveCount(), vertex_.GetPointer(), vertexIndices_, texture.GetPointer(), 0);
    EndShader();
	}
}
void RenderObjectTLX::SetVertexCount(int count)
{
	RenderObject::SetVertexCount(count);
	SetColorRGB(D3DCOLOR_ARGB(255, 255, 255, 255));
	SetAlpha(255);
}
VERTEX_TLX* RenderObjectTLX::GetVertex(int index)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return NULL;
	return (VERTEX_TLX*)vertex_.GetPointer(pos);
}
void RenderObjectTLX::SetVertex(int index, VERTEX_TLX& vertex)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return;
	memcpy(vertex_.GetPointer(pos), &vertex, strideVertexStreamZero_);
}
void RenderObjectTLX::SetVertexPosition(int index, float x, float y, float z, float w)
{
	VERTEX_TLX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;

	float bias = -0.5f;
	vertex->position.x = x + bias;
	vertex->position.y = y + bias;
	vertex->position.z = z;
	vertex->position.w = w;
}
void RenderObjectTLX::SetVertexUV(int index, float u, float v)
{
	VERTEX_TLX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->texcoord.x = u;
	vertex->texcoord.y = v;
}
void RenderObjectTLX::SetVertexColor(int index, D3DCOLOR color)
{
	VERTEX_TLX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->diffuse_color = color;
}
void RenderObjectTLX::SetVertexColorARGB(int index, int a, int r, int g, int b)
{
	VERTEX_TLX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->diffuse_color = D3DCOLOR_ARGB(a, r, g, b);
}
void RenderObjectTLX::SetVertexAlpha(int index, int alpha)
{
	VERTEX_TLX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	D3DCOLOR& color = vertex->diffuse_color;
	color = ColorAccess::SetColorA(color, alpha);
}
void RenderObjectTLX::SetVertexColorRGB(int index, int r, int g, int b)
{
	VERTEX_TLX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	D3DCOLOR& color = vertex->diffuse_color;
	color = ColorAccess::SetColorR(color, r);
	color = ColorAccess::SetColorG(color, g);
	color = ColorAccess::SetColorB(color, b);
}
void RenderObjectTLX::SetColorRGB(D3DCOLOR color)
{
	int r = ColorAccess::GetColorR(color);
	int g = ColorAccess::GetColorG(color);
	int b = ColorAccess::GetColorB(color);
	for (int iVert = 0; iVert < vertex_.GetSize(); iVert++) {
		SetVertexColorRGB(iVert, r, g, b);
	}
}
void RenderObjectTLX::SetAlpha(int alpha)
{
	for (int iVert = 0; iVert < vertex_.GetSize(); iVert++) {
		SetVertexAlpha(iVert, alpha);
	}
}
/**********************************************************
//RenderObjectLX
//ライティング済み、テクスチャ有り
**********************************************************/
RenderObjectLX::RenderObjectLX()
{
	_SetTextureStageCount(1);
	strideVertexStreamZero_ = sizeof(VERTEX_LX);
}
RenderObjectLX::~RenderObjectLX()
{
}

void RenderObjectLX::Render()
{
	auto* device = &DirectGraphics::GetBase()->session;
	ref_count_ptr<Texture>& texture = texture_[0];


	woo::Mat4 mat = _CreateWorldTransformMaxtrix();
	device->world = mat;



	BeginShader();
  device->draw(typePrimitive_, _GetPrimitiveCount(), vertex_.GetPointer(), vertexIndices_, texture.GetPointer(), 1);
  EndShader();
}
void RenderObjectLX::SetVertexCount(int count)
{
	RenderObject::SetVertexCount(count);
	SetColorRGB(D3DCOLOR_ARGB(255, 255, 255, 255));
	SetAlpha(255);
}
VERTEX_LX* RenderObjectLX::GetVertex(int index)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return NULL;
	return (VERTEX_LX*)vertex_.GetPointer(pos);
}
void RenderObjectLX::SetVertex(int index, VERTEX_LX& vertex)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return;
	memcpy(vertex_.GetPointer(pos), &vertex, strideVertexStreamZero_);
}
void RenderObjectLX::SetVertexPosition(int index, float x, float y, float z)
{
	VERTEX_LX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;

	float bias = -0.5f;
	vertex->position.x = x + bias;
	vertex->position.y = y + bias;
	vertex->position.z = z;
}
void RenderObjectLX::SetVertexUV(int index, float u, float v)
{
	VERTEX_LX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->texcoord.x = u;
	vertex->texcoord.y = v;
}
void RenderObjectLX::SetVertexColor(int index, D3DCOLOR color)
{
	VERTEX_LX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->diffuse_color = color;
}
void RenderObjectLX::SetVertexColorARGB(int index, int a, int r, int g, int b)
{
	VERTEX_LX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->diffuse_color = D3DCOLOR_ARGB(a, r, g, b);
}
void RenderObjectLX::SetVertexAlpha(int index, int alpha)
{
	VERTEX_LX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	D3DCOLOR& color = vertex->diffuse_color;
	color = ColorAccess::SetColorA(color, alpha);
}
void RenderObjectLX::SetVertexColorRGB(int index, int r, int g, int b)
{
	VERTEX_LX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	D3DCOLOR& color = vertex->diffuse_color;
	color = ColorAccess::SetColorR(color, r);
	color = ColorAccess::SetColorG(color, g);
	color = ColorAccess::SetColorB(color, b);
}
void RenderObjectLX::SetColorRGB(D3DCOLOR color)
{
	int r = ColorAccess::GetColorR(color);
	int g = ColorAccess::GetColorG(color);
	int b = ColorAccess::GetColorB(color);
	for (int iVert = 0; iVert < vertex_.GetSize(); iVert++) {
		SetVertexColorRGB(iVert, r, g, b);
	}
}
void RenderObjectLX::SetAlpha(int alpha)
{
	for (int iVert = 0; iVert < vertex_.GetSize(); iVert++) {
		SetVertexAlpha(iVert, alpha);
	}
}
/**********************************************************
//RenderObjectNX
**********************************************************/
RenderObjectNX::RenderObjectNX()
{
	_SetTextureStageCount(1);
	strideVertexStreamZero_ = sizeof(VERTEX_NX);
}
RenderObjectNX::~RenderObjectNX()
{
}

void RenderObjectNX::Render()
{
	auto* device = &DirectGraphics::GetBase()->session;
	ref_count_ptr<Texture>& texture = texture_[0];


	DWORD bFogEnable = FALSE;
	woo::Mat4 matView;
	woo::Mat4 matProj;
	if (bCoordinate2D_) {
		matView = device->view;
		matProj = device->projection;
		bFogEnable=device->fog.enabled;
		device->fog.enabled=false;
		_SetCoordinate2dDeviceMatrix();
	}

	woo::Mat4 mat = _CreateWorldTransformMaxtrix();
	device->world = mat;


	BeginShader();
  device->draw(typePrimitive_, _GetPrimitiveCount(), vertex_.GetPointer(), vertexIndices_, texture.GetPointer(), 2);
  EndShader();

	if (bCoordinate2D_) {
		device->view = matView;
		device->projection = matProj;
		device->fog.enabled=bFogEnable;
	}
}
VERTEX_NX* RenderObjectNX::GetVertex(int index)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return NULL;
	return (VERTEX_NX*)vertex_.GetPointer(pos);
}
void RenderObjectNX::SetVertex(int index, VERTEX_NX& vertex)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return;
	memcpy(vertex_.GetPointer(pos), &vertex, strideVertexStreamZero_);
}
void RenderObjectNX::SetVertexPosition(int index, float x, float y, float z)
{
	VERTEX_NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;

	float bias = -0.5f;
	vertex->position.x = x + bias;
	vertex->position.y = y + bias;
	vertex->position.z = z;
}
void RenderObjectNX::SetVertexUV(int index, float u, float v)
{
	VERTEX_NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->texcoord.x = u;
	vertex->texcoord.y = v;
}
void RenderObjectNX::SetVertexNormal(int index, float x, float y, float z)
{
	VERTEX_NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->normal.x = x;
	vertex->normal.y = y;
	vertex->normal.z = z;
}

/**********************************************************
//RenderObjectBNX
**********************************************************/
RenderObjectBNX::RenderObjectBNX()
{
	_SetTextureStageCount(1);
	color_ = D3DCOLOR_ARGB(255, 255, 255, 255);


	materialBNX_.Diffuse.a = 1.0f;
	materialBNX_.Diffuse.r = 1.0f;
	materialBNX_.Diffuse.g = 1.0f;
	materialBNX_.Diffuse.b = 1.0f;
	materialBNX_.Ambient.a = 1.0f;
	materialBNX_.Ambient.r = 1.0f;
	materialBNX_.Ambient.g = 1.0f;
	materialBNX_.Ambient.b = 1.0f;
	materialBNX_.Specular.a = 1.0f;
	materialBNX_.Specular.r = 1.0f;
	materialBNX_.Specular.g = 1.0f;
	materialBNX_.Specular.b = 1.0f;
	materialBNX_.Emissive.a = 1.0f;
	materialBNX_.Emissive.r = 1.0f;
	materialBNX_.Emissive.g = 1.0f;
	materialBNX_.Emissive.b = 1.0f;
}
RenderObjectBNX::~RenderObjectBNX() {}

void RenderObjectBNX::InitializeVertexBuffer() {
  skin.resize(GetVertexCount());
  _CopyVertexBufferOnInitialize();
}
void RenderObjectBNX::Render()
{
	auto* device = &DirectGraphics::GetBase()->session;
	ref_count_ptr<Texture>& texture = texture_[0];


	DWORD bFogEnable = FALSE;
	woo::Mat4 matView;
	woo::Mat4 matProj;
	if (bCoordinate2D_) {
		matView = device->view;
		matProj = device->projection;
		bFogEnable=device->fog.enabled;
		device->fog.enabled=false;
		_SetCoordinate2dDeviceMatrix();
	}

{
		ShaderManager* manager = ShaderManager::GetBase();
		ref_count_ptr<Shader> shader = manager->GetDefaultSkinnedMeshShader();
		if (shader != NULL) {
			shader->SetTechnique("BasicTec");

			woo::Mat4 matView;
			matView = device->view;
			woo::Mat4 matProj;
			matProj = device->projection;

			woo::Mat4 view_proj = matView * matProj;
			shader->SetMatrix("mViewProj", view_proj);

			woo::Mat4 matWorld = _CreateWorldTransformMaxtrix();
			Light light;
			light=device->light;
			D3DCOLORVALUE diffuse = materialBNX_.Diffuse;
			diffuse.r = min(diffuse.r + light.Diffuse.r, 1.0f);
			diffuse.g = min(diffuse.g + light.Diffuse.g, 1.0f);
			diffuse.b = min(diffuse.b + light.Diffuse.b, 1.0f);
			diffuse = ColorAccess::SetColor(diffuse, color_);

			D3DCOLORVALUE ambient = materialBNX_.Ambient;
			ambient.r = min(ambient.r + light.Ambient.r, 1.0f);
			ambient.g = min(ambient.g + light.Ambient.g, 1.0f);
			ambient.b = min(ambient.b + light.Ambient.b, 1.0f);
			ambient = ColorAccess::SetColor(ambient, color_);

			//ライト
			woo::Vec4 white(1.0f, 1.0f, 1.0f, 1.0f);
			shader->SetVector("lightDirection", white);
			shader->SetVector("lightDiffuse", white);
			shader->SetVector("materialDiffuse", (woo::Vec4&)diffuse);
			shader->SetVector("materialAmbient", (woo::Vec4&)ambient);

			//フォグ
      shader->SetFloat("fogNear", device->fog.start);
      shader->SetFloat("fogFar", device->fog.end);

      //座標変換
			int sizeMatrix = matrix_->GetSize();
			std::vector<woo::Mat4> listMatrix(sizeMatrix);
			for (int iMatrix = 0; iMatrix < sizeMatrix; iMatrix++) {
				woo::Mat4 matrix = matrix_->GetMatrix(iMatrix) * matWorld;
				listMatrix[iMatrix] = matrix;
			}
			shader->SetMatrixArray("mWorldMatrixArray", listMatrix);

			unsigned int numPass = shader->Begin();

      device->draw(typePrimitive_, _GetPrimitiveCount(), skin.data(), vertexIndices_, texture.GetPointer(), 3);

      shader->End();
		} else {
			Logger::WriteTop(StringUtility::Format(L"Shader error[%s]", "DEFAULT"));
		}


	}

	if (bCoordinate2D_) {
		device->view = matView;
		device->projection = matProj;
		device->fog.enabled=bFogEnable;
	}
}

/**********************************************************
//RenderObjectB2NX
**********************************************************/
RenderObjectB2NX::RenderObjectB2NX()
{
	strideVertexStreamZero_ = sizeof(VERTEX_B2NX);
}
RenderObjectB2NX::~RenderObjectB2NX()
{
}
void RenderObjectB2NX::_CopyVertexBufferOnInitialize()
{
	int countVertex = GetVertexCount();
  auto  lane        = [](woo::Vec4& v, int i) -> float& { return i == 0 ? v.x : i == 1 ? v.y : i == 2 ? v.z : v.w; };
  auto* bufVertex   = skin.data();
  {
    for (int iVert = 0; iVert < countVertex; iVert++) {
			Vertex* dest = &bufVertex[iVert];
			VERTEX_B2NX* src = GetVertex(iVert);
			ZeroMemory(dest, sizeof(Vertex));

			dest->position = src->position;
			dest->normal = src->normal;
			dest->uv = src->texcoord;

			for (int iBlend = 0; iBlend < 2; iBlend++) {
				int indexBlend = BitAccess::GetByte(src->blendIndex, iBlend * 8);
				lane(dest->indices,iBlend) = indexBlend;
			}

			lane(dest->weights,0) = src->blendRate;
			lane(dest->weights,1) = 1.0f - lane(dest->weights,0);
		}
  }
}

void RenderObjectB2NX::CalculateWeightCenter()
{
	double xTotal = 0;
	double yTotal = 0;
	double zTotal = 0;
	int countVert = GetVertexCount();
	for (int iVert = 0; iVert < countVert; iVert++) {
		VERTEX_B2NX* vertex = GetVertex(iVert);
		xTotal += vertex->position.x;
		yTotal += vertex->position.y;
		zTotal += vertex->position.z;
	}
	xTotal /= countVert;
	yTotal /= countVert;
	zTotal /= countVert;
	posWeightCenter_.x = (float)xTotal;
	posWeightCenter_.y = (float)yTotal;
	posWeightCenter_.z = (float)zTotal;
}
VERTEX_B2NX* RenderObjectB2NX::GetVertex(int index)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return NULL;
	return (VERTEX_B2NX*)vertex_.GetPointer(pos);
}
void RenderObjectB2NX::SetVertex(int index, VERTEX_B2NX& vertex)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return;
	memcpy(vertex_.GetPointer(pos), &vertex, strideVertexStreamZero_);
}
void RenderObjectB2NX::SetVertexPosition(int index, float x, float y, float z)
{
	VERTEX_B2NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;

	float bias = -0.5f;
	vertex->position.x = x + bias;
	vertex->position.y = y + bias;
	vertex->position.z = z;
}
void RenderObjectB2NX::SetVertexUV(int index, float u, float v)
{
	VERTEX_B2NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->texcoord.x = u;
	vertex->texcoord.y = v;
}
void RenderObjectB2NX::SetVertexBlend(int index, int pos, BYTE indexBlend, float rate)
{
	VERTEX_B2NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	BitAccess::SetByte(vertex->blendIndex, pos * 8, indexBlend);
	if (pos == 0)
		vertex->blendRate = rate;
}
void RenderObjectB2NX::SetVertexNormal(int index, float x, float y, float z)
{
	VERTEX_B2NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->normal.x = x;
	vertex->normal.y = y;
	vertex->normal.z = z;
}

//RenderObjectB2NXBlock
RenderObjectB2NXBlock::RenderObjectB2NXBlock()
{
}
RenderObjectB2NXBlock::~RenderObjectB2NXBlock()
{
}
void RenderObjectB2NXBlock::Render()
{
	RenderObjectB2NX* obj = (RenderObjectB2NX*)obj_.GetPointer();
	obj->SetMatrix(matrix_);
	RenderBlock::Render();
}

/**********************************************************
//RenderObjectB4NX
**********************************************************/
RenderObjectB4NX::RenderObjectB4NX()
{
	strideVertexStreamZero_ = sizeof(VERTEX_B4NX);
}
RenderObjectB4NX::~RenderObjectB4NX()
{
}
void RenderObjectB4NX::_CopyVertexBufferOnInitialize()
{
	int countVertex = GetVertexCount();
  auto  lane        = [](woo::Vec4& v, int i) -> float& { return i == 0 ? v.x : i == 1 ? v.y : i == 2 ? v.z : v.w; };
  auto* bufVertex   = skin.data();
  {
    for (int iVert = 0; iVert < countVertex; iVert++) {
			Vertex* dest = &bufVertex[iVert];
			VERTEX_B4NX* src = GetVertex(iVert);
			ZeroMemory(dest, sizeof(Vertex));

			dest->position = src->position;
			dest->normal = src->normal;
			dest->uv = src->texcoord;

			for (int iBlend = 0; iBlend < 4; iBlend++) {
				int indexBlend = BitAccess::GetByte(src->blendIndex, iBlend * 8);
				lane(dest->indices,iBlend) = indexBlend;
			}

			float lastRate = 1.0f;
			for (int iRate = 0; iRate < 3; iRate++) {
				float rate = src->blendRate[iRate];
				lane(dest->weights,iRate) = rate;
				lastRate -= rate;
			}
			lane(dest->weights,3) = lastRate;
		}
  }
}

void RenderObjectB4NX::CalculateWeightCenter()
{
	double xTotal = 0;
	double yTotal = 0;
	double zTotal = 0;
	int countVert = GetVertexCount();
	for (int iVert = 0; iVert < countVert; iVert++) {
		VERTEX_B4NX* vertex = GetVertex(iVert);
		xTotal += vertex->position.x;
		yTotal += vertex->position.y;
		zTotal += vertex->position.z;
	}
	xTotal /= countVert;
	yTotal /= countVert;
	zTotal /= countVert;
	posWeightCenter_.x = (float)xTotal;
	posWeightCenter_.y = (float)yTotal;
	posWeightCenter_.z = (float)zTotal;
}
VERTEX_B4NX* RenderObjectB4NX::GetVertex(int index)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return NULL;
	return (VERTEX_B4NX*)vertex_.GetPointer(pos);
}
void RenderObjectB4NX::SetVertex(int index, VERTEX_B4NX& vertex)
{
	int pos = index * strideVertexStreamZero_;
	if (pos >= vertex_.GetSize())
		return;
	memcpy(vertex_.GetPointer(pos), &vertex, strideVertexStreamZero_);
}
void RenderObjectB4NX::SetVertexPosition(int index, float x, float y, float z)
{
	VERTEX_B4NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;

	float bias = -0.5f;
	vertex->position.x = x + bias;
	vertex->position.y = y + bias;
	vertex->position.z = z;
}
void RenderObjectB4NX::SetVertexUV(int index, float u, float v)
{
	VERTEX_B4NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->texcoord.x = u;
	vertex->texcoord.y = v;
}
void RenderObjectB4NX::SetVertexBlend(int index, int pos, BYTE indexBlend, float rate)
{
	VERTEX_B4NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	BitAccess::SetByte(vertex->blendIndex, pos * 8, indexBlend);
	if (pos <= 2)
		vertex->blendRate[pos] = rate;
}
void RenderObjectB4NX::SetVertexNormal(int index, float x, float y, float z)
{
	VERTEX_B4NX* vertex = GetVertex(index);
	if (vertex == NULL)
		return;
	vertex->normal.x = x;
	vertex->normal.y = y;
	vertex->normal.z = z;
}

//RenderObjectB4NXBlock
RenderObjectB4NXBlock::RenderObjectB4NXBlock()
{
}
RenderObjectB4NXBlock::~RenderObjectB4NXBlock()
{
}
void RenderObjectB4NXBlock::Render()
{
	RenderObjectB4NX* obj = (RenderObjectB4NX*)obj_.GetPointer();
	obj->SetMatrix(matrix_);
	RenderBlock::Render();
}

/**********************************************************
//Sprite2D
//矩形スプライト
**********************************************************/
Sprite2D::Sprite2D()
{
	SetVertexCount(4); //左上、右上、左下、右下
	SetPrimitiveType(D3DPT_TRIANGLESTRIP);
}
Sprite2D::~Sprite2D()
{
}
void Sprite2D::Copy(Sprite2D* src)
{
	typePrimitive_ = src->typePrimitive_;
	strideVertexStreamZero_ = src->strideVertexStreamZero_;
	vertex_.Copy(src->vertex_);
	vertexIndices_ = src->vertexIndices_;
	for (int iTex = 0; iTex < texture_.size(); iTex++) {
		texture_[iTex] = src->texture_[iTex];
	}

	posWeightCenter_ = src->posWeightCenter_;

	position_ = src->position_;
	angle_ = src->angle_;
	scale_ = src->scale_;
	matRelative_ = src->matRelative_;
}
void Sprite2D::SetSourceRect(RECT_D& rcSrc)
{
	ref_count_ptr<Texture>& texture = texture_[0];
	if (texture == NULL)
		return;
	int width = texture->GetWidth();
	int height = texture->GetHeight();

	//テクスチャUV
	SetVertexUV(0, (float)rcSrc.left / (float)width, (float)rcSrc.top / (float)height);
	SetVertexUV(1, (float)rcSrc.right / (float)width, (float)rcSrc.top / (float)height);
	SetVertexUV(2, (float)rcSrc.left / (float)width, (float)rcSrc.bottom / (float)height);
	SetVertexUV(3, (float)rcSrc.right / (float)width, (float)rcSrc.bottom / (float)height);
}
void Sprite2D::SetDestinationRect(RECT_D& rcDest)
{
	//頂点位置
	SetVertexPosition(0, rcDest.left, rcDest.top);
	SetVertexPosition(1, rcDest.right, rcDest.top);
	SetVertexPosition(2, rcDest.left, rcDest.bottom);
	SetVertexPosition(3, rcDest.right, rcDest.bottom);
}
void Sprite2D::SetDestinationCenter()
{
	ref_count_ptr<Texture>& texture = texture_[0];
	if (texture == NULL || GetVertexCount() < 4)
		return;
	int width = texture->GetWidth();
	int height = texture->GetHeight();

	VERTEX_TLX* vertLT = GetVertex(0); //左上
	VERTEX_TLX* vertRB = GetVertex(3); //右下

	int vWidth = vertRB->texcoord.x * width - vertLT->texcoord.x * width;
	int vHeight = vertRB->texcoord.y * height - vertLT->texcoord.y * height;
	RECT_D rcDest = { -vWidth / 2., -vHeight / 2., vWidth / 2., vHeight / 2. };

	SetDestinationRect(rcDest);
}
void Sprite2D::SetVertex(RECT_D& rcSrc, RECT_D& rcDest, D3DCOLOR color)
{
	SetSourceRect(rcSrc);
	SetDestinationRect(rcDest);
	SetColorRGB(color);
	SetAlpha(ColorAccess::GetColorA(color));
}
RECT_D Sprite2D::GetDestinationRect()
{
	float bias = -0.5f;

	RECT_D rect;
	VERTEX_TLX* vertexLeftTop = GetVertex(0);
	VERTEX_TLX* vertexRightBottom = GetVertex(3);

	rect.left = vertexLeftTop->position.x - bias;
	rect.top = vertexLeftTop->position.y - bias;
	rect.right = vertexRightBottom->position.x - bias;
	rect.bottom = vertexRightBottom->position.y - bias;

	return rect;
}

/**********************************************************
//SpriteList2D
**********************************************************/
SpriteList2D::SpriteList2D()
{
	countRenderVertex_ = 0;
	color_ = D3DCOLOR_ARGB(255, 255, 255, 255);
	bCloseVertexList_ = false;
}
void SpriteList2D::Render()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	DxCamera2D* camera = graphics->GetCamera2D().GetPointer();
	auto* device = &graphics->session;
	ref_count_ptr<Texture>& texture = texture_[0];



	//座標変換
	bool bPos = position_.x != 0.0f || position_.y != 0.0f || position_.z != 0.0f;
	bool bAngle = angle_.x != 0.0f || angle_.y != 0.0f || angle_.z != 0.0f;
	bool bScale = scale_.x != 1.0f || scale_.y != 1.0f || scale_.z != 1.0f;
	bool bCamera = camera->IsEnable() && bPermitCamera_;
	if (bPos || bAngle || bScale || bCamera) {
		//座標変換有りなら、座標3D変換済みなため自前で変換をかける
		woo::Mat4 mat;
		woo::identity(&mat);

		if (bCloseVertexList_) {
			if (bScale) {
				woo::Mat4 matScale;
				woo::scale(&matScale, scale_.x, scale_.y, scale_.z);
				mat = mat * matScale;
			}
			if (bAngle) {
        woo::Mat4 matRot;
        woo::rotate(
          &matRot,
          woo::degrees_to_radians(angle_.y),
          woo::degrees_to_radians(angle_.x),
          woo::degrees_to_radians(angle_.z)
        );
        mat = mat * matRot;
			}
			if (bPos) {
				woo::Mat4 matTrans;
				woo::translation(&matTrans, position_.x, position_.y, position_.z);
				mat = mat * matTrans;
			}
		}

		if (bCamera) {
			woo::Mat4 matCamera = camera->GetMatrix();
			mat = mat * matCamera;
		}

		//頂点情報のコピーをとる
		vertCopy_.Copy(vertex_);

		//各頂点と行列の積を計算する
		int countVertex = GetVertexCount();
		for (int iVert = 0; iVert < countVertex; iVert++) {
			int pos = iVert * strideVertexStreamZero_;
			VERTEX_TLX* vert = (VERTEX_TLX*)vertCopy_.GetPointer(pos);
			woo::coord((woo::Vec3*)&vert->position, (woo::Vec3*)&vert->position, &mat);
		}

		//描画
		int oldSamplerState = 0;

		BeginShader();
    device->draw(typePrimitive_, _GetPrimitiveCount(), vertCopy_.GetPointer(), vertexIndices_, texture.GetPointer(), 0);
    EndShader();

		//頂点情報を元に戻す
		// memcpy(vertex_.GetPointer(), vertCopy_.GetPointer(), vertex_.GetSize());
	} else {
		//座標変換無しならそのまま描画
		BeginShader();
    device->draw(typePrimitive_, _GetPrimitiveCount(), vertex_.GetPointer(), vertexIndices_, texture.GetPointer(), 0);
    EndShader();
	}
}
int SpriteList2D::GetVertexCount()
{
	int res = countRenderVertex_;
	res = min(countRenderVertex_, vertex_.GetSize() / strideVertexStreamZero_);
	return res;
}
void SpriteList2D::_AddVertex(VERTEX_TLX& vertex)
{
	int count = vertex_.GetSize() / strideVertexStreamZero_;
	if (countRenderVertex_ >= count) {
		//リサイズ
		int newCount = max(10, count * 1.5);
		ByteBuffer buffer(vertex_);
		SetVertexCount(newCount);
		memcpy(vertex_.GetPointer(), buffer.GetPointer(), buffer.GetSize());
	}
	SetVertex(countRenderVertex_, vertex);
	countRenderVertex_++;
}
void SpriteList2D::AddVertex()
{
	if (bCloseVertexList_)
		return;

	ref_count_ptr<Texture>& texture = texture_[0];
	if (texture == NULL)
		return;

	int width = texture->GetWidth();
	int height = texture->GetHeight();

	woo::Mat4 mat;
	woo::identity(&mat);

	DirectGraphics* graphics = DirectGraphics::GetBase();
	bool bPos = position_.x != 0.0f || position_.y != 0.0f || position_.z != 0.0f;
	bool bAngle = angle_.x != 0.0f || angle_.y != 0.0f || angle_.z != 0.0f;
	bool bScale = scale_.x != 1.0f || scale_.y != 1.0f || scale_.z != 1.0f;

	if (bScale) {
		woo::Mat4 matScale;
		woo::scale(&matScale, scale_.x, scale_.y, scale_.z);
		mat = mat * matScale;
	}
	if (bAngle) {
    woo::Mat4 matRot;
    woo::rotate(
      &matRot, woo::degrees_to_radians(angle_.y), woo::degrees_to_radians(angle_.x), woo::degrees_to_radians(angle_.z)
    );
    mat = mat * matRot;
	}
	if (bPos) {
		woo::Mat4 matTrans;
		woo::translation(&matTrans, position_.x, position_.y, position_.z);
		mat = mat * matTrans;
	}

	VERTEX_TLX verts[4];
	float srcX[] = { (float)rcSrc_.left, (float)rcSrc_.right, (float)rcSrc_.left, (float)rcSrc_.right };
	float srcY[] = { (float)rcSrc_.top, (float)rcSrc_.top, (float)rcSrc_.bottom, (float)rcSrc_.bottom };
	int destX[] = { (int)rcDest_.left, (int)rcDest_.right, (int)rcDest_.left, (int)rcDest_.right };
	int destY[] = { (int)rcDest_.top, (int)rcDest_.top, (int)rcDest_.bottom, (int)rcDest_.bottom };
	for (int iVert = 0; iVert < 4; iVert++) {
		VERTEX_TLX& vert = verts[iVert];

		vert.texcoord.x = srcX[iVert] / width;
		vert.texcoord.y = srcY[iVert] / height;

		float bias = -0.5f;
		vert.position.x = destX[iVert] + bias;
		vert.position.y = destY[iVert] + bias;
		vert.position.z = 1.0;
		vert.position.w = 1.0;

		vert.diffuse_color = color_;
		vert.position = DxMath::VectMatMulti(verts[iVert].position, mat);
	}

	_AddVertex(verts[0]);
	_AddVertex(verts[2]);
	_AddVertex(verts[1]);
	_AddVertex(verts[1]);
	_AddVertex(verts[2]);
	_AddVertex(verts[3]);
}
void SpriteList2D::SetDestinationCenter()
{
	ref_count_ptr<Texture>& texture = texture_[0];
	if (texture == NULL)
		return;
	int width = texture->GetWidth();
	int height = texture->GetHeight();

	VERTEX_TLX* vertLT = GetVertex(0); //左上
	VERTEX_TLX* vertRB = GetVertex(3); //右下

	int vWidth = rcSrc_.right - rcSrc_.left;
	int vHeight = rcSrc_.bottom - rcSrc_.top;
	RECT_D rcDest = { -vWidth / 2., -vHeight / 2., vWidth / 2., vHeight / 2. };

	SetDestinationRect(rcDest);
}
void SpriteList2D::CloseVertex()
{
	bCloseVertexList_ = true;

	position_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	angle_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	scale_ = woo::Vec3(1.0f, 1.0f, 1.0f);
}

/**********************************************************
//Sprite3D
**********************************************************/
Sprite3D::Sprite3D()
{
	SetVertexCount(4); //左上、右上、左下、右下
	SetPrimitiveType(D3DPT_TRIANGLESTRIP);
	bBillboard_ = false;
}
Sprite3D::~Sprite3D()
{
}
woo::Mat4 Sprite3D::_CreateWorldTransformMaxtrix()
{
	woo::Mat4 mat;
	woo::identity(&mat);
	bool bPos = position_.x != 0.0f || position_.y != 0.0f || position_.z != 0.0f;
	bool bAngle = angle_.x != 0.0f || angle_.y != 0.0f || angle_.z != 0.0f;
	bool bScale = scale_.x != 1.0f || scale_.y != 1.0f || scale_.z != 1.0f;
	if (bPos || bAngle || bScale || bBillboard_) {
		if (bScale) {
			woo::Mat4 matScale;
			woo::scale(&matScale, scale_.x, scale_.y, scale_.z);
			mat = mat * matScale;
		}
		if (bAngle) {
      woo::Mat4 matRot;
      woo::rotate(
        &matRot, woo::degrees_to_radians(angle_.y), woo::degrees_to_radians(angle_.x), woo::degrees_to_radians(angle_.z)
      );
      mat = mat * matRot;
		}
		if (bBillboard_) {
			DirectGraphics* graph = DirectGraphics::GetBase();
			auto* device = &graph->session;
			woo::Mat4 matView;
			matView = device->view;

			woo::Mat4 matInv;
			woo::identity(&matInv);
			matInv.m[0][0] = matView.m[0][0];
			matInv.m[0][1] = matView.m[1][0];
			matInv.m[0][2] = matView.m[2][0];
			matInv.m[1][0] = matView.m[0][1];
			matInv.m[1][1] = matView.m[1][1];
			matInv.m[1][2] = matView.m[2][1];
			matInv.m[2][0] = matView.m[0][2];
			matInv.m[2][1] = matView.m[1][2];
			matInv.m[2][2] = matView.m[2][2];
			mat = mat * matInv;
		}
		if (bPos) {
			woo::Mat4 matTrans;
			woo::translation(&matTrans, position_.x, position_.y, position_.z);
			mat = mat * matTrans;
		}
	}

	if (bBillboard_) {
		woo::Mat4 matRelative;
		woo::identity(&matRelative);
		woo::Vec3 pos;
		const woo::Vec3 origin(0, 0, 0);
		woo::coord(&pos, &origin, &matRelative_);
		woo::translation(&matRelative, pos.x, pos.y, pos.z);
		mat = mat * matRelative;
	} else {
		mat = mat * matRelative_;
	}
	return mat;
}
void Sprite3D::SetSourceRect(RECT_D& rcSrc)
{
	ref_count_ptr<Texture>& texture = texture_[0];
	if (texture == NULL)
		return;
	int width = texture->GetWidth();
	int height = texture->GetHeight();

	//テクスチャUV
	SetVertexUV(0, (float)rcSrc.left / (float)width, (float)rcSrc.top / (float)height);
	SetVertexUV(1, (float)rcSrc.left / (float)width, (float)rcSrc.bottom / (float)height);
	SetVertexUV(2, (float)rcSrc.right / (float)width, (float)rcSrc.top / (float)height);
	SetVertexUV(3, (float)rcSrc.right / (float)width, (float)rcSrc.bottom / (float)height);
}
void Sprite3D::SetDestinationRect(RECT_D& rcDest)
{
	//頂点位置
	SetVertexPosition(0, rcDest.left, rcDest.top, 0);
	SetVertexPosition(1, rcDest.left, rcDest.bottom, 0);
	SetVertexPosition(2, rcDest.right, rcDest.top, 0);
	SetVertexPosition(3, rcDest.right, rcDest.bottom, 0);
}
void Sprite3D::SetVertex(RECT_D& rcSrc, RECT_D& rcDest, D3DCOLOR color)
{
	SetSourceRect(rcSrc);
	SetDestinationRect(rcDest);

	//頂点色
	SetColorRGB(color);
	SetAlpha(ColorAccess::GetColorA(color));
}

void Sprite3D::SetSourceDestRect(RECT_D& rcSrc)
{
	int width = rcSrc.right - rcSrc.left;
	int height = rcSrc.bottom - rcSrc.top;
	RECT_D rcDest;
	SetRectD(&rcDest, -width / 2., -height / 2., width / 2., height / 2.);

	SetSourceRect(rcSrc);
	SetDestinationRect(rcDest);
}
void Sprite3D::SetVertex(RECT_D& rcSrc, D3DCOLOR color)
{
	SetSourceDestRect(rcSrc);

	//頂点色
	SetColorRGB(color);
	SetAlpha(ColorAccess::GetColorA(color));
}

/**********************************************************
//TrajectoryObject3D
**********************************************************/
TrajectoryObject3D::TrajectoryObject3D()
{
	SetPrimitiveType(D3DPT_TRIANGLESTRIP);
	diffAlpha_ = 20;
	countComplement_ = 8;
	color_ = D3DCOLOR_ARGB(255, 255, 255, 255);
}
TrajectoryObject3D::~TrajectoryObject3D()
{
}
woo::Mat4 TrajectoryObject3D::_CreateWorldTransformMaxtrix()
{
	woo::Mat4 mat;
	woo::identity(&mat);
	return mat;
}
void TrajectoryObject3D::Work()
{
	std::list<Data>::iterator itr;
	for (itr = listData_.begin(); itr != listData_.end();) {
		Data& data = (*itr);
		data.alpha -= diffAlpha_;
		if (data.alpha < 0)
			itr = listData_.erase(itr);
		else
			itr++;
	}
}
void TrajectoryObject3D::Render()
{
	int size = listData_.size() * 2;
	SetVertexCount(size);

	int width = 1;
	gstd::ref_count_ptr<Texture> texture = texture_[0];
	if (texture != NULL) {
		width = texture->GetWidth();
	}

	float dWidth = 1.0 / width / listData_.size();
	int iData = 0;
	std::list<Data>::iterator itr;
	for (itr = listData_.begin(); itr != listData_.end(); itr++, iData++) {
		Data data = (*itr);
		int alpha = data.alpha;
		for (int iPos = 0; iPos < 2; iPos++) {
			int index = iData * 2 + iPos;
			woo::Vec3& pos = iPos == 0 ? data.pos1 : data.pos2;
			float u = dWidth * iData;
			float v = iPos == 0 ? 0 : 1;

			SetVertexPosition(index, pos.x, pos.y, pos.z);
			SetVertexUV(index, u, v);

			float r = ColorAccess::GetColorR(color_) * alpha / 255;
			float g = ColorAccess::GetColorG(color_) * alpha / 255;
			float b = ColorAccess::GetColorB(color_) * alpha / 255;
			SetVertexColorARGB(index, alpha, r, g, b);
		}
	}
	RenderObjectLX::Render();
}
void TrajectoryObject3D::SetInitialLine(woo::Vec3 pos1, woo::Vec3 pos2)
{
	dataInit_.pos1 = pos1;
	dataInit_.pos2 = pos2;
}
void TrajectoryObject3D::AddPoint(woo::Mat4 mat)
{
	Data data;
	data.alpha = 255;
	data.pos1 = dataInit_.pos1;
	data.pos2 = dataInit_.pos2;
	woo::coord((woo::Vec3*)&data.pos1, (woo::Vec3*)&data.pos1, &mat);
	woo::coord((woo::Vec3*)&data.pos2, (woo::Vec3*)&data.pos2, &mat);

	if (listData_.size() <= 1) {
		listData_.push_back(data);
		dataLast2_ = dataLast1_;
		dataLast1_ = data;
	} else {
		float cDiff = 1.0 / (countComplement_);
		float diffAlpha = diffAlpha_ / countComplement_;
		for (int iCount = 0; iCount < countComplement_ - 1; iCount++) {
			Data cData;
			float flame = cDiff * (iCount + 1);
			for (int iPos = 0; iPos < 2; iPos++) {
				woo::Vec3& outPos = iPos == 0 ? cData.pos1 : cData.pos2;
				woo::Vec3& cPos = iPos == 0 ? data.pos1 : data.pos2;
				woo::Vec3& lPos1 = iPos == 0 ? dataLast1_.pos1 : dataLast1_.pos2;
				woo::Vec3& lPos2 = iPos == 0 ? dataLast2_.pos1 : dataLast2_.pos2;

				woo::Vec3 vPos1 = lPos1 - lPos2;
				woo::Vec3 vPos2 = lPos2 - cPos + vPos1;

				// woo::Vec3 vPos1 = lPos2 - lPos1;
				// woo::Vec3 vPos2 = lPos2 - cPos + vPos1;

				// woo::Vec3 vPos1 = lPos1 - lPos2;
				// woo::Vec3 vPos2 = cPos - lPos1;

				woo::hermite(&outPos, &lPos1, &vPos1, &cPos, &vPos2, flame);
			}

			cData.alpha = 255 - diffAlpha * (countComplement_ - iCount - 1);
			listData_.push_back(cData);
		}
		dataLast2_ = dataLast1_;
		dataLast1_ = data;
	}
}

/**********************************************************
//DxMesh
**********************************************************/
DxMeshData::DxMeshData()
{
	manager_ = DxMeshManager::GetBase();
	bLoad_ = true;
}
DxMeshData::~DxMeshData()
{
}

DxMesh::DxMesh()
{
	position_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	angle_ = woo::Vec3(0.0f, 0.0f, 0.0f);
	scale_ = woo::Vec3(1.0f, 1.0f, 1.0f);
	color_ = D3DCOLOR_ARGB(255, 255, 255, 255);
	bCoordinate2D_ = false;
}
DxMesh::~DxMesh()
{
	Release();
}
gstd::ref_count_ptr<DxMeshData> DxMesh::_GetFromManager(std::wstring name)
{
	return DxMeshManager::GetBase()->_GetMeshData(name);
}
void DxMesh::_AddManager(std::wstring name, gstd::ref_count_ptr<DxMeshData> data)
{
	DxMeshManager::GetBase()->_AddMeshData(name, data);
}
void DxMesh::Release()
{
	{
		DxMeshManager* manager = DxMeshManager::GetBase();
		Lock lock(manager->GetLock());
		if (data_ != NULL) {
			if (manager->IsDataExists(data_->GetName())) {
				int countRef = data_.GetReferenceCount();
				//自身とDxMeshManager内の数だけになったら削除
				if (countRef == 2) {
					manager->_ReleaseMeshData(data_->GetName());
				}
			}
			data_ = NULL;
		}
	}
}
bool DxMesh::CreateFromFile(std::wstring path)
{
	try {
		path = PathProperty::GetUnique(path);
		ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
		if (reader == NULL)
			throw gstd::wexception(L"ファイルが見つかりません");
		return CreateFromFileReader(reader);
	} catch (gstd::wexception& e) {
		std::wstring str = StringUtility::Format(L"DxMesh：メッシュ読み込み失敗[%s]\n\t%s", path.c_str(), e.what());
		Logger::WriteTop(str);
	}
	return false;
}
bool DxMesh::CreateFromFileInLoadThread(std::wstring path, int type)
{
	bool res = false;
	{
		Lock lock(DxMeshManager::GetBase()->GetLock());
		if (data_ != NULL)
			Release();
		DxMeshManager* manager = DxMeshManager::GetBase();
		ref_count_ptr<DxMesh> mesh = manager->CreateFromFileInLoadThread(path, type);
		if (mesh != NULL) {
			data_ = mesh->data_;
		}
		res = data_ != NULL;
	}

	return res;
}
void DxMesh::SetColorRGB(D3DCOLOR color)
{
	int r = ColorAccess::GetColorR(color);
	int g = ColorAccess::GetColorG(color);
	int b = ColorAccess::GetColorB(color);
	ColorAccess::SetColorR(color_, r);
	ColorAccess::SetColorG(color_, g);
	ColorAccess::SetColorB(color_, b);
}
void DxMesh::SetAlpha(int alpha)
{
	ColorAccess::SetColorA(color_, alpha);
}
/**********************************************************
//DxMeshManager
**********************************************************/
DxMeshManager* DxMeshManager::thisBase_ = NULL;
DxMeshManager::DxMeshManager()
{
}
DxMeshManager::~DxMeshManager()
{
	this->Clear();
	FileManager::GetBase()->RemoveLoadThreadListener(this);
	panelInfo_ = NULL;
	thisBase_ = NULL;
}
bool DxMeshManager::Initialize()
{
	thisBase_ = this;
	FileManager::GetBase()->AddLoadThreadListener(this);
	return true;
}

void DxMeshManager::Clear()
{
	{
		Lock lock(lock_);
		mapMesh_.clear();
		mapMeshData_.clear();
	}
}

void DxMeshManager::_AddMeshData(std::wstring name, gstd::ref_count_ptr<DxMeshData> data)
{
	{
		Lock lock(lock_);
		if (!IsDataExists(name)) {
			mapMeshData_[name] = data;
		}
	}
}
gstd::ref_count_ptr<DxMeshData> DxMeshManager::_GetMeshData(std::wstring name)
{
	gstd::ref_count_ptr<DxMeshData> res = NULL;
	{
		Lock lock(lock_);
		if (IsDataExists(name)) {
			res = mapMeshData_[name];
		}
	}
	return res;
}
void DxMeshManager::_ReleaseMeshData(std::wstring name)
{
	{
		Lock lock(lock_);
		if (IsDataExists(name)) {
			mapMeshData_.erase(name);
			Logger::WriteTop(StringUtility::Format(L"DxMeshManager：メッシュを解放しました[%s]", name.c_str()));
		}
	}
}
void DxMeshManager::Add(std::wstring name, gstd::ref_count_ptr<DxMesh> mesh)
{
	{
		Lock lock(lock_);
		bool bExist = mapMesh_.find(name) != mapMesh_.end();
		if (!bExist) {
			mapMesh_[name] = mesh;
		}
	}
}
void DxMeshManager::Release(std::wstring name)
{
	{
		Lock lock(lock_);
		mapMesh_.erase(name);
	}
}
bool DxMeshManager::IsDataExists(std::wstring name)
{
	bool res = false;
	{
		Lock lock(lock_);
		res = mapMeshData_.find(name) != mapMeshData_.end();
	}
	return res;
}
gstd::ref_count_ptr<DxMesh> DxMeshManager::CreateFromFileInLoadThread(std::wstring path, int type)
{
	gstd::ref_count_ptr<DxMesh> res;
	{
		Lock lock(lock_);
		bool bExist = mapMesh_.find(path) != mapMesh_.end();
		if (bExist) {
			res = mapMesh_[path];
		} else {
			if (type == MESH_ELFREINA)
				res = new ElfreinaMesh();
			else if (type == MESH_METASEQUOIA)
				res = new MetasequoiaMesh();
			if (!IsDataExists(path)) {
				ref_count_ptr<DxMeshData> data = NULL;
				if (type == MESH_ELFREINA)
					data = new ElfreinaMeshData();
				else if (type == MESH_METASEQUOIA)
					data = new MetasequoiaMeshData();
				mapMeshData_[path] = data;
				data->manager_ = this;
				data->name_ = path;
				data->bLoad_ = false;

				ref_count_ptr<FileManager::LoadObject> source = res;
				ref_count_ptr<FileManager::LoadThreadEvent> event = new FileManager::LoadThreadEvent(this, path, res);
				FileManager::GetBase()->AddLoadThreadEvent(event);
			}

			res->data_ = mapMeshData_[path];
		}
	}
	return res;
}
void DxMeshManager::CallFromLoadThread(ref_count_ptr<FileManager::LoadThreadEvent> event)
{
	std::wstring path = event->GetPath();
	{
		Lock lock(lock_);
		ref_count_ptr<DxMesh> mesh = ref_count_ptr<DxMesh>::DownCast(event->GetSource());
		if (mesh == NULL)
			return;

		ref_count_ptr<DxMeshData> data = mesh->data_;
		if (data->bLoad_)
			return;

		bool res = false;
		ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
		if (reader != NULL && reader->Open()) {
			res = data->CreateFromFileReader(reader);
		}
		if (res) {
			Logger::WriteTop(StringUtility::Format(L"メッシュを読み込みました[%s]", path.c_str()));
		} else {
			Logger::WriteTop(StringUtility::Format(L"メッシュを読み込み失敗[%s]", path.c_str()));
		}
		data->bLoad_ = true;
	}
}

//DxMeshInfoPanel
DxMeshInfoPanel::DxMeshInfoPanel()
{
	timeUpdateInterval_ = 500;
}
DxMeshInfoPanel::~DxMeshInfoPanel()
{
	Stop();
	Join(1000);
}
bool DxMeshInfoPanel::_AddedLogger(HWND hTab)
{
	Create(hTab);

	gstd::WListView::Style styleListView;
	styleListView.SetStyle(WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | LVS_NOSORTHEADER);
	styleListView.SetStyleEx(WS_EX_CLIENTEDGE);
	styleListView.SetListViewStyleEx(LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
	wndListView_.Create(hWnd_, styleListView);

	wndListView_.AddColumn(64, ROW_ADDRESS, L"Address");
	wndListView_.AddColumn(96, ROW_NAME, L"Name");
	wndListView_.AddColumn(48, ROW_FULLNAME, L"FullName");
	wndListView_.AddColumn(32, ROW_COUNT_REFFRENCE, L"Ref");

	Start();

	return true;
}
void DxMeshInfoPanel::LocateParts()
{
	int wx = GetClientX();
	int wy = GetClientY();
	int wWidth = GetClientWidth();
	int wHeight = GetClientHeight();

	wndListView_.SetBounds(wx, wy, wWidth, wHeight);
}
void DxMeshInfoPanel::_Run()
{
	while (GetStatus() == RUN) {
		DxMeshManager* manager = DxMeshManager::GetBase();
		if (manager != NULL)
			Update(manager);
		Sleep(timeUpdateInterval_);
	}
}
void DxMeshInfoPanel::Update(DxMeshManager* manager)
{
	if (!IsWindowVisible())
		return;
	std::set<std::wstring> setKey;
	std::map<std::wstring, gstd::ref_count_ptr<DxMeshData>>& mapData = manager->mapMeshData_;
	std::map<std::wstring, gstd::ref_count_ptr<DxMeshData>>::iterator itrMap;
	{
		Lock lock(manager->GetLock());
		for (itrMap = mapData.begin(); itrMap != mapData.end(); itrMap++) {
			std::wstring name = itrMap->first;
			DxMeshData* data = (itrMap->second).GetPointer();

			void* address = data;
			std::wstring key = StringUtility::Format(L"%p", address);
			int index = wndListView_.GetIndexInColumn(key, ROW_ADDRESS);
			if (index == -1) {
				index = wndListView_.GetRowCount();
				wndListView_.SetText(index, ROW_ADDRESS, key);
			}

			int countRef = (itrMap->second).GetReferenceCount();

			wndListView_.SetText(index, ROW_NAME, PathProperty::GetFileName(name));
			wndListView_.SetText(index, ROW_FULLNAME, name);
			wndListView_.SetText(index, ROW_COUNT_REFFRENCE, StringUtility::Format(L"%d", countRef));

			setKey.insert(key);
		}
	}

	for (int iRow = 0; iRow < wndListView_.GetRowCount();) {
		std::wstring key = wndListView_.GetText(iRow, ROW_ADDRESS);
		if (setKey.find(key) != setKey.end())
			iRow++;
		else
			wndListView_.DeleteRow(iRow);
	}
}
