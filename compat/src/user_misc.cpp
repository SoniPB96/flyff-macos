// USER32 odds and ends: code page conversion, clipboard, MessageBox, ShellExecute, string resources,
// IME / dialog stubs.
#pragma push_macro("long")
#undef long
#include <SDL3/SDL.h>
#pragma pop_macro("long")

bool ff_user_sdl();
HWND ff_user_main_window();

// ---------------------------------------------------------------- code page (env FF_CODEPAGE, default 1252)
UINT ff_codepage() {
    const char* e = getenv("FF_CODEPAGE");
    int cp = e ? atoi(e) : 0;
    return cp > 0 ? (UINT)cp : 1252;
}

// Conversions go through the kernel package's MultiByteToWideChar / WideCharToMultiByte (iconv underneath).
// ff_codepage() re-reads the environment so a test can switch code pages; GetACP() caches the same variable.
static std::string convert(UINT from, UINT to, const char* s, int n) {
    if (!s) return std::string();
    int len = n < 0 ? (int)strlen(s) : n;
    bool ascii = true;
    for (int i = 0; i < len; i++) if ((unsigned char)s[i] >= 0x80) { ascii = false; break; }
    if (ascii || !len) return std::string(s, len);
    std::vector<WCHAR> w(len + 1);
    int wn = MultiByteToWideChar(from, 0, s, len, w.data(), (int)w.size());
    if (wn <= 0) return std::string(s, len);
    std::string out(wn * 4 + 4, 0);
    int on = WideCharToMultiByte(to, 0, w.data(), wn, &out[0], (int)out.size(), "?", nullptr);   // unmappable -> '?'
    out.resize(on > 0 ? on : 0);
    return out;
}

std::string ff_utf8_to_cp(const char* s, int n = -1) { return convert(CP_UTF8, ff_codepage(), s, n); }
std::string ff_cp_to_utf8(const char* s, int n = -1) { return convert(ff_codepage(), CP_UTF8, s, n); }

// ---------------------------------------------------------------- clipboard (CF_TEXT only; the game uses nothing else)
static HGLOBAL g_clipData = nullptr;      // handle returned by GetClipboardData, owned by the "clipboard"

BOOL OpenClipboard(HWND) { return TRUE; }
BOOL CloseClipboard() { return TRUE; }
BOOL EmptyClipboard() { return ff_user_sdl() && SDL_ClearClipboardData(); }
BOOL IsClipboardFormatAvailable(UINT fmt) { return fmt == CF_TEXT && ff_user_sdl() && SDL_HasClipboardText(); }

HANDLE GetClipboardData(UINT fmt) {
    if (fmt != CF_TEXT || !ff_user_sdl()) return nullptr;
    char* u = SDL_GetClipboardText();
    std::string t = u ? ff_utf8_to_cp(u) : std::string();
    SDL_free(u);
    if (t.empty()) return nullptr;
    std::string crlf;
    for (char c : t) { if (c == '\n' && (crlf.empty() || crlf.back() != '\r')) crlf += '\r'; crlf += c; }
    if (g_clipData) GlobalFree(g_clipData);
    g_clipData = GlobalAlloc(GMEM_MOVEABLE, crlf.size() + 1);   // GlobalSize = length + NUL, like Windows
    if (!g_clipData) return nullptr;
    memcpy(GlobalLock(g_clipData), crlf.c_str(), crlf.size() + 1);
    GlobalUnlock(g_clipData);
    return g_clipData;
}

HANDLE SetClipboardData(UINT fmt, HANDLE h) {
    if (fmt != CF_TEXT || !h || !ff_user_sdl()) return nullptr;
    const char* p = (const char*)GlobalLock(h);
    size_t n = p ? strnlen(p, GlobalSize(h)) : 0;
    std::string lf;
    for (size_t i = 0; i < n; i++) if (!(p[i] == '\r' && i + 1 < n && p[i + 1] == '\n')) lf += p[i];
    GlobalUnlock(h);
    GlobalFree(h);                                         // the system owns it after SetClipboardData
    SDL_SetClipboardText(ff_cp_to_utf8(lf.c_str()).c_str());
    return h;
}

// ---------------------------------------------------------------- MessageBox
int MessageBox(HWND wnd, const char* text, const char* caption, UINT type) {
    static const int sets[][3] = { { IDOK }, { IDOK, IDCANCEL }, { IDABORT, IDRETRY, IDIGNORE }, { IDYES, IDNO, IDCANCEL },
                                   { IDYES, IDNO }, { IDRETRY, IDCANCEL } };
    static const char* names[] = { "", "OK", "Cancel", "Abort", "Retry", "Ignore", "Yes", "No" };
    UINT kind = type & 0xF;
    if (kind > 5) kind = 0;
    int count = 0;
    while (count < 3 && sets[kind][count]) count++;
    int def = (int)((type >> 8) & 0xF);
    if (def >= count) def = 0;
    std::string t = ff_cp_to_utf8(text ? text : ""), c = ff_cp_to_utf8(caption ? caption : "Error");
    // No window server (or the headless offscreen/dummy driver): log and take the default button.
    const char* drv = ff_user_sdl() ? SDL_GetCurrentVideoDriver() : nullptr;
    if (!drv || strcmp(drv, "cocoa") != 0) {
        fprintf(stderr, "[MessageBox] %s: %s -> %s\n", c.c_str(), t.c_str(), names[sets[kind][def]]);
        return sets[kind][def];
    }
    SDL_MessageBoxButtonData btn[3];
    for (int i = 0; i < count; i++) {
        int id = sets[kind][i];
        btn[i].flags = (i == def ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0) |
                       ((id == IDCANCEL || id == IDNO || count == 1) ? SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT : 0);
        btn[i].buttonID = id;
        btn[i].text = names[id];
    }
    UINT icon = type & 0xF0;
    SDL_MessageBoxData box = {};
    box.flags = icon == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR : icon == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION;
    box.window = (SDL_Window*)(wnd ? wnd : ff_user_main_window());
    box.title = c.c_str();
    box.message = t.c_str();
    box.numbuttons = count;
    box.buttons = btn;
    int hit = sets[kind][def];
    if (!SDL_ShowMessageBox(&box, &hit)) {
        fprintf(stderr, "[MessageBox] %s: %s (SDL: %s)\n", c.c_str(), t.c_str(), SDL_GetError());
        return sets[kind][def];
    }
    return hit < 0 ? sets[kind][def] : hit;
}

BOOL MessageBeep(UINT) { return TRUE; }

// ---------------------------------------------------------------- shell
HINSTANCE ShellExecute(HWND, const char* op, const char* file, const char* params, const char*, int) {
    if (!file || (op && strcasecmp(op, "open") && strcasecmp(op, "explore"))) return (HINSTANCE)(intptr_t)SE_ERR_NOASSOC;
    std::string f = ff_cp_to_utf8(file);
    if (!strstr(f.c_str(), "://")) {                       // local path -> file:// URL
        for (auto& ch : f) if (ch == '\\') ch = '/';
        if (f[0] != '/') { char cwd[1024]; if (getcwd(cwd, sizeof cwd)) f = std::string(cwd) + "/" + f; }
        f = "file://" + f;
    }
    (void)params;                                          // ponytail: arguments for executables are ignored
    return SDL_OpenURL(f.c_str()) ? (HINSTANCE)(intptr_t)33 : (HINSTANCE)(intptr_t)SE_ERR_FNF;
}

UINT WinExec(const char*, UINT) { return 2; }              // ERROR_FILE_NOT_FOUND: there are no Windows programs to start

// ---------------------------------------------------------------- resources (Neuz/WinMain.rc)
int LoadString(HINSTANCE, UINT id, char* buf, int max) {
    static const struct { UINT id; const char* s; } table[] = {   // STRINGTABLE, resource.h ids
        { 1, "127.0.0.1" },  // IDS_SERVER_IP (neuz.ini "ip" overrides it)
        { 2, "1" },          // IDS_LANG
        { 3, "0" },          // IDS_SUBLANG
        { 4, "1" },          // IDS_ENCRYPTPWD
        { 5, "1" },          // IDS_FAKEFULLMODE
        { 6, "20070712" },   // IDS_MSGVER
        { 7, "5400" },       // IDS_CACHE_PORT
        { 8, "5000" },       // IDS_SHOUTLIMIT_SECOND
        { 9, "5" },          // IDS_SHOUTLIMIT_COUNT
        { 10, "1252" },      // IDS_CODEPAGE
        { 11, "0" },         // IDS_2ND_PASSWORD
    };
    if (!buf || max <= 0) return 0;
    buf[0] = 0;
    for (auto& t : table) {
        if (t.id != id) continue;
        int n = (int)strlen(t.s);
        if (n > max - 1) n = max - 1;
        memcpy(buf, t.s, n);
        buf[n] = 0;
        return n;
    }
    return 0;
}

HICON LoadIcon(HINSTANCE, const char*) { return nullptr; }   // the Dock shows the app bundle's icon
BOOL DestroyIcon(HICON) { return TRUE; }
HANDLE LoadImage(HINSTANCE, const char*, UINT, int, int, UINT) { return nullptr; }   // no GDI bitmaps/icons
// ponytail: no Win32 resource section. The game's RCDATA (IDR_DATA1-3, shader text inline in WinMain.rc) is
// reached through D3DX*FromResource, which must provide it itself.
HRSRC FindResource(HMODULE, const char*, const char*) { return nullptr; }
HGLOBAL LoadResource(HMODULE, HRSRC) { return nullptr; }
void* LockResource(HGLOBAL) { return nullptr; }
DWORD SizeofResource(HMODULE, HRSRC) { return 0; }

// ---------------------------------------------------------------- dialogs (none exist; the game draws its own UI)
HWND CreateDialog(HINSTANCE, const char*, HWND, DLGPROC) { return nullptr; }
INT_PTR DialogBox(HINSTANCE, const char*, HWND, DLGPROC) { return -1; }
BOOL EndDialog(HWND, INT_PTR) { return TRUE; }
HWND GetDlgItem(HWND, int) { return nullptr; }

// ---------------------------------------------------------------- IME stubs: no input context, so the edit
// control takes the plain WM_CHAR path (SDL text input already delivers composed/committed text)
HIMC ImmGetContext(HWND) { return nullptr; }
BOOL ImmReleaseContext(HWND, HIMC) { return TRUE; }
HIMC ImmAssociateContext(HWND, HIMC) { return nullptr; }
LONG ImmGetCompositionStringW(HIMC, DWORD, void*, DWORD) { return 0; }
LONG ImmGetCompositionStringA(HIMC, DWORD, void*, DWORD) { return 0; }
DWORD ImmGetCandidateListW(HIMC, DWORD, CANDIDATELIST*, DWORD) { return 0; }
BOOL ImmNotifyIME(HIMC, DWORD, DWORD, DWORD) { return FALSE; }
BOOL ImmSetOpenStatus(HIMC, BOOL) { return FALSE; }
BOOL ImmGetOpenStatus(HIMC) { return FALSE; }
BOOL ImmGetConversionStatus(HIMC, DWORD* c, DWORD* s) { if (c) *c = 0; if (s) *s = 0; return FALSE; }
BOOL ImmSetConversionStatus(HIMC, DWORD, DWORD) { return FALSE; }
UINT ImmGetIMEFileNameA(HKL, char* buf, UINT len) { if (buf && len) buf[0] = 0; return 0; }
BOOL ImmIsIME(HKL) { return FALSE; }
DWORD ImmGetProperty(HKL, DWORD) { return 0; }
HWND ImmGetDefaultIMEWnd(HWND) { return nullptr; }
BOOL ImmSetCompositionWindow(HIMC, COMPOSITIONFORM*) { return FALSE; }
BOOL ImmSetCandidateWindow(HIMC, CANDIDATEFORM*) { return FALSE; }

// Rect helpers and GetVersionEx/GetSystemInfo/GetComputerName/GetUserName (USER section of ff_win32_api.h)
// are implemented in kernel_crt.cpp.
