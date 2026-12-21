export module dnc.engine.script.dialect;
import std;
import dnc.engine.script;

export namespace engine::script {
// The mask ABI reserves 32 slots, including future dialects.
// NOLINTNEXTLINE(performance-enum-size)
enum class Dialect : std::uint32_t {
  core     = 1U << 0U,
  ph3_woo  = 1U << 1U,
  ph3sx    = 1U << 2U,
  zlabel   = 1U << 3U,
  dnh_012m = 1U << 4U,
  overlay  = 1U << 5U
};
using DialectMask = std::uint32_t;

constexpr auto operator|(Dialect a, Dialect b) noexcept -> DialectMask {
  return std::to_underlying(a) | std::to_underlying(b);
}

constexpr auto operator|(DialectMask a, Dialect b) noexcept -> DialectMask { return a | std::to_underlying(b); }

constexpr auto operator|(Dialect a, DialectMask b) noexcept -> DialectMask { return b | a; }

[[nodiscard]] constexpr auto matches(DialectMask mask, Dialect active) noexcept -> bool {
  return (mask & std::to_underlying(active)) != 0;
}

struct SyntaxFeatures {
  bool script_version_2{}, slash_comments{true}, include_directive{true}, compound_assign{true}, bitwise_ops{},
    ternary_op{}, case_fallthrough{};

  [[nodiscard]] constexpr auto bits() const noexcept -> std::uint64_t {
    return unsigned(script_version_2)
         | (unsigned(slash_comments) << 1U)
         | (unsigned(include_directive) << 2U)
         | (unsigned(compound_assign) << 3U)
         | (unsigned(bitwise_ops) << 4U)
         | (unsigned(ternary_op) << 5U)
         | (unsigned(case_fallthrough) << 6U);
  }
};
enum class CurrentDirMode : std::uint8_t { included_file, root_script };
enum class LineBreakMode : std::uint8_t { bracket_r, backslash_n };
enum class RngMode : std::uint8_t { woo_std_uniform, ph3_mt_u32 };

struct SemanticsConfig {
  CurrentDirMode current_dir{CurrentDirMode::included_file};
  LineBreakMode  line_break{LineBreakMode::bracket_r};
  RngMode        rng{RngMode::woo_std_uniform};
  bool           strict_overlay_conflict{true};

  [[nodiscard]] constexpr auto bits() const noexcept -> std::uint64_t {
    return unsigned(current_dir)
         | (unsigned(line_break) << 8U)
         | (unsigned(rng) << 16U)
         | (unsigned(strict_overlay_conflict) << 24U);
  }
};

struct DialectProfile {
  Dialect         active{Dialect::ph3_woo};
  DialectMask     enabled{Dialect::core | Dialect::ph3_woo};
  SyntaxFeatures  syntax{};
  SemanticsConfig semantics{};

  [[nodiscard]] static constexpr auto ph3_woo_default() noexcept -> DialectProfile { return {}; }

  [[nodiscard]] auto fingerprint(std::uint64_t seed = 14695981039346656037ULL) const noexcept -> std::uint64_t {
    std::array<std::uint64_t, 4> fields{std::to_underlying(active), enabled, syntax.bits(), semantics.bits()};
    return ::engine::script::fingerprint(std::as_bytes(std::span(fields)), seed);
  }
};

template<class Entry>
struct ApiOverlayEntry {
  Entry       entry;
  bool        allow_override{};
  DialectMask dialects{std::to_underlying(Dialect::core)};
};

// Resolve into a private table. A rejected extension must leave every slot untouched.
template<class Entry>
[[nodiscard]] auto resolve_bindings(
  std::span<Entry const>                  base,
  std::span<ApiOverlayEntry<Entry> const> overlays,
  DialectProfile const&                   profile
) -> std::expected<std::vector<Entry>, std::string> {
  std::vector<Entry> result;
  result.reserve(base.size() + overlays.size());
  for (auto const& entry: base) {
    if constexpr (requires { entry.dialects; })
      if (!(profile.enabled & entry.dialects)) continue;
    result.push_back(entry);
  }
  for (auto const& spec: overlays) {
    if (!(profile.enabled & spec.dialects)) continue;
    auto const it = std::ranges::find(result, spec.entry.name, &Entry::name);
    if (it == result.end()) result.push_back(spec.entry);
    else if (spec.allow_override) *it = spec.entry;
    else if (profile.semantics.strict_overlay_conflict)
      return std::unexpected("Conflicting script binding: " + std::string(spec.entry.name));
  }
  return result;
}
}  // namespace engine::script
