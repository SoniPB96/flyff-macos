// Kernel package: CRT (MSVC names), printf with MSVC conversions, rand, strings / code pages, time,
// errors / debug, memory, system information, COM bits, RECT helpers.
// Compiled with the game's flags (tools/cc.sh): `long` is int here, never write it.
#undef long
#include <iconv.h> // ponytail: until <iconv.h> joins the list in ff_prefix.h
#define long int

// This file implements the redirected CRT names, so it needs the real ones.
#undef sprintf
#undef snprintf
#undef vsprintf
#undef vsnprintf
#undef printf
#undef fprintf
#undef vprintf
#undef vfprintf
#undef rand
#undef srand

// ================================================================= printf family
const char* ff_msfmt(const char* fmt, char* tmp, size_t n) {
    if (!fmt) return fmt;
    bool need = false;
    for (const char* p = fmt; *p && !need; p++) {
        if (*p != '%') continue;
        p++;
        while (*p && strchr("-+ #0123456789.*", *p)) p++;
        if (!*p) break;
        if (*p == 'I' || *p == 'S' || *p == 'C') need = true;
        else if (*p == 'h' && (p[1] == 's' || p[1] == 'c')) need = true;
        else if (*p == 'l' && p[1] && strchr("diouxX", p[1])) need = true;
    }
    if (!need) return fmt;
    size_t o = 0;
    auto put = [&](const char* s, size_t k) { if (o + k < n) { memcpy(tmp + o, s, k); } o += k; };
    for (const char* p = fmt; *p;) {
        if (*p != '%') { put(p++, 1); continue; }
        const char* s = p++;
        while (*p && strchr("-+ #0123456789.*", *p)) p++;
        put(s, (size_t)(p - s));
        if (!*p) break;
        if (p[0] == 'I' && p[1] == '6' && p[2] == '4') { put("ll", 2); p += 3; }
        else if (p[0] == 'I' && p[1] == '3' && p[2] == '2') p += 3;
        else if (p[0] == 'I') { put("z", 1); p++; }
        else if (p[0] == 'S') { put("ls", 2); p++; continue; }
        else if (p[0] == 'C') { put("lc", 2); p++; continue; }
        else if (p[0] == 'h' && (p[1] == 's' || p[1] == 'c')) p++;
        else if (p[0] == 'l' && p[1] && strchr("diouxX", p[1])) p++;
        if (*p) put(p++, 1);
    }
    if (o >= n) return fmt; // ponytail: longer than the caller's scratch -> unconverted
    tmp[o] = 0;
    return tmp;
}

int ff_vsnprintf(char* buf, size_t n, const char* fmt, va_list ap) {
    char tmp[2048];
    return vsnprintf(buf, n, ff_msfmt(fmt, tmp, sizeof tmp), ap);
}
int ff_snprintf(char* buf, size_t n, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = ff_vsnprintf(buf, n, fmt, ap); va_end(ap); return r;
}
int ff_vsprintf(char* buf, const char* fmt, va_list ap) {
    char tmp[2048];
    return vsprintf(buf, ff_msfmt(fmt, tmp, sizeof tmp), ap);
}
int ff_sprintf(char* buf, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = ff_vsprintf(buf, fmt, ap); va_end(ap); return r;
}
int ff_vfprintf(FILE* f, const char* fmt, va_list ap) {
    char tmp[2048];
    return vfprintf(f, ff_msfmt(fmt, tmp, sizeof tmp), ap);
}
int ff_fprintf(FILE* f, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = ff_vfprintf(f, fmt, ap); va_end(ap); return r;
}
int ff_vprintf(const char* fmt, va_list ap) { return ff_vfprintf(stdout, fmt, ap); }
int ff_printf(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = ff_vfprintf(stdout, fmt, ap); va_end(ap); return r;
}
// wsprintf: Windows caps the output at 1024 bytes including the terminator.
int wvsprintf(char* buf, const char* fmt, va_list ap) {
    int r = ff_vsnprintf(buf, 1024, fmt, ap);
    return r > 1023 ? 1023 : r;
}
int wsprintf(char* buf, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); int r = wvsprintf(buf, fmt, ap); va_end(ap); return r;
}

// ================================================================= rand (MSVC LCG, per thread)
static thread_local unsigned t_randState = 1;
int ff_rand() { t_randState = t_randState * 214013u + 2531011u; return (int)((t_randState >> 16) & 0x7fff); }
void ff_srand(unsigned seed) { t_randState = seed; }

// ================================================================= CRT names
char* _strlwr(char* s) { for (char* p = s; p && *p; p++) *p = (char)tolower((unsigned char)*p); return s; }
char* _strupr(char* s) { for (char* p = s; p && *p; p++) *p = (char)toupper((unsigned char)*p); return s; }
char* _strrev(char* s) { if (s) std::reverse(s, s + strlen(s)); return s; }

static char* utoa64(uint64_t v, char* buf, int radix, bool neg) {
    char tmp[72]; int i = 0;
    if (radix < 2 || radix > 36) { buf[0] = 0; return buf; }
    do { int d = (int)(v % (unsigned)radix); tmp[i++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= (unsigned)radix; } while (v);
    char* p = buf;
    if (neg) *p++ = '-';
    while (i) *p++ = tmp[--i];
    *p = 0;
    return buf;
}
// MSVC: a minus sign only for radix 10; other radixes print the two's complement bits.
char* _itoa(int v, char* buf, int radix) { return radix == 10 && v < 0 ? utoa64((uint64_t)-(int64_t)v, buf, 10, true) : utoa64((unsigned)v, buf, radix, false); }
char* _ltoa(int v, char* buf, int radix) { return _itoa(v, buf, radix); }
char* _ultoa(unsigned v, char* buf, int radix) { return utoa64(v, buf, radix, false); }
char* _i64toa(int64_t v, char* buf, int radix) { return radix == 10 && v < 0 ? utoa64(0 - (uint64_t)v, buf, 10, true) : utoa64((uint64_t)v, buf, radix, false); }
char* _ui64toa(uint64_t v, char* buf, int radix) { return utoa64(v, buf, radix, false); }

char* _strtime(char* buf) { time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm); strftime(buf, 9, "%H:%M:%S", &tm); return buf; }
char* _strdate(char* buf) { time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm); strftime(buf, 9, "%m/%d/%y", &tm); return buf; }
int _filelength(int fd) { struct stat st; return fstat(fd, &st) == 0 ? (int)st.st_size : -1; }
int _kbhit() { return 0; }
int _getch() { return getchar(); }

int MulDiv(int a, int b, int c) {
    if (c == 0) return -1;
    int64_t p = (int64_t)a * b, r = p / c, rem = p % c; // rounds half away from zero, like Windows
    if (2 * (rem < 0 ? -rem : rem) >= (c < 0 ? -(int64_t)c : c)) r += ((p < 0) != (c < 0)) ? -1 : 1;
    return (r > INT_MAX || r < INT_MIN) ? -1 : (int)r;
}

// ================================================================= strings
int lstrlen(const char* s) { return s ? (int)strlen(s) : 0; }
char* lstrcpy(char* d, const char* s) { return strcpy(d, s ? s : ""); }
char* lstrcpyn(char* d, const char* s, int max) {
    if (max <= 0) return d;
    int i = 0;
    for (; s && i < max - 1 && s[i]; i++) d[i] = s[i];
    d[i] = 0;
    return d;
}
char* lstrcat(char* d, const char* s) { return strcat(d, s ? s : ""); }
int lstrcmp(const char* a, const char* b) { int r = strcmp(a ? a : "", b ? b : ""); return (r > 0) - (r < 0); }
int lstrcmpi(const char* a, const char* b) { int r = strcasecmp(a ? a : "", b ? b : ""); return (r > 0) - (r < 0); }
int lstrlenW(const WCHAR* s) { return s ? (int)wcslen(s) : 0; }
WCHAR* lstrcpyW(WCHAR* d, const WCHAR* s) { return wcscpy(d, s ? s : L""); }

char* CharLower(char* s) {
    if ((uintptr_t)s < 0x10000) return (char*)(uintptr_t)tolower((int)(uintptr_t)s); // single char form
    return _strlwr(s);
}
char* CharUpper(char* s) {
    if ((uintptr_t)s < 0x10000) return (char*)(uintptr_t)toupper((int)(uintptr_t)s);
    return _strupr(s);
}
DWORD CharLowerBuff(char* s, DWORD n) { for (DWORD i = 0; i < n; i++) s[i] = (char)tolower((unsigned char)s[i]); return n; }
DWORD CharUpperBuff(char* s, DWORD n) { for (DWORD i = 0; i < n; i++) s[i] = (char)toupper((unsigned char)s[i]); return n; }

// ================================================================= code pages
UINT GetACP() {
    static UINT cp = [] {
        const char* e = getenv("FF_CODEPAGE");
        unsigned v = e ? (unsigned)strtoul(e, NULL, 10) : 0;
        return v ? v : 1252u;
    }();
    return cp;
}
UINT GetOEMCP() { UINT a = GetACP(); return a == 1252 ? 437 : a; }
static UINT realCp(UINT cp) { return cp == CP_ACP ? GetACP() : cp == CP_OEMCP ? GetOEMCP() : cp; }

BOOL IsDBCSLeadByteEx(UINT cp, BYTE c) {
    switch (realCp(cp)) {
    case 932: return (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC);
    case 936: case 949: case 950: return c >= 0x81 && c <= 0xFE;
    default: return FALSE;
    }
}
BOOL IsDBCSLeadByte(BYTE c) { return IsDBCSLeadByteEx(CP_ACP, c); }

char* CharNextExA(WORD cp, const char* p, DWORD) {
    if (!p || !*p) return (char*)p;
    if (IsDBCSLeadByteEx(cp, (BYTE)*p) && p[1]) return (char*)p + 2;
    return (char*)p + 1;
}
char* CharPrevExA(WORD cp, const char* start, const char* p, DWORD) {
    if (!start || !p || p <= start) return (char*)start;
    const char* q = start;
    for (;;) {
        const char* n = CharNextExA(cp, q, 0);
        if (n >= p || n == q) return (char*)q;
        q = n;
    }
}
char* CharNext(const char* p) { return CharNextExA(CP_ACP, p, 0); }
char* CharPrev(const char* start, const char* p) { return CharPrevExA(CP_ACP, start, p, 0); }

// One cached iconv pair per thread and code page.
struct FFConv { UINT cp; iconv_t toW, fromW; };
static iconv_t convFor(UINT cp, bool toWide) {
    static thread_local FFConv cache[4] = {};
    static thread_local int next = 0;
    for (FFConv& c : cache)
        if (c.cp == cp && c.toW) return toWide ? c.toW : c.fromW;
    char name[32];
    if (cp == CP_UTF8) strcpy(name, "UTF-8");
    else if (cp == 20127) strcpy(name, "ASCII");
    else if (cp >= 28591 && cp <= 28599) snprintf(name, sizeof name, "ISO-8859-%u", cp - 28590);
    else snprintf(name, sizeof name, "CP%u", cp);
    iconv_t a = iconv_open("UTF-32LE", name), b = iconv_open(name, "UTF-32LE");
    if (a == (iconv_t)-1 || b == (iconv_t)-1) {
        if (a != (iconv_t)-1) iconv_close(a);
        if (b != (iconv_t)-1) iconv_close(b);
        return (iconv_t)-1;
    }
    FFConv& slot = cache[next++ & 3];
    if (slot.toW) { iconv_close(slot.toW); iconv_close(slot.fromW); }
    slot.cp = cp; slot.toW = a; slot.fromW = b;
    return toWide ? a : b;
}
static bool isDbcs(UINT cp) { return cp == 932 || cp == 936 || cp == 949 || cp == 950; }

static bool mbToWide(UINT cp, const char* src, size_t len, std::wstring& out) {
    out.clear();
    out.reserve(len);
    size_t i = 0;
    while (i < len && (unsigned char)src[i] < 0x80) out.push_back((wchar_t)(unsigned char)src[i++]);
    if (i == len) return true;
    iconv_t cd = convFor(cp, true);
    if (cd == (iconv_t)-1) return false;
    iconv(cd, NULL, NULL, NULL, NULL);
    char* in = (char*)src + i;
    size_t inLeft = len - i;
    while (inLeft) {
        wchar_t buf[256];
        char* o = (char*)buf;
        size_t oLeft = sizeof buf;
        size_t r = iconv(cd, &in, &inLeft, &o, &oLeft);
        out.append(buf, (size_t)((wchar_t*)o - buf));
        if (r == (size_t)-1 && errno != E2BIG) { // invalid or truncated sequence
            unsigned char c = (unsigned char)*in;
            out.push_back(!isDbcs(cp) && cp != CP_UTF8 ? (wchar_t)c : L'?'); // 1252's holes map 1:1 like Windows
            in++; inLeft--;
            iconv(cd, NULL, NULL, NULL, NULL);
        }
    }
    return true;
}

static bool wideToMb(UINT cp, const WCHAR* src, size_t len, std::string& out, char def, bool* usedDef) {
    out.clear();
    out.reserve(len * 2);
    size_t i = 0;
    while (i < len && (unsigned)src[i] < 0x80) out.push_back((char)src[i++]);
    if (i == len) return true;
    iconv_t cd = convFor(cp, false);
    if (cd == (iconv_t)-1) return false;
    iconv(cd, NULL, NULL, NULL, NULL);
    char* in = (char*)(src + i);
    size_t inLeft = (len - i) * sizeof(WCHAR);
    while (inLeft) {
        char buf[512];
        char* o = buf;
        size_t oLeft = sizeof buf;
        size_t r = iconv(cd, &in, &inLeft, &o, &oLeft);
        out.append(buf, (size_t)(o - buf));
        if (r == (size_t)-1 && errno != E2BIG) {
            WCHAR w = *(const WCHAR*)in;
            if (!isDbcs(cp) && cp != CP_UTF8 && (unsigned)w >= 0x80 && (unsigned)w < 0xA0) out.push_back((char)w);
            else { out.push_back(def); if (usedDef) *usedDef = true; }
            in += sizeof(WCHAR); inLeft -= sizeof(WCHAR);
            iconv(cd, NULL, NULL, NULL, NULL);
        }
    }
    return true;
}

int MultiByteToWideChar(UINT cp, DWORD, const char* src, int srcLen, WCHAR* dst, int dstLen) {
    if (!src || dstLen < 0 || (!dst && dstLen) || srcLen == 0) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    size_t len = srcLen < 0 ? strlen(src) + 1 : (size_t)srcLen;
    std::wstring w;
    if (!mbToWide(realCp(cp), src, len, w)) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    if (dstLen == 0) return (int)w.size();
    if ((int)w.size() > dstLen) { memcpy(dst, w.data(), (size_t)dstLen * sizeof(WCHAR)); SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    memcpy(dst, w.data(), w.size() * sizeof(WCHAR));
    return (int)w.size();
}

int WideCharToMultiByte(UINT cp, DWORD, const WCHAR* src, int srcLen, char* dst, int dstLen, const char* def, BOOL* usedDef) {
    if (!src || dstLen < 0 || (!dst && dstLen) || srcLen == 0) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    size_t len = srcLen < 0 ? wcslen(src) + 1 : (size_t)srcLen;
    std::string s;
    bool used = false;
    if (!wideToMb(realCp(cp), src, len, s, def ? *def : '?', &used)) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    if (usedDef) *usedDef = used;
    if (dstLen == 0) return (int)s.size();
    if ((int)s.size() > dstLen) { memcpy(dst, s.data(), (size_t)dstLen); SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    memcpy(dst, s.data(), s.size());
    return (int)s.size();
}

// ================================================================= time
static uint64_t nowNs() { return clock_gettime_nsec_np(CLOCK_MONOTONIC); }
// Milliseconds since boot like Windows, wrapping at 2^32. FF_TICK_START (decimal or 0x hex) makes
// the counter start at that value instead, e.g. FF_TICK_START=0xFFFFF000 wraps ~4 s after start.
DWORD GetTickCount() {
    static DWORD shift = [] {
        const char* e = getenv("FF_TICK_START");
        return e ? (DWORD)strtoul(e, NULL, 0) - (DWORD)(nowNs() / 1000000u) : 0u;
    }();
    return (DWORD)(nowNs() / 1000000u) + shift;
}
DWORD timeGetTime() { return GetTickCount(); }
UINT timeBeginPeriod(UINT) { return 0; }
UINT timeEndPeriod(UINT) { return 0; }
BOOL QueryPerformanceFrequency(LARGE_INTEGER* out) { out->QuadPart = 10000000; return TRUE; } // 100 ns, as Windows 10
BOOL QueryPerformanceCounter(LARGE_INTEGER* out) { out->QuadPart = (LONGLONG)(nowNs() / 100u); return TRUE; }
void Sleep(DWORD ms) {
    if (ms == 0) { sched_yield(); return; }
    struct timespec ts = { (time_t)(ms / 1000), (int)((ms % 1000) * 1000000) };
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {}
}

static const uint64_t kEpochDiff = 11644473600ull; // seconds 1601-01-01 .. 1970-01-01
static void tmToSystemTime(const struct tm& tm, int ms, SYSTEMTIME* st) {
    st->wYear = (WORD)(tm.tm_year + 1900); st->wMonth = (WORD)(tm.tm_mon + 1); st->wDayOfWeek = (WORD)tm.tm_wday;
    st->wDay = (WORD)tm.tm_mday; st->wHour = (WORD)tm.tm_hour; st->wMinute = (WORD)tm.tm_min;
    st->wSecond = (WORD)tm.tm_sec; st->wMilliseconds = (WORD)ms;
}
void GetLocalTime(SYSTEMTIME* st) {
    struct timeval tv; gettimeofday(&tv, NULL);
    time_t t = tv.tv_sec; struct tm tm; localtime_r(&t, &tm);
    tmToSystemTime(tm, (int)(tv.tv_usec / 1000), st);
}
void GetSystemTime(SYSTEMTIME* st) {
    struct timeval tv; gettimeofday(&tv, NULL);
    time_t t = tv.tv_sec; struct tm tm; gmtime_r(&t, &tm);
    tmToSystemTime(tm, (int)(tv.tv_usec / 1000), st);
}
static void setFt(FILETIME* ft, uint64_t v) { ft->dwLowDateTime = (DWORD)v; ft->dwHighDateTime = (DWORD)(v >> 32); }
static uint64_t getFt(const FILETIME* ft) { return ((uint64_t)ft->dwHighDateTime << 32) | ft->dwLowDateTime; }
void GetSystemTimeAsFileTime(FILETIME* ft) {
    struct timeval tv; gettimeofday(&tv, NULL);
    setFt(ft, ((uint64_t)tv.tv_sec + kEpochDiff) * 10000000u + (uint64_t)tv.tv_usec * 10u);
}
BOOL FileTimeToSystemTime(const FILETIME* ft, SYSTEMTIME* st) {
    uint64_t v = getFt(ft);
    time_t t = (time_t)((int64_t)(v / 10000000u) - (int64_t)kEpochDiff);
    struct tm tm;
    if (!gmtime_r(&t, &tm)) return FALSE;
    tmToSystemTime(tm, (int)((v / 10000u) % 1000u), st);
    return TRUE;
}
BOOL SystemTimeToFileTime(const SYSTEMTIME* st, FILETIME* ft) {
    if (st->wMonth < 1 || st->wMonth > 12 || st->wDay < 1 || st->wDay > 31 || st->wHour > 23 || st->wMinute > 59 ||
        st->wSecond > 59 || st->wMilliseconds > 999 || st->wYear < 1601) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    struct tm tm = {};
    tm.tm_year = st->wYear - 1900; tm.tm_mon = st->wMonth - 1; tm.tm_mday = st->wDay;
    tm.tm_hour = st->wHour; tm.tm_min = st->wMinute; tm.tm_sec = st->wSecond;
    int64_t t = (int64_t)timegm(&tm);
    setFt(ft, (uint64_t)(t + (int64_t)kEpochDiff) * 10000000u + st->wMilliseconds * 10000u);
    return TRUE;
}
BOOL FileTimeToLocalFileTime(const FILETIME* in, FILETIME* out) {
    uint64_t v = getFt(in);
    time_t t = (time_t)((int64_t)(v / 10000000u) - (int64_t)kEpochDiff);
    struct tm tm; localtime_r(&t, &tm);
    setFt(out, v + (uint64_t)((int64_t)tm.tm_gmtoff * 10000000));
    return TRUE;
}
LONG CompareFileTime(const FILETIME* a, const FILETIME* b) {
    uint64_t x = getFt(a), y = getFt(b);
    return x < y ? -1 : x > y ? 1 : 0;
}

// ================================================================= errors / debug
static thread_local DWORD t_lastError = 0;
DWORD GetLastError() { return t_lastError; }
void SetLastError(DWORD e) { t_lastError = e; }
// errno -> Win32 error code (shared with the other kernel files)
DWORD ff_win_error(int e) {
    switch (e) {
    case 0: return 0;
    case ENOENT: return ERROR_FILE_NOT_FOUND;
    case ENOTDIR: return ERROR_PATH_NOT_FOUND;
    case EACCES: case EPERM: case EROFS: return ERROR_ACCESS_DENIED;
    case EEXIST: return ERROR_ALREADY_EXISTS;
    case ENOTEMPTY: return ERROR_DIR_NOT_EMPTY;
    case EBADF: return ERROR_INVALID_HANDLE;
    case ENOMEM: return ERROR_NOT_ENOUGH_MEMORY;
    default: return ERROR_INVALID_PARAMETER;
    }
}
void OutputDebugString(const char* s) { if (s) { fputs(s, stderr); fflush(stderr); } }
void DebugBreak() { __builtin_debugtrap(); }
BOOL IsDebuggerPresent() { return FALSE; }
BOOL IsBadReadPtr(const void* p, UINT_PTR n) { return n && !p; }
BOOL IsBadWritePtr(void* p, UINT_PTR n) { return n && !p; }
BOOL IsBadStringPtr(const char* p, UINT_PTR n) { return n && !p; }
BOOL IsBadCodePtr(void* p) { return !p; }

// ================================================================= memory
// Global/Local/Heap blocks carry a 16-byte size header, so a "handle" is simply the pointer.
struct FFMem { size_t n, pad; };
static void* memNew(size_t n, bool zero) {
    FFMem* h = (FFMem*)(zero ? calloc(1, sizeof(FFMem) + n) : malloc(sizeof(FFMem) + n));
    if (!h) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    h->n = n;
    return h + 1;
}
static void* memResize(void* p, size_t n, bool zero) {
    if (!p) return memNew(n, zero);
    FFMem* h = (FFMem*)p - 1;
    size_t old = h->n;
    FFMem* nh = (FFMem*)realloc(h, sizeof(FFMem) + n);
    if (!nh) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    nh->n = n;
    if (zero && n > old) memset((char*)(nh + 1) + old, 0, n - old);
    return nh + 1;
}
static size_t memSize(const void* p) { return p ? ((const FFMem*)p - 1)->n : 0; }
static void memFree(void* p) { if (p) free((FFMem*)p - 1); }

HGLOBAL GlobalAlloc(UINT flags, SIZE_T n) { return memNew(n, flags & GMEM_ZEROINIT); }
HGLOBAL GlobalReAlloc(HGLOBAL h, SIZE_T n, UINT flags) { return (flags & 0x80 /*GMEM_MODIFY*/) ? h : memResize(h, n, flags & GMEM_ZEROINIT); }
HGLOBAL GlobalFree(HGLOBAL h) { memFree(h); return NULL; }
void* GlobalLock(HGLOBAL h) { return h; }
BOOL GlobalUnlock(HGLOBAL) { SetLastError(0); return FALSE; } // lock count reached zero
SIZE_T GlobalSize(HGLOBAL h) { return memSize(h); }
HLOCAL LocalAlloc(UINT flags, SIZE_T n) { return memNew(n, flags & LMEM_ZEROINIT); }
HLOCAL LocalFree(HLOCAL h) { memFree(h); return NULL; }
static char g_processHeap;
HANDLE GetProcessHeap() { return &g_processHeap; }
HANDLE HeapCreate(DWORD, SIZE_T, SIZE_T) { return &g_processHeap; } // ponytail: one malloc heap; HeapDestroy does not free
BOOL HeapDestroy(HANDLE) { return TRUE; }
void* HeapAlloc(HANDLE, DWORD flags, SIZE_T n) { return memNew(n, flags & HEAP_ZERO_MEMORY); }
void* HeapReAlloc(HANDLE, DWORD flags, void* p, SIZE_T n) { return memResize(p, n, flags & HEAP_ZERO_MEMORY); }
BOOL HeapFree(HANDLE, DWORD, void* p) { memFree(p); return TRUE; }
SIZE_T HeapSize(HANDLE, DWORD, const void* p) { return p ? memSize(p) : (SIZE_T)-1; }
void* VirtualAlloc(void* addr, SIZE_T n, DWORD type, DWORD) {
    if (addr && !(type & MEM_RESERVE)) return addr; // commit inside an earlier reservation
    void* p = NULL;
    if (posix_memalign(&p, 65536, n ? n : 1)) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    memset(p, 0, n);
    return p;
}
BOOL VirtualFree(void* addr, SIZE_T, DWORD type) { if (type & MEM_RELEASE) free(addr); return TRUE; }

void GlobalMemoryStatus(MEMORYSTATUS* ms) {
    SIZE_T total = (SIZE_T)sysconf(_SC_PHYS_PAGES) * (SIZE_T)getpagesize();
    ms->dwLength = sizeof(MEMORYSTATUS);
    ms->dwMemoryLoad = 50;
    ms->dwTotalPhys = total; ms->dwAvailPhys = total / 2; // ponytail: no mach host_statistics call; nothing reads it
    ms->dwTotalPageFile = total; ms->dwAvailPageFile = total / 2;
    ms->dwTotalVirtual = 0x7FFE0000; ms->dwAvailVirtual = 0x7FFE0000 / 2;
}

// ================================================================= system information
// Reported as Windows 7 SP1 (6.1.7601, NT). NeuzMsgProc.cpp enables FP exceptions unless the major
// version is 6, and that would be wrong here.
BOOL GetVersionEx(OSVERSIONINFO* vi) {
    if (!vi) return FALSE;
    vi->dwMajorVersion = 6; vi->dwMinorVersion = 1; vi->dwBuildNumber = 7601;
    vi->dwPlatformId = VER_PLATFORM_WIN32_NT;
    strcpy(vi->szCSDVersion, "Service Pack 1");
    return TRUE;
}
DWORD GetVersion() { return (7601u << 16) | (1u << 8) | 6u; }
void GetSystemInfo(SYSTEM_INFO* si) {
    memset(si, 0, sizeof *si);
    si->wProcessorArchitecture = 0; // the game was written for x86
    si->dwPageSize = (DWORD)getpagesize();
    si->lpMinimumApplicationAddress = (void*)0x10000;
    si->lpMaximumApplicationAddress = (void*)0x7FFEFFFF;
    int n = (int)sysconf(_SC_NPROCESSORS_ONLN);
    si->dwNumberOfProcessors = n > 0 ? (DWORD)n : 1;
    si->dwActiveProcessorMask = si->dwNumberOfProcessors >= 64 ? ~(DWORD_PTR)0 : (((DWORD_PTR)1 << si->dwNumberOfProcessors) - 1);
    si->dwProcessorType = 586;
    si->dwAllocationGranularity = 65536;
    si->wProcessorLevel = 6;
}
static BOOL copyName(const char* s, char* buf, DWORD* n, bool countNul) {
    DWORD len = (DWORD)strlen(s);
    if (!buf || !n || *n < len + 1) { if (n) *n = len + 1; SetLastError(countNul ? ERROR_INSUFFICIENT_BUFFER : ERROR_BUFFER_OVERFLOW); return FALSE; }
    memcpy(buf, s, len + 1);
    *n = countNul ? len + 1 : len;
    return TRUE;
}
BOOL GetComputerName(char* buf, DWORD* n) {
    char h[256] = "LOCALHOST";
    gethostname(h, sizeof h - 1);
    h[sizeof h - 1] = 0;
    char* dot = strchr(h, '.');
    if (dot) *dot = 0;
    h[MAX_COMPUTERNAME_LENGTH] = 0; // NetBIOS names: 15 chars, upper case
    _strupr(h);
    return copyName(h, buf, n, false);
}
BOOL GetUserName(char* buf, DWORD* n) {
    const char* u = getenv("USER");
    if (!u || !*u) u = getlogin();
    return copyName(u ? u : "user", buf, n, true);
}

// ================================================================= COM bits
HRESULT CoInitialize(void*) { return S_OK; }
HRESULT CoInitializeEx(void*, DWORD) { return S_OK; }
void CoUninitialize() {}
// The img package (compat/src/img_wic.cpp) overrides this weak fallback with the WIC factory and decoders.
extern "C" __attribute__((weak)) HRESULT ff_img_CoCreateInstance(REFCLSID, REFIID, void**) { return REGDB_E_CLASSNOTREG; }
HRESULT CoCreateInstance(REFCLSID clsid, IUnknown*, DWORD, REFIID iid, void** out) {
    if (out) *out = NULL;
    return ff_img_CoCreateInstance(clsid, iid, out);
}

// ================================================================= RECT helpers
BOOL SetRect(RECT* r, int l, int t, int rr, int b) { if (!r) return FALSE; r->left = l; r->top = t; r->right = rr; r->bottom = b; return TRUE; }
BOOL SetRectEmpty(RECT* r) { return SetRect(r, 0, 0, 0, 0); }
BOOL CopyRect(RECT* d, const RECT* s) { if (!d || !s) return FALSE; *d = *s; return TRUE; }
BOOL IsRectEmpty(const RECT* r) { return !r || r->right <= r->left || r->bottom <= r->top; }
BOOL PtInRect(const RECT* r, POINT p) { return r && p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom; }
BOOL OffsetRect(RECT* r, int dx, int dy) { if (!r) return FALSE; r->left += dx; r->right += dx; r->top += dy; r->bottom += dy; return TRUE; }
BOOL InflateRect(RECT* r, int dx, int dy) { if (!r) return FALSE; r->left -= dx; r->right += dx; r->top -= dy; r->bottom += dy; return TRUE; }
BOOL IntersectRect(RECT* d, const RECT* a, const RECT* b) {
    if (!d || !a || !b) return FALSE;
    RECT r = { max(a->left, b->left), max(a->top, b->top), min(a->right, b->right), min(a->bottom, b->bottom) };
    if (IsRectEmpty(&r)) { SetRectEmpty(d); return FALSE; }
    *d = r;
    return TRUE;
}
BOOL UnionRect(RECT* d, const RECT* a, const RECT* b) {
    if (!d || !a || !b) return FALSE;
    if (IsRectEmpty(a)) { if (IsRectEmpty(b)) { SetRectEmpty(d); return FALSE; } *d = *b; return TRUE; }
    if (IsRectEmpty(b)) { *d = *a; return TRUE; }
    RECT r = { min(a->left, b->left), min(a->top, b->top), max(a->right, b->right), max(a->bottom, b->bottom) };
    *d = r;
    return TRUE;
}
BOOL EqualRect(const RECT* a, const RECT* b) {
    return a && b && a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}

// ================================================================= locale bits
int GetDateFormat(LCID, DWORD flags, const SYSTEMTIME* st, const char* fmt, char* out, int n) {
    SYSTEMTIME now;
    if (!st) { GetLocalTime(&now); st = &now; }
    UINT cp = GetACP();
    if (!fmt) fmt = (flags & DATE_LONGDATE) ? (cp == 949 ? "yyyy-MM-dd" : "dddd, MMMM dd, yyyy")
                    : cp == 949 ? "yyyy-MM-dd" : (cp == 932 || cp == 936 || cp == 950) ? "yyyy/MM/dd" : "M/d/yyyy";
    static const char* const kDays[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char* const kMonths[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    std::string s;
    char b[16];
    for (const char* p = fmt; *p;) {
        char c = *p;
        int k = 1;
        while (p[k] == c) k++;
        if (c == 'y') { snprintf(b, sizeof b, k >= 3 ? "%04d" : k == 2 ? "%02d" : "%d", k >= 3 ? st->wYear : st->wYear % 100); s += b; }
        else if (c == 'M') {
            if (k >= 3) s += std::string(kMonths[(st->wMonth + 11) % 12]).substr(0, k == 3 ? 3 : std::string::npos);
            else { snprintf(b, sizeof b, k == 2 ? "%02d" : "%d", st->wMonth); s += b; }
        } else if (c == 'd') {
            if (k >= 3) s += std::string(kDays[st->wDayOfWeek % 7]).substr(0, k == 3 ? 3 : std::string::npos);
            else { snprintf(b, sizeof b, k == 2 ? "%02d" : "%d", st->wDay); s += b; }
        } else if (c == '\'') { // quoted literal
            const char* q = strchr(p + 1, '\'');
            s.append(p + 1, q ? (size_t)(q - p - 1) : strlen(p + 1));
            p = q ? q + 1 : p + strlen(p);
            continue;
        } else s.append(p, (size_t)k);
        p += k;
    }
    int need = (int)s.size() + 1;
    if (n == 0) return need;
    if (!out || n < need) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    memcpy(out, s.c_str(), (size_t)need);
    return need;
}

static unsigned int g_fpControl = 0x0009001F; // _CW_DEFAULT: every exception masked
unsigned int _controlfp(unsigned int value, unsigned int mask) {
    g_fpControl = (g_fpControl & ~mask) | (value & mask);
    return g_fpControl;
}
