export module dnc.engine.asset.image;
import std;
import dnc.engine.core.type;

export namespace engine::image {
enum class image_format : std::uint8_t { png, bmp, tga, jpeg, dds_bc3, dds_bc1, dds_bc2, dds_rgb, gif };

struct ImageInfo {
  image_format  format{};
  std::uint32_t width{}, height{};
  std::uint8_t  channels{};
};

struct Image {
  std::uint32_t             width{}, height{};
  std::vector<std::uint8_t> rgba;

  // Half-open nonzero coverage. Invalid after analysis means fully transparent.
  struct Bounds {
    std::uint32_t min_x{}, min_y{}, max_x{}, max_y{};
    bool          valid{};
    auto          operator==(Bounds const&) const -> bool = default;
  };

  Bounds opaque_bounds{};
  bool   has_semi_alpha{}, opaque{}, analyzed{};
};

auto               analyze_alpha(Image& image) noexcept -> void;
[[nodiscard]] auto premultiply_rgba(Image const& src) -> result<Image>;
auto               probe(std::span<std::byte const> bytes) -> result<ImageInfo>;

struct DecodeDiagnostic {
  std::string_view stage{};
  int              zlib_rc{};
};

[[nodiscard]] auto decode(std::span<std::byte const> bytes, DecodeDiagnostic* diagnostic = nullptr) -> result<Image>;
auto               encode_bmp(Image const& image) -> result<std::vector<std::byte>>;
auto               encode_image(Image const& image, int format) -> result<std::vector<std::byte>>;
auto               apply_color_key(Image& image, bool enabled) -> void;
auto               dilate_alpha_edges(Image& image) -> void;
}  // namespace engine::image

namespace engine::image {
auto decode_media(std::span<std::uint8_t const> data, image_format format, Image* output) -> result<ImageInfo>;
auto encode_media(Image const& image, image_format format) -> result<std::vector<std::byte>>;
}  // namespace engine::image
