/* A complete unsigned scan with SSE2 signed comparisons. No cached bounds,
 * no reads beyond the last index, no primitive restart. */
#include <emmintrin.h>

static inline void
nv14_range16(const void *data, unsigned count, unsigned *min_out, unsigned *max_out)
{
   const unsigned char *p = (const unsigned char *)data;
   const __m128i bias = _mm_set1_epi16(-32768);
   __m128i lo = _mm_set1_epi16(32767);
   __m128i hi = _mm_set1_epi16(-32768);
   while (count >= 8) {
      const __m128i u = _mm_loadu_si128((const __m128i *)p);
      const __m128i v = _mm_xor_si128(u, bias);
      lo = _mm_min_epi16(lo, v);
      hi = _mm_max_epi16(hi, v);
      p += 16;
      count -= 8;
   }
#define NV14_REDUCE(a, op) do { \
   a = op(a, _mm_shuffle_epi32(a, 0x4e)); \
   a = op(a, _mm_shuffle_epi32(a, 0xb1)); \
   a = op(a, _mm_shufflelo_epi16(a, 0xb1)); \
} while (0)
   NV14_REDUCE(lo, _mm_min_epi16);
   NV14_REDUCE(hi, _mm_max_epi16);
#undef NV14_REDUCE
   unsigned a = _mm_extract_epi16(_mm_xor_si128(lo, bias), 0);
   unsigned b = _mm_extract_epi16(_mm_xor_si128(hi, bias), 0);
   while (count--) {
      unsigned short v;
      memcpy(&v, p, 2);
      if (v < a) a = v;
      if (v > b) b = v;
      p += 2;
   }
   *min_out = a;
   *max_out = b;
}
