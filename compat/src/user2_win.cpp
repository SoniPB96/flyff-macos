// user2 package: the user32/gdi32/ole32/MFC pieces Dragon Crusade's own code calls.
// Compiled like the game (tools/cc.sh, prefix header). Declarations: compat/ff_api_user2.h, CWinThread in ff_afx.h.
// Windows and the message queue live in user_win.cpp (hooks below); Cocoa/CoreGraphics in user2_mac.mm.
#include "ff_api_user2.h"
#pragma push_macro("long")
#undef long
#include <SDL3/SDL.h>
#include <sys/sysctl.h>
#pragma pop_macro("long")

// user_win.cpp / user_misc.cpp
bool ff_user_sdl();
HWND ff_user_main_window();
DWORD ff_user_ui_thread();
DWORD ff_user_last_input();
bool ff_user_queued(bool onlyNew, const std::function<bool(UINT)>& want);
void ff_user_top_windows(std::vector<HWND>* out);
bool ff_user_window_title(HWND h, std::string* title);
std::string ff_utf8_to_cp(const char* s, int n = -1);
// user2_mac.mm
bool ff_user2_gamma(bool set, uint16_t* ramp, int x, int y);
void ff_user2_attention(int mode);

// ================================================================= MsgWaitForMultipleObjects
static DWORD qsOf(UINT m) {
    if (m >= WM_KEYFIRST && m <= WM_KEYLAST) return QS_KEY;
    if (m == WM_MOUSEMOVE) return QS_MOUSEMOVE;
    if (m >= WM_LBUTTONDOWN && m <= WM_MOUSEHWHEEL) return QS_MOUSEBUTTON;
    if (m == WM_TIMER) return QS_TIMER;
    if (m == WM_PAINT) return QS_PAINT;
    return QS_POSTMESSAGE | QS_ALLPOSTMESSAGE;
}

DWORD MsgWaitForMultipleObjectsEx(DWORD n, const HANDLE* hs, DWORD ms, DWORD mask, DWORD flags) {
    if (n >= MAXIMUM_WAIT_OBJECTS || (n && !hs)) { SetLastError(ERROR_INVALID_PARAMETER); return WAIT_FAILED; }
    bool all = (flags & MWMO_WAITALL) != 0;
    if (GetCurrentThreadId() != ff_user_ui_thread()) {          // no message queue on this thread (DC's grass worker)
        if (n) return WaitForMultipleObjects(n, hs, all, ms);
        Sleep(ms);
        return WAIT_TIMEOUT;
    }
    bool onlyNew = !(flags & MWMO_INPUTAVAILABLE);
    auto want = [mask](UINT m) { return (qsOf(m) & mask) != 0; };
    Uint64 start = SDL_GetTicks();
    for (;;) {
        if (n && !all) { DWORD r = WaitForMultipleObjects(n, hs, FALSE, 0); if (r != WAIT_TIMEOUT) return r; }
        Uint64 spent = SDL_GetTicks() - start;
        DWORD left = ms == INFINITE ? INFINITE : spent >= ms ? 0 : (DWORD)(ms - spent);
        // wait-all = every handle and input (Windows' documented rule); input stays queued meanwhile
        if (ff_user_queued(onlyNew, want)) return all && n ? WaitForMultipleObjects(n, hs, TRUE, left) : WAIT_OBJECT_0 + n;
        if (!left) return WAIT_TIMEOUT;
        // ponytail: cross-thread PostMessage, timers and (while waiting on handles) input are polled every <= 10 ms
        DWORD slice = (std::min)(left, (DWORD)10);
        if (n && !all) { DWORD r = WaitForMultipleObjects(n, hs, FALSE, slice); if (r != WAIT_TIMEOUT) return r; }
        else if (SDL_WasInit(SDL_INIT_VIDEO)) SDL_WaitEventTimeout(nullptr, (Sint32)slice);   // wakes on any SDL event
        else Sleep(slice);
    }
}

DWORD MsgWaitForMultipleObjects(DWORD n, const HANDLE* hs, BOOL all, DWORD ms, DWORD mask) {
    return MsgWaitForMultipleObjectsEx(n, hs, ms, mask, all ? MWMO_WAITALL : 0);
}

// ================================================================= input, window ownership, enumeration
BOOL GetLastInputInfo(PLASTINPUTINFO p) {
    if (!p || p->cbSize != sizeof(LASTINPUTINFO)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    p->dwTime = ff_user_last_input();
    return TRUE;
}

DWORD GetWindowThreadProcessId(HWND h, LPDWORD pid) {
    bool ours = ff_user_window_title(h, nullptr);
    if (pid) *pid = ours ? GetCurrentProcessId() : 0;
    if (!ours) SetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return ours ? ff_user_ui_thread() : 0;
}

BOOL EnumWindows(WNDENUMPROC fn, LPARAM lp) {
    if (!fn) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    std::vector<HWND> v;
    ff_user_top_windows(&v);
    for (HWND h : v) if (!fn(h, lp)) return FALSE;
    return TRUE;
}

int GetWindowTextLengthA(HWND h) {
    std::string t;
    if (!ff_user_window_title(h, &t)) { SetLastError(ERROR_INVALID_WINDOW_HANDLE); return 0; }
    return (int)t.size();
}

int GetWindowTextLengthW(HWND h) {
    std::string t;
    if (!ff_user_window_title(h, &t)) { SetLastError(ERROR_INVALID_WINDOW_HANDLE); return 0; }
    return t.empty() ? 0 : MultiByteToWideChar(CP_ACP, 0, t.data(), (int)t.size(), nullptr, 0);
}

// ================================================================= monitors
static std::vector<SDL_DisplayID> displays() {
    std::vector<SDL_DisplayID> v;
    int n = 0;
    SDL_DisplayID* d = ff_user_sdl() ? SDL_GetDisplays(&n) : nullptr;
    if (d) v.assign(d, d + n);
    SDL_free(d);
    return v;
}

// rcMonitor / rcWork and the 1-based position in SDL's list ("\\.\DISPLAY<n>"); false for an unknown monitor
static bool monitor(const std::vector<SDL_DisplayID>& v, HMONITOR m, RECT* mon, RECT* work, int* index) {
    SDL_DisplayID id = (SDL_DisplayID)(uintptr_t)m;
    auto it = std::find(v.begin(), v.end(), id);
    if (!id || it == v.end()) return false;
    RECT mr, wr;
    if (id == SDL_GetPrimaryDisplay()) {              // like GetSystemMetrics / SPI_GETWORKAREA (fake-fullscreen size)
        GetWindowRect(GetDesktopWindow(), &mr);
        SystemParametersInfo(SPI_GETWORKAREA, 0, &wr, 0);
    } else {
        SDL_Rect b, u;
        if (!SDL_GetDisplayBounds(id, &b)) return false;
        if (!SDL_GetDisplayUsableBounds(id, &u)) u = b;
        mr = { b.x, b.y, b.x + b.w, b.y + b.h };
        wr = { u.x, u.y, u.x + u.w, u.y + u.h };
    }
    if (mon) *mon = mr;
    if (work) *work = wr;
    if (index) *index = (int)(it - v.begin()) + 1;
    return true;
}

static HMONITOR noMonitor(DWORD flags) {
    if (flags != MONITOR_DEFAULTTOPRIMARY && flags != MONITOR_DEFAULTTONEAREST) return nullptr;
    return ff_user_sdl() ? (HMONITOR)(uintptr_t)SDL_GetPrimaryDisplay() : nullptr;
}

HMONITOR MonitorFromRect(LPCRECT r, DWORD flags) {
    if (!r) return noMonitor(flags);
    std::vector<SDL_DisplayID> v = displays();
    HMONITOR best = nullptr, nearest = nullptr;
    int64_t bestArea = 0, bestDist = INT64_MAX;
    for (SDL_DisplayID id : v) {
        RECT m;
        if (!monitor(v, (HMONITOR)(uintptr_t)id, &m, nullptr, nullptr)) continue;
        int64_t w = (int64_t)(std::min)(r->right, m.right) - (std::max)(r->left, m.left);
        int64_t h = (int64_t)(std::min)(r->bottom, m.bottom) - (std::max)(r->top, m.top);
        if (w > 0 && h > 0 && w * h > bestArea) { bestArea = w * h; best = (HMONITOR)(uintptr_t)id; }
        int64_t dx = (std::max)({ (int64_t)m.left - r->right, (int64_t)r->left - m.right, (int64_t)0 });
        int64_t dy = (std::max)({ (int64_t)m.top - r->bottom, (int64_t)r->top - m.bottom, (int64_t)0 });
        if (dx * dx + dy * dy < bestDist) { bestDist = dx * dx + dy * dy; nearest = (HMONITOR)(uintptr_t)id; }
    }
    if (best) return best;
    return flags == MONITOR_DEFAULTTONEAREST && nearest ? nearest : noMonitor(flags);
}

HMONITOR MonitorFromPoint(POINT pt, DWORD flags) {
    RECT r = { pt.x, pt.y, pt.x + 1, pt.y + 1 };
    return MonitorFromRect(&r, flags);
}

HMONITOR MonitorFromWindow(HWND h, DWORD flags) {
    RECT r;
    return GetWindowRect(h, &r) ? MonitorFromRect(&r, flags) : noMonitor(flags);
}

static bool monitorInfo(HMONITOR m, LPMONITORINFO mi, int* index) {
    if (!monitor(displays(), m, &mi->rcMonitor, &mi->rcWork, index)) { SetLastError(ERROR_INVALID_MONITOR_HANDLE); return false; }
    mi->dwFlags = (SDL_DisplayID)(uintptr_t)m == SDL_GetPrimaryDisplay() ? MONITORINFOF_PRIMARY : 0;
    return true;
}

static void putW(const std::string& utf8, WCHAR* out, size_t n) {
    std::vector<WCHAR> w(utf8.size() + 1);
    int k = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, w.data(), (int)w.size());   // counts the terminator
    size_t len = (std::min)(k > 0 ? (size_t)k - 1 : 0, n - 1);
    memcpy(out, w.data(), len * sizeof(WCHAR));
    out[len] = 0;
}

static void putA(const std::string& utf8, char* out, size_t n) { snprintf(out, n, "%s", ff_utf8_to_cp(utf8.c_str()).c_str()); }

BOOL GetMonitorInfoA(HMONITOR m, LPMONITORINFO mi) {
    int idx;
    if (!mi || (mi->cbSize != sizeof(MONITORINFO) && mi->cbSize != sizeof(MONITORINFOEXA))) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (!monitorInfo(m, mi, &idx)) return FALSE;
    if (mi->cbSize == sizeof(MONITORINFOEXA)) snprintf(((MONITORINFOEXA*)mi)->szDevice, CCHDEVICENAME, "\\\\.\\DISPLAY%d", idx);
    return TRUE;
}

BOOL GetMonitorInfoW(HMONITOR m, LPMONITORINFO mi) {
    int idx;
    if (!mi || (mi->cbSize != sizeof(MONITORINFO) && mi->cbSize != sizeof(MONITORINFOEXW))) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (!monitorInfo(m, mi, &idx)) return FALSE;
    if (mi->cbSize == sizeof(MONITORINFOEXW)) putW("\\\\.\\DISPLAY" + std::to_string(idx), ((MONITORINFOEXW*)mi)->szDevice, CCHDEVICENAME);
    return TRUE;
}

BOOL EnumDisplayMonitors(HDC dc, LPCRECT clip, MONITORENUMPROC fn, LPARAM lp) {
    if (!fn) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    std::vector<SDL_DisplayID> v = displays();
    for (SDL_DisplayID id : v) {
        RECT r;
        if (!monitor(v, (HMONITOR)(uintptr_t)id, &r, nullptr, nullptr)) continue;
        if (clip) {
            r = { (std::max)(r.left, clip->left), (std::max)(r.top, clip->top), (std::min)(r.right, clip->right), (std::min)(r.bottom, clip->bottom) };
            if (r.left >= r.right || r.top >= r.bottom) continue;
        }
        if (!fn((HMONITOR)(uintptr_t)id, dc, &r, lp)) break;
    }
    return TRUE;
}

// ================================================================= display devices
// Apple silicon: the GPU carries the chip's name ("Apple M2 Pro"), which is also what Metal's MTLDevice.name says.
static std::string gpuName() {
    char b[128] = "";
    size_t n = sizeof b;
    if (sysctlbyname("machdep.cpu.brand_string", b, &n, nullptr, 0) != 0 || !b[0]) return "Apple GPU";
    return b;
}

struct FFDisplayDevice { std::string name, desc, id, key; DWORD flags; };

static bool displayDevice(const char* device, DWORD i, FFDisplayDevice* d) {
    std::vector<SDL_DisplayID> v = displays();
    size_t count = (std::max)(v.size(), (size_t)1);     // the adapter exists even when SDL sees no display
    if (!device || !*device) {
        if (i >= count) return false;
        char key[16];
        snprintf(key, sizeof key, "%04u", (unsigned)i);
        d->name = "\\\\.\\DISPLAY" + std::to_string(i + 1);
        d->desc = gpuName();
        d->flags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | (v.empty() || v[i] == SDL_GetPrimaryDisplay() ? DISPLAY_DEVICE_PRIMARY_DEVICE : 0);
        d->id = "PCI\\VEN_106B&DEV_0000&SUBSYS_00000000&REV_00";
        d->key = std::string("\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Video\\{00000000-0000-0000-0000-000000000000}\\") + key;
        return true;
    }
    int n = strncasecmp(device, "\\\\.\\DISPLAY", 11) == 0 ? atoi(device + 11) : 0;   // "\\.\DISPLAY<n>": its monitor
    if (n < 1 || (size_t)n > count || i != 0) return false;
    const char* nm = (size_t)n <= v.size() ? SDL_GetDisplayName(v[n - 1]) : nullptr;
    d->name = "\\\\.\\DISPLAY" + std::to_string(n) + "\\Monitor0";
    d->desc = nm && *nm ? nm : "Generic PnP Monitor";
    d->flags = DISPLAY_DEVICE_ACTIVE | DISPLAY_DEVICE_ATTACHED;
    d->id = "MONITOR\\Default_Monitor\\{4d36e96e-e325-11ce-bfc1-08002be10318}\\0000";
    d->key = "\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Class\\{4d36e96e-e325-11ce-bfc1-08002be10318}\\0000";
    return true;
}

BOOL EnumDisplayDevicesA(LPCSTR device, DWORD i, PDISPLAY_DEVICEA dd, DWORD) {
    FFDisplayDevice d;
    if (!dd || dd->cb < offsetof(DISPLAY_DEVICEA, DeviceID) || !displayDevice(device, i, &d)) return FALSE;
    putA(d.name, dd->DeviceName, sizeof dd->DeviceName);
    putA(d.desc, dd->DeviceString, sizeof dd->DeviceString);
    dd->StateFlags = d.flags;
    if (dd->cb < sizeof(DISPLAY_DEVICEA)) return TRUE;     // the older, shorter structure
    putA(d.id, dd->DeviceID, sizeof dd->DeviceID);
    putA(d.key, dd->DeviceKey, sizeof dd->DeviceKey);
    return TRUE;
}

BOOL EnumDisplayDevicesW(LPCWSTR device, DWORD i, PDISPLAY_DEVICEW dd, DWORD) {
    std::string dev;
    if (device) {
        int k = WideCharToMultiByte(CP_UTF8, 0, device, -1, nullptr, 0, nullptr, nullptr);
        dev.resize(k > 0 ? k : 1);
        WideCharToMultiByte(CP_UTF8, 0, device, -1, &dev[0], (int)dev.size(), nullptr, nullptr);
    }
    FFDisplayDevice d;
    if (!dd || dd->cb < offsetof(DISPLAY_DEVICEW, DeviceID) || !displayDevice(device ? dev.c_str() : nullptr, i, &d)) return FALSE;
    putW(d.name, dd->DeviceName, 32);
    putW(d.desc, dd->DeviceString, 128);
    dd->StateFlags = d.flags;
    if (dd->cb < sizeof(DISPLAY_DEVICEW)) return TRUE;
    putW(d.id, dd->DeviceID, 128);
    putW(d.key, dd->DeviceKey, 128);
    return TRUE;
}

// ================================================================= gamma ramp
static BOOL gamma(bool set, LPVOID ramp) {
    const char* e = getenv("FF_GAMMA");
    if (!ramp || (e && !strcmp(e, "0"))) return FALSE;
    RECT r;
    HWND m = ff_user_main_window();
    if (!m || !GetWindowRect(m, &r)) GetWindowRect(GetDesktopWindow(), &r);
    return ff_user2_gamma(set, (uint16_t*)ramp, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
}
BOOL GetDeviceGammaRamp(HDC, LPVOID ramp) { return gamma(false, ramp); }
BOOL SetDeviceGammaRamp(HDC, LPVOID ramp) { return gamma(true, ramp); }

// ================================================================= layered windows, flashing
BOOL UpdateLayeredWindow(HWND h, HDC, POINT* dst, SIZE* sz, HDC, POINT*, COLORREF, BLENDFUNCTION*, DWORD) {
    if (!IsWindow(h) || !(GetWindowLong(h, GWL_EXSTYLE) & WS_EX_LAYERED)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (dst || sz)
        SetWindowPos(h, nullptr, dst ? dst->x : 0, dst ? dst->y : 0, sz ? sz->cx : 0, sz ? sz->cy : 0,
                     SWP_NOZORDER | SWP_NOACTIVATE | (dst ? 0 : SWP_NOMOVE) | (sz ? 0 : SWP_NOSIZE));
    return TRUE;
}

BOOL FlashWindowEx(PFLASHWINFO f) {
    if (!f || f->cbSize != sizeof(FLASHWINFO)) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    BOOL wasActive = f->hwnd && f->hwnd == GetForegroundWindow();
    if (f->dwFlags == FLASHW_STOP) ff_user2_attention(0);
    else if (f->dwFlags & FLASHW_TRAY) ff_user2_attention((f->dwFlags & FLASHW_TIMER) ? 2 : 1);
    return wasActive;
}

BOOL FlashWindow(HWND h, BOOL invert) {
    FLASHWINFO f = { sizeof f, h, invert ? (DWORD)FLASHW_TRAY : (DWORD)FLASHW_STOP, 1, 0 };
    return FlashWindowEx(&f);
}

// ================================================================= OLE
static thread_local int t_ole = 0;
HRESULT OleInitialize(LPVOID reserved) {
    if (reserved) return E_INVALIDARG;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    return t_ole++ ? S_FALSE : S_OK;
}
void OleUninitialize(void) {
    if (t_ole <= 0) return;
    t_ole--;
    CoUninitialize();
}

// ================================================================= MFC CWinThread / AfxBeginThread
static thread_local CWinThread* t_afxThread = nullptr;

static DWORD afxThreadMain(LPVOID p) {
    CWinThread* t = (CWinThread*)p;
    t_afxThread = t;
    UINT code = t->m_pfnThreadProc ? t->m_pfnThreadProc(t->m_pThreadParams) : (UINT)(t->InitInstance() ? t->Run() : t->ExitInstance());
    t_afxThread = nullptr;
    t->Delete();
    return code;
}

CWinThread::CWinThread()
    : m_bAutoDelete(TRUE), m_hThread(nullptr), m_nThreadID(0), m_pThreadParams(nullptr), m_pfnThreadProc(nullptr),
      m_nFFPriority(THREAD_PRIORITY_NORMAL) {}
CWinThread::CWinThread(AFX_THREADPROC fn, LPVOID p) : CWinThread() { m_pfnThreadProc = fn; m_pThreadParams = p; }
CWinThread::~CWinThread() { if (m_hThread) CloseHandle(m_hThread); }

BOOL CWinThread::CreateThread(DWORD flags, UINT stack, LPSECURITY_ATTRIBUTES sa) {
    m_hThread = ::CreateThread(sa, stack, afxThreadMain, this, flags | CREATE_SUSPENDED, &m_nThreadID);
    if (!m_hThread) return FALSE;
    if (!(flags & CREATE_SUSPENDED)) ::ResumeThread(m_hThread);   // may end (and delete *this) at once
    return TRUE;
}
int CWinThread::GetThreadPriority() { return m_nFFPriority; }
BOOL CWinThread::SetThreadPriority(int p) {
    if (!::SetThreadPriority(m_hThread, p)) return FALSE;
    m_nFFPriority = p;
    return TRUE;
}
DWORD CWinThread::SuspendThread() { return ::SuspendThread(m_hThread); }
DWORD CWinThread::ResumeThread() { return ::ResumeThread(m_hThread); }
BOOL CWinThread::InitInstance() { return FALSE; }
int CWinThread::Run() { return ExitInstance(); }
int CWinThread::ExitInstance() { return 0; }
void CWinThread::Delete() { if (m_bAutoDelete) delete this; }

CWinThread* AfxBeginThread(AFX_THREADPROC fn, LPVOID p, int prio, UINT stack, DWORD flags, LPSECURITY_ATTRIBUTES sa) {
    CWinThread* t = new CWinThread(fn, p);
    if (!t->CreateThread(flags | CREATE_SUSPENDED, stack, sa)) { delete t; return nullptr; }
    t->SetThreadPriority(prio);
    if (!(flags & CREATE_SUSPENDED)) t->ResumeThread();
    return t;
}

void AfxEndThread(UINT code, BOOL del) {
    CWinThread* t = t_afxThread;
    t_afxThread = nullptr;
    if (t && del) t->Delete();
    ExitThread(code);
}
