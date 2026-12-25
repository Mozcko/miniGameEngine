#pragma once

// A few floats at once, for the loops of this module (#501): AVX2 (8), if the compiler may use it
// (-march=native, /arch:AVX2), else SSE2 (4: every x86-64) or NEON (4: every ARM64). MGE_SIMD_LANES is 1 when
// there is none of them, or with MGE_SIMD=OFF, and then this header has nothing more.
// Each operation gives the same as the scalar one, bit by bit. Not installed: include it only in .cpp files.
#include <cstdint>

#if defined(MGE_NO_SIMD)
#define MGE_SIMD_LANES 1
#elif defined(__AVX2__)
#include <immintrin.h>
#define MGE_SIMD_LANES 8
#elif defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#define MGE_SIMD_LANES 4
#elif defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#define MGE_SIMD_LANES 4
#else
#define MGE_SIMD_LANES 1
#endif

#if MGE_SIMD_LANES > 1
namespace mge::simd {

    inline constexpr int kLanes = MGE_SIMD_LANES;

#if defined(__AVX2__)
    struct Mask {
        __m256 v;
    };
    struct Floats {
        __m256 v;
        Floats(__m256 value) : v(value) {}
        Floats(float value) : v(_mm256_set1_ps(value)) {}
        static Floats load(const float* from) { return _mm256_loadu_ps(from); }
        void store(float* to) const { _mm256_storeu_ps(to, v); }
    };
    inline Floats operator+(Floats a, Floats b) {
        return _mm256_add_ps(a.v, b.v);
    }
    inline Floats operator-(Floats a, Floats b) {
        return _mm256_sub_ps(a.v, b.v);
    }
    inline Floats operator*(Floats a, Floats b) {
        return _mm256_mul_ps(a.v, b.v);
    }
    inline Floats operator/(Floats a, Floats b) {
        return _mm256_div_ps(a.v, b.v);
    }
    inline Floats min(Floats a, Floats b) {
        return _mm256_min_ps(a.v, b.v);
    }
    inline Floats max(Floats a, Floats b) {
        return _mm256_max_ps(a.v, b.v);
    }
    inline Floats abs(Floats a) {
        return _mm256_andnot_ps(_mm256_set1_ps(-0.0f), a.v);
    }
    inline Mask operator>(Floats a, Floats b) {
        return {_mm256_cmp_ps(a.v, b.v, _CMP_GT_OQ)};
    }
    inline Mask operator>=(Floats a, Floats b) {
        return {_mm256_cmp_ps(a.v, b.v, _CMP_GE_OQ)};
    }
    inline Mask operator&(Mask a, Mask b) {
        return {_mm256_and_ps(a.v, b.v)};
    }
    inline Mask operator|(Mask a, Mask b) {
        return {_mm256_or_ps(a.v, b.v)};
    }
    inline Mask operator~(Mask a) {
        return {_mm256_xor_ps(a.v, _mm256_castsi256_ps(_mm256_set1_epi32(-1)))};
    }
    // The value where the mask is set, else 0
    inline Floats keep(Mask mask, Floats value) {
        return _mm256_and_ps(mask.v, value.v);
    }
    inline Floats floor(Floats a) {
        return _mm256_floor_ps(a.v);
    }
    // Of floats without a fraction
    inline void storeInts(Floats a, std::int32_t* to) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(to), _mm256_cvttps_epi32(a.v));
    }
    // The same modulo 256: 0..255, also for negative ones
    inline void storeCells(Floats a, std::int32_t* to) {
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(to),
                            _mm256_and_si256(_mm256_cvttps_epi32(a.v), _mm256_set1_epi32(255)));
    }
    inline Floats fromInts(const std::int32_t* from) {
        return _mm256_cvtepi32_ps(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(from)));
    }
    // x, y and z of rows[index[lane]]
    inline void loadRows(const float (*rows)[4], const std::int32_t* index, Floats& x, Floats& y, Floats& z) {
        const auto pair = [&](int lane) {
            return _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_loadu_ps(rows[index[lane]])),
                                        _mm_loadu_ps(rows[index[lane + 4]]), 1);
        };
        const __m256 a = pair(0), b = pair(1), c = pair(2), d = pair(3);
        const __m256 abLow = _mm256_unpacklo_ps(a, b), cdLow = _mm256_unpacklo_ps(c, d);
        x = _mm256_shuffle_ps(abLow, cdLow, _MM_SHUFFLE(1, 0, 1, 0));
        y = _mm256_shuffle_ps(abLow, cdLow, _MM_SHUFFLE(3, 2, 3, 2));
        z = _mm256_shuffle_ps(_mm256_unpackhi_ps(a, b), _mm256_unpackhi_ps(c, d), _MM_SHUFFLE(1, 0, 1, 0));
    }
#elif defined(__SSE2__) || defined(_M_X64)
    struct Mask {
        __m128 v;
    };
    struct Floats {
        __m128 v;
        Floats(__m128 value) : v(value) {}
        Floats(float value) : v(_mm_set1_ps(value)) {}
        static Floats load(const float* from) { return _mm_loadu_ps(from); }
        void store(float* to) const { _mm_storeu_ps(to, v); }
    };
    inline Floats operator+(Floats a, Floats b) {
        return _mm_add_ps(a.v, b.v);
    }
    inline Floats operator-(Floats a, Floats b) {
        return _mm_sub_ps(a.v, b.v);
    }
    inline Floats operator*(Floats a, Floats b) {
        return _mm_mul_ps(a.v, b.v);
    }
    inline Floats operator/(Floats a, Floats b) {
        return _mm_div_ps(a.v, b.v);
    }
    inline Floats min(Floats a, Floats b) {
        return _mm_min_ps(a.v, b.v);
    }
    inline Floats max(Floats a, Floats b) {
        return _mm_max_ps(a.v, b.v);
    }
    inline Floats abs(Floats a) {
        return _mm_andnot_ps(_mm_set1_ps(-0.0f), a.v);
    }
    inline Mask operator>(Floats a, Floats b) {
        return {_mm_cmpgt_ps(a.v, b.v)};
    }
    inline Mask operator>=(Floats a, Floats b) {
        return {_mm_cmpge_ps(a.v, b.v)};
    }
    inline Mask operator&(Mask a, Mask b) {
        return {_mm_and_ps(a.v, b.v)};
    }
    inline Mask operator|(Mask a, Mask b) {
        return {_mm_or_ps(a.v, b.v)};
    }
    inline Mask operator~(Mask a) {
        return {_mm_xor_ps(a.v, _mm_castsi128_ps(_mm_set1_epi32(-1)))};
    }
    // The value where the mask is set, else 0
    inline Floats keep(Mask mask, Floats value) {
        return _mm_and_ps(mask.v, value.v);
    }
    // SSE2 can't round down: by way of an integer, so for less than 2^31 in size
    inline Floats floor(Floats a) {
        const Floats towardsZero = _mm_cvtepi32_ps(_mm_cvttps_epi32(a.v));
        return towardsZero - keep(towardsZero > a, 1.0f);
    }
    // Of floats without a fraction
    inline void storeInts(Floats a, std::int32_t* to) {
        _mm_storeu_si128(reinterpret_cast<__m128i*>(to), _mm_cvttps_epi32(a.v));
    }
    // The same modulo 256: 0..255, also for negative ones
    inline void storeCells(Floats a, std::int32_t* to) {
        _mm_storeu_si128(reinterpret_cast<__m128i*>(to),
                         _mm_and_si128(_mm_cvttps_epi32(a.v), _mm_set1_epi32(255)));
    }
    inline Floats fromInts(const std::int32_t* from) {
        return _mm_cvtepi32_ps(_mm_loadu_si128(reinterpret_cast<const __m128i*>(from)));
    }
    // x, y and z of rows[index[lane]]
    inline void loadRows(const float (*rows)[4], const std::int32_t* index, Floats& x, Floats& y, Floats& z) {
        const __m128 a = _mm_loadu_ps(rows[index[0]]), b = _mm_loadu_ps(rows[index[1]]);
        const __m128 c = _mm_loadu_ps(rows[index[2]]), d = _mm_loadu_ps(rows[index[3]]);
        const __m128 abLow = _mm_unpacklo_ps(a, b), cdLow = _mm_unpacklo_ps(c, d);
        x = _mm_movelh_ps(abLow, cdLow);
        y = _mm_movehl_ps(cdLow, abLow);
        z = _mm_movelh_ps(_mm_unpackhi_ps(a, b), _mm_unpackhi_ps(c, d));
    }
#else
    struct Mask {
        uint32x4_t v;
    };
    struct Floats {
        float32x4_t v;
        Floats(float32x4_t value) : v(value) {}
        Floats(float value) : v(vdupq_n_f32(value)) {}
        static Floats load(const float* from) { return vld1q_f32(from); }
        void store(float* to) const { vst1q_f32(to, v); }
    };
    inline Floats operator+(Floats a, Floats b) {
        return vaddq_f32(a.v, b.v);
    }
    inline Floats operator-(Floats a, Floats b) {
        return vsubq_f32(a.v, b.v);
    }
    inline Floats operator*(Floats a, Floats b) {
        return vmulq_f32(a.v, b.v);
    }
    inline Floats operator/(Floats a, Floats b) {
        return vdivq_f32(a.v, b.v);
    }
    inline Floats min(Floats a, Floats b) {
        return vminq_f32(a.v, b.v);
    }
    inline Floats max(Floats a, Floats b) {
        return vmaxq_f32(a.v, b.v);
    }
    inline Floats abs(Floats a) {
        return vabsq_f32(a.v);
    }
    inline Mask operator>(Floats a, Floats b) {
        return {vcgtq_f32(a.v, b.v)};
    }
    inline Mask operator>=(Floats a, Floats b) {
        return {vcgeq_f32(a.v, b.v)};
    }
    inline Mask operator&(Mask a, Mask b) {
        return {vandq_u32(a.v, b.v)};
    }
    inline Mask operator|(Mask a, Mask b) {
        return {vorrq_u32(a.v, b.v)};
    }
    inline Mask operator~(Mask a) {
        return {vmvnq_u32(a.v)};
    }
    // The value where the mask is set, else 0
    inline Floats keep(Mask mask, Floats value) {
        return vreinterpretq_f32_u32(vandq_u32(mask.v, vreinterpretq_u32_f32(value.v)));
    }
    inline Floats floor(Floats a) {
        return vrndmq_f32(a.v);
    }
    // Of floats without a fraction
    inline void storeInts(Floats a, std::int32_t* to) {
        vst1q_s32(to, vcvtq_s32_f32(a.v));
    }
    // The same modulo 256: 0..255, also for negative ones
    inline void storeCells(Floats a, std::int32_t* to) {
        vst1q_s32(to, vandq_s32(vcvtq_s32_f32(a.v), vdupq_n_s32(255)));
    }
    inline Floats fromInts(const std::int32_t* from) {
        return vcvtq_f32_s32(vld1q_s32(from));
    }
    // x, y and z of rows[index[lane]]
    inline void loadRows(const float (*rows)[4], const std::int32_t* index, Floats& x, Floats& y, Floats& z) {
        const float32x4_t a = vld1q_f32(rows[index[0]]), b = vld1q_f32(rows[index[1]]);
        const float32x4_t c = vld1q_f32(rows[index[2]]), d = vld1q_f32(rows[index[3]]);
        const float32x4_t abEven = vtrn1q_f32(a, b), abOdd = vtrn2q_f32(a, b);
        const float32x4_t cdEven = vtrn1q_f32(c, d), cdOdd = vtrn2q_f32(c, d);
        x = vcombine_f32(vget_low_f32(abEven), vget_low_f32(cdEven));
        y = vcombine_f32(vget_low_f32(abOdd), vget_low_f32(cdOdd));
        z = vcombine_f32(vget_high_f32(abEven), vget_high_f32(cdEven));
    }
#endif

} // namespace mge::simd
#endif
