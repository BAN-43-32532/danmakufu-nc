module;
#include <src/webp/decode.h>
export module dnc.vendor.webp;
export using ::WebPBitstreamFeatures;
export using ::WebPDecodeRGBAInto;
export inline auto webp_features(uint8_t const* bytes, size_t size, WebPBitstreamFeatures* features) noexcept
  -> VP8StatusCode {
  return WebPGetFeaturesInternal(bytes, size, features, WEBP_DECODER_ABI_VERSION);
}
export using ::VP8_STATUS_OK;
