module;
#if defined(__GNUC__) && !defined(__clang__)
#  include <emmintrin.h>
#endif
export module dnc.vendor.intrinsic;

#if defined(__GNUC__) && !defined(__clang__)
export {
  using ::__m128i;
  using ::__m128i_u;
  using ::_mm_add_epi16;
  using ::_mm_add_epi8;
  using ::_mm_and_si128;
  using ::_mm_andnot_si128;
  using ::_mm_avg_epu8;
  using ::_mm_cmpgt_epi16;
  using ::_mm_cvtsi128_si32;
  using ::_mm_cvtsi32_si128;
  using ::_mm_loadu_si128;
  using ::_mm_max_epi16;
  using ::_mm_min_epi16;
  using ::_mm_or_si128;
  using ::_mm_packus_epi16;
  using ::_mm_set1_epi8;
  using ::_mm_setzero_si128;
  using ::_mm_storeu_si128;
  using ::_mm_sub_epi16;
  using ::_mm_sub_epi8;
  using ::_mm_unpacklo_epi8;
  using ::_mm_xor_si128;

  template<int Mask>
  inline auto shuffle_epi32(__m128i value) -> __m128i {
    return _mm_shuffle_epi32(value, Mask);
  }

  template<int Bytes>
  inline auto shift_si128(__m128i value) -> __m128i {
    return _mm_slli_si128(value, Bytes);
  }
}
#endif
