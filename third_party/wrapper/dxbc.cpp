module;
#include <version>  // Load libstdc++ configuration before the SDK's extern C block.
#include <d3dcompiler.h>

module dnc.engine.graphics.builtin;
import std;
import dnc.engine.core.type;

namespace engine::graphics::builtin {
namespace {
struct Library {
  Bytecode code;
  std::array<std::vector<std::byte>, 7> storage;

  Library() {
    constexpr char const* entries[]{
      "vs_main", "vs_sprite", "vs_mesh", "vs_present", "ps_main", "ps_skin", "ps_present"
    };
    for (unsigned i = 0; i < storage.size(); ++i) {
      ID3DBlob *blob{}, *errors{};
      code.status = D3DCompile(
        source.data(), source.size(), nullptr, nullptr, nullptr, entries[i],
        i < code.vertices.size() ? "vs_5_0" : "ps_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, &blob, &errors
      );
      if (errors) {
        if (FAILED(code.status)) io::diagnostic(static_cast<char const*>(errors->GetBufferPointer()));
        errors->Release();
      }
      if (FAILED(code.status)) return;
      auto bytes = static_cast<std::byte const*>(blob->GetBufferPointer());
      storage[i].assign(bytes, bytes + blob->GetBufferSize());
      blob->Release();
    }
    for (unsigned i = 0; i < code.vertices.size(); ++i) code.vertices[i] = storage[i];
    code.pixel = storage[4];
    code.skin = storage[5];
    code.present = storage[6];
  }
};
}  // namespace

auto bytecode() -> Bytecode const& {
  static Library const library;
  return library.code;
}
}  // namespace engine::graphics::builtin
