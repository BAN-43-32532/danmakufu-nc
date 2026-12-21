#include "ElfreinaMesh.hpp"
import std;
#include "DirectGraphics.hpp"
#include "DxUtility.hpp"

using namespace gstd;
using namespace directx;

/**********************************************************
//ElfreinaMesh
**********************************************************/
//ElfreinaMeshData
ElfreinaMeshData::ElfreinaMeshData()
{
}
ElfreinaMeshData::~ElfreinaMeshData()
{
}
bool ElfreinaMeshData::CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader)
{
	path_ = reader->GetOriginalPath();
	int size = reader->GetFileSize();
	if (size <= 0) return false;
  std::vector<char> textUtf8(size);
  if(reader->Read(textUtf8.data(),size)!=DWORD(size))return false;
  auto model = engine::mesh::parse_elfreina({textUtf8.data(),static_cast<size_t>(size)});
  if(!model){
    Logger::WriteError(StringUtility::Format(L"ElfreinaMesh: Failed to load mesh %s [Line=%d]",model.error().message.c_str(),model.error().line));
    return false;
  }
  model_=std::move(*model);
  std::vector<ref_count_ptr<Material>> materials;
  auto color=[](woo::Vec4 v){return D3DCOLORVALUE{v.x,v.y,v.z,v.w};};
  for(auto const& source:model_.materials){
    auto& mat=materials.emplace_back(new Material());
    mat->mat_={color(source.diffuse),color(source.ambient),color(source.specular),color(source.emissive),source.sharpness};
    if(!source.texture.empty()){
      mat->texture_=new Texture();
      if(!mat->texture_->CreateFromFile(PathProperty::GetFileDirectory(path_)+source.texture))mat->texture_=NULL;
    }
  }
  for(auto& source:model_.parts){
    auto& mesh=mesh_.emplace_back(new Mesh());
    mesh->material_=materials[source.material];
    mesh->indexWeightForCalucZValue_=static_cast<int>(source.depth_bone);
    mesh->SetVertexCount(static_cast<int>(source.vertices.size()));
    mesh->SetVertexIndicies(source.indices);
    int i=0;
    for(auto const& v:source.vertices){
      mesh->SetVertexPosition(i,v.position.x,v.position.y,v.position.z);
      mesh->SetVertexNormal(i,v.normal.x,v.normal.y,v.normal.z);
      mesh->SetVertexUV(i,v.uv.x,v.uv.y);
      int j=0;
      for(auto w:v.weights)mesh->SetVertexBlend(i,j++,w.bone,w.weight);
      ++i;
    }
    mesh->CalculateWeightCenter();
    mesh->InitializeVertexBuffer();
  }
  model_.parts.clear();
  model_.materials.clear();
  return true;
}

ElfreinaMeshData::Mesh::Mesh()
{
	SetPrimitiveType(D3DPT_TRIANGLELIST);
}
ElfreinaMeshData::Mesh::~Mesh()
{
}
void ElfreinaMeshData::Mesh::Render()
{
	auto* device = &DirectGraphics::GetBase()->session;
	ElfreinaMeshData::Material* material = material_.GetPointer();
	SetTexture(material->texture_);
	materialBNX_ = material->mat_;
	device->material=materialBNX_;
	RenderObjectB4NX::Render();
}
gstd::ref_count_ptr<RenderBlock> ElfreinaMeshData::Mesh::CreateRenderBlock()
{
	gstd::ref_count_ptr<RenderObjectElfreinaBlock> res = new RenderObjectElfreinaBlock();
	res->SetPosition(position_);
	res->SetAngle(angle_);
	res->SetScale(scale_);
	res->SetMatrix(matrix_);
	return res;
}

//ElfreinaMeshData::AnimationData
RenderObjectElfreinaBlock::~RenderObjectElfreinaBlock()
{
}
bool RenderObjectElfreinaBlock::IsTranslucent()
{
	ElfreinaMeshData::Mesh* obj = (ElfreinaMeshData::Mesh*)obj_.GetPointer();
	Material& mat = obj->material_->mat_;
	bool bTrans = true;
	bTrans &= (mat.Diffuse.a != 1.0f);
	return RenderObjectB2NXBlock::IsTranslucent() || bTrans;
}
void RenderObjectElfreinaBlock::CalculateZValue()
{
	DirectGraphics* graph = DirectGraphics::GetBase();
	auto* pDevice = &graph->session;
	ElfreinaMeshData::Mesh* obj = (ElfreinaMeshData::Mesh*)obj_.GetPointer();

	woo::Mat4 matTrans = obj->_CreateWorldTransformMaxtrix();
	woo::Mat4 matView;
	woo::Mat4 matPers;
	matView = pDevice->view;
	matPers = pDevice->projection;
	woo::Mat4 matAnime = matrix_ != NULL && matrix_->GetSize() > obj->indexWeightForCalucZValue_ ? matrix_->GetMatrix(obj->indexWeightForCalucZValue_) : engine::math::identity();

	woo::Mat4 mat = matAnime * matTrans * matView * matPers;
	woo::Vec3 posCenter = obj->GetWeightCenter();
	woo::coord(&posCenter, &posCenter, &mat);
	posSortKey_ = posCenter.z;
}

//ElfreinaMesh
bool ElfreinaMesh::CreateFromFileReader(gstd::ref_count_ptr<gstd::FileReader> reader)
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
			data_ = new ElfreinaMeshData();
			data_->SetName(name);
			ElfreinaMeshData* data = (ElfreinaMeshData*)data_.GetPointer();
			res = data->CreateFromFileReader(reader);
			if (res) {
				Logger::WriteTop(StringUtility::Format(L"ElfreinaMesh: Mesh loaded. [%s]", PathProperty::ReduceModuleDirectory(name).c_str()));
				_AddManager(name, data_);

			} else {
				data_ = NULL;
			}
		} else {
			res = true;
		}
	}
	return res;
}
bool ElfreinaMesh::CreateFromFileInLoadThread(std::wstring path)
{
	return DxMesh::CreateFromFileInLoadThread(path, MESH_ELFREINA);
}
std::wstring ElfreinaMesh::GetPath()
{
	if (data_ == NULL)
		return L"";
	return ((ElfreinaMeshData*)data_.GetPointer())->path_;
}
void ElfreinaMesh::Render()
{
	if (data_ == NULL)
		return;

	ElfreinaMeshData* data = (ElfreinaMeshData*)data_.GetPointer();
	for (int iMesh = 0; iMesh < data->mesh_.size(); iMesh++) {
		ElfreinaMeshData::Mesh* mesh = data->mesh_[iMesh].GetPointer();
		mesh->SetPosition(position_);
		mesh->SetAngle(angle_);
		mesh->SetScale(scale_);
		mesh->SetColor(color_);
		mesh->SetCoordinate2D(bCoordinate2D_);
		mesh->Render();
	}
	//mesh_[6]->Render();
}
void ElfreinaMesh::Render(std::wstring nameAnime, int time)
{
	if (data_ == NULL)
		return;

	gstd::ref_count_ptr<Matrices> matrix = CreateAnimationMatrix(nameAnime, time);
	if (matrix == NULL)
		return;

	ElfreinaMeshData* data = (ElfreinaMeshData*)data_.GetPointer();
	while (!data->bLoad_) {
		::Sleep(1);
	}

	for (int iMesh = 0; iMesh < data->mesh_.size(); iMesh++) {
		ElfreinaMeshData::Mesh* mesh = data->mesh_[iMesh].GetPointer();
		mesh->SetMatrix(matrix);
	}
	Render();
}
gstd::ref_count_ptr<RenderBlocks> ElfreinaMesh::CreateRenderBlocks()
{
	if (data_ == NULL)
		return NULL;
	gstd::ref_count_ptr<RenderBlocks> res = new RenderBlocks();
	ElfreinaMeshData* data = (ElfreinaMeshData*)data_.GetPointer();
	for (int iMesh = 0; iMesh < data->mesh_.size(); iMesh++) {
		gstd::ref_count_ptr<ElfreinaMeshData::Mesh> mesh = data->mesh_[iMesh];
		mesh->SetPosition(position_);
		mesh->SetAngle(angle_);
		mesh->SetScale(scale_);
		mesh->SetColor(color_);

		gstd::ref_count_ptr<RenderBlock> block = mesh->CreateRenderBlock();
		block->SetRenderObject(mesh);
		res->Add(block);
	}
	return res;
}
gstd::ref_count_ptr<RenderBlocks> ElfreinaMesh::CreateRenderBlocks(std::wstring nameAnime, double time)
{
	if (data_ == NULL)
		return NULL;

	gstd::ref_count_ptr<Matrices> matrix = CreateAnimationMatrix(nameAnime, time);
	if (matrix == NULL)
		return NULL;
	ElfreinaMeshData* data = (ElfreinaMeshData*)data_.GetPointer();
	for (int iMesh = 0; iMesh < data->mesh_.size(); iMesh++) {
		ElfreinaMeshData::Mesh* mesh = data->mesh_[iMesh].GetPointer();
		mesh->SetMatrix(matrix);
	}

	return CreateRenderBlocks();
}
gstd::ref_count_ptr<Matrices> ElfreinaMesh::CreateAnimationMatrix(std::wstring nameAnime, double time)
{
  if(data_==NULL)return NULL;
  auto values=static_cast<ElfreinaMeshData*>(data_.GetPointer())->model_.matrices({nameAnime,time});
  if(!values)return NULL;
  gstd::ref_count_ptr<Matrices> result=new Matrices();
  result->SetSize(static_cast<int>(values->size()));
  int i=0;
  for(auto const& matrix:*values)result->SetMatrix(i++,matrix);
  return result;
}
woo::Mat4 ElfreinaMesh::GetAnimationMatrix(std::wstring nameAnime, double time, std::wstring nameBone)
{
  if(data_==NULL)return engine::math::identity();
  auto& model=static_cast<ElfreinaMeshData*>(data_.GetPointer())->model_;
  return model.bone_matrix({nameAnime,time},nameBone,{scale_,angle_,position_}).value_or(engine::math::identity());
}
