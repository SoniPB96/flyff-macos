// Declarations owned by the "kernel" work package. Guard every struct/typedef so duplicates are harmless:
//   #ifndef FF_HAVE_FOO
//   #define FF_HAVE_FOO
//   typedef struct ... FOO;
//   #endif
// Implementations: compat/src/kernel_crt.cpp, kernel_handles.cpp, kernel_fs.cpp, afx.cpp.
// Test: tests/run_kernel_test.sh.
#pragma once

// ================================================================= paths
// Every file API of the layer accepts Windows paths: '\' becomes '/', a leading drive ("C:") is
// dropped, relative paths stay relative to the current directory. Other packages that open files
// themselves (D3DX, sound, ...) should pass names through ff_path() too.
// Paths the layer *returns* (GetCurrentDirectory, GetModuleFileName, GetFullPathName, GetTempPath,
// _fullpath) use '\' separators and no drive ("\Users\me\FlyFF\Neuz"), so the game's own path
// arithmetic (strrchr(p, '\\'), "dir" + "\\" + "file", _splitpath) works unchanged and the result
// goes back through ff_path() losslessly.
// ponytail: no case folding - fine on the default case-insensitive APFS; add a per-component
// readdir fallback if the game data ever lives on a case-sensitive volume.
char* ff_path(const char* win, char* out, size_t n);   // returns out ("" for NULL)
char* ff_winpath(const char* posix, char* out, size_t n); // '/' -> '\'

FILE* ff_fopen(const char* name, const char* mode);       // also strips the MSVC 't' mode letter
int ff_access(const char* name, int mode);
#undef fopen
#define fopen ff_fopen
#undef _access
#define _access ff_access

// ================================================================= printf family with MSVC conversions
// Format strings are rewritten on the fly: %I64d -> %lld, %I32d / %Id -> %d / %zd, %ld/%lu/%lx
// (the game's `long` is 32 bit) -> %d/%u/%x, %S / %C (wide in narrow printf) -> %ls / %lc,
// %hs / %hc -> %s / %c. Strings without such sequences are passed through untouched.
// Consequence for compat code: never print a real 64-bit `long` with %ld/%lx (PRIxPTR is "lx" on
// macOS) - use %p, %zu or %llx with a cast.
const char* ff_msfmt(const char* fmt, char* tmp, size_t n);
int ff_vsnprintf(char* buf, size_t n, const char* fmt, va_list ap);
int ff_snprintf(char* buf, size_t n, const char* fmt, ...);
int ff_vsprintf(char* buf, const char* fmt, va_list ap);
int ff_sprintf(char* buf, const char* fmt, ...);
int ff_vfprintf(FILE* f, const char* fmt, va_list ap);
int ff_fprintf(FILE* f, const char* fmt, ...);
int ff_vprintf(const char* fmt, va_list ap);
int ff_printf(const char* fmt, ...);
#undef sprintf
#undef snprintf
#undef vsprintf
#undef vsnprintf
#undef printf
#undef fprintf
#undef vprintf
#undef vfprintf
#define sprintf ff_sprintf
#define snprintf ff_snprintf
#define vsprintf ff_vsprintf
#define vsnprintf ff_vsnprintf
#define printf ff_printf
#define fprintf ff_fprintf
#define vprintf ff_vprintf
#define vfprintf ff_vfprintf

// ================================================================= rand: MSVC's generator and range
// sfxbase.cpp's RANDF ((rand()%50000)/50000.0f) and the SkyBox/particle code are tuned to
// RAND_MAX 0x7fff. Same LCG as MSVC (per thread, seed 1), so a given srand() seed gives the same
// sequence as on Windows.
int ff_rand();
void ff_srand(unsigned seed);
#undef RAND_MAX
#define RAND_MAX 0x7fff
#define rand ff_rand
#define srand ff_srand

// ================================================================= small extras the game uses
#ifndef FF_HAVE_BYTE
#define FF_HAVE_BYTE
typedef unsigned char byte;
#endif
#define _itot _itoa
#define _ltot _ltoa
int MulDiv(int a, int b, int c);
#define LOCALE_USER_DEFAULT 0x0400
#define LOCALE_SYSTEM_DEFAULT 0x0800
#define DATE_SHORTDATE 0x00000001
#define DATE_LONGDATE 0x00000002
// Short date in the style of the FF_CODEPAGE locale (949: 2024-01-31, 932/936: 2024/01/31,
// other: 1/31/2024); an explicit picture ("yyyy-MM-dd", d dd M MM yy yyyy) is honoured.
int GetDateFormat(LCID locale, DWORD flags, const SYSTEMTIME* st, const char* fmt, char* out, int n);
// x87/SSE control word: stored and reported, never enforced (arm64 has no FP traps).
#define _MCW_EM 0x0008001F
#define MCW_EM _MCW_EM
#define _EM_INEXACT 0x00000001
#define _EM_UNDERFLOW 0x00000002
#define _EM_OVERFLOW 0x00000004
#define _EM_ZERODIVIDE 0x00000008
#define _EM_INVALID 0x00000010
#define _EM_DENORMAL 0x00080000
#define EM_INEXACT _EM_INEXACT
#define EM_UNDERFLOW _EM_UNDERFLOW
#define EM_OVERFLOW _EM_OVERFLOW
#define EM_ZERODIVIDE _EM_ZERODIVIDE
#define EM_INVALID _EM_INVALID
#define EM_DENORMAL _EM_DENORMAL
unsigned int _controlfp(unsigned int value, unsigned int mask);
#define UNUSED_ALWAYS(x) (void)(x)
class CArchive; // only named in signatures of never-called members (targa.h)

namespace ATL {
inline int _mbstowcsz(wchar_t* w, const char* s, int n) {
    if (!w || n <= 0) return 0;
    int r = MultiByteToWideChar(CP_ACP, 0, s, -1, w, n);
    if (r == 0) { w[n - 1] = 0; r = n; }
    return r;
}
}

// ================================================================= handles (kernel_sync.cpp)
// Events, mutexes, semaphores, threads, files and find handles share one tagged base, so
// CloseHandle / WaitForSingleObject / WaitForMultipleObjects work on any of them. Other packages
// that need a waitable object (WSACreateEvent, ...) should simply use CreateEvent/SetEvent.
// Names are process-local (no cross-process single-instance check).
HANDLE OpenMutex(DWORD access, BOOL inherit, const char* name);
HANDLE OpenEvent(DWORD access, BOOL inherit, const char* name);
#define SYNCHRONIZE 0x00100000
#define MUTEX_ALL_ACCESS 0x001F0001
#define EVENT_MODIFY_STATE 0x0002
#define EVENT_ALL_ACCESS 0x001F0003
// I/O completion ports: a real queue. For the socket layer: the port/key a handle was associated
// with, and posting a completion (error != 0 makes GetQueuedCompletionStatus return FALSE with
// that error and the OVERLAPPED).
BOOL ff_iocp_lookup(HANDLE file, HANDLE* port, ULONG_PTR* key);
void ff_iocp_forget(HANDLE file);
BOOL ff_iocp_post(HANDLE port, DWORD bytes, ULONG_PTR key, OVERLAPPED* ov, DWORD error);
// OVERLAPPED contract for anyone completing I/O asynchronously (the socket layer): while pending,
// Internal = STATUS_PENDING; on completion set InternalHigh = bytes, Internal = Win32 error (0 = ok),
// then SetEvent(hEvent) if there is one. GetOverlappedResult reads exactly that.
#define STATUS_PENDING 0x00000103
#define ERROR_IO_INCOMPLETE 996
BOOL GetOverlappedResult(HANDLE h, OVERLAPPED* ov, DWORD* bytes, BOOL wait);
#define WAIT_ABANDONED 0x00000080
#define ERROR_MOD_NOT_FOUND 126
#define ERROR_CALL_NOT_IMPLEMENTED 120
#define ERROR_BUFFER_OVERFLOW 111
#define ERROR_FILE_EXISTS 80
#define ERROR_DIR_NOT_EMPTY 145
#define ERROR_HANDLE_EOF 38
#define ERROR_NOT_OWNER 288
#define ERROR_TOO_MANY_POSTS 298
#define REGDB_E_CLASSNOTREG ((HRESULT)0x80040154)
