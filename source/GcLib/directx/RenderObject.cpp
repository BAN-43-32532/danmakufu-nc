#include "RenderObject.hpp"
import std;

#include "DirectGraphics.hpp"
#include "Shader.hpp"

using namespace gstd;
using namespace directx;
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
    engine::runtime::RenderHost host{graph->session,cam};
    draw_stream(*this,graph->session,texture_[0].GetPointer(),
        host.expand(buffer_,*this,{static_cast<engine::session::Primitive>(typePrimitive_),list_,item_quads}));
}
void RenderObjectLX::Render(){
    auto& device=DirectGraphics::GetBase()->session;
    device.world=_CreateWorldTransformMaxtrix();
    draw_stream(*this,device,texture_[0].GetPointer(),
        buffer_.stream(static_cast<engine::session::Primitive>(typePrimitive_),buffer_.vertices()));
}
void RenderObjectNX::Render(){
    auto& device=DirectGraphics::GetBase()->session;
    auto camera=DirectGraphics::GetBase()->GetCamera2D();
    auto view=camera->GetMatrix();
    engine::runtime::RenderHost host{device,camera->IsEnable()?&view:nullptr};
    host.normal(*this,bCoordinate2D_,[&]{
        draw_stream(*this,device,texture_[0].GetPointer(),
            buffer_.stream(static_cast<engine::session::Primitive>(typePrimitive_),buffer_.vertices()));
    });
}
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


DxMeshManager* DxMeshManager::thisBase_ = nullptr;
DxMeshManager* DxMeshManager::GetBase(){return thisBase_;}
DxMeshManager::~DxMeshManager(){if(thisBase_==this)thisBase_=nullptr;}
bool DxMeshManager::Initialize(){thisBase_=this;return true;}

DxMesh::DxMesh(bool skinned):skinned_(skinned){}
void DxMesh::SetPosition(woo::Vec3 pos){position_=pos;}
void DxMesh::SetAngle(woo::Vec3 angle){angle_=angle;}
void DxMesh::SetScale(woo::Vec3 scale){scale_=scale;}
void DxMesh::SetColor(D3DCOLOR c){color=c;}
void DxMesh::SetCoordinate2D(bool enabled){screen=enabled;}
bool DxMesh::IsCoordinate2D() const{return screen;}
void DxMesh::SetShader(ref_count_ptr<Shader> shader){shader_=std::move(shader);}
std::wstring DxMesh::GetPath(){return asset?path_:L"";}
woo::Mat4 DxMesh::GetAnimationMatrix(std::wstring const& animation,double time,std::wstring const& name){
    return bone({animation,time},name);
}
bool DxMesh::CreateFromFile(std::wstring path){
    auto* manager=DxMeshManager::GetBase();
    if(path.empty()||!manager||!FileManager::GetBase())return false;
    auto key=PathProperty::GetUnique(path);
    auto result=manager->acquire(key,[&]() -> engine::runtime::MeshResult {
        auto reader=FileManager::GetBase()->GetFileReader(key);
        auto invalid=std::unexpected(engine::mesh::ParseError{0,L"Cannot read mesh"});
        if(reader==NULL||!reader->Open()||reader->GetFileSize()<=0)return invalid;
        std::vector<std::byte> bytes(static_cast<size_t>(reader->GetFileSize()));
        if(reader->Read(bytes.data(),bytes.size())!=bytes.size())return invalid;
        using engine::runtime::MeshKind;
        auto parsed=engine::runtime::parse_mesh({bytes,PathProperty::GetFileDirectory(key),skinned_?MeshKind::skinned:MeshKind::plain},
            [](std::wstring const& file)->engine::runtime::TextureRef{
                auto t=TextureManager::GetBase()->CreateFromFile(file);
                return t!=NULL?t->SharedData():nullptr;
            });
        if(parsed)Logger::WriteTop(std::wstring(skinned_?L"ElfreinaMesh":L"MetasequoiaMesh")+L": Mesh loaded. ["+PathProperty::ReduceModuleDirectory(key)+L"]");
        return parsed;
    });
    if(!result){
        Logger::WriteError(StringUtility::Format(L"DxMesh: Failed to load mesh [%s] %s [Line=%d]",PathProperty::ReduceModuleDirectory(key).c_str(),result.error().message.c_str(),result.error().line));
        return false;
    }
    asset=*result;
    path_=std::move(key);
    return true;
}
void DxMesh::Render(std::wstring const& animation,int time){
    auto* graph=DirectGraphics::GetBase();
    if(!graph||!asset)return;
    auto camera=graph->GetCamera2D();
    auto view=camera->GetMatrix();
    auto shader=skinned_?ShaderManager::GetBase()->GetDefaultSkinnedMeshShader():shader_;
    draw({{graph->session,camera->IsEnable()?&view:nullptr},{animation,static_cast<double>(time)},shader.GetPointer()},
        [&](engine::session::VertexStream v,TextureData const* texture){
            if(shader!=NULL)shader->Begin();
            graph->session.draw_data(int(v.primitive),v.count,v.vertices,v.indices,texture,v.format,v.sprite);
            if(shader!=NULL)shader->End();
        });
}
