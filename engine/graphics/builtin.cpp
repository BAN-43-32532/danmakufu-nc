module;
#include <version>

// Initialize libstdc++ before the SDK enters its extern C block.
#include <d3dcompiler.h>

module dnc.engine.graphics.builtin;
import std;
import dnc.engine.core.type;

namespace engine::graphics::builtin {
namespace {
struct Specialization {
  Bytecode                                                 code{};
  std::array<std::vector<std::byte>, Bytecode::path_count> storage{};

  auto compile() -> void {
    code = bytecode();
    if (FAILED(code.status)) return;
    for (unsigned i{}; i < storage.size(); ++i) {
      auto const       id{std::to_string(i + 1)};
      std::array const macros{
        D3D_SHADER_MACRO{"DNC_PATH", id.c_str()},
        D3D_SHADER_MACRO{}
      };
      ID3DBlob * blob{}, *errors{};
      auto const hr{D3DCompile(
        source.data(),
        source.size(),
        nullptr,
        macros.data(),
        nullptr,
        "ps_main",
        "ps_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS,
        0,
        &blob,
        &errors
      )};
      if (errors) {
        if (FAILED(hr)) io::diagnostic(static_cast<char const*>(errors->GetBufferPointer()));
        errors->Release();
      }
      if (FAILED(hr)) continue;
      auto const* data{static_cast<std::byte const*>(blob->GetBufferPointer())};
      storage[i].assign(data, data + blob->GetBufferSize());
      blob->Release();
      code.specialized[i] = storage[i];
    }
  }

  static Specialization        library;
  static inline std::once_flag initialized{};
};

Specialization Specialization::library{};
}  // namespace

auto optimized() -> Bytecode const& {
  std::call_once(Specialization::initialized, [] { Specialization::library.compile(); });
  return Specialization::library.code;
}
}  // namespace engine::graphics::builtin
