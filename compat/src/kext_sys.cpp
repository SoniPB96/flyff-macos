// kext package: time zones, virtual memory and process information, Local/Global extras, CPU features,
// atoms, command line and environment, version check, exceptions, FormatMessage, console stubs.
// Compiled with the game's flags: never write `long`. Rules: compat/ff_api_kext.h. Test: tests/run_kext_test.sh.
#include "kext_native.h"
#include "kext_internal.h"
#include "ff_api_msvc.h" // ff_seh_active / ff_seh_raise (msvc package's __try emulation)

extern char** environ;
extern "C" char*** _NSGetArgv(void); // <crt_externs.h>
extern "C" int* _NSGetArgc(void);

// ================================================================= time
ULONGLONG GetTickCount64(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1000000u; }

static bool dstAt(time_t t) { struct tm tm; localtime_r(&t, &tm); return tm.tm_isdst > 0; }
static int32_t offsetAt(time_t t) { struct tm tm; localtime_r(&t, &tm); return (int32_t)tm.tm_gmtoff; }
static time_t utcDate(int y, int m, int d) { struct tm tm = {}; tm.tm_year = y - 1900; tm.tm_mon = m - 1; tm.tm_mday = d; return timegm(&tm); }
static int daysIn(int y, int m) { return (int)((utcDate(m == 12 ? y + 1 : y, m == 12 ? 1 : m + 1, 1) - utcDate(y, m, 1)) / 86400); }
// The transition at UTC instant t, as local wall time `off` seconds east, in day-in-month form.
static void ruleOf(time_t t, int32_t off, SYSTEMTIME* r) {
    time_t local = t + off;
    struct tm tm;
    gmtime_r(&local, &tm);
    memset(r, 0, sizeof *r);
    r->wMonth = (WORD)(tm.tm_mon + 1);
    r->wDayOfWeek = (WORD)tm.tm_wday;
    r->wDay = (WORD)(tm.tm_mday + 7 > daysIn(tm.tm_year + 1900, tm.tm_mon + 1) ? 5 : (tm.tm_mday - 1) / 7 + 1);
    r->wHour = (WORD)tm.tm_hour;
    r->wMinute = (WORD)tm.tm_min;
    r->wSecond = (WORD)tm.tm_sec;
}
static void putName(WCHAR* dst, const char* s) {
    std::wstring w = ff_kx_w(s ? s : "");
    wcsncpy(dst, w.c_str(), 31);
    dst[31] = 0;
}

DWORD GetTimeZoneInformation(LPTIME_ZONE_INFORMATION tz) {
    if (!tz) { SetLastError(ERROR_INVALID_PARAMETER); return TIME_ZONE_ID_INVALID; }
    memset(tz, 0, sizeof *tz);
    tzset();
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    int year = lt.tm_year + 1900;
    time_t toDst = 0, toStd = 0, prev = utcDate(year, 1, 1);
    for (int day = 1; day <= 366; day++) { // day steps, then bisect to the second
        time_t t = prev + 86400;
        if (dstAt(t) != dstAt(prev)) {
            time_t a = prev, b = t;
            bool d0 = dstAt(a);
            while (b - a > 1) { time_t m = a + (b - a) / 2; (dstAt(m) == d0 ? a : b) = m; }
            (d0 ? toStd : toDst) = b;
        }
        prev = t;
    }
    if (!toDst || !toStd) { // no daylight saving time this year
        tz->Bias = -offsetAt(now) / 60;
        putName(tz->StandardName, lt.tm_isdst > 0 ? tzname[1] : tzname[0]);
        putName(tz->DaylightName, tzname[1]);
        return TIME_ZONE_ID_UNKNOWN;
    }
    int32_t stdOff = offsetAt(toStd), dstOff = offsetAt(toDst);
    tz->Bias = -stdOff / 60;
    tz->StandardBias = 0;
    tz->DaylightBias = -(dstOff - stdOff) / 60;
    ruleOf(toDst, stdOff, &tz->DaylightDate); // expressed in the wall time before the change
    ruleOf(toStd, dstOff, &tz->StandardDate);
    struct tm a, b;
    localtime_r(&toStd, &a);
    localtime_r(&toDst, &b);
    putName(tz->StandardName, a.tm_zone);
    putName(tz->DaylightName, b.tm_zone);
    return lt.tm_isdst > 0 ? TIME_ZONE_ID_DAYLIGHT : TIME_ZONE_ID_STANDARD;
}

// The instant (as naive local seconds) a day-in-month or absolute rule names in `year`.
static time_t ruleInstant(const SYSTEMTIME& r, int year) {
    int day = r.wDay;
    if (!r.wYear) {
        struct tm tm;
        time_t first = utcDate(year, r.wMonth, 1);
        gmtime_r(&first, &tm);
        day = 1 + (r.wDayOfWeek - tm.tm_wday + 7) % 7 + (r.wDay - 1) * 7;
        while (day > daysIn(year, r.wMonth)) day -= 7;
    }
    return utcDate(year, r.wMonth, day) + r.wHour * 3600 + r.wMinute * 60 + r.wSecond;
}
static uint64_t ftOf(const FILETIME* f) { return ((uint64_t)f->dwHighDateTime << 32) | f->dwLowDateTime; }
static void setFt(FILETIME* f, uint64_t v) { f->dwLowDateTime = (DWORD)v; f->dwHighDateTime = (DWORD)(v >> 32); }

BOOL SystemTimeToTzSpecificLocalTime(const TIME_ZONE_INFORMATION* tz, const SYSTEMTIME* utc, LPSYSTEMTIME local) {
    FILETIME ft;
    if (!utc || !local || !SystemTimeToFileTime(utc, &ft)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    uint64_t v = ftOf(&ft);
    time_t t = (time_t)((int64_t)(v / 10000000u) - 11644473600ll);
    int64_t biasMin;
    if (!tz) biasMin = -offsetAt(t) / 60;
    else if (!tz->DaylightDate.wMonth || !tz->StandardDate.wMonth) biasMin = tz->Bias + tz->StandardBias;
    else {
        int year = utc->wYear;
        time_t start = ruleInstant(tz->DaylightDate, year) + (tz->Bias + tz->StandardBias) * 60; // local -> UTC
        time_t end = ruleInstant(tz->StandardDate, year) + (tz->Bias + tz->DaylightBias) * 60;
        bool dst = start < end ? (t >= start && t < end) : (t >= start || t < end); // southern hemisphere: wraps the year
        biasMin = tz->Bias + (dst ? tz->DaylightBias : tz->StandardBias);
    }
    setFt(&ft, v - (uint64_t)(biasMin * 60 * 10000000));
    return FileTimeToSystemTime(&ft, local);
}

BOOL LocalFileTimeToFileTime(const FILETIME* localFt, LPFILETIME utcFt) {
    if (!localFt || !utcFt) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    uint64_t v = ftOf(localFt);
    time_t local = (time_t)((int64_t)(v / 10000000u) - 11644473600ll);
    time_t guess = local - offsetAt(local);
    guess = local - offsetAt(guess); // second pass settles the offset near a transition
    setFt(utcFt, v - (uint64_t)((int64_t)offsetAt(guess) * 10000000));
    return TRUE;
}

// ================================================================= virtual memory
static DWORD winProt(int p) { // VM_PROT_* -> PAGE_*
    if (p & 4) return (p & 2) ? PAGE_EXECUTE_READWRITE : (p & 1) ? PAGE_EXECUTE_READ : PAGE_EXECUTE;
    return (p & 2) ? PAGE_READWRITE : (p & 1) ? PAGE_READONLY : PAGE_NOACCESS;
}
static int posixProt(DWORD p) {
    switch (p & 0xFF) {
    case PAGE_NOACCESS: return 0;
    case PAGE_READONLY: return 1;
    case PAGE_READWRITE: case PAGE_WRITECOPY: return 3;
    case PAGE_EXECUTE: return 4;
    case PAGE_EXECUTE_READ: return 5;
    case PAGE_EXECUTE_READWRITE: case PAGE_EXECUTE_WRITECOPY: return 7;
    default: return -1;
    }
}

SIZE_T VirtualQuery(LPCVOID addr, PMEMORY_BASIC_INFORMATION mbi, SIZE_T len) {
    if (!mbi || len < sizeof *mbi) { SetLastError(ERROR_BAD_LENGTH); return 0; }
    uint64_t page = ff_kx_page_size(), a = (uintptr_t)addr & ~(page - 1), base, size;
    int prot, maxprot, shared;
    int r = ff_kx_region(a, &base, &size, &prot, &maxprot, &shared);
    if (r) { SetLastError(ERROR_INVALID_PARAMETER); return 0; } // past the last mapping
    memset(mbi, 0, sizeof *mbi);
    mbi->BaseAddress = (PVOID)(uintptr_t)a;
    if (base > a || !maxprot) { // a hole below the next mapping, or __PAGEZERO
        mbi->RegionSize = (SIZE_T)(base > a ? base - a : base + size - a);
        mbi->State = MEM_FREE;
        mbi->Protect = PAGE_NOACCESS;
        return sizeof *mbi;
    }
    mbi->AllocationBase = (PVOID)(uintptr_t)base;
    mbi->AllocationProtect = prot ? winProt(prot) : PAGE_NOACCESS;
    mbi->RegionSize = (SIZE_T)(base + size - a);
    mbi->State = prot ? MEM_COMMIT : MEM_RESERVE;
    mbi->Protect = prot ? winProt(prot) : 0;
    mbi->Type = shared ? MEM_MAPPED : MEM_PRIVATE;
    return sizeof *mbi;
}

static bool pageRange(LPCVOID addr, SIZE_T n, uint64_t* a, uint64_t* end) {
    uint64_t page = ff_kx_page_size();
    *a = (uintptr_t)addr & ~(page - 1);
    *end = ((uintptr_t)addr + n + page - 1) & ~(page - 1);
    return *end > *a;
}
// mprotect; a writable+executable request that the kernel refuses is retried without execute.
static int protect(uint64_t a, uint64_t n, int p) {
    int e = ff_kx_protect(a, n, p);
    return e && (p & 6) == 6 ? ff_kx_protect(a, n, p & 3) : e;
}

// True if every page of [a, end) lies in a mapping whose protection (or maximum protection) has all
// bits of `need`. Holes, __PAGEZERO (maximum protection none) and anything past the last mapping fail.
static bool mappedWith(uint64_t a, uint64_t end, int need, bool useMax) {
    for (uint64_t at = a; at < end;) {
        uint64_t base, size;
        int prot, maxp, shared;
        if (ff_kx_region(at, &base, &size, &prot, &maxp, &shared) || base > at || ((useMax ? maxp : prot) & need) != need) return false;
        at = base + size;
    }
    return true;
}

BOOL VirtualProtect(LPVOID addr, SIZE_T size, DWORD newProt, PDWORD oldProt) {
    int p = posixProt(newProt);
    uint64_t a, end, base, sz;
    int cur, maxp, shared;
    if (p < 0 || !oldProt || !pageRange(addr, size, &a, &end)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (ff_kx_region(a, &base, &sz, &cur, &maxp, &shared) || base > a || !maxp || !mappedWith(a, end, 0, true)) {
        SetLastError(ERROR_INVALID_ADDRESS); // NULL, __PAGEZERO, holes: never handed to mprotect
        return FALSE;
    }
    *oldProt = winProt(cur);
    int e = (cur & 4) ? ff_kx_protect(a, end - a, p) : protect(a, end - a, p); // code pages never lose execute silently
    if (e) { SetLastError(e == EACCES || e == ENOTSUP || e == EPERM ? ERROR_ACCESS_DENIED : ERROR_INVALID_ADDRESS); return FALSE; }
    return TRUE;
}

// Client code may patch functions of modules the port does not have; it then passes NULL or a small offset. Every page is checked before anything is changed: such calls fail with ERROR_NOACCESS.
BOOL WriteProcessMemory(HANDLE process, LPVOID dst, LPCVOID src, SIZE_T n, SIZE_T* written) {
    if (written) *written = 0;
    if (process != GetCurrentProcess()) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (!n) return TRUE;
    uint64_t a, end, sa, send;
    if (!dst || !src || !pageRange(dst, n, &a, &end) || !pageRange(src, n, &sa, &send) || !mappedWith(a, end, 3, true) ||
        !mappedWith(sa, send, 1, false)) {
        SetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    struct Changed { uint64_t a, n; int prot; };
    std::vector<Changed> changed;
    bool ok = true;
    for (uint64_t at = a; at < end && ok;) {
        uint64_t base, size;
        int prot, maxp, shared;
        if (ff_kx_region(at, &base, &size, &prot, &maxp, &shared) || base > at) { ok = false; break; }
        uint64_t stop = base + size < end ? base + size : end;
        if ((prot & 3) != 3) {
            ok = protect(at, stop - at, prot | 3) == 0;
            if (ok) changed.push_back(Changed{ at, stop - at, prot });
        }
        at = stop;
    }
    if (ok) memmove(dst, src, n);
    for (const Changed& c : changed) ff_kx_protect(c.a, c.n, c.prot);
    if (!ok) { SetLastError(ERROR_NOACCESS); return FALSE; }
    if (written) *written = n;
    return TRUE;
}

BOOL K32GetProcessMemoryInfo(HANDLE process, PPROCESS_MEMORY_COUNTERS pmc, DWORD cb) {
    if (process != GetCurrentProcess()) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    if (!pmc || cb < sizeof(PROCESS_MEMORY_COUNTERS)) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    uint64_t resident, residentPeak, footprint, footprintPeak;
    uint32_t faults;
    if (ff_kx_task_memory(&resident, &residentPeak, &footprint, &footprintPeak, &faults)) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    bool ex = cb >= sizeof(PROCESS_MEMORY_COUNTERS_EX);
    memset(pmc, 0, ex ? sizeof(PROCESS_MEMORY_COUNTERS_EX) : sizeof(PROCESS_MEMORY_COUNTERS));
    pmc->cb = ex ? sizeof(PROCESS_MEMORY_COUNTERS_EX) : sizeof(PROCESS_MEMORY_COUNTERS);
    pmc->PageFaultCount = faults;
    pmc->WorkingSetSize = (SIZE_T)resident;
    pmc->PeakWorkingSetSize = (SIZE_T)residentPeak;
    pmc->PagefileUsage = (SIZE_T)footprint;
    pmc->PeakPagefileUsage = (SIZE_T)footprintPeak;
    if (ex) ((PROCESS_MEMORY_COUNTERS_EX*)pmc)->PrivateUsage = (SIZE_T)footprint;
    return TRUE;
}

// ================================================================= Local / Global / Heap extras (blocks of kernel_crt.cpp)
UINT GlobalFlags(HGLOBAL h) { return h ? 0 : GMEM_INVALID_HANDLE; }
HGLOBAL GlobalHandle(LPCVOID p) { return (HGLOBAL)p; }
HLOCAL LocalReAlloc(HLOCAL h, SIZE_T n, UINT flags) { return GlobalReAlloc(h, n, flags); } // same flag values
LPVOID LocalLock(HLOCAL h) { return h; }
BOOL LocalUnlock(HLOCAL) { SetLastError(0); return FALSE; } // lock count reached zero
BOOL HeapQueryInformation(HANDLE, HEAP_INFORMATION_CLASS cls, PVOID info, SIZE_T len, PSIZE_T ret) {
    if (cls != HeapCompatibilityInformation) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (ret) *ret = sizeof(ULONG);
    if (!info || len < sizeof(ULONG)) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    *(ULONG*)info = 2; // low-fragmentation heap
    return TRUE;
}

BOOL IsProcessorFeaturePresent(DWORD f) {
    switch (f) {
    case PF_COMPARE_EXCHANGE_DOUBLE: case PF_MMX_INSTRUCTIONS_AVAILABLE: case PF_RDTSC_INSTRUCTION_AVAILABLE:
    case PF_XMMI_INSTRUCTIONS_AVAILABLE: case PF_XMMI64_INSTRUCTIONS_AVAILABLE: case PF_SSE3_INSTRUCTIONS_AVAILABLE:
    case PF_SSSE3_INSTRUCTIONS_AVAILABLE: case PF_SSE4_1_INSTRUCTIONS_AVAILABLE: case PF_SSE4_2_INSTRUCTIONS_AVAILABLE:
    case PF_NX_ENABLED: case PF_COMPARE_EXCHANGE128: case PF_COMPARE64_EXCHANGE128:
    case PF_ARM_VFP_32_REGISTERS_AVAILABLE: case PF_ARM_NEON_INSTRUCTIONS_AVAILABLE: case PF_ARM_DIVIDE_INSTRUCTION_AVAILABLE:
    case PF_ARM_64BIT_LOADSTORE_ATOMIC: case PF_ARM_FMAC_INSTRUCTIONS_AVAILABLE: case PF_ARM_V8_INSTRUCTIONS_AVAILABLE:
    case PF_ARM_V8_CRYPTO_INSTRUCTIONS_AVAILABLE: case PF_ARM_V8_CRC32_INSTRUCTIONS_AVAILABLE:
    case PF_ARM_V81_ATOMIC_INSTRUCTIONS_AVAILABLE: case PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE:
    case PF_ARM_V83_JSCVT_INSTRUCTIONS_AVAILABLE: case PF_ARM_V83_LRCPC_INSTRUCTIONS_AVAILABLE:
        return TRUE;
    default:
        return FALSE;
    }
}

// ================================================================= atoms
static pthread_mutex_t g_atomLock = PTHREAD_MUTEX_INITIALIZER;
struct AtomEntry { std::string name; int refs; };
static std::vector<AtomEntry>& atomTable() { static std::vector<AtomEntry> v; return v; } // index i = atom 0xC000 + i

static bool intAtom(LPCSTR s, ATOM* out) { // MAKEINTATOM(n) or "#n"
    if (IS_INTRESOURCE(s)) { *out = (ATOM)(uintptr_t)s; return true; }
    if (s[0] != '#' || !s[1]) return false;
    unsigned v = 0;
    for (const char* p = s + 1; *p; p++) {
        if (!isdigit((unsigned char)*p) || (v = v * 10 + (unsigned)(*p - '0')) >= MAXINTATOM) return false;
    }
    *out = (ATOM)v;
    return true;
}
static ATOM atomFind(LPCSTR s, bool add) {
    if (!s) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    ATOM a;
    if (intAtom(s, &a)) {
        if (!a) SetLastError(ERROR_INVALID_PARAMETER);
        return a;
    }
    size_t len = strlen(s);
    if (!len || len > 255) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    pthread_mutex_lock(&g_atomLock);
    std::vector<AtomEntry>& t = atomTable();
    size_t i = 0, freeSlot = t.size();
    for (; i < t.size(); i++) {
        if (t[i].refs && strcasecmp(t[i].name.c_str(), s) == 0) break;
        if (!t[i].refs && freeSlot == t.size()) freeSlot = i;
    }
    ATOM r = 0;
    if (i < t.size()) { if (add) t[i].refs++; r = (ATOM)(MAXINTATOM + i); }
    else if (!add) SetLastError(ERROR_FILE_NOT_FOUND);
    else if (freeSlot >= 0x4000) SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    else {
        if (freeSlot == t.size()) t.push_back(AtomEntry());
        t[freeSlot].name = s;
        t[freeSlot].refs = 1;
        r = (ATOM)(MAXINTATOM + freeSlot);
    }
    pthread_mutex_unlock(&g_atomLock);
    return r;
}
ATOM GlobalAddAtomA(LPCSTR s) { return atomFind(s, true); }
ATOM GlobalFindAtomA(LPCSTR s) { return atomFind(s, false); }
ATOM GlobalDeleteAtom(ATOM a) {
    if (a < MAXINTATOM) return 0; // integer atoms are not stored
    pthread_mutex_lock(&g_atomLock);
    std::vector<AtomEntry>& t = atomTable();
    size_t i = a - MAXINTATOM;
    bool ok = i < t.size() && t[i].refs > 0;
    if (ok) --t[i].refs;
    pthread_mutex_unlock(&g_atomLock);
    if (!ok) { SetLastError(ERROR_INVALID_HANDLE); return a; }
    return 0;
}
UINT GlobalGetAtomNameA(ATOM a, LPSTR buf, int n) {
    std::string name;
    if (!a) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    if (a < MAXINTATOM) name = "#" + std::to_string(a);
    else {
        pthread_mutex_lock(&g_atomLock);
        size_t i = a - MAXINTATOM;
        if (i < atomTable().size() && atomTable()[i].refs) name = atomTable()[i].name;
        pthread_mutex_unlock(&g_atomLock);
        if (name.empty()) { SetLastError(ERROR_INVALID_HANDLE); return 0; }
    }
    if (!buf || n <= 0) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    size_t k = name.size() < (size_t)n - 1 ? name.size() : (size_t)n - 1; // truncated to the buffer
    memcpy(buf, name.data(), k);
    buf[k] = 0;
    return (UINT)k;
}
UINT GetAtomNameA(ATOM a, LPSTR buf, int n) { return GlobalGetAtomNameA(a, buf, n); }

// ================================================================= command line, startup info, environment
// Mirrors app_main.cpp: Finder's -psn_ argument is dropped, no arguments means "sunkist".
static const std::string& commandLine() {
    static const std::string s = [] {
        char exe[1024] = "";
        GetModuleFileName(NULL, exe, sizeof exe);
        std::string r = std::string("\"") + exe + "\"";
        int argc = *_NSGetArgc();
        char** argv = *_NSGetArgv();
        bool any = false;
        for (int i = 1; i < argc; i++) {
            if (strncmp(argv[i], "-psn_", 5) == 0) continue;
            std::string a = argv[i];
            any = true;
            if (!a.empty() && a.find_first_of(" \t\"") == std::string::npos) { r += " " + a; continue; }
            r += " \"";
            for (char c : a) { if (c == '"') r += '\\'; r += c; }
            r += '"';
        }
        if (!any) r += " sunkist";
        return r;
    }();
    return s;
}
LPSTR GetCommandLineA(void) { static std::string a = commandLine(); return &a[0]; }
LPWSTR GetCommandLineW(void) { static std::wstring w = ff_kx_w(commandLine().c_str()); return &w[0]; }

VOID GetStartupInfoA(LPSTARTUPINFOA si) {
    static std::string title = [] { char exe[1024] = ""; GetModuleFileName(NULL, exe, sizeof exe); return std::string(exe); }();
    memset(si, 0, sizeof *si);
    si->cb = sizeof *si;
    si->lpTitle = &title[0];
}
VOID GetStartupInfoW(LPSTARTUPINFOW si) {
    static std::wstring title = [] { char exe[1024] = ""; GetModuleFileName(NULL, exe, sizeof exe); return ff_kx_w(exe); }();
    memset(si, 0, sizeof *si);
    si->cb = sizeof *si;
    si->lpTitle = &title[0];
}

template <class C> static C* envBlock(std::basic_string<C> (*conv)(const char*)) {
    std::basic_string<C> b;
    for (char** e = environ; e && *e; e++) { b += conv(*e); b += C(0); }
    if (b.empty()) b += C(0);
    b += C(0);
    C* p = (C*)malloc(b.size() * sizeof(C));
    if (p) memcpy(p, b.data(), b.size() * sizeof(C));
    return p;
}
static std::string same(const char* s) { return s; }
static std::wstring wide(const char* s) { return ff_kx_w(s); }
LPCH GetEnvironmentStrings(void) { return envBlock<char>(same); }
LPWCH GetEnvironmentStringsW(void) { return envBlock<WCHAR>(wide); }
BOOL FreeEnvironmentStringsA(LPCH p) { free(p); return TRUE; }
BOOL FreeEnvironmentStringsW(LPWCH p) { free(p); return TRUE; }
BOOL SetEnvironmentVariableA(LPCSTR name, LPCSTR value) {
    if (!name || !*name || strchr(name + 1, '=')) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (value ? setenv(name, value, 1) : unsetenv(name)) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}
BOOL SetEnvironmentVariableW(LPCWSTR name, LPCWSTR value) {
    std::string n = ff_kx_u8(name), v = ff_kx_u8(value);
    return SetEnvironmentVariableA(name ? n.c_str() : NULL, value ? v.c_str() : NULL);
}
UINT GetProfileIntA(LPCSTR app, LPCSTR key, INT def) { return GetPrivateProfileInt(app, key, def, "C:\\Windows\\win.ini"); }
BOOL CreateProcessW(LPCWSTR app, LPWSTR cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL inherit, DWORD flags, LPVOID env,
                    LPCWSTR dir, LPSTARTUPINFOW, LPPROCESS_INFORMATION pi) {
    std::string a = ff_kx_u8(app), c = ff_kx_u8(cmd), d = ff_kx_u8(dir);
    STARTUPINFOA si = {};
    si.cb = sizeof si;
    return CreateProcess(app ? a.c_str() : NULL, cmd ? &c[0] : NULL, pa, ta, inherit, flags, env, dir ? d.c_str() : NULL, &si, pi);
}

// ================================================================= version check: Windows 10 22H2 workstation
ULONGLONG VerSetConditionMask(ULONGLONG mask, DWORD type, BYTE cond) {
    for (int i = 0; i < 8; i++)
        if (type & (1u << i)) mask |= (ULONGLONG)(cond & 7) << (i * 3);
    return mask;
}
static bool verCmp(int64_t diff, int cond) { // diff = system - requested
    switch (cond) {
    case VER_EQUAL: return diff == 0;
    case VER_GREATER: return diff > 0;
    case VER_GREATER_EQUAL: return diff >= 0;
    case VER_LESS: return diff < 0;
    case VER_LESS_EQUAL: return diff <= 0;
    default: return false;
    }
}
BOOL VerifyVersionInfoA(LPOSVERSIONINFOEXA vi, DWORD type, DWORDLONG mask) {
    if (!vi || !type || !mask) { SetLastError(ERROR_BAD_ARGUMENTS); return FALSE; }
    auto cond = [&](int bit) { return (int)((mask >> (bit * 3)) & 7); };
    // Major, minor and service pack form one version number: compared most significant first, with
    // the condition of the most significant part requested (IsWindows8Point1OrGreater must hold on 10.0).
    static const int bits[4] = { 1, 0, 5, 4 }; // VER_MAJORVERSION, MINORVERSION, SERVICEPACKMAJOR, SERVICEPACKMINOR
    const int64_t have[4] = { 10, 0, 0, 0 }, want[4] = { vi->dwMajorVersion, vi->dwMinorVersion, vi->wServicePackMajor, vi->wServicePackMinor };
    int c = 0;
    int64_t diff = 0;
    for (int k = 0; k < 4; k++) {
        if (!(type & (1u << bits[k]))) continue;
        if (!c) c = cond(bits[k]);
        if (!diff) diff = have[k] - want[k];
    }
    bool ok = !c || verCmp(diff, c);
    if (type & VER_BUILDNUMBER) ok = ok && verCmp(19045 - (int64_t)vi->dwBuildNumber, cond(2));
    if (type & VER_PLATFORMID) ok = ok && verCmp(VER_PLATFORM_WIN32_NT - (int64_t)vi->dwPlatformId, cond(3));
    if (type & VER_PRODUCT_TYPE) ok = ok && verCmp(VER_NT_WORKSTATION - (int64_t)vi->wProductType, cond(7));
    if (type & VER_SUITENAME) {
        const WORD suite = 0x0100; // VER_SUITE_SINGLEUSERTS
        ok = ok && (cond(6) == VER_AND ? (suite & vi->wSuiteMask) == vi->wSuiteMask : cond(6) == VER_OR && (suite & vi->wSuiteMask));
    }
    if (!ok) SetLastError(ERROR_OLD_WIN_VERSION);
    return ok;
}

// ================================================================= exceptions
static LPTOP_LEVEL_EXCEPTION_FILTER g_filter = NULL;
static UINT g_errorMode = 0;
LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER f) { return __atomic_exchange_n(&g_filter, f, __ATOMIC_ACQ_REL); }
LONG UnhandledExceptionFilter(struct _EXCEPTION_POINTERS* ep) {
    LPTOP_LEVEL_EXCEPTION_FILTER f = __atomic_load_n(&g_filter, __ATOMIC_ACQUIRE);
    LONG r = f ? f(ep) : EXCEPTION_CONTINUE_SEARCH;
    if (r == EXCEPTION_CONTINUE_SEARCH) {
        fprintf(stderr, "[kext] unhandled exception 0x%08X\n", ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0u);
        r = EXCEPTION_EXECUTE_HANDLER;
    }
    return r;
}
void RaiseException(DWORD code, DWORD flags, DWORD n, const ULONG_PTR* args) {
    struct ThreadName { DWORD dwType; LPCSTR szName; DWORD dwThreadID; DWORD dwFlags; }; // MSVC's THREADNAME_INFO
    if (code == 0x406D1388 && args && n * sizeof(ULONG_PTR) >= sizeof(ThreadName) && ((const ThreadName*)args)->dwType == 0x1000) {
        const ThreadName* t = (const ThreadName*)args;
        if (t->szName && (t->dwThreadID == (DWORD)-1 || t->dwThreadID == GetCurrentThreadId())) pthread_setname_np(t->szName);
        return;
    }
    if (ff_seh_active()) ff_seh_raise(code, flags, n, args); // inside an emulated __try: its __except sees it
    EXCEPTION_RECORD rec = {};
    rec.ExceptionCode = code;
    rec.ExceptionFlags = flags & EXCEPTION_NONCONTINUABLE;
    rec.ExceptionAddress = __builtin_return_address(0);
    rec.NumberParameters = n < EXCEPTION_MAXIMUM_PARAMETERS ? n : EXCEPTION_MAXIMUM_PARAMETERS;
    for (DWORD i = 0; args && i < rec.NumberParameters; i++) rec.ExceptionInformation[i] = args[i];
    CONTEXT ctx = {};
    EXCEPTION_POINTERS ep = { &rec, &ctx };
    if (UnhandledExceptionFilter(&ep) == EXCEPTION_CONTINUE_EXECUTION && !(flags & EXCEPTION_NONCONTINUABLE)) return;
    fprintf(stderr, "[kext] RaiseException(0x%08X): no structured exception handling on macOS, aborting\n", code);
    fflush(NULL);
    abort();
}
void RtlUnwind(PVOID, PVOID, PEXCEPTION_RECORD, PVOID) {
    fputs("[kext] RtlUnwind: no structured exception handling on macOS, aborting\n", stderr);
    fflush(NULL);
    abort();
}
UINT SetErrorMode(UINT mode) { return __atomic_exchange_n(&g_errorMode, mode, __ATOMIC_ACQ_REL); }

// ================================================================= FormatMessage
static const struct { DWORD id; const char* text; } kMessages[] = {
    { 0, "The operation completed successfully." },
    { 1, "Incorrect function." },
    { 2, "The system cannot find the file specified." },
    { 3, "The system cannot find the path specified." },
    { 4, "The system cannot open the file." },
    { 5, "Access is denied." },
    { 6, "The handle is invalid." },
    { 8, "Not enough memory resources are available to process this command." },
    { 14, "Not enough memory resources are available to complete this operation." },
    { 18, "There are no more files." },
    { 32, "The process cannot access the file because it is being used by another process." },
    { 33, "The process cannot access the file because another process has locked a portion of the file." },
    { 38, "Reached the end of the file." },
    { 50, "The request is not supported." },
    { 80, "The file exists." },
    { 87, "The parameter is incorrect." },
    { 109, "The pipe has been ended." },
    { 111, "The file name is too long." },
    { 112, "There is not enough space on the disk." },
    { 120, "This function is not supported on this system." },
    { 122, "The data area passed to a system call is too small." },
    { 123, "The filename, directory name, or volume label syntax is incorrect." },
    { 126, "The specified module could not be found." },
    { 127, "The specified procedure could not be found." },
    { 183, "Cannot create a file when that file already exists." },
    { 258, "The wait operation timed out." },
    { 259, "No more data is available." },
    { 995, "The I/O operation has been aborted because of either a thread exit or an application request." },
    { 997, "Overlapped I/O operation is in progress." },
    { 1167, "The device is not connected." },
    { 1400, "Invalid window handle." },
    { 10004, "A blocking operation was interrupted by a call to WSACancelBlockingCall." },
    { 10013, "An attempt was made to access a socket in a way forbidden by its access permissions." },
    { 10035, "A non-blocking socket operation could not be completed immediately." },
    { 10036, "A blocking operation is currently executing." },
    { 10038, "An operation was attempted on something that is not a socket." },
    { 10048, "Only one usage of each socket address (protocol/network address/port) is normally permitted." },
    { 10049, "The requested address is not valid in its context." },
    { 10050, "A socket operation encountered a dead network." },
    { 10051, "A socket operation was attempted to an unreachable network." },
    { 10053, "An established connection was aborted by the software in your host machine." },
    { 10054, "An existing connection was forcibly closed by the remote host." },
    { 10055, "An operation on a socket could not be performed because the system lacked sufficient buffer space or because a queue was full." },
    { 10057, "A request to send or receive data was disallowed because the socket is not connected and (when sending on a datagram socket using a sendto call) no address was supplied." },
    { 10060, "A connection attempt failed because the connected party did not properly respond after a period of time, or established connection failed because connected host has failed to respond." },
    { 10061, "No connection could be made because the target machine actively refused it." },
    { 10065, "A socket operation was attempted to an unreachable host." },
    { 11001, "No such host is known." },
};
static_assert(sizeof(va_list) == sizeof(char*), "Apple arm64: va_list is a pointer to 8-byte argument slots");

DWORD FormatMessageA(DWORD flags, LPCVOID source, DWORD id, DWORD, LPSTR buffer, DWORD n, va_list* args) {
    std::string text;
    if (flags & FORMAT_MESSAGE_FROM_STRING) {
        if (!source) { SetLastError(ERROR_INVALID_PARAMETER); return 0; }
        text = (const char*)source;
    } else if (flags & FORMAT_MESSAGE_FROM_SYSTEM) { // a module (FROM_HMODULE) has no message table: system next
        for (const auto& m : kMessages) if (m.id == id) text = std::string(m.text) + "\r\n";
        if (text.empty()) { SetLastError(ERROR_MR_MID_NOT_FOUND); return 0; }
    } else {
        SetLastError(flags & FORMAT_MESSAGE_FROM_HMODULE ? ERROR_RESOURCE_TYPE_NOT_FOUND : ERROR_INVALID_PARAMETER);
        return 0;
    }
    // Argument i (0-based): an array of DWORD_PTR, or the caller's va_list read as 8-byte slots.
    auto arg = [&](int i) -> uint64_t {
        if (!args) return 0;
        if (flags & FORMAT_MESSAGE_ARGUMENT_ARRAY) return ((const DWORD_PTR*)args)[i];
        const char* slots;
        memcpy(&slots, args, sizeof slots);
        uint64_t v;
        memcpy(&v, slots + 8 * i, 8);
        return v;
    };
    bool ignoreInserts = (flags & FORMAT_MESSAGE_IGNORE_INSERTS) != 0, noBreaks = (flags & FORMAT_MESSAGE_MAX_WIDTH_MASK) != 0;
    std::string out;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (noBreaks && (c == '\r' || c == '\n')) { // the text's own line breaks become one space
            while (i + 1 < text.size() && (text[i + 1] == '\r' || text[i + 1] == '\n')) i++;
            out += ' ';
            continue;
        }
        if (c != '%' || i + 1 >= text.size()) { out += c; continue; }
        char d = text[++i];
        if (d == '0') break;
        if (d < '1' || d > '9') { out += d == 'n' ? "\r\n" : d == 'r' ? "\r" : d == 't' ? "\t" : std::string(1, d); continue; }
        size_t start = i - 1;
        int idx = d - '0';
        if (i + 1 < text.size() && isdigit((unsigned char)text[i + 1])) idx = idx * 10 + (text[++i] - '0');
        std::string fmt = "s";
        if (i + 1 < text.size() && text[i + 1] == '!') {
            size_t e = text.find('!', i + 2);
            if (e != std::string::npos) { fmt = text.substr(i + 2, e - i - 2); i = e; }
        }
        if (ignoreInserts) { out += text.substr(start, i + 1 - start); continue; }
        uint64_t v = arg(idx - 1);
        char conv = fmt.empty() ? 's' : fmt.back(), tmp[512];
        std::string f = "%" + fmt;
        if (strchr("eEfgGaA", conv)) { double dv; memcpy(&dv, &v, sizeof dv); snprintf(tmp, sizeof tmp, f.c_str(), dv); }
        else if (conv == 's' || conv == 'S') snprintf(tmp, sizeof tmp, f.c_str(), (const void*)(uintptr_t)v);
        else snprintf(tmp, sizeof tmp, f.c_str(), v);
        out += tmp;
    }
    if (flags & FORMAT_MESSAGE_ALLOCATE_BUFFER) {
        size_t size = out.size() + 1 > n ? out.size() + 1 : n;
        char* p = (char*)LocalAlloc(LMEM_FIXED, size);
        if (!p) return 0;
        memcpy(p, out.c_str(), out.size() + 1);
        *(LPSTR*)buffer = p;
        return (DWORD)out.size();
    }
    if (!buffer || out.size() + 1 > n) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    memcpy(buffer, out.c_str(), out.size() + 1);
    return (DWORD)out.size();
}

// ================================================================= console
BOOL GetConsoleMode(HANDLE, LPDWORD) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
UINT GetConsoleOutputCP(void) { return CP_UTF8; }
BOOL ReadConsoleW(HANDLE, LPVOID, DWORD, LPDWORD read, LPVOID) {
    if (read) *read = 0;
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}
BOOL WriteConsoleW(HANDLE h, const VOID* buf, DWORD n, LPDWORD written, LPVOID) {
    std::string s = ff_kx_u8((LPCWSTR)buf, (int)n);
    DWORD put = 0;
    BOOL ok = WriteFile(h, s.data(), (DWORD)s.size(), &put, NULL);
    if (written) *written = ok ? n : 0;
    return ok;
}
BOOL SetConsoleCtrlHandler(PHANDLER_ROUTINE, BOOL) { return TRUE; }
BOOL SetStdHandle(DWORD which, HANDLE h) {
    int target = which == STD_INPUT_HANDLE ? 0 : which == STD_OUTPUT_HANDLE ? 1 : which == STD_ERROR_HANDLE ? 2 : -1;
    int fd = ff_handle_fd(h);
    if (target < 0 || fd < 0) { SetLastError(target < 0 ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE); return FALSE; }
    if (fd != target && dup2(fd, target) < 0) { SetLastError(ff_win_error(errno)); return FALSE; }
    return TRUE;
}
void OutputDebugStringW(LPCWSTR s) { OutputDebugString(ff_kx_u8(s).c_str()); }
