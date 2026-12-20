// msvc package: virtual x86 CPUID, SEH emulation state, RaiseException, MSVC CRT secure functions.
// Compiled with the game's flags (tools/cc.sh): `long` is int here, never write it.
#include "ff_api_msvc.h"   // also reached through ff_win32.h once wired in (#pragma once)
#undef swprintf            // this file formats with libc's vswprintf
#undef vswprintf

extern "C" int sysctlbyname(const char* name, void* oldp, size_t* oldlenp, void* newp, size_t newlen);
extern "C" size_t malloc_size(const void* p);

// ================================================================= __cpuid
extern "C" void __cpuidex(int r[4], int leaf, int) {
    unsigned a = 0, b = 0, c = 0, d = 0;
    static int ncpu = [] { int n = 1; size_t l = sizeof n; sysctlbyname("hw.logicalcpu", &n, &l, NULL, 0); return n < 1 ? 1 : n > 255 ? 255 : n; }();
    static char brand[48];   // leaves 0x80000002..4: 47 characters + NUL
    static bool init = [] {
        char b[256] = ""; size_t l = sizeof b - 1;
        if (sysctlbyname("machdep.cpu.brand_string", b, &l, NULL, 0) != 0 || !b[0]) strcpy(b, "Apple Silicon");
        strncpy(brand, b, sizeof brand - 1);
        return true;
    }();
    (void)init;
    switch ((unsigned)leaf) {
    case 0: a = 7; memcpy(&b, "Genu", 4); memcpy(&d, "ineI", 4); memcpy(&c, "ntel", 4); break;
    case 1:
        a = 0x000206C2;                                     // family 6, model 0x2C, stepping 2
        b = (8u << 8) | ((unsigned)ncpu << 16);              // CLFLUSH line 64 bytes, logical processors
        c = (1u << 0) | (1u << 1) | (1u << 9) | (1u << 13) | (1u << 19) | (1u << 20) | (1u << 23) | (1u << 25);
        //  SSE3       PCLMULQDQ   SSSE3       CX16         SSE4.1       SSE4.2       POPCNT       AES
        d = (1u << 0) | (1u << 4) | (1u << 8) | (1u << 15) | (1u << 19) | (1u << 23) | (1u << 24) | (1u << 25) | (1u << 26);
        //  FPU        TSC         CX8         CMOV         CLFSH        MMX          FXSR         SSE          SSE2
        if (ncpu > 1) d |= 1u << 28;                         // HTT
        break;
    case 0x80000000: a = 0x80000004; break;
    case 0x80000001: c = 1u << 0; d = (1u << 20) | (1u << 29); break; // LAHF; NX, LM
    case 0x80000002: case 0x80000003: case 0x80000004:
        memcpy(r, brand + 16 * ((unsigned)leaf - 0x80000002), 16);
        return;
    }
    r[0] = (int)a; r[1] = (int)b; r[2] = (int)c; r[3] = (int)d;
}
extern "C" void __cpuid(int r[4], int leaf) { __cpuidex(r, leaf, 0); }

// ================================================================= SEH emulation
namespace {
struct ff_seh_exception { EXCEPTION_RECORD rec; };   // what RaiseException throws
struct SehState {
    std::exception_ptr pending;
    EXCEPTION_RECORD rec;
    CONTEXT ctx;
    EXCEPTION_POINTERS ptrs;
};
thread_local SehState t_seh;
thread_local _se_translator_function t_translator;
}

thread_local int ff_seh_depth;

void ff_seh_catch() {
    SehState& s = t_seh;
    s.pending = std::current_exception();
    memset(&s.rec, 0, sizeof s.rec);
    try { throw; }
    catch (ff_seh_exception& e) { s.rec = e.rec; }
    catch (...) { s.rec.ExceptionCode = FF_EXCEPTION_CPP; s.rec.ExceptionFlags = EXCEPTION_NONCONTINUABLE; }
}
void ff_seh_filter(int disposition) {
    t_seh.pending = nullptr;                      // __except needs no copy: the handler runs in place
    if (disposition == EXCEPTION_CONTINUE_SEARCH) throw;
    throw ff_seh_handler_t();                     // EXECUTE_HANDLER, and CONTINUE_EXECUTION (cannot resume)
}
std::exception_ptr ff_seh_take() { std::exception_ptr e = t_seh.pending; t_seh.pending = nullptr; return e; }
DWORD ff_seh_code() { return t_seh.rec.ExceptionCode; }
EXCEPTION_POINTERS* ff_seh_info() {
    SehState& s = t_seh;
    memset(&s.ctx, 0, sizeof s.ctx);
    s.ptrs.ExceptionRecord = &s.rec;
    s.ptrs.ContextRecord = &s.ctx;
    return &s.ptrs;
}

void ff_seh_raise(DWORD code, DWORD flags, DWORD nargs, const ULONG_PTR* args) {
    ff_seh_exception e;
    memset(&e.rec, 0, sizeof e.rec);
    e.rec.ExceptionCode = code;
    e.rec.ExceptionFlags = flags & EXCEPTION_NONCONTINUABLE;
    e.rec.ExceptionAddress = __builtin_return_address(0);
    if (nargs > EXCEPTION_MAXIMUM_PARAMETERS) nargs = EXCEPTION_MAXIMUM_PARAMETERS;
    if (args) for (DWORD i = 0; i < nargs; i++) e.rec.ExceptionInformation[i] = args[i];
    e.rec.NumberParameters = args ? nargs : 0;
    if (t_translator) {
        CONTEXT ctx; memset(&ctx, 0, sizeof ctx);
        EXCEPTION_POINTERS p = { &e.rec, &ctx };
        t_translator(code, &p);   // expected to throw a C++ exception
    }
    throw e;
}
// Weak: the kext package's RaiseException (thread-name code 0x406D1388, ...) wins at link time.
__attribute__((weak)) void RaiseException(DWORD code, DWORD flags, DWORD nargs, const ULONG_PTR* args) {
    ff_seh_raise(code, flags, nargs, args);
}
_se_translator_function _set_se_translator(_se_translator_function f) { _se_translator_function o = t_translator; t_translator = f; return o; }

// ================================================================= invalid parameter handling
static _invalid_parameter_handler g_iph;
static thread_local _invalid_parameter_handler t_iph;
_invalid_parameter_handler _set_invalid_parameter_handler(_invalid_parameter_handler h) { return __atomic_exchange_n(&g_iph, h, __ATOMIC_SEQ_CST); }
_invalid_parameter_handler _get_invalid_parameter_handler(void) { return __atomic_load_n(&g_iph, __ATOMIC_SEQ_CST); }
_invalid_parameter_handler _set_thread_local_invalid_parameter_handler(_invalid_parameter_handler h) { _invalid_parameter_handler o = t_iph; t_iph = h; return o; }

// Release-CRT behaviour minus the termination: call the handler (no expression/file info), set errno.
static int invalid(int e) {
    _invalid_parameter_handler h = t_iph ? t_iph : _get_invalid_parameter_handler();
    if (h) h(NULL, NULL, NULL, 0, 0);
    errno = e;
    return e;
}

// ================================================================= strings (char and wchar_t)
template <class C> static size_t nlen(const C* s, size_t max) { size_t n = 0; while (n < max && s[n]) n++; return n; }

template <class C> static errno_t cpy_s(C* d, rsize_t n, const C* s, rsize_t count) {
    if (count == 0 && !d && n == 0) return 0;
    if (!d || n == 0) return invalid(EINVAL);
    if (count == 0) { d[0] = 0; return 0; }
    if (!s) { d[0] = 0; return invalid(EINVAL); }
    size_t l = nlen(s, count);
    if (l >= n) {
        if (count == _TRUNCATE) { memcpy(d, s, (n - 1) * sizeof(C)); d[n - 1] = 0; return STRUNCATE; }
        d[0] = 0; return invalid(ERANGE);
    }
    memcpy(d, s, l * sizeof(C)); d[l] = 0;
    return 0;
}
template <class C> static errno_t cat_s(C* d, rsize_t n, const C* s, rsize_t count) {
    if (count == 0 && !d && n == 0) return 0;
    if (!d || n == 0) return invalid(EINVAL);
    if (!s && count != 0) { d[0] = 0; return invalid(EINVAL); }
    size_t dl = nlen(d, n);
    if (dl == n) { d[0] = 0; return invalid(EINVAL); }   // destination not terminated
    size_t sl = count ? nlen(s, count) : 0;
    if (dl + sl >= n) {
        if (count == _TRUNCATE) { memcpy(d + dl, s, (n - 1 - dl) * sizeof(C)); d[n - 1] = 0; return STRUNCATE; }
        d[0] = 0; return invalid(ERANGE);
    }
    memcpy(d + dl, s, sl * sizeof(C)); d[dl + sl] = 0;
    return 0;
}
// strcpy_s/strcat_s: the whole source must fit (count = "no limit", but not _TRUNCATE)
static const rsize_t ALL = _TRUNCATE - 1;
// (C linkage comes from the declarations in ff_api_msvc.h)
errno_t strcpy_s(char* d, rsize_t n, const char* s) { return cpy_s(d, n, s, ALL); }
errno_t strncpy_s(char* d, rsize_t n, const char* s, rsize_t c) { return cpy_s(d, n, s, c); }
errno_t strcat_s(char* d, rsize_t n, const char* s) { return cat_s(d, n, s, ALL); }
errno_t strncat_s(char* d, rsize_t n, const char* s, rsize_t c) { return cat_s(d, n, s, c); }
errno_t wcscpy_s(wchar_t* d, rsize_t n, const wchar_t* s) { return cpy_s(d, n, s, ALL); }
errno_t wcsncpy_s(wchar_t* d, rsize_t n, const wchar_t* s, rsize_t c) { return cpy_s(d, n, s, c); }
errno_t wcscat_s(wchar_t* d, rsize_t n, const wchar_t* s) { return cat_s(d, n, s, ALL); }
errno_t wcsncat_s(wchar_t* d, rsize_t n, const wchar_t* s, rsize_t c) { return cat_s(d, n, s, c); }

static errno_t casefold_s(char* s, size_t n, bool upper) {
    if (!s || n == 0) return invalid(EINVAL);
    if (nlen(s, n) == n) { s[0] = 0; return invalid(EINVAL); }
    upper ? _strupr(s) : _strlwr(s);
    return 0;
}
errno_t _strupr_s(char* s, size_t n) { return casefold_s(s, n, true); }
errno_t _strlwr_s(char* s, size_t n) { return casefold_s(s, n, false); }

errno_t memcpy_s(void* d, rsize_t n, const void* s, rsize_t count) {
    if (count == 0) return 0;
    if (!d) return invalid(EINVAL);
    if (!s || count > n) { memset(d, 0, n); return invalid(s ? ERANGE : EINVAL); }
    memcpy(d, s, count);
    return 0;
}
errno_t memmove_s(void* d, rsize_t n, const void* s, rsize_t count) {
    if (count == 0) return 0;
    if (!d || !s) return invalid(EINVAL);
    if (count > n) return invalid(ERANGE);
    memmove(d, s, count);
    return 0;
}

// ================================================================= number -> text
static errno_t xtoa_s(const char* digits, char* b, size_t n, int radix) {
    if (!b || n == 0) return invalid(EINVAL);
    b[0] = 0;
    if (radix < 2 || radix > 36) return invalid(EINVAL);
    size_t l = strlen(digits);
    if (l >= n) return invalid(ERANGE);
    memcpy(b, digits, l + 1);
    return 0;
}
errno_t _itoa_s(int v, char* b, size_t n, int radix) { char t[72] = ""; if (radix >= 2 && radix <= 36) _itoa(v, t, radix); return xtoa_s(t, b, n, radix); }
errno_t _ltoa_s(int v, char* b, size_t n, int radix) { return _itoa_s(v, b, n, radix); }
errno_t _ultoa_s(unsigned v, char* b, size_t n, int radix) { char t[72] = ""; if (radix >= 2 && radix <= 36) _ultoa(v, t, radix); return xtoa_s(t, b, n, radix); }
errno_t _i64toa_s(__int64 v, char* b, size_t n, int radix) { char t[72] = ""; if (radix >= 2 && radix <= 36) _i64toa(v, t, radix); return xtoa_s(t, b, n, radix); }
errno_t _ui64toa_s(unsigned __int64 v, char* b, size_t n, int radix) { char t[72] = ""; if (radix >= 2 && radix <= 36) _ui64toa(v, t, radix); return xtoa_s(t, b, n, radix); }

// ================================================================= time
static errno_t tm_s(struct tm* out, const time_t* t, struct tm* (*conv)(const time_t*, struct tm*)) {
    if (!out) return invalid(EINVAL);
    if (!t || *t < 0) {
        memset(out, 0, sizeof *out);
        out->tm_sec = out->tm_min = out->tm_hour = out->tm_mday = out->tm_mon = out->tm_year = -1;
        out->tm_wday = out->tm_yday = out->tm_isdst = -1;
        return invalid(EINVAL);
    }
    return conv(t, out) ? 0 : invalid(EINVAL);
}
errno_t localtime_s(struct tm* out, const time_t* t) { return tm_s(out, t, localtime_r); }
errno_t gmtime_s(struct tm* out, const time_t* t) { return tm_s(out, t, gmtime_r); }

// ================================================================= paths and files
static errno_t part_s(const char* src, char* d, size_t n) {
    if (!d) return 0;                // component not wanted
    size_t l = strlen(src);
    if (l >= n) return ERANGE;
    memcpy(d, src, l + 1);
    return 0;
}
errno_t _splitpath_s(const char* path, char* drive, size_t dn, char* dir, size_t dirn, char* fname, size_t fn, char* ext, size_t en) {
    if (!path || (drive && !dn) || (!drive && dn) || (dir && !dirn) || (!dir && dirn) ||
        (fname && !fn) || (!fname && fn) || (ext && !en) || (!ext && en)) {
        if (drive && dn) drive[0] = 0;
        if (dir && dirn) dir[0] = 0;
        if (fname && fn) fname[0] = 0;
        if (ext && en) ext[0] = 0;
        return invalid(EINVAL);
    }
    std::vector<char> t(4 * (strlen(path) + 1) + 16);   // every component is shorter than the path
    size_t k = t.size() / 4;
    char *td = &t[0], *tdir = td + k, *tf = tdir + k, *te = tf + k;
    _splitpath(path, td, tdir, tf, te);
    if (part_s(td, drive, dn) | part_s(tdir, dir, dirn) | part_s(tf, fname, fn) | part_s(te, ext, en)) {
        if (drive) drive[0] = 0;
        if (dir) dir[0] = 0;
        if (fname) fname[0] = 0;
        if (ext) ext[0] = 0;
        return invalid(ERANGE);
    }
    return 0;
}
errno_t _makepath_s(char* path, size_t n, const char* drive, const char* dir, const char* fname, const char* ext) {
    if (!path || n == 0) return invalid(EINVAL);
    size_t need = 8;
    for (const char* s : {drive, dir, fname, ext}) need += s ? strlen(s) : 0;
    std::vector<char> t(need);
    _makepath(&t[0], drive, dir, fname, ext);
    if (strlen(&t[0]) >= n) { path[0] = 0; return invalid(ERANGE); }
    strcpy(path, &t[0]);
    return 0;
}

errno_t fopen_s(FILE** pf, const char* name, const char* mode) {
    if (!pf) return invalid(EINVAL);
    *pf = NULL;
    if (!name || !mode || !*mode) return invalid(EINVAL);
    *pf = ff_fopen(name, mode);
    return *pf ? 0 : errno;
}
static std::string utf8(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    std::string s(n > 0 ? n : 1, '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, NULL, NULL);
    return std::string(s.c_str());
}
FILE* _wfopen(const wchar_t* name, const wchar_t* mode) {
    if (!name || !mode) { errno = EINVAL; return NULL; }
    return ff_fopen(utf8(name).c_str(), utf8(mode).c_str());
}
errno_t _wfopen_s(FILE** pf, const wchar_t* name, const wchar_t* mode) {
    if (!pf) return invalid(EINVAL);
    *pf = NULL;
    if (!name || !mode || !*mode) return invalid(EINVAL);
    *pf = _wfopen(name, mode);
    return *pf ? 0 : errno;
}

// ================================================================= printf family (narrow)
int vsprintf_s(char* b, size_t n, const char* f, va_list ap) {
    if (!b || n == 0 || !f) { if (b && n) b[0] = 0; invalid(EINVAL); return -1; }
    int r = ff_vsnprintf(b, n, f, ap);
    if (r < 0 || (size_t)r >= n) { b[0] = 0; invalid(r < 0 ? EINVAL : ERANGE); return -1; }
    return r;
}
int sprintf_s(char* b, size_t n, const char* f, ...) {
    va_list ap; va_start(ap, f); int r = vsprintf_s(b, n, f, ap); va_end(ap); return r;
}
int _vsnprintf_s(char* b, size_t n, size_t count, const char* f, va_list ap) {
    if (count == 0 && !b && n == 0) return 0;
    if (!f || !b || n == 0) { if (b && n) b[0] = 0; invalid(EINVAL); return -1; }
    size_t lim = (count == _TRUNCATE || count >= n) ? n : count + 1;   // room including the NUL
    int r = ff_vsnprintf(b, lim, f, ap);
    if (r >= 0 && (size_t)r < lim) return r;
    if (r >= 0 && (count == _TRUNCATE || count < n)) return -1;   // truncated as asked, NUL-terminated
    b[0] = 0; invalid(r < 0 ? EINVAL : ERANGE); return -1;
}
int _snprintf_s(char* b, size_t n, size_t count, const char* f, ...) {
    va_list ap; va_start(ap, f); int r = _vsnprintf_s(b, n, count, f, ap); va_end(ap); return r;
}
int _vscprintf(const char* f, va_list ap) { if (!f) { invalid(EINVAL); return -1; } return ff_vsnprintf(NULL, 0, f, ap); }
int _scprintf(const char* f, ...) { va_list ap; va_start(ap, f); int r = _vscprintf(f, ap); va_end(ap); return r; }

// ================================================================= printf family (wide)
// MSVC legacy wide rules -> C99: %s/%c -> %ls/%lc, %S/%C/%hs/%hc -> %s/%c, %ws/%wc -> %ls/%lc,
// %I64 -> ll, %I32 -> -, %I -> z, %l[diouxX] -> 32 bit.
static std::wstring wfmt(const wchar_t* f) {
    std::wstring o;
    for (const wchar_t* p = f; *p;) {
        if (*p != L'%') { o += *p++; continue; }
        o += *p++;
        if (*p == L'%') { o += *p++; continue; }
        while (*p && wcschr(L"-+ #0123456789.*", *p)) o += *p++;
        bool str = p[1] == L's' || p[1] == L'S', chr = p[1] == L'c' || p[1] == L'C';
        if (p[0] == L'I' && p[1] == L'6' && p[2] == L'4') { o += L"ll"; p += 3; }
        else if (p[0] == L'I' && p[1] == L'3' && p[2] == L'2') p += 3;
        else if (p[0] == L'I') { o += L'z'; p++; }
        else if (p[0] == L'h' && (str || chr)) { o += str ? L's' : L'c'; p += 2; continue; }
        else if ((p[0] == L'l' || p[0] == L'w') && (str || chr)) { o += str ? L"ls" : L"lc"; p += 2; continue; }
        else if (p[0] == L'l' && p[1] && wcschr(L"diouxX", p[1])) p++;
        if (*p == L's') { o += L"ls"; p++; }
        else if (*p == L'c') { o += L"lc"; p++; }
        else if (*p == L'S') { o += L's'; p++; }
        else if (*p == L'C') { o += L'c'; p++; }
        else if (*p) o += *p++;
    }
    return o;
}
// Full formatted text (grows until it fits); -1 on a format/encoding error.
static int wformat(std::wstring& out, const wchar_t* f, va_list ap) {
    std::wstring cf = wfmt(f);
    for (size_t cap = 256; cap <= (16u << 20); cap *= 4) {
        out.resize(cap);
        va_list aq; va_copy(aq, ap);
        int r = vswprintf(&out[0], cap, cf.c_str(), aq);   // libc's (#undef above)
        va_end(aq);
        if (r >= 0) { out.resize((size_t)r); return r; }
    }
    out.clear();
    return -1;
}
int _vscwprintf(const wchar_t* f, va_list ap) { if (!f) { invalid(EINVAL); return -1; } std::wstring s; return wformat(s, f, ap); }
int _scwprintf(const wchar_t* f, ...) { va_list ap; va_start(ap, f); int r = _vscwprintf(f, ap); va_end(ap); return r; }
int _vsnwprintf_s(wchar_t* b, size_t n, size_t count, const wchar_t* f, va_list ap) {
    if (count == 0 && !b && n == 0) return 0;
    if (!f || !b || n == 0) { if (b && n) b[0] = 0; invalid(EINVAL); return -1; }
    std::wstring s;
    int r = wformat(s, f, ap);
    size_t lim = (count == _TRUNCATE || count >= n) ? n : count + 1;
    if (r >= 0 && (size_t)r < lim) { wmemcpy(b, s.c_str(), (size_t)r + 1); return r; }
    if (r >= 0 && (count == _TRUNCATE || count < n)) { wmemcpy(b, s.c_str(), lim - 1); b[lim - 1] = 0; return -1; }
    b[0] = 0; invalid(r < 0 ? EINVAL : ERANGE); return -1;
}
int _snwprintf_s(wchar_t* b, size_t n, size_t count, const wchar_t* f, ...) {
    va_list ap; va_start(ap, f); int r = _vsnwprintf_s(b, n, count, f, ap); va_end(ap); return r;
}
int vswprintf_s(wchar_t* b, size_t n, const wchar_t* f, va_list ap) {
    if (!b || n == 0 || !f) { if (b && n) b[0] = 0; invalid(EINVAL); return -1; }
    return _vsnwprintf_s(b, n, n, f, ap);   // count >= size: overflow is an error, not a truncation
}
int swprintf_s(wchar_t* b, size_t n, const wchar_t* f, ...) {
    va_list ap; va_start(ap, f); int r = vswprintf_s(b, n, f, ap); va_end(ap); return r;
}
int _vsnwprintf(wchar_t* b, size_t count, const wchar_t* f, va_list ap) {
    if (!f || (!b && count)) { invalid(EINVAL); return -1; }
    std::wstring s;
    int r = wformat(s, f, ap);
    if (r < 0) return -1;
    size_t k = (size_t)r < count ? (size_t)r : count;
    if (k) wmemcpy(b, s.c_str(), k);
    if ((size_t)r < count) b[r] = 0;
    return (size_t)r <= count ? r : -1;
}
int _snwprintf(wchar_t* b, size_t count, const wchar_t* f, ...) {
    va_list ap; va_start(ap, f); int r = _vsnwprintf(b, count, f, ap); va_end(ap); return r;
}
int ff_vswprintf(wchar_t* b, size_t count, const wchar_t* f, va_list ap) {   // C99 contract: -1 if it does not fit
    if (!b || count == 0 || !f) return -1;
    std::wstring s;
    int r = wformat(s, f, ap);
    if (r < 0 || (size_t)r >= count) { b[count - 1] = 0; if (r >= 0) wmemcpy(b, s.c_str(), count - 1); return -1; }
    wmemcpy(b, s.c_str(), (size_t)r + 1);
    return r;
}
int ff_swprintf(wchar_t* b, size_t count, const wchar_t* f, ...) {
    va_list ap; va_start(ap, f); int r = ff_vswprintf(b, count, f, ap); va_end(ap); return r;
}

// ================================================================= sscanf_s
// One directive at a time through libc sscanf ("<literal>%<spec>%n"), pulling the pointers (and
// the buffer sizes of %s %c %[) from our own va_list.
int vsscanf_s(const char* str, const char* fmt, va_list ap) {
    if (!str || !fmt) { invalid(EINVAL); return EOF; }
    char conv[2048];
    const char* f = ff_msfmt(fmt, conv, sizeof conv);   // %I64d, %ld (32 bit), %S ...
    size_t pos = 0;
    int assigned = 0;
    std::string lit;
    for (const char* p = f; *p;) {
        if (*p != '%') { lit += *p++; continue; }
        if (p[1] == '%') { lit += "%%"; p += 2; continue; }
        const char* spec = p++;
        bool suppress = *p == '*';
        if (suppress) p++;
        unsigned width = 0;
        while (*p >= '0' && *p <= '9') width = width * 10 + (unsigned)(*p++ - '0');
        const char* len = p;
        while (*p && strchr("hlLjztq", *p)) p++;
        std::string lenmod(len, p);
        char c = *p;
        if (!c) break;
        std::string set;
        if (c == '[') {                                   // %[...]: ']' right after '[' or '[^' is literal
            const char* q = p + 1;
            if (*q == '^') q++;
            if (*q == ']') q++;
            while (*q && *q != ']') q++;
            if (!*q) break;
            set.assign(p, q + 1);
            p = q + 1;
        } else p++;
        std::string mini = lit;
        lit.clear();
        int used = -1;
        if (c == 'n') {                                   // %n counts from the start of str
            std::string m = mini + "%n";
            int k = -1;
            sscanf(str + pos, m.c_str(), &k);
            if (k < 0) break;
            pos += (size_t)k;
            if (!suppress) *va_arg(ap, int*) = (int)pos;
            continue;
        }
        if (suppress) {
            mini += std::string(spec, p) + "%n";
            int r = sscanf(str + pos, mini.c_str(), &used);
            if (used < 0) return (r == EOF && !assigned) ? EOF : assigned;
            pos += (size_t)used;
            continue;
        }
        void* dst = va_arg(ap, void*);
        if (c == 's' || c == 'c' || c == '[') {
            unsigned size = va_arg(ap, unsigned);   // MSVC passes it as unsigned
            // %s/%[ read up to `size` chars: a token of `size` or more chars cannot fit with its NUL
            unsigned want = c == 'c' ? (width ? width : 1) : (width ? width : size);
            if (size == 0 || (c == 'c' && want > size)) { if (size) ((char*)dst)[0] = 0; errno = ENOMEM; return assigned; }
            std::vector<char> tmp((size_t)want + 8 + 4 * (size_t)want);   // room for wide (%lc/%ls) too
            char w[16]; snprintf(w, sizeof w, "%u", want);
            mini += std::string("%") + w + lenmod + (c == '[' ? set : std::string(1, c)) + "%n";
            int r = sscanf(str + pos, mini.c_str(), tmp.data(), &used);
            if (r < 1 || used < 0) return (r == EOF && !assigned) ? EOF : assigned;
            bool wide = lenmod == "l";
            size_t elem = wide ? sizeof(wchar_t) : 1;
            size_t n = c == 'c' ? want : (wide ? wcslen((wchar_t*)tmp.data()) : strlen(tmp.data())) + 1;
            if (c != 'c' && n > size) {                   // token longer than the buffer
                memset(dst, 0, elem);
                errno = ENOMEM;
                return assigned;
            }
            memcpy(dst, tmp.data(), n * elem);
            pos += (size_t)used;
            assigned++;
            continue;
        }
        mini += std::string(spec, p) + "%n";
        int r = sscanf(str + pos, mini.c_str(), dst, &used);
        if (r < 1 || used < 0) return (r == EOF && !assigned) ? EOF : assigned;
        pos += (size_t)used;
        assigned++;
    }
    return assigned;
}
int sscanf_s(const char* str, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = vsscanf_s(str, fmt, ap); va_end(ap); return r;
}

// ================================================================= heap
void* _aligned_malloc(size_t size, size_t align) {
    if (align == 0 || (align & (align - 1))) { errno = EINVAL; return NULL; }
    void* p = NULL;
    if (posix_memalign(&p, align < sizeof(void*) ? sizeof(void*) : align, size ? size : 1) != 0) { errno = ENOMEM; return NULL; }
    return p;
}
void _aligned_free(void* p) { free(p); }
void* _aligned_realloc(void* p, size_t size, size_t align) {
    if (!p) return _aligned_malloc(size, align);
    if (size == 0) { free(p); return NULL; }
    void* q = _aligned_malloc(size, align);
    if (!q) return NULL;                 // the old block stays valid, as in MSVC
    size_t old = malloc_size(p);
    memcpy(q, p, old < size ? old : size);
    free(p);
    return q;
}
size_t _aligned_msize(void* p, size_t, size_t) { return p ? malloc_size(p) : (size_t)-1; }
size_t _msize(void* p) { return p ? malloc_size(p) : (size_t)-1; }
