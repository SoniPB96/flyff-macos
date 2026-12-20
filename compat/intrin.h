#pragma once
#include "ff_prefix.h"
#include "ff_api_msvc.h"   // MSVC intrinsics (__cpuid, _BitScanForward, _Interlocked*, __rdtsc, ...)
#include "immintrin.h"     // SSE..SSE4.2 through sse2neon, as MSVC's <intrin.h> pulls in <immintrin.h>
