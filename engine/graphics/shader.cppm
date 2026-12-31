export module dnc.engine.graphics.shader;
import std;
import dnc.engine.core.callback;

namespace ranges = std::ranges;

export namespace engine::shader {
using bytecode = std::vector<std::byte>;

enum class scalar_type : std::uint8_t { float_type, int_type, uint_type, bool_type };

enum class ShaderStage : std::uint8_t { vertex, pixel };
enum class DescriptorKind : std::uint8_t { uniform_buffer, sampled_image, sampler };
enum class TranslationError : std::uint8_t { malformed_dxbc, unsupported, invalid_spirv };

struct ShaderError {
  TranslationError code{};
  std::size_t      word_offset{};
  std::uint32_t    opcode{};
  std::string      message;
};

struct ResourceBinding {
  DescriptorKind kind{};
  std::uint32_t  slot{}, set{}, binding{}, bytes{};
  auto           operator==(ResourceBinding const&) const -> bool = default;
};

struct ShaderInterface {
  std::string   semantic;
  std::uint32_t index{}, reg{}, mask{}, location{}, builtin{std::numeric_limits<std::uint32_t>::max()};
  scalar_type   type{};
  bool          input{};
  auto          operator==(ShaderInterface const&) const -> bool = default;
};

struct SpirvModule {
  ShaderStage                  stage{};
  std::vector<std::uint32_t>   words, opcodes;
  std::vector<ResourceBinding> bindings;
  std::vector<ShaderInterface> interfaces;
  auto                         operator==(SpirvModule const&) const -> bool = default;
};

[[nodiscard]] auto translate_dxbc(std::span<std::byte const> bytes) -> std::expected<SpirvModule, ShaderError>;
[[nodiscard]] auto validate_spirv(std::span<std::uint32_t const> words) -> std::expected<void, ShaderError>;

struct Constant {
  std::string   name;
  std::uint32_t offset{}, size{}, rows{}, columns{}, elements{};
  bool          row_major{};
  scalar_type   type{};
  std::string   semantic{};

  // A script passes floats even when the shader declares integral components.
  auto set_float(std::size_t relative, std::span<std::byte> bytes, float value) const -> void {
    if (offset > bytes.size() || size > bytes.size() - offset || relative > size || size - relative < 4) return;
    std::uint32_t word{};
    switch (type) {
    case scalar_type::float_type: word = std::bit_cast<std::uint32_t>(value); break;
    case scalar_type::int_type:
      if (!std::isnan(value))
        word = static_cast<std::uint32_t>(
          value >= 2147483648.f    ? std::numeric_limits<std::int32_t>::max()
          : value <= -2147483648.f ? std::numeric_limits<std::int32_t>::min()
                                   : static_cast<std::int32_t>(value)
        );
      break;
    case scalar_type::uint_type:
      if (value > 0)
        word = value >= 4294967296.f ? std::numeric_limits<std::uint32_t>::max() : static_cast<std::uint32_t>(value);
      break;
    case scalar_type::bool_type: word = value != 0.f ? 1u : 0u; break;
    }
    ranges::copy(std::as_bytes(std::span(&word, 1)), bytes.data() + offset + relative);
  }

  auto set_int(std::size_t relative, std::span<std::byte> bytes, std::int32_t value) const -> void {
    if (type == scalar_type::float_type) return set_float(relative, bytes, static_cast<float>(value));
    if (offset > bytes.size() || size > bytes.size() - offset || relative > size || size - relative < 4) return;
    if (type == scalar_type::bool_type) value = value != 0;
    ranges::copy(std::as_bytes(std::span{&value, 1}), bytes.data() + offset + relative);
  }

  auto operator==(Constant const&) const -> bool = default;
};

struct Texture {
  std::string   name;
  std::uint32_t slot{};
  auto          operator==(Texture const&) const -> bool = default;
};
enum class address_mode : std::uint8_t { wrap, mirror, clamp, border, mirror_once };

struct Sampler {
  address_mode u{address_mode::wrap}, v{address_mode::wrap};
  bool         min_linear{true}, mag_linear{true}, mip_linear{}, mip_enabled{}, anisotropic{};
  auto         operator==(Sampler const&) const -> bool = default;
};

struct Pass {
  std::string           name;
  bytecode              vertex, pixel, defaults;
  std::uint32_t         cbuffer_size{};
  std::vector<Constant> constants;
  std::vector<Texture>  textures;
  bool                  skin{};
  auto                  operator==(Pass const&) const -> bool = default;
};

struct Technique {
  std::string       name;
  std::vector<Pass> passes;
  auto              operator==(Technique const&) const -> bool = default;
};

struct Program {
  std::array<Sampler, 8> samplers{};
  std::vector<Technique> techniques;
  auto                   operator==(Program const&) const -> bool = default;
};

struct Diagnostics {
  std::string translated, warnings;
};

struct IncludeSource {
  std::string path, contents;
};

using include_result = std::expected<IncludeSource, std::string>;

struct IncludeRequest {
  std::string_view name, parent;
  bool             system;
};

using include_resolver = engine::FunctionRef<include_result(IncludeRequest)>;

inline auto reject_include(IncludeRequest) -> include_result { return std::unexpected("No shader include resolver"); }

[[nodiscard]] auto
preprocess(std::string_view source, include_resolver resolve = reject_include, std::string_view path = {})
  -> std::expected<std::string, std::string>;

auto compile(std::string_view source, Diagnostics* diagnostics = nullptr) -> std::expected<Program, std::string>;

// An empty directory disables disk access. Only the cleanup history is shared.
struct PipelineStore {
  static constexpr auto     limit{64uz << 20};
  std::string               directory, identity;
  [[nodiscard]] auto        load() const -> bytecode;
  auto                      save(bytecode const& data) const -> void;
  [[nodiscard]] static auto hash(std::span<std::byte const> data) noexcept -> std::uint64_t;
};

struct Cache {
  auto        builtin(std::span<std::byte const> key, bytecode& code, engine::FunctionRef<long()> build) const -> long;
  std::string directory;
  [[nodiscard]] auto compile(std::string_view source, bool* hit = nullptr) const -> std::expected<Program, std::string>;
  [[nodiscard]] auto translate_dxbc(std::span<std::byte const> bytes, bool* hit = nullptr) const
    -> std::expected<SpirvModule, ShaderError>;

 private:
  struct CleanupHistory;
  static CleanupHistory cleanup_;
};

namespace detail {
// Bump when either the injected effect wrapper or its compile flags change.
inline constexpr std::uint64_t effect_wrapper_revision = 7;
// Only for freshly compiled, trusted built-ins. External bytecode also requires validation.
[[nodiscard]] auto translate_builtin(std::span<std::byte const> bytes) -> std::expected<SpirvModule, ShaderError>;
[[nodiscard]] auto encode_program(Program value) -> bytecode;
[[nodiscard]] auto decode_program(std::span<std::byte const> bytes) -> std::optional<Program>;
[[nodiscard]] auto encode_spirv(SpirvModule value) -> bytecode;
[[nodiscard]] auto decode_spirv(std::span<std::byte const> bytes) -> std::optional<SpirvModule>;
}  // namespace detail
}  // namespace engine::shader
