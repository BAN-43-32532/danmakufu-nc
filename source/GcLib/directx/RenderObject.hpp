#ifndef __DIRECTX_RENDEROBJECT__
#define __DIRECTX_RENDEROBJECT__

#include "DxConstant.hpp"
#include "DxUtility.hpp"
#include "Shader.hpp"
#include "Texture.hpp"

import dnc.engine.session.render_objects;
import dnc.engine.runtime.mesh_host;
namespace directx {

using VERTEX_TLX = engine::session::TransformedVertex;
using VERTEX_LX = engine::session::LitVertex;
using VERTEX_NX = engine::session::NormalVertex;
class RenderObject : public engine::session::Transform3D {
public:
	RenderObject();
	virtual ~RenderObject();
	virtual void Render() = 0;
	virtual void InitializeVertexBuffer() {}
	virtual void CalculateWeightCenter() {}
	woo::Vec3 GetWeightCenter() { return posWeightCenter_; }
	gstd::ref_count_ptr<Texture> GetTexture(int pos = 0) { return texture_[pos]; }

	void SetRalativeMatrix(woo::Mat4 mat) { matRelative_ = mat; }

	//頂点設定
	void SetPrimitiveType(D3DPRIMITIVETYPE type) { typePrimitive_ = type; }
    virtual void SetVertexCount(int count)=0;
    virtual int GetVertexCount()=0;
	virtual void SetVertexIndicies(std::vector<short>& indecies) { vertexIndices_ = indecies; }

	//描画用設定
	void SetPosition(woo::Vec3& pos) { position_ = pos; }
	void SetPosition(float x, float y, float z)
	{
		position_.x = x;
		position_.y = y;
		position_.z = z;
	}
	void SetX(float x) { position_.x = x; }
	void SetY(float y) { position_.y = y; }
	void SetZ(float z) { position_.z = z; }
	void SetAngle(woo::Vec3& angle) { angle_ = angle; }
	void SetAngleXYZ(float angx = 0.0f, float angy = 0.0f, float angz = 0.0f)
	{
		angle_.x = angx;
		angle_.y = angy;
		angle_.z = angz;
	}
	void SetScale(woo::Vec3& scale) { scale_ = scale; }
	void SetScaleXYZ(float sx = 1.0f, float sy = 1.0f, float sz = 1.0f)
	{
		scale_.x = sx;
		scale_.y = sy;
		scale_.z = sz;
	}
	void SetTexture(Texture* texture, int stage = 0); //テクスチャ設定
	void SetTexture(gstd::ref_count_ptr<Texture> texture, int stage = 0); //テクスチャ設定

	bool IsCoordinate2D() { return bCoordinate2D_; }
	void SetCoordinate2D(bool b) { bCoordinate2D_ = b; }

	gstd::ref_count_ptr<Shader> GetShader() { return shader_; }
	void SetShader(gstd::ref_count_ptr<Shader> shader) { shader_ = shader; }
	void BeginShader();
	void EndShader();

protected:
	D3DPRIMITIVETYPE typePrimitive_; //
	std::vector<short> vertexIndices_;
	int _GetPrimitiveCount();
	std::array<gstd::ref_count_ptr<Texture>,1> texture_{}; //テクスチャ
	woo::Vec3 posWeightCenter_{}; //重心

	//シェーダ用

	bool bCoordinate2D_; //2D座標指定
	gstd::ref_count_ptr<Shader> shader_;

	virtual woo::Mat4 _CreateWorldTransformMaxtrix(); //position_,angle_,scale_から作成
	void _SetCoordinate2dDeviceMatrix();
};

/**********************************************************
//RenderObjectTLX
//座標3D変換済み、ライティング済み、テクスチャ有り
//2D自由変形スプライト用
**********************************************************/
// Shared CPU transform for transformed/lit vertices. Multiplication order is visible at pixel boundaries.
class RenderObjectTLX : public RenderObject {
protected:
    engine::session::SpriteList2DBuffer buffer_;
public:
    void Render() override;
    void SetVertexCount(int n) override {buffer_.set_vertex_count(n);}
    int GetVertexCount() override {return buffer_.vertex_count();}
    void SetVertexIndicies(std::vector<short>& indices) override {buffer_.indices=indices;}
    VERTEX_TLX* GetVertex(int i){return buffer_.vertex(i);}
    void SetVertex(int i,VERTEX_TLX& v){if(auto* dest=GetVertex(i))*dest=v;}
    void SetVertexPosition(int i,float x,float y,float z=1,float w=1){buffer_.set_vertex_position(i,x,y,z,w);}
    void SetVertexUV(int i,float u,float v){buffer_.set_vertex_uv(i,u,v);}
    void SetVertexColor(int i,D3DCOLOR c){buffer_.set_vertex_color(i,c);}
    void SetVertexColorARGB(int i,int a,int r,int g,int b){SetVertexColor(i,engine::session::pack_argb(a,r,g,b));}
    void SetVertexAlpha(int i,int a){buffer_.set_vertex_alpha(i,a);}
    void SetVertexColorRGB(int i,int r,int g,int b){buffer_.set_vertex_rgb(i,r,g,b);}
    void SetColorRGB(D3DCOLOR c){buffer_.set_rgb(c);}
    void SetAlpha(int a){buffer_.set_alpha(a);}
    bool IsPermitCamera(){return bPermitCamera_;}
    void SetPermitCamera(bool on){bPermitCamera_=on;}
protected:
    bool bPermitCamera_{true};
    bool list_{};
public:
    bool item_quads{};
};

class RenderObjectLX : public RenderObject {
protected:
    engine::session::Sprite3DBuffer buffer_;
public:
    void Render() override;
    void SetVertexCount(int n) override {buffer_.set_vertex_count(n);}
    int GetVertexCount() override {return buffer_.vertex_count();}
    void SetVertexIndicies(std::vector<short>& indices) override {buffer_.indices=indices;}
    VERTEX_LX* GetVertex(int i){return buffer_.vertex(i);}
    void SetVertex(int i,VERTEX_LX& v){buffer_.set_vertex(i,v);}
    void SetVertexPosition(int i,float x,float y,float z){buffer_.set_vertex_position(i,x,y,z);}
    void SetVertexUV(int i,float u,float v){buffer_.set_vertex_uv(i,u,v);}
    void SetVertexColor(int i,D3DCOLOR c){buffer_.set_vertex_color(i,c);}
    void SetVertexColorARGB(int i,int a,int r,int g,int b){SetVertexColor(i,engine::session::pack_argb(a,r,g,b));}
    void SetVertexAlpha(int i,int a){buffer_.set_vertex_alpha(i,a);}
    void SetVertexColorRGB(int i,int r,int g,int b){buffer_.set_vertex_rgb(i,r,g,b);}
    void SetColorRGB(D3DCOLOR c){buffer_.set_rgb(c);}
    void SetAlpha(int a){buffer_.set_alpha(a);}
};

class RenderObjectNX : public RenderObject {
protected:
    engine::session::NormalPrimitive3D buffer_;
public:
    void Render() override;
    void SetVertexCount(int n) override {buffer_.set_vertex_count(n);}
    int GetVertexCount() override {return buffer_.vertex_count();}
    void SetVertexIndicies(std::vector<short>& indices) override {buffer_.indices=indices;}
    VERTEX_NX* GetVertex(int i){return buffer_.vertex(i);}
    void SetVertex(int i,VERTEX_NX& v){buffer_.set_vertex(i,v);}
    void SetVertexPosition(int i,float x,float y,float z){buffer_.set_vertex_position(i,x,y,z);}
    void SetVertexUV(int i,float u,float v){buffer_.set_vertex_uv(i,u,v);}
    void SetVertexNormal(int i,float x,float y,float z){buffer_.set_normal(i,{x,y,z});}
    void SetColor(D3DCOLOR color){color_=color;}
protected:
    D3DCOLOR color_{};
};
class Sprite2D : public RenderObjectTLX {
public:
	Sprite2D();
	~Sprite2D();
	void Copy(Sprite2D* src);
	void SetSourceRect(RECT_D& rcSrc);
	void SetDestinationRect(RECT_D& rcDest);
	void SetDestinationCenter();
	void SetVertex(RECT_D& rcSrc, RECT_D& rcDest, D3DCOLOR color = D3DCOLOR_ARGB(255, 255, 255, 255));

	RECT_D GetDestinationRect();
};

/**********************************************************
//SpriteList2D
//矩形スプライトリスト
**********************************************************/
class SpriteList2D : public RenderObjectTLX {
public:
    SpriteList2D(){list_=true;}
    void SetVertexCount(int count) override {
        auto n=buffer_.count;
        buffer_.set_vertex_count(count);
        buffer_.count=std::min(n,buffer_.count);
    }
    void ClearVertexCount(){buffer_.clear_vertex_count();}
    void AddVertex();
    void SetSourceRect(RECT_D& r){buffer_.source={r.left,r.top,r.right,r.bottom};}
    void SetDestinationRect(RECT_D& r){buffer_.destination={r.left,r.top,r.right,r.bottom};}
    void SetDestinationCenter(){if(texture_[0]!=NULL)buffer_.destination=engine::session::centered(buffer_.source);}
    D3DCOLOR GetColor(){return buffer_.color;}
    void SetColor(D3DCOLOR color){buffer_.color=color;}
    void CloseVertex(){buffer_.close_vertex(*this);}
};
/**********************************************************
//Sprite3D
//矩形スプライト
**********************************************************/
class Sprite3D : public RenderObjectLX {
public:
	Sprite3D();
	~Sprite3D();
	void SetSourceRect(RECT_D& rcSrc);
	void SetDestinationRect(RECT_D& rcDest);
	void SetVertex(RECT_D& rcSrc, RECT_D& rcDest, D3DCOLOR color = D3DCOLOR_ARGB(255, 255, 255, 255));
	void SetSourceDestRect(RECT_D& rcSrc);
	void SetVertex(RECT_D& rcSrc, D3DCOLOR color = D3DCOLOR_ARGB(255, 255, 255, 255));
	void SetBillboardEnable(bool bEnable) { bBillboard_ = bEnable; }

protected:
	bool bBillboard_;
	virtual woo::Mat4 _CreateWorldTransformMaxtrix();
};

/**********************************************************
//TrajectoryObject3D
//3D軌跡
**********************************************************/
class TrajectoryObject3D : public RenderObjectLX {
    engine::session::Trajectory3DBuffer trail_;
public:
    TrajectoryObject3D(){SetPrimitiveType(D3DPT_TRIANGLESTRIP);}
    virtual void Work(){trail_.advance();}
    void Render() override;
    void SetInitialLine(woo::Vec3 a,woo::Vec3 b){trail_.set_initial_line(a,b);}
    void AddPoint(woo::Mat4 mat){trail_.add_point(mat);}
    void SetAlphaVariation(int diff){trail_.decay=diff;}
    void SetComplementCount(int count){trail_.subdivisions=count;}
    void SetColor(D3DCOLOR color){trail_.color=color;}
protected:
    woo::Mat4 _CreateWorldTransformMaxtrix() override {return engine::math::identity();}
};

/**********************************************************
//DxMesh
**********************************************************/
class DxMesh : public engine::runtime::MeshInstance {
    bool skinned_{};
    std::wstring path_;
    gstd::ref_count_ptr<Shader> shader_;
public:
    explicit DxMesh(bool skinned);
    bool CreateFromFile(std::wstring path);
    void Render(std::wstring const& animation,int time);
    woo::Mat4 GetAnimationMatrix(std::wstring const& animation,double time,std::wstring const& name);
    std::wstring GetPath();
    void SetPosition(woo::Vec3 pos);
    void SetAngle(woo::Vec3 angle);
    void SetScale(woo::Vec3 scale);
    void SetColor(D3DCOLOR c);
    void SetCoordinate2D(bool enabled);
    bool IsCoordinate2D() const;
    void SetShader(gstd::ref_count_ptr<Shader> shader);
};
class DxMeshManager : public engine::runtime::MeshCatalog {
    static DxMeshManager* thisBase_;
public:
    static DxMeshManager* GetBase();
    virtual ~DxMeshManager();
    virtual bool Initialize();
};
}
#endif
