#ifndef __DIRECTX_DXSCRIPT__
#define __DIRECTX_DXSCRIPT__

#include "DirectSound.hpp"
#include "DxConstant.hpp"
#include "DxText.hpp"
#include "RenderObject.hpp"
#include "Texture.hpp"
import dnc.engine.world;
import dnc.engine.script.dx_bindings;
import dnc.engine.script.dx_objects;
import dnc.engine.runtime.host;
import dnc.engine.scene;
import dnc.engine.script.file;

class StgMoveObject;
namespace directx {
class DxScriptPrimitiveObject;

class DxScript;
struct DxPorts;
std::span<gstd::function const> dx_functions();
class DxScriptObjectManager;
class DxScriptObjectBase;
class DxScriptRenderObject;
/**********************************************************
//DxScriptObjectBase
**********************************************************/
class DxScriptObjectBase : public engine::script::DxObjectState {
	friend DxScript; friend engine::script::DxBindings<DxScript,DxPorts>;
	friend DxScriptObjectManager;

public:
	DxScriptObjectBase();
	virtual ~DxScriptObjectBase();
	void SetObjectManager(DxScriptObjectManager* manager) { manager_ = manager; }
	virtual void Initialize() {}
	virtual void Work() {}
	virtual void Render() = 0;
	virtual void SetRenderState() = 0;

	DxScriptRenderObject* RenderPart();
    StgMoveObject* MovePart() const noexcept { return move_part_; }
    DxScriptPrimitiveObject* PrimPart() noexcept;
	int GetRenderPriorityI();

	void SetRenderPriorityI(int pri);

protected:
	DxScriptObjectManager* manager_{};
	StgMoveObject* move_part_{};
};

/**********************************************************
//DxScriptRenderObject
**********************************************************/
class DxScriptRenderObject : public DxScriptObjectBase, public engine::script::DxRenderState {
	friend DxScript; friend engine::script::DxBindings<DxScript,DxPorts>;

public:
	DxScriptRenderObject();
 double RawZ() const {return position_.z;}
	virtual void SetX(double x) { position_.x = x; }
	virtual void SetY(double y) { position_.y = y; }
	virtual void SetZ(double z) { position_.z = z; }
	virtual void SetAngleX(double x) { angle_.x = x; }
	virtual void SetAngleY(double y) { angle_.y = y; }
	virtual void SetAngleZ(double z) { angle_.z = z; }
	virtual void SetScaleX(double x) { scale_.x = x; }
	virtual void SetScaleY(double y) { scale_.y = y; }
	virtual void SetScaleZ(double z) { scale_.z = z; }
	virtual void SetColor(int r, int g, int b) = 0;
	virtual void SetAlpha(int alpha) = 0;

	virtual woo::Vec3 GetPosition() { return position_; }
	virtual gstd::ref_count_ptr<Shader> GetShader() { return NULL; }
	virtual void SetShader(gstd::ref_count_ptr<Shader> shader) {}
	virtual void Render() {}
	virtual void SetRenderState() {}

};

/**********************************************************
//DxScriptShaderObject
**********************************************************/
class DxScriptShaderObject : public DxScriptRenderObject, public engine::script::DxShaderState<gstd::ref_count_ptr<Shader>> {
public:
	DxScriptShaderObject();
	virtual gstd::ref_count_ptr<Shader> GetShader() { return shader_; }
	virtual void SetShader(gstd::ref_count_ptr<Shader> shader) { shader_ = shader; }

	virtual void SetColor(int r, int g, int b) {}
	virtual void SetAlpha(int alpha) {}

};

/**********************************************************
//DxScriptPrimitiveObject
**********************************************************/
class DxScriptPrimitiveObject : public DxScriptRenderObject {
	friend DxScript; friend engine::script::DxBindings<DxScript,DxPorts>;

public:
	DxScriptPrimitiveObject();
	void SetPrimitiveType(D3DPRIMITIVETYPE type);
	void SetVertexCount(int count);
	int GetVertexCount();
	gstd::ref_count_ptr<Texture> GetTexture();
	virtual void SetTexture(gstd::ref_count_ptr<Texture> texture);

	virtual bool IsValidVertexIndex(int index) = 0;
	virtual void SetVertexPosition(int index, float x, float y, float z) = 0;
	virtual void SetVertexUV(int index, float u, float v) = 0;
	virtual void SetVertexAlpha(int index, int alpha) = 0;
	virtual void SetVertexColor(int index, int r, int g, int b) = 0;
	virtual woo::Vec3 GetVertexPosition(int index) = 0;

	virtual gstd::ref_count_ptr<Shader> GetShader();
	virtual void SetShader(gstd::ref_count_ptr<Shader> shader);

protected:
	RenderObject* objRender_{};
    std::unique_ptr<RenderObject> model_;
};

/**********************************************************
//DxScriptPrimitiveObject2D
**********************************************************/
class DxScriptPrimitiveObject2D : public DxScriptPrimitiveObject {
    bool actor_{};
    union Storage {
        RenderObjectTLX primitive;
        Sprite2D sprite;
        SpriteList2D list;
        Storage(){}
        ~Storage(){}
    } storage_;
public:
	enum class Shape { primitive, sprite, list };
    Sprite2D* ActorSprite(){return actor_?&storage_.sprite:nullptr;}
    explicit DxScriptPrimitiveObject2D(Shape shape=Shape::primitive);
    ~DxScriptPrimitiveObject2D() override {std::destroy_at(objRender_);}
	virtual void Render();
	virtual void SetRenderState();
	RenderObjectTLX* GetObjectPointer() { return (RenderObjectTLX*)objRender_; }
	virtual bool IsValidVertexIndex(int index);
	virtual void SetColor(int r, int g, int b);
	virtual void SetAlpha(int alpha);
	virtual void SetVertexPosition(int index, float x, float y, float z);
	virtual void SetVertexUV(int index, float u, float v);
	virtual void SetVertexAlpha(int index, int alpha);
	virtual void SetVertexColor(int index, int r, int g, int b);
	void SetPermitCamera(bool bPermit);
	virtual woo::Vec3 GetVertexPosition(int index);
};

/**********************************************************
//DxScriptSpriteListObject2D
**********************************************************/
class DxScriptSpriteListObject2D : public DxScriptPrimitiveObject2D {
public:
	DxScriptSpriteListObject2D();
	virtual void SetColor(int r, int g, int b);
	virtual void SetAlpha(int alpha);
	void AddVertex();
	void CloseVertex();
	SpriteList2D* GetSpritePointer() { return (SpriteList2D*)objRender_; }
};

/**********************************************************
//DxScriptPrimitiveObject3D
**********************************************************/
class DxScriptPrimitiveObject3D : public DxScriptPrimitiveObject {
	friend DxScript; friend engine::script::DxBindings<DxScript,DxPorts>;

public:
	DxScriptPrimitiveObject3D();
	virtual void Render();
	virtual void SetRenderState();
	RenderObjectLX* GetObjectPointer() { return (RenderObjectLX*)objRender_; }
	virtual bool IsValidVertexIndex(int index);
	virtual void SetColor(int r, int g, int b);
	virtual void SetAlpha(int alpha);
	virtual void SetVertexPosition(int index, float x, float y, float z);
	virtual void SetVertexUV(int index, float u, float v);
	virtual void SetVertexAlpha(int index, int alpha);
	virtual void SetVertexColor(int index, int r, int g, int b);
	virtual woo::Vec3 GetVertexPosition(int index);
};
/**********************************************************
//DxScriptSpriteObject3D
**********************************************************/
class DxScriptSpriteObject3D : public DxScriptPrimitiveObject3D {
public:
	DxScriptSpriteObject3D();
	Sprite3D* GetSpritePointer() { return (Sprite3D*)objRender_; }
};

/**********************************************************
//DxScriptTrajectoryObject3D
**********************************************************/
class DxScriptTrajectoryObject3D : public DxScriptPrimitiveObject {
public:
	DxScriptTrajectoryObject3D();
	virtual void Work();
	virtual void Render();
	virtual void SetRenderState();
	TrajectoryObject3D* GetObjectPointer() { return (TrajectoryObject3D*)objRender_; }

	virtual bool IsValidVertexIndex(int index) { return false; }
	virtual void SetColor(int r, int g, int b);
	virtual void SetAlpha(int alpha){};
	virtual void SetVertexPosition(int index, float x, float y, float z){};
	virtual void SetVertexUV(int index, float u, float v){};
	virtual void SetVertexAlpha(int index, int alpha){};
	virtual void SetVertexColor(int index, int r, int g, int b){};
	virtual woo::Vec3 GetVertexPosition(int index) { return woo::Vec3(0, 0, 0); }
};

/**********************************************************
//DxScriptMeshObject
**********************************************************/
class DxScriptMeshObject : public DxScriptRenderObject, public engine::script::DxMeshState<gstd::ref_count_ptr<DxMesh>> {
	friend DxScript; friend engine::script::DxBindings<DxScript,DxPorts>;

public:
	DxScriptMeshObject();
	virtual void Render();
	virtual void SetRenderState();
	virtual void SetColor(int r, int g, int b);
	virtual void SetAlpha(int alpha);
	void SetMesh(gstd::ref_count_ptr<DxMesh> mesh) { mesh_ = mesh; }
	gstd::ref_count_ptr<DxMesh> GetMesh() { return mesh_; }
	int GetAnimeFrame() { return time_; }
	std::wstring GetAnimeName() { return anime_; }

	virtual void SetX(float x)
	{
		position_.x = x;
		_UpdateMeshState();
	}
	virtual void SetY(float y)
	{
		position_.y = y;
		_UpdateMeshState();
	}
	virtual void SetZ(float z)
	{
		position_.z = z;
		_UpdateMeshState();
	}
	virtual void SetAngleX(float x)
	{
		angle_.x = x;
		_UpdateMeshState();
	}
	virtual void SetAngleY(float y)
	{
		angle_.y = y;
		_UpdateMeshState();
	}
	virtual void SetAngleZ(float z)
	{
		angle_.z = z;
		_UpdateMeshState();
	}
	virtual void SetScaleX(float x)
	{
		scale_.x = x;
		_UpdateMeshState();
	}
	virtual void SetScaleY(float y)
	{
		scale_.y = y;
		_UpdateMeshState();
	}
	virtual void SetScaleZ(float z)
	{
		scale_.z = z;
		_UpdateMeshState();
	}
	virtual void SetShader(gstd::ref_count_ptr<Shader> shader);

protected:
	void _UpdateMeshState();
};

/**********************************************************
//DxScriptTextObject
**********************************************************/
class DxScriptTextObject : public DxScriptRenderObject, public engine::script::DxTextState<DxText,gstd::ref_count_ptr<DxTextInfo>,gstd::ref_count_ptr<DxTextRenderObject>> {
	friend DxScript; friend engine::script::DxBindings<DxScript,DxPorts>;

public:
	DxScriptTextObject();
	virtual void Render();
	virtual void SetRenderState();

	std::vector<int> GetTextCountCU();
	int GetTotalWidth();
	int GetTotalHeight();

	virtual void SetAlpha(int alpha);
	virtual void SetColor(int r, int g, int b);
	void SetVertexColor(D3DCOLOR color) { text_.SetVertexColor(color); }
	virtual void SetShader(gstd::ref_count_ptr<Shader> shader);

protected:
 void _UpdateRenderer();
};

class DxSoundObject : public DxScriptObjectBase, public engine::script::DxSoundState {
	friend DxScript; friend engine::script::DxBindings<DxScript,DxPorts>;

public:
	DxSoundObject();
	~DxSoundObject();
	virtual void Render() {}
	virtual void SetRenderState() {}

	bool Load(std::wstring path);
	void Play();

};

/**********************************************************
//DxFileObject
**********************************************************/
class DxFileObject : public DxScriptObjectBase {
public:
  DxFileObject() { requiresTick_=false; }
  void Render() override {}
  void SetRenderState() override {}
  virtual bool OpenR(std::wstring const& path)=0;
  virtual bool OpenW(std::wstring const&){return false;}
  virtual bool Store(){return false;}
  virtual std::uint64_t size() const=0;
};
class DxTextFileObject : public DxFileObject, public engine::script::DxTextFileState {
public:
  DxTextFileObject();
  bool OpenR(std::wstring const& path) override {return file_.open_read(path);}
  bool OpenW(std::wstring const& path) override {return file_.open_write(path,gstd::PathProperty::GetModuleDirectory());}
  bool Store() override {return file_.store();}
  std::uint64_t size() const override {return file_.size();}
};
class DxBinaryFileObject : public DxFileObject, public engine::script::DxBinaryFileState {
public:
  DxBinaryFileObject();

  bool OpenR(std::wstring const& path) override {return file.open_read(path);}
  std::uint64_t size() const override {return file.size();}

};

using ObjectPoolState=engine::script::DxObjectTable<gstd::ref_count_ptr<DxScriptObjectBase>::unsync,
    std::shared_ptr<TextureData>,gstd::ref_count_ptr<Shader>>;
class DxScriptObjectManager : public ObjectPoolState {
	friend DxScriptObjectBase;

public:
	DxScriptObjectManager();
	virtual ~DxScriptObjectManager();

    int GetMaxObject() { return limit_; }
	void SetMaxObject(int max);
	int GetAliveObjectCount() { return world_.capacity() - world_.unused(); }
	using Entry=gstd::ref_count_ptr<DxScriptObjectBase>::unsync;
    auto* Legacy(unsigned id, Slot slot) { return slot.kind()==engine::world::Kind::legacy ? legacy_[id].GetPointer() : nullptr; }
    int item_code{},shot_code{};
    int shot_type(int id)const{return shot_code+int(shots_.form(Index(id)));}
    bool Shot(unsigned id) const {return world_.kind(id)==engine::world::Kind::shot;}
    bool Body(unsigned id) const {return Item(id)||Shot(id);}
    auto& DrawData(Slot slot){return draw_data(slot);}
    auto& DrawData(unsigned id){return DrawData(Resolve(id));}
    virtual void CompactBodies(bool=false){}
    virtual void ReleaseShot(unsigned id){std::terminate();}
    virtual void TickShot(int id){std::terminate();}
    bool Item(unsigned id) const {return world_.kind(id)==engine::world::Kind::item;}
    unsigned Index(unsigned id) const {return world_.row(id);}
    unsigned& Props(unsigned id){return props_[id];}
    virtual double BodyAxis(int id,bool y,std::optional<double> set={}){std::terminate();}
    virtual void ReleaseItem(unsigned row){std::terminate();}
    virtual void TickItem(int id){std::terminate();}
    auto& BodyColor(Slot slot){return DrawData(slot).color[slot.row];}
    void BodyAlpha(Slot slot,int a){D3DCOLOR v=BodyColor(slot);BodyColor(slot)=ColorAccess::SetColorA(v,a);}
    auto* RenderAt(int id){auto* obj=GetObjectPointer(id);return obj?obj->RenderPart():nullptr;}

    int AddSprite(_int64 owner);
    void EnsureSpace();
    void DrawBucket(DirectGraphics* graphics,int index,bool* cleared=nullptr);
    void DrawSprite(DirectGraphics* graphics,int id);
    bool Position(int id,woo::Vec3& pos){
        if(Sprite(id)){pos=sprites_.position[world_.row(id)];return true;}
        if(Body(id)){auto i=Index(id); pos=woo::Vec3(BodyAxis(id,false),BodyAxis(id,true),DrawData(id).z[i]);return true;}
        auto* obj=GetObjectPointer(id);
        if(!obj||!obj->RenderPart())return false;
        pos=obj->RenderPart()->GetPosition();return true;
    }
    bool Renderable(int id){auto s=Resolve(id);return s.body()||s.kind()==engine::world::Kind::sprite||RenderAt(id);}
    auto ShaderAt(int id){
        auto s=Resolve(id);
        if(s.body())return DrawData(s).shader[s.row];
        if(s.kind()==engine::world::Kind::sprite)return sprites_.shader[s.row];
        auto* obj=Legacy(id,s);
        auto* render=obj?obj->RenderPart():nullptr;
        return render?render->GetShader():gstd::ref_count_ptr<Shader>{};
    }
    void SetObjectShader(int id,gstd::ref_count_ptr<Shader> shader){
        auto s=Resolve(id);
        if(s.body())DrawData(s).shader[s.row]=shader;
        else if(s.kind()==engine::world::Kind::sprite)sprites_.shader[s.row]=shader;
        else if(auto* obj=Legacy(id,s);obj&&obj->RenderPart())obj->RenderPart()->SetShader(shader);
    }
    void Primitive(int id,auto&& apply){
        if(Sprite(id)){auto sprite=Row(id); apply(&sprite);}
        else if(auto* obj=GetObjectPointer(id))if(auto* prim=obj->PrimPart())apply(prim);
    }

 int GetRenderBucketCapacity() { return buckets_.size(); }
	void SetRenderBucketCapacity(int capacity);
	virtual int AddObject(gstd::ref_count_ptr<DxScriptObjectBase>::unsync obj, bool bActivate = true);
	void AddObject(int id, gstd::ref_count_ptr<DxScriptObjectBase>::unsync obj, bool bActivate = true);
	void ActivateObject(int id, bool bActivate);
	gstd::ref_count_ptr<DxScriptObjectBase>::unsync GetObject(int id) { return acquire(id); }
	std::vector<int> GetValidObjectIdentifier();
	DxScriptObjectBase* GetObjectPointer(int id);
	virtual void DeleteObject(int id);
	void ClearObject();
	void DeleteObjectByScriptID(_int64 idScript);
	 //要フレームごとに登録
	void WorkObject();
	void RenderObject();

	void PrepareRenderObject();
	void ClearRenderObject();

	void SetShader(gstd::ref_count_ptr<Shader> shader, double min, double max);
	void ResetShader();
	void ResetShader(double min, double max);
	gstd::ref_count_ptr<Shader> GetShader(int index);

	void ReserveSound(std::shared_ptr<SoundPlayer> player, SoundPlayer::PlayStyle& style);
	void DeleteReservedSound(std::shared_ptr<SoundPlayer> player);
	void SetFogParam(bool bEnable, D3DCOLOR fogColor, float start, float end);
	_int64 GetTotalObjectCreateCount() { return totalObjectCreateCount_; }

	bool IsFogEneble() { return buckets_.fog_enabled_; }
	D3DCOLOR GetFogColor() { return buckets_.fog_color_; }
	float GetFogStart() { return buckets_.fog_start_; }
	float GetFogEnd() { return buckets_.fog_end_; }

protected:

    Entry ActiveAt(std::size_t i) {
      return GetObject(world_.ordered(i));
    }

    std::vector<DxScriptObjectBase*> shells_; // includes retained tombstones
 virtual void WorkActive();

	//フォグ

	void _SetObjectID(DxScriptObjectBase* obj, int index)
	{
		if (shells_.size() <= static_cast<std::size_t>(index)) shells_.resize(index + 1);
    if(auto* previous=shells_[index];previous && previous!=obj) previous->manager_=nullptr;
    shells_[index] = obj;
    obj->idObject_ = index;
    obj->trace_generation=world_.current(index).generation;
		obj->manager_ = this;
	}
};

/**********************************************************
//DxScript
**********************************************************/
class DirectInput;
class VirtualKeyManager;
struct DxPorts {
 using DxBinaryFileObject=directx::DxBinaryFileObject;
 using DxFileObject=directx::DxFileObject;
 using DxMesh=directx::DxMesh;
 using DxScriptMeshObject=directx::DxScriptMeshObject;
 using DxScriptObjectBase=directx::DxScriptObjectBase;
 using DxScriptObjectManager=directx::DxScriptObjectManager;
 using DxScriptPrimitiveObject=directx::DxScriptPrimitiveObject;
 using DxScriptPrimitiveObject2D=directx::DxScriptPrimitiveObject2D;
 using DxScriptPrimitiveObject3D=directx::DxScriptPrimitiveObject3D;
 using DxScriptRenderObject=directx::DxScriptRenderObject;
 using DxScriptShaderObject=directx::DxScriptShaderObject;
 using DxScriptSpriteListObject2D=directx::DxScriptSpriteListObject2D;
 using DxScriptSpriteObject3D=directx::DxScriptSpriteObject3D;
 using DxScriptTextObject=directx::DxScriptTextObject;
 using DxScriptTrajectoryObject3D=directx::DxScriptTrajectoryObject3D;
 using DxSoundObject=directx::DxSoundObject;
 using DxTextFileObject=directx::DxTextFileObject;
 using RECT_D=directx::RECT_D;
 using Shader=directx::Shader;
 using Texture=directx::Texture;

 using RECT=::RECT;
 using ShaderRef=gstd::ref_count_ptr<Shader>;
 using TextureRef=gstd::ref_count_ptr<Texture>;
 using MeshRef=gstd::ref_count_ptr<DxMesh>;
 template<class T> using Entry=typename gstd::ref_count_ptr<T>::unsync;
 DirectGraphics* graphics{};
 DirectInput* input{};
 VirtualKeyManager* keys{};
 DirectSoundManager* sounds{};
 TextureManager* textures{};
 DxTextRenderer* fonts{};
 ShaderManager* shaders{};
 engine::runtime::Services services{};
};
template<class T> T* dx_cast(DxPorts const&,DxScriptObjectBase*);
template<class T> T* dx_create(DxPorts const&);
template<class T> auto dx_pointer(DxPorts const&,T const& ref)->decltype(ref.GetPointer());
DxPorts::TextureRef dx_texture(DxPorts const&,std::shared_ptr<TextureData>);
DxPorts::ShaderRef dx_shader(DxPorts const&);
DxPorts::MeshRef dx_mesh(DxPorts const&,bool);
bool dx_directory(DxPorts const&,std::wstring const&);
int dx_text_width(DxPorts const&,std::wstring&);
class DxScript : public gstd::ScriptClientBase, public engine::script::DxBindings<DxScript,DxPorts> {
 friend engine::script::DxAdapter;
 using Api=engine::script::DxBindings<DxScript,DxPorts>;
public:
	DxScript();
	virtual ~DxScript();

	void SetObjectManager(gstd::ref_count_ptr<DxScriptObjectManager> manager) { objManager_ = manager; }
	gstd::ref_count_ptr<DxScriptObjectManager> GetObjectManager() { return objManager_; }
	DxScriptObjectManager& Objects(){return *objManager_.GetPointer();}
    void SetMaxObject(int max) { objManager_->SetMaxObject(max); }
	void SetRenderBucketCapacity(int capacity) { objManager_->SetRenderBucketCapacity(capacity); }
	virtual int AddObject(gstd::ref_count_ptr<DxScriptObjectBase>::unsync obj, bool bActivate = true);
	virtual void ActivateObject(int id, bool bActivate) { objManager_->ActivateObject(id, bActivate); }
	gstd::ref_count_ptr<DxScriptObjectBase>::unsync GetObject(int id) { return objManager_->GetObject(id); }
	DxScriptObjectBase* GetObjectPointer(int id) { return objManager_->GetObjectPointer(id); }
	virtual void DeleteObject(int id) { objManager_->DeleteObject(id); }
	void ClearObject() { objManager_->ClearObject(); }
	virtual void WorkObject() { objManager_->WorkObject(); }
	virtual void RenderObject() { objManager_->RenderObject(); }

	void AddMeshResource(std::wstring name, gstd::ref_count_ptr<DxMesh> mesh) { mapMesh_[name] = mesh; }

 using Api::Func_LoadTexture;
 using Api::Func_RemoveTexture;
 using Api::Func_ObjPrimitive_SetTexture;
 // Preserve the legacy callback entry points used by the texture residency tests.
 static gstd::value Func_LoadTexture(gstd::script_machine* vm, int, gstd::value const* args) {
   auto& host = *static_cast<DxScript*>(vm->data);
   return gstd::value(vm->get_engine()->get_boolean_type(), host.Func_LoadTexture(args[0].as_string()));
 }

 static gstd::value Func_RemoveTexture(gstd::script_machine* vm, int, gstd::value const* args) {
   static_cast<DxScript*>(vm->data)->Func_RemoveTexture(args[0].as_string());
   return {};
 }

 static gstd::value Func_ObjPrimitive_SetTexture(gstd::script_machine* vm, int, gstd::value const* args) {
   static_cast<DxScript*>(vm->data)->Func_ObjPrimitive_SetTexture(int(args[0].as_real()), args[1]);
   return {};
 }

protected:
	gstd::ref_count_ptr<DxScriptObjectManager> objManager_;

};

} // namespace directx

#endif
