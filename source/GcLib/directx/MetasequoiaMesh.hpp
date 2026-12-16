#ifndef __DIRECTX_METASEQUOIAMESH__
#define __DIRECTX_METASEQUOIAMESH__

#include "RenderObject.hpp"

namespace directx {

/**********************************************************
//MetasequoiaMesh
**********************************************************/
class MetasequoiaMesh;
class MetasequoiaMeshData : public DxMeshData {
	friend MetasequoiaMesh;

public:
	class Material;
	class RenderObject;

public:
	MetasequoiaMeshData();
	~MetasequoiaMeshData();
	bool CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader);

protected:
	std::wstring path_;
	std::vector<gstd::ref_count_ptr<Material>> material_;
	std::vector<gstd::ref_count_ptr<RenderObject>> obj_;
};

class MetasequoiaMeshData::Material {
	friend MetasequoiaMeshData;
	friend MetasequoiaMeshData::RenderObject;

public:
	Material() { ZeroMemory(&mat_, sizeof(mat_)); };
	virtual ~Material(){};

protected:
	std::wstring name_; //材質名
	::Material mat_;
	gstd::ref_count_ptr<Texture> texture_; //模様マッピング 相対パス
	std::string pathTextureAlpha_; //透明マッピングの名前 相対パス(未使用)
	std::string pathTextureBump_; //凹凸マッピングの名前 相対パス(未使用)
};

class MetasequoiaMeshData::RenderObject : public RenderObjectNX {
	friend MetasequoiaMeshData;

public:
	RenderObject(){};
	virtual ~RenderObject(){};
	virtual void Render();

protected:
	gstd::ref_count_ptr<Material> material_;
};

class MetasequoiaMesh : public DxMesh {
protected:
public:
	MetasequoiaMesh() {}
	virtual ~MetasequoiaMesh() {}
	virtual bool CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader);
	virtual bool CreateFromFileInLoadThread(std::wstring path);
	virtual std::wstring GetPath();
	virtual void Render();

	std::vector<DxTriangle> CreateIntersectionTriangles();
};

} // namespace directx

#endif
