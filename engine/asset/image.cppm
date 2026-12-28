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
};

auto probe(std::span<std::byte const> bytes) -> result<ImageInfo>;
auto decode(std::span<std::byte const> bytes) -> result<Image>;
auto encode_bmp(Image const& image) -> result<std::vector<std::byte>>;
auto encode_image(Image const& image, int format) -> result<std::vector<std::byte>>;
auto apply_color_key(Image& image, bool enabled) -> void;
auto dilate_alpha_edges(Image& image) -> void;
}  // namespace engine::image
