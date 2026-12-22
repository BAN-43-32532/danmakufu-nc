#include "DxScript.hpp"
import std;
#include "../gstd/Order.hpp"
#include "../gstd/BatchContext.hpp"
#include "DirectGraphics.hpp"
#include "DirectInput.hpp"
#include "DxUtility.hpp"

import dnc.engine.unicode;
using namespace gstd;
using namespace directx;

/**********************************************************
//DxScriptObjectBase
**********************************************************/
DxScriptObjectBase::DxScriptObjectBase() = default;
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
    return manager_ ? priority_index(manager_->GetRenderBucketCapacity()) : 0;
}

/**********************************************************
//DxScriptRenderObject
**********************************************************/
DxScriptRenderObject* DxScriptObjectBase::RenderPart(){return render_part_?static_cast<DxScriptRenderObject*>(this):nullptr;}
DxScriptRenderObject::DxScriptRenderObject()
{
	render_part_=true;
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
bool DxScriptPrimitiveObject2D::IsValidVertexIndex(int index){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); return edit.valid(index);
}
void DxScriptPrimitiveObject2D::SetColor(int r, int g, int b){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.tint({r,g,b});
}
void DxScriptPrimitiveObject2D::SetAlpha(int alpha){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.alpha(alpha);
}
void DxScriptPrimitiveObject2D::SetVertexPosition(int index, float x, float y, float z){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.position(index,{x,y,z});
}
void DxScriptPrimitiveObject2D::SetVertexUV(int index, float u, float v){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.uv(index,{u,v});
}
void DxScriptPrimitiveObject2D::SetVertexAlpha(int index, int alpha){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.alpha(alpha,index);
}
void DxScriptPrimitiveObject2D::SetVertexColor(int index, int r, int g, int b){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.tint({r,g,b},index);
}
void DxScriptPrimitiveObject2D::SetPermitCamera(bool bPermit)
{
	RenderObjectTLX* obj = GetObjectPointer();
	obj->SetPermitCamera(bPermit);
}
woo::Vec3 DxScriptPrimitiveObject2D::GetVertexPosition(int index){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); return edit.position(index);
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
				woo::Mat4 mat = mesh->bone({nameAnime,static_cast<double>(frameAnime)}, nameRelativeBone_);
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
bool DxScriptPrimitiveObject3D::IsValidVertexIndex(int index){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); return edit.valid(index);
}
void DxScriptPrimitiveObject3D::SetColor(int r, int g, int b){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.tint({r,g,b});
}
void DxScriptPrimitiveObject3D::SetAlpha(int alpha){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.alpha(alpha);
}
void DxScriptPrimitiveObject3D::SetVertexPosition(int index, float x, float y, float z){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.position(index,{x,y,z});
}
void DxScriptPrimitiveObject3D::SetVertexUV(int index, float u, float v){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.uv(index,{u,v});
}
void DxScriptPrimitiveObject3D::SetVertexAlpha(int index, int alpha){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.alpha(alpha,index);
}
void DxScriptPrimitiveObject3D::SetVertexColor(int index, int r, int g, int b){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); edit.tint({r,g,b},index);
}
woo::Vec3 DxScriptPrimitiveObject3D::GetVertexPosition(int index){
 auto edit=engine::script::edit_vertices(*GetObjectPointer()); return edit.position(index);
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
				woo::Mat4 matAnime = mesh->bone({nameAnime,static_cast<double>(frameAnime)}, nameRelativeBone_);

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

}

void DxScriptMeshObject::Render()
{
	if (mesh_ == NULL)
		return;
	DirectGraphics* graphics = DirectGraphics::GetBase();
	bool bEnvFogEnable = graphics->IsFogEnable();
	SetRenderState();
	auto camera=graphics->GetCamera2D();
    auto view=camera->GetMatrix();
    auto shader=mesh_->skinned_?mesh_->skin_:mesh_->shader_;
    mesh_->draw({{graphics->session,camera->IsEnable()?&view:nullptr},{anime_,static_cast<double>(time_)},shader.GetPointer()},
        [&](engine::session::VertexStream v,TextureData const* texture){
            if(shader!=NULL)shader->Begin();
            graphics->session.draw_data(int(v.primitive),v.count,v.vertices,v.indices,texture,v.format,v.sprite);
            if(shader!=NULL)shader->End();
        });

	//フォグの状態をリセット
	if (bEnvFogEnable)
		graphics->SetFogEnable(true);
}
void DxScriptMeshObject::SetRenderState()
{
	DirectGraphics* graphics = DirectGraphics::GetBase();
	bool bEnvFogEnable = graphics->IsFogEnable();

	_UpdateMeshState();
	mesh_->screen=bCoordinate2D_;

	graphics->SetLightingEnable(true);
	graphics->SetZWriteEnalbe(bZWrite_);
	graphics->SetZBufferEnable(bZTest_);
	if (bEnvFogEnable)
		graphics->SetFogEnable(bFogEnable_);
	graphics->SetBlendMode(typeBlend_);
	graphics->SetCullingMode(modeCulling_);
}
void DxScriptMeshObject::SetColor(int r, int g, int b){
 color_=engine::session::set_color_b(engine::session::set_color_g(engine::session::set_color_r(color_,r),g),b);
}
void DxScriptMeshObject::SetAlpha(int alpha){color_=engine::session::set_color_a(color_,alpha);}
void DxScriptMeshObject::_UpdateMeshState(){update_mesh(*this);}
void DxScriptMeshObject::SetShader(gstd::ref_count_ptr<Shader> shader)
{
	if (mesh_ == NULL)
		return;
	mesh_->shader_=std::move(shader);
}

/**********************************************************
//DxScriptTextObject
**********************************************************/
DxScriptTextObject::DxScriptTextObject()
{
	typeObject_ = DxScript::OBJ_TEXT;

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
	if(!objRender_.GetPointer()){if(bEnableFog)graphics->SetFogEnable(true);return;}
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
  update_text(session.atlas.epoch(), session.raster_scale());
}

std::vector<int> DxScriptTextObject::GetTextCountCU()
{
	_UpdateRenderer();
	if(textInfo_==NULL)return {};
	int lineCount = textInfo_->GetLineCount();
	std::vector<int> listCount;
	for (int iLine = 0; iLine < lineCount; iLine++) {
		gstd::ref_count_ptr<DxTextLine> textLine = textInfo_->GetTextLine(iLine);
		int count = textLine->GetTextCodeCount();
		listCount.push_back(count);
	}
	return listCount;
}
void DxScriptTextObject::SetAlpha(int alpha){SetVertexColor(engine::session::set_color_a(text_.GetVertexColor(),alpha));}
void DxScriptTextObject::SetColor(int r,int g,int b){tint({r,g,b});}
int DxScriptTextObject::GetTotalWidth()
{
	_UpdateRenderer();
	int res = textInfo_==NULL ? 0 : textInfo_->GetTotalWidth();
	return res;
}
int DxScriptTextObject::GetTotalHeight()
{
	_UpdateRenderer();
	int res = textInfo_==NULL ? 0 : textInfo_->GetTotalHeight();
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
DxSoundObject::~DxSoundObject(){stop_binding();}
bool DxSoundObject::Load(std::wstring path){
 return load(std::move(path),[](std::wstring key){return DirectSoundManager::GetBase()->GetPlayer(std::move(key));});
}
void DxSoundObject::Play(){if(!play())return;}
DxTextFileObject::DxTextFileObject(){typeObject_=DxScript::OBJ_FILE_TEXT;}
DxBinaryFileObject::DxBinaryFileObject(){typeObject_=DxScript::OBJ_FILE_BINARY;}

DxScriptObjectManager::DxScriptObjectManager(){
    expanded=[](int old,int next){
        Logger::WriteTop(StringUtility::Format(L"DxScriptObjectManager: Object pool expansion. [%d->%d]",old,next));
    };
}
DxScriptObjectManager::~DxScriptObjectManager()
{
  for (auto* obj : shells_) if (obj) obj->manager_ = nullptr;
}
void DxScriptObjectManager::SetMaxObject(int max){set_limit(max);}
void DxScriptObjectManager::SetRenderBucketCapacity(int capacity){if(capacity>0)buckets_.resize(capacity);}
void DxScriptObjectManager::EnsureSpace(){ensure_space();}
int DxScriptObjectManager::AddSprite(_int64 owner){
    return add_sprite(owner,DirectGraphics::MODE_BLEND_ALPHA,D3DPT_TRIANGLESTRIP,[this](unsigned id){
        if(id<shells_.size()&&shells_[id]){shells_[id]->manager_=nullptr;shells_[id]=nullptr;}
    });
}
int DxScriptObjectManager::AddObject(Entry obj, bool active){
    return insert_object(obj,active,[this](Entry const& e,int id){_SetObjectID(e.GetPointer(),id);});
}
void DxScriptObjectManager::AddObject(int id,Entry obj,bool active)
{
    if(!world_.capacity())grow(limit_);
    if(unsigned(id)>=world_.capacity())return;
    properties_.release(Props(id));
    if(Sprite(id))sprites_.erase(Index(id));
    if(Shot(id))ReleaseShot(id);else if(Item(id))ReleaseItem(Index(id));
    if(world_.assign(id))++totalObjectCreateCount_;
    legacy_[id]=obj;
    _SetObjectID(obj.GetPointer(),id);
    if(active){obj->bActive_=true;world_.activate(id,obj->requiresTick_);}
}
void DxScriptObjectManager::ActivateObject(int id,bool active){
    activate_object(id,active);
}
std::vector<int> DxScriptObjectManager::GetValidObjectIdentifier(){return valid_ids();}
DxScriptObjectBase* DxScriptObjectManager::GetObjectPointer(int id)
{
    return world_.kind(id)==engine::world::Kind::legacy?legacy_[id].GetPointer():nullptr;
}
void DxScriptObjectManager::DeleteObject(int id)
{
    if(!Exists(id))return;
    woo::Order::mark(woo::Order::erase,id);
    erase_object(id,[&](engine::world::Slot slot,Entry& obj){
      if(Shot(id))ReleaseShot(id);
      else if(Item(id))ReleaseItem(slot.row);
      else if(obj!=NULL&&obj->GetObjectType()==DxScript::OBJ_SOUND){
        auto player=static_cast<DxSoundObject*>(obj.GetPointer())->GetPlayer();
        cancel(player);
        if(player)player->Delete();
      }
    });
}
void DxScriptObjectManager::ClearObject()
{
    for(auto* obj:shells_)if(obj)obj->manager_=nullptr;
    shells_.clear();
    for(unsigned id=0;id<world_.capacity();++id)if(Shot(id))ReleaseShot(id);else if(Item(id))ReleaseItem(Index(id));
    mapReservedSound_.clear();
    for (auto& obj : legacy_) {
        if (obj == NULL || obj->GetObjectType() != DxScript::OBJ_SOUND) continue;
        auto player = static_cast<DxSoundObject*>(obj.GetPointer())->GetPlayer();
        if (player != NULL) player->Delete();
    }
    CompactBodies(true);
    reset_table();
}
gstd::ref_count_ptr<Shader> DxScriptObjectManager::GetShader(int index){return buckets_.shader_at(index);}
void DxScriptObjectManager::DeleteObjectByScriptID(_int64 idScript){
    if(idScript!=ScriptClientBase::ID_SCRIPT_FREE)
        delete_by_script_id(idScript,[](Entry& obj){return obj->GetScriptID();},[this](unsigned id){DeleteObject(id);});
}
void DxScriptObjectManager::WorkActive()
{
 bool const trace=woo::Order::active()!=nullptr;
 work_active(trace,[&](unsigned id,engine::world::Handle ticket,engine::world::Kind kind,Entry& obj){
   using K=engine::world::Kind;
   if(trace){
     if(Body(id))woo::Order::active()->body(id,ticket.generation,BodyAxis(id,false),BodyAxis(id,true));
     int code=kind==K::sprite?DxScript::OBJ_SPRITE_2D:kind==K::shot?shot_type(id):kind==K::item?item_code:obj->GetObjectType();
     woo::Order::mark(woo::Order::work,id,code);
   }
   if(kind==K::shot)TickShot(id);
   else if(kind==K::item)TickItem(id);
   else if(obj!=NULL)obj->Work();
 });
}
void DxScriptObjectManager::WorkObject()
{
 compact([](Entry& obj){if(obj==NULL)return false;obj=NULL;return true;});
 CompactBodies();
 WorkActive();

    if(!flush_sounds())Logger::WriteWarn(L"Sound reservation could not be started.");
}
void DxScriptObjectManager::RenderObject()
{
	PrepareRenderObject();

	DirectGraphics* graphics = DirectGraphics::GetBase();
	graphics->SetVertexFog(buckets_.fog_enabled_, buckets_.fog_color_, buckets_.fog_start_, buckets_.fog_end_);

    draw_passes([&](int priority){DrawBucket(graphics,priority);});
}
void DxScriptObjectManager::PrepareRenderObject() {
    auto invalid=prepare_render();
    if(invalid)return gstd::RuntimeFailure::report(StringUtility::Format(L"Render priority out of range [0,1]: %.9g",*invalid));
    if(auto* profile=woo::Profile::get())
        for(auto const& bucket:buckets_.buckets())profile->sorted+=bucket.size();
}
void DxScriptObjectManager::DrawSprite(DirectGraphics* graphics,int id){
    auto view=Row(id);
    auto row=view.row;
    int type=sprites_.primitive[row];
    int count=engine::session::primitive_count(static_cast<engine::session::Primitive>(type),view.GetVertexCount());
    if(type<D3DPT_POINTLIST||type>D3DPT_TRIANGLEFAN)return;
    auto* camera=graphics->GetCamera2D().GetPointer();
    auto fog=graphics->IsFogEnable();
    if(fog)graphics->SetFogEnable(false);
    graphics->SetLightingEnable(false);
    graphics->SetZWriteEnalbe(false);
    graphics->SetZBufferEnable(false);
    graphics->SetBlendMode(sprites_.blend[row]);
    graphics->SetCullingMode(D3DCULL_NONE);
    woo::Mat4 cam;
    auto permit=camera->IsEnable()&&sprites_.camera[row];
    if(permit)cam=camera->GetMatrix();
    engine::session::VertexStorage<VERTEX_TLX> scratch;
    engine::session::Transform3D pose{sprites_.position[row],sprites_.angle[row],sprites_.scale[row]};
    auto src=engine::session::Primitive2DBuffer::expand(view.vertices(),scratch,pose,permit?&cam:nullptr);
    auto* shader=sprites_.shader[row].GetPointer();
    if(shader)shader->Begin();
    graphics->session.draw_data(type, count, src.data(), {}, sprites_.texture[row].get(), 0, !shader);
    if(shader)shader->End();
    if(fog)graphics->SetFogEnable(true);
}
void DxScriptObjectManager::DrawBucket(DirectGraphics* graphics,int index,bool* cleared){
    if(unsigned(index)>=buckets_.size())return;
    graphics->session.break_sprites();
    draw_bucket(index,[&](unsigned id,engine::world::Kind kind,Entry& obj){
        if(kind==engine::world::Kind::sprite){DrawSprite(graphics,id);return;}
        graphics->session.break_sprites();
        if(obj==NULL)return;
        if(cleared&&!*cleared)if(auto* m=dynamic_cast<DxScriptMeshObject*>(obj.GetPointer())){
            auto mesh=m->GetMesh();
            if(mesh!=NULL&&mesh->screen){graphics->clear_depth();*cleared=true;}
        }
        obj->Render();
    });
    graphics->session.break_sprites();
}
void DxScriptObjectManager::ClearRenderObject(){buckets_.clear_buckets();}
void DxScriptObjectManager::SetShader(gstd::ref_count_ptr<Shader> shader,double min,double max){
    buckets_.set_shader_range(shader,min,max);
}
void DxScriptObjectManager::ResetShader(){buckets_.reset_all_shaders();}
void DxScriptObjectManager::ResetShader(double min,double max){buckets_.reset_shader_range(min,max);}
void DxScriptObjectManager::ReserveSound(std::shared_ptr<SoundPlayer> player, SoundPlayer::PlayStyle& style)
{
    reserve(player,style);
}
void DxScriptObjectManager::DeleteReservedSound(std::shared_ptr<SoundPlayer> player){cancel(player);}
void DxScriptObjectManager::SetFogParam(bool bEnable, D3DCOLOR fogColor, float start, float end)
{
    buckets_.set_fog(bEnable,fogColor,start,end);
}

/**********************************************************
//DxScript
**********************************************************/
namespace {
constexpr auto dxFunctions=DxScript::functions();
constexpr auto dxConstants=engine::script::dx_constants;
static_assert(dxFunctions.size() == 222);
static_assert(dxConstants.size() == 175);
}  // namespace

namespace directx {
std::span<gstd::function const> dx_functions(){return dxFunctions;}
template<class T> T* dx_cast(DxPorts const&,DxScriptObjectBase* obj){return dynamic_cast<T*>(obj);}
template<class T> T* dx_create(DxPorts const&){return new T();}
template<class T> auto dx_pointer(DxPorts const&,T const& ref)->decltype(ref.GetPointer()){return ref.GetPointer();}
DxPorts::TextureRef dx_texture(DxPorts const&,std::shared_ptr<TextureData> data){if(data)return new Texture(std::move(data));return new Texture();}
DxPorts::ShaderRef dx_shader(DxPorts const&){return new Shader();}
DxPorts::MeshRef dx_mesh(DxPorts const&,bool elem){return new DxMesh(elem);}
bool dx_directory(DxPorts const&,std::wstring const& dir){return File(dir).CreateDirectory();}
int dx_text_width(DxPorts const&,std::wstring& text){return StringUtility::CountAsciiSizeCharacter(text);}

}
DxScript::DxScript()
{
 ports.graphics=DirectGraphics::GetBase();
 ports.input=DirectInput::GetBase();
 ports.keys=dynamic_cast<VirtualKeyManager*>(ports.input);
 ports.sounds=DirectSoundManager::GetBase();
 ports.textures=TextureManager::GetBase();
 ports.fonts=DxTextRenderer::GetBase();
 ports.shaders=ShaderManager::GetBase();
 if(ports.graphics){
  ports.services.graphics=&ports.graphics->session;
  ports.services.camera=ports.graphics->GetCamera().GetPointer();
  ports.services.camera2d=ports.graphics->GetCamera2D().GetPointer();
 }
 if(ports.textures)ports.services.textures=&ports.textures->catalog;
 if(ports.sounds)ports.services.sounds=ports.sounds->catalog();
 if(ports.input)ports.services.input=ports.input->impl_.get();
	_AddFunction<dxFunctions>();
	_AddFunction<dxConstants>();
	objManager_ = new DxScriptObjectManager();
}
DxScript::~DxScript()
{
	clear_resources();
}
int DxScript::AddObject(gstd::ref_count_ptr<DxScriptObjectBase>::unsync obj, bool bActivate)
{
	obj->idScript_ = idScript_;
	return objManager_->AddObject(obj, bActivate);
}
namespace directx {
template DxBinaryFileObject* dx_cast<DxBinaryFileObject>(DxPorts const&,DxScriptObjectBase*);
template DxFileObject* dx_cast<DxFileObject>(DxPorts const&,DxScriptObjectBase*);
template DxScriptMeshObject* dx_cast<DxScriptMeshObject>(DxPorts const&,DxScriptObjectBase*);
template DxScriptObjectBase* dx_cast<DxScriptObjectBase>(DxPorts const&,DxScriptObjectBase*);
template DxScriptPrimitiveObject2D* dx_cast<DxScriptPrimitiveObject2D>(DxPorts const&,DxScriptObjectBase*);
template DxScriptRenderObject* dx_cast<DxScriptRenderObject>(DxPorts const&,DxScriptObjectBase*);
template DxScriptSpriteListObject2D* dx_cast<DxScriptSpriteListObject2D>(DxPorts const&,DxScriptObjectBase*);
template DxScriptSpriteObject3D* dx_cast<DxScriptSpriteObject3D>(DxPorts const&,DxScriptObjectBase*);
template DxScriptTextObject* dx_cast<DxScriptTextObject>(DxPorts const&,DxScriptObjectBase*);
template DxScriptTrajectoryObject3D* dx_cast<DxScriptTrajectoryObject3D>(DxPorts const&,DxScriptObjectBase*);
template DxSoundObject* dx_cast<DxSoundObject>(DxPorts const&,DxScriptObjectBase*);
template DxTextFileObject* dx_cast<DxTextFileObject>(DxPorts const&,DxScriptObjectBase*);
template DxBinaryFileObject* dx_create<DxBinaryFileObject>(DxPorts const&);
template DxScriptMeshObject* dx_create<DxScriptMeshObject>(DxPorts const&);
template DxScriptPrimitiveObject2D* dx_create<DxScriptPrimitiveObject2D>(DxPorts const&);
template DxScriptPrimitiveObject3D* dx_create<DxScriptPrimitiveObject3D>(DxPorts const&);
template DxScriptShaderObject* dx_create<DxScriptShaderObject>(DxPorts const&);
template DxScriptSpriteListObject2D* dx_create<DxScriptSpriteListObject2D>(DxPorts const&);
template DxScriptSpriteObject3D* dx_create<DxScriptSpriteObject3D>(DxPorts const&);
template DxScriptTextObject* dx_create<DxScriptTextObject>(DxPorts const&);
template DxScriptTrajectoryObject3D* dx_create<DxScriptTrajectoryObject3D>(DxPorts const&);
template DxSoundObject* dx_create<DxSoundObject>(DxPorts const&);
template DxTextFileObject* dx_create<DxTextFileObject>(DxPorts const&);
}
