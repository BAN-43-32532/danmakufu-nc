#ifndef __DIRECTX_RENDEROBJECT__
#define __DIRECTX_RENDEROBJECT__

#include "DxConstant.hpp"
#include "DxUtility.hpp"
#include "Shader.hpp"
#include "Texture.hpp"

import dnc.engine.geometry;
namespace directx {

class RenderObjectBase;
class RenderManager;
/**********************************************************
//FVF頂点フォーマット
//http://msdn.microsoft.com/ja-jp/library/cc324487.aspx
**********************************************************/
struct VERTEX_TL {
	//座標3D変換済み、ライティング済み
	VERTEX_TL() {}
	VERTEX_TL(woo::Vec4 pos, D3DCOLOR dcol)
		: position(pos)
		, diffuse_color(dcol)
	{
	}
	woo::Vec4 position;
	D3DCOLOR diffuse_color;

};

using VERTEX_TLX = engine::session::TransformedVertex;

struct VERTEX_L {
	//ライティング済み
	VERTEX_L() {}
	VERTEX_L(const woo::Vec3& pos, const D3DCOLOR& col)
		: position(pos)
		, diffuse_color(col)
	{
	}
	woo::Vec3 position;
	D3DCOLOR diffuse_color;

};

using VERTEX_LX = engine::session::LitVertex;

struct VERTEX_N {
	//未ライティング
	VERTEX_N() {}
	VERTEX_N(woo::Vec3 pos, woo::Vec3 n)
		: position(pos)
		, normal(n)
	{
	}
	woo::Vec3 position;
	woo::Vec3 normal;

};

using VERTEX_NX = engine::session::NormalVertex;

struct VERTEX_NXG {
	VERTEX_NXG() {}
	VERTEX_NXG(woo::Vec3& pos, woo::Vec3& n, woo::Vec2& tc)
		: position(pos)
		, normal(n)
		, texcoord(tc)
	{
	}
	woo::Vec3 position;
	float blend[3];
	woo::Vec3 normal;
	woo::Vec2 texcoord;

};

struct VERTEX_B1NX {
	//未ライティング、テクスチャ有り、頂点ブレンド1
	VERTEX_B1NX() {}
	VERTEX_B1NX(woo::Vec3& pos, DWORD bi, woo::Vec3& n, woo::Vec2& tc)
		: position(pos)
		, normal(n)
		, texcoord(tc)
	{
		blendIndex = bi;
	}
	woo::Vec3 position;
	DWORD blendIndex;
	woo::Vec3 normal;
	woo::Vec2 texcoord;

};

struct VERTEX_B2NX {
	//未ライティング、テクスチャ有り、頂点ブレンド2
	VERTEX_B2NX() {}
	VERTEX_B2NX(woo::Vec3& pos, float rate, BYTE index1, BYTE index2, woo::Vec3& n, woo::Vec2& tc)
		: position(pos)
		, normal(n)
		, texcoord(tc)
	{
		blendRate = rate;
		gstd::BitAccess::SetByte(blendIndex, 0, index1);
		gstd::BitAccess::SetByte(blendIndex, 8, index2);
	}
	woo::Vec3 position;
	float blendRate;
	DWORD blendIndex;
	woo::Vec3 normal;
	woo::Vec2 texcoord;

};

struct VERTEX_B4NX {
	//未ライティング、テクスチャ有り、頂点ブレンド4
	VERTEX_B4NX() {}
	VERTEX_B4NX(woo::Vec3& pos, float rate[3], BYTE index[4], woo::Vec3& n, woo::Vec2& tc)
		: position(pos)
		, normal(n)
		, texcoord(tc)
	{
		for (int iRate = 0; iRate < 3; iRate++)
			blendRate[iRate] = rate[iRate];
		for (int iIndex = 0; iIndex < 4; iIndex++)
			gstd::BitAccess::SetByte(blendIndex, 8 * iIndex, index[iIndex]);
	}
	woo::Vec3 position;
	float blendRate[3];
	DWORD blendIndex;
	woo::Vec3 normal;
	woo::Vec2 texcoord;

};

class RenderStateFunction;
class RenderBlock;
class RenderObject;

/**********************************************************
//RenderBlock
**********************************************************/
class RenderBlock {
public:
	RenderBlock();
	virtual ~RenderBlock();
	void SetRenderFunction(gstd::ref_count_ptr<RenderStateFunction> func) { func_ = func; }
	virtual void Render();

	virtual void CalculateZValue() = 0;
	float GetZValue() { return posSortKey_; }
	void SetZValue(float pos) { posSortKey_ = pos; }
	virtual bool IsTranslucent() = 0; //Zソート対象に使用

	void SetRenderObject(gstd::ref_count_ptr<RenderObject> obj) { obj_ = obj; }
	gstd::ref_count_ptr<RenderObject> GetRenderObject() { return obj_; }
	void SetPosition(woo::Vec3& pos) { position_ = pos; }
	void SetAngle(woo::Vec3& angle) { angle_ = angle; }
	void SetScale(woo::Vec3& scale) { scale_ = scale; }

protected:
	float posSortKey_;
	gstd::ref_count_ptr<RenderStateFunction> func_;
	gstd::ref_count_ptr<RenderObject> obj_;

	woo::Vec3 position_; //移動先座標
	woo::Vec3 angle_; //回転角度
	woo::Vec3 scale_; //拡大率
};

class RenderBlocks {
public:
	RenderBlocks(){};
	virtual ~RenderBlocks(){};
	void Add(gstd::ref_count_ptr<RenderBlock> block) { listBlock_.push_back(block); }
	std::list<gstd::ref_count_ptr<RenderBlock>>& GetList() { return listBlock_; }

protected:
	std::list<gstd::ref_count_ptr<RenderBlock>> listBlock_;
};

/**********************************************************
//RenderManager
//レンダリング管理
//3D不透明オブジェクト
//3D半透明オブジェクトZソート順
//2Dオブジェクト
//順に描画する
**********************************************************/
class RenderManager {
	class ComparatorRenderBlockTranslucent;

public:
	RenderManager();
	virtual ~RenderManager();
	virtual void Render();
	void AddBlock(gstd::ref_count_ptr<RenderBlock> block);
	void AddBlock(gstd::ref_count_ptr<RenderBlocks> blocks);

protected:
	std::list<gstd::ref_count_ptr<RenderBlock>> listBlockOpaque_;
	std::list<gstd::ref_count_ptr<RenderBlock>> listBlockTranslucent_;
};

class RenderManager::ComparatorRenderBlockTranslucent {
public:
	bool operator()(gstd::ref_count_ptr<RenderBlock> l, gstd::ref_count_ptr<RenderBlock> r)
	{
		return l->GetZValue() > r->GetZValue();
	}
};

/**********************************************************
//RenderStateFunction
**********************************************************/
class RenderStateFunction {
	friend RenderObjectBase;

public:
	RenderStateFunction();
	virtual ~RenderStateFunction();
	void CallRenderStateFunction();

	//レンダリングステート設定(RenderManager用)
	void SetLightingEnable(bool bEnable); //ライティング
	void SetCullingMode(DWORD mode); //カリング
	void SetZBufferEnable(bool bEnable); //Zバッファ参照
	void SetZWriteEnalbe(bool bEnable); //Zバッファ書き込み
	void SetBlendMode(DWORD mode, int stage = 0);
	void SetTextureFilter(DWORD mode, int stage = 0);

private:
	enum FUNC_TYPE {
		FUNC_LIGHTING,
		FUNC_CULLING,
		FUNC_ZBUFFER_ENABLE,
		FUNC_ZBUFFER_WRITE_ENABLE,
		FUNC_BLEND,
		FUNC_TEXTURE_FILTER,
	};

	std::map<FUNC_TYPE, gstd::ref_count_ptr<gstd::ByteBuffer>> mapFuncRenderState_;
};

class Matrices {
public:
	Matrices(){};
	virtual ~Matrices(){};
	void SetSize(int size)
	{
		matrix_.resize(size);
		for (int iMat = 0; iMat < size; iMat++) {
			woo::identity(&matrix_[iMat]);
		}
	}
	int GetSize() { return matrix_.size(); }
	void SetMatrix(int index, const woo::Mat4& mat) { matrix_[index] = mat; }
	woo::Mat4& GetMatrix(int index) { return matrix_[index]; }

private:
	std::vector<woo::Mat4> matrix_;
};

/**********************************************************
//RenderObject
//レンダリングオブジェクト
//描画の最小単位
//RenderManagerに登録して描画してもらう
//(直接描画も可能)
**********************************************************/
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
	virtual void SetVertexCount(int count)
	{
		vertex_.SetSize(count * strideVertexStreamZero_);
		ZeroMemory(vertex_.GetPointer(), vertex_.GetSize());
	}
	virtual int GetVertexCount() { return vertex_.GetSize() / strideVertexStreamZero_; }
	virtual void SetVertexIndicies(std::vector<short>& indecies) { vertexIndices_ = indecies; }
	gstd::ByteBuffer* GetVertexPointer() { return &vertex_; }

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
	int strideVertexStreamZero_; //1頂点のサイズ
	gstd::ByteBuffer vertex_; //頂点
	std::vector<short> vertexIndices_;
	std::array<gstd::ref_count_ptr<Texture>,1> texture_{}; //テクスチャ
	woo::Vec3 posWeightCenter_; //重心

	//シェーダ用



	bool bCoordinate2D_; //2D座標指定
	gstd::ref_count_ptr<Shader> shader_;



	int _GetPrimitiveCount();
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
    RenderObjectTLX(){strideVertexStreamZero_=sizeof(VERTEX_TLX);}
    void Render() override;
    void SetVertexCount(int n) override {buffer_.set_vertex_count(n);}
    int GetVertexCount() override {return buffer_.vertex_count();}
    void SetVertexIndicies(std::vector<short>& indices) override {buffer_.indices=indices;}
    // Stage streams still grow the base byte buffer directly.
    VERTEX_TLX* GetVertex(int i){
        if(!vertex_.GetSize())return buffer_.vertex(i);
        if(i<0 || i>=vertex_.GetSize()/strideVertexStreamZero_)return nullptr;
        return reinterpret_cast<VERTEX_TLX*>(vertex_.GetPointer(i*strideVertexStreamZero_));
    }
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
    RenderObjectLX(){strideVertexStreamZero_=sizeof(VERTEX_LX);}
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
    RenderObjectNX(){strideVertexStreamZero_=sizeof(VERTEX_NX);}
    void Render() override;
    void SetVertexCount(int n) override {buffer_.set_vertex_count(n);
        // Retain the byte view used by the mesh loader.
        auto data=buffer_.vertices();
        vertex_.Attach(reinterpret_cast<char*>(data.data()),int(data.size_bytes()));
        vertex_.SetSize(int(data.size_bytes()));}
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
/**********************************************************
//RenderObjectBNX
//頂点ブレンド
//法線有り
//テクスチャ有り
**********************************************************/
class RenderObjectBNX : public RenderObject {
public:
using Vertex=gfx::SkinVertex;
std::vector<Vertex> skin;

public:
	RenderObjectBNX();
	~RenderObjectBNX();
	virtual void InitializeVertexBuffer();
	virtual void Render();

	//描画用設定
	void SetMatrix(gstd::ref_count_ptr<Matrices> matrix) { matrix_ = matrix; }
	void SetColor(D3DCOLOR color) { color_ = color; }

protected:
	gstd::ref_count_ptr<Matrices> matrix_;
	D3DCOLOR color_;
	Material materialBNX_;

	virtual void _CopyVertexBufferOnInitialize() = 0;
};

class RenderObjectBNXBlock : public RenderBlock {
public:
	void SetMatrix(gstd::ref_count_ptr<Matrices> matrix) { matrix_ = matrix; }
	void SetColor(D3DCOLOR color) { color_ = color; }
	bool IsTranslucent() { return ColorAccess::GetColorA(color_) != 255; }

protected:
	gstd::ref_count_ptr<Matrices> matrix_;
	D3DCOLOR color_;
};

/**********************************************************
//RenderObjectB2NX
//頂点ブレンド2
//法線有り
//テクスチャ有り
**********************************************************/
class RenderObjectB2NX : public RenderObjectBNX {
public:
	RenderObjectB2NX();
	~RenderObjectB2NX();

	virtual void CalculateWeightCenter();

	//頂点設定
	VERTEX_B2NX* GetVertex(int index);
	void SetVertex(int index, VERTEX_B2NX& vertex);
	void SetVertexPosition(int index, float x, float y, float z);
	void SetVertexUV(int index, float u, float v);
	void SetVertexBlend(int index, int pos, BYTE indexBlend, float rate);
	void SetVertexNormal(int index, float x, float y, float z);

protected:
	virtual void _CopyVertexBufferOnInitialize();
};

class RenderObjectB2NXBlock : public RenderObjectBNXBlock {
public:
	RenderObjectB2NXBlock();
	virtual ~RenderObjectB2NXBlock();
	virtual void Render();
};

/**********************************************************
//RenderObjectB4NX
//頂点ブレンド4
//法線有り
//テクスチャ有り
**********************************************************/
class RenderObjectB4NX : public RenderObjectBNX {
public:
	RenderObjectB4NX();
	~RenderObjectB4NX();

	virtual void CalculateWeightCenter();

	//頂点設定
	VERTEX_B4NX* GetVertex(int index);
	void SetVertex(int index, VERTEX_B4NX& vertex);
	void SetVertexPosition(int index, float x, float y, float z);
	void SetVertexUV(int index, float u, float v);
	void SetVertexBlend(int index, int pos, BYTE indexBlend, float rate);
	void SetVertexNormal(int index, float x, float y, float z);

protected:
	virtual void _CopyVertexBufferOnInitialize();
};

class RenderObjectB4NXBlock : public RenderObjectBNXBlock {
public:
	RenderObjectB4NXBlock();
	virtual ~RenderObjectB4NXBlock();
	virtual void Render();
};

/**********************************************************
//Sprite2D
//矩形スプライト
**********************************************************/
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
enum {
	MESH_ELFREINA,
	MESH_METASEQUOIA,
};

class DxMeshManager;
class DxMeshData {
public:
	friend DxMeshManager;

public:
	DxMeshData();
	virtual ~DxMeshData();
	void SetName(std::wstring name) { name_ = name; }
	std::wstring& GetName() { return name_; }
	virtual bool CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader) = 0;

protected:
	std::wstring name_;
	DxMeshManager* manager_;
	std::atomic<bool> bLoad_{};
};
class DxMesh : public gstd::FileManager::LoadObject {
public:
	friend DxMeshManager;

public:
	DxMesh();
	virtual ~DxMesh();
	virtual void Release();
	bool CreateFromFile(std::wstring path);
	virtual bool CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader) = 0;
	virtual bool CreateFromFileInLoadThread(std::wstring path, int type);
	virtual bool CreateFromFileInLoadThread(std::wstring path) = 0;
	virtual std::wstring GetPath() = 0;

	virtual void Render() = 0;
	virtual void Render(std::wstring nameAnime, int time) { Render(); }
	void SetPosition(woo::Vec3 pos) { position_ = pos; }
	void SetPosition(float x, float y, float z)
	{
		position_.x = x;
		position_.y = y;
		position_.z = z;
	}
	void SetX(float x) { position_.x = x; }
	void SetY(float y) { position_.y = y; }
	void SetZ(float z) { position_.z = z; }
	void SetAngle(woo::Vec3 angle) { angle_ = angle; }
	void SetAngleXYZ(float angx = 0.0f, float angy = 0.0f, float angz = 0.0f)
	{
		angle_.x = angx;
		angle_.y = angy;
		angle_.z = angz;
	}
	void SetScale(woo::Vec3 scale) { scale_ = scale; }
	void SetScaleXYZ(float sx = 1.0f, float sy = 1.0f, float sz = 1.0f)
	{
		scale_.x = sx;
		scale_.y = sy;
		scale_.z = sz;
	}

	void SetColor(D3DCOLOR color) { color_ = color; }
	void SetColorRGB(D3DCOLOR color);
	void SetAlpha(int alpha);

	bool IsCoordinate2D() { return bCoordinate2D_; }
	void SetCoordinate2D(bool b) { bCoordinate2D_ = b; }

	gstd::ref_count_ptr<RenderBlocks> CreateRenderBlocks() { return NULL; }
	virtual woo::Mat4 GetAnimationMatrix(std::wstring nameAnime, double time, std::wstring nameBone)
	{
		woo::Mat4 mat;
		woo::identity(&mat);
		return mat;
	}
	gstd::ref_count_ptr<Shader> GetShader() { return shader_; }
	void SetShader(gstd::ref_count_ptr<Shader> shader) { shader_ = shader; }

protected:
	woo::Vec3 position_; //移動先座標
	woo::Vec3 angle_; //回転角度
	woo::Vec3 scale_; //拡大率
	D3DCOLOR color_;
	bool bCoordinate2D_; //2D座標指定
	gstd::ref_count_ptr<Shader> shader_;

	gstd::ref_count_ptr<DxMeshData> data_;
	gstd::ref_count_ptr<DxMeshData> _GetFromManager(std::wstring name);
	void _AddManager(std::wstring name, gstd::ref_count_ptr<DxMeshData> data);
};

/**********************************************************
//DxMeshManager
**********************************************************/
class DxMeshManager : public gstd::FileManager::LoadThreadListener {
	friend DxMeshData;
	friend DxMesh;

public:
	DxMeshManager();
	virtual ~DxMeshManager();
	static DxMeshManager* GetBase() { return thisBase_; }
	bool Initialize();
	gstd::CriticalSection& GetLock() { return lock_; }

	virtual void Clear();
	virtual void Add(std::wstring name, gstd::ref_count_ptr<DxMesh> mesh); //参照を保持します
	virtual void Release(std::wstring name); //保持している参照を解放します
	virtual bool IsDataExists(std::wstring name);

	gstd::ref_count_ptr<DxMesh> CreateFromFileInLoadThread(std::wstring path, int type);
	virtual void CallFromLoadThread(gstd::ref_count_ptr<gstd::FileManager::LoadThreadEvent> event);


protected:
	gstd::CriticalSection lock_;
	std::map<std::wstring, gstd::ref_count_ptr<DxMesh>> mapMesh_;
	std::map<std::wstring, gstd::ref_count_ptr<DxMeshData>> mapMeshData_;

	void _AddMeshData(std::wstring name, gstd::ref_count_ptr<DxMeshData> data);
	gstd::ref_count_ptr<DxMeshData> _GetMeshData(std::wstring name);
	void _ReleaseMeshData(std::wstring name);

private:
	static DxMeshManager* thisBase_;
};


} // namespace directx

#endif
