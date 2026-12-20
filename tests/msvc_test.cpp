// msvc package test: typical MSVC / x86 game-code snippets, compiled unchanged with the game prefix
// (tools/cc.sh) and run with checks. Build + run: tests/run_msvc_test.sh
// Sections: SSE math (sse2neon), MSVC intrinsics + virtual CPUID, SEH emulation, *_s CRT, other CRT names.
#include <intrin.h>
#include <xmmintrin.h>
#include <emmintrin.h>
#include <pmmintrin.h>
#include <tmmintrin.h>
#include <smmintrin.h>
#include <nmmintrin.h>
#include <wmmintrin.h>
#include <immintrin.h>
#include <tchar.h>

// user32 functions afx.cpp (kernel package, linked for its CRT helpers) references
int LoadString(HINSTANCE, UINT, char*, int) { return 0; }
int MessageBox(HWND, const char*, const char*, UINT) { return IDOK; }

static int g_checks, g_failed;
#define CHECK(c) do { g_checks++; if (!(c)) { g_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static bool feq(float a, float b, float eps = 1e-5f) { return fabsf(a - b) <= eps; }
static bool v4eq(__m128 v, float a, float b, float c, float d, float eps = 1e-5f) {
    _MM_ALIGN16 float f[4];
    _mm_store_ps(f, v);
    return feq(f[0], a, eps) && feq(f[1], b, eps) && feq(f[2], c, eps) && feq(f[3], d, eps);
}
static bool i4eq(__m128i v, int a, int b, int c, int d) {
    __declspec(align(16)) int i[4];
    _mm_store_si128((__m128i*)i, v);
    return i[0] == a && i[1] == b && i[2] == c && i[3] == d;
}

// ================================================================= SSE vector math
struct __declspec(align(16)) Vec4 {            // a typical SIMD vector class
    __m128 m;
    Vec4(__m128 v) : m(v) {}
    Vec4(float x, float y, float z, float w) : m(_mm_set_ps(w, z, y, x)) {}
    Vec4 operator+(const Vec4& o) const { return _mm_add_ps(m, o.m); }
    Vec4 operator*(float s) const { return _mm_mul_ps(m, _mm_set1_ps(s)); }
    float Dot(const Vec4& o) const {               // SSE1-only horizontal add
        __m128 p = _mm_mul_ps(m, o.m);
        __m128 s = _mm_shuffle_ps(p, p, _MM_SHUFFLE(2, 3, 0, 1));
        __m128 t = _mm_add_ps(p, s);
        s = _mm_movehl_ps(s, t);
        return _mm_cvtss_f32(_mm_add_ss(t, s));
    }
};
// row vector * row-major 4x4 matrix (D3D convention)
static __m128 Transform(__m128 v, const float* m) {
    __m128 r = _mm_mul_ps(_mm_shuffle_ps(v, v, _MM_SHUFFLE(0, 0, 0, 0)), _mm_loadu_ps(m + 0));
    r = _mm_add_ps(r, _mm_mul_ps(_mm_shuffle_ps(v, v, _MM_SHUFFLE(1, 1, 1, 1)), _mm_loadu_ps(m + 4)));
    r = _mm_add_ps(r, _mm_mul_ps(_mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 2, 2, 2)), _mm_loadu_ps(m + 8)));
    return _mm_add_ps(r, _mm_mul_ps(_mm_shuffle_ps(v, v, _MM_SHUFFLE(3, 3, 3, 3)), _mm_loadu_ps(m + 12)));
}
// ARGB modulate, 4 pixels at a time (SSE2 integer path of a software blitter)
static DWORD Modulate(DWORD a, DWORD b) {
    __m128i z = _mm_setzero_si128();
    __m128i x = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)a), z);
    __m128i y = _mm_unpacklo_epi8(_mm_cvtsi32_si128((int)b), z);
    __m128i p = _mm_srli_epi16(_mm_mullo_epi16(x, y), 8);
    return (DWORD)_mm_cvtsi128_si32(_mm_packus_epi16(p, z));
}
static unsigned Crc32c(const char* s) {
    unsigned c = 0xFFFFFFFF;
    while (*s) c = _mm_crc32_u8(c, (unsigned char)*s++);
    return ~c;
}
static void test_sse() {
    CHECK(sizeof(__m128) == 16 && alignof(__m128) == 16 && sizeof(__m128i) == 16 && sizeof(__m128d) == 16);
    __m128 a = _mm_set_ps(4, 3, 2, 1), b = _mm_set1_ps(2);
    CHECK(v4eq(_mm_add_ps(_mm_mul_ps(a, b), a), 3, 6, 9, 12));
    CHECK(v4eq(_mm_sub_ps(a, b), -1, 0, 1, 2) && v4eq(_mm_div_ps(a, b), 0.5f, 1, 1.5f, 2));
    __m128 c = _mm_setr_ps(5, 6, 7, 8);
    __m128 m = _mm_mul_ps(a, c), h = _mm_hadd_ps(m, m);
    CHECK(feq(_mm_cvtss_f32(_mm_hadd_ps(h, h)), 70));                    // SSE3
    CHECK(v4eq(_mm_dp_ps(a, c, 0xF1), 70, 0, 0, 0));                     // SSE4.1
    CHECK(feq(Vec4(1, 2, 3, 4).Dot(Vec4(5, 6, 7, 8)), 70));
    CHECK(v4eq((Vec4(1, 2, 3, 4) + Vec4(1, 1, 1, 1) * 3).m, 4, 5, 6, 7));
    const float T[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 20, 30, 1};
    CHECK(v4eq(Transform(_mm_setr_ps(1, 2, 3, 1), T), 11, 22, 33, 1));
    CHECK(v4eq(_mm_sqrt_ps(_mm_setr_ps(4, 9, 16, 25)), 2, 3, 4, 5));
    CHECK(v4eq(_mm_rsqrt_ps(_mm_set1_ps(4)), 0.5f, 0.5f, 0.5f, 0.5f, 2e-3f));
    CHECK(v4eq(_mm_rcp_ps(_mm_set1_ps(4)), 0.25f, 0.25f, 0.25f, 0.25f, 1e-3f));
    __m128 p = _mm_setr_ps(1, 5, 3, 7), q = _mm_setr_ps(4, 2, 6, 0);
    CHECK(v4eq(_mm_min_ps(p, q), 1, 2, 3, 0) && v4eq(_mm_max_ps(p, q), 4, 5, 6, 7));
    CHECK(_mm_movemask_ps(_mm_cmplt_ps(a, _mm_set1_ps(2.5f))) == 3);
    __m128 r = _mm_setr_ps(1.5f, 2.5f, -1.5f, 3.7f);
    CHECK(i4eq(_mm_cvtps_epi32(r), 2, 2, -2, 4) && i4eq(_mm_cvttps_epi32(r), 1, 2, -1, 3));
    CHECK(_mm_cvt_ss2si(_mm_set_ss(2.5f)) == 2 && _mm_cvtt_ss2si(_mm_set_ss(-2.7f)) == -2);
    float u[5] = {0, 1, 2, 3, 4};
    CHECK(v4eq(_mm_loadu_ps(u + 1), 1, 2, 3, 4));
    _MM_ALIGN16 float al[4];
    __declspec(align(16)) float al2[4];
    CHECK(((uintptr_t)al & 15) == 0 && ((uintptr_t)al2 & 15) == 0);
    float* heap = (float*)_mm_malloc(64, 16);
    CHECK(heap && ((uintptr_t)heap & 15) == 0);
    _mm_store_ps(heap, a);
    CHECK(heap[3] == 4);
    _mm_free(heap);
    // SSE2 integers
    CHECK(i4eq(_mm_add_epi32(_mm_setr_epi32(1, 2, 3, 4), _mm_setr_epi32(10, 20, 30, 40)), 11, 22, 33, 44));
    __m128i sat = _mm_packus_epi16(_mm_setr_epi16(300, -5, 128, 0, 0, 0, 0, 0), _mm_setzero_si128());
    CHECK((_mm_cvtsi128_si32(sat) & 0xFFFFFF) == 0x8000FF);
    CHECK((DWORD)_mm_cvtsi128_si32(_mm_avg_epu8(_mm_set1_epi32((int)0xFF00FF00), _mm_set1_epi32(0x00FF00FF))) == 0x80808080);
    CHECK(Modulate(0x80FF4020, 0x80808080) == 0x407F2010);
    const char blk[17] = "find the x here!";
    unsigned idx = 99;
    unsigned mask = (unsigned)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)blk), _mm_set1_epi8('x')));
    CHECK(_BitScanForward((DWORD*)&idx, mask) && idx == 9);
    // SSSE3 / SSE4.1 / SSE4.2 / POPCNT / AES / PCLMUL
    __m128i bytes = _mm_setr_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
    __m128i rev = _mm_shuffle_epi8(bytes, _mm_setr_epi8(15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0));
    CHECK(_mm_extract_epi8(rev, 0) == 15 && _mm_extract_epi8(rev, 15) == 0);
    CHECK(_mm_extract_epi16(_mm_abs_epi16(_mm_set1_epi16(-7)), 3) == 7);
    CHECK(v4eq(_mm_floor_ps(_mm_setr_ps(1.7f, -1.2f, 2, -0.5f)), 1, -2, 2, -1));
    CHECK(v4eq(_mm_round_ps(_mm_setr_ps(2.5f, 3.5f, -2.5f, 0.4f), _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC), 2, 4, -2, 0));
    CHECK(v4eq(_mm_blendv_ps(a, c, _mm_castsi128_ps(_mm_setr_epi32(0, -1, 0, -1))), 1, 6, 3, 8));
    CHECK(_mm_extract_epi32(_mm_mullo_epi32(_mm_set1_epi32(-3), _mm_set1_epi32(7)), 2) == -21);
    CHECK(i4eq(_mm_min_epi32(_mm_setr_epi32(1, -5, 3, 9), _mm_setr_epi32(0, 2, 3, -9)), 0, -5, 3, -9));
    CHECK(Crc32c("123456789") == 0xE3069283);                             // CRC-32C check value
    CHECK(_mm_popcnt_u32(0xF0F0) == 8);
    __m128i gt = _mm_cmpgt_epi64(_mm_set_epi64x(5, -1), _mm_set_epi64x(2, 0));
    CHECK(_mm_extract_epi64(gt, 1) == -1 && _mm_extract_epi64(gt, 0) == 0);
    __m128i aes = _mm_aesenc_si128(_mm_setzero_si128(), _mm_setzero_si128());
    CHECK(_mm_movemask_epi8(_mm_cmpeq_epi8(aes, _mm_set1_epi8(0x63))) == 0xFFFF);   // SubBytes(0) = 0x63
    CHECK(_mm_cvtsi128_si32(_mm_clmulepi64_si128(_mm_cvtsi32_si128(3), _mm_cvtsi32_si128(3), 0)) == 5);
    // MXCSR / prefetch / fences / double precision
    unsigned csr = _mm_getcsr();
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
    _mm_setcsr(csr);
    _mm_prefetch((const char*)u, _MM_HINT_T0);
    _mm_sfence(); _mm_lfence(); _mm_mfence(); _mm_pause();
    __m128d d = _mm_add_pd(_mm_set_pd(2.0, 1.0), _mm_set1_pd(0.5));
    CHECK(_mm_cvtsd_f64(d) == 1.5);
    _mm_empty();
}

// ================================================================= intrinsics and CPUID
static bool HasSSE2() { int i[4]; __cpuid(i, 1); return (i[3] & (1 << 26)) != 0; }
static bool HasAVX() {                         // the usual OSXSAVE + XGETBV dance
    int i[4]; __cpuid(i, 1);
    if ((i[2] & (1 << 27)) && (i[2] & (1 << 28))) return (_xgetbv(0) & 6) == 6;
    return false;
}
extern "C" int sysctlbyname(const char*, void*, size_t*, void*, size_t);
static LONG volatile g_counter;
static __int64 volatile g_counter64;
static void* Worker(void*) {
    for (int i = 0; i < 100000; i++) { _InterlockedIncrement(&g_counter); InterlockedIncrement64(&g_counter64); }
    return NULL;
}
static void* CallerProbe() { return _ReturnAddress(); }
static void NeverCalled() { __debugbreak(); __ud2(); }
static void test_intrinsics() {
    int r[4];
    char vendor[13] = {};
    __cpuid(r, 0);
    memcpy(vendor, &r[1], 4); memcpy(vendor + 4, &r[3], 4); memcpy(vendor + 8, &r[2], 4);
    CHECK(!strcmp(vendor, "GenuineIntel") && r[0] >= 7);
    __cpuid(r, 1);
    CHECK((r[3] & (1 << 25)) && (r[3] & (1 << 26)) && (r[3] & (1 << 23)) && (r[3] & (1 << 4)));       // SSE SSE2 MMX TSC
    CHECK((r[2] & 1) && (r[2] & (1 << 9)) && (r[2] & (1 << 19)) && (r[2] & (1 << 20)) && (r[2] & (1 << 23))); // SSE3 SSSE3 SSE4.1/4.2 POPCNT
    CHECK(!(r[2] & (1 << 28)) && !(r[2] & (1 << 27)) && !(r[2] & (1 << 12)) && !(r[2] & (1 << 29)));  // no AVX OSXSAVE FMA F16C
    CHECK(((r[1] >> 16) & 0xFF) >= 1);
    __cpuidex(r, 7, 0);
    CHECK(!(r[1] & (1 << 5)) && !(r[1] & (1 << 3)) && !(r[1] & (1 << 16)));                          // no AVX2 BMI1 AVX512F
    CHECK(HasSSE2() && !HasAVX());
    __cpuid(r, 0x80000000);
    CHECK((unsigned)r[0] >= 0x80000004);
    char brand[49] = {};
    for (int i = 0; i < 3; i++) __cpuid((int*)(brand + 16 * i), 0x80000002 + i);
    char sys[256] = ""; size_t l = sizeof sys - 1;
    sysctlbyname("machdep.cpu.brand_string", sys, &l, NULL, 0);
    CHECK(brand[0] && !strncmp(brand, sys, 47));
    printf("cpuid: %s / %s\n", vendor, brand);
    unsigned __int64 t0 = __rdtsc(), t1 = __rdtsc();
    Sleep(2);
    unsigned __int64 t2 = __rdtsc();
    CHECK(t1 >= t0 && t2 - t0 >= 1000000);                                  // 1 GHz: 2 ms >= 1e6 ticks
    unsigned aux = 7;
    CHECK(__rdtscp(&aux) >= t2 && aux == 0);

    unsigned long idx = 0;                       // `long` is 32 bit in game code
    CHECK(_BitScanForward(&idx, 0x50) && idx == 4);
    CHECK(_BitScanReverse(&idx, 0x50) && idx == 6);
    CHECK(!_BitScanForward(&idx, 0) && !_BitScanReverse(&idx, 0));
    CHECK(_BitScanForward64(&idx, 1ull << 40) && idx == 40 && _BitScanReverse64(&idx, ~0ull) && idx == 63);
    DWORD dwIdx;
    CHECK(BitScanReverse(&dwIdx, 0x8000) && dwIdx == 15);
    CHECK(__popcnt(0xFFFF0001u) == 17 && __popcnt16(0x0F0F) == 8 && __popcnt64(~0ull) == 64);
    CHECK(__lzcnt(1) == 31 && __lzcnt(0) == 32 && __lzcnt64(1) == 63 && __lzcnt16(1) == 15);
    CHECK(_byteswap_ulong(0x11223344) == 0x44332211 && _byteswap_ushort(0x1122) == 0x2211 &&
          _byteswap_uint64(0x0102030405060708ull) == 0x0807060504030201ull);
    CHECK(_rotl(0x80000001u, 1) == 3 && _rotr(3u, 1) == 0x80000001u && _rotl8(0x81, 1) == 0x03 &&
          _rotr16(0x0001, 1) == 0x8000 && _rotl64(1ull << 63, 1) == 1);
    int bits = 0x5;
    CHECK(_bittest((LONG*)&bits, 2) && !_bittest((LONG*)&bits, 1) && !_bittestandset((LONG*)&bits, 1) && bits == 7);

    LONG volatile v = 5;
    CHECK(_InterlockedIncrement(&v) == 6 && _InterlockedDecrement(&v) == 5);
    CHECK(_InterlockedExchange(&v, 9) == 5 && v == 9);
    CHECK(_InterlockedExchangeAdd(&v, 3) == 9 && v == 12);
    CHECK(_InterlockedCompareExchange(&v, 100, 12) == 12 && v == 100);
    CHECK(_InterlockedCompareExchange(&v, 7, 12) == 100 && v == 100);
    CHECK(_InterlockedOr(&v, 0x3) == 100 && v == 103 && _InterlockedAnd(&v, ~1) == 103 && v == 102 &&
          _InterlockedXor(&v, 0xFF) == 102 && v == (102 ^ 0xFF));
    CHECK(InterlockedOr(&v, 0) == (102 ^ 0xFF) && InterlockedAdd(&v, 1) == (102 ^ 0xFF) + 1);
    short volatile s16 = 1;
    CHECK(_InterlockedIncrement16(&s16) == 2 && InterlockedCompareExchange16(&s16, 9, 2) == 2 && s16 == 9);
    __int64 volatile v64 = 1ll << 40;
    CHECK(_InterlockedIncrement64(&v64) == (1ll << 40) + 1 && _InterlockedExchangeAdd64(&v64, 10) == (1ll << 40) + 1);
    CHECK(_InterlockedCompareExchange64(&v64, 5, (1ll << 40) + 11) == (1ll << 40) + 11 && v64 == 5);
    CHECK(_InterlockedOr64(&v64, 1ll << 50) == 5 && InterlockedAnd64(&v64, 1ll << 50) == (1ll << 50) + 5 && v64 == 1ll << 50);
    CHECK(InterlockedExchange64(&v64, -1) == 1ll << 50 && InterlockedDecrement64(&v64) == -2);
    void* volatile ptr = NULL;
    int target;
    CHECK(InterlockedCompareExchangePointer(&ptr, &target, NULL) == NULL && ptr == &target);
    CHECK(InterlockedExchangePointer(&ptr, NULL) == &target && ptr == NULL);
    __declspec(align(16)) __int64 volatile pair[2] = {1, 2};
    __int64 cmp[2] = {1, 2};
    CHECK(_InterlockedCompareExchange128(pair, 20, 10, cmp) && pair[0] == 10 && pair[1] == 20);
    pthread_t th[4];
    for (pthread_t& t : th) pthread_create(&t, NULL, Worker, NULL);
    for (pthread_t& t : th) pthread_join(t, NULL);
    CHECK(g_counter == 400000 && g_counter64 == 400000);
    _ReadWriteBarrier(); _ReadBarrier(); _WriteBarrier(); MemoryBarrier(); __faststorefence(); YieldProcessor(); __nop();

    CHECK(CallerProbe() != NULL && _AddressOfReturnAddress() != NULL);
    __noop(1, 2, 3);
    int pos = 3;
    __assume(pos > 0);
    unsigned char src[8] = {1, 2, 3, 4, 5, 6, 7, 8}, dst[8] = {};
    __movsb(dst, src, 8);
    CHECK(!memcmp(dst, src, 8));
    __stosb(dst, 0xAB, 4);
    CHECK(dst[0] == 0xAB && dst[3] == 0xAB && dst[4] == 5);
    unsigned int dw[4];
    __stosd((unsigned long*)dw, 0xDEADBEEF, 4);
    CHECK(dw[0] == 0xDEADBEEF && dw[3] == 0xDEADBEEF);
    unsigned __int64 hi;
    CHECK(_umul128(~0ull, 2, &hi) == ~0ull - 1 && hi == 1);
    __int64 shi;
    CHECK(_mul128(-1, -1, &shi) == 1 && shi == 0 && _mul128(-2, 3, &shi) == -6 && shi == -1);
    CHECK(__emul(-70000, 70000) == -4900000000ll && __emulu(0xFFFFFFFFu, 2) == 0x1FFFFFFFEull);
    CHECK(UInt32x32To64(0xFFFFFFFF, 0xFFFFFFFF) == 0xFFFFFFFE00000001ull && Int32x32To64(-2, 3) == -6);
    CHECK(_abs64(-5000000000ll) == 5000000000ll);
    CHECK(__shiftleft128(0x8000000000000000ull, 1, 1) == 3 && __shiftright128(2, 1, 1) == 0x8000000000000001ull);
    CHECK(__umulh(~0ull, ~0ull) == ~0ull - 1);
    (void)NeverCalled;
}

// ================================================================= structured exception handling
static int g_order[16], g_n;
static void mark(int v) { if (g_n < 16) g_order[g_n++] = v; }
static bool order(std::initializer_list<int> want) {
    bool ok = g_n == (int)want.size() && std::equal(want.begin(), want.end(), g_order);
    g_n = 0;
    return ok;
}
#pragma pack(push, 8)
typedef struct tagTHREADNAME_INFO { DWORD dwType; LPCSTR szName; DWORD dwThreadID; DWORD dwFlags; } THREADNAME_INFO;
#pragma pack(pop)
static bool SetThreadNameMSVC(const char* name) {   // the classic debugger thread-name idiom
    THREADNAME_INFO info = {0x1000, name, (DWORD)-1, 0};
    __try { RaiseException(0x406D1388, 0, sizeof(info) / sizeof(ULONG_PTR), (ULONG_PTR*)&info); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return true; }
    return false;
}
static DWORD g_fcode, g_rcode, g_nparam;
static ULONG_PTR g_param0;
static int CrashFilter(EXCEPTION_POINTERS* ep, DWORD code) {
    g_fcode = code;
    g_rcode = ep->ExceptionRecord->ExceptionCode;
    g_nparam = ep->ExceptionRecord->NumberParameters;
    g_param0 = ep->ExceptionRecord->ExceptionInformation[0];
    (void)ep->ContextRecord->Eip;                 // x86 crash-log code compiles
    return EXCEPTION_EXECUTE_HANDLER;
}
static int RetInTry(bool fail) {
    __try { if (fail) throw 1; return 10; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return 20; }
    return 30;
}
struct SehError { unsigned code; };
static void Translator(unsigned code, EXCEPTION_POINTERS*) { throw SehError{code}; }
static void test_seh() {
    int r = 0;
    bool active = false;
    __try { active = ff_seh_active(); }
    __finally { CHECK(!ff_seh_active()); }
    CHECK(active && !ff_seh_active());
    __try { throw 42; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = 1; }
    CHECK(r == 1);

    __try { throw std::runtime_error("x"); }
    __except (CrashFilter(GetExceptionInformation(), GetExceptionCode())) { r = 2; }
    CHECK(r == 2 && g_fcode == 0xE06D7363 && g_rcode == 0xE06D7363);

    ULONG_PTR args[2] = {11, 22};
    __try { RaiseException(0xE0000001, 0, 2, args); }
    __except (CrashFilter(GetExceptionInformation(), GetExceptionCode())) { r = 3; CHECK(GetExceptionCode() == 0xE0000001); }
    CHECK(r == 3 && g_fcode == 0xE0000001 && g_nparam == 2 && g_param0 == 11);
    SetThreadNameMSVC("worker");   // handler runs here; kext's RaiseException names the thread and returns

    int inner = 0, outer = 0;                      // EXCEPTION_CONTINUE_SEARCH passes it on
    __try {
        __try { RaiseException(0xE0000001, 0, 0, NULL); }
        __except (GetExceptionCode() == 0xE0000002 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { inner = 1; }
    }
    __except (GetExceptionCode() == 0xE0000001 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { outer = 1; }
    CHECK(inner == 0 && outer == 1);
    __try { throw 1; }
    __except (EXCEPTION_CONTINUE_EXECUTION) { r = 4; }   // cannot resume: handler runs
    CHECK(r == 4);

    bool abnormal = true;                          // __finally, normal path
    __try { mark(1); }
    __finally { mark(2); abnormal = AbnormalTermination(); }
    mark(3);
    CHECK(order({1, 2, 3}) && !abnormal);
    DWORD code = 0;                                // __finally, exception path, then the outer handler
    __try {
        __try { mark(1); throw std::runtime_error("boom"); mark(99); }
        __finally { mark(2); abnormal = AbnormalTermination(); }
        mark(98);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { mark(3); code = GetExceptionCode(); }
    CHECK(order({1, 2, 3}) && abnormal && code == 0xE06D7363);
    try {                                          // __finally rethrows into ordinary C++ handlers
        __try { throw 7; }
        __finally { mark(1); }
    } catch (int e) { mark(e); }
    CHECK(order({1, 7}));
    __try { mark(1); if (r) __leave; mark(99); }  // __leave
    __finally { mark(2); abnormal = AbnormalTermination(); }
    CHECK(order({1, 2}) && !abnormal);
    __try { mark(1); __leave; }
    __except (EXCEPTION_EXECUTE_HANDLER) { mark(99); }
    mark(2);
    CHECK(order({1, 2}));

    int i, hits = 0;                               // break / continue inside the handler reach the loop
    for (i = 0; i < 10; i++) {
        __try { if (i == 3) throw 1; hits++; }
        __except (EXCEPTION_EXECUTE_HANDLER) { break; }
    }
    CHECK(i == 3 && hits == 3);
    for (i = 0, hits = 0; i < 5; i++) {
        __try { if (i % 2) throw 1; }
        __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        hits++;
    }
    CHECK(hits == 3);
    CHECK(RetInTry(false) == 10 && RetInTry(true) == 20);
    int caught = 0;                                // unbraced loop body / if-else branch
    for (i = 0; i < 4; i++)
        __try { if (i & 1) throw 1; }
        __except (EXCEPTION_EXECUTE_HANDLER) { caught++; }
    CHECK(caught == 2);
    if (caught)
        __try { throw 1; }
        __except (EXCEPTION_EXECUTE_HANDLER) { r = 5; }
    else
        r = 6;
    CHECK(r == 5);


    _se_translator_function prev = _set_se_translator(Translator);   // /EHa-style translation
    unsigned got = 0;
    try { RaiseException(0xE0001234, 0, 0, NULL); } catch (SehError& e) { got = e.code; }
    _set_se_translator(prev);
    CHECK(got == 0xE0001234);
    bool plain = false;
    try { RaiseException(0xE0000005, 0, 0, NULL); } catch (...) { plain = true; }
    CHECK(plain);
}

// ================================================================= *_s functions
static int g_iph;
static void Iph(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, uintptr_t) { g_iph++; }
static void Log(char* out, size_t n, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); vsprintf_s(out, n, fmt, ap); va_end(ap);
}
static int Len(const char* fmt, ...) { va_list ap; va_start(ap, fmt); int n = _vscprintf(fmt, ap); va_end(ap); return n; }
static void test_secure(const char* dir) {
    CHECK(_set_invalid_parameter_handler(Iph) == NULL);
    char b8[8], b16[16], b32[32];
    CHECK(strcpy_s(b8, "1234567") == 0 && !strcmp(b8, "1234567") && g_iph == 0);
    CHECK(strcpy_s(b8, "12345678") == ERANGE && b8[0] == 0 && g_iph == 1);
    CHECK(strcpy_s(b8, sizeof b8, NULL) == EINVAL && b8[0] == 0 && g_iph == 2);
    CHECK(strcpy_s(NULL, 5, "x") == EINVAL && errno == EINVAL);
    CHECK(strncpy_s(b8, "abcdefghij", _TRUNCATE) == STRUNCATE && !strcmp(b8, "abcdefg"));
    CHECK(strncpy_s(b8, "abcdefghij", 3) == 0 && !strcmp(b8, "abc"));
    CHECK(strncpy_s(b8, sizeof b8, "abcdefghij", 8) == ERANGE && b8[0] == 0);
    strcpy_s(b8, "abc");
    CHECK(strcat_s(b8, "defg") == 0 && !strcmp(b8, "abcdefg"));
    CHECK(strcat_s(b8, "h") == ERANGE && b8[0] == 0);
    strcpy_s(b8, "abc");
    CHECK(strncat_s(b8, "defghij", _TRUNCATE) == STRUNCATE && !strcmp(b8, "abcdefg"));
    strcpy_s(b8, "abc");
    CHECK(strncat_s(b8, sizeof b8, "defghij", 2) == 0 && !strcmp(b8, "abcde"));

    CHECK(sprintf_s(b16, "%d-%s", 42, "x") == 4 && !strcmp(b16, "42-x"));
    CHECK(sprintf_s(b16, sizeof b16, "%I64d", (__int64)-1234567890123) == 14 && !strcmp(b16, "-1234567890123"));
    long lv = -5;                                  // 32 bit
    CHECK(sprintf_s(b16, "%ld|%lu", lv, (unsigned long)7) == 4 && !strcmp(b16, "-5|7"));
    int before = g_iph;
    CHECK(sprintf_s(b8, "%s", "too long!") == -1 && b8[0] == 0 && errno == ERANGE && g_iph == before + 1);
    CHECK(_snprintf_s(b8, _TRUNCATE, "%s", "abcdefghij") == -1 && !strcmp(b8, "abcdefg"));
    CHECK(_snprintf_s(b8, sizeof b8, 3, "%s", "abcdefghij") == -1 && !strcmp(b8, "abc"));
    CHECK(_snprintf_s(b8, sizeof b8, 3, "%s", "ab") == 2 && !strcmp(b8, "ab"));
    CHECK(_snprintf_s(b8, sizeof b8, 10, "%s", "abcdefghij") == -1 && b8[0] == 0);
    Log(b32, sizeof b32, "%s:%04d", "lvl", 7);
    CHECK(!strcmp(b32, "lvl:0007"));
    CHECK(Len("%d%s", 123, "ab") == 5 && _scprintf("%05.1f", 2.25) == 5);
    _stprintf_s(b16, _T("%d"), 9);
    CHECK(!strcmp(b16, "9") && _tcscpy_s(b16, _T("t")) == 0 && !strcmp(b16, "t"));

    wchar_t w16[16], w4[4];
    CHECK(swprintf_s(w16, L"%s=%d", L"ab", 7) == 4 && !wcscmp(w16, L"ab=7"));
    CHECK(swprintf_s(w16, L"%S|%hs|%ls|%c|%C", "n", "h", L"w", L'x', 'y') == 9 && !wcscmp(w16, L"n|h|w|x|y"));
    CHECK(swprintf_s(w16, 16, L"%I64u", (unsigned __int64)1 << 40) == 13 && !wcscmp(w16, L"1099511627776"));
    CHECK(swprintf_s(w4, L"%s", L"abcd") == -1 && w4[0] == 0);
    CHECK(_snwprintf_s(w4, _TRUNCATE, L"%s", L"abcdef") == -1 && !wcscmp(w4, L"abc"));
    wmemset(w4, L'#', 4);
    CHECK(_snwprintf(w4, 4, L"%s", L"abcdef") == -1 && !wmemcmp(w4, L"abcd", 4));     // MSVC: no NUL
    CHECK(_snwprintf(w16, 16, L"%d", 12) == 2 && !wcscmp(w16, L"12"));
    CHECK(swprintf(w16, 16, L"%s", L"wide") == 4 && !wcscmp(w16, L"wide"));            // MSVC wide %s
    CHECK(_scwprintf(L"%s", L"four") == 4);
    CHECK(wcscpy_s(w16, L"hello") == 0 && wcscat_s(w16, L" world") == 0 && !wcscmp(w16, L"hello world"));
    CHECK(wcscat_s(w16, L"!!!!!") == ERANGE && w16[0] == 0);
    CHECK(wcsncpy_s(w4, L"abcdef", _TRUNCATE) == STRUNCATE && !wcscmp(w4, L"abc"));

    char name[8], key[8], val[8], c = 0;
    int lvl = 0, x = 0, n = 0;
    CHECK(sscanf_s("hero 42 X", "%s %d %c", name, (unsigned)_countof(name), &lvl, &c, 1) == 3 &&
          !strcmp(name, "hero") && lvl == 42 && c == 'X');
    CHECK(sscanf_s("abcdefg 1", "%s %d", name, (unsigned)sizeof(name), &lvl) == 2 && !strcmp(name, "abcdefg") && lvl == 1);
    CHECK(sscanf_s("abcdefgh 1", "%s %d", name, (unsigned)sizeof(name), &lvl) == 0 && name[0] == 0);
    CHECK(sscanf_s("abc", "%s", name, sizeof(name)) == 1 && !strcmp(name, "abc"));          // size_t size argument
    CHECK(sscanf_s("key=value;", "%[^=]=%[^;]", key, 8u, val, 8u) == 2 && !strcmp(key, "key") && !strcmp(val, "value"));
    __int64 i64 = 0;
    long lng = 0;
    unsigned ux = 0;
    float f = 0;
    CHECK(sscanf_s("123456789012 -7", "%I64d %ld", &i64, &lng) == 2 && i64 == 123456789012ll && lng == -7);
    CHECK(sscanf_s("ff 2.5", "%x %f", &ux, &f) == 2 && ux == 255 && f == 2.5f);
    CHECK(sscanf_s("1 2 3", "%*d %d", &x) == 1 && x == 2);
    CHECK(sscanf_s("", "%d", &x) == EOF && sscanf_s("zz", "%d", &x) == 0);
    CHECK(sscanf_s("ab 12", "%s %d%n", name, 8u, &x, &n) == 2 && x == 12 && n == 5);
    CHECK(sscanf_s("100%", "%d%%", &x) == 1 && x == 100);
    _stscanf_s(_T("5"), _T("%d"), &x);
    CHECK(x == 5);

    char path[512];
    FILE* fp = (FILE*)1;
    sprintf_s(path, "%s/nope/missing.txt", dir);
    CHECK(fopen_s(&fp, path, "r") == ENOENT && fp == NULL);
    sprintf_s(path, "%s/data.bin", dir);
    CHECK(fopen_s(&fp, path, "wb") == 0 && fp);
    fwrite("hello", 1, 5, fp);
    CHECK(_fseeki64(fp, 0, SEEK_END) == 0 && _ftelli64(fp) == 5);
    fclose(fp);
    CHECK(_filelengthi64(-1) == -1);
    wchar_t wpath[512];
    swprintf_s(wpath, L"%S", path);
    CHECK(_wfopen_s(&fp, wpath, L"rb") == 0 && fp && fgetc(fp) == 'h');
    if (fp) fclose(fp);

    char d4[4] = "zzz";
    CHECK(memcpy_s(d4, sizeof d4, "abcdef", 6) == ERANGE && !d4[0] && !d4[1] && !d4[2] && !d4[3]);
    CHECK(memcpy_s(d4, sizeof d4, "ab", 3) == 0 && !strcmp(d4, "ab"));
    char mv[8] = "abcdef";
    CHECK(memmove_s(mv + 1, 7, mv, 6) == 0 && !memcmp(mv, "aabcdef", 7));
    CHECK(memmove_s(mv, 2, "xyz", 3) == ERANGE && mv[0] == 'a');

    char b4[4];
    CHECK(_itoa_s(-255, b16, 10) == 0 && !strcmp(b16, "-255"));
    CHECK(_itoa_s(255, b16, sizeof b16, 16) == 0 && !strcmp(b16, "ff"));
    CHECK(_itoa_s(-1, b16, 16) == 0 && !strcmp(b16, "ffffffff"));
    CHECK(_itoa_s(12345, b4, 10) == ERANGE && b4[0] == 0);
    CHECK(_itoa_s(1, b4, 1) == EINVAL && b4[0] == 0);
    char b40[40];
    CHECK(_ltoa_s(-7, b40, 2) == 0 && !strcmp(b40, "11111111111111111111111111111001"));
    CHECK(_ltoa_s(-7, b32, 2) == ERANGE && b32[0] == 0);            // 32 digits + NUL > 32
    CHECK(_ultoa_s(4000000000u, b16, 10) == 0 && !strcmp(b16, "4000000000"));
    CHECK(_i64toa_s(-9223372036854775807ll - 1, b32, 10) == 0 && !strcmp(b32, "-9223372036854775808"));
    CHECK(_ui64toa_s(~0ull, b32, sizeof b32, 16) == 0 && !strcmp(b32, "ffffffffffffffff"));
    CHECK(_itot_s(42, b16, 10) == 0 && !strcmp(b16, "42"));

    time_t t = 86400 * 365 + 3600 * 5;
    struct tm a, b;
    localtime_r(&t, &b);
    CHECK(localtime_s(&a, &t) == 0 && a.tm_year == b.tm_year && a.tm_hour == b.tm_hour && a.tm_yday == b.tm_yday);
    time_t zero = 0;
    CHECK(gmtime_s(&a, &zero) == 0 && a.tm_year == 70 && a.tm_mday == 1 && a.tm_hour == 0);
    CHECK(localtime_s(&a, NULL) == EINVAL && a.tm_year == -1);
    __time64_t t64 = _time64(NULL);
    CHECK(t64 > 1700000000 && _localtime64_s(&a, &t64) == 0 && a.tm_year >= 123);
    CHECK(_gmtime64_s(&a, &t64) == 0 && _mkgmtime(&a) == t64);

    char toks[] = "a,b;;c", *ctx = NULL, got[8] = "";
    for (char* tk = strtok_s(toks, ",;", &ctx); tk; tk = strtok_s(NULL, ",;", &ctx)) strcat_s(got, tk);
    CHECK(!strcmp(got, "abc"));
    strcpy_s(b16, "MiXed");
    CHECK(_strupr_s(b16) == 0 && !strcmp(b16, "MIXED") && _strlwr_s(b16, sizeof b16) == 0 && !strcmp(b16, "mixed"));
    char drive[_MAX_DRIVE], sdir[_MAX_DIR], fname[_MAX_FNAME], ext[_MAX_EXT];
    CHECK(_splitpath_s("C:\\game\\data\\item.png", drive, sdir, fname, ext) == 0 && !strcmp(drive, "C:") &&
          !strcmp(sdir, "\\game\\data\\") && !strcmp(fname, "item") && !strcmp(ext, ".png"));
    char small[4];
    CHECK(_splitpath_s("C:\\game\\item.png", NULL, 0, small, sizeof small, NULL, 0, NULL, 0) == ERANGE && small[0] == 0);
    CHECK(_makepath_s(path, "C:", "\\game\\", "item", "png") == 0 && !strcmp(path, "C:\\game\\item.png"));
    CHECK(_makepath_s(b8, NULL, "\\longdir\\", "file", "txt") == ERANGE && b8[0] == 0);
    CHECK(_set_invalid_parameter_handler(NULL) == Iph && _get_invalid_parameter_handler() == NULL);
}

// ================================================================= other CRT names
static void Pure() {}
static void test_crt() {
    void* p = _aligned_malloc(100, 64);
    CHECK(p && ((uintptr_t)p & 63) == 0);
    memset(p, 0x5A, 100);
    p = _aligned_realloc(p, 5000, 64);
    CHECK(p && ((uintptr_t)p & 63) == 0 && ((unsigned char*)p)[99] == 0x5A && _aligned_msize(p, 64, 0) >= 5000);
    _aligned_free(p);
    CHECK(_aligned_malloc(10, 3) == NULL && errno == EINVAL);
    void* m = malloc(100);
    CHECK(_msize(m) >= 100);
    free(m);
    CHECK(_strtoi64("-9223372036854775808", NULL, 10) == -9223372036854775807ll - 1);
    CHECK(_strtoui64("18446744073709551615", NULL, 10) == ~0ull && _tcstoi64(_T("12"), NULL, 10) == 12);
    CHECK(_wcsicmp(L"ABC", L"abc") == 0 && _wcsnicmp(L"ABx", L"aby", 2) == 0 && _wtoi(L"123") == 123);
    wchar_t* wd = _wcsdup(L"dup");
    CHECK(wd && !wcscmp(wd, L"dup"));
    free(wd);
    CHECK(_set_purecall_handler(Pure) == NULL && _get_purecall_handler() == Pure);
    CHECK(_set_abort_behavior(0, _WRITE_ABORT_MSG) == (_WRITE_ABORT_MSG | _CALL_REPORTFAULT));
    CHECK(_set_new_mode(1) == 0);
    char b[16];                                    // names the port already had keep working
    CHECK(!strcmp(_itoa(-5, b, 10), "-5") && !_stricmp("AbC", "aBc") && _countof(b) == 16 && _atoi64("-3") == -3);
}

int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : ".";
    test_sse();
    test_intrinsics();
    test_seh();
    test_secure(dir);
    test_crt();
    printf("msvc_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
