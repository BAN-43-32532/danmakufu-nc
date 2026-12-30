module;
#include <vkd3d_shader.h>
module dnc.vendor.vkd3d_shader;
import std;

namespace vkd {
namespace {
struct Includes {
  Resolver                    resolve;
  std::string_view            root;
  std::map<void const*, File> files;
  std::size_t                 total{};
  std::string                 error;

  static auto open(char const* name, bool local, char const* parent, void* context, vkd3d_shader_code* output) -> int {
    auto& self = *static_cast<Includes*>(context);
    if (self.files.size() >= 32) {
      self.error = "Include nesting exceeds 32";
      return VKD3D_ERROR_INVALID_SHADER;
    }
    auto const it = self.files.find(parent);
    auto file     = self.resolve(name, it == self.files.end() ? self.root : std::string_view{it->second.path}, !local);
    if (!file) {
      self.error = file.error();
      return VKD3D_ERROR_INVALID_SHADER;
    }
    if (file->contents.size() > 16uz * 1024 * 1024 - self.total) {
      self.error = "Shader includes too large";
      return VKD3D_ERROR_INVALID_SHADER;
    }
    self.total += file->contents.size();
    file->contents.reserve(64);
    *output = {file->contents.data(), file->contents.size()};
    self.files.emplace(output->code, std::move(*file));
    return VKD3D_OK;
  }

  static auto close(vkd3d_shader_code const* input, void* context) -> void {
    static_cast<Includes*>(context)->files.erase(input->code);
  }
};

struct Output {
  vkd3d_shader_code code{};
  char*             messages{};

  ~Output() {
    vkd3d_shader_free_messages(messages);
    vkd3d_shader_free_shader_code(&code);
  }
};

auto deny(std::string_view, std::string_view, bool) -> std::expected<File, std::string> {
  return std::unexpected("Unresolved shader include");
}

auto process(Source const& input, vkd3d_shader_target_type target, Resolver resolver) -> Code {
  Includes                     includes{resolver, input.path, {}, 0, {}};
  vkd3d_shader_preprocess_info preprocess{
    VKD3D_SHADER_STRUCTURE_TYPE_PREPROCESS_INFO, nullptr, nullptr, 0, Includes::open, Includes::close, &includes
  };
  vkd3d_shader_hlsl_source_info hlsl{
    VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO, &preprocess, input.entry.c_str(), {}, input.profile.c_str()
  };
  constexpr std::array options{
    vkd3d_shader_compile_option{VKD3D_SHADER_COMPILE_OPTION_API_VERSION,                             VKD3D_SHADER_API_VERSION_1_19                                },
    vkd3d_shader_compile_option{
                                VKD3D_SHADER_COMPILE_OPTION_BACKWARD_COMPATIBILITY, VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_MAP_SEMANTIC_NAMES}
  };
  auto const                expand = target == VKD3D_SHADER_TARGET_NONE;
  vkd3d_shader_compile_info info{
    VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO,
    expand ? static_cast<void*>(&preprocess) : static_cast<void*>(&hlsl),
    {input.text.data(), input.text.size()},
    VKD3D_SHADER_SOURCE_HLSL,
    target,
    options.data(),
    options.size(),
    VKD3D_SHADER_LOG_WARNING,
    input.path.c_str()
  };
  Output     out;
  auto const rc = expand ? vkd3d_shader_preprocess(&info, &out.code, &out.messages)
                         : vkd3d_shader_compile(&info, &out.code, &out.messages);
  if (rc < 0)
    return std::unexpected(
      std::format(
        "vkd3d-shader {} {} ({}) {} {}",
        input.profile,
        input.entry,
        rc,
        includes.error,
        out.messages ? out.messages : ""
      )
    );
  if (out.messages && input.warnings) input.warnings->append(out.messages);
  if (!out.code.size) return std::vector<std::byte>{};
  auto const* first = static_cast<std::byte const*>(out.code.code);
  return std::vector<std::byte>(first, first + out.code.size);
}
}  // namespace

auto preprocess_hlsl(Source const& input, Resolver resolver) -> std::expected<std::string, std::string> {
  auto bytes = process(input, VKD3D_SHADER_TARGET_NONE, resolver);
  if (!bytes) return std::unexpected(bytes.error());
  if (bytes->size() > 16uz * 1024 * 1024) return std::unexpected("Expanded shader too large");
  if (bytes->empty()) return std::string{};
  auto text = std::string_view{reinterpret_cast<char const*>(bytes->data()), bytes->size()};
  if (text.ends_with('\0')) text.remove_suffix(1);
  std::string expanded;
  for (auto line: text | std::views::split('\n')) {
    auto const part  = std::string_view{line};
    auto const start = part.find_first_not_of(" \t");
    if (start == std::string_view::npos || part[start] != '#') expanded.append(part).push_back('\n');
  }
  return expanded;
}

auto compile_hlsl_to_dxbc(Source const& input) -> Code { return process(input, VKD3D_SHADER_TARGET_DXBC_TPF, deny); }

auto compile_hlsl_to_spirv(Source const& input) -> Code {
  return process(input, VKD3D_SHADER_TARGET_SPIRV_BINARY, deny);
}
}  // namespace vkd
