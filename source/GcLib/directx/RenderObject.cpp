#include "RenderObject.hpp"
import std;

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
    auto* obj = obj_.GetPointer();
    if (!obj) return;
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
    auto* graph=DirectGraphics::GetBase();
    queue_.render([&](bool write){graph->SetZBufferEnable(true);graph->SetZWriteEnalbe(write);},
      [](auto& b){b->CalculateZValue();},[](auto& b){return b->GetZValue();},[](auto& b){b->Render();});
}
void RenderManager::AddBlock(gstd::ref_count_ptr<RenderBlock> block)
{
    if(block!=NULL)queue_.add(block,block->IsTranslucent());
}
void RenderManager::AddBlock(gstd::ref_count_ptr<RenderBlocks> blocks)
{
    if(blocks!=NULL)for(auto& b:blocks->GetList())AddBlock(b);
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
RenderObject::RenderObject():typePrimitive_(D3DPT_TRIANGLELIST),posWeightCenter_(0,0,0),bCoordinate2D_(false){}
RenderObject::~RenderObject()=default;
int RenderObject::_GetPrimitiveCount(){
    return engine::session::primitive_count(static_cast<engine::session::Primitive>(typePrimitive_),
        vertexIndices_.empty()?GetVertexCount():int(vertexIndices_.size()));
}
woo::Mat4 RenderObject::_CreateWorldTransformMaxtrix(){
    if(!bCoordinate2D_)return calculate_world_matrix();
    auto* graph=DirectGraphics::GetBase();
    auto* camera=graph->GetCamera2D().GetPointer();
    if(!camera->IsEnable())return screen_matrix(graph->session,nullptr);
    auto mat=camera->GetMatrix();
    return screen_matrix(graph->session,&mat);
}
void RenderObject::_SetCoordinate2dDeviceMatrix(){
    if(bCoordinate2D_)coordinate_matrices(DirectGraphics::GetBase()->session);
}
void RenderObject::SetTexture(Texture* texture, int stage)
{
	if (stage < 0 || static_cast<std::size_t>(stage) >= texture_.size())
		return;
	if (texture == NULL)
		texture_[stage] = NULL;
	else
		texture_[stage] = new Texture(texture);
}
void RenderObject::SetTexture(ref_count_ptr<Texture> texture, int stage)
{
	if (stage < 0 || static_cast<std::size_t>(stage) >= texture_.size())
		return;
	if (texture == NULL)
		texture_[stage] = NULL;
	else
		texture_[stage] = texture;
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
namespace {
void draw_stream(RenderObject& object,GraphicsSession& session,Texture* texture,engine::session::VertexStream vertices){
    object.BeginShader();
    session.draw(int(vertices.primitive),vertices.count,vertices.vertices,vertices.indices,texture,vertices.format,vertices.sprite);
    object.EndShader();
}
}
void RenderObjectTLX::Render(){
    auto* graph=DirectGraphics::GetBase();
    auto* camera=graph->GetCamera2D().GetPointer();
    auto permit=camera->IsEnable()&&bPermitCamera_;
    woo::Mat4 view;
    if(permit)view=camera->GetMatrix();
    auto* cam=permit?&view:nullptr;
    auto data=list_?buffer_.expanded_list(*this,cam):buffer_.expand(*this,cam);
    draw_stream(*this,graph->session,texture_[0].GetPointer(),
        buffer_.stream(static_cast<engine::session::Primitive>(typePrimitive_),data,item_quads));
}
void RenderObjectLX::Render(){
    auto& device=DirectGraphics::GetBase()->session;
    device.world=_CreateWorldTransformMaxtrix();
    draw_stream(*this,device,texture_[0].GetPointer(),
        buffer_.stream(static_cast<engine::session::Primitive>(typePrimitive_),buffer_.vertices()));
}
void RenderObjectNX::Render(){
    auto& device=DirectGraphics::GetBase()->session;
    auto original_view=device.view,original_projection=device.projection;
    auto fog=device.fog.enabled;
    if(bCoordinate2D_){device.fog.enabled=false;_SetCoordinate2dDeviceMatrix();}
    device.world=_CreateWorldTransformMaxtrix();
    draw_stream(*this,device,texture_[0].GetPointer(),
        buffer_.stream(static_cast<engine::session::Primitive>(typePrimitive_),buffer_.vertices()));
    if(bCoordinate2D_){device.view=original_view;device.projection=original_projection;device.fog.enabled=fog;}
}

/**********************************************************
//RenderObjectBNX
**********************************************************/
RenderObjectBNX::RenderObjectBNX()
{
    constexpr D3DCOLORVALUE white{1,1,1,1};
    materialBNX_={white,white,white,white,0};
}
RenderObjectBNX::~RenderObjectBNX() {}

void RenderObjectBNX::InitializeVertexBuffer() {
  _CopyVertexBufferOnInitialize();
}
void RenderObjectBNX::Render()
{
    if(matrix_==NULL || !batch_.valid())return;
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
      auto diffuse=engine::session::lit_color(materialBNX_.Diffuse,device->light.Diffuse,color_);
      auto ambient=engine::session::lit_color(materialBNX_.Ambient,device->light.Ambient,color_);

			//ライト
			woo::Vec4 white(1.0f, 1.0f, 1.0f, 1.0f);
			shader->SetVector("lightDirection", white);
			shader->SetVector("lightDiffuse", white);
			woo::Vec4 diffuseVector{diffuse.r, diffuse.g, diffuse.b, diffuse.a};
			shader->SetVector("materialDiffuse", diffuseVector);
			woo::Vec4 ambientVector{ambient.r, ambient.g, ambient.b, ambient.a};
			shader->SetVector("materialAmbient", ambientVector);

			//フォグ
      shader->SetFloat("fogNear", device->fog.start);
      shader->SetFloat("fogFar", device->fog.end);

      //座標変換
      auto listMatrix=matrix_->palette(matWorld);
			shader->SetMatrixArray("mWorldMatrixArray", listMatrix);

			unsigned int numPass = shader->Begin();

      int count=batch_.indices.empty()?GetVertexCount():static_cast<int>(batch_.indices.size());
      device->draw(typePrimitive_, engine::session::primitive_count(static_cast<engine::session::Primitive>(typePrimitive_),count),
                   batch_.vertices.data(),batch_.indices,texture.GetPointer(),3);

      shader->End();
		} else {
			Logger::WriteError(StringUtility::Format(L"Shader error[%s]", "DEFAULT"));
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
void RenderObjectB2NX::_CopyVertexBufferOnInitialize() { data_.expand(batch_); }
void RenderObjectB2NX::CalculateWeightCenter() { posWeightCenter_=data_.center(); }
VERTEX_B2NX* RenderObjectB2NX::GetVertex(int i) { return data_.vertex(i); }
void RenderObjectB2NX::SetVertex(int i,VERTEX_B2NX& v) { data_.set(i,v); }
void RenderObjectB2NX::SetVertexPosition(int i,float x,float y,float z) { data_.position(i,{x,y,z}); }
void RenderObjectB2NX::SetVertexUV(int i,float u,float v) { data_.uv(i,{u,v}); }
void RenderObjectB2NX::SetVertexBlend(int i,int slot,BYTE bone,float rate) { data_.blend(i,{slot,bone,rate}); }
void RenderObjectB2NX::SetVertexNormal(int i,float x,float y,float z) { data_.normal(i,{x,y,z}); }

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
void RenderObjectB4NX::_CopyVertexBufferOnInitialize() { data_.expand(batch_); }
void RenderObjectB4NX::CalculateWeightCenter() { posWeightCenter_=data_.center(); }
VERTEX_B4NX* RenderObjectB4NX::GetVertex(int i) { return data_.vertex(i); }
void RenderObjectB4NX::SetVertex(int i,VERTEX_B4NX& v) { data_.set(i,v); }
void RenderObjectB4NX::SetVertexPosition(int i,float x,float y,float z) { data_.position(i,{x,y,z}); }
void RenderObjectB4NX::SetVertexUV(int i,float u,float v) { data_.uv(i,{u,v}); }
void RenderObjectB4NX::SetVertexBlend(int i,int slot,BYTE bone,float rate) { data_.blend(i,{slot,bone,rate}); }
void RenderObjectB4NX::SetVertexNormal(int i,float x,float y,float z) { data_.normal(i,{x,y,z}); }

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
Sprite2D::Sprite2D(){SetVertexCount(4);SetPrimitiveType(D3DPT_TRIANGLESTRIP);}
Sprite2D::~Sprite2D()=default;
void Sprite2D::Copy(Sprite2D* src){
    typePrimitive_=src->typePrimitive_;
    buffer_.set_vertex_count(src->GetVertexCount());
    std::ranges::copy(src->buffer_.vertices(),buffer_.vertices().begin());
    buffer_.indices=src->buffer_.indices;
    texture_=src->texture_;
    posWeightCenter_=src->posWeightCenter_;
    static_cast<engine::session::Transform3D&>(*this)=*src;
}
void Sprite2D::SetSourceRect(RECT_D& r){
    if(auto* t=texture_[0].GetPointer())buffer_.set_source_rect({r.left,r.top,r.right,r.bottom},{t->GetWidth(),t->GetHeight()});
}
void Sprite2D::SetDestinationRect(RECT_D& r){buffer_.set_dest_rect({r.left,r.top,r.right,r.bottom});}
void Sprite2D::SetDestinationCenter(){
    if(auto* t=texture_[0].GetPointer())buffer_.set_dest_center({t->GetWidth(),t->GetHeight()});
}
void Sprite2D::SetVertex(RECT_D& src,RECT_D& dest,D3DCOLOR color){
    SetSourceRect(src);SetDestinationRect(dest);SetColorRGB(color);SetAlpha(ColorAccess::GetColorA(color));
}
RECT_D Sprite2D::GetDestinationRect(){
    auto r=buffer_.dest_rect();return {r.left,r.top,r.right,r.bottom};
}
void SpriteList2D::AddVertex(){
    if(auto* t=texture_[0].GetPointer())buffer_.add_vertex({t->GetWidth(),t->GetHeight()},*this);
}
Sprite3D::Sprite3D() : bBillboard_(false) { SetVertexCount(4); SetPrimitiveType(D3DPT_TRIANGLESTRIP); }
Sprite3D::~Sprite3D()=default;
woo::Mat4 Sprite3D::_CreateWorldTransformMaxtrix(){
    return buffer_.world(*this,bBillboard_?&DirectGraphics::GetBase()->session.view:nullptr);
}
void Sprite3D::SetSourceRect(RECT_D& r){
    if(auto* t=texture_[0].GetPointer())buffer_.set_source_rect({r.left,r.top,r.right,r.bottom},{t->GetWidth(),t->GetHeight()});
}
void Sprite3D::SetDestinationRect(RECT_D& r){buffer_.set_dest_rect({r.left,r.top,r.right,r.bottom});}
void Sprite3D::SetVertex(RECT_D& src,RECT_D& dest,D3DCOLOR color){
    SetSourceRect(src);SetDestinationRect(dest);SetColorRGB(color);SetAlpha(ColorAccess::GetColorA(color));
}
void Sprite3D::SetSourceDestRect(RECT_D& src){
    SetSourceRect(src);buffer_.set_dest_rect(engine::session::centered({src.left,src.top,src.right,src.bottom}));
}
void Sprite3D::SetVertex(RECT_D& src,D3DCOLOR color){
    SetSourceDestRect(src);SetColorRGB(color);SetAlpha(ColorAccess::GetColorA(color));
}
void TrajectoryObject3D::Render(){
    auto* texture=texture_[0].GetPointer();
    trail_.generate(buffer_,texture?texture->GetWidth():1);
    RenderObjectLX::Render();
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
  if (path.empty()) return false;
	path = PathProperty::GetUnique(path);
	ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
	if (reader != NULL && CreateFromFileReader(reader)) return true;
	Logger::WriteError(L"DxMesh: Failed to load mesh [" + PathProperty::ReduceModuleDirectory(path) + L"]");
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
	FileManager::GetBase()->RemoveLoadThreadListener(this);
	this->Clear();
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
			Logger::WriteTop(StringUtility::Format(L"DxMeshManager: Mesh released. [%s]", PathProperty::ReduceModuleDirectory(name).c_str()));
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
				if (!FileManager::GetBase()->AddLoadThreadEvent(event)) {
				    mapMeshData_.erase(path);
				    Logger::WriteWarn(L"Mesh loader unavailable: " + PathProperty::ReduceModuleDirectory(path));
				    return {};
				}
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
			Logger::WriteTop(StringUtility::Format(L"DxMeshManager(LT): Mesh loaded. [%s]", PathProperty::ReduceModuleDirectory(path).c_str()));
		} else {
			Logger::WriteError(StringUtility::Format(L"DxMeshManager(LT): Failed to load mesh \"%s\"", PathProperty::ReduceModuleDirectory(path).c_str()));
		}
		data->bLoad_ = true;
	}
}
