#include "MetasequoiaMesh.hpp"
import std;
#include "DirectGraphics.hpp"
#include "DxUtility.hpp"

import dnc.engine.mesh;

using namespace gstd;
using namespace directx;

/**********************************************************
//MetasequoiaMesh
**********************************************************/

//MetasequoiaMeshData
MetasequoiaMeshData::MetasequoiaMeshData()
{
}
MetasequoiaMeshData::~MetasequoiaMeshData()
{
}
bool MetasequoiaMeshData::CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader)
{
	path_ = reader->GetOriginalPath();
 auto const size = reader->GetFileSize();
 if (size <= 0) return false;
 std::vector<std::byte> bytes(size);
 if (reader->Read(bytes.data(), size) != bytes.size()) return false;
  auto model=engine::session::metasequoia(bytes,PathProperty::GetFileDirectory(path_));
 if (!model) {
  Logger::WriteError(L"MetasequoiaMesh: Failed to load mesh " + PathProperty::ReduceModuleDirectory(path_));
  return false;
 }
 material_.resize(model->materials.size());
 for (size_t i = 0; i < material_.size(); ++i) {
  auto& src = model->materials[i];
  auto* mat = new Material();
  material_[i] = mat;
  mat->name_ = std::move(src.name);
    mat->mat_=src.material;
    if(!src.path.empty()){
      mat->texture_=new Texture();
      if(!mat->texture_->CreateFromFile(src.path))mat->texture_=NULL;
    }
  }
  for(auto& batch:model->parts){
  auto* render = new RenderObject();
  obj_.push_back(render);
  if (batch.material >= 0) render->material_ = material_[batch.material];
    render->SetVertexCount(static_cast<int>(batch.vertices.size()));
    int i=0;
    for(auto& v:batch.vertices)render->SetVertex(i++,v);
 }
 return true;
}

//MetasequoiaMeshData::RenderObject
void MetasequoiaMeshData::RenderObject::Render()
{
	auto* device = &DirectGraphics::GetBase()->session;
	MetasequoiaMeshData::Material* material = material_.GetPointer();
	if (material != NULL) {
		if (material->texture_ != NULL)
			SetTexture(material->texture_);
		::Material tMaterial = ColorAccess::SetColor(material->mat_, color_);
		device->material=tMaterial;
	}

	RenderObjectNX::Render();
}

//MetasequoiaMesh
bool MetasequoiaMesh::CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader)
{
	bool res = false;
	{
		Lock lock(DxMeshManager::GetBase()->GetLock());
		if (data_ != NULL)
			Release();

		std::wstring name = reader->GetOriginalPath();

		data_ = _GetFromManager(name);
		if (data_ == NULL) {
			if (!reader->Open())
				return false;
			data_ = new MetasequoiaMeshData();
			data_->SetName(name);
			MetasequoiaMeshData* data = (MetasequoiaMeshData*)data_.GetPointer();
			res = data->CreateFromFileReader(reader);
			if (res) {
				Logger::WriteTop(StringUtility::Format(L"MetasequoiaMesh: Mesh loaded. [%s]", PathProperty::ReduceModuleDirectory(name).c_str()));
				_AddManager(name, data_);
			} else {
				data_ = NULL;
			}
		} else
			res = true;
	}
	return res;
}
bool MetasequoiaMesh::CreateFromFileInLoadThread(std::wstring path)
{
	return DxMesh::CreateFromFileInLoadThread(path, MESH_METASEQUOIA);
}
std::wstring MetasequoiaMesh::GetPath()
{
	if (data_ == NULL)
		return L"";
	return ((MetasequoiaMeshData*)data_.GetPointer())->path_;
}
void MetasequoiaMesh::Render()
{
	if (data_ == NULL)
		return;

	MetasequoiaMeshData* data = (MetasequoiaMeshData*)data_.GetPointer();

	while (!data->bLoad_) {
		::Sleep(1);
	}

	for (int iObj = 0; iObj < data->obj_.size(); iObj++) {
		MetasequoiaMeshData::RenderObject* obj = (MetasequoiaMeshData::RenderObject*)data->obj_[iObj].GetPointer();
		obj->SetShader(shader_);
		obj->SetPosition(position_);
		obj->SetAngle(angle_);
		obj->SetScale(scale_);
		obj->SetColor(color_);
		obj->SetCoordinate2D(bCoordinate2D_);
		obj->Render();
	}
}
std::vector<DxTriangle> MetasequoiaMesh::CreateIntersectionTriangles()
{
	std::vector<DxTriangle> res;
  if(data_==NULL)return res;
  auto* data=static_cast<MetasequoiaMeshData*>(data_.GetPointer());
  for(auto& obj:data->obj_){
    using engine::session::triangles;
    triangles(obj->GetVertexCount(),[&](int i){ return obj->GetVertex(i); },
      [&](auto const& tri){ res.emplace_back(tri[0],tri[1],tri[2]); });
  }
	return res;
}
