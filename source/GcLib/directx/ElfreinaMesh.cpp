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
	std::vector<char> textUtf8(static_cast<size_t>(size) + 1);
	if (reader->Read(textUtf8.data(), size) != DWORD(size)) return false;

	//文字コード変換
	std::wstring text = StringUtility::ConvertUtf8ToWide(textUtf8);

	gstd::Scanner scanner(text);
	while (scanner.HasNext()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetElement() == L"MeshContainer") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			_ReadMeshContainer(scanner);
		} else if (tok.GetElement() == L"HierarchyList") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			_ReadHierarchyList(scanner);
		} else if (tok.GetElement() == L"AnimationList") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			_ReadAnimationList(scanner);
		}
	}

		if (scanner.HasError()) {
		    Logger::WriteError(StringUtility::Format(L"ElfreinaMesh: Failed to load mesh %s [Line=%d]", scanner.GetErrorMessage().c_str(), scanner.GetCurrentLine()));
		    return false;
		}
		for (auto& mesh : mesh_) mesh->InitializeVertexBuffer();
		return true;
}
void ElfreinaMeshData::_ReadMeshContainer(gstd::Scanner& scanner)
{
	int countReadMesh = 0;
	while (scanner.HasNext()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;

		if (tok.GetElement() == L"Name") {
		} else if (tok.GetElement() == L"BoneCount") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			tok = scanner.Next();
			int countBone = tok.GetInteger();
			if (countBone < 0) return scanner.Fail(L"Invalid mesh count or index");
			bone_.resize(countBone);
			for (int iBone = 0; iBone < countBone; iBone++) {
				bone_[iBone] = new Bone();
			}
		} else if (tok.GetElement() == L"MeshCount") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			tok = scanner.Next();
			int countObj = tok.GetInteger();
			if (countObj < 0) return scanner.Fail(L"Invalid mesh count or index");
			mesh_.resize(countObj);
			for (int iObj = 0; iObj < countObj; iObj++) {
				mesh_[iObj] = new Mesh();
			}
		} else if (tok.GetElement() == L"VertexFormat") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			while (!scanner.HasError()) {
				if (scanner.Next().GetType() == Token::TK_CLOSEC)
					break;
			}
		} else if (tok.GetElement() == L"BoneNames") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			int iBone = 0;
			while (!scanner.HasError()) {
				tok = scanner.Next();
				if (tok.GetType() == Token::TK_CLOSEC)
					break;
				if (tok.GetType() != Token::TK_STRING)
					continue;
				if (iBone >= bone_.size()) return scanner.Fail(L"Invalid mesh count or index");
				bone_[iBone]->name_ = tok.GetString();
				iBone++;
			}
		} else if (tok.GetElement() == L"OffsetMatrices") {
			int iCount = 0;
			int iBone = -1;
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			while (!scanner.HasError()) {
				tok = scanner.Next();
				if (tok.GetType() == Token::TK_CLOSEC)
					break;

				if (tok.GetType() == Token::TK_NEWLINE) {
					if (iCount != 0 && iBone != -1 && iCount != 16)
						return scanner.Fail(L"ElfreinaMeshData: Invalid number of offset matrices");
					iCount = 0;
					iBone++;
				}

				if (tok.GetType() != Token::TK_INT && tok.GetType() != Token::TK_REAL)
					continue;

				if (iBone < 0 || iBone >= bone_.size() || iCount >= 16) return scanner.Fail(L"Invalid mesh count or index");
				bone_[iBone]->matOffset_.m[iCount / 4][iCount % 4] = tok.GetReal();
				iCount++;
			}
		} else if (tok.GetElement() == L"Materials") {
			int posMat = 0;
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			while (!scanner.HasError()) {
				tok = scanner.Next();
				if (tok.GetType() == Token::TK_CLOSEC)
					break;
				if (tok.GetElement() == L"MaterialCount") {
					scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
					tok = scanner.Next();
					int countMaterial = tok.GetInteger();
					if (countMaterial < 0) return scanner.Fail(L"Invalid mesh count or index");
					material_.resize(countMaterial);
					for (int iMat = 0; iMat < countMaterial; iMat++) {
						material_[iMat] = new Material();
					}
				} else if (tok.GetElement() == L"Material") {
					scanner.CheckType(scanner.Next(), Token::TK_OPENC);
					if (posMat >= material_.size()) return scanner.Fail(L"Invalid mesh count or index");
					_ReadMaterials(scanner, *material_[posMat].GetPointer());
					posMat++;
				}
			}
		} else if (tok.GetElement() == L"Mesh") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			if (countReadMesh >= mesh_.size()) return scanner.Fail(L"Invalid mesh count or index");
			_ReadMesh(scanner, *mesh_[countReadMesh].GetPointer());
			countReadMesh++;
		}
	}
}
void ElfreinaMeshData::_ReadMaterials(gstd::Scanner& scanner, Material& material)
{
	while (!scanner.HasError()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;

		if (tok.GetElement() == L"Name") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			tok = scanner.Next();
			material.name_ = tok.GetString();
		} else if (tok.GetElement() == L"Diffuse" || tok.GetElement() == L"Ambient" || tok.GetElement() == L"Emissive" || tok.GetElement() == L"Specular") {
			::Material& mat = material.mat_;
			D3DCOLORVALUE* color;
			if (tok.GetElement() == L"Diffuse")
				color = &mat.Diffuse;
			else if (tok.GetElement() == L"Ambient")
				color = &mat.Ambient;
			else if (tok.GetElement() == L"Emissive")
				color = &mat.Emissive;
			else if (tok.GetElement() == L"Specular")
				color = &mat.Specular;

			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			color->a = scanner.Next().GetReal();
			scanner.CheckType(scanner.Next(), Token::TK_COLON);
			color->r = scanner.Next().GetReal();
			scanner.CheckType(scanner.Next(), Token::TK_COLON);
			color->g = scanner.Next().GetReal();
			scanner.CheckType(scanner.Next(), Token::TK_COLON);
			color->b = scanner.Next().GetReal();
		} else if (tok.GetElement() == L"SpecularSharpness") {
		} else if (tok.GetElement() == L"TextureFilename") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			tok = scanner.Next();

			std::wstring wPathTexture = tok.GetString();
			std::wstring path = PathProperty::GetFileDirectory(path_) + wPathTexture;
			material.texture_ = new Texture();
			material.texture_->CreateFromFile(path);
		}
	}
}
void ElfreinaMeshData::_ReadMesh(gstd::Scanner& scanner, Mesh& mesh)
{
	std::vector<std::vector<Mesh::BoneWeightData>> vectWeight;
	while (!scanner.HasError()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;

		if (tok.GetElement() == L"Name") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			tok = scanner.Next();
			mesh.name_ = tok.GetString();
		} else if (tok.GetElement() == L"VertexCount") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			tok = scanner.Next();
			int countVertex = tok.GetInteger();
			if (countVertex < 0 || countVertex > INT_MAX / sizeof(VERTEX_B4NX)) return scanner.Fail(L"Invalid mesh count or index");
			mesh.SetVertexCount(countVertex);
			vectWeight.resize(countVertex);
		} else if (tok.GetElement() == L"FaceCount") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			tok = scanner.Next();
			int countFace = tok.GetInteger();
			if (countFace < 0 || countFace > INT_MAX / 3) return scanner.Fail(L"Invalid mesh count or index");
			mesh.vertexIndices_.resize(countFace * 3);
		} else if (tok.GetElement() == L"Positions" || tok.GetElement() == L"Normals") {
			bool bPosition = tok.GetElement() == L"Positions";
			bool bNormal = tok.GetElement() == L"Normals";
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);

			int countVertex = mesh.GetVertexCount();
			for (int iVert = 0; iVert < countVertex; iVert++) {
				float x = scanner.Next().GetReal();
				scanner.CheckType(scanner.Next(), Token::TK_COLON);
				float y = scanner.Next().GetReal();
				scanner.CheckType(scanner.Next(), Token::TK_COLON);
				float z = scanner.Next().GetReal();
				scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
				if (bPosition)
					mesh.SetVertexPosition(iVert, x, y, z);
				else if (bNormal)
					mesh.SetVertexNormal(iVert, x, y, z);
			}
			scanner.CheckType(scanner.Next(), Token::TK_CLOSEC);
		} else if (tok.GetElement() == L"BlendList") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			while (!scanner.HasError()) {
				gstd::Token& tok = scanner.Next();
				if (tok.GetType() == Token::TK_CLOSEC)
					break;
				if (tok.GetElement() == L"BlendPart") {
					scanner.CheckType(scanner.Next(), Token::TK_OPENC);
					scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);

					scanner.CheckIdentifer(scanner.Next(), L"BoneName");
					scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
					std::wstring name = scanner.Next().GetString();

					scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
					scanner.CheckIdentifer(scanner.Next(), L"TransformIndex");
					scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
					int indexBone = scanner.Next().GetInteger();

					scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
					scanner.CheckIdentifer(scanner.Next(), L"VertexBlend");
					scanner.CheckType(scanner.Next(), Token::TK_OPENC);
					if (indexBone < 0 || indexBone >= bone_.size()) return scanner.Fail(L"Invalid mesh count or index");
					Bone* bone = bone_[indexBone].GetPointer();
					bone->name_ = name;

					while (!scanner.HasError()) {
						tok = scanner.Next();
						if (tok.GetType() == Token::TK_CLOSEC)
							break;
						if (tok.GetType() != Token::TK_INT && tok.GetType() != Token::TK_REAL)
							continue;

						int index = tok.GetInteger();
						scanner.CheckType(scanner.Next(), Token::TK_COMMA);
						float weight = scanner.Next().GetReal();

						Mesh::BoneWeightData data;
						data.index = indexBone;
						data.weight = weight;
						if (index < 0 || index >= vectWeight.size()) return scanner.Fail(L"Invalid mesh count or index");
						vectWeight[index].push_back(data);
					}
					scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
					scanner.CheckType(scanner.Next(), Token::TK_CLOSEC);
				}
			}

		} else if (tok.GetElement() == L"TextureUV") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);

			int countVertex = mesh.GetVertexCount();
			for (int iVert = 0; iVert < countVertex; iVert++) {
				float u = scanner.Next().GetReal();
				scanner.CheckType(scanner.Next(), Token::TK_COLON);
				float v = scanner.Next().GetReal();
				scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
				mesh.SetVertexUV(iVert, u, v);
			}
			scanner.CheckType(scanner.Next(), Token::TK_CLOSEC);
		} else if (tok.GetElement() == L"VertexIndices") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);

			int countFace = mesh.vertexIndices_.size() / 3;
			for (int iFace = 0; iFace < countFace; iFace++) {
				int face = scanner.Next().GetInteger();
				if (face != 3)
					return scanner.Fail(L"A face does not have three vertices.");
				scanner.CheckType(scanner.Next(), Token::TK_COMMA);
				mesh.vertexIndices_[iFace * 3] = scanner.Next().GetInteger();
				scanner.CheckType(scanner.Next(), Token::TK_COLON);
				mesh.vertexIndices_[iFace * 3 + 1] = scanner.Next().GetInteger();
				scanner.CheckType(scanner.Next(), Token::TK_COLON);
				mesh.vertexIndices_[iFace * 3 + 2] = scanner.Next().GetInteger();
				scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			}
			scanner.CheckType(scanner.Next(), Token::TK_CLOSEC);
		} else if (tok.GetElement() == L"Attributes") {
			int attr = -1;
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			int countFace = mesh.vertexIndices_.size() / 3;
			for (int iFace = 0; iFace < countFace; iFace++) {
				int index = scanner.Next().GetInteger();
				if (attr == -1)
					attr = index;
				if (attr != index)
					return scanner.Fail(L"Multiple materials per object are not supported.");
				scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			}
			if (attr < 0 || attr >= material_.size()) return scanner.Fail(L"Invalid mesh material");
			mesh.material_ = material_[attr];
			scanner.CheckType(scanner.Next(), Token::TK_CLOSEC);
		}
	}

	if (scanner.HasError()) return;
	std::vector<double> totalWeight(bone_.size());
	for (int iVert = 0; iVert < vectWeight.size(); iVert++) {
		std::vector<Mesh::BoneWeightData>& datas = vectWeight[iVert];
		for (int i = 0; i < datas.size(); ++i) {
		    auto const& data = datas[i];
		    totalWeight[data.index] += data.weight;
		    mesh.SetVertexBlend(iVert, i, data.index, data.weight);
		}
	}

	//重心
	double maxWeight = 0;
	mesh.CalculateWeightCenter();
	for (int iBone = 0; iBone < totalWeight.size(); iBone++) {
		if (totalWeight[iBone] < maxWeight)
			continue;
		mesh.indexWeightForCalucZValue_ = iBone;
		maxWeight = totalWeight[iBone];
	}
}

void ElfreinaMeshData::_ReadHierarchyList(gstd::Scanner& scanner)
{
	for (int iBone = 0; iBone < bone_.size(); iBone++) {
		std::wstring name = bone_[iBone]->name_;
		mapBoneNameIndex_[name] = iBone;
	}

	while (!scanner.HasError()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;
		if (tok.GetElement() == L"Node") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			_ReadNode(scanner, Bone::NO_PARENT);
		}
	}
}
int ElfreinaMeshData::_ReadNode(gstd::Scanner& scanner, int parent)
{
	int indexBone = -1;
	Bone* bone = NULL;
	while (!scanner.HasError()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;
		if (tok.GetElement() == L"NodeName") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			std::wstring name = scanner.Next().GetString();
			if (!mapBoneNameIndex_.contains(name)) { scanner.Fail(L"Unknown bone"); return -1; }
			indexBone = mapBoneNameIndex_[name];
			bone = bone_[indexBone].GetPointer();
			bone->indexParent_ = parent;
		} else if (tok.GetElement() == L"InitPostureMatrix") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			if (!bone) { scanner.Fail(L"Missing bone name"); return -1; }
			for (int iCount = 0; iCount < 16; iCount++) {
				bone->matInitPosture_.m[iCount / 4][iCount % 4] = scanner.Next().GetReal();
				if (iCount <= 14)
					scanner.CheckType(scanner.Next(), Token::TK_COLON);
			}
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
		}
		if (tok.GetElement() == L"Node") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			int indexChild = _ReadNode(scanner, indexBone);
			if (!bone || indexChild < 0) { scanner.Fail(L"Invalid bone hierarchy"); return -1; }
			bone->indexChild_.push_back(indexChild);
		}
	}
	return indexBone;
}

void ElfreinaMeshData::_ReadAnimationList(gstd::Scanner& scanner)
{
	while (!scanner.HasError()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;
		if (tok.GetElement() == L"AnimationCount") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			scanner.Next().GetInteger();
		} else if (tok.GetElement() == L"AnimationData") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			gstd::ref_count_ptr<AnimationData> anime = _ReadAnimationData(scanner);
			if (anime != NULL) {
				anime_[anime->name_] = anime;
			}
		}
	}
}
gstd::ref_count_ptr<ElfreinaMeshData::AnimationData> ElfreinaMeshData::_ReadAnimationData(gstd::Scanner& scanner)
{
	gstd::ref_count_ptr<AnimationData> anime = new AnimationData();
	anime->animeBone_.resize(bone_.size());
	AnimationData* pAnime = anime.GetPointer();
	while (!scanner.HasError()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;
		if (tok.GetElement() == L"AnimationName") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			pAnime->name_ = scanner.Next().GetString();
		} else if (tok.GetElement() == L"AnimationTime") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			pAnime->timeTotal_ = scanner.Next().GetInteger();
		} else if (tok.GetElement() == L"FrameParSecond") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			pAnime->framePerSecond_ = scanner.Next().GetInteger();
		} else if (tok.GetElement() == L"TransitionTime") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
		} else if (tok.GetElement() == L"Priority") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
		} else if (tok.GetElement() == L"Loop") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			std::wstring id = scanner.Next().GetElement();
			pAnime->bLoop_ = id == L"True";
		} else if (tok.GetElement() == L"BoneAnimation") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			_ReadBoneAnimation(scanner, *pAnime);
		} else if (tok.GetElement() == L"UVAnimation") {
			// TODO
			int count = 1;
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			while (!scanner.HasError()) {
				tok = scanner.Next();
				if (tok.GetType() == Token::TK_OPENC)
					count++;
				else if (tok.GetType() == Token::TK_CLOSEC)
					count--;
				if (count == 0)
					break;
			}
		}
	}
	return anime;
}
void ElfreinaMeshData::_ReadBoneAnimation(gstd::Scanner& scanner, AnimationData& anime)
{
	while (!scanner.HasError()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;
		if (tok.GetElement() == L"TimeKeys") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			while (!scanner.HasError() && scanner.Next().GetType() != Token::TK_CLOSEC) {
			}
		} else if (tok.GetElement() == L"AnimationPart") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			_ReadBoneAnimationPart(scanner, anime);
		}
	}
}
void ElfreinaMeshData::_ReadBoneAnimationPart(gstd::Scanner& scanner, AnimationData& anime)
{
	int indexBone = -1;
	BoneAnimationPart* part = new BoneAnimationPart();
	while (!scanner.HasError()) {
		gstd::Token& tok = scanner.Next();
		if (tok.GetType() == Token::TK_CLOSEC)
			break;
		if (tok.GetElement() == L"NodeName") {
			scanner.CheckType(scanner.Next(), Token::TK_EQUAL);
			std::wstring name = scanner.Next().GetString();
			if (!mapBoneNameIndex_.contains(name)) return scanner.Fail(L"Unknown animation bone");
			indexBone = mapBoneNameIndex_[name];
		} else if (tok.GetElement() == L"TimeKeys") {
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			while (!scanner.HasError()) {
				gstd::Token& tok = scanner.Next();
				if (tok.GetType() == Token::TK_CLOSEC)
					break;
				if (tok.GetType() != Token::TK_INT && tok.GetType() != Token::TK_REAL)
					continue;
				part->keyTime_.push_back(tok.GetReal());
			}
		} else if (tok.GetElement() == L"TransKeys" || tok.GetElement() == L"ScaleKeys" || tok.GetElement() == L"RotateKeys") {
			bool bTrans = tok.GetElement() == L"TransKeys";
			bool bScale = tok.GetElement() == L"ScaleKeys";
			bool bRotate = tok.GetElement() == L"RotateKeys";
			scanner.CheckType(scanner.Next(), Token::TK_OPENC);
			scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			while (!scanner.HasError()) {
				gstd::Token& tok = scanner.Next();
				if (tok.GetType() == Token::TK_CLOSEC)
					break;
				if (tok.GetType() != Token::TK_INT && tok.GetType() != Token::TK_REAL)
					continue;
				float x = tok.GetReal();
				scanner.CheckType(scanner.Next(), Token::TK_COLON);
				float y = scanner.Next().GetReal();
				scanner.CheckType(scanner.Next(), Token::TK_COLON);
				float z = scanner.Next().GetReal();

				if (bTrans || bScale) {
					woo::Vec3 vect(x, y, z);
					if (bTrans)
						part->keyTrans_.push_back(vect);
					else if (bScale)
						part->keyScale_.push_back(vect);
				} else if (bRotate) {
					scanner.CheckType(scanner.Next(), Token::TK_COLON);
					float w = scanner.Next().GetReal();

					woo::Vec4 vect(x, y, z, w);
					part->keyRotate_.push_back(vect);
				}

				scanner.CheckType(scanner.Next(), Token::TK_NEWLINE);
			}
		}
	}
	if (indexBone != -1)
		anime.animeBone_[indexBone] = part;
}

//ElfreinaMeshData::Mesh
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
gstd::ref_count_ptr<Matrices> ElfreinaMeshData::AnimationData::CreateBoneAnimationMatrix(double time, ElfreinaMeshData* mesh)
{
	std::vector<gstd::ref_count_ptr<Bone>>& bones = mesh->GetBones();

	gstd::ref_count_ptr<Matrices> matrix = new Matrices();
	matrix->SetSize(bones.size());

	//最上位の親を探す
	for (int iBone = 0; iBone < bones.size(); iBone++) {
		if (bones[iBone]->GetParentIndex() != ElfreinaMeshData::Bone::NO_PARENT)
			continue;

		woo::Mat4& matInit = bones[iBone]->GetInitPostureMatrix();
		woo::Mat4& matOffset = bones[iBone]->GetOffsetMatrix();
		woo::Mat4 mat = _CalculateMatrix(time, iBone) * matInit;

		//自身の行列を設定
		matrix->SetMatrix(iBone, matOffset * mat);

		//子の行列を計算
		std::vector<int>& indexChild = bones[iBone]->GetChildIndex();
		for (int iChild = 0; iChild < indexChild.size(); iChild++) {
			int index = indexChild[iChild];
			_CreateBoneAnimationMatrix(time, mesh, matrix, index, mat);
		}
	}

	return matrix;
}
void ElfreinaMeshData::AnimationData::_CreateBoneAnimationMatrix(int time, ElfreinaMeshData* mesh, gstd::ref_count_ptr<Matrices> matrix, int indexOwn, woo::Mat4& matrixParentAnime)
{
	std::vector<gstd::ref_count_ptr<Bone>>& bones = mesh->GetBones();

	woo::Mat4& matInit = bones[indexOwn]->GetInitPostureMatrix();
	woo::Mat4& matOffset = bones[indexOwn]->GetOffsetMatrix();
	woo::Mat4 mat = _CalculateMatrix(time, indexOwn) * matInit * matrixParentAnime;

	//自身の行列を設定
	matrix->SetMatrix(indexOwn, matOffset * mat);

	//子の行列を計算
	std::vector<int>& indexChild = bones[indexOwn]->GetChildIndex();
	for (int iChild = 0; iChild < indexChild.size(); iChild++) {
		int index = indexChild[iChild];
		_CreateBoneAnimationMatrix(time, mesh, matrix, index, mat);
	}
}
woo::Mat4 ElfreinaMeshData::AnimationData::_CalculateMatrix(double time, int index)
{
	woo::Mat4 res;
	BoneAnimationPart* part = animeBone_[index].GetPointer();
	if (part == NULL) {
		woo::identity(&res);
		return res;
	}

	std::vector<float>& keyTime = part->GetTimeKey();

	//アニメーションインデックスを検索
	int keyNext = -1;
	int keyPrevious = -1;
	for (int iTime = 0; iTime < keyTime.size(); iTime++) {
		int tTime = timeTotal_ * keyTime[iTime];
		if (tTime < time)
			continue;
		keyPrevious = iTime - 1;
		keyNext = iTime;
		break;
	}
	if (keyNext == -1) {
		keyNext = keyTime.size() - 1;
		keyPrevious = keyNext - 1;
	}
	if (keyPrevious < 0)
		keyPrevious = 0;
	if (keyNext < 0)
		keyNext = 0;

	float timeDiffKey = (float)timeTotal_ * keyTime[keyNext] - (float)timeTotal_ * keyTime[keyPrevious];
	float timeDiffAnime = (float)(time - timeTotal_ * keyTime[keyPrevious]);
	float rateToNext = timeDiffKey != 0.0f ? timeDiffAnime / timeDiffKey : 0;

	//各行列を作成
	std::vector<woo::Vec3>& keyTrans = part->GetTransKey();
	woo::Mat4 matTrans;
	woo::identity(&matTrans);
	woo::Vec3 pos;
	pos.x = keyTrans[keyPrevious].x + (keyTrans[keyNext].x - keyTrans[keyPrevious].x) * rateToNext;
	pos.y = keyTrans[keyPrevious].y + (keyTrans[keyNext].y - keyTrans[keyPrevious].y) * rateToNext;
	pos.z = keyTrans[keyPrevious].z + (keyTrans[keyNext].z - keyTrans[keyPrevious].z) * rateToNext;
	woo::translation(&matTrans, pos.x, pos.y, pos.z);

	std::vector<woo::Vec3>& keyScale = part->GetScaleKey();
	woo::Mat4 matScale;
	woo::identity(&matScale);
	woo::Vec3 scale;
	scale.x = keyScale[keyPrevious].x + (keyScale[keyNext].x - keyScale[keyPrevious].x) * rateToNext;
	scale.y = keyScale[keyPrevious].y + (keyScale[keyNext].y - keyScale[keyPrevious].y) * rateToNext;
	scale.z = keyScale[keyPrevious].z + (keyScale[keyNext].z - keyScale[keyPrevious].z) * rateToNext;
	woo::scale(&matScale, scale.x, scale.y, scale.z);

	std::vector<woo::Vec4>& keyRotate = part->GetRotateKey();
	woo::Mat4 matRotate;
	woo::identity(&matRotate);
	woo::Vec4 quat;
	woo::slerp(&quat, &keyRotate[keyPrevious], &keyRotate[keyNext], rateToNext);
	woo::rotation_matrix(&matRotate, &quat);

	res = matScale * matRotate * matTrans;
	return res;
}

//RenderObjectElfreinaBlock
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
	woo::Mat4 matAnime = matrix_->GetMatrix(obj->indexWeightForCalucZValue_);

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
double ElfreinaMesh::_CalcFrameToTime(double time, gstd::ref_count_ptr<ElfreinaMeshData::AnimationData> anime)
{
	bool bLoop = anime->bLoop_;
	int framePerSec = anime->framePerSecond_;
	time = (int)((double)1000 / (double)framePerSec * (double)time);

	int timeTotal = anime->timeTotal_;
	if (bLoop) {
		int tTime = (int)time / timeTotal;
		time -= (int)timeTotal * tTime;
	} else {
		if (time > timeTotal)
			time = timeTotal;
	}
	return time;
}
gstd::ref_count_ptr<Matrices> ElfreinaMesh::CreateAnimationMatrix(std::wstring nameAnime, double time)
{
	if (data_ == NULL)
		return NULL;

	ElfreinaMeshData* data = (ElfreinaMeshData*)data_.GetPointer();
	bool bExist = data->anime_.find(nameAnime) != data->anime_.end();
	if (!bExist)
		return NULL;
	gstd::ref_count_ptr<ElfreinaMeshData::AnimationData> anime = data->anime_[nameAnime];

	//ループ有無で時間を計算する
	time = _CalcFrameToTime(time, anime);

	gstd::ref_count_ptr<Matrices> matrix = anime->CreateBoneAnimationMatrix(time, data);
	return matrix;
}

woo::Mat4 ElfreinaMesh::GetAnimationMatrix(std::wstring nameAnime, double time, std::wstring nameBone)
{
	woo::Mat4 res;
	ElfreinaMeshData* data = (ElfreinaMeshData*)data_.GetPointer();
	if (data->mapBoneNameIndex_.find(nameBone) != data->mapBoneNameIndex_.end()) {
		int indexBone = data->mapBoneNameIndex_[nameBone];
		bool bExist = data->anime_.find(nameAnime) != data->anime_.end();
		if (bExist) {
			gstd::ref_count_ptr<ElfreinaMeshData::AnimationData> anime = data->anime_[nameAnime];

			//ループ有無で時間を計算する
			time = _CalcFrameToTime(time, anime);
			gstd::ref_count_ptr<Matrices> matrix = anime->CreateBoneAnimationMatrix(time, data);
			woo::Mat4 matBone = matrix->GetMatrix(indexBone);

			woo::Mat4 matInv = data->bone_[indexBone]->matOffset_;
			woo::inverse(&matInv, NULL, &matInv);
			// woo::Vec3 pos;
			// woo::coord(&pos, &woo::Vec3(0, 0, 0), &matInv);
			// woo::translation(&matInv, pos.x, pos.y, pos.z);
			res = matInv * matBone;

			woo::Mat4 matScale;
			woo::scale(&matScale, scale_.x, scale_.y, scale_.z);
			res = res * matScale;

			woo::Mat4 matRot;
			woo::rotate(&matRot, woo::degrees_to_radians(angle_.y), woo::degrees_to_radians(angle_.x), woo::degrees_to_radians(angle_.z));
			res = res * matRot;

			woo::Mat4 matTrans;
			woo::translation(&matTrans, position_.x, position_.y, position_.z);
			res = res * matTrans;
		}
	}
	return res;
}
