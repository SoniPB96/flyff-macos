// Headless test of the "user2" package (compat/src/user2_win.cpp, user2_mac.mm, the user2 hooks in user_win.cpp,
// GetModuleFileName's FF_MODULE_DIR rule in kernel_fs.cpp, CWinThread/AfxBeginThread from ff_afx.h).
// Built and run by tests/run_user2_test.sh (SDL offscreen video, compiled like the game). Exit code 0 = all passed.
#include "ff_api_user2.h"
#pragma push_macro("long")
#undef long
#include <SDL3/SDL.h>
#include <sys/sysctl.h>
#pragma pop_macro("long")

bool ff_user_sdl();
HWND ff_user_main_window();
bool ff_user2_app_activity();

static int g_fail = 0, g_pass = 0;
static void check(bool ok, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char buf[512];
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    printf("%s  %s\n", ok ? "ok  " : "FAIL", buf);
    if (ok) g_pass++; else g_fail++;
}

static HWND g_main, g_splash;
static LRESULT proc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProc(h, m, w, l); }
static void drain() { MSG m; while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) {} }
static void pushKey() {
    SDL_Event e = {};
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.windowID = SDL_GetWindowID((SDL_Window*)g_main); e.key.scancode = SDL_SCANCODE_A; e.key.key = SDLK_A; e.key.down = true;
    SDL_PushEvent(&e);
}
// runs fn on a port thread and waits for it
static void onThread(std::function<void()> fn) {
    HANDLE t = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD { (*(std::function<void()>*)p)(); return 0; }, &fn, 0, nullptr);
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}
// runs fn on a port thread after ms milliseconds (returns the handle; caller waits/closes)
struct Later { DWORD ms; std::function<void()> fn; };
static HANDLE later(DWORD ms, std::function<void()> fn) {
    Later* l = new Later{ ms, fn };
    return CreateThread(nullptr, 0, [](LPVOID p) -> DWORD { Later* l = (Later*)p; Sleep(l->ms); l->fn(); delete l; return 0; }, l, 0, nullptr);
}

// ---------------------------------------------------------------- GetModuleFileName / FF_MODULE_DIR
static void moduleTests() {
    char buf[1024], cwd[1024], before[1024];
    unsetenv("FF_MODULE_DIR");
    DWORD n = GetModuleFileName(NULL, buf, sizeof buf);
    check(n > 0 && strstr(buf, "\\user2_test") && !strchr(buf, '/'), "GetModuleFileName without FF_MODULE_DIR: the executable (%s)", buf);
    setenv("FF_MODULE_DIR", "/Some Data/Folder/", 1);
    n = GetModuleFileName(NULL, buf, sizeof buf);
    check(n == strlen("\\Some Data\\Folder\\Neuz.exe") && !strcmp(buf, "\\Some Data\\Folder\\Neuz.exe"), "FF_MODULE_DIR=/Some Data/Folder/ -> %s (%u)", buf, n);
    char small[8];
    n = GetModuleFileName(NULL, small, sizeof small);
    check(n == sizeof small && GetLastError() == ERROR_INSUFFICIENT_BUFFER && !strcmp(small, "\\Some D"), "short buffer: truncated, ERROR_INSUFFICIENT_BUFFER");
    // DC's crash handler: SetCurrentDirectoryA(<folder of the module path>) must keep the data folder
    getcwd(before, sizeof before);
    setenv("FF_MODULE_DIR", before, 1);
    GetModuleFileName(NULL, buf, sizeof buf);
    *strrchr(buf, '\\') = 0;
    BOOL ok = SetCurrentDirectory(buf);
    getcwd(cwd, sizeof cwd);
    check(ok && !strcmp(cwd, before), "SetCurrentDirectory(module folder %s) keeps cwd %s", buf, cwd);
}

// ---------------------------------------------------------------- windows, focus semantics, ownership
static void windowTests() {
    check(ff_user_sdl(), "SDL video up (driver %s)", SDL_GetCurrentVideoDriver());
    check(ff_user2_app_activity(), "App Nap disabled: NSProcessInfo activity held since ff_user_sdl()");
    WNDCLASS wc = {};
    wc.lpfnWndProc = proc; wc.lpszClassName = "User2Test";
    RegisterClass(&wc);
    wc.lpszClassName = "SplashScreen";
    RegisterClass(&wc);
    g_splash = CreateWindowEx(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "SplashScreen", "", WS_POPUP | WS_VISIBLE, 0, 0, 100, 50, nullptr, nullptr, nullptr, nullptr);
    g_main = CreateWindowEx(0, "User2Test", "Dragon Crusade", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 60, 640, 480, nullptr, nullptr, nullptr, nullptr);
    HWND child = CreateWindowEx(0, "User2Test", "child", WS_CHILD, 0, 0, 10, 10, g_main, nullptr, nullptr, nullptr);
    check(g_splash && g_main && child, "windows created");
    check(ff_user_main_window() == g_main, "a layered splash created first does not become the main window");
    check(!IsWindowVisible(g_splash) && IsWindowVisible(g_main), "layered window stays off screen, main window shown");
    POINT pt = { 300, 200 }; SIZE sz = { 120, 80 };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, 1 };
    check(UpdateLayeredWindow(g_splash, nullptr, &pt, &sz, nullptr, nullptr, 0, &bf, ULW_ALPHA), "UpdateLayeredWindow(splash) TRUE");
    RECT r;
    GetWindowRect(g_splash, &r);
    check(r.left == 300 && r.top == 200 && r.right == 420 && r.bottom == 280, "  pptDst/psize applied (%d,%d,%d,%d)", r.left, r.top, r.right, r.bottom);
    check(!UpdateLayeredWindow(g_main, nullptr, &pt, &sz, nullptr, nullptr, 0, &bf, ULW_ALPHA) && GetLastError() == ERROR_INVALID_PARAMETER,
          "UpdateLayeredWindow(non-layered window) FALSE");

    // focus: per thread for Active/Focus, global for Foreground
    SetFocus(g_main);
    DWORD uiTid = GetCurrentThreadId();
    check(GetActiveWindow() == g_main && GetFocus() == g_main && GetForegroundWindow() == g_main, "UI thread: active = focus = foreground = main window");
    HWND act = (HWND)1, foc = (HWND)1, fg = nullptr;
    DWORD tid = 0, pid = 0, wtid = 0;
    onThread([&] { act = GetActiveWindow(); foc = GetFocus(); fg = GetForegroundWindow(); wtid = GetCurrentThreadId(); tid = GetWindowThreadProcessId(g_main, &pid); });
    check(!act && !foc && fg == g_main, "worker thread: GetActiveWindow/GetFocus NULL, GetForegroundWindow = main");
    check(act != fg, "  worker: GetActiveWindow()==GetForegroundWindow() is false (game in front)");
    check(tid == uiTid && tid != wtid && pid == (DWORD)getpid(), "GetWindowThreadProcessId from a worker: UI thread %u, pid %u", tid, pid);
    SetFocus(nullptr);                                   // another application in front
    onThread([&] { act = GetActiveWindow(); fg = GetForegroundWindow(); });
    check(!act && fg == GetDesktopWindow() && fg != nullptr, "game in background: foreground = desktop stand-in, comparison false again");
    pid = 1;
    check(GetWindowThreadProcessId(GetDesktopWindow(), &pid) == 0 && pid == 0, "GetWindowThreadProcessId(desktop stand-in) = 0, pid 0 (not ours)");
    check(GetWindowThreadProcessId(child, nullptr) == uiTid, "child window belongs to the UI thread");
    SetFocus(g_main);

    // EnumWindows + a title-scanning callback, from a worker thread
    struct Scan { int count; bool sawMain, sawChild, other; } s = {};
    WNDENUMPROC cb = [](HWND h, LPARAM lp) -> BOOL {
        Scan* s = (Scan*)lp;
        s->count++;
        int len = GetWindowTextLengthA(h);
        char t[256] = "";
        if (len > 0) GetWindowTextA(h, t, len + 1);
        if (h == g_main) s->sawMain = len == 14 && !strcmp(t, "Dragon Crusade");
        if (strstr(t, "Some Other App")) s->other = true;
        return TRUE;
    };
    BOOL er = FALSE;
    onThread([&] { er = EnumWindows(cb, (LPARAM)&s); });
    check(er && s.count == 2 && s.sawMain && !s.other, "EnumWindows from a worker: %d top-level windows (main + splash), titles readable, no foreign windows", s.count);
    int stops = 0;
    check(!EnumWindows([](HWND, LPARAM lp) -> BOOL { ++*(int*)lp; return FALSE; }, (LPARAM)&stops) && stops == 1, "callback FALSE stops, EnumWindows FALSE");
    check(GetWindowTextLengthW(g_main) == 14 && GetWindowTextLength(child) == 5, "GetWindowTextLengthW / A");
    check(GetWindowTextLengthA((HWND)0x1234) == 0 && GetLastError() == ERROR_INVALID_WINDOW_HANDLE, "GetWindowTextLength(bad hwnd) 0, ERROR_INVALID_WINDOW_HANDLE");
}

// ---------------------------------------------------------------- GetLastInputInfo
static void inputTests() {
    LASTINPUTINFO li = { 0, 0 };
    check(!GetLastInputInfo(&li), "GetLastInputInfo with cbSize 0 fails");
    li.cbSize = sizeof li;
    drain();
    check(GetLastInputInfo(&li), "GetLastInputInfo TRUE");
    DWORD t0 = li.dwTime;
    Sleep(20);
    drain();
    GetLastInputInfo(&li);
    check(li.dwTime == t0, "no input: dwTime unchanged (%u)", li.dwTime);
    Sleep(30);
    DWORD before = GetTickCount();
    pushKey();
    drain();
    GetLastInputInfo(&li);
    check(li.dwTime >= before && li.dwTime <= GetTickCount() && li.dwTime >= t0 + 30, "key event: dwTime = GetTickCount() of the event (%u, was %u)", li.dwTime, t0);
    DWORD tli = 0;
    onThread([&] { LASTINPUTINFO l = { sizeof l, 0 }; if (GetLastInputInfo(&l)) tli = l.dwTime; });
    check(tli == li.dwTime, "same value from a worker thread");
}

// ---------------------------------------------------------------- MsgWaitForMultipleObjects
static DWORD since(DWORD t) { return GetTickCount() - t; }
static void waitTests() {
    MSG m;
    drain();
    DWORD t = GetTickCount();
    DWORD r = MsgWaitForMultipleObjects(0, nullptr, FALSE, 120, QS_ALLINPUT);
    DWORD el = since(t);
    check(r == WAIT_TIMEOUT && el >= 118 && el < 220, "DC idle wait (0 handles, 120 ms, QS_ALLINPUT), nothing queued: WAIT_TIMEOUT after %u ms", el);

    pushKey();
    t = GetTickCount();
    r = MsgWaitForMultipleObjects(0, nullptr, FALSE, 1000, QS_ALLINPUT);
    el = since(t);
    check(r == WAIT_OBJECT_0 && el < 50, "key event: WAIT_OBJECT_0 + 0 after %u ms", el);
    check(PeekMessage(&m, nullptr, 0, 0, PM_NOREMOVE) && m.message == WM_KEYDOWN, "  the message is still queued");
    r = MsgWaitForMultipleObjects(0, nullptr, FALSE, 40, QS_ALLINPUT);
    check(r == WAIT_TIMEOUT, "after PeekMessage it is not new input any more: WAIT_TIMEOUT");
    r = MsgWaitForMultipleObjectsEx(0, nullptr, 40, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    check(r == WAIT_OBJECT_0, "MWMO_INPUTAVAILABLE: queued input counts: WAIT_OBJECT_0");
    drain();

    PostMessage(g_main, WM_USER + 5, 0, 0);
    r = MsgWaitForMultipleObjects(0, nullptr, FALSE, 40, QS_KEY | QS_MOUSE);
    check(r == WAIT_TIMEOUT, "posted message vs wake mask QS_KEY|QS_MOUSE: WAIT_TIMEOUT");
    r = MsgWaitForMultipleObjects(0, nullptr, FALSE, 40, QS_POSTMESSAGE);
    check(r == WAIT_OBJECT_0, "posted message vs QS_POSTMESSAGE: WAIT_OBJECT_0");
    drain();

    HANDLE poster = later(60, [] { PostMessage(g_main, WM_USER + 6, 0, 0); });
    t = GetTickCount();
    r = MsgWaitForMultipleObjects(0, nullptr, FALSE, 2000, QS_ALLINPUT);
    el = since(t);
    check(r == WAIT_OBJECT_0 && el >= 55 && el < 120, "PostMessage from another thread wakes the wait after %u ms", el);
    WaitForSingleObject(poster, INFINITE); CloseHandle(poster);
    drain();

    SetTimer(g_main, 77, 40, nullptr);
    t = GetTickCount();
    r = MsgWaitForMultipleObjects(0, nullptr, FALSE, 2000, QS_TIMER);
    el = since(t);
    check(r == WAIT_OBJECT_0 && el >= 35 && el < 100, "SetTimer(40 ms) wakes QS_TIMER after %u ms", el);
    KillTimer(g_main, 77);
    drain();

    HANDLE ev = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    HANDLE setter = later(50, [ev] { SetEvent(ev); });
    t = GetTickCount();
    r = MsgWaitForMultipleObjects(1, &ev, FALSE, 2000, QS_ALLINPUT);
    el = since(t);
    check(r == WAIT_OBJECT_0 && el >= 45 && el < 120, "UI thread, event set by a worker: WAIT_OBJECT_0 after %u ms", el);
    WaitForSingleObject(setter, INFINITE); CloseHandle(setter);
    pushKey();
    SetEvent(ev);
    check(MsgWaitForMultipleObjects(1, &ev, FALSE, 0, QS_ALLINPUT) == WAIT_OBJECT_0, "event and input both ready: the handle wins (index 0)");
    check(MsgWaitForMultipleObjects(1, &ev, FALSE, 0, QS_ALLINPUT) == WAIT_OBJECT_0 + 1, "auto-reset consumed; input left: WAIT_OBJECT_0 + 1");
    check(MsgWaitForMultipleObjects(1, &ev, TRUE, 30, QS_ALLINPUT) == WAIT_TIMEOUT, "wait-all: input but handle unsignaled: WAIT_TIMEOUT");
    SetEvent(ev);
    check(MsgWaitForMultipleObjects(1, &ev, TRUE, 30, QS_ALLINPUT) == WAIT_OBJECT_0, "wait-all: handle and input: WAIT_OBJECT_0");
    drain();

    // CGrassHQ worker: one event, INFINITE, no queue on that thread
    pushKey();                                           // queued for the UI thread; the worker must not see it
    struct G { HANDLE ev; DWORD r, el, q; } g = { ev, 0, 0, 0 };
    HANDLE grass = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD {
        G* g = (G*)p;
        g->q = MsgWaitForMultipleObjects(1, &g->ev, FALSE, 40, QS_ALLINPUT);
        DWORD t = GetTickCount();
        g->r = MsgWaitForMultipleObjects(1, &g->ev, FALSE, INFINITE, QS_ALLINPUT);
        g->el = GetTickCount() - t;
        return 0;
    }, &g, 0, nullptr);
    Sleep(100);
    SetEvent(ev);
    WaitForSingleObject(grass, INFINITE); CloseHandle(grass);
    check(g.q == WAIT_TIMEOUT, "worker thread: queued UI input does not end its wait (WAIT_TIMEOUT)");
    check(g.r == WAIT_OBJECT_0 && g.el >= 40, "worker thread, INFINITE: WAIT_OBJECT_0 when the event is set (%u ms)", g.el);
    DWORD w0 = 0;
    t = GetTickCount();
    onThread([&] { w0 = MsgWaitForMultipleObjects(0, nullptr, FALSE, 30, QS_ALLINPUT); });
    el = since(t);
    check(w0 == WAIT_TIMEOUT && el >= 28, "worker thread, 0 handles: WAIT_TIMEOUT after %u ms", el);
    drain();
    CloseHandle(ev);

    check(MsgWaitForMultipleObjects(MAXIMUM_WAIT_OBJECTS, nullptr, FALSE, 0, QS_ALLINPUT) == WAIT_FAILED, "64 handles: WAIT_FAILED");
    check(MsgWaitForMultipleObjects(1, nullptr, FALSE, 0, QS_ALLINPUT) == WAIT_FAILED && GetLastError() == ERROR_INVALID_PARAMETER, "NULL handle array: WAIT_FAILED, ERROR_INVALID_PARAMETER");
    HANDLE bogus = (HANDLE)&g_fail;
    check(MsgWaitForMultipleObjects(1, &bogus, FALSE, 0, QS_ALLINPUT) == WAIT_FAILED, "invalid handle: WAIT_FAILED");
}

// ---------------------------------------------------------------- monitors, display devices
static void monitorTests() {
    int nd = 0;
    SDL_DisplayID* ids = SDL_GetDisplays(&nd);
    SDL_free(ids);
    HMONITOR prim = (HMONITOR)(uintptr_t)SDL_GetPrimaryDisplay();
    HMONITOR hm = MonitorFromWindow(g_main, MONITOR_DEFAULTTONEAREST);
    check(hm && hm == prim && hm == (HMONITOR)(uintptr_t)SDL_GetDisplayForWindow((SDL_Window*)g_main),
          "MonitorFromWindow = the SDL display id (as DXVK's GetAdapterMonitor) %p", hm);
    MONITORINFOEX mi = {};
    mi.cbSize = sizeof mi;
    RECT desk, work, wr;
    GetWindowRect(GetDesktopWindow(), &desk);
    SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0);
    GetWindowRect(g_main, &wr);
    check(GetMonitorInfo(hm, &mi), "GetMonitorInfoA(MONITORINFOEX) TRUE");
    check(EqualRect(&mi.rcMonitor, &desk) && EqualRect(&mi.rcWork, &work) && (mi.dwFlags & MONITORINFOF_PRIMARY),
          "  rcMonitor (%d,%d,%d,%d) = desktop, rcWork = work area, primary", mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom);
    POINT c = { (wr.left + wr.right) / 2, (wr.top + wr.bottom) / 2 };
    check(PtInRect(&mi.rcMonitor, c), "  the window's centre lies on it");
    check(!strcmp(mi.szDevice, "\\\\.\\DISPLAY1"), "  szDevice %s", mi.szDevice);
    MONITORINFO mi0 = { sizeof mi0 };
    check(GetMonitorInfoA(hm, &mi0) && EqualRect(&mi0.rcMonitor, &desk), "GetMonitorInfoA(MONITORINFO) TRUE");
    MONITORINFOEXW mw = {};
    mw.cbSize = sizeof mw;
    check(GetMonitorInfoW(hm, &mw) && !wcscmp(mw.szDevice, L"\\\\.\\DISPLAY1"), "GetMonitorInfoW(MONITORINFOEXW) szDevice");
    mi.cbSize = 12;
    check(!GetMonitorInfoA(hm, &mi), "bad cbSize: FALSE");
    mi0.cbSize = sizeof mi0;
    check(!GetMonitorInfoA((HMONITOR)(uintptr_t)0x7777, &mi0) && GetLastError() == ERROR_INVALID_MONITOR_HANDLE, "unknown HMONITOR: FALSE");
    POINT off = { 100000, 100000 };
    check(!MonitorFromPoint(off, MONITOR_DEFAULTTONULL) && MonitorFromPoint(off, MONITOR_DEFAULTTOPRIMARY) == prim &&
          MonitorFromPoint(off, MONITOR_DEFAULTTONEAREST) == prim, "MonitorFromPoint off screen: NULL / primary / nearest");
    check(MonitorFromPoint(c, MONITOR_DEFAULTTONULL) == prim, "MonitorFromPoint(window centre) = primary");
    RECT on = { desk.left + 10, desk.top + 10, desk.left + 50, desk.top + 50 };
    check(MonitorFromRect(&on, MONITOR_DEFAULTTONULL) == prim && !MonitorFromRect(nullptr, MONITOR_DEFAULTTONULL), "MonitorFromRect");
    check(!MonitorFromWindow((HWND)0x1234, MONITOR_DEFAULTTONULL) && MonitorFromWindow((HWND)0x1234, MONITOR_DEFAULTTOPRIMARY) == prim, "MonitorFromWindow(bad hwnd): per flags");
    struct E { int n; RECT r; } e = {};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT r, LPARAM lp) -> BOOL { E* e = (E*)lp; if (!e->n++) e->r = *r; return TRUE; }, (LPARAM)&e);
    check(e.n == nd && EqualRect(&e.r, &desk), "EnumDisplayMonitors: %d monitor(s), first = desktop", e.n);
    RECT clip = { desk.left + 5, desk.top + 5, desk.left + 25, desk.top + 15 };
    e = {};
    EnumDisplayMonitors(nullptr, &clip, [](HMONITOR, HDC, LPRECT r, LPARAM lp) -> BOOL { E* e = (E*)lp; if (!e->n++) e->r = *r; return TRUE; }, (LPARAM)&e);
    check(e.n == 1 && EqualRect(&e.r, &clip), "EnumDisplayMonitors with a clip rect");

    char brand[128] = ""; size_t bn = sizeof brand;
    sysctlbyname("machdep.cpu.brand_string", brand, &bn, nullptr, 0);
    DISPLAY_DEVICE dd = {};
    dd.cb = sizeof dd;
    check(EnumDisplayDevices(nullptr, 0, &dd, 0), "EnumDisplayDevicesA(NULL, 0) TRUE");
    check(!strcmp(dd.DeviceName, "\\\\.\\DISPLAY1") && !strcmp(dd.DeviceString, brand) && (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) &&
          (dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && !strncmp(dd.DeviceID, "PCI\\VEN_106B&", 13),
          "  %s \"%s\" flags 0x%x %s", dd.DeviceName, dd.DeviceString, dd.StateFlags, dd.DeviceID);
    // DC 0xd235b0: upper-case DeviceString, look for NVIDIA / GEFORCE / RADEON / AMD
    char up[256];
    snprintf(up, sizeof up, "%s", dd.DeviceString);
    for (char* p = up; *p; p++) *p = (char)toupper((unsigned char)*p);
    const char* hit = strstr(up, "NVIDIA") ? "NVIDIA" : strstr(up, "GEFORCE") ? "GEFORCE" : strstr(up, "RADEON") ? "RADEON" : strstr(up, "AMD") ? "AMD" : nullptr;
    check(!hit, "  DC's vendor check matches no vendor (\"%s\")", up);
    check(!EnumDisplayDevicesA(nullptr, (DWORD)nd, &dd, 0), "adapter index %d: FALSE", nd);
    DISPLAY_DEVICE md = {};
    md.cb = sizeof md;
    check(EnumDisplayDevicesA("\\\\.\\DISPLAY1", 0, &md, 0) && !strcmp(md.DeviceName, "\\\\.\\DISPLAY1\\Monitor0") && md.DeviceString[0] &&
          (md.StateFlags & DISPLAY_DEVICE_ACTIVE), "monitor of DISPLAY1: %s \"%s\"", md.DeviceName, md.DeviceString);
    check(!EnumDisplayDevicesA("\\\\.\\DISPLAY1", 1, &md, 0) && !EnumDisplayDevicesA("\\\\.\\DISPLAY9", 0, &md, 0), "no second monitor, no DISPLAY9");
    DISPLAY_DEVICEW dw = {};
    dw.cb = sizeof dw;
    std::wstring wb;
    for (const char* p = brand; *p; p++) wb += (wchar_t)*p;
    check(EnumDisplayDevicesW(nullptr, 0, &dw, 0) && !wcscmp(dw.DeviceName, L"\\\\.\\DISPLAY1") && wb == dw.DeviceString, "EnumDisplayDevicesW");
    dw.cb = sizeof dw;
    check(EnumDisplayDevicesW(L"\\\\.\\DISPLAY1", 0, &dw, 0) && !wcscmp(dw.DeviceName, L"\\\\.\\DISPLAY1\\Monitor0"), "EnumDisplayDevicesW(monitor)");
    dd.cb = 0;
    check(!EnumDisplayDevicesA(nullptr, 0, &dd, 0), "cb 0: FALSE");
    DISPLAY_DEVICE old = {};
    old.cb = offsetof(DISPLAY_DEVICEA, DeviceID);
    check(EnumDisplayDevicesA(nullptr, 0, &old, 0) && old.DeviceString[0] && !old.DeviceID[0], "short (old) structure: filled up to cb");
}

// ---------------------------------------------------------------- gamma
static void gammaTests() {
    WORD ramp[3][256], back[3][256];
    setenv("FF_GAMMA", "0", 1);
    check(!GetDeviceGammaRamp(GetDC(g_main), ramp) && !SetDeviceGammaRamp(GetDC(g_main), ramp), "FF_GAMMA=0: Get/SetDeviceGammaRamp FALSE (fallback path)");
    unsetenv("FF_GAMMA");
    check(!GetDeviceGammaRamp(nullptr, nullptr), "NULL ramp: FALSE");
    if (!GetDeviceGammaRamp(GetDC(g_main), ramp)) {
        check(true, "GetDeviceGammaRamp FALSE: no CoreGraphics display access here (clean fallback)");
        return;
    }
    bool mono = true;
    for (int c = 0; c < 3; c++) for (int i = 1; i < 256; i++) mono &= ramp[c][i] >= ramp[c][i - 1];
    check(mono && ramp[0][255] > ramp[0][0], "GetDeviceGammaRamp TRUE: monotonic ramp %u..%u", ramp[0][0], ramp[0][255]);
    // Opt-in: any Set makes macOS restore the ColorSync tables of the display when this process ends, which also
    // undoes a gamma ramp another program (e.g. a running client under CrossOver) has set.
    if (!getenv("FF_USER2_GAMMA_SET")) { printf("      (SetDeviceGammaRamp skipped: FF_USER2_GAMMA_SET=1 to write the current ramp back)\n"); return; }
    check(SetDeviceGammaRamp(GetDC(g_main), ramp), "SetDeviceGammaRamp(current ramp) TRUE");
    GetDeviceGammaRamp(GetDC(g_main), back);
    int maxd = 0;
    for (int c = 0; c < 3; c++) for (int i = 0; i < 256; i++) maxd = (std::max)(maxd, abs((int)back[c][i] - (int)ramp[c][i]));
    check(maxd <= 512, "  read back within %d/65535", maxd);
}

// ---------------------------------------------------------------- flash, OLE
static void miscTests() {
    FLASHWINFO f = { 0, g_main, FLASHW_ALL | FLASHW_TIMERNOFG, 3, 0 };
    check(!FlashWindowEx(&f) && GetLastError() == ERROR_INVALID_PARAMETER, "FlashWindowEx with cbSize 0: FALSE");
    f.cbSize = sizeof f;
    DWORD t = GetTickCount();
    BOOL was = FlashWindowEx(&f);
    check(was == TRUE && since(t) < 50, "FlashWindowEx(FLASHW_ALL|TIMERNOFG) returns at once, previous state active");
    f.dwFlags = FLASHW_STOP;
    FlashWindowEx(&f);
    SetFocus(nullptr);
    check(!FlashWindow(g_main, TRUE) && !FlashWindow(g_main, FALSE), "FlashWindow on an inactive window: FALSE (was inactive)");
    BOOL fw = TRUE;
    onThread([&] { f.dwFlags = FLASHW_TRAY; fw = FlashWindowEx(&f); });
    check(!fw, "FlashWindowEx from a worker thread does not block");
    SetFocus(g_main);

    check(OleInitialize(nullptr) == S_OK && OleInitialize(nullptr) == S_FALSE, "OleInitialize: S_OK, then S_FALSE");
    HRESULT other = E_FAIL;
    onThread([&] { other = OleInitialize(nullptr); OleUninitialize(); });
    check(other == S_OK, "another thread: S_OK");
    OleUninitialize(); OleUninitialize(); OleUninitialize();   // one extra is harmless
    check(OleInitialize(nullptr) == S_OK, "after balanced OleUninitialize: S_OK again");
    OleUninitialize();
    int dummy;
    check(OleInitialize(&dummy) == E_INVALIDARG, "reserved != NULL: E_INVALIDARG");
}

// ---------------------------------------------------------------- MFC threads
static volatile int g_ran = 0, g_deleted = 0;
static DWORD g_threadTid = 0;
static UINT workerFn(LPVOID p) { g_threadTid = GetCurrentThreadId(); g_ran = *(int*)p; return 7; }
static UINT endFn(LPVOID) { AfxEndThread(9); g_ran = -1; return 1; }
struct MyThread : CWinThread {
    ~MyThread() override { g_deleted++; }
    BOOL InitInstance() override { g_ran = 42; return TRUE; }
    int Run() override { return 5; }
};
static void afxTests() {
    int arg = 3;
    g_ran = 0;
    CWinThread* t = AfxBeginThread(workerFn, &arg, THREAD_PRIORITY_ABOVE_NORMAL, 0, CREATE_SUSPENDED);
    check(t && t->m_hThread && t->m_nThreadID && t->m_bAutoDelete, "AfxBeginThread(CREATE_SUSPENDED): handle, id, m_bAutoDelete TRUE");
    Sleep(30);
    check(g_ran == 0, "  suspended: not running yet");
    check(t->GetThreadPriority() == THREAD_PRIORITY_ABOVE_NORMAL, "  priority %d", t->GetThreadPriority());
    t->m_bAutoDelete = FALSE;
    check(t->ResumeThread() == 1, "  ResumeThread returns the previous count 1");
    check(WaitForSingleObject(*t, 2000) == WAIT_OBJECT_0 && g_ran == 3, "  ran with its parameter, handle signaled (operator HANDLE)");
    DWORD code = 0;
    GetExitCodeThread(t->m_hThread, &code);
    check(code == 7 && g_threadTid == t->m_nThreadID, "  exit code %u, m_nThreadID = the thread's id", code);
    delete t;

    g_ran = 0;
    t = AfxBeginThread(endFn, nullptr, THREAD_PRIORITY_NORMAL, 0, CREATE_SUSPENDED);
    t->m_bAutoDelete = FALSE;
    t->ResumeThread();
    WaitForSingleObject(t->m_hThread, 2000);
    GetExitCodeThread(t->m_hThread, &code);
    check(code == 9 && g_ran == 0, "AfxEndThread(9) ends the thread (exit code %u)", code);
    delete t;

    g_deleted = 0; g_ran = 0;
    MyThread* mt = new MyThread;
    check(mt->CreateThread(), "derived CWinThread: CreateThread TRUE");
    for (int i = 0; i < 200 && !g_deleted; i++) Sleep(5);
    check(g_ran == 42 && g_deleted == 1, "  InitInstance ran, auto-deleted when done");

    g_ran = 0;
    t = AfxBeginThread(workerFn, &arg);             // default: auto-delete, starts at once
    for (int i = 0; i < 200 && g_ran != 3; i++) Sleep(5);
    check(t && g_ran == 3, "AfxBeginThread(fn, param) runs at once");
}

// Manual check in a normal Terminal (real window): build/user2/user2_test --gui
// Dims the display for 1.5 s (gamma ramp), bounces the Dock icon while another app is in front, and measures the
// Sleep(1000) jitter a worker thread sees while the game is in the background (App Nap must not stretch it).
static int gui() {
    ff_user_sdl();
    WNDCLASS wc = {};
    wc.lpfnWndProc = proc; wc.lpszClassName = "User2Gui";
    RegisterClass(&wc);
    g_main = CreateWindowEx(0, "User2Gui", "user2 GUI check", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 480, 270, nullptr, nullptr, nullptr, nullptr);
    MONITORINFOEX mi = {};
    mi.cbSize = sizeof mi;
    GetMonitorInfo(MonitorFromWindow(g_main, MONITOR_DEFAULTTONEAREST), &mi);
    DISPLAY_DEVICE dd = {};
    dd.cb = sizeof dd;
    EnumDisplayDevices(nullptr, 0, &dd, 0);
    printf("monitor %s (%d,%d)-(%d,%d) work (%d,%d)-(%d,%d); adapter \"%s\"\n", mi.szDevice, mi.rcMonitor.left, mi.rcMonitor.top,
           mi.rcMonitor.right, mi.rcMonitor.bottom, mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom, dd.DeviceString);
    WORD ramp[3][256], dim[3][256];
    if (GetDeviceGammaRamp(nullptr, ramp)) {
        for (int c = 0; c < 3; c++) for (int i = 0; i < 256; i++) dim[c][i] = ramp[c][i] / 2;
        printf("gamma: dimming for 1.5 s -> %s\n", SetDeviceGammaRamp(nullptr, dim) ? "ok" : "FAILED");
        Sleep(1500);
        SetDeviceGammaRamp(nullptr, ramp);
    } else printf("gamma: GetDeviceGammaRamp FALSE\n");
    printf("switch to another application now; in 5 s the Dock icon bounces until you come back\n");
    for (DWORD t = GetTickCount(); GetTickCount() - t < 5000;) { MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT); drain(); }
    FLASHWINFO f = { sizeof f, g_main, FLASHW_ALL | FLASHW_TIMERNOFG, 0, 0 };
    printf("FlashWindowEx -> %d (foreground is %s)\n", FlashWindowEx(&f), GetForegroundWindow() == g_main ? "us" : "another app");
    static volatile int worst = 0, n = 0;
    HANDLE dog = CreateThread(nullptr, 0, [](LPVOID) -> DWORD {   // timing measurement on a worker thread
        for (int i = 0; i < 15; i++) { DWORD t = GetTickCount(); Sleep(1000); int d = (int)(GetTickCount() - t); if (d > worst) worst = d; n++; }
        return 0;
    }, nullptr, 0, nullptr);
    while (WaitForSingleObject(dog, 0) == WAIT_TIMEOUT) { MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT); drain(); }
    printf("worker: worst Sleep(1000) took %d ms over %d s\n", worst, n);
    return 0;
}

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "--gui")) return gui();
    moduleTests();
    windowTests();
    inputTests();
    waitTests();
    monitorTests();
    gammaTests();
    miscTests();
    afxTests();
    printf("\nuser2_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
