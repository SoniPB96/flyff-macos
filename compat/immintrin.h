// <immintrin.h> and the other x86 SIMD headers (mmintrin.h ... nmmintrin.h, wmmintrin.h, x86intrin.h forward here):
// MMX, SSE, SSE2, SSE3, SSSE3, SSE4.1, SSE4.2, POPCNT, CRC32, AES, PCLMULQDQ on arm64 through
// sse2neon v1.9.1 (compat/third_party/sse2neon.h, MIT, unmodified; sha256 78632498...bc92ed).
// NOT available: AVX, AVX2, AVX-512, FMA, F16C, BMI (__m256, _mm256_*, _mm_fmadd_ps ... do not exist);
// __cpuid / IsProcessorFeaturePresent report them absent, so code that checks the CPU takes its SSE path.
// __m128 is a NEON vector: v[i] works, MSVC's union members (v.m128_f32[i], v.m128i_u8[i]) do not.
// These forwarders shadow clang's own x86 headers, which #error on arm64.
#pragma once
#include "ff_prefix.h"
#ifndef SSE2NEON_PRECISE_MINMAX
#define SSE2NEON_PRECISE_MINMAX 1   // x86 NaN rules for _mm_min/max_*
#endif
#ifndef SSE2NEON_PRECISE_SQRT
#define SSE2NEON_PRECISE_SQRT 1     // closer to SSE's sqrt/rsqrt precision
#endif
#pragma push_macro("long")          // sse2neon and the system headers it pulls in need the real `long`
#undef long
#pragma push_macro("__int64")       // keep sse2neon from redefining the MSVC keyword __int64 as int64_t
#define __int64 __int64
#include "third_party/sse2neon.h"
#pragma pop_macro("__int64")
#pragma pop_macro("long")
#ifndef _MM_ALIGN16
#define _MM_ALIGN16 __declspec(align(16))
#endif
