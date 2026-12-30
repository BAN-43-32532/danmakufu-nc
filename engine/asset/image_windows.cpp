module;
// clang-format off
#include <version>
#include <windows.h>
#include <objbase.h>
#include <shlwapi.h>
#include <unknwn.h>
#include <wincodec.h>
// clang-format on
module dnc.engine.asset.image;
import std;
import dnc.engine.graphics.com;
import dnc.engine.core.type;

namespace engine::image {
namespace {
using byte                = std::uint8_t;
using bytes_view          = std::span<byte const>;
constexpr auto invalid    = std::unexpected(error::invalid_stream);
constexpr auto max_pixels = limit::max_image_pixels;
}  // namespace

// Select a specific system decoder after identifying the signature.
[[nodiscard]] auto decode_media(bytes_view data, image_format format, Image* output) -> result<ImageInfo> {
  using graphics::detail::Com;
  if (data.size() > std::numeric_limits<unsigned int>::max()) return invalid;

  struct Apartment {
    HRESULT status{CoInitializeEx(nullptr, COINIT_MULTITHREADED)};

    ~Apartment() {
      if (SUCCEEDED(status)) CoUninitialize();
    }
  } apartment;

  if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE) return invalid;
  Com<IStream> stream;
  *stream.put() = SHCreateMemStream(data.data(), static_cast<UINT>(data.size()));
  Com<IWICBitmapDecoder>     decoder;
  Com<IWICBitmapFrameDecode> frame;
  bool const                 gif        = format == image_format::gif;
  auto const&                decoder_id = gif ? CLSID_WICGifDecoder : CLSID_WICJpegDecoder;
  ImageInfo                  info{format, 0, 0, static_cast<byte>(gif ? 4 : 3)};
  if (
    !stream
    || FAILED(CoCreateInstance(decoder_id, nullptr, CLSCTX_INPROC_SERVER, IID_IWICBitmapDecoder, decoder.address()))
    || FAILED(IWICBitmapDecoder_Initialize(decoder.get(), stream.get(), WICDecodeMetadataCacheOnDemand))
    || FAILED(IWICBitmapDecoder_GetFrame(decoder.get(), 0, frame.put()))
    || FAILED(IWICBitmapFrameDecode_GetSize(frame.get(), &info.width, &info.height))
    || !info.width
    || !info.height
    || std::size_t{info.width} * info.height > max_pixels
  )
    return invalid;
  if (output) {
    Com<IWICBitmapSource> rgba;
    if (
      FAILED(WICConvertBitmapSource(
        GUID_WICPixelFormat32bppRGBA, reinterpret_cast<IWICBitmapSource*>(frame.get()), rgba.put()
      ))
    )
      return invalid;
    output->width   = info.width;
    output->height  = info.height;
    auto const size = info.width * info.height * 4;
    output->rgba.resize(size);
    if (FAILED(IWICBitmapSource_CopyPixels(rgba.get(), nullptr, info.width * 4, size, output->rgba.data())))
      return invalid;
  }
  return info;
}

auto encode_media(Image const& image, image_format format) -> result<std::vector<std::byte>> {
  auto const& encoder_id = format == image_format::jpeg ? CLSID_WICJpegEncoder : CLSID_WICPngEncoder;
  using graphics::detail::Com;
  auto const w = image.width, h = image.height;
  if (!w || !h || std::size_t{w} * h > max_pixels || image.rgba.size() != std::size_t{w} * h * 4) return invalid;
  if (
    std::size_t{w} * 4 > std::numeric_limits<UINT>::max() || std::size_t{h} * w * 4 > std::numeric_limits<UINT>::max()
  )
    return invalid;

  struct Apartment {
    HRESULT status{CoInitializeEx(nullptr, COINIT_MULTITHREADED)};

    ~Apartment() {
      if (SUCCEEDED(status)) CoUninitialize();
    }
  } apartment;

  if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE) return invalid;
  Com<IStream> stream;
  *stream.put() = SHCreateMemStream(nullptr, 0);
  Com<IWICBitmapEncoder>     encoder;
  Com<IWICBitmapFrameEncode> frame;
  WICPixelFormatGUID         pixel_format =
    IsEqualGUID(encoder_id, CLSID_WICJpegEncoder) ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA;
  if (
    !stream
    || FAILED(CoCreateInstance(encoder_id, nullptr, CLSCTX_INPROC_SERVER, IID_IWICBitmapEncoder, encoder.address()))
    || FAILED(IWICBitmapEncoder_Initialize(encoder.get(), stream.get(), WICBitmapEncoderNoCache))
    || FAILED(IWICBitmapEncoder_CreateNewFrame(encoder.get(), frame.put(), nullptr))
    || FAILED(IWICBitmapFrameEncode_Initialize(frame.get(), nullptr))
    || FAILED(IWICBitmapFrameEncode_SetSize(frame.get(), w, h))
    || FAILED(IWICBitmapFrameEncode_SetPixelFormat(frame.get(), &pixel_format))
  )
    return invalid;
  // SetPixelFormat negotiates the layout. JPEG normally selects packed BGR.
  bool const alpha = IsEqualGUID(pixel_format, GUID_WICPixelFormat32bppBGRA);
  if (!alpha && !IsEqualGUID(pixel_format, GUID_WICPixelFormat24bppBGR)) return invalid;
  auto const        channels = alpha ? 4u : 3u;
  auto const        stride   = w * channels;
  auto const        total    = stride * h;
  std::vector<BYTE> pixels(total);
  for (std::size_t i = 0, dst = 0; i < image.rgba.size(); i += 4, dst += channels) {
    pixels[dst]     = image.rgba[i + 2];
    pixels[dst + 1] = image.rgba[i + 1];
    pixels[dst + 2] = image.rgba[i];
    if (alpha) pixels[dst + 3] = image.rgba[i + 3];
  }
  if (
    FAILED(IWICBitmapFrameEncode_WritePixels(frame.get(), h, stride, total, pixels.data()))
    || FAILED(IWICBitmapFrameEncode_Commit(frame.get()))
    || FAILED(IWICBitmapEncoder_Commit(encoder.get()))
  )
    return invalid;
  STATSTG       stat{};
  LARGE_INTEGER zero{};
  if (FAILED(IStream_Stat(stream.get(), &stat, STATFLAG_NONAME)) || stat.cbSize.QuadPart <= 0) return invalid;
  if (stat.cbSize.QuadPart > std::numeric_limits<std::int32_t>::max()) return invalid;
  if (FAILED(IStream_Seek(stream.get(), zero, STREAM_SEEK_SET, nullptr))) return invalid;
  std::vector<std::byte> out(static_cast<std::size_t>(stat.cbSize.QuadPart));
  ULONG                  read{};
  if (FAILED(IStream_Read(stream.get(), out.data(), static_cast<ULONG>(out.size()), &read)) || read != out.size())
    return invalid;
  return out;
}
}  // namespace engine::image
