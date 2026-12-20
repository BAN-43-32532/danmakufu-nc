#ifndef __DIRECTX_DXSCRIPT__
#define __DIRECTX_DXSCRIPT__

#include "DirectSound.hpp"
#include "DxConstant.hpp"
#include "DxText.hpp"
#include "RenderObject.hpp"
#include "Texture.hpp"
import dnc.engine.world;

class StgMoveObject;
namespace directx {
class DxScriptPrimitiveObject;

class DxScript;
class DxScriptObjectManager;
class DxScriptObjectBase;
class DxScriptRenderObject;
/**********************************************************
//DxScriptObjectBase
**********************************************************/
class DxScriptObjectBase {
	friend DxScript;
	friend DxScriptObjectManager;

public:
	DxScriptObjectBase();
    bool requiresTick_ = true;
	virtual ~DxScriptObjectBase();
	void SetObjectManager(DxScriptObjectManager* manager) { manager_ = manager; }
	virtual void Initialize() {}
	virtual void Work() {}
	virtual void Render() = 0;
	virtual void SetRenderState() = 0;

	int GetObjectID() { return idObject_; }
	DxScriptRenderObject* RenderPart();
    StgMoveObject* MovePart() const noexcept { return move_part_; }
    DxScriptPrimitiveObject* PrimPart() noexcept;
 unsigned trace_generation{};
 int GetObjectType() { return typeObject_; }
	_int64 GetScriptID() { return idScript_; }
	bool IsDeleted() { return bDeleted_; }
	bool IsActive() { return bActive_; }
	bool IsVisible() { return bVisible_; }

	double GetRenderPriority() { return priRender_; }
	int GetRenderPriorityI();
	void SetRenderPriority(double pri) { priRender_ = pri; }
	void SetRenderPriorityI(int pri);

protected:
	int idObject_;
	int typeObject_;
	_int64 idScript_;
	DxScriptObjectManager* manager_;
	double priRender_;
	bool bVisible_;
	bool bDeleted_;
 bool render_part_{}, primitive_part_{};
 StgMoveObject* move_part_{};
	bool bActive_;

};

/**********************************************************
//DxScriptRenderObject
**********************************************************/
class DxScriptRenderObject : public DxScriptObjectBase {
	friend DxScript;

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
	woo::Vec3 GetAngle() { return angle_; }
	woo::Vec3 GetScale() { return scale_; }
	void SetPosition(woo::Vec3 pos) { position_ = pos; }
	void SetAngle(woo::Vec3 angle) { angle_ = angle; }
	void SetScale(woo::Vec3 scale) { scale_ = scale; }

	int GetBlendType() { return typeBlend_; }
	void SetRelativeObject(int id, std::wstring bone)
	{
		idRelative_ = id;
		nameRelativeBone_ = bone;
	}

	virtual gstd::ref_count_ptr<Shader> GetShader() { return NULL; }
	virtual void SetShader(gstd::ref_count_ptr<Shader> shader) {}
	virtual void Render() {}
	virtual void SetRenderState() {}

protected:
	bool bZWrite_;
	bool bZTest_;
	bool bFogEnable_;
	int modeCulling_;

	woo::Vec3 position_; //移動先座標
	woo::Vec3 angle_; //回転角度
	woo::Vec3 scale_; //拡大率
	int typeBlend_;

	int idRelative_;
	std::wstring nameRelativeBone_;
};

/**********************************************************
//DxScriptShaderObject
**********************************************************/
class DxScriptShaderObject : public DxScriptRenderObject {
public:
	DxScriptShaderObject();
	virtual gstd::ref_count_ptr<Shader> GetShader() { return shader_; }
	virtual void SetShader(gstd::ref_count_ptr<Shader> shader) { shader_ = shader; }

	virtual void SetColor(int r, int g, int b) {}
	virtual void SetAlpha(int alpha) {}

private:
	gstd::ref_count_ptr<Shader> shader_;
};

/**********************************************************
//DxScriptPrimitiveObject
**********************************************************/
class DxScriptPrimitiveObject : public DxScriptRenderObject {
	friend DxScript;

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
	friend DxScript;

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
class DxScriptMeshObject : public DxScriptRenderObject {
	friend DxScript;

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
	gstd::ref_count_ptr<DxMesh> mesh_;
	int time_;
	std::wstring anime_;
	D3DCOLOR color_;
	bool bCoordinate2D_;
	void _UpdateMeshState();
};

/**********************************************************
//DxScriptTextObject
**********************************************************/
class DxScriptTextObject : public DxScriptRenderObject {
	friend DxScript;

public:
	DxScriptTextObject();
	virtual void Render();
	virtual void SetRenderState();

	void SetText(std::wstring text)
	{
		text_.SetText(text);
		bChange_ = true;
	}
	std::wstring GetText() { return text_.GetText(); }
	std::vector<int> GetTextCountCU();
	int GetTotalWidth();
	int GetTotalHeight();

	void SetFontType(std::wstring type)
	{
		text_.SetFontType(type.c_str());
		bChange_ = true;
	}
	void SetFontSize(int size)
	{
		text_.SetFontSize(size);
		bChange_ = true;
	}
	void SetFontBold(bool bBold) { text_.SetFontBold(bBold); }
	void SetFontItalic(bool bItalic)
	{
		text_.SetFontItalic(bItalic);
		bChange_ = true;
	}
	void SetFontUnderLine(bool bLine)
	{
		text_.SetFontUnderLine(bLine);
		bChange_ = true;
	}

	void SetFontColorTop(int r, int g, int b)
	{
		text_.SetFontColorTop(D3DCOLOR_ARGB(255, r, g, b));
		bChange_ = true;
	}
	void SetFontColorBottom(int r, int g, int b)
	{
		text_.SetFontColorBottom(D3DCOLOR_ARGB(255, r, g, b));
		bChange_ = true;
	}
	void SetFontBorderWidth(int width)
	{
		text_.SetFontBorderWidth(width);
		bChange_ = true;
	}
	void SetFontBorderType(int type)
	{
		text_.SetFontBorderType(type);
		bChange_ = true;
	}
	void SetFontBorderColor(int r, int g, int b)
	{
		text_.SetFontBorderColor(D3DCOLOR_ARGB(255, r, g, b));
		bChange_ = true;
	}

	void SetMaxWidth(int width)
	{
		text_.SetMaxWidth(width);
		bChange_ = true;
	}
	void SetMaxHeight(int height)
	{
		text_.SetMaxHeight(height);
		bChange_ = true;
	}
	void SetLinePitch(int pitch)
	{
		text_.SetLinePitch(pitch);
		bChange_ = true;
	}
	void SetSidePitch(int pitch)
	{
		text_.SetSidePitch(pitch);
		bChange_ = true;
	}
	void SetHorizontalAlignment(int value)
	{
		text_.SetHorizontalAlignment(value);
		bChange_ = true;
	}
	void SetVerticalAlignment(int value)
	{
		text_.SetVerticalAlignment(value);
		bChange_ = true;
	}
	void SetPermitCamera(bool bPermit) { text_.SetPermitCamera(bPermit); }
	void SetSyntacticAnalysis(bool bEnable) { text_.SetSyntacticAnalysis(bEnable); }

	virtual void SetAlpha(int alpha);
	virtual void SetColor(int r, int g, int b);
	void SetVertexColor(D3DCOLOR color) { text_.SetVertexColor(color); }
	virtual void SetShader(gstd::ref_count_ptr<Shader> shader);

protected:
 bool                                    bChange_;
 std::uint64_t                           atlas_epoch{};
 float                                   raster_scale{};
 DxText                                  text_;
 gstd::ref_count_ptr<DxTextInfo>         textInfo_;
 gstd::ref_count_ptr<DxTextRenderObject> objRender_;
 woo::Vec2                               center_;  // 座標変換の中心
 bool                                    bAutoCenter_;

 void _UpdateRenderer();
};

class DxSoundObject : public DxScriptObjectBase {
	friend DxScript;

public:
	DxSoundObject();
	~DxSoundObject();
	void ReleaseOwner() {
		if (released_) return;
		released_ = true;
		if (player_ != NULL && --player_->owners_ == 0) player_->Delete();
	}
	virtual void Render() {}
	virtual void SetRenderState() {}

	bool Load(std::wstring path);
	void Play();

	gstd::ref_count_ptr<SoundPlayer> GetPlayer() { return player_; }
	SoundPlayer::PlayStyle& GetStyle() { return style_; }

protected:
	gstd::ref_count_ptr<SoundPlayer> player_;
	SoundPlayer::PlayStyle style_;
	bool released_{};
};

/**********************************************************
//DxFileObject
**********************************************************/
class DxFileObject : public DxScriptObjectBase {
	friend DxScript;

public:
	DxFileObject();
	~DxFileObject();
	gstd::ref_count_ptr<gstd::File> GetFile() { return file_; }

	virtual void Render() {}
	virtual void SetRenderState() {}

	virtual bool OpenR(std::wstring path);
	virtual bool OpenW(std::wstring path);
	virtual bool Store() = 0;
	virtual void Close();

protected:
	gstd::ref_count_ptr<gstd::File> file_;
};

/**********************************************************
//DxTextFileObject
**********************************************************/
class DxTextFileObject : public DxFileObject {
public:
	DxTextFileObject();
	virtual ~DxTextFileObject();
	virtual bool OpenR(std::wstring path);
	virtual bool OpenW(std::wstring path);
	virtual bool Store();
	int GetLineCount() { return listLine_.size(); }
	std::string GetLine(int line);

	void AddLine(std::string line) { listLine_.push_back(line); }
	void ClearLine() { listLine_.clear(); }

protected:
	std::vector<std::string> listLine_;
};

/**********************************************************
//DxBinaryFileObject
**********************************************************/
class DxBinaryFileObject : public DxFileObject {
public:
	DxBinaryFileObject();
	virtual ~DxBinaryFileObject();
	virtual bool OpenR(std::wstring path);
	virtual bool OpenW(std::wstring path);
	virtual bool Store();

	gstd::ref_count_ptr<gstd::ByteBuffer> GetBuffer() { return buffer_; }
	bool IsReadableSize(int size);

	unsigned int GetCodePage() { return codePage_; }
	void SetCodePage(unsigned int page) { codePage_ = page; }

	void SetByteOrder(int order) { byteOrder_ = order; }
	int GetByteOrder() { return byteOrder_; }

protected:
	int byteOrder_;
	unsigned int codePage_;
	gstd::ref_count_ptr<gstd::ByteBuffer> buffer_;
};

/**********************************************************
	//DxScriptObjectManager
	**********************************************************/
class DxScriptObjectManager {
	friend DxScriptObjectBase;

public:
	struct SoundInfo {
		gstd::ref_count_ptr<SoundPlayer> player_;
		SoundPlayer::PlayStyle style_;
		virtual ~SoundInfo() {}
	};

public:
	DxScriptObjectManager();
	virtual ~DxScriptObjectManager();

    int GetMaxObject() { return limit_; }
	void SetMaxObject(int max);
	int GetAliveObjectCount() { return world_.capacity() - world_.unused(); }
	using Entry=gstd::ref_count_ptr<DxScriptObjectBase>::unsync;
	using Buckets = std::vector<std::vector<unsigned>>;
    using Columns = engine::world::SpriteColumns<woo::Vec3,VERTEX_TLX,std::shared_ptr<TextureData>,gstd::ref_count_ptr<Shader>>;
    // Ephemeral row address, never stored across object creation, callbacks or compaction.
    struct SpriteRow {
        Columns& cols;
        unsigned row;
        static VERTEX_TLX White(){return {{0,0,0,0},0xffffffffu,{0,0}};}
        auto vertices() const {return cols.vertices(row);}
        int GetVertexCount() const {return cols.vertex_count[row];}
        void SetVertexCount(int n) {
            if(n<0)return;
            cols.vertex_count[row]=n;
            cols.extra[row].resize(n>4?n:0);
            std::ranges::fill(vertices(),White());
        }
        void SetPrimitiveType(int t){cols.primitive[row]=t;}
        auto GetTexture() const -> std::shared_ptr<TextureData> const& { return cols.texture[row]; }
        void SetTextureData(std::shared_ptr<TextureData> data) { cols.texture[row] = std::move(data); }
        void SetTexture(gstd::ref_count_ptr<Texture> const& t) {
            SetTextureData(t.GetPointer() ? t->SharedData() : nullptr);
        }
        void SetVertexPosition(int i,float x,float y,float z=1) {
            if(auto span=vertices();unsigned(i)<span.size())span[i].position={x-.5f,y-.5f,z,1};
        }
        void SetVertexUV(int i,float u,float v){
            if(auto span=vertices();unsigned(i)<span.size())span[i].texcoord={u,v};
        }
        woo::Vec3 GetVertexPosition(int i) const {
            if(unsigned(i)>=vertices().size())return {0,0,0};
            auto p=vertices()[i].position;return {p.x+.5f,p.y+.5f,0};
        }
        void SetVertexColor(int i,int r,int g,int b){
            auto span=vertices(); if(unsigned(i)>=span.size())return;
            auto& v=span[i].diffuse_color;
            v=ColorAccess::SetColorB(ColorAccess::SetColorG(ColorAccess::SetColorR(v,r),g),b);
        }
        void SetVertexAlpha(int i,int a){
            auto span=vertices(); if(unsigned(i)>=span.size())return;
            auto& v=span[i].diffuse_color;
            v=ColorAccess::SetColorA(v,a);
        }
        void SetAlpha(int a){for(auto& v:vertices())ColorAccess::SetColorA(v.diffuse_color,a);}
        void SetColor(int r,int g,int b){
            D3DCOLOR rgb=0;
            ColorAccess::SetColorB(ColorAccess::SetColorG(ColorAccess::SetColorR(rgb,r),g),b);
            for(auto& v:vertices())v.diffuse_color=(v.diffuse_color&0xff000000u)|rgb;
        }
        void SetSourceRect(RECT_D const& rect){
            auto* image = GetTexture().get();
            if(!image)return;
            float w=image->GetWidth(),h=image->GetHeight();
            for(int i=0;i<4;++i)SetVertexUV(i,float(i&1?rect.right:rect.left)/w,float(i&2?rect.bottom:rect.top)/h);
        }
        void SetDestinationRect(RECT_D const& rect){
            for(int i=0;i<4;++i)SetVertexPosition(i,i&1?rect.right:rect.left,i&2?rect.bottom:rect.top);
        }
        void SetDestinationCenter(){
            auto* image = GetTexture().get();
            if(!image||GetVertexCount()<4)return;
            auto a=vertices()[0].texcoord,b=vertices()[3].texcoord;
            int w=image->GetWidth(),h=image->GetHeight();
            double x=int(b.x*w-a.x*w)/2., y=int(b.y*h-a.y*h)/2.;
            SetDestinationRect({-x,-y,x,y});
        }
    };
    using Slot = engine::world::Slot;
    Slot Resolve(unsigned id, engine::world::SlotLookup* lookup=nullptr, bool guard=false) { return lookup?lookup->resolve(world_,id,guard):world_.resolve(id); }
    auto* Legacy(unsigned id, Slot slot) { return slot.kind()==engine::world::Kind::legacy ? legacy_[id].GetPointer() : nullptr; }
    SpriteRow Row(Slot slot) { return {sprites_,slot.row}; }
    bool Sprite(unsigned id) const {return world_.kind(id)==engine::world::Kind::sprite;}
    SpriteRow Row(unsigned id){return {sprites_,world_.row(id)};}
    bool Exists(unsigned id) const {return world_.kind(id)!=engine::world::Kind::vacant;}
    Columns sprites_;
    engine::world::ItemColumns<woo::Vec3,gstd::ref_count_ptr<Shader>> items_;
    engine::world::ShotColumns<woo::Vec3,gstd::ref_count_ptr<Shader>> shots_;
    int item_code{},shot_code{};
    int shot_type(int id)const{return shot_code+int(shots_.form(Index(id)));}
    bool Shot(unsigned id) const {return world_.kind(id)==engine::world::Kind::shot;}
    bool Body(unsigned id) const {return Item(id)||Shot(id);}
    auto& DrawData(Slot slot){
        using Data=engine::world::DrawColumns<woo::Vec3,gstd::ref_count_ptr<Shader>>;
        return slot.kind()==engine::world::Kind::shot ? static_cast<Data&>(shots_) : static_cast<Data&>(items_);
    }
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
    engine::world::ObjPropStore<gstd::value> properties_;
    std::vector<unsigned> props_;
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

 int GetRenderBucketCapacity() { return objRender_.size(); }
	void SetRenderBucketCapacity(int capacity);
	virtual int AddObject(gstd::ref_count_ptr<DxScriptObjectBase>::unsync obj, bool bActivate = true);
	void AddObject(int id, gstd::ref_count_ptr<DxScriptObjectBase>::unsync obj, bool bActivate = true);
	void ActivateObject(int id, bool bActivate);
	gstd::ref_count_ptr<DxScriptObjectBase>::unsync GetObject(int id) { return world_.kind(id)==engine::world::Kind::legacy?legacy_[id]:Entry{}; }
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

	void ReserveSound(gstd::ref_count_ptr<SoundPlayer> player, SoundPlayer::PlayStyle& style);
	void DeleteReservedSound(gstd::ref_count_ptr<SoundPlayer> player);
	void SetFogParam(bool bEnable, D3DCOLOR fogColor, float start, float end);
	_int64 GetTotalObjectCreateCount() { return totalObjectCreateCount_; }

	bool IsFogEneble() { return bFogEnable_; }
	D3DCOLOR GetFogColor() { return fogColor_; }
	float GetFogStart() { return fogStart_; }
	float GetFogEnd() { return fogEnd_; }

protected:
	_int64 totalObjectCreateCount_;
    int limit_{};
    engine::world::SlotTable world_;
    std::vector<Entry> legacy_;
    Entry ActiveAt(std::size_t i) {
      return GetObject(world_.ordered(i));
    }
    void Grow(std::size_t n){world_.grow(n);legacy_.resize(n);props_.resize(n);}
    std::vector<DxScriptObjectBase*> shells_; // includes retained tombstones
 virtual void WorkActive();

	std::map<std::wstring, gstd::ref_count_ptr<SoundInfo>> mapReservedSound_;

	//フォグ
	bool bFogEnable_;
	D3DCOLOR fogColor_;
	float fogStart_;
	float fogEnd_;

	Buckets objRender_; //描画バケットソート
	std::vector<gstd::ref_count_ptr<Shader>> listShader_;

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
class DxScript : public gstd::ScriptClientBase {
public:
	enum {
		ID_INVALID = -1,
		OBJ_INVALID = -1,
		OBJ_PRIMITIVE_2D = 1,
		OBJ_SPRITE_2D,
		OBJ_SPRITE_LIST_2D,
		OBJ_PRIMITIVE_3D,
		OBJ_SPRITE_3D,
		OBJ_TRAJECTORY_3D,
		OBJ_SHADER,

		OBJ_MESH,
		OBJ_TEXT,
		OBJ_SOUND,

		OBJ_FILE_TEXT,
		OBJ_FILE_BINARY,

		CODE_ACP = CP_ACP,
		CODE_UTF8 = CP_UTF8,
		CODE_UTF16LE,
		CODE_UTF16BE,
	};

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

private:
 using ScriptFn = ::engine::script::ScriptFn;
 enum class Transform { position, angle, scale };

 template<Transform part, auto axis>
 float render_component(int id) {
   auto& manager = Objects();
   float result  = 0;
   if (manager.Sprite(id)) {
     auto const row     = manager.Index(id);
     auto&      columns = manager.sprites_;
     if constexpr (part == Transform::position) result = columns.position[row].*axis;
     if constexpr (part == Transform::angle) result = columns.angle[row].*axis;
     if constexpr (part == Transform::scale) result = columns.scale[row].*axis;
   } else if (manager.Body(id)) {
     auto const row     = manager.Index(id);
     auto&      columns = manager.DrawData(id);
     if constexpr (part == Transform::position) {
       if constexpr (axis == &woo::Vec3::z) result = columns.z[row];
       else result = float(manager.BodyAxis(id, axis == &woo::Vec3::y));
     }
     if constexpr (part == Transform::angle) result = columns.angle[row].*axis;
     if constexpr (part == Transform::scale) result = columns.scale[row].*axis;
   } else if (auto* obj = manager.RenderAt(id)) {
     if constexpr (part == Transform::position) result = obj->GetPosition().*axis;
     if constexpr (part == Transform::angle) result = obj->GetAngle().*axis;
     if constexpr (part == Transform::scale) result = obj->GetScale().*axis;
   }
   return result;
 }

public:
 [[=ScriptFn{"InstallFont"}]] bool                Func_InstallFont(std::wstring path);
 [[=ScriptFn{"LoadSound"}]] bool                  Func_LoadSound(std::wstring path);
 [[=ScriptFn{"RemoveSound"}]] void                Func_RemoveSound(std::wstring path);
 [[=ScriptFn{"PlayBGM"}]] void                    Func_PlayBGM(std::wstring path, double loopStart, double loopEnd);
 [[=ScriptFn{"PlaySE"}]] void                     Func_PlaySE(std::wstring path);
 [[=ScriptFn{"StopSound"}]] void                  Func_StopSound(std::wstring path);
 [[=ScriptFn{"GetKeyState", true}]] double        Func_GetKeyState(int key);
 [[=ScriptFn{"GetMouseX"}]] double                Func_GetMouseX();
 [[=ScriptFn{"GetMouseY"}]] double                Func_GetMouseY();
 [[=ScriptFn{"GetMouseMoveZ"}]] double            Func_GetMouseMoveZ();
 [[=ScriptFn{"GetMouseState"}]] double            Func_GetMouseState(double button);
 [[=ScriptFn{"GetVirtualKeyState", true}]] double Func_GetVirtualKeyState(double key);
 [[=ScriptFn{"SetVirtualKeyState"}]] void         Func_SetVirtualKeyState(double key, double input_state);
 [[=ScriptFn{"GetScreenWidth", true}]] int        Func_GetScreenWidth();
 [[=ScriptFn{"GetScreenHeight", true}]] int       Func_GetScreenHeight();
 [[=ScriptFn{"LoadTexture"}]] bool                Func_LoadTexture(std::wstring path);
 [[=ScriptFn{"LoadTextureInLoadThread"}]] bool    Func_LoadTextureInLoadThread(std::wstring path);
 [[=ScriptFn{"RemoveTexture"}]] void              Func_RemoveTexture(std::wstring path);
 [[=ScriptFn{"GetTextureWidth", true}]] double    Func_GetTextureWidth(std::wstring path);
 [[=ScriptFn{"GetTextureHeight", true}]] double   Func_GetTextureHeight(std::wstring path);
 [[=ScriptFn{"SetFogEnable"}]] void               Func_SetFogEnable(bool bEnable);
 [[=ScriptFn{"SetFogParam"}]] void                Func_SetFogParam(double start, double end, int r, int g, int b);
 [[=ScriptFn{"CreateRenderTarget"}]] bool         Func_CreateRenderTarget(std::wstring name);
 [[=ScriptFn{"SetRenderTarget"}]] void            Func_SetRenderTarget(std::wstring name);
 [[=ScriptFn{"GetTransitionRenderTargetName"}]] std::wstring Func_GetTransitionRenderTargetName();
 [[=ScriptFn{"SaveRenderedTextureA1"}]] void Func_SaveRenderedTextureA1(std::wstring nameTexture, std::wstring path);
 [[=ScriptFn{"SaveRenderedTextureA2"}]] void Func_SaveRenderedTextureA2(
   std::wstring nameTexture,
   std::wstring path,
   int          rcLeft,
   int          rcTop,
   int          rcRight,
   int          rcBottom
 );
 [[=ScriptFn{"IsPixelShaderSupported"}]] bool  Func_IsPixelShaderSupported(double major_version, double minor_version);
 [[=ScriptFn{"SetShader"}]] void               Func_SetShader(int id, double min, double max);
 [[=ScriptFn{"SetShaderI"}]] void              Func_SetShaderI(int id, double first, double last);
 [[=ScriptFn{"ResetShader"}]] void             Func_ResetShader(double min, double max);
 [[=ScriptFn{"ResetShaderI"}]] void            Func_ResetShaderI(double first, double last);
 [[=ScriptFn{"SetCameraFocusX"}]] void         Func_SetCameraFocusX(double setting);
 [[=ScriptFn{"SetCameraFocusY"}]] void         Func_SetCameraFocusY(double setting);
 [[=ScriptFn{"SetCameraFocusZ"}]] void         Func_SetCameraFocusZ(double setting);
 [[=ScriptFn{"SetCameraFocusXYZ"}]] void       Func_SetCameraFocusXYZ(float x, float y, float z);
 [[=ScriptFn{"SetCameraRadius"}]] void         Func_SetCameraRadius(double setting);
 [[=ScriptFn{"SetCameraAzimuthAngle"}]] void   Func_SetCameraAzimuthAngle(double setting);
 [[=ScriptFn{"SetCameraElevationAngle"}]] void Func_SetCameraElevationAngle(double setting);
 [[=ScriptFn{"SetCameraYaw"}]] void            Func_SetCameraYaw(double setting);
 [[=ScriptFn{"SetCameraPitch"}]] void          Func_SetCameraPitch(double setting);
 [[=ScriptFn{"SetCameraRoll"}]] void           Func_SetCameraRoll(double setting);
 [[=ScriptFn{"GetCameraX"}]] double            Func_GetCameraX();
 [[=ScriptFn{"GetCameraY"}]] double            Func_GetCameraY();
 [[=ScriptFn{"GetCameraZ"}]] double            Func_GetCameraZ();
 [[=ScriptFn{"GetCameraFocusX"}]] double       Func_GetCameraFocusX();
 [[=ScriptFn{"GetCameraFocusY"}]] double       Func_GetCameraFocusY();
 [[=ScriptFn{"GetCameraFocusZ"}]] double       Func_GetCameraFocusZ();
 [[=ScriptFn{"GetCameraRadius"}]] double       Func_GetCameraRadius();
 [[=ScriptFn{"GetCameraAzimuthAngle"}]] double Func_GetCameraAzimuthAngle();
 [[=ScriptFn{"GetCameraElevationAngle"}]] double Func_GetCameraElevationAngle();
 [[=ScriptFn{"GetCameraYaw"}]] double            Func_GetCameraYaw();
 [[=ScriptFn{"GetCameraPitch"}]] double          Func_GetCameraPitch();
 [[=ScriptFn{"GetCameraRoll"}]] double           Func_GetCameraRoll();
 [[=ScriptFn{"SetCameraPerspectiveClip"}]] void  Func_SetCameraPerspectiveClip(double clipNear, double clipFar);
 [[=ScriptFn{"Set2DCameraFocusX"}]] void         Func_Set2DCameraFocusX(double setting);
 [[=ScriptFn{"Set2DCameraFocusY"}]] void         Func_Set2DCameraFocusY(double setting);
 [[=ScriptFn{"Set2DCameraAngleZ"}]] void         Func_Set2DCameraAngleZ(double setting);
 [[=ScriptFn{"Set2DCameraRatio"}]] void          Func_Set2DCameraRatio(double setting);
 [[=ScriptFn{"Set2DCameraRatioX"}]] void         Func_Set2DCameraRatioX(double setting);
 [[=ScriptFn{"Set2DCameraRatioY"}]] void         Func_Set2DCameraRatioY(double setting);
 [[=ScriptFn{"Reset2DCamera"}]] void             Func_Reset2DCamera();
 [[=ScriptFn{"Get2DCameraX"}]] double            Func_Get2DCameraX();
 [[=ScriptFn{"Get2DCameraY"}]] double            Func_Get2DCameraY();
 [[=ScriptFn{"Get2DCameraAngleZ"}]] double       Func_Get2DCameraAngleZ();
 [[=ScriptFn{"Get2DCameraRatio"}]] double        Func_Get2DCameraRatio();
 [[=ScriptFn{"Get2DCameraRatioX"}]] double       Func_Get2DCameraRatioX();
 [[=ScriptFn{"Get2DCameraRatioY"}]] double       Func_Get2DCameraRatioY();
 [[=ScriptFn{"GetObjectDistance", true}]] double Func_GetObjectDistance(int id1, int id2);
 [[=ScriptFn{"GetObject2dPosition"}]] std::vector<double> Func_GetObject2dPosition(int id);
 [[=ScriptFn{"Get2dPosition"}]] std::vector<double>       Func_Get2dPosition(double px, double py, double pz);
 [[=ScriptFn{"Obj_Delete", true}]] void                   Func_Obj_Delete(int id);
 [[=ScriptFn{"Obj_IsDeleted", true, gstd::NumericBinding::deleted}]] bool Func_Obj_IsDeleted(int id);
 [[=ScriptFn{"Obj_SetVisible", true}]] void                               Func_Obj_SetVisible(int id, bool visible);
 [[=ScriptFn{"Obj_IsVisible", true}]] bool                                Func_Obj_IsVisible(int id);
 [[=ScriptFn{"Obj_SetRenderPriority", true}]] void Func_Obj_SetRenderPriority(int id, double priority);
 [[=ScriptFn{"Obj_SetRenderPriorityI", true, gstd::NumericBinding::priority}]] void
                                                       Func_Obj_SetRenderPriorityI(int id, double priority);
 [[=ScriptFn{"Obj_GetRenderPriority", true}]] double  Func_Obj_GetRenderPriority(int id);
 [[=ScriptFn{"Obj_GetRenderPriorityI", true}]] double Func_Obj_GetRenderPriorityI(int id);
 [[=ScriptFn{"Obj_GetValue", true}]] gstd::value
   Func_Obj_GetValue(gstd::script_machine& vm, int id, gstd::value const& key);
 [[=ScriptFn{"Obj_GetValueD", true}]] gstd::value
   Func_Obj_GetValueD(gstd::script_machine& vm, int id, gstd::value const& key, gstd::value const& data);
 [[=ScriptFn{"Obj_SetValue", true}]] void
   Func_Obj_SetValue(gstd::script_machine& vm, int id, gstd::value const& key, gstd::value const& data);
 [[=ScriptFn{"Obj_DeleteValue", true}]] void
   Func_Obj_DeleteValue(gstd::script_machine& vm, int id, gstd::value const& key);
 [[=ScriptFn{"Obj_IsValueExists", true}]] gstd::value
   Func_Obj_IsValueExists(gstd::script_machine& vm, int id, gstd::value const& key);
 [[=ScriptFn{"Obj_GetType", true}]] double Func_Obj_GetType(int id);
 [[=ScriptFn{"ObjRender_SetX", true, gstd::NumericBinding::render_x_set}]] void
   Func_ObjRender_SetX(int id, double setting);
 [[=ScriptFn{"ObjRender_SetY", true, gstd::NumericBinding::render_y_set}]] void
                                             Func_ObjRender_SetY(int id, double setting);
 [[=ScriptFn{"ObjRender_SetZ", true}]] void Func_ObjRender_SetZ(int id, double setting);
 [[=ScriptFn{"ObjRender_SetPosition", true, gstd::NumericBinding::position}]] void
                                                    Func_ObjRender_SetPosition(int id, double x, double y, double z);
 [[=ScriptFn{"ObjRender_SetAngleX", true}]] void   Func_ObjRender_SetAngleX(int id, double setting);
 [[=ScriptFn{"ObjRender_SetAngleY", true}]] void   Func_ObjRender_SetAngleY(int id, double setting);
 [[=ScriptFn{"ObjRender_SetAngleZ", true}]] void   Func_ObjRender_SetAngleZ(int id, double setting);
 [[=ScriptFn{"ObjRender_SetAngleXYZ", true}]] void Func_ObjRender_SetAngleXYZ(int id, double x, double y, double z);
 [[=ScriptFn{"ObjRender_SetScaleX", true}]] void   Func_ObjRender_SetScaleX(int id, double setting);
 [[=ScriptFn{"ObjRender_SetScaleY", true}]] void   Func_ObjRender_SetScaleY(int id, double setting);
 [[=ScriptFn{"ObjRender_SetScaleZ", true}]] void   Func_ObjRender_SetScaleZ(int id, double setting);
 [[=ScriptFn{"ObjRender_SetScaleXYZ", true, gstd::NumericBinding::scale}]] void
                                                 Func_ObjRender_SetScaleXYZ(int id, double x, double y, double z);
 [[=ScriptFn{"ObjRender_SetColor", true}]] void Func_ObjRender_SetColor(int id, int red, int green, int blue);
 [[=ScriptFn{"ObjRender_SetColorHSV", true}]] void
   Func_ObjRender_SetColorHSV(int id, int hue, int saturation, int brightness);
 [[=ScriptFn{"ObjRender_SetAlpha", true, gstd::NumericBinding::alpha}]] void
                                                     Func_ObjRender_SetAlpha(int id, int alpha);
 [[=ScriptFn{"ObjRender_SetBlendType", true}]] void Func_ObjRender_SetBlendType(int id, int blend);

 [[=ScriptFn{"ObjRender_GetX", true}]] float Func_ObjRender_GetX(int id) { return render_component<Transform::position, &woo::Vec3::x>(id); }

 [[=ScriptFn{"ObjRender_GetY", true}]] float Func_ObjRender_GetY(int id) { return render_component<Transform::position, &woo::Vec3::y>(id); }

 [[=ScriptFn{"ObjRender_GetZ", true, gstd::NumericBinding::render_z}]] float Func_ObjRender_GetZ(int id) { return render_component<Transform::position, &woo::Vec3::z>(id); }

 [[=ScriptFn{"ObjRender_GetAngleX", true}]] float Func_ObjRender_GetAngleX(int id) { return render_component<Transform::angle, &woo::Vec3::x>(id); }

 [[=ScriptFn{"ObjRender_GetAngleY", true}]] float Func_ObjRender_GetAngleY(int id) { return render_component<Transform::angle, &woo::Vec3::y>(id); }

 [[=ScriptFn{"ObjRender_GetAngleZ", true}]] float Func_ObjRender_GetAngleZ(int id) { return render_component<Transform::angle, &woo::Vec3::z>(id); }

 [[=ScriptFn{"ObjRender_GetScaleX", true}]] float Func_ObjRender_GetScaleX(int id) { return render_component<Transform::scale, &woo::Vec3::x>(id); }

 [[=ScriptFn{"ObjRender_GetScaleY", true}]] float Func_ObjRender_GetScaleY(int id) { return render_component<Transform::scale, &woo::Vec3::y>(id); }

 [[=ScriptFn{"ObjRender_GetScaleZ", true}]] float Func_ObjRender_GetScaleZ(int id) { return render_component<Transform::scale, &woo::Vec3::z>(id); }

 [[=ScriptFn{"ObjRender_SetZWrite", true}]] void      Func_ObjRender_SetZWrite(int id, bool setting);
 [[=ScriptFn{"ObjRender_SetZTest", true}]] void       Func_ObjRender_SetZTest(int id, bool setting);
 [[=ScriptFn{"ObjRender_SetFogEnable", true}]] void   Func_ObjRender_SetFogEnable(int id, bool setting);
 [[=ScriptFn{"ObjRender_SetCullingMode", true}]] void Func_ObjRender_SetCullingMode(int id, bool setting);
 [[=ScriptFn{"ObjRender_SetRalativeObject", true}]] void
   Func_ObjRender_SetRalativeObject(int id, int idRelative, std::wstring nameBone);
 [[=ScriptFn{"ObjRender_SetPermitCamera", true}]] void Func_ObjRender_SetPermitCamera(int id, bool bEnable);
 [[=ScriptFn{"ObjRender_GetBlendType", true}]] double  Func_ObjRender_GetBlendType(int id);
 [[=ScriptFn{"ObjShader_Create"}]] int                 Func_ObjShader_Create();
 [[=ScriptFn{"ObjShader_SetShaderF"}]] bool            Func_ObjShader_SetShaderF(int id, std::wstring path);
 [[=ScriptFn{"ObjShader_SetShaderO"}]] bool            Func_ObjShader_SetShaderO(int id1, int id2);
 [[=ScriptFn{"ObjShader_ResetShader"}]] void           Func_ObjShader_ResetShader(int id);
 [[=ScriptFn{"ObjShader_SetTechnique"}]] void          Func_ObjShader_SetTechnique(int id, std::wstring technique);
 [[=ScriptFn{
   "ObjShader_SetMatrix"
 }]] void Func_ObjShader_SetMatrix(int id, std::wstring parameter, gstd::value const& matrix_arg);
 [[=ScriptFn{
   "ObjShader_SetMatrixArray"
 }]] void Func_ObjShader_SetMatrixArray(int id, std::wstring parameter, gstd::value const& matrices);
 [[=ScriptFn{"ObjShader_SetVector", true}]] void
   Func_ObjShader_SetVector(int id, std::wstring parameter, double x, double y, double z, double w);
 [[=ScriptFn{"ObjShader_SetFloat", true}]] void Func_ObjShader_SetFloat(int id, std::wstring parameter, float vValue);
 [[=ScriptFn{
   "ObjShader_SetFloatArray"
 }]] void Func_ObjShader_SetFloatArray(int id, std::wstring parameter, gstd::value const& values);
 [[=ScriptFn{
   "ObjShader_SetTexture"
 }]] void Func_ObjShader_SetTexture(int id, std::wstring parameter, std::wstring path);
 [[=ScriptFn{"ObjPrim_Create", true}]] int            Func_ObjPrimitive_Create(int type);
 [[=ScriptFn{"ObjPrim_SetPrimitiveType", true}]] void Func_ObjPrimitive_SetPrimitiveType(int id, int primitive);
 [[=ScriptFn{"ObjPrim_SetVertexCount", true}]] void   Func_ObjPrimitive_SetVertexCount(int id, int count);
 [[=ScriptFn{"ObjPrim_SetTexture", true}]] void       Func_ObjPrimitive_SetTexture(int id, gstd::value const& path);
 [[=ScriptFn{"ObjPrim_GetVertexCount", true}]] int    Func_ObjPrimitive_GetVertexCount(int id);
 [[=ScriptFn{"ObjPrim_SetVertexPosition", true, gstd::NumericBinding::vertex}]] void
   Func_ObjPrimitive_SetVertexPosition(int id, int index, double x, double y, double z);
 [[=ScriptFn{"ObjPrim_SetVertexUV", true}]] void Func_ObjPrimitive_SetVertexUV(int id, int index, double u, double v);
 [[=ScriptFn{"ObjPrim_SetVertexUVT", true}]] void
   Func_ObjPrimitive_SetVertexUVT(int id, int index, double u, double v);
 [[=ScriptFn{"ObjPrim_SetVertexColor", true}]] void
   Func_ObjPrimitive_SetVertexColor(int id, int index, int red, int green, int blue);
 [[=ScriptFn{"ObjPrim_SetVertexAlpha", true}]] void Func_ObjPrimitive_SetVertexAlpha(int id, int index, int alpha);
 [[=ScriptFn{"ObjPrim_GetVertexPosition", true}]] std::vector<double>
   Func_ObjPrimitive_GetVertexPosition(int id, int index);
 [[=ScriptFn{"ObjSprite2D_SetSourceRect", true}]] void
   Func_ObjSprite2D_SetSourceRect(int id, double left, double top, double right, double bottom);
 [[=ScriptFn{"ObjSprite2D_SetDestRect", true}]] void
   Func_ObjSprite2D_SetDestRect(int id, double left, double top, double right, double bottom);
 [[=ScriptFn{"ObjSprite2D_SetDestCenter", true}]] void Func_ObjSprite2D_SetDestCenter(int id);
 [[=ScriptFn{"ObjSpriteList2D_SetSourceRect", true}]] void
   Func_ObjSpriteList2D_SetSourceRect(int id, double left, double top, double right, double bottom);
 [[=ScriptFn{"ObjSpriteList2D_SetDestRect", true}]] void
   Func_ObjSpriteList2D_SetDestRect(int id, double left, double top, double right, double bottom);
 [[=ScriptFn{"ObjSpriteList2D_SetDestCenter", true}]] void    Func_ObjSpriteList2D_SetDestCenter(int id);
 [[=ScriptFn{"ObjSpriteList2D_AddVertex", true}]] void        Func_ObjSpriteList2D_AddVertex(int id);
 [[=ScriptFn{"ObjSpriteList2D_CloseVertex", true}]] void      Func_ObjSpriteList2D_CloseVertex(int id);
 [[=ScriptFn{"ObjSpriteList2D_ClearVertexCount", true}]] void Func_ObjSpriteList2D_ClearVertexCount(int id);
 [[=ScriptFn{"ObjSprite3D_SetSourceRect", true}]] void
   Func_ObjSprite3D_SetSourceRect(int id, double left, double top, double right, double bottom);
 [[=ScriptFn{"ObjSprite3D_SetDestRect", true}]] void
   Func_ObjSprite3D_SetDestRect(int id, double left, double top, double right, double bottom);
 [[=ScriptFn{"ObjSprite3D_SetSourceDestRect", true}]] void
   Func_ObjSprite3D_SetSourceDestRect(int id, double left, double top, double right, double bottom);
 [[=ScriptFn{"ObjSprite3D_SetBillboard", true}]] void Func_ObjSprite3D_SetBillboard(int id, bool bEnable);
 [[=ScriptFn{"ObjTrajectory3D_SetInitialPoint"}]] void
   Func_ObjTrajectory3D_SetInitialPoint(int id, double x1, double y1, double z1, double x2, double y2, double z2);
 [[=ScriptFn{
   "ObjTrajectory3D_SetAlphaVariation"
 }]] void                                       Func_ObjTrajectory3D_SetAlphaVariation(int id, double variation);
 [[=ScriptFn{
   "ObjTrajectory3D_SetComplementCount"
 }]] void                                       Func_ObjTrajectory3D_SetComplementCount(int id, double count);
 [[=ScriptFn{"ObjMesh_Create"}]] int           Func_ObjMesh_Create();
 [[=ScriptFn{"ObjMesh_Load"}]] gstd::value     Func_ObjMesh_Load(gstd::script_machine& vm, int id, std::wstring path);
 [[=ScriptFn{"ObjMesh_SetColor"}]] void        Func_ObjMesh_SetColor(int id, double red, double green, double blue);
 [[=ScriptFn{"ObjMesh_SetAlpha"}]] void        Func_ObjMesh_SetAlpha(int id, double alpha);
 [[=ScriptFn{"ObjMesh_SetAnimation"}]] void    Func_ObjMesh_SetAnimation(int id, std::wstring anime, double frame);
 [[=ScriptFn{"ObjMesh_SetCoordinate2D"}]] void Func_ObjMesh_SetCoordinate2D(int id, bool bEnable);
 [[=ScriptFn{"ObjMesh_GetPath"}]] std::wstring Func_ObjMesh_GetPath(int id);
 [[=ScriptFn{"ObjText_Create"}]] int           Func_ObjText_Create();
 [[=ScriptFn{"ObjText_SetText"}]] void         Func_ObjText_SetText(int id, std::wstring wstr);
 [[=ScriptFn{"ObjText_SetFontType"}]] void     Func_ObjText_SetFontType(int id, std::wstring wstr);
 [[=ScriptFn{"ObjText_SetFontSize"}]] void     Func_ObjText_SetFontSize(int id, int size);
 [[=ScriptFn{"ObjText_SetFontBold"}]] void     Func_ObjText_SetFontBold(int id, bool bBold);
 [[=ScriptFn{"ObjText_SetFontColorTop"}]] void Func_ObjText_SetFontColorTop(int id, int r, int g, int b);
 [[=ScriptFn{"ObjText_SetFontColorBottom"}]] void Func_ObjText_SetFontColorBottom(int id, int r, int g, int b);
 [[=ScriptFn{"ObjText_SetFontBorderWidth"}]] void Func_ObjText_SetFontBorderWidth(int id, int width);
 [[=ScriptFn{"ObjText_SetFontBorderType"}]] void  Func_ObjText_SetFontBorderType(int id, int type);
 [[=ScriptFn{"ObjText_SetFontBorderColor"}]] void Func_ObjText_SetFontBorderColor(int id, int r, int g, int b);
 [[=ScriptFn{"ObjText_SetMaxWidth"}]] void        Func_ObjText_SetMaxWidth(int id, int width);
 [[=ScriptFn{"ObjText_SetMaxHeight"}]] void       Func_ObjText_SetMaxHeight(int id, int height);
 [[=ScriptFn{"ObjText_SetLinePitch"}]] void       Func_ObjText_SetLinePitch(int id, int pitch);
 [[=ScriptFn{"ObjText_SetSidePitch"}]] void       Func_ObjText_SetSidePitch(int id, int pitch);
 [[=ScriptFn{"ObjText_SetVertexColor"}]] void     Func_ObjText_SetVertexColor(int id, int a, int r, int g, int b);
 [[=ScriptFn{"ObjText_SetTransCenter"}]] void     Func_ObjText_SetTransCenter(int id, double centerX, double centerY);
 [[=ScriptFn{"ObjText_SetAutoTransCenter"}]] void Func_ObjText_SetAutoTransCenter(int id, bool bAutoCenter);
 [[=ScriptFn{"ObjText_SetHorizontalAlignment"}]] void  Func_ObjText_SetHorizontalAlignment(int id, int align);
 [[=ScriptFn{"ObjText_SetSyntacticAnalysis"}]] void    Func_ObjText_SetSyntacticAnalysis(int id, bool bEnable);
 [[=ScriptFn{"ObjText_GetTextLength"}]] gstd::value    Func_ObjText_GetTextLength(gstd::script_machine& vm, int id);
 [[=ScriptFn{"ObjText_GetTextLengthCU"}]] gstd::value  Func_ObjText_GetTextLengthCU(gstd::script_machine& vm, int id);
 [[=ScriptFn{"ObjText_GetTextLengthCUL"}]] gstd::value Func_ObjText_GetTextLengthCUL(int id);
 [[=ScriptFn{"ObjText_GetTotalWidth"}]] gstd::value    Func_ObjText_GetTotalWidth(gstd::script_machine& vm, int id);
 [[=ScriptFn{"ObjText_GetTotalHeight"}]] gstd::value   Func_ObjText_GetTotalHeight(gstd::script_machine& vm, int id);
 [[=ScriptFn{"ObjSound_Create"}]] int                  Func_ObjSound_Create();
 [[=ScriptFn{"ObjSound_Load"}]] gstd::value   Func_ObjSound_Load(gstd::script_machine& vm, int id, std::wstring path);
 [[=ScriptFn{"ObjSound_Play"}]] void          Func_ObjSound_Play(int id);
 [[=ScriptFn{"ObjSound_Stop"}]] void          Func_ObjSound_Stop(int id);
 [[=ScriptFn{"ObjSound_SetVolumeRate"}]] void Func_ObjSound_SetVolumeRate(int id, double rate);
 [[=ScriptFn{"ObjSound_SetPanRate"}]] void    Func_ObjSound_SetPanRate(int id, double rate);
 [[=ScriptFn{"ObjSound_SetFade"}]] void       Func_ObjSound_SetFade(int id, double fade);
 [[=ScriptFn{"ObjSound_SetLoopEnable"}]] void Func_ObjSound_SetLoopEnable(int id, bool bLoop);
 [[=ScriptFn{"ObjSound_SetLoopTime"}]] void   Func_ObjSound_SetLoopTime(int id, double startTime, double endTime);
 [[=ScriptFn{
   "ObjSound_SetLoopSampleCount"
 }]] void Func_ObjSound_SetLoopSampleCount(int id, double startSample, double endSample);
 [[=ScriptFn{"ObjSound_SetRestartEnable"}]] void     Func_ObjSound_SetRestartEnable(int id, bool bRestart);
 [[=ScriptFn{"ObjSound_SetSoundDivision"}]] void     Func_ObjSound_SetSoundDivision(int id, int div);
 [[=ScriptFn{"ObjSound_IsPlaying"}]] gstd::value     Func_ObjSound_IsPlaying(gstd::script_machine& vm, int id);
 [[=ScriptFn{"ObjSound_GetVolumeRate"}]] gstd::value Func_ObjSound_GetVolumeRate(gstd::script_machine& vm, int id);
 [[=ScriptFn{"ObjFile_Create"}]] int                 Func_ObjFile_Create(int type);
 [[=ScriptFn{"ObjFile_Open"}]] bool                  Func_ObjFile_Open(int id, std::wstring path);
 [[=ScriptFn{"ObjFile_OpenNW"}]] bool                Func_ObjFile_OpenNW(int id, std::wstring path);
 [[=ScriptFn{"ObjFile_Store"}]] gstd::value          Func_ObjFile_Store(gstd::script_machine& vm, int id);
 [[=ScriptFn{"ObjFile_GetSize"}]] double             Func_ObjFile_GetSize(int id);
 [[=ScriptFn{"ObjFileT_GetLineCount"}]] double       Func_ObjFileT_GetLineCount(int id);
 [[=ScriptFn{"ObjFileT_GetLineText"}]] std::wstring  Func_ObjFileT_GetLineText(int id, int pos);
 [[=ScriptFn{
   "ObjFileT_SplitLineText"
 }]] gstd::value Func_ObjFileT_SplitLineText(gstd::script_machine& vm, int id, int pos, std::wstring delimiter);
 [[=ScriptFn{"ObjFileT_AddLine"}]] void            Func_ObjFileT_AddLine(int id, std::wstring line);
 [[=ScriptFn{"ObjFileT_ClearLine"}]] void          Func_ObjFileT_ClearLine(int id);
 [[=ScriptFn{"ObjFileB_SetByteOrder"}]] void       Func_ObjFileB_SetByteOrder(int id, int order);
 [[=ScriptFn{"ObjFileB_SetCharacterCode"}]] void   Func_ObjFileB_SetCharacterCode(int id, double encoding);
 [[=ScriptFn{"ObjFileB_GetPointer"}]] double       Func_ObjFileB_GetPointer(int id);
 [[=ScriptFn{"ObjFileB_Seek"}]] void               Func_ObjFileB_Seek(int id, int pos);
 [[=ScriptFn{"ObjFileB_ReadBoolean"}]] gstd::value Func_ObjFileB_ReadBoolean(gstd::script_machine& vm, int id);
 [[=ScriptFn{"ObjFileB_ReadByte"}]] double         Func_ObjFileB_ReadByte(int id);
 [[=ScriptFn{"ObjFileB_ReadShort"}]] double        Func_ObjFileB_ReadShort(int id);
 [[=ScriptFn{"ObjFileB_ReadInteger"}]] double      Func_ObjFileB_ReadInteger(int id);
 [[=ScriptFn{"ObjFileB_ReadLong"}]] double         Func_ObjFileB_ReadLong(int id);
 [[=ScriptFn{"ObjFileB_ReadFloat"}]] double        Func_ObjFileB_ReadFloat(int id);
 [[=ScriptFn{"ObjFileB_ReadDouble"}]] double       Func_ObjFileB_ReadDouble(int id);
 [[=ScriptFn{"ObjFileB_ReadString"}]] std::wstring Func_ObjFileB_ReadString(int id, int readSize);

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

	//リソース
	std::map<std::wstring, gstd::ref_count_ptr<Texture>> mapTexture_;
    static constexpr std::size_t kMaxTexturePathCache = 256;
    struct TexturePathEntry {
        std::wstring raw;
        std::wstring canonical;
        std::uint64_t script_version{};
        std::uint64_t manager_version{};
        std::weak_ptr<TextureData> cached;
    };
    gstd::value last_texture_key_;
    TexturePathEntry* last_texture_path_{};
    std::uint64_t mapTextureVersion_{1};
    std::map<std::u32string, TexturePathEntry, std::less<>> texturePaths_;
	std::map<std::wstring, gstd::ref_count_ptr<SoundPlayer>> mapSoundPlayer_;
	std::map<std::wstring, gstd::ref_count_ptr<DxMesh>> mapMesh_;

	void _ClearResource();
	gstd::ref_count_ptr<Texture> _GetTexture(std::wstring name);
};

} // namespace directx

#endif
