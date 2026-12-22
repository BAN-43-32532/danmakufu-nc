#include "Shader.hpp"
import std;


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
  std::string           sourceSkinedMesh(engine::runtime::skin_source());
  if (!shaderSkinedMesh->CreateFromText(sourceSkinedMesh)) { gstd::RuntimeFailure::report(GetLastError()); return false; }
  AddShader(NAME_DEFAULT_SKINNED_MESH, shaderSkinedMesh);
	return true;
}
void ShaderManager::Clear() {
  named_.clear();
  programs_.clear();
  decltype(live_) released;
  std::scoped_lock lock(mutex_);
  live_.swap(released);
}

ref_count_ptr<ShaderData> ShaderManager::GetShaderData(std::wstring key,std::string const* text,bool create){
  ref_count_ptr<ShaderData> data;
  {
    std::scoped_lock lock(mutex_);
    auto it=live_.find(key);
    if(it!=live_.end())return it->second;
  }
  if(!create)return NULL;
  {
    auto program=programs_.load(key,[&]() -> engine::shader::BuildResult {
      auto label=text?StringUtility::ConvertMultiToWide(StringUtility::Slice(*text,128)):PathProperty::ReduceModuleDirectory(key);
      auto* files=FileManager::GetBase();
      auto result=engine::runtime::compile_shader(DirectGraphics::GetBase()->session,files?&files->host():nullptr,{key,label,text});
      if(result) Logger::WriteTop(text?L"ShaderManager: Shader loaded. "+label:L"ShaderManager: Shader loaded ["+label+L"]");
      return result;
    });
    if(!program){Logger::WriteError(GetLastError());return NULL;}
    ref_count_ptr<ShaderData> fresh=new ShaderData();
    fresh->effect_->program=*program;
    fresh->manager_=this;
    fresh->name_=key;
    fresh->bText_=text!=nullptr;
    std::scoped_lock lock(mutex_);
    data=live_.try_emplace(key,fresh).first->second;
  }
  return data;
}
void ShaderManager::_BeginShader(Shader* shader,int pass){
  stack_.begin(shader,pass,[](Shader* s){s->_End();},[](Shader* s,int p){if(s->_Begin()>0)s->_BeginPass(p);});
}
void ShaderManager::_EndShader(Shader* shader){
  if(!stack_.end(shader,[](Shader* s){s->_End();},[](Shader* s,int p){if(s->_Begin()>0)s->_BeginPass(p);}))
    RuntimeFailure::report(L"EndShader failed");
}
bool ShaderManager::IsDataExists(std::wstring name){
  std::scoped_lock lock(mutex_);
  return live_.contains(name);
}
ref_count_ptr<Shader> ShaderManager::CreateFromFile(std::wstring path){
  if(path.empty())return NULL;
  auto key=PathProperty::GetUnique(path);
  if(auto named=GetShader(key);named!=NULL)return named;
  auto data=GetShaderData(key,nullptr,true);
  if(data==NULL)return NULL;
  ref_count_ptr<Shader> shader=new Shader();
  shader->data_=std::move(data);
  return shader;
}
ref_count_ptr<Shader> ShaderManager::CreateFromText(std::string source){
  auto key=engine::shader::ShaderRegistry::text_key(source);
  if(auto named=GetShader(key);named!=NULL)return named;
  auto data=GetShaderData(key,&source,true);
  if(data==NULL)return NULL;
  ref_count_ptr<Shader> shader=new Shader();
  shader->data_=std::move(data);
  return shader;
}
void ShaderManager::AddShader(std::wstring name,ref_count_ptr<Shader> shader){named_.set(name,std::move(shader));}
void ShaderManager::DeleteShader(std::wstring name){named_.erase(name);}
ref_count_ptr<Shader> ShaderManager::GetShader(std::wstring name){return named_.get(name);}
ref_count_ptr<Shader> ShaderManager::GetDefaultSkinnedMeshShader(){return GetShader(NAME_DEFAULT_SKINNED_MESH);}
void ShaderManager::CheckExecutingShaderZero(){
  if(!stack_.empty()) RuntimeFailure::report(L"CheckExecutingShaderZero");
}
std::wstring ShaderManager::GetLastError(){return programs_.last_error();}

Shader::Shader()=default;
Shader::Shader(Shader* shader){if(shader)data_=shader->data_;}
Shader::~Shader(){Release();}
void Shader::Release(){
  auto data=std::move(data_);
  if(data==NULL)return;
  auto* manager=ShaderManager::GetBase();
  if(!manager||manager!=data->manager_)return;
  {
    std::scoped_lock lock(manager->mutex_);
    auto it=manager->live_.find(data->name_);
    if(it==manager->live_.end()||it->second!=data)return;
    if(data.GetReferenceCount()!=2){data=NULL;return;}
    data->bLoad_=true;
    manager->live_.erase(it);
  }
  if(!data->bText_)Logger::WriteTop(L"ShaderManager: Shader released ["+PathProperty::ReduceModuleDirectory(data->name_)+L"]");
}
int Shader::Begin(int pass){ShaderManager::GetBase()->_BeginShader(this,pass);return 1;}
void Shader::End(){ShaderManager::GetBase()->_EndShader(this);}
bool Shader::CreateFromFile(std::wstring path){
  if(path.empty())return false;
  Release();
  auto shader=ShaderManager::GetBase()->CreateFromFile(path);
  if(shader!=NULL)data_=shader->data_;
  return data_!=NULL;
}
bool Shader::CreateFromText(std::string& source){
  Release();
  auto shader=ShaderManager::GetBase()->CreateFromText(source);
  if(shader!=NULL)data_=shader->data_;
  return data_!=NULL;
}
int Shader::_Begin(){return data_!=NULL;}
void Shader::_End(){unbind(DirectGraphics::GetBase()->session);}
void Shader::_BeginPass(int pass){
  if(data_!=NULL && !bind(DirectGraphics::GetBase()->session,data_->effect_,pass)) _End();
}
bool Shader::SetTechnique(std::string name){technique(std::move(name));return true;}
bool Shader::SetMatrix(std::string name,woo::Mat4& value){set(std::move(name),value);return true;}
bool Shader::SetMatrixArray(std::string name,std::vector<woo::Mat4>& value){set(std::move(name),value);return true;}
bool Shader::SetVector(std::string name,woo::Vec4& value){set(std::move(name),value);return true;}
bool Shader::SetFloat(std::string name,float value){set(std::move(name),value);return true;}
bool Shader::SetFloatArray(std::string name,std::vector<float>& value){set(std::move(name),value);return true;}
bool Shader::SetTexture(std::string name,ref_count_ptr<Texture> texture){
  this->texture(std::move(name),texture!=NULL?texture->SharedData():nullptr);
  return true;
}
