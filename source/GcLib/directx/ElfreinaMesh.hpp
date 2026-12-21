#ifndef __DIRECTX_ElfreinaMeshData__
#define __DIRECTX_ElfreinaMeshData__

#include "RenderObject.hpp"
import dnc.engine.mesh.elfreina;

namespace directx {

class RenderObjectElfreinaBlock;
/**********************************************************
//ElfreinaMesh
**********************************************************/
class ElfreinaMesh;
class ElfreinaMeshData : public DxMeshData {
	friend ElfreinaMesh;

public:
	class Material;
	class Mesh;
public:
	ElfreinaMeshData();
	~ElfreinaMeshData();
	bool CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader);

protected:
	std::wstring path_;
	std::vector<gstd::ref_count_ptr<Mesh>> mesh_;
    engine::mesh::Elfreina model_;
};
class ElfreinaMeshData::Material {
	friend ElfreinaMeshData;
	friend ElfreinaMeshData::Mesh;
	friend RenderObjectElfreinaBlock;

public:
	Material(){};
	virtual ~Material(){};

protected:
	std::wstring name_;
	::Material mat_;
	gstd::ref_count_ptr<Texture> texture_;
};
class ElfreinaMeshData::Mesh : public RenderObjectB4NX {
	friend ElfreinaMeshData;
	friend RenderObjectElfreinaBlock;

public:
	Mesh();
	virtual ~Mesh();
	virtual void Render();
	gstd::ref_count_ptr<RenderBlock> CreateRenderBlock();

protected:
	std::wstring name_;
	gstd::ref_count_ptr<Material> material_;
	int indexWeightForCalucZValue_;

};
class RenderObjectElfreinaBlock : public RenderObjectB2NXBlock {
public:
	~RenderObjectElfreinaBlock();
	virtual bool IsTranslucent();
	virtual void CalculateZValue();
};

class ElfreinaMesh : public DxMesh {
public:
	ElfreinaMesh() {}
	virtual ~ElfreinaMesh() {}
	virtual bool CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader);
	virtual bool CreateFromFileInLoadThread(std::wstring path);
	virtual std::wstring GetPath();
	virtual void Render();
	virtual void Render(std::wstring nameAnime, int time);

	gstd::ref_count_ptr<RenderBlocks> CreateRenderBlocks();
	gstd::ref_count_ptr<RenderBlocks> CreateRenderBlocks(std::wstring nameAnime, double time);

	gstd::ref_count_ptr<Matrices> CreateAnimationMatrix(std::wstring nameAnime, double time);
	virtual woo::Mat4 GetAnimationMatrix(std::wstring nameAnime, double time, std::wstring nameBone);
};

} // namespace directx

#endif
