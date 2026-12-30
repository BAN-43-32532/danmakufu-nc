module;
#include <version>
#include <initguid.h>
// Instantiate the reflection IID before including the shader interfaces.
#include <d3d12shader.h>
#include <d3dcompiler.h>

module dnc.test.dxbc;
import std;
import dnc.engine.graphics.effect;
import dnc.engine.graphics.builtin;
import dnc.engine.graphics.shader;

namespace fixtures {
auto verified(engine::shader::bytecode const& code, bool vertex) -> bool {
  using namespace engine::shader;
  Pass       pass, actual;
  auto const oracle = [&]() -> std::expected<void, std::string> {
    void* result_ptr{};
    if (FAILED(D3DReflect(code.data(), code.size(), IID_ID3D12ShaderReflection, &result_ptr)) || !result_ptr)
      return std::unexpected("D3DReflect failed");
    auto const release = [](ID3D12ShaderReflection* ptr) { ptr->Release(); };
    std::unique_ptr<ID3D12ShaderReflection, decltype(release)> reflection{
      static_cast<ID3D12ShaderReflection*>(result_ptr)
    };
    D3D12_SHADER_DESC desc{};
    if (FAILED(reflection->GetDesc(&desc))) return std::unexpected("Missing shader descriptor");
    if (vertex) {
      for (UINT i{}; i < desc.InputParameters; ++i) {
        D3D12_SIGNATURE_PARAMETER_DESC parameter{};
        if (FAILED(reflection->GetInputParameterDesc(i, &parameter))) return std::unexpected("Invalid input signature");
        if (std::string_view{parameter.SemanticName} == "BLENDWEIGHT") pass.skin = true;
      }
    }
    for (UINT i = 0; i < desc.BoundResources; ++i) {
      D3D12_SHADER_INPUT_BIND_DESC resource{
        nullptr, D3D_SIT_CBUFFER, 0, 0, 0, D3D_RETURN_TYPE_FLOAT, D3D_SRV_DIMENSION_UNKNOWN, 0, 0, 0
      };
      if (FAILED(reflection->GetResourceBindingDesc(i, &resource))) return std::unexpected("Invalid binding");
      if (resource.Type == D3D_SIT_TEXTURE) {
        if (resource.BindPoint == 8 && std::string_view(resource.Name) == "dnc_backdrop") continue;
        if (std::ranges::find(pass.textures, resource.BindPoint, &Texture::slot) == pass.textures.end())
          pass.textures.push_back({resource.Name, resource.BindPoint});
      }
      if (resource.Type != D3D_SIT_CBUFFER) continue;
      if (resource.BindPoint == 0 && std::string_view(resource.Name) == "DncScene") continue;
      if (resource.BindPoint != 1 || std::string_view(resource.Name) != "UserParams")
        return std::unexpected("Unexpected constant buffer");
      auto*                    buffer = reflection->GetConstantBufferByName(resource.Name);
      D3D12_SHADER_BUFFER_DESC info{};
      if (!buffer || FAILED(buffer->GetDesc(&info))) return std::unexpected("Missing constant layout");
      if (pass.cbuffer_size && pass.cbuffer_size != info.Size) return std::unexpected("Inconsistent constant layout");
      if (pass.cbuffer_size) continue;
      pass.cbuffer_size = info.Size;
      pass.defaults.resize(info.Size);
      for (UINT j = 0; j < info.Variables; ++j) {
        auto*                      variable = buffer->GetVariableByIndex(j);
        D3D12_SHADER_VARIABLE_DESC var{};
        if (!variable || FAILED(variable->GetDesc(&var))) return std::unexpected("Invalid constant");
        auto*                  type = variable->GetType();
        D3D12_SHADER_TYPE_DESC shape{};
        if (
          !type
          || FAILED(type->GetDesc(&shape))
          || var.StartOffset > info.Size
          || var.Size > info.Size - var.StartOffset
        )
          return std::unexpected("Invalid parameter layout");
        if (var.DefaultValue)
          std::ranges::copy_n(
            static_cast<std::byte const*>(var.DefaultValue), var.Size, pass.defaults.data() + var.StartOffset
          );

        pass.constants.push_back(
          {var.Name,
           var.StartOffset,
           var.Size,
           shape.Rows,
           shape.Columns,
           shape.Elements,
           shape.Class == D3D_SVC_MATRIX_ROWS,
           shape.Type == D3D_SVT_INT    ? scalar_type::int_type
           : shape.Type == D3D_SVT_UINT ? scalar_type::uint_type
           : shape.Type == D3D_SVT_BOOL ? scalar_type::bool_type
                                        : scalar_type::float_type,
           {}}
        );
      }
    }
    return {};
  };
  return oracle() && effect::reflect(code, actual, vertex) && pass == actual;
}

auto compile(std::string_view entry, std::string_view source, std::string_view profile, bool effect_stage)
  -> engine::shader::bytecode {
  ID3DBlob * code{}, *errors{};
  auto const hr = D3DCompile(
    source.data(),
    source.size(),
    nullptr,
    nullptr,
    nullptr,
    std::string(entry).c_str(),
    profile.empty() ? (entry.starts_with("v") ? "vs_5_0" : "ps_5_0") : std::string(profile).c_str(),
    effect_stage ? D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY | D3DCOMPILE_OPTIMIZATION_LEVEL3
                 : D3DCOMPILE_ENABLE_STRICTNESS,
    0,
    &code,
    &errors
  );
  if (errors) {
    std::print("{}", std::string_view(static_cast<char const*>(errors->GetBufferPointer()), errors->GetBufferSize()));
    errors->Release();
  }
  if (FAILED(hr)) std::terminate();
  engine::shader::bytecode result(code->GetBufferSize());
  std::ranges::copy_n(static_cast<std::byte const*>(code->GetBufferPointer()), result.size(), result.begin());
  code->Release();
  return result;
}
}  // namespace fixtures
