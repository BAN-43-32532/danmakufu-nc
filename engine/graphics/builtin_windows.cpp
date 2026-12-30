module;
#include <version>
#include <windows.h>

// The CNG declarations depend on Win32 integer and pointer types.
#include <bcrypt.h>
#include <d3dcompiler.h>
#include <winver.h>

module dnc.engine.graphics.builtin;
import std;
import dnc.engine.core.type;
import dnc.engine.graphics.shader;

namespace engine::graphics::builtin {
namespace {
constexpr unsigned flags{D3DCOMPILE_ENABLE_STRICTNESS};

auto source_identity() -> std::string {
  std::array<unsigned char, 32> hash{};
  std::string                   text{source};
  if (
    BCryptHash(
      BCRYPT_SHA256_ALG_HANDLE,
      nullptr,
      0,
      reinterpret_cast<unsigned char*>(text.data()),
      static_cast<ULONG>(source.size()),
      hash.data(),
      static_cast<ULONG>(hash.size())
    )
    < 0
  )
    return {};
  auto const                module{GetModuleHandleW(D3DCOMPILER_DLL_W)};
  std::array<wchar_t, 1024> file{};
  auto const length{module ? GetModuleFileNameW(module, file.data(), static_cast<DWORD>(file.size())) : 0u};
  if (!length || length >= file.size()) return {};
  auto const size{GetFileVersionInfoSizeW(file.data(), nullptr)};
  if (!size) return {};
  std::vector<std::byte> bytes(size);
  void*                  info{};
  UINT                   count{};
  if (
    !GetFileVersionInfoW(file.data(), 0, size, bytes.data())
    || !VerQueryValueW(bytes.data(), L"\\", &info, &count)
    || count < sizeof(VS_FIXEDFILEINFO)
  )
    return {};
  auto const& version{*static_cast<VS_FIXEDFILEINFO const*>(info)};
  std::string result{reinterpret_cast<char const*>(hash.data()), hash.size()};
  result += std::format(":{:x}:{:x}:{}", version.dwFileVersionMS, version.dwFileVersionLS, flags);
  return result;
}

struct Specialization {
  Bytecode                                                 code{};
  std::array<std::vector<std::byte>, Bytecode::path_count> storage{};

  auto compile(std::string const& directory) -> void {
    code = bytecode(directory);
    if (FAILED(code.status)) return;
    for (unsigned i{}; i < storage.size(); ++i) {
      if (FAILED(compile_stage(directory, "ps_main", "ps_5_0", i + 1, storage[i]))) continue;
      code.specialized[i] = storage[i];
    }
  }
};

constinit Specialization specialized{};
constinit std::once_flag ready{};
}  // namespace

auto compile_stage(
  std::string const&      directory,
  char const*             entry,
  char const*             target,
  unsigned                path,
  std::vector<std::byte>& storage
) -> long {
  auto build{[&]() -> long {
    auto const       id{std::to_string(path)};
    std::array const macros{
      D3D_SHADER_MACRO{"DNC_PATH", id.c_str()},
      D3D_SHADER_MACRO{}
    };
    ID3DBlob * blob{}, *errors{};
    auto const result{D3DCompile(
      source.data(),
      source.size(),
      nullptr,
      path ? macros.data() : nullptr,
      nullptr,
      entry,
      target,
      flags,
      0,
      &blob,
      &errors
    )};
    if (errors) {
      if (FAILED(result)) io::diagnostic(static_cast<char const*>(errors->GetBufferPointer()));
      errors->Release();
    }
    if (FAILED(result)) return result;
    auto const* data{static_cast<std::byte const*>(blob->GetBufferPointer())};
    storage.assign(data, data + blob->GetBufferSize());
    blob->Release();
    return result;
  }};
  if (directory.empty()) return build();
  static auto const identity{source_identity()};
  if (identity.empty()) return build();
  auto const key{std::format("{}:{}:{}:DNC_PATH={}", identity, entry, target, path)};
  return shader::Cache{.directory = directory}.builtin(std::as_bytes(std::span{key}), storage, build);
}

auto optimized(std::string const& directory) -> Bytecode const& {
  std::call_once(ready, [&] { specialized.compile(directory); });
  return specialized.code;
}
}  // namespace engine::graphics::builtin
