module dnc.engine.asset.image;
import std;
import dnc.vendor.stb;
import dnc.engine.core.type;

namespace engine::image {
auto decode_media(std::span<std::uint8_t const> data, image_format format, Image* output) -> result<ImageInfo> {
  constexpr auto invalid = std::unexpected(error::invalid_stream);
  if (!std::in_range<int>(data.size())) return invalid;
  int        width{}, height{}, channels{};
  auto const length = static_cast<int>(data.size());
  if (
    !stbi_info_from_memory(data.data(), length, &width, &height, &channels)
    || width <= 0
    || height <= 0
    || static_cast<std::uint64_t>(width) * static_cast<unsigned>(height) > limit::max_image_pixels
  )
    return invalid;
  ImageInfo const info{
    .format   = format,
    .width    = static_cast<unsigned>(width),
    .height   = static_cast<unsigned>(height),
    .channels = static_cast<std::uint8_t>(format == image_format::gif ? 4 : 3)
  };
  if (output) {
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels{
      stbi_load_from_memory(data.data(), length, &width, &height, &channels, 4), stbi_image_free
    };
    if (!pixels || !std::cmp_equal(width, info.width) || !std::cmp_equal(height, info.height)) return invalid;
    output->width  = info.width;
    output->height = info.height;
    output->rgba.assign(pixels.get(), pixels.get() + info.width * info.height * 4u);
  }
  return info;
}

auto encode_media(Image const& image, image_format format) -> result<std::vector<std::byte>> {
  auto const count = std::uint64_t{image.width} * image.height;
  if (!count || count > limit::max_image_pixels || count * 4 != image.rgba.size())
    return std::unexpected(error::invalid_argument);
  auto const             width = static_cast<int>(image.width), height = static_cast<int>(image.height);
  std::vector<std::byte> output;
  auto const             collect = [](void* context, void* ptr, int length) {
    if (length <= 0) return;
    auto&       bytes = *static_cast<std::vector<std::byte>*>(context);
    auto const* begin = static_cast<std::byte const*>(ptr);
    bytes.insert(bytes.end(), begin, begin + length);
  };
  auto const ok = format == image_format::jpeg
                  ? stbi_write_jpg_to_func(collect, &output, width, height, 4, image.rgba.data(), 90)
                  : stbi_write_png_to_func(collect, &output, width, height, 4, image.rgba.data(), width * 4);
  if (!ok || output.empty()) return std::unexpected(error::invalid_stream);
  return output;
}
}  // namespace engine::image
