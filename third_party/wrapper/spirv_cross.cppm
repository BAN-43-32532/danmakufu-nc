export module dnc.vendor.spirv_cross;
import std;

export namespace cross {
enum class GlslTarget : std::uint8_t { desktop_330, es_300 };
[[nodiscard]] auto spirv_to_glsl(std::span<std::uint32_t const> words, GlslTarget target)
  -> std::expected<std::string, std::string>;
}  // namespace cross
