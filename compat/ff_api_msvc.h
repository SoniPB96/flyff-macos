// Declarations owned by the "msvc" work package: MSVC compiler intrinsics, structured exception
// handling (__try/__except/__finally) and the MSVC CRT extensions (*_s family, underscore names),
// so code written for 32-bit MSVC compiles unchanged on arm64.
// SIMD (__m128, _mm_*) lives in compat/immintrin.h (sse2neon); <intrin.h> brings both.
// Implementations: compat/src/msvc_crt.cpp. Test: tests/run_msvc_test.sh.
// Included after `#define long int`: never write `long` in here.
#pragma once
#include <exception>   // std::exception_ptr (already in the ff_prefix.h list)
#pragma push_macro("long")
#undef long
#include <arm_acle.h>  // __nop, __yield, __dmb (sse2neon includes it too: one definition, real `long`)
#pragma pop_macro("long")

// ================================================================= intrinsics
// Always available as clang builtins with -fms-extensions (nothing declared here):
//   _Interlocked{Increment,Decrement,Exchange,ExchangeAdd,CompareExchange,Or,And,Xor}{,8,16},
//   _InterlockedCompareExchange64, _InterlockedExchangePointer, _InterlockedCompareExchangePointer,
//   __popcnt{16,,64}, __lzcnt{16,,64}, _rotl8/16/64, _rotr8/16/64, _lrotl, _lrotr (_rotl/_rotr: ff_win32_api.h),
//   __debugbreak, _ReturnAddress, __noop, __assume, __fastfail, _bittest*, _interlockedbittestand*.
// Header builtins: clang generates them inline once declared with exactly these prototypes.
extern "C" {
unsigned char _BitScanForward(unsigned int* Index, unsigned int Mask);
unsigned char _BitScanReverse(unsigned int* Index, unsigned int Mask);
unsigned char _BitScanForward64(unsigned int* Index, unsigned __int64 Mask);
unsigned char _BitScanReverse64(unsigned int* Index, unsigned __int64 Mask);
__int64 _InterlockedIncrement64(__int64 volatile* Addend);
__int64 _InterlockedDecrement64(__int64 volatile* Addend);
__int64 _InterlockedExchange64(__int64 volatile* Target, __int64 Value);
__int64 _InterlockedExchangeAdd64(__int64 volatile* Addend, __int64 Value);
__int64 _InterlockedOr64(__int64 volatile* Value, __int64 Mask);
__int64 _InterlockedAnd64(__int64 volatile* Value, __int64 Mask);
__int64 _InterlockedXor64(__int64 volatile* Value, __int64 Mask);
unsigned char _InterlockedCompareExchange128(__int64 volatile* Destination, __int64 ExchangeHigh,
                                             __int64 ExchangeLow, __int64* ComparandResult);
void _ReadWriteBarrier(void);
void* _AddressOfReturnAddress(void);
__int64 __mulh(__int64 a, __int64 b);
unsigned __int64 __umulh(unsigned __int64 a, unsigned __int64 b);

// Virtual x86 CPU (msvc_crt.cpp): vendor "GenuineIntel", family 6 model 0x2C, brand string = the Mac's
// (sysctl machdep.cpu.brand_string). Leaf 1 EDX: FPU TSC CX8 CMOV CLFSH MMX FXSR SSE SSE2 (+HTT if >1 core),
// ECX: SSE3 PCLMULQDQ SSSE3 CX16 SSE4.1 SSE4.2 POPCNT AES - exactly what compat/immintrin.h provides.
// OSXSAVE, AVX, F16C, FMA (leaf 1) and everything in leaf 7 (AVX2, BMI1/2, AVX-512) are 0.
void __cpuid(int cpuInfo[4], int function_id);
void __cpuidex(int cpuInfo[4], int function_id, int subfunction_id);
// The rest is inline, with C linkage like MSVC's <intrin.h>, so hand-written prototypes still match.
inline unsigned __int64 _xgetbv(unsigned int) { return 3; } // x87 + SSE state; no AVX (OSXSAVE is 0 anyway)
// Time stamp counter: a monotonic 1 GHz clock (nanoseconds), not CPU cycles. Calibrate, don't assume a rate.
inline unsigned __int64 __rdtsc(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }
inline unsigned __int64 __rdtscp(unsigned int* aux) { if (aux) *aux = 0; return __rdtsc(); }

inline unsigned short _byteswap_ushort(unsigned short v) { return __builtin_bswap16(v); }
inline unsigned int _byteswap_ulong(unsigned int v) { return __builtin_bswap32(v); }
inline unsigned __int64 _byteswap_uint64(unsigned __int64 v) { return __builtin_bswap64(v); }
inline unsigned __int64 _umul128(unsigned __int64 a, unsigned __int64 b, unsigned __int64* hi) {
    unsigned __int128 r = (unsigned __int128)a * b; *hi = (unsigned __int64)(r >> 64); return (unsigned __int64)r;
}
inline __int64 _mul128(__int64 a, __int64 b, __int64* hi) {
    __int128 r = (__int128)a * b; *hi = (__int64)(r >> 64); return (__int64)r;
}
inline __int64 __emul(int a, int b) { return (__int64)a * b; }
inline unsigned __int64 __emulu(unsigned int a, unsigned int b) { return (unsigned __int64)a * b; }
inline __int64 _abs64(__int64 v) { return v < 0 ? -v : v; }
inline unsigned __int64 __shiftleft128(unsigned __int64 lo, unsigned __int64 hi, unsigned char s) {
    s &= 63; return s ? (hi << s) | (lo >> (64 - s)) : hi;
}
inline unsigned __int64 __shiftright128(unsigned __int64 lo, unsigned __int64 hi, unsigned char s) {
    s &= 63; return s ? (lo >> s) | (hi << (64 - s)) : lo;
}
inline unsigned __int64 __ll_lshift(unsigned __int64 v, int s) { return v << (s & 63); }
inline __int64 __ll_rshift(__int64 v, int s) { return v >> (s & 63); }
inline unsigned __int64 __ull_rshift(unsigned __int64 v, int s) { return v >> (s & 63); }
// rep movs / rep stos: forward element loops (overlap behaves like the x86 instruction).
inline void __movsb(unsigned char* d, const unsigned char* s, size_t n) { while (n--) *d++ = *s++; }
inline void __movsw(unsigned short* d, const unsigned short* s, size_t n) { while (n--) *d++ = *s++; }
inline void __movsd(unsigned int* d, const unsigned int* s, size_t n) { while (n--) *d++ = *s++; }
inline void __stosb(unsigned char* d, unsigned char v, size_t n) { memset(d, v, n); }
inline void __stosw(unsigned short* d, unsigned short v, size_t n) { while (n--) *d++ = v; }
inline void __stosd(unsigned int* d, unsigned int v, size_t n) { while (n--) *d++ = v; }
inline void _ReadBarrier(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
inline void _WriteBarrier(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
inline void __faststorefence(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
inline void __ud2(void) { __builtin_trap(); }
}   // extern "C"
// _mm_pause, _mm_mfence, _mm_lfence, _mm_sfence, _mm_prefetch: <intrin.h> / <immintrin.h> (sse2neon).

// winnt.h spellings of the intrinsics (InterlockedIncrement/Decrement/Exchange/ExchangeAdd/
// CompareExchange themselves are functions in ff_win32_api.h).
#ifndef MemoryBarrier
#define MemoryBarrier() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#endif
#ifndef YieldProcessor
#define YieldProcessor() __builtin_arm_yield()
#endif
#ifndef InterlockedExchangePointer
#define InterlockedExchangePointer _InterlockedExchangePointer
#endif
#ifndef InterlockedCompareExchangePointer
#define InterlockedCompareExchangePointer _InterlockedCompareExchangePointer
#endif
#ifndef InterlockedIncrement64
#define InterlockedIncrement64 _InterlockedIncrement64
#define InterlockedDecrement64 _InterlockedDecrement64
#define InterlockedExchange64 _InterlockedExchange64
#define InterlockedExchangeAdd64 _InterlockedExchangeAdd64
#define InterlockedCompareExchange64 _InterlockedCompareExchange64
#define InterlockedOr64 _InterlockedOr64
#define InterlockedAnd64 _InterlockedAnd64
#define InterlockedXor64 _InterlockedXor64
#endif
#ifndef InterlockedOr
#define InterlockedOr _InterlockedOr
#define InterlockedAnd _InterlockedAnd
#define InterlockedXor _InterlockedXor
#define InterlockedOr8 _InterlockedOr8
#define InterlockedAnd8 _InterlockedAnd8
#define InterlockedXor8 _InterlockedXor8
#define InterlockedOr16 _InterlockedOr16
#define InterlockedAnd16 _InterlockedAnd16
#define InterlockedXor16 _InterlockedXor16
#define InterlockedIncrement16 _InterlockedIncrement16
#define InterlockedDecrement16 _InterlockedDecrement16
#define InterlockedCompareExchange16 _InterlockedCompareExchange16
#define InterlockedExchange8 _InterlockedExchange8
#define InterlockedExchange16 _InterlockedExchange16
#endif
#ifndef InterlockedAdd
inline LONG ff_InterlockedAdd(LONG volatile* p, LONG v) { return _InterlockedExchangeAdd(p, v) + v; }
inline LONG64 ff_InterlockedAdd64(LONG64 volatile* p, LONG64 v) { return _InterlockedExchangeAdd64(p, v) + v; }
#define InterlockedAdd ff_InterlockedAdd
#define InterlockedAdd64 ff_InterlockedAdd64
#endif
#ifndef BitScanForward
#define BitScanForward _BitScanForward
#define BitScanReverse _BitScanReverse
#define BitScanForward64 _BitScanForward64
#define BitScanReverse64 _BitScanReverse64
#define BitTest _bittest
#define BitTestAndSet _bittestandset
#define BitTestAndReset _bittestandreset
#define BitTestAndComplement _bittestandcomplement
#define InterlockedBitTestAndSet _interlockedbittestandset
#define InterlockedBitTestAndReset _interlockedbittestandreset
#endif
#ifndef UInt32x32To64
#define UInt32x32To64(a, b) ((unsigned __int64)(unsigned int)(a) * (unsigned __int64)(unsigned int)(b))
#define Int32x32To64(a, b) ((__int64)(int)(a) * (__int64)(int)(b))
#endif

// ================================================================= structured exception handling
// clang has no SEH outside Windows. __try/__except/__finally/__leave are mapped onto C++ exceptions
// (zero cost while nothing is thrown):
//   __try { B } __except(filter) { H }
//       One statement: try { try { B } catch (...) { evaluate filter } } catch (handler) { H }.
//       Catches every C++ exception (as MSVC does: code 0xE06D7363) and whatever RaiseException()
//       raised (its own code); `filter` runs at once with GetExceptionCode()/GetExceptionInformation():
//         EXCEPTION_EXECUTE_HANDLER     -> H runs (GetExceptionCode() still valid in H)
//         EXCEPTION_CONTINUE_SEARCH     -> the exception goes on to the next handler
//         EXCEPTION_CONTINUE_EXECUTION  -> resuming is impossible: H runs
//       return/break/continue inside B or H behave as in MSVC.
//   __try { B } __finally { F }
//       F runs after B completes normally, after __leave, and when B throws (then the exception goes
//       on). AbnormalTermination() is true only for the exception case.
//       LIMITS: (1) return/break/continue/goto leaving B skip F (MSVC runs it) - use an RAII guard
//       there. (2) F is a statement of its own after B: an unbraced `if (x) __try ... __finally ...`
//       (or loop body) needs braces around it.
//   The filter runs after B's local objects are destroyed (MSVC: before; with /EHsc MSVC does not allow
//   such objects in a function using __try anyway).
//   __leave   leaves the __try block (a private exception: a catch(...) of the program's own inside B
//             would swallow it).
// NOT caught: hardware faults (access violation, divide by zero, stack overflow, illegal instruction).
// They stay signals and crash the process; filters such as
// __except(GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? ...) never see them.
struct ff_seh_leave_t {};
struct ff_seh_handler_t {};
struct ff_seh_never_t {};
void ff_seh_catch();                     // inside catch(...): remember the exception and its code
void ff_seh_filter(int disposition);     // inside catch(...): rethrow, or throw ff_seh_handler_t
std::exception_ptr ff_seh_take();        // the remembered exception (null on the normal path)
DWORD ff_seh_code();                     // GetExceptionCode()
struct _EXCEPTION_POINTERS* ff_seh_info(); // GetExceptionInformation()
struct ff_seh_finally {
    std::exception_ptr ex = ff_seh_take();
    int pending = std::uncaught_exceptions();
    explicit operator bool() const { return true; }
    bool abnormal() const { return (bool)ex; }
    ~ff_seh_finally() noexcept(false) { // an exception thrown by the finally block itself wins
        if (ex && std::uncaught_exceptions() == pending) std::rethrow_exception(ex);
    }
};
// ff_seh_active(): a __try block is running on this thread. RaiseException uses it to choose between
// "throw to the enclosing __except/__finally" and Windows' unhandled-exception path.
extern thread_local int ff_seh_depth;
struct ff_seh_scope { ff_seh_scope() { ff_seh_depth++; } ~ff_seh_scope() { ff_seh_depth--; } };
inline bool ff_seh_active() { return ff_seh_depth > 0; }
#define __try try { ::ff_seh_scope ff_seh_s_; try
#define __except(filter) \
    catch (::ff_seh_leave_t&) {} \
    catch (...) { ::ff_seh_catch(); ::ff_seh_filter((int)(filter)); } \
    } catch (::ff_seh_handler_t&)
#define __finally \
    catch (::ff_seh_leave_t&) {} \
    catch (...) { ::ff_seh_catch(); } \
    } catch (::ff_seh_never_t&) {} \
    if (::ff_seh_finally ff_seh_f_{})
#define __leave throw ::ff_seh_leave_t()
#define GetExceptionCode() (::ff_seh_code())
#define _exception_code() (::ff_seh_code())
#define GetExceptionInformation() (::ff_seh_info())
#define _exception_info() ((void*)::ff_seh_info())
#define AbnormalTermination() (ff_seh_f_.abnormal())
#define _abnormal_termination() (ff_seh_f_.abnormal())

// Constants and structures below are token-identical to ff_api_kext.h (kext package), so either header
// may come first.
#ifndef EXCEPTION_MAXIMUM_PARAMETERS
#define EXCEPTION_MAXIMUM_PARAMETERS 15
#endif
#define EXCEPTION_NONCONTINUABLE 0x1
#define EXCEPTION_EXECUTE_HANDLER 1
#define EXCEPTION_CONTINUE_SEARCH 0
#define EXCEPTION_CONTINUE_EXECUTION (-1)
#ifndef STATUS_ACCESS_VIOLATION
#define STATUS_ACCESS_VIOLATION ((DWORD)0xC0000005L)
#endif
#define EXCEPTION_ACCESS_VIOLATION STATUS_ACCESS_VIOLATION
#define EXCEPTION_DATATYPE_MISALIGNMENT ((DWORD)0x80000002L)
#define EXCEPTION_BREAKPOINT ((DWORD)0x80000003L)
#define EXCEPTION_SINGLE_STEP ((DWORD)0x80000004L)
#define EXCEPTION_ARRAY_BOUNDS_EXCEEDED ((DWORD)0xC000008CL)
#define EXCEPTION_FLT_DENORMAL_OPERAND ((DWORD)0xC000008DL)
#define EXCEPTION_FLT_DIVIDE_BY_ZERO ((DWORD)0xC000008EL)
#define EXCEPTION_FLT_INEXACT_RESULT ((DWORD)0xC000008FL)
#define EXCEPTION_FLT_INVALID_OPERATION ((DWORD)0xC0000090L)
#define EXCEPTION_FLT_OVERFLOW ((DWORD)0xC0000091L)
#define EXCEPTION_FLT_STACK_CHECK ((DWORD)0xC0000092L)
#define EXCEPTION_FLT_UNDERFLOW ((DWORD)0xC0000093L)
#define EXCEPTION_INT_DIVIDE_BY_ZERO ((DWORD)0xC0000094L)
#define EXCEPTION_INT_OVERFLOW ((DWORD)0xC0000095L)
#define EXCEPTION_PRIV_INSTRUCTION ((DWORD)0xC0000096L)
#define EXCEPTION_IN_PAGE_ERROR ((DWORD)0xC0000006L)
#define EXCEPTION_ILLEGAL_INSTRUCTION ((DWORD)0xC000001DL)
#define EXCEPTION_NONCONTINUABLE_EXCEPTION ((DWORD)0xC0000025L)
#define EXCEPTION_STACK_OVERFLOW ((DWORD)0xC00000FDL)
#define EXCEPTION_INVALID_DISPOSITION ((DWORD)0xC0000026L)
#define EXCEPTION_GUARD_PAGE ((DWORD)0x80000001L)
#define EXCEPTION_INVALID_HANDLE ((DWORD)0xC0000008L)
#define FF_EXCEPTION_CPP ((DWORD)0xE06D7363)   // what MSVC reports for a C++ exception
#ifndef FF_HAVE_EXCEPTION_RECORD
#define FF_HAVE_EXCEPTION_RECORD
typedef struct _EXCEPTION_RECORD {
    DWORD ExceptionCode;
    DWORD ExceptionFlags;
    struct _EXCEPTION_RECORD* ExceptionRecord;
    PVOID ExceptionAddress;
    DWORD NumberParameters;
    ULONG_PTR ExceptionInformation[EXCEPTION_MAXIMUM_PARAMETERS];
} EXCEPTION_RECORD, *PEXCEPTION_RECORD;
#endif
// The i386 CONTEXT, so 32-bit crash handlers (ContextRecord->Eip/Esp/Ebp) compile. Always zero here.
#ifndef FF_HAVE_CONTEXT
#define FF_HAVE_CONTEXT
#define SIZE_OF_80387_REGISTERS 80
#define MAXIMUM_SUPPORTED_EXTENSION 512
typedef struct _FLOATING_SAVE_AREA {
    DWORD ControlWord, StatusWord, TagWord, ErrorOffset, ErrorSelector, DataOffset, DataSelector;
    BYTE RegisterArea[SIZE_OF_80387_REGISTERS];
    DWORD Spare0;
} FLOATING_SAVE_AREA, *PFLOATING_SAVE_AREA;
typedef struct _CONTEXT {
    DWORD ContextFlags;
    DWORD Dr0, Dr1, Dr2, Dr3, Dr6, Dr7;
    FLOATING_SAVE_AREA FloatSave;
    DWORD SegGs, SegFs, SegEs, SegDs;
    DWORD Edi, Esi, Ebx, Edx, Ecx, Eax;
    DWORD Ebp, Eip, SegCs, EFlags, Esp, SegSs;
    BYTE ExtendedRegisters[MAXIMUM_SUPPORTED_EXTENSION];
} CONTEXT, *PCONTEXT, *LPCONTEXT;
#endif
#ifndef FF_HAVE_EXCEPTION_POINTERS
#define FF_HAVE_EXCEPTION_POINTERS
typedef struct _EXCEPTION_POINTERS { PEXCEPTION_RECORD ExceptionRecord; PCONTEXT ContextRecord; } EXCEPTION_POINTERS, *PEXCEPTION_POINTERS, *LPEXCEPTION_POINTERS;
typedef LONG (*PTOP_LEVEL_EXCEPTION_FILTER)(struct _EXCEPTION_POINTERS* ExceptionInfo);
typedef PTOP_LEVEL_EXCEPTION_FILTER LPTOP_LEVEL_EXCEPTION_FILTER;
#endif
#ifndef CONTEXT_i386
#define CONTEXT_i386 0x00010000
#define CONTEXT_CONTROL (CONTEXT_i386 | 0x01)
#define CONTEXT_INTEGER (CONTEXT_i386 | 0x02)
#define CONTEXT_SEGMENTS (CONTEXT_i386 | 0x04)
#define CONTEXT_FLOATING_POINT (CONTEXT_i386 | 0x08)
#define CONTEXT_DEBUG_REGISTERS (CONTEXT_i386 | 0x10)
#define CONTEXT_EXTENDED_REGISTERS (CONTEXT_i386 | 0x20)
#define CONTEXT_FULL (CONTEXT_CONTROL | CONTEXT_INTEGER | CONTEXT_SEGMENTS)
#define CONTEXT_ALL (CONTEXT_FULL | CONTEXT_FLOATING_POINT | CONTEXT_DEBUG_REGISTERS | CONTEXT_EXTENDED_REGISTERS)
#endif
// ff_seh_raise throws the exception the emulated __except sees with its code and parameters (a plain
// catch(...) catches it too); with a translator installed (_set_se_translator, per thread) the
// translator is called first and its C++ exception propagates instead, as with /EHa.
// RaiseException (declared identically in ff_api_kext.h) is defined *weak* in msvc_crt.cpp as a plain
// call of ff_seh_raise. A strong RaiseException elsewhere (kext_sys.cpp) replaces it at link time; for
// __try/__except to see raised exceptions it should do `if (ff_seh_active()) ff_seh_raise(...);`
// before its unhandled-exception path.
[[noreturn]] void ff_seh_raise(DWORD code, DWORD flags, DWORD nargs, const ULONG_PTR* args);
void RaiseException(DWORD dwExceptionCode, DWORD dwExceptionFlags, DWORD nNumberOfArguments, const ULONG_PTR* lpArguments);
typedef void (*_se_translator_function)(unsigned int, struct _EXCEPTION_POINTERS*);
_se_translator_function _set_se_translator(_se_translator_function f); // only ff_seh_raise uses it

// ================================================================= CRT: secure (*_s) functions
// MSVC semantics: a bad argument or a result that does not fit calls the handler installed with
// _set_invalid_parameter_handler (if any), empties the destination (buf[0] = 0) and returns the errno
// value (or -1 for the printf family) - but never terminates the process (MSVC's default handler does).
// count == _TRUNCATE copies what fits and returns STRUNCATE (strings) or -1 (printf).
// Formats get the same MSVC rewriting as sprintf (%I64d, %ld = 32 bit, %S ...); the wide printf family
// uses MSVC's legacy wide rules: %s/%c = wchar_t, %S/%C/%hs = char.
#ifndef _TRUNCATE
#define _TRUNCATE ((size_t)-1)
#endif
#ifndef STRUNCATE
#define STRUNCATE 80
#endif
typedef void (*_invalid_parameter_handler)(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t);
extern "C" {
_invalid_parameter_handler _set_invalid_parameter_handler(_invalid_parameter_handler h);
_invalid_parameter_handler _get_invalid_parameter_handler(void);
_invalid_parameter_handler _set_thread_local_invalid_parameter_handler(_invalid_parameter_handler h);
errno_t strcpy_s(char* dst, rsize_t size, const char* src);
errno_t strncpy_s(char* dst, rsize_t size, const char* src, rsize_t count);
errno_t strcat_s(char* dst, rsize_t size, const char* src);
errno_t strncat_s(char* dst, rsize_t size, const char* src, rsize_t count);
errno_t wcscpy_s(wchar_t* dst, rsize_t size, const wchar_t* src);
errno_t wcsncpy_s(wchar_t* dst, rsize_t size, const wchar_t* src, rsize_t count);
errno_t wcscat_s(wchar_t* dst, rsize_t size, const wchar_t* src);
errno_t wcsncat_s(wchar_t* dst, rsize_t size, const wchar_t* src, rsize_t count);
int sprintf_s(char* buf, size_t size, const char* fmt, ...);
int vsprintf_s(char* buf, size_t size, const char* fmt, va_list ap);
int _snprintf_s(char* buf, size_t size, size_t count, const char* fmt, ...);
int _vsnprintf_s(char* buf, size_t size, size_t count, const char* fmt, va_list ap);
int swprintf_s(wchar_t* buf, size_t size, const wchar_t* fmt, ...);
int vswprintf_s(wchar_t* buf, size_t size, const wchar_t* fmt, va_list ap);
int _snwprintf_s(wchar_t* buf, size_t size, size_t count, const wchar_t* fmt, ...);
int _vsnwprintf_s(wchar_t* buf, size_t size, size_t count, const wchar_t* fmt, va_list ap);
int _vscprintf(const char* fmt, va_list ap);   // length the output would have
int _scprintf(const char* fmt, ...);
int _vscwprintf(const wchar_t* fmt, va_list ap);
int _scwprintf(const wchar_t* fmt, ...);
// %s, %c and %[ take a buffer size (unsigned) after the pointer; a token that does not fit empties
// the buffer and ends the scan, as in MSVC.
int sscanf_s(const char* str, const char* fmt, ...);
int vsscanf_s(const char* str, const char* fmt, va_list ap);
errno_t fopen_s(FILE** pf, const char* name, const char* mode);
errno_t _wfopen_s(FILE** pf, const wchar_t* name, const wchar_t* mode);
FILE* _wfopen(const wchar_t* name, const wchar_t* mode); // UTF-8 path
errno_t memcpy_s(void* dst, rsize_t size, const void* src, rsize_t count);
errno_t memmove_s(void* dst, rsize_t size, const void* src, rsize_t count);
errno_t _itoa_s(int value, char* buf, size_t size, int radix);
errno_t _ltoa_s(int value, char* buf, size_t size, int radix);   // `long` is 32 bit
errno_t _ultoa_s(unsigned int value, char* buf, size_t size, int radix);
errno_t _i64toa_s(__int64 value, char* buf, size_t size, int radix);
errno_t _ui64toa_s(unsigned __int64 value, char* buf, size_t size, int radix);
errno_t localtime_s(struct tm* out, const time_t* t);   // MSVC argument order (not C11's)
errno_t gmtime_s(struct tm* out, const time_t* t);
errno_t _strupr_s(char* s, size_t size);
errno_t _strlwr_s(char* s, size_t size);
errno_t _splitpath_s(const char* path, char* drive, size_t driveSize, char* dir, size_t dirSize,
                     char* fname, size_t fnameSize, char* ext, size_t extSize);
errno_t _makepath_s(char* path, size_t size, const char* drive, const char* dir, const char* fname, const char* ext);
inline char* strtok_s(char* s, const char* delim, char** ctx) { return strtok_r(s, delim, ctx); }
inline wchar_t* wcstok_s(wchar_t* s, const wchar_t* delim, wchar_t** ctx) { return wcstok(s, delim, ctx); }
}
#ifndef FF_HAVE___TIME64_T
#define FF_HAVE___TIME64_T
typedef time_t __time64_t;   // 64 bit, like VS2005+'s time_t
typedef int32_t __time32_t;
#endif
inline errno_t _localtime64_s(struct tm* out, const __time64_t* t) { return localtime_s(out, t); }
inline errno_t _gmtime64_s(struct tm* out, const __time64_t* t) { return gmtime_s(out, t); }
#define _time64 time
#define _mktime64 mktime
#define _localtime64 localtime
#define _gmtime64 gmtime
#define _difftime64 difftime
#define _mkgmtime timegm
#define _mkgmtime64 timegm

// C++ overloads for arrays, as MSVC provides them: strcpy_s(buf, src) with `char buf[N]`.
template <size_t N> inline errno_t strcpy_s(char (&d)[N], const char* s) { return strcpy_s(d, N, s); }
template <size_t N> inline errno_t strncpy_s(char (&d)[N], const char* s, rsize_t c) { return strncpy_s(d, N, s, c); }
template <size_t N> inline errno_t strcat_s(char (&d)[N], const char* s) { return strcat_s(d, N, s); }
template <size_t N> inline errno_t strncat_s(char (&d)[N], const char* s, rsize_t c) { return strncat_s(d, N, s, c); }
template <size_t N> inline errno_t wcscpy_s(wchar_t (&d)[N], const wchar_t* s) { return wcscpy_s(d, N, s); }
template <size_t N> inline errno_t wcsncpy_s(wchar_t (&d)[N], const wchar_t* s, rsize_t c) { return wcsncpy_s(d, N, s, c); }
template <size_t N> inline errno_t wcscat_s(wchar_t (&d)[N], const wchar_t* s) { return wcscat_s(d, N, s); }
template <size_t N> inline errno_t wcsncat_s(wchar_t (&d)[N], const wchar_t* s, rsize_t c) { return wcsncat_s(d, N, s, c); }
template <size_t N> inline int sprintf_s(char (&b)[N], const char* f, ...) {
    va_list ap; va_start(ap, f); int r = vsprintf_s(b, N, f, ap); va_end(ap); return r;
}
template <size_t N> inline int vsprintf_s(char (&b)[N], const char* f, va_list ap) { return vsprintf_s(b, N, f, ap); }
template <size_t N> inline int _snprintf_s(char (&b)[N], size_t c, const char* f, ...) {
    va_list ap; va_start(ap, f); int r = _vsnprintf_s(b, N, c, f, ap); va_end(ap); return r;
}
template <size_t N> inline int _vsnprintf_s(char (&b)[N], size_t c, const char* f, va_list ap) { return _vsnprintf_s(b, N, c, f, ap); }
template <size_t N> inline int swprintf_s(wchar_t (&b)[N], const wchar_t* f, ...) {
    va_list ap; va_start(ap, f); int r = vswprintf_s(b, N, f, ap); va_end(ap); return r;
}
template <size_t N> inline int vswprintf_s(wchar_t (&b)[N], const wchar_t* f, va_list ap) { return vswprintf_s(b, N, f, ap); }
template <size_t N> inline int _snwprintf_s(wchar_t (&b)[N], size_t c, const wchar_t* f, ...) {
    va_list ap; va_start(ap, f); int r = _vsnwprintf_s(b, N, c, f, ap); va_end(ap); return r;
}
template <size_t N> inline errno_t _itoa_s(int v, char (&b)[N], int radix) { return _itoa_s(v, b, N, radix); }
template <size_t N> inline errno_t _ltoa_s(int v, char (&b)[N], int radix) { return _ltoa_s(v, b, N, radix); }
template <size_t N> inline errno_t _ultoa_s(unsigned int v, char (&b)[N], int radix) { return _ultoa_s(v, b, N, radix); }
template <size_t N> inline errno_t _i64toa_s(__int64 v, char (&b)[N], int radix) { return _i64toa_s(v, b, N, radix); }
template <size_t N> inline errno_t _ui64toa_s(unsigned __int64 v, char (&b)[N], int radix) { return _ui64toa_s(v, b, N, radix); }
template <size_t N> inline errno_t _strupr_s(char (&s)[N]) { return _strupr_s(s, N); }
template <size_t N> inline errno_t _strlwr_s(char (&s)[N]) { return _strlwr_s(s, N); }
template <size_t N> inline errno_t _makepath_s(char (&p)[N], const char* drive, const char* dir, const char* fname, const char* ext) {
    return _makepath_s(p, N, drive, dir, fname, ext);
}
template <size_t A, size_t B, size_t C, size_t D>
inline errno_t _splitpath_s(const char* path, char (&drive)[A], char (&dir)[B], char (&fname)[C], char (&ext)[D]) {
    return _splitpath_s(path, drive, A, dir, B, fname, C, ext, D);
}

// TCHAR (MBCS build: TCHAR == char) spellings
#define _tcscpy_s strcpy_s
#define _tcsncpy_s strncpy_s
#define _tcscat_s strcat_s
#define _tcsncat_s strncat_s
#define _stprintf_s sprintf_s
#define _vstprintf_s vsprintf_s
#define _sntprintf_s _snprintf_s
#define _vsntprintf_s _vsnprintf_s
#define _sctprintf _scprintf
#define _vsctprintf _vscprintf
#define _stscanf_s sscanf_s
#define _tfopen_s fopen_s
#define _tcstok_s strtok_s
#define _tcslwr_s _strlwr_s
#define _tcsupr_s _strupr_s
#define _itot_s _itoa_s
#define _ltot_s _ltoa_s
#define _ultot_s _ultoa_s
#define _i64tot_s _i64toa_s
#define _ui64tot_s _ui64toa_s
#define _tsplitpath_s _splitpath_s
#define _tmakepath_s _makepath_s
#define _tcstoi64 _strtoi64
#define _tcstoui64 _strtoui64

// ================================================================= CRT: other MSVC names
// (_itoa & co., _strupr/_strlwr/_strrev, _strdup, _stricmp/_strnicmp, _snprintf/_vsnprintf (C99
//  semantics), _access, _mkdir/_rmdir, _getcwd/_chdir/_unlink, _fileno, _filelength, _countof,
//  _beginthreadex/_endthreadex, _CrtSetDbgFlag/_CrtDumpMemoryLeaks: ff_win32_api.h / ff_api_kernel.h)
#define _strtoi64 strtoll
#define _strtoui64 strtoull
#define _wcstoi64 wcstoll
#define _wcstoui64 wcstoull
#define _wcsicmp wcscasecmp
#define _wcsnicmp wcsncasecmp
#define _wcsdup wcsdup
#define _wtoi(s) ((int)wcstol((s), NULL, 10))
#define _wtol(s) ((int)wcstol((s), NULL, 10))
#define _wtoi64(s) wcstoll((s), NULL, 10)
#define _wtof(s) wcstod((s), NULL)
#define _lseeki64 lseek
extern "C" {
inline int _fseeki64(FILE* f, __int64 off, int whence) { return fseeko(f, (off_t)off, whence); }
inline __int64 _ftelli64(FILE* f) { return (__int64)ftello(f); }
inline __int64 _filelengthi64(int fd) { struct stat st; return fstat(fd, &st) == 0 ? (__int64)st.st_size : -1; }
// MSVC (non-_s) _snwprintf: count chars at most, NUL only if there is room, -1 when truncated.
int _snwprintf(wchar_t* buf, size_t count, const wchar_t* fmt, ...);
int _vsnwprintf(wchar_t* buf, size_t count, const wchar_t* fmt, va_list ap);
// swprintf/vswprintf (C99 signature, as in VS2015+) with MSVC's wide format rules (%s = wchar_t*).
int ff_swprintf(wchar_t* buf, size_t count, const wchar_t* fmt, ...);
int ff_vswprintf(wchar_t* buf, size_t count, const wchar_t* fmt, va_list ap);
#undef swprintf
#undef vswprintf
#define swprintf ff_swprintf
#define vswprintf ff_vswprintf

// Heap. _msize/_aligned_msize report the allocator's usable size, which can exceed the requested size.
void* _aligned_malloc(size_t size, size_t alignment);   // alignment must be a power of two
void* _aligned_realloc(void* p, size_t size, size_t alignment);
void _aligned_free(void* p);
size_t _aligned_msize(void* p, size_t alignment, size_t offset);
size_t _msize(void* p);
}   // extern "C"

// Handlers: stored and returned, never called by the port (no pure-call/abort hooks on macOS).
typedef void (*_purecall_handler)(void);
inline _purecall_handler _set_purecall_handler(_purecall_handler h) { static _purecall_handler s; _purecall_handler o = s; s = h; return o; }
inline _purecall_handler _get_purecall_handler(void) { _purecall_handler h = _set_purecall_handler(NULL); _set_purecall_handler(h); return h; }
#define _WRITE_ABORT_MSG 0x1
#define _CALL_REPORTFAULT 0x2
inline unsigned int _set_abort_behavior(unsigned int flags, unsigned int mask) {
    static unsigned int s = _WRITE_ABORT_MSG | _CALL_REPORTFAULT; unsigned int o = s; s = (s & ~mask) | (flags & mask); return o;
}
inline int _set_new_mode(int m) { static int s; int o = s; s = m; return o; }
