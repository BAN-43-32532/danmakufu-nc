#include "Shader.hpp"
import std;
#include "HLSL.hpp"

import dnc.engine.unicode;
import dnc.engine.core.types;
using namespace gstd;
using namespace directx;

/**********************************************************
//ShaderData
**********************************************************/
ShaderData::ShaderData()
{
	manager_ = NULL;
	bLoad_ = false;

	bText_ = false;
}
ShaderData::~ShaderData()
{
}

/**********************************************************
//ShaderManager
**********************************************************/
const std::wstring NAME_DEFAULT_SKINNED_MESH = L"__NAME_DEFAULT_SKINNED_MESH__";
ShaderManager* ShaderManager::thisBase_ = NULL;
ShaderManager::ShaderManager()
{
}
ShaderManager::~ShaderManager()
{
	Clear();
	if (thisBase_ == this) thisBase_ = nullptr;
}

bool ShaderManager::Initialize() {
  if (thisBase_ != NULL) return false;

  thisBase_                = this;
  DirectGraphics* graphics = DirectGraphics::GetBase();

  if (!graphics->rendering()) return true;

  ref_count_ptr<Shader> shaderSkinedMesh = new Shader();
  std::string           sourceSkinedMesh = HLSL_DEFAULT_SKINED_MESH;
  if (!shaderSkinedMesh->CreateFromText(sourceSkinedMesh)) { gstd::RuntimeFailure::report(GetLastError()); return false; }
  AddShader(NAME_DEFAULT_SKINNED_MESH, shaderSkinedMesh);
	return true;
}
void ShaderManager::Clear()
{
	{
		Lock lock(lock_);
		mapShader_.clear();
		mapShaderData_.clear();
		programs_.clear();
	}
}
void ShaderManager::_ReleaseShaderData(std::wstring name)
{
	{
		Lock lock(lock_);
		if (IsDataExists(name)) {
      mapShaderData_[name]->bLoad_ = true;  // 読み込み完了扱い
      mapShaderData_.erase(name);
      Logger::WriteTop(
        StringUtility::Format(L"ShaderManager: Shader released [%s]", PathProperty::ReduceModuleDirectory(name).c_str())
      );
    }
  }
}

bool ShaderManager::_CreateFromFile(std::wstring path) {
  lastError_.clear();
  path = PathProperty::GetUnique(std::move(path));
  if (IsDataExists(path)) return true;

  // CreateFromFile holds lock_ through lookup, compilation and publication.
  auto install = [&](engine::shader::Program const& program) {
    ref_count_ptr<ShaderData> data(new ShaderData());
    data->effect_->program = program;
    data->manager_ = this;
    data->name_ = path;
    mapShaderData_[path] = data;
    return true;
  };
  if (auto it = programs_.find(path); it != programs_.end()) return install(it->second);

  ref_count_ptr<FileReader> reader = FileManager::GetBase()->GetFileReader(path);
  if (reader == NULL || !reader->Open()) {
    std::wstring log = StringUtility::Format(L"ShaderManager: Failed to load shader [%s]", PathProperty::ReduceModuleDirectory(path).c_str());
    Logger::WriteError(log);
    lastError_ = log;
    return false;
  }

  int        size = reader->GetFileSize();
  ByteBuffer buf;
  buf.SetSize(size);
  reader->Read(buf.GetPointer(), size);

  auto decoded = engine::text::decode_text({reinterpret_cast<std::byte const*>(buf.GetPointer()), static_cast<size_t>(size)}, engine::text::script_codepage());
  if (!decoded) {
    Logger::WriteError(L"Invalid shader encoding: " + PathProperty::ReduceModuleDirectory(path));
    return false;
  }
  auto source = engine::text::to_utf8(decoded->text);
  if (!source) return false;

  auto program = DirectGraphics::GetBase()->session.shader_cache.compile(*source);
  if (!program) {
    auto         err = StringUtility::ConvertMultiToWide(program.error().c_str());
    std::wstring log =
      StringUtility::Format(L"ShaderManager: Shader compile failed [%s]\r\n\t%s", PathProperty::ReduceModuleDirectory(path).c_str(), err.c_str());
    Logger::WriteError(log);
    lastError_ = log;
    return false;
  }

  if (programs_.size() >= 128) programs_.erase(programs_.begin());
  auto const it = programs_.emplace(path, std::move(*program)).first;
  Logger::WriteTop(StringUtility::Format(L"ShaderManager: Shader loaded [%s]", PathProperty::ReduceModuleDirectory(path).c_str()));
  return install(it->second);
}

bool ShaderManager::_CreateFromText(std::string& source) {
  lastError_.clear();
  std::wstring id = _GetTextSourceID(source);
  if (IsDataExists(id)) { return true; }

  bool            res      = true;
  DirectGraphics* graphics = DirectGraphics::GetBase();

  gstd::ref_count_ptr<ShaderData> data(new ShaderData());
  auto                            program = graphics->session.shader_cache.compile(source);
  if (program) data->effect_->program = std::move(*program);

  std::string tStr = StringUtility::Slice(source, 128);
  if (!program) {
    res              = false;
    auto         err = program.error().c_str();
    std::wstring log =
      StringUtility::Format(L"ShaderManager: Shader compile failed [%hs]\r\n\t%hs", tStr.c_str(), err);
    Logger::WriteError(log);
    lastError_ = log;
  } else {
    std::wstring log = L"ShaderManager: Shader loaded. ";
    log             += StringUtility::FormatToWide("%s", tStr.c_str());
    Logger::WriteTop(log);

    mapShaderData_[id] = data;
    data->manager_     = this;
    data->name_        = id;
    data->bText_       = true;
  }

  return res;
}

std::wstring ShaderManager::_GetTextSourceID(std::string& source) {
  std::wstring res = StringUtility::ConvertMultiToWide(source);
  res              = StringUtility::Slice(res, 64);
  return res;
}
void ShaderManager::_BeginShader(Shader* shader, int pass)
{
	Shader* lastShader = NULL;
	if (listExecuteShader_.size() > 0) {
		lastShader = *listExecuteShader_.rbegin();
	}

	if (shader != NULL && shader != lastShader) {
		if (lastShader != NULL) {
			lastShader->_EndPass();
			lastShader->_End();
		}

		if (shader->_Begin() > 0) shader->_BeginPass(pass);
	} else if (shader == NULL && lastShader != NULL) {
		lastShader->_EndPass();
		lastShader->_End();
	}
	listExecuteShader_.push_back(shader);
	listExecutePass_.push_back(pass);
}
void ShaderManager::_EndShader(Shader* shader)
{
	Shader* preShader = NULL;
	if (listExecuteShader_.size() > 0) {
		preShader = *listExecuteShader_.rbegin();
		listExecuteShader_.pop_back();
		listExecutePass_.pop_back();
	}

	if (shader != preShader)
		return gstd::RuntimeFailure::report(L"EndShader failed");

	preShader = NULL;
	int prePass = 0;
	if (listExecuteShader_.size() > 0) {
		preShader = *listExecuteShader_.rbegin();
		prePass = *listExecutePass_.rbegin();
	}

	//同じShaderなら何もしない
	if (shader == preShader)
		return;
	shader->_EndPass();
	shader->_End();

	if (preShader != NULL && preShader->_Begin() > 0) {
		preShader->_BeginPass(prePass);
	}
}


bool ShaderManager::IsDataExists(std::wstring name)
{
	bool res = false;
	{
		Lock lock(lock_);
		res = mapShaderData_.find(name) != mapShaderData_.end();
	}
	return res;
}
gstd::ref_count_ptr<ShaderData> ShaderManager::GetShaderData(std::wstring name)
{
	gstd::ref_count_ptr<ShaderData> res;
	{
		Lock lock(lock_);
		bool bExist = mapShaderData_.find(name) != mapShaderData_.end();
		if (bExist) {
			res = mapShaderData_[name];
		}
	}
	return res;
}
gstd::ref_count_ptr<Shader> ShaderManager::CreateFromFile(std::wstring path)
{
  if (path.empty()) return NULL;
	path = PathProperty::GetUnique(path);
	gstd::ref_count_ptr<Shader> res;
	{
		Lock lock(lock_);
		bool bExist = mapShader_.find(path) != mapShader_.end();
		if (bExist) {
			res = mapShader_[path];
		} else {
			bool bSuccess = _CreateFromFile(path);
			if (bSuccess) {
				res = new Shader();
				res->data_ = mapShaderData_[path];
			}
		}
	}
	return res;
}
gstd::ref_count_ptr<Shader> ShaderManager::CreateFromText(std::string source)
{
	gstd::ref_count_ptr<Shader> res;
	{
		Lock lock(lock_);
		std::wstring id = _GetTextSourceID(source);
		bool bExist = mapShader_.find(id) != mapShader_.end();
		if (bExist) {
			res = mapShader_[id];
		} else {
			bool bSuccess = _CreateFromText(source);
			if (bSuccess) {
				res = new Shader();
				res->data_ = mapShaderData_[id];
			}
		}
	}
	return res;
}
gstd::ref_count_ptr<Shader> ShaderManager::CreateFromFileInLoadThread(std::wstring path)
{
	return {};
}
void ShaderManager::CallFromLoadThread(gstd::ref_count_ptr<gstd::FileManager::LoadThreadEvent> event)
{
}

void ShaderManager::AddShader(std::wstring name, gstd::ref_count_ptr<Shader> shader)
{
	{
		Lock lock(lock_);
		mapShader_[name] = shader;
	}
}
void ShaderManager::DeleteShader(std::wstring name)
{
	{
		Lock lock(lock_);
		mapShader_.erase(name);
	}
}
gstd::ref_count_ptr<Shader> ShaderManager::GetShader(std::wstring name)
{
	gstd::ref_count_ptr<Shader> res;
	{
		Lock lock(lock_);
		bool bExist = mapShader_.find(name) != mapShader_.end();
		if (bExist) {
			res = mapShader_[name];
		}
	}
	return res;
}
gstd::ref_count_ptr<Shader> ShaderManager::GetDefaultSkinnedMeshShader()
{
	gstd::ref_count_ptr<Shader> res = GetShader(NAME_DEFAULT_SKINNED_MESH);
	return res;
}
void ShaderManager::CheckExecutingShaderZero()
{
	if (listExecuteShader_.size() > 0)
		gstd::RuntimeFailure::report(L"CheckExecutingShaderZero");
}
std::wstring ShaderManager::GetLastError()
{
	std::wstring res;
	{
		Lock lock(lock_);
		res = lastError_;
	}
	return res;
}

/**********************************************************
//ShaderParameter
**********************************************************/
ShaderParameter::ShaderParameter()
{
	type_ = TYPE_UNKNOWN;
	value_ = new ByteBuffer();
}
ShaderParameter::~ShaderParameter()
{
}
void ShaderParameter::SetMatrix(woo::Mat4& matrix)
{
	type_ = TYPE_MATRIX;
	int size = sizeof(woo::Mat4);
	value_->Seek(0);
	value_->Write(&matrix, size);
}
woo::Mat4 ShaderParameter::GetMatrix()
{
	woo::Mat4 res;
	memcpy(&res, value_->GetPointer(), sizeof(res));
	return res;
}
void ShaderParameter::SetMatrixArray(std::vector<woo::Mat4>& listMatrix)
{
	type_ = TYPE_MATRIX_ARRAY;
	value_->SetSize(static_cast<int>(listMatrix.size() * sizeof(woo::Mat4)));
	value_->Seek(0);
	for (size_t iMatrix = 0; iMatrix < listMatrix.size(); iMatrix++) {
		int size = sizeof(woo::Mat4);
		woo::Mat4& matrix = listMatrix[iMatrix];
		value_->Write(&matrix.m, size);
	}
}
std::vector<woo::Mat4> ShaderParameter::GetMatrixArray()
{
	std::vector<woo::Mat4> res;
	int count = value_->GetSize() / sizeof(woo::Mat4);
	res.resize(count);

	value_->Seek(0);
	for (int iMatrix = 0; iMatrix < res.size(); iMatrix++) {
		value_->Read(&res[iMatrix].m, sizeof(woo::Mat4));
	}

	return res;
}
void ShaderParameter::SetVector(woo::Vec4& vector)
{
	type_ = TYPE_VECTOR;
	int size = sizeof(woo::Vec4);
	value_->Seek(0);
	value_->Write(&vector, size);
}
woo::Vec4 ShaderParameter::GetVector()
{
  woo::Vec4 res;
  memcpy(&res, value_->GetPointer(), sizeof(res));
  return res;
}

void ShaderParameter::SetFloat(float value) {
  type_    = TYPE_FLOAT;
  int size = sizeof(float);
  value_->Seek(0);
  value_->Write(&value, size);
}

float ShaderParameter::GetFloat() {
  float res;
  std::memcpy(&res, value_->GetPointer(), sizeof(res));
  return res;
}

void ShaderParameter::SetFloatArray(std::vector<float>& values) {
  type_    = TYPE_FLOAT_ARRAY;
  int size = static_cast<int>(sizeof(float) * values.size());
  value_->SetSize(size);
  value_->Seek(0);
  if (size) value_->Write(values.data(), size);
}

std::vector<float> ShaderParameter::GetFloatArray() {
  std::vector<float> res;
  int                count = value_->GetSize() / sizeof(float);
  res.resize(count);

  value_->Seek(0);
  if (count) value_->Read(res.data(), value_->GetSize());
  return res;
}

void ShaderParameter::SetTexture(gstd::ref_count_ptr<Texture> texture) {
  type_    = TYPE_TEXTURE;
  texture_ = texture;
}
gstd::ref_count_ptr<Texture> ShaderParameter::GetTexture()
{
	return texture_;
}

/**********************************************************
//Shader
**********************************************************/
Shader::Shader()
{
	data_ = NULL;
	// bLoadShader_ = false;

}
Shader::Shader(Shader* shader)
{
	{
		Lock lock(ShaderManager::GetBase()->GetLock());
		data_ = shader->data_;
	}
}
Shader::~Shader()
{
	Release();
}
void Shader::Release()
{

	{
		Lock lock(ShaderManager::GetBase()->GetLock());
		if (data_ != NULL) {
			ShaderManager* manager = data_->manager_;
			if (manager != NULL && manager->IsDataExists(data_->name_)) {
				int countRef = data_.GetReferenceCount();
				//自身とTextureManager内の数だけになったら削除
				if (countRef == 2) {
					manager->_ReleaseShaderData(data_->name_);
				}
			}
			data_ = NULL;
		}
	}
}

int Shader::Begin(int pass)
{
	ShaderManager* manager = ShaderManager::GetBase();
	manager->_BeginShader(this, pass);
	return 1;
}
void Shader::End()
{
	ShaderManager* manager = ShaderManager::GetBase();
	manager->_EndShader(this);
}


bool Shader::CreateFromFile(std::wstring path)
{
  if (path.empty()) return false;
	path = PathProperty::GetUnique(path);

	bool res = false;
	{
		Lock lock(ShaderManager::GetBase()->GetLock());
		if (data_ != NULL)
			Release();
		ShaderManager* manager = ShaderManager::GetBase();
		ref_count_ptr<Shader> shader = manager->CreateFromFile(path);
		if (shader != NULL) {
			data_ = shader->data_;
		}
		res = data_ != NULL;
	}

	return res;
}
bool Shader::CreateFromText(std::string& source)
{
	bool res = false;
	{
		Lock lock(ShaderManager::GetBase()->GetLock());
		if (data_ != NULL)
			Release();
		ShaderManager* manager = ShaderManager::GetBase();
		ref_count_ptr<Shader> shader = manager->CreateFromText(source);
		if (shader != NULL) {
			data_ = shader->data_;
		}
		res = data_ != NULL;
	}

	return res;
}

int Shader::_Begin() {
  if (data_ == NULL) {
    selected = UINT_MAX;
    return 0;
  }
  auto& list = data_->effect_->program.techniques;
  for (unsigned i = 0; i < list.size(); ++i) {
    if (technique_.empty() || technique_ == list[i].name) {
      selected = i;
      return list[i].passes.size();
    }
  }
  selected = UINT_MAX;
  return 0;
}

void Shader::_End() {
  auto& b     = DirectGraphics::GetBase()->session.binding;
  b.shader    = {};
  b.technique = b.pass = 0;
  b.cbuffer_bytes.clear();
  b.textures = {};
}

void Shader::_BeginPass(int pass) {
  if (data_ == NULL) return;
  auto& session = DirectGraphics::GetBase()->session;
  auto& effect  = data_->effect_;
  auto& list    = effect->program.techniques;
  if (selected >= list.size() || unsigned(pass) >= list[selected].passes.size()) return;
  auto& code  = list[selected].passes[pass];
  auto& b     = session.binding;
  b.shader    = session.resolve(effect);
  b.technique = selected;
  b.pass      = unsigned(pass);
  b.textures  = {};
  b.cbuffer_bytes.assign(code.defaults.begin(), code.defaults.end());
  b.cbuffer_bytes.resize(code.cbuffer_size);
  for (auto const& t: code.textures) {
    auto param = _GetParameter(t.name, false);
    if (param != NULL && param->GetType() == ShaderParameter::TYPE_TEXTURE && param->GetTexture() != NULL)
      b.textures.at(t.slot) = session.resolve(param->GetTexture()->asset());
  }
  for (auto const& c: code.constants) {
    auto param = _GetParameter(c.name, false);
    if (param == NULL) continue;
    auto put    = [&](unsigned offset, float value) { c.set_float(offset, b.cbuffer_bytes, value); };
    auto matrix = [&](woo::Mat4 const& m, unsigned i) {
      for (unsigned r = 0; r < c.rows && r < 4; ++r)
        for (unsigned k = 0; k < c.columns && k < 4; ++k)
          put(c.row_major ? (i * c.rows + r) * 16 + k * 4 : (i * c.columns + k) * 16 + r * 4, m.m[r][k]);
    };
    switch (param->GetType()) {
    case ShaderParameter::TYPE_MATRIX:
      matrix(param->GetMatrix(), 0);
      break;
    case ShaderParameter::TYPE_MATRIX_ARRAY: {
      int count = param->value_->GetSize() / int(sizeof(woo::Mat4));
      for (int i = 0; i < count; ++i) {
        woo::Mat4 m;
        std::memcpy(&m, param->value_->GetPointer(i * int(sizeof(woo::Mat4))), sizeof(m));
        matrix(m, unsigned(i));
      }
      break;
    }
    case ShaderParameter::TYPE_FLOAT:
      put(0, param->GetFloat());
      break;
    case ShaderParameter::TYPE_VECTOR: {
      auto v = param->GetVector();
      put(0, v.x);
      put(4, v.y);
      put(8, v.z);
      put(12, v.w);
      break;
    }
    case ShaderParameter::TYPE_FLOAT_ARRAY: {
      auto const columns = std::max(1u, c.columns);
      for (int i = 0, count = param->value_->GetSize() / int(sizeof(float)); i < count; ++i) {
        float v{};
        std::memcpy(&v, param->value_->GetPointer(i * int(sizeof(float))), sizeof(v));
        put(c.elements ? (unsigned(i) / columns) * 16 + (unsigned(i) % columns) * 4 : unsigned(i) * 4, v);
      }
      break;
    }
    }
  }
}

void Shader::_EndPass() { _End(); }

gstd::ref_count_ptr<ShaderParameter> Shader::_GetParameter(std::string name, bool bCreate) {
  bool bFind = mapParam_.find(name) != mapParam_.end();
  if (!bFind && !bCreate) return NULL;

  gstd::ref_count_ptr<ShaderParameter> res = NULL;
	if (!bFind) {
		res = new ShaderParameter();
		mapParam_[name] = res;
	} else {
		res = mapParam_[name];
	}

  return res;
}

bool Shader::SetTechnique(std::string name) {
  technique_ = name;
  return true;
}

bool Shader::SetMatrix(std::string name, woo::Mat4& matrix) {
  gstd::ref_count_ptr<ShaderParameter> param = _GetParameter(name, true);
  param->SetMatrix(matrix);

  return true;
}

bool Shader::SetMatrixArray(std::string name, std::vector<woo::Mat4>& matrix) {
  gstd::ref_count_ptr<ShaderParameter> param = _GetParameter(name, true);
  param->SetMatrixArray(matrix);

  return true;
}

bool Shader::SetVector(std::string name, woo::Vec4& vector) {
  gstd::ref_count_ptr<ShaderParameter> param = _GetParameter(name, true);
  param->SetVector(vector);
  return true;
}

bool Shader::SetFloat(std::string name, float value) {
  gstd::ref_count_ptr<ShaderParameter> param = _GetParameter(name, true);
  param->SetFloat(value);
  return true;
}

bool Shader::SetFloatArray(std::string name, std::vector<float>& values) {
  gstd::ref_count_ptr<ShaderParameter> param = _GetParameter(name, true);
  param->SetFloatArray(values);
  return true;
}

bool Shader::SetTexture(std::string name, gstd::ref_count_ptr<Texture> texture) {
  gstd::ref_count_ptr<ShaderParameter> param = _GetParameter(name, true);
  param->SetTexture(texture);
  return true;
}
