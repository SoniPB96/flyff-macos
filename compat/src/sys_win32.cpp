// sys package (DC kit): built-in DLL table, WebView2Loader/Discord entry points, shlwapi Path*,
// CoTaskMem, shell32 subset, file security, UxTheme, OLEACC. Declarations: compat/ff_api_sys.h.
// XInput: sys_xinput.cpp. Registry: misc_win32.cpp. Module lookup: kernel_fs.cpp.
// Compiled with the game's flags (tools/cc.sh): `long` is int here, never write it.
#include "ff_api_sys.h"

// ================================================================= WebView2Loader.dll defaults
// The `web` package replaces these with strong definitions (same names, C linkage).
struct ICoreWebView2EnvironmentOptions;
struct ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler;
extern "C" __attribute__((weak)) HRESULT CreateCoreWebView2EnvironmentWithOptions(
    PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*) {
    return E_NOTIMPL;
}
extern "C" __attribute__((weak)) HRESULT GetAvailableCoreWebView2BrowserVersionString(PCWSTR, LPWSTR* versionInfo) {
    if (versionInfo) *versionInfo = NULL;
    return E_NOTIMPL;
}

// ================================================================= discord_game_sdk.dll
// Discord Game SDK C API. Discord is never reachable here: DiscordCreate reports "not running" with a NULL
// core, so the caller takes its no-Discord path (the real SDK does the same with DiscordCreateFlags_NoRequireDiscord).
enum EDiscordResult { DiscordResult_Ok = 0, DiscordResult_NotRunning = 27 };
struct DiscordCreateParams;
struct IDiscordCore;
extern "C" enum EDiscordResult DiscordCreate(int32_t version, struct DiscordCreateParams* params, struct IDiscordCore** result) {
    (void)version, (void)params;
    if (result) *result = NULL;
    return DiscordResult_NotRunning;
}

// ================================================================= built-in module table (used by kernel_fs.cpp)
static const FF_BUILTIN_EXPORT kXInput[] = {
    {"XInputGetState", (void*)&XInputGetState},
    {"XInputSetState", (void*)&XInputSetState},
    {"XInputGetCapabilities", (void*)&XInputGetCapabilities},
    {"XInputEnable", (void*)&XInputEnable},
    {"XInputGetBatteryInformation", (void*)&XInputGetBatteryInformation},
    {NULL, NULL}};
static const FF_BUILTIN_EXPORT kWebView2[] = {
    {"CreateCoreWebView2EnvironmentWithOptions", (void*)&CreateCoreWebView2EnvironmentWithOptions},
    {"GetAvailableCoreWebView2BrowserVersionString", (void*)&GetAvailableCoreWebView2BrowserVersionString},
    {NULL, NULL}};
static const FF_BUILTIN_EXPORT kDiscord[] = {{"DiscordCreate", (void*)&DiscordCreate}, {NULL, NULL}};
static const FF_BUILTIN_MODULE kModules[] = {
    {"xinput1_4", kXInput}, {"xinput1_3", kXInput}, {"xinput9_1_0", kXInput},
    {"webview2loader", kWebView2}, {"discord_game_sdk", kDiscord}, {NULL, NULL}};
const FF_BUILTIN_MODULE* ff_builtin_modules() { return kModules; }

static std::string acp(LPCWSTR w) { // wide -> FF_CODEPAGE ("" for NULL)
    if (!w || !*w) return std::string();
    int n = WideCharToMultiByte(CP_ACP, 0, w, -1, NULL, 0, NULL, NULL);
    std::string s(n > 0 ? (size_t)n : 1, '\0');
    if (n > 0) WideCharToMultiByte(CP_ACP, 0, w, -1, &s[0], n, NULL, NULL);
    s.resize(strlen(s.c_str()));
    return s;
}
HMODULE LoadLibraryW(LPCWSTR name) { return LoadLibrary(name ? acp(name).c_str() : NULL); }
HMODULE LoadLibraryExA(LPCSTR name, HANDLE, DWORD) { return LoadLibrary(name); }
HMODULE LoadLibraryExW(LPCWSTR name, HANDLE, DWORD) { return LoadLibraryW(name); }
HMODULE GetModuleHandleW(LPCWSTR name) { return GetModuleHandle(name ? acp(name).c_str() : NULL); }

// ================================================================= shlwapi
template <class C> static bool isSep(C c) { return c == '\\' || c == '/'; }
static char* next(const char* p) { return CharNext(p); } // DBCS-aware for FF_CODEPAGE
static wchar_t* next(const wchar_t* p) { return (wchar_t*)(*p ? p + 1 : p); }

template <class C> static C* findExtension(const C* p) {
    if (!p) return NULL;
    const C* dot = NULL;
    for (; *p; p = next(p)) {
        if (isSep(*p) || *p == ' ') dot = NULL; // "a.b\c" and "a.txt b" have no extension
        else if (*p == '.') dot = p;
    }
    return (C*)(dot ? dot : p);
}
template <class C> static C* findFileName(const C* p) {
    if (!p) return NULL;
    const C* name = p;
    for (const C* s = p; *s; s = next(s))
        if ((isSep(*s) || *s == ':') && s[1] && !isSep(s[1])) name = s + 1; // "c:\dir\" -> "dir\"
    return (C*)name;
}
template <class C> static BOOL isUNC(const C* p) {
    if (!p || p[0] != '\\' || p[1] != '\\') return FALSE;
    if (p[2] != '?') return TRUE;
    // long-path prefix "\\?\": a UNC path only as "\\?\UNC\..."
    return p[3] == '\\' && (p[4] | 32) == 'u' && (p[5] | 32) == 'n' && (p[6] | 32) == 'c' && p[7] == '\\';
}
template <class C> static BOOL removeFileSpec(C* p) {
    if (!p) return FALSE;
    C* start = p[0] && p[1] == ':' ? p + 2 : p; // after "c:"
    C* last = NULL;
    for (C* s = start; *s; s = next(s)) if (isSep(*s)) last = s;
    if (!last) {
        if (!*start) return FALSE;
        *start = 0; // "file" -> "", "c:file" -> "c:"
        return TRUE;
    }
    C* cut = last;
    if (last == start || (last == start + 1 && isSep(*start))) cut = last + 1; // keep the root "\", "c:\", "\\"
    if (!*cut) return FALSE;
    *cut = 0;
    return TRUE;
}
template <class C> static BOOL stripToRoot(C* p) {
    if (!p) return FALSE;
    if (p[0] && p[1] == ':') {
        if (isSep(p[2])) { p[3] = 0; return TRUE; }
        p[2] = 0; // drive-relative "c:dir" has no root
        return FALSE;
    }
    if (isSep(p[0]) && isSep(p[1])) { // "\\server\share"
        int seps = 0;
        for (C* s = p + 2; *s; s = next(s))
            if (isSep(*s) && ++seps == 2) { *s = 0; break; }
        return TRUE;
    }
    if (isSep(p[0])) { p[1] = 0; return TRUE; }
    p[0] = 0;
    return FALSE;
}
template <class C> static C* formatKB(LONGLONG v, C* buf, UINT n) {
    ULONGLONG kb = v <= 0 ? 0 : ((ULONGLONG)v + 1023) / 1024; // Explorer rounds up
    char digits[24], out[40];
    int len = 0, o = 0;
    do { digits[len++] = (char)('0' + kb % 10); kb /= 10; } while (kb);
    for (int i = len - 1; i >= 0; i--) {
        out[o++] = digits[i];
        if (i && i % 3 == 0) out[o++] = ','; // ponytail: en-US grouping, not the user's locale
    }
    memcpy(out + o, " KB", 4);
    o += 3;
    if (!buf || (UINT)o + 1 > n) return NULL;
    for (int i = 0; i <= o; i++) buf[i] = (C)out[i];
    return buf;
}
LPSTR PathFindExtensionA(LPCSTR p) { return findExtension(p); }
LPWSTR PathFindExtensionW(LPCWSTR p) { return findExtension(p); }
LPSTR PathFindFileNameA(LPCSTR p) { return findFileName(p); }
LPWSTR PathFindFileNameW(LPCWSTR p) { return findFileName(p); }
BOOL PathIsUNCA(LPCSTR p) { return isUNC(p); }
BOOL PathIsUNCW(LPCWSTR p) { return isUNC(p); }
void PathRemoveExtensionA(LPSTR p) { if (p) *findExtension(p) = 0; }
void PathRemoveExtensionW(LPWSTR p) { if (p) *findExtension(p) = 0; }
BOOL PathRemoveFileSpecA(LPSTR p) { return removeFileSpec(p); }
BOOL PathRemoveFileSpecW(LPWSTR p) { return removeFileSpec(p); }
BOOL PathStripToRootA(LPSTR p) { return stripToRoot(p); }
BOOL PathStripToRootW(LPWSTR p) { return stripToRoot(p); }
LPSTR StrFormatKBSizeA(LONGLONG v, LPSTR buf, UINT n) { return formatKB(v, buf, n); }
LPWSTR StrFormatKBSizeW(LONGLONG v, LPWSTR buf, UINT n) { return formatKB(v, buf, n); }

// ================================================================= COM task memory
LPVOID CoTaskMemAlloc(SIZE_T cb) { return malloc(cb ? cb : 1); }
LPVOID CoTaskMemRealloc(LPVOID pv, SIZE_T cb) { return realloc(pv, cb ? cb : 1); }
void CoTaskMemFree(LPVOID pv) { free(pv); }

// ================================================================= shell32
BOOL ShellExecuteExA(SHELLEXECUTEINFOA* sei) {
    if (!sei || sei->cbSize != sizeof(*sei)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    sei->hInstApp = ShellExecute(sei->hwnd, sei->lpVerb, sei->lpFile, sei->lpParameters, sei->lpDirectory, sei->nShow);
    sei->hProcess = NULL;
    INT_PTR r = (INT_PTR)sei->hInstApp;
    if (r > 32) return TRUE;
    SetLastError(r == SE_ERR_NOASSOC ? ERROR_NO_ASSOCIATION : ERROR_FILE_NOT_FOUND);
    return FALSE;
}
// ponytail: wide strings go through FF_CODEPAGE (what ShellExecute takes); characters outside it become '?'.
HINSTANCE ShellExecuteW(HWND hwnd, LPCWSTR op, LPCWSTR file, LPCWSTR params, LPCWSTR dir, INT show) {
    return ShellExecute(hwnd, op ? acp(op).c_str() : NULL, file ? acp(file).c_str() : NULL,
                        params ? acp(params).c_str() : NULL, dir ? acp(dir).c_str() : NULL, show);
}

static void mkdirs(const std::string& p) {
    for (size_t i = 1; i <= p.size(); i++)
        if (i == p.size() || p[i] == '/') mkdir(p.substr(0, i).c_str(), 0755);
}
// CSIDL -> folder in Windows form. S_OK; S_FALSE = valid CSIDL, folder missing; E_INVALIDARG = not mapped.
static HRESULT folderPath(int csidl, std::string& win) {
    static const struct { int csidl; const char* path; } kMap[] = { // "~" = $HOME
        {CSIDL_DESKTOP, "~/Desktop"}, {CSIDL_DESKTOPDIRECTORY, "~/Desktop"}, {CSIDL_PERSONAL, "~/Documents"},
        {CSIDL_MYMUSIC, "~/Music"}, {CSIDL_MYVIDEO, "~/Movies"}, {CSIDL_MYPICTURES, "~/Pictures"},
        {CSIDL_APPDATA, "~/Library/Application Support"}, {CSIDL_LOCAL_APPDATA, "~/Library/Application Support"},
        {CSIDL_INTERNET_CACHE, "~/Library/Caches"}, {CSIDL_FONTS, "~/Library/Fonts"}, {CSIDL_PROFILE, "~"},
        {CSIDL_COMMON_APPDATA, "/Users/Shared"}, {CSIDL_COMMON_DOCUMENTS, "/Users/Shared"},
        {CSIDL_PROGRAM_FILES, "/Applications"}, {CSIDL_PROGRAM_FILESX86, "/Applications"}};
    win.clear();
    for (const auto& m : kMap) {
        if (m.csidl != (csidl & ~CSIDL_FLAG_MASK)) continue;
        std::string p = m.path;
        if (p[0] == '~') {
            const char* home = getenv("HOME");
            if (!home || !*home) return E_FAIL;
            p = home + p.substr(1);
        }
        if (csidl & CSIDL_FLAG_CREATE) mkdirs(p);
        struct stat st;
        bool exists = (stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) || (csidl & CSIDL_FLAG_DONT_VERIFY);
        char w[1024];
        win = ff_winpath(p.c_str(), w, sizeof w);
        if (win.size() >= MAX_PATH) { win.clear(); return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER); }
        return exists ? S_OK : S_FALSE;
    }
    return E_INVALIDARG;
}
HRESULT SHGetFolderPathA(HWND, int csidl, HANDLE, DWORD, LPSTR path) {
    std::string w;
    HRESULT hr = folderPath(csidl, w);
    if (path) strcpy(path, w.c_str());
    return hr;
}
HRESULT SHGetFolderPathW(HWND, int csidl, HANDLE, DWORD, LPWSTR path) {
    std::string w;
    HRESULT hr = folderPath(csidl, w);
    if (path && MultiByteToWideChar(CP_UTF8, 0, w.c_str(), -1, path, MAX_PATH) == 0) path[0] = 0;
    return hr == S_FALSE ? E_FAIL : hr; // the W version reports a missing folder as E_FAIL
}
// Our PIDLs: one SHITEMID holding the Windows-form path with its NUL, then the 2-byte terminator.
HRESULT SHGetSpecialFolderLocation(HWND, int csidl, PIDLIST_ABSOLUTE* ppidl) {
    if (!ppidl) return E_INVALIDARG;
    *ppidl = NULL;
    std::string w;
    HRESULT hr = folderPath(csidl, w);
    if (FAILED(hr)) return hr;
    USHORT cb = (USHORT)(2 + w.size() + 1);
    BYTE* p = (BYTE*)CoTaskMemAlloc(cb + 2);
    if (!p) return E_OUTOFMEMORY;
    memcpy(p, &cb, 2);
    memcpy(p + 2, w.c_str(), w.size() + 1);
    p[cb] = p[cb + 1] = 0;
    *ppidl = (PIDLIST_ABSOLUTE)p;
    return S_OK;
}
static const char* pidlPath(PCIDLIST_ABSOLUTE pidl) {
    if (!pidl) return NULL;
    USHORT cb;
    memcpy(&cb, pidl, 2);
    const char* s = (const char*)pidl + 2;
    return cb > 2 && memchr(s, 0, cb - 2) ? s : NULL;
}
BOOL SHGetPathFromIDListA(PCIDLIST_ABSOLUTE pidl, LPSTR path) {
    const char* s = pidlPath(pidl);
    if (!path) return FALSE;
    if (!s || strlen(s) >= MAX_PATH) { path[0] = 0; return FALSE; }
    strcpy(path, s);
    return TRUE;
}
BOOL SHGetPathFromIDListW(PCIDLIST_ABSOLUTE pidl, LPWSTR path) {
    const char* s = pidlPath(pidl);
    if (!path) return FALSE;
    if (!s || MultiByteToWideChar(CP_UTF8, 0, s, -1, path, MAX_PATH) == 0) { path[0] = 0; return FALSE; }
    return TRUE;
}
void ILFree(PIDLIST_ABSOLUTE pidl) { CoTaskMemFree(pidl); }
HRESULT SHGetDesktopFolder(IShellFolder** ppshf) {
    if (ppshf) *ppshf = NULL;
    return E_NOTIMPL;
}

DWORD_PTR SHGetFileInfoA(LPCSTR path, DWORD attrs, SHFILEINFOA* sfi, UINT cb, UINT flags) {
    if (flags & (SHGFI_SYSICONINDEX | SHGFI_EXETYPE)) return 0; // no system image list, no Windows executables
    char buf[MAX_PATH];
    if (flags & SHGFI_PIDL) {
        if (!SHGetPathFromIDListA((PCIDLIST_ABSOLUTE)path, buf)) return 0;
        path = buf;
    }
    if (!path) return 0;
    if (!(flags & SHGFI_USEFILEATTRIBUTES)) {
        char p[1024];
        struct stat st;
        if (stat(ff_path(path, p, sizeof p), &st) != 0) return 0;
        attrs = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    }
    if (sfi && cb >= sizeof(*sfi)) {
        memset(sfi, 0, sizeof(*sfi));
        if (flags & SHGFI_DISPLAYNAME) lstrcpyn(sfi->szDisplayName, PathFindFileNameA(path), MAX_PATH);
        if (flags & SHGFI_TYPENAME) strcpy(sfi->szTypeName, (attrs & FILE_ATTRIBUTE_DIRECTORY) ? "File folder" : "File");
    }
    return 1;
}

UINT DragQueryFileA(HDROP, UINT, LPSTR file, UINT cch) {
    if (file && cch) file[0] = 0;
    return 0;
}
void DragFinish(HDROP) {}
HICON ExtractIconA(HINSTANCE, LPCSTR, UINT) { return NULL; }
void SHAddToRecentDocs(UINT, LPCVOID) {}
UINT_PTR SHAppBarMessage(DWORD, PAPPBARDATA) { return 0; }

// ================================================================= advapi32 file security
BOOL GetFileSecurityA(LPCSTR, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR, DWORD, LPDWORD needed) {
    if (needed) *needed = 0;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}
BOOL SetFileSecurityA(LPCSTR, SECURITY_INFORMATION, PSECURITY_DESCRIPTOR) {
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

// ================================================================= UxTheme: themes off
HTHEME OpenThemeData(HWND, LPCWSTR) { return NULL; }
HRESULT CloseThemeData(HTHEME) { return E_FAIL; }
HRESULT DrawThemeBackground(HTHEME, HDC, int, int, LPCRECT, LPCRECT) { return E_FAIL; }
HRESULT DrawThemeParentBackground(HWND, HDC, const RECT*) { return E_FAIL; }
HRESULT DrawThemeText(HTHEME, HDC, int, int, LPCWSTR, int, DWORD, DWORD, LPCRECT) { return E_FAIL; }
HRESULT GetCurrentThemeName(LPWSTR name, int cchName, LPWSTR color, int cchColor, LPWSTR size, int cchSize) {
    if (name && cchName > 0) name[0] = 0;
    if (color && cchColor > 0) color[0] = 0;
    if (size && cchSize > 0) size[0] = 0;
    return E_FAIL;
}
HRESULT GetThemeColor(HTHEME, int, int, int, COLORREF*) { return E_FAIL; }
HRESULT GetThemePartSize(HTHEME, HDC, int, int, LPCRECT, THEMESIZE, SIZE*) { return E_FAIL; }
COLORREF GetThemeSysColor(HTHEME, int) { return 0; }
HTHEME GetWindowTheme(HWND) { return NULL; }
BOOL IsAppThemed() { return FALSE; }
BOOL IsThemeBackgroundPartiallyTransparent(HTHEME, int, int) { return FALSE; }

// ================================================================= OLEACC
HRESULT AccessibleObjectFromWindow(HWND, DWORD, REFIID, void** ppv) {
    if (ppv) *ppv = NULL;
    return E_NOTIMPL;
}
HRESULT CreateStdAccessibleObject(HWND, LONG, REFIID, void** ppv) {
    if (ppv) *ppv = NULL;
    return E_NOTIMPL;
}
LRESULT LresultFromObject(REFIID, WPARAM, LPUNKNOWN) { return 0; }
