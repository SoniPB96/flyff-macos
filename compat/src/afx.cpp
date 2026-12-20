// Kernel package: the non-inline members of the MFC utility classes declared in ff_afx.h.
// Compiled with the game's flags (tools/cc.sh): `long` is int here, never write it.
#undef vsnprintf

// ================================================================= CString
CString::CString(const wchar_t* ws) : m_p(Nil()), m_len(0), m_cap(0) {
    if (!ws || !*ws) return;
    int n = WideCharToMultiByte(CP_ACP, 0, ws, -1, NULL, 0, NULL, NULL); // includes the terminator
    if (n <= 1) return;
    Reserve(n - 1, false);
    WideCharToMultiByte(CP_ACP, 0, ws, -1, m_p, n, NULL, NULL);
    m_len = n - 1;
}

void CString::FormatV(const char* fmt, va_list ap) {
    char tmp[2048], buf[512];
    const char* f = ff_msfmt(fmt ? fmt : "", tmp, sizeof tmp);
    va_list a2;
    va_copy(a2, ap);
    int n = vsnprintf(buf, sizeof buf, f, a2);
    va_end(a2);
    if (n < 0) { Empty(); return; }
    if (n < (int)sizeof buf) { Assign(buf, n); return; } // via a separate buffer: arguments may alias *this
    std::string big((size_t)n + 1, '\0');
    vsnprintf(&big[0], big.size(), f, ap);
    Assign(big.data(), n);
}

BOOL CString::LoadString(UINT id) {
    char buf[4096];
    int n = ::LoadString(GetModuleHandle(NULL), id, buf, sizeof buf);
    if (n <= 0) return FALSE;
    Assign(buf, n);
    return TRUE;
}

// ================================================================= CTimeSpan / CTime
CString CTimeSpan::Format(const char* fmt) const {
    CString r;
    char b[32];
    for (const char* p = fmt ? fmt : ""; *p; p++) {
        if (*p != '%') { r += *p; continue; }
        switch (*++p) {
        case '%': r += '%'; break;
        case 'D': snprintf(b, sizeof b, "%lld", (int64_t)GetDays()); r += b; break;
        case 'H': snprintf(b, sizeof b, "%02d", GetHours()); r += b; break;
        case 'M': snprintf(b, sizeof b, "%02d", GetMinutes()); r += b; break;
        case 'S': snprintf(b, sizeof b, "%02d", GetSeconds()); r += b; break;
        case 0: return r;
        default: break; // MFC drops unknown specifiers
        }
    }
    return r;
}

static time_t localTime(int y, int mo, int d, int h, int mi, int s, int dst) {
    struct tm tm = {};
    tm.tm_year = y - 1900; tm.tm_mon = mo - 1; tm.tm_mday = d;
    tm.tm_hour = h; tm.tm_min = mi; tm.tm_sec = s; tm.tm_isdst = dst < 0 ? -1 : dst;
    return mktime(&tm);
}
CTime::CTime(int y, int mo, int d, int h, int mi, int s, int dst) : m_time(localTime(y, mo, d, h, mi, s, dst)) {}
CTime::CTime(const SYSTEMTIME& st, int dst)
    : m_time(localTime(st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, dst)) {}
CTime::CTime(const FILETIME& ft, int)
    : m_time((time_t)((int64_t)((((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000u) - 11644473600ll)) {}

struct tm* CTime::GetLocalTm(struct tm* out) const {
    static thread_local struct tm t;
    return localtime_r(&m_time, out ? out : &t);
}
struct tm* CTime::GetGmtTm(struct tm* out) const {
    static thread_local struct tm t;
    return gmtime_r(&m_time, out ? out : &t);
}
int CTime::GetYear() const { return GetLocalTm()->tm_year + 1900; }
int CTime::GetMonth() const { return GetLocalTm()->tm_mon + 1; }
int CTime::GetDay() const { return GetLocalTm()->tm_mday; }
int CTime::GetHour() const { return GetLocalTm()->tm_hour; }
int CTime::GetMinute() const { return GetLocalTm()->tm_min; }
int CTime::GetSecond() const { return GetLocalTm()->tm_sec; }
int CTime::GetDayOfWeek() const { return GetLocalTm()->tm_wday + 1; }
BOOL CTime::GetAsSystemTime(SYSTEMTIME& st) const {
    struct tm tm;
    if (!GetLocalTm(&tm)) return FALSE;
    st.wYear = (WORD)(tm.tm_year + 1900); st.wMonth = (WORD)(tm.tm_mon + 1); st.wDayOfWeek = (WORD)tm.tm_wday;
    st.wDay = (WORD)tm.tm_mday; st.wHour = (WORD)tm.tm_hour; st.wMinute = (WORD)tm.tm_min;
    st.wSecond = (WORD)tm.tm_sec; st.wMilliseconds = 0;
    return TRUE;
}
static CString formatTm(const char* fmt, const struct tm& tm) {
    char buf[512];
    size_t n = fmt && *fmt ? strftime(buf, sizeof buf, fmt, &tm) : 0;
    return CString(buf, (int)n);
}
CString CTime::Format(const char* fmt) const { struct tm tm; GetLocalTm(&tm); return formatTm(fmt, tm); }
CString CTime::FormatGmt(const char* fmt) const { struct tm tm; GetGmtTm(&tm); return formatTm(fmt, tm); }

// ================================================================= CFile / CStdioFile
BOOL CFile::Open(const char* name, UINT flags, CFileException* exc) {
    Close();
    UINT acc = flags & 3;
    bool create = flags & modeCreate, keep = flags & modeNoTruncate;
    const char* mode;
    if (acc == modeRead) mode = "rb";
    else if (create && !keep) mode = acc == modeWrite ? "wb" : "w+b";
    else mode = "r+b";
    m_fp = fopen(name, mode); // ff_fopen: Windows path
    if (!m_fp && create && keep) m_fp = fopen(name, "w+b");
    if (!m_fp) {
        if (exc) exc->m_cause = errno == ENOENT ? 2 /*fileNotFound*/ : errno == EACCES ? 5 /*accessDenied*/ : 1 /*generic*/;
        return FALSE;
    }
    m_hFile = (UINT_PTR)fileno(m_fp);
    m_strFileName = name;
    return TRUE;
}
void CFile::Close() {
    if (m_fp) fclose(m_fp);
    m_fp = NULL;
    m_hFile = (UINT_PTR)hFileNull;
}
UINT CFile::Read(void* buf, UINT n) { return m_fp && n ? (UINT)fread(buf, 1, n, m_fp) : 0; }
void CFile::Write(const void* buf, UINT n) { if (m_fp && n) fwrite(buf, 1, n, m_fp); }
LONG CFile::Seek(LONG off, UINT from) {
    if (!m_fp) return -1;
    fseeko(m_fp, (off_t)off, from == begin ? SEEK_SET : from == current ? SEEK_CUR : SEEK_END);
    return (LONG)ftello(m_fp);
}
DWORD CFile::GetLength() const {
    struct stat st;
    if (!m_fp) return 0;
    fflush(m_fp);
    return fstat(fileno(m_fp), &st) == 0 ? (DWORD)st.st_size : 0;
}
DWORD CFile::GetPosition() const { return m_fp ? (DWORD)ftello(m_fp) : 0; }
void CFile::Flush() { if (m_fp) fflush(m_fp); }
void CFile::Remove(const char* name) { char p[1024]; remove(ff_path(name, p, sizeof p)); }
void CFile::Rename(const char* from, const char* to) {
    char a[1024], b[1024];
    rename(ff_path(from, a, sizeof a), ff_path(to, b, sizeof b));
}

// Files are opened in binary mode; a CR before the LF is removed when reading, as text mode would.
// ponytail: WriteString writes LF, not CRLF; nothing reads these files on Windows.
BOOL CStdioFile::ReadString(CString& line) {
    line.Empty();
    if (!m_fp) return FALSE;
    char buf[1024];
    bool any = false;
    while (fgets(buf, sizeof buf, m_fp)) {
        any = true;
        size_t n = strlen(buf);
        bool eol = n && buf[n - 1] == '\n';
        if (eol) buf[--n] = 0;
        if (eol && n && buf[n - 1] == '\r') buf[--n] = 0;
        line += buf;
        if (eol) break;
    }
    return any;
}
char* CStdioFile::ReadString(char* buf, UINT max) {
    if (!m_fp || !fgets(buf, (int)max, m_fp)) return NULL;
    size_t n = strlen(buf);
    if (n >= 2 && buf[n - 2] == '\r' && buf[n - 1] == '\n') { buf[n - 2] = '\n'; buf[n - 1] = 0; }
    return buf;
}
void CStdioFile::WriteString(const char* s) { if (m_fp && s) fputs(s, m_fp); }

// ================================================================= misc
CCriticalSection::CCriticalSection() { InitializeCriticalSection(&m_sect); }
CCriticalSection::~CCriticalSection() { DeleteCriticalSection(&m_sect); }
BOOL CCriticalSection::Lock() { EnterCriticalSection(&m_sect); return TRUE; }
BOOL CCriticalSection::Unlock() { LeaveCriticalSection(&m_sect); return TRUE; }

void FFTrace(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    ff_vfprintf(stderr, fmt, ap);
    va_end(ap);
}
int AfxMessageBox(const char* text, UINT type, UINT) { return MessageBox(NULL, text, "Neuz", type); }
