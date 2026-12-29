module;
#include <version>  // Load libstdc++ configuration before the SDK's extern C block.
#include <d3dcompiler.h>

module dnc.engine.graphics.builtin;
import std;
import dnc.engine.core.type;

namespace engine::graphics::builtin {
namespace {
struct Library {
  Bytecode code{};
  std::array<std::vector<std::byte>, 7> storage;

  auto compile(std::string const& directory) -> void {
    constexpr std::array entries{
      "vs_main", "vs_sprite", "vs_mesh", "vs_present", "ps_main", "ps_skin", "ps_present"
    };
    for (unsigned i = 0; i < storage.size(); ++i) {
      code.status = compile_stage(directory, entries[i], i < code.vertices.size() ? "vs_5_0" : "ps_5_0", 0, storage[i]);
      if (FAILED(code.status)) return;
    }
    for (unsigned i = 0; i < code.vertices.size(); ++i) code.vertices[i] = storage[i];
    code.pixel = storage[4];
    code.skin = storage[5];
    code.present = storage[6];
  }
};

constinit Library library{};
constinit std::once_flag initialized{};
}  // namespace

auto bytecode(std::string const& directory) -> Bytecode const& {
  std::call_once(initialized, [&] { library.compile(directory); });
  return library.code;
}
}  // namespace engine::graphics::builtin
