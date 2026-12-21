#ifndef __DIRECTX_SHADER__
#define __DIRECTX_SHADER__

#include "DirectGraphics.hpp"
#include "DxConstant.hpp"
#include "Texture.hpp"

import dnc.engine.shader.state;
namespace directx {

// http://msdn.microsoft.com/ja-jp/library/bb944006(v=vs.85).aspx
// http://msdn.microsoft.com/ja-jp/library/bb509647(v=vs.85).aspx

class ShaderManager;
class Shader;
class ShaderData;
/**********************************************************
//ShaderData
**********************************************************/
class ShaderData {
	friend Shader;
	friend ShaderManager;

public:
	ShaderData();
	virtual ~ShaderData();
	std::wstring GetName() { return name_; }

private:
	ShaderManager* manager_;
std::shared_ptr<GpuEffect> effect_=std::make_unique<GpuEffect>();
	std::wstring name_;
	std::atomic<bool> bLoad_{};
	bool bText_;
};

/**********************************************************
//ShaderManager
**********************************************************/
class ShaderManager {
	friend Shader;
	friend ShaderData;

public:
	ShaderManager();
	virtual ~ShaderManager();
	static ShaderManager* GetBase() { return thisBase_; }
	virtual bool Initialize();
	void Clear();

	virtual bool IsDataExists(std::wstring name);
	gstd::ref_count_ptr<ShaderData> GetShaderData(std::wstring name,std::string const* source=nullptr,bool create=false);
	gstd::ref_count_ptr<Shader> CreateFromFile(std::wstring path); //読み込みます。ShaderDataは保持しますが、Shaderは保持しません。
	gstd::ref_count_ptr<Shader> CreateFromText(std::string source); //読み込みます。ShaderDataは保持しますが、Shaderは保持しません。
	gstd::ref_count_ptr<Shader> CreateFromFileInLoadThread(std::wstring path);
	virtual void CallFromLoadThread(gstd::ref_count_ptr<gstd::FileManager::LoadThreadEvent> event);

	void AddShader(std::wstring name, gstd::ref_count_ptr<Shader> shader);
	void DeleteShader(std::wstring name);
	gstd::ref_count_ptr<Shader> GetShader(std::wstring name);
	gstd::ref_count_ptr<Shader> GetDefaultSkinnedMeshShader();

	void CheckExecutingShaderZero();
	std::wstring GetLastError();

protected:
    engine::shader::ShaderRegistry programs_;
    engine::shader::NamedShaders<gstd::ref_count_ptr<Shader>> named_;
    engine::shader::PassStack<Shader*> stack_;
    std::mutex mutex_;
    std::map<std::wstring, gstd::ref_count_ptr<ShaderData>> live_;

	void _BeginShader(Shader* shader, int pass);
	void _EndShader(Shader* shader);
private:
	static ShaderManager* thisBase_;
};

/**********************************************************
// Shader
**********************************************************/
class Shader {
	friend ShaderManager;

public:
	Shader();
	Shader(Shader* shader);
	virtual ~Shader();
	void Release();

	int Begin(int pass = 0);
	void End();

	bool CreateFromFile(std::wstring path);
	bool CreateFromText(std::string& source);
	bool IsLoad() { return data_ != NULL && data_->bLoad_; }

	bool SetTechnique(std::string name);
	bool SetMatrix(std::string name, woo::Mat4& matrix);
	bool SetMatrixArray(std::string name, std::vector<woo::Mat4>& matrix);
	bool SetVector(std::string name, woo::Vec4& vector);
	bool SetFloat(std::string name, float value);
	bool SetFloatArray(std::string name, std::vector<float>& values);
	bool SetTexture(std::string name, gstd::ref_count_ptr<Texture> texture);

protected:
	gstd::ref_count_ptr<ShaderData> data_;

    engine::shader::ShaderInstanceState state_;
    std::vector<gstd::ref_count_ptr<Texture>> textures_;
    unsigned selected{};
    std::vector<std::size_t> available_;
    engine::shader::ShaderParameterValue& _GetParameter(std::string const& name);
	int _Begin();
	void _End();
	void _BeginPass(int pass = 0);

};

} // namespace directx

#endif
