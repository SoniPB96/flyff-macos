// Small pieces declared in ff_win32_api.h / ff_afx.h that belong to no bigger package:
// process creation (always fails), national-language helpers, CFile::GetStatus, COleDateTime.
#include "ff_prefix.h"

static std::string ff_native_path(const char* p) {
    std::string s(p ? p : "");
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

// ---------------------------------------------------------------- pointers in 32-bit fields
// ponytail: entries are never removed (one per distinct address ever stored, 16 bytes each). Add
// reference counting only if a profile shows the table growing without bound.
static pthread_mutex_t g_p2dLock = PTHREAD_MUTEX_INITIALIZER;
static std::map<const void*, uint32_t>* g_p2d;
static std::vector<const void*>* g_d2p;
static const uint32_t FF_ID_BASE = 0x7F000000u, FF_ID_STEP = 4;   // ids look like aligned addresses, never 0 or -1

uint32_t ff_p2d(const void* p) {
    uintptr_t v = (uintptr_t)p;
    if (v <= 0xFFFFFFFFu) return (uint32_t)v;          // an integer parked in a pointer
    pthread_mutex_lock(&g_p2dLock);
    if (!g_p2d) { g_p2d = new std::map<const void*, uint32_t>; g_d2p = new std::vector<const void*>; }
    uint32_t& id = (*g_p2d)[p];
    if (!id) { id = FF_ID_BASE + (uint32_t)g_d2p->size() * FF_ID_STEP; g_d2p->push_back(p); }
    uint32_t r = id;
    pthread_mutex_unlock(&g_p2dLock);
    return r;
}
void* ff_d2p(uint32_t d) {
    void* r = (void*)(uintptr_t)d;                       // not one of ours: hand the integer back unchanged
    pthread_mutex_lock(&g_p2dLock);
    if (g_d2p && d >= FF_ID_BASE && (d - FF_ID_BASE) % FF_ID_STEP == 0 && (d - FF_ID_BASE) / FF_ID_STEP < g_d2p->size())
        r = (void*)(*g_d2p)[(d - FF_ID_BASE) / FF_ID_STEP];
    pthread_mutex_unlock(&g_p2dLock);
    return r;
}

// ---------------------------------------------------------------- Windows data widths
std::wstring ff_Utf16ToWide(const void* utf16le) {
    const unsigned char* b = (const unsigned char*)utf16le;
    std::wstring out;
    for (;; b += 2) {
        uint32_t u = (uint32_t)b[0] | ((uint32_t)b[1] << 8);
        if (!u) break;
        if (u >= 0xD800 && u <= 0xDBFF) {                       // surrogate pair
            uint32_t lo = (uint32_t)b[2] | ((uint32_t)b[3] << 8);
            if (lo >= 0xDC00 && lo <= 0xDFFF) { u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00); b += 2; }
        }
        out.push_back((wchar_t)u);
    }
    return out;
}

// Index entry: short nameLen | name | int size | time_t stamp | int offset.
static bool ff_res_index_ok(const char* h, int headerSize, int n, int pos, int timeSize) {
    for (int i = 0; i < n; i++) {
        short nameLen;
        if (pos + 2 > headerSize) return false;
        memcpy(&nameLen, h + pos, 2); pos += 2;
        if (nameLen <= 0 || nameLen >= 256 || pos + nameLen + 4 + timeSize + 4 > headerSize) return false;
        for (int k = 0; k < nameLen; k++) if ((unsigned char)h[pos + k] < 0x20) return false;   // names are text
        pos += nameLen;
        int size, offset;
        memcpy(&size, h + pos, 4); memcpy(&offset, h + pos + 4 + timeSize, 4);
        if (size < 0 || offset < 0) return false;
        pos += 4 + timeSize + 4;
    }
    return true;
}
int ff_ResTimeSize(const char* header, int headerSize, int fileCount, int pos) {
    bool ok4 = ff_res_index_ok(header, headerSize, fileCount, pos, 4);
    bool ok8 = ff_res_index_ok(header, headerSize, fileCount, pos, 8);
    return (ok8 && !ok4) ? 8 : 4;
}

// ---------------------------------------------------------------- processes
// The game only starts Windows programs (Internet Explorer, the patcher); neither exists here.
BOOL CreateProcess(const char*, char*, SECURITY_ATTRIBUTES*, SECURITY_ATTRIBUTES*, BOOL, DWORD, void*, const char*, STARTUPINFO*,
                   PROCESS_INFORMATION* pi) {
    if (pi) memset(pi, 0, sizeof(*pi));
    SetLastError(ERROR_FILE_NOT_FOUND);
    return FALSE;
}

// OpenMutex, _controlfp and GetDateFormat live in the kernel package (kernel_handles.cpp / kernel_crt.cpp).
unsigned int _clearfp() { return 0; }
MMRESULT timeGetDevCaps(TIMECAPS* caps, UINT size) {
    if (!caps || size < sizeof(TIMECAPS)) return 1;
    caps->wPeriodMin = 1; caps->wPeriodMax = 1000000;
    return TIMERR_NOERROR;
}
BOOL AfxExtractSubString(CString& rString, const char* full, int iSubString, char chSep) {
    if (!full) return FALSE;
    while (iSubString--) {
        full = strchr(full, chSep);
        if (!full) { rString.Empty(); return FALSE; }
        full++;
    }
    const char* end = strchr(full, chSep);
    rString = CString(full, end ? (int)(end - full) : (int)strlen(full));
    return TRUE;
}

// ---------------------------------------------------------------- national language support
int CompareString(LCID, DWORD flags, const char* a, int na, const char* b, int nb) {
    if (!a || !b) return 0;
    std::string sa(a, na < 0 ? strlen(a) : (size_t)na), sb(b, nb < 0 ? strlen(b) : (size_t)nb);
    int r = (flags & NORM_IGNORECASE) ? strcasecmp(sa.c_str(), sb.c_str()) : strcmp(sa.c_str(), sb.c_str());
    return r < 0 ? CSTR_LESS_THAN : r > 0 ? CSTR_GREATER_THAN : CSTR_EQUAL;
}

// ponytail: the language id follows the code page only (1252 -> English). Add a table from FF_LANG
// if a localised client needs LOCALE_SABBREVLANGNAME or the default language id to say something else.
static LANGID ff_langid() {
    switch (GetACP()) {
        case 949: return 0x0412;  // Korean
        case 932: return 0x0411;  // Japanese
        case 936: return 0x0804;  // Chinese (simplified)
        case 950: return 0x0404;  // Chinese (traditional)
        default: return 0x0409;   // English (US)
    }
}
LANGID GetUserDefaultLangID() { return ff_langid(); }
LANGID GetSystemDefaultLangID() { return ff_langid(); }
LCID GetUserDefaultLCID() { return ff_langid(); }
LCID GetSystemDefaultLCID() { return ff_langid(); }

int GetLocaleInfo(LCID lcid, LCTYPE type, char* buf, int n) {
    char tmp[32] = "";
    WORD lang = (WORD)(lcid & 0x3ff);  // primary language
    if (lcid == LOCALE_USER_DEFAULT || lcid == LOCALE_SYSTEM_DEFAULT) lang = ff_langid() & 0x3ff;
    switch (type) {
        case LOCALE_SABBREVLANGNAME:
            strcpy(tmp, lang == 0x12 ? "KOR" : lang == 0x11 ? "JPN" : lang == 0x04 ? ((lcid & 0xffff) == 0x0404 ? "CHT" : "CHS") : "ENU");
            break;
        case LOCALE_IDEFAULTANSICODEPAGE: snprintf(tmp, sizeof tmp, "%u", GetACP()); break;
        case LOCALE_ILANGUAGE: snprintf(tmp, sizeof tmp, "%04x", (unsigned)(lcid & 0xffff)); break;
        default: return 0;
    }
    int need = (int)strlen(tmp) + 1;
    if (n == 0) return need;
    if (n < need) return 0;
    memcpy(buf, tmp, (size_t)need);
    return need;
}

static int ff_format_time(const SYSTEMTIME* st, const char* fmt, char* out, int n) {
    SYSTEMTIME now;
    if (!st) { GetLocalTime(&now); st = &now; }
    struct tm t;
    memset(&t, 0, sizeof t);
    t.tm_year = st->wYear - 1900; t.tm_mon = st->wMonth - 1; t.tm_mday = st->wDay;
    t.tm_hour = st->wHour; t.tm_min = st->wMinute; t.tm_sec = st->wSecond; t.tm_wday = st->wDayOfWeek;
    char tmp[128];
    size_t len = strftime(tmp, sizeof tmp, fmt, &t);
    if (n == 0) return (int)len + 1;
    if ((int)len + 1 > n) return 0;
    memcpy(out, tmp, len + 1);
    return (int)len + 1;
}
// ponytail: custom picture strings (the `fmt` argument) are not parsed; the game passes NULL.
int GetTimeFormat(LCID, DWORD, const SYSTEMTIME* st, const char*, char* out, int n) {
    return ff_format_time(st, "%H:%M:%S", out, n);
}

// ---------------------------------------------------------------- CFile::GetStatus
BOOL CFile::GetStatus(const char* name, CFileStatus& status) {
    struct stat sb;
    std::string p = ff_native_path(name);
    if (stat(p.c_str(), &sb) != 0) return FALSE;
    status.m_ctime = CTime(sb.st_ctime);
    status.m_mtime = CTime(sb.st_mtime);
    status.m_atime = CTime(sb.st_atime);
    status.m_size = sb.st_size;
    status.m_attribute = S_ISDIR(sb.st_mode) ? 0x10 : 0;
    strlcpy(status.m_szFullName, name, sizeof status.m_szFullName);
    return TRUE;
}

// ---------------------------------------------------------------- COleDateTime
// days from 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's algorithm)
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}
static void civil_from_days(int64_t z, int& y, int& m, int& d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = (int)(doy - (153 * mp + 2) / 5 + 1);
    m = (int)(mp < 10 ? mp + 3 : mp - 9);
    y = (int)(yoe + era * 400 + (m <= 2));
}
static const int64_t OLE_EPOCH_OFFSET = 25569;  // days between 1899-12-30 and 1970-01-01

int COleDateTime::SetDateTime(int y, int mo, int d, int h, int mi, int s) {
    m_dt = (double)(days_from_civil(y, (unsigned)mo, (unsigned)d) + OLE_EPOCH_OFFSET) + (h * 3600 + mi * 60 + s) / 86400.0;
    return 0;
}
void COleDateTime::GetParts(int& y, int& mo, int& d, int& h, int& mi, int& s) const {
    double days = floor(m_dt);
    int secs = (int)((m_dt - days) * 86400.0 + 0.5);
    if (secs >= 86400) { secs -= 86400; days += 1; }
    civil_from_days((int64_t)days - OLE_EPOCH_OFFSET, y, mo, d);
    h = secs / 3600; mi = secs / 60 % 60; s = secs % 60;
}
COleDateTime& COleDateTime::operator=(time_t t) {
    struct tm lt;
    localtime_r(&t, &lt);
    SetDateTime(lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec);
    return *this;
}
CString COleDateTime::Format(const char* fmt) const {
    struct tm t;
    memset(&t, 0, sizeof t);
    int y, mo, d, h, mi, s;
    GetParts(y, mo, d, h, mi, s);
    t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = mi; t.tm_sec = s;
    t.tm_wday = (int)((((int64_t)floor(m_dt) - OLE_EPOCH_OFFSET) % 7 + 11) % 7);  // 1970-01-01 was a Thursday
    char buf[128];
    strftime(buf, sizeof buf, fmt ? fmt : "%m/%d/%Y %H:%M:%S", &t);
    return CString(buf);
}

// Self-check, run by tests/run_core_test.sh (build with -DFF_CORE_EXTRA_TEST).
#ifdef FF_CORE_EXTRA_TEST
int main() {
    COleDateTime a(2000, 1, 1, 0, 0, 0);
    assert(a.m_dt == 36526.0);                         // well-known OLE value for 2000-01-01
    COleDateTime b(2026, 12, 19, 13, 7, 53);
    assert(b.GetYear() == 2026 && b.GetMonth() == 12 && b.GetDay() == 19);
    assert(b.GetHour() == 13 && b.GetMinute() == 7 && b.GetSecond() == 53);
    assert(strcmp(b.Format("%Y-%m-%d %H:%M:%S %a"), "2026-12-19 13:07:53 Sat") == 0);
    COleDateTimeSpan s1(3, 12, 0, 0), s2(1, 0, 0, 0);
    assert((s1 - s2).GetTotalDays() == 2.5 && (s1 - s2).GetDays() == 2 && (s1 - s2).GetHours() == 12);
    assert(CompareString(0, NORM_IGNORECASE, "ABC", -1, "abc", -1) == CSTR_EQUAL);
    assert(CompareString(0, 0, "abcX", 3, "abd", -1) == CSTR_LESS_THAN);
    char buf[16];
    assert(GetLocaleInfo(MAKELCID(0x0412, SORT_DEFAULT), LOCALE_SABBREVLANGNAME, buf, sizeof buf) == 4 && !strcmp(buf, "KOR"));
    int local = 0; int* heap = new int(7);
    uint32_t idL = FF_P2D(&local), idH = FF_P2D(heap);
    assert(idL != idH && idL >= 0x7F000000u && FF_P2D(&local) == idL);          // stable, distinct
    assert(FF_D2P(idL) == &local && *(int*)FF_D2P(idH) == 7);                   // round trip
    assert(FF_D2P(0) == NULL && FF_P2D((int*)NULL) == 0);
    assert(FF_P2D((void*)(uintptr_t)1234) == 1234 && FF_D2P(1234) == (void*)(uintptr_t)1234);   // parked integers
    assert(FF_P2D(FF_D2P(0xFFFFFFFFu)) == 0xFFFFFFFFu);
    {   // .res index with two entries, built once with 4-byte and once with 8-byte stamps
        for (int ts = 4; ts <= 8; ts += 4) {
            std::string h(9, 'v');                       // 7 bytes version + short count (not parsed here)
            const char* names[2] = {"model\\a.o3d", "b.tga"};
            for (int i = 0; i < 2; i++) {
                short nl = (short)strlen(names[i]); int size = 100 + i, off = 4096 * (i + 1); int64_t stamp = 0x5F000000 + i;
                h.append((char*)&nl, 2); h.append(names[i], (size_t)nl); h.append((char*)&size, 4);
                h.append((char*)&stamp, (size_t)ts); h.append((char*)&off, 4);
            }
            assert(ff_ResTimeSize(h.data(), (int)h.size(), 2, 9) == ts);
        }
        const unsigned char u16[] = {'A', 0, 0xE4, 0, 0x00, 0xAC, 0x3D, 0xD8, 0x00, 0xDE, 0, 0};   // A, a-umlaut, U+AC00, U+1F600
        std::wstring w = ff_Utf16ToWide(u16);
        assert(w.size() == 4 && w[0] == L'A' && w[1] == 0xE4 && w[2] == 0xAC00 && w[3] == 0x1F600);
    }
    CString f;
    assert(AfxExtractSubString(f, "a|bc||d", 1, '|') && f == "bc");
    assert(AfxExtractSubString(f, "a|bc||d", 2, '|') && f.IsEmpty());
    assert(AfxExtractSubString(f, "a|bc||d", 3, '|') && f == "d" && !AfxExtractSubString(f, "a|bc||d", 4, '|'));
    puts("core_extra: all checks passed");
    return 0;
}
#endif
