module;
#include <version>
#include <d3dcompiler.h>
#include <windows.h>

module dnc.engine.graphics.shader;
import std;
import dnc.engine.graphics.effect;

namespace views = std::views;

namespace engine::shader {
namespace {
template<class value_type>
using result        = std::expected<value_type, std::string>;
using view          = std::string_view;
constexpr auto none = view::npos;

template<class object_type>
struct Com {
  object_type* ptr{};
  Com()                              = default;
  Com(Com&&)                         = delete;
  auto operator=(Com&&) -> Com&      = delete;
  Com(Com const&)                    = delete;
  auto operator=(Com const&) -> Com& = delete;

  ~Com() {
    if (ptr) ptr->lpVtbl->Release(ptr);
  }
};

auto native(view text, char const* name, char const* profile, Diagnostics* diagnostics) -> result<bytecode> {
  Com<ID3DBlob> code, errors;
  if (
    FAILED(D3DCompile(
      text.data(),
      text.size(),
      nullptr,
      nullptr,
      nullptr,
      name,
      profile,
      D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY | D3DCOMPILE_OPTIMIZATION_LEVEL3,
      0,
      &code.ptr,
      &errors.ptr
    ))
  ) {
    return std::unexpected(
      errors.ptr ? std::string(static_cast<char const*>(ID3D10Blob_GetBufferPointer(errors.ptr))) : "D3DCompile failed"
    );
  }
  if (diagnostics && errors.ptr)
    diagnostics->warnings += static_cast<char const*>(ID3D10Blob_GetBufferPointer(errors.ptr));

  auto const* start = static_cast<std::byte const*>(ID3D10Blob_GetBufferPointer(code.ptr));
  return bytecode(start, start + ID3D10Blob_GetBufferSize(code.ptr));
}
}  // namespace

auto preprocess(view source, include_resolver resolver, view path) -> result<std::string> {
  if (source.starts_with("\xef\xbb\xbf")) source.remove_prefix(3);

  struct Includes: ID3DInclude {
    include_resolver                     resolver;
    view                                 root;
    std::map<void const*, IncludeSource> files;
    std::size_t                          total{};

    static auto STDMETHODCALLTYPE
    open(ID3DInclude* base, D3D_INCLUDE_TYPE kind, char const* name, void const* parent, void const** data, UINT* bytes)
      -> HRESULT {
      auto& self = *static_cast<Includes*>(base);
      if (self.files.size() >= 32) return E_FAIL;
      auto it   = self.files.find(parent);
      auto file = self.resolver(
        {.name   = name,
         .parent = it == self.files.end() ? self.root : view{it->second.path},
         .system = kind == D3D_INCLUDE_SYSTEM}
      );
      if (!file || file->contents.size() > 16uz * 1024 * 1024 - self.total) return E_FAIL;
      self.total += file->contents.size();
      file->contents.reserve(32);
      *bytes = static_cast<UINT>(file->contents.size());
      *data  = file->contents.data();
      self.files.emplace(*data, std::move(*file));
      return S_OK;
    }

    static auto STDMETHODCALLTYPE close(ID3DInclude* base, void const* data) -> HRESULT {
      static_cast<Includes*>(base)->files.erase(data);
      return S_OK;
    }
  };

  ID3DIncludeVtbl methods{Includes::open, Includes::close};
  Includes        includes{{&methods}, resolver, path, {}, 0};
  Com<ID3DBlob>   output, errors;
  if (FAILED(D3DPreprocess(source.data(), source.size(), nullptr, nullptr, &includes, &output.ptr, &errors.ptr)))
    return std::unexpected(
      errors.ptr ? std::string{static_cast<char const*>(ID3D10Blob_GetBufferPointer(errors.ptr))}
                 : std::string{"Shader preprocessing failed"}
    );
  auto text =
    view{static_cast<char const*>(ID3D10Blob_GetBufferPointer(output.ptr)), ID3D10Blob_GetBufferSize(output.ptr)};
  if (text.ends_with('\0')) text.remove_suffix(1);
  if (text.size() > 16uz * 1024 * 1024) return std::unexpected("Expanded shader too large");
  std::string expanded;
  for (auto line: text | views::split('\n')) {
    auto part = view{line};
    if (auto pos = part.find_first_not_of(" \t"); pos != none && part[pos] == '#') continue;
    expanded.append(part).push_back('\n');
  }
  return expanded;
}

auto compile(std::string_view source, Diagnostics* diagnostics) -> std::expected<Program, std::string> {
  if (diagnostics) *diagnostics = {};
  if (!source.contains('#')) return effect::build(source, diagnostics, native);
  auto expanded = preprocess(source);
  if (!expanded) return std::unexpected(expanded.error());
  return effect::build(*expanded, diagnostics, native);
}
}  // namespace engine::shader

namespace engine::shader {
auto shader_compiler_version() noexcept -> std::uint64_t { return D3D_COMPILER_VERSION; }
}  // namespace engine::shader
