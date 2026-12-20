// USER32 windows, message queue and input on SDL3 (compiled like the game: tools/cc.sh, prefix header included).
//
// Model
// - A top-level window is an SDL window and its HWND is the SDL_Window* (DXVK's SDL3 WSI needs that).
//   Child windows are bookkeeping records only (HWND = the record pointer); nothing draws them.
// - No non-client area: window rect == client rect. AdjustWindowRect is a no-op, all frame metrics are 0,
//   which keeps CreateWindow / GetWindowRect / SetWindowPos round trips exact.
// - The client size is "logical": what the game asked for (CreateWindow/SetWindowPos), i.e. the D3D backbuffer.
//   If the real SDL window has another size (desktop fullscreen, see ChangeDisplaySettings), DXVK stretches the
//   backbuffer and mouse coordinates are scaled back, so the game never notices.
//   Only WS_THICKFRAME windows follow user resizes (WM_SIZE + WM_EXITSIZEMOVE -> CD3DApplication resets).
// - Input becomes MSGs when SDL events are pumped (Peek/Get/WaitMessage). GetAsyncKeyState is updated then,
//   GetKeyState/GetCursorPos when the message is retrieved (Windows semantics).
#pragma push_macro("long")
#undef long
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <mutex>
#pragma pop_macro("long")

std::string ff_cp_to_utf8(const char* s, int n = -1);
std::string ff_utf8_to_cp(const char* s, int n = -1);
UINT ff_codepage();
void ff_user_key_from_sdl(int scancode, int keycode, int* vk, int* scan);

namespace {

struct Wnd {
    std::string cls, title;
    WNDPROC proc = nullptr;
    DWORD style = 0, exStyle = 0, classStyle = 0;
    LONG_PTR userdata = 0;
    HCURSOR classCursor = nullptr;
    SDL_Window* sdl = nullptr;      // top-level only
    HWND parent = nullptr;
    int x = 0, y = 0, w = 0, h = 0; // child: position relative to parent; top-level: logical client size
    bool visible = false, destroyed = false;
    std::map<std::string, HANDLE> props;
};

struct Timer { HWND hwnd; UINT_PTR id; UINT ms; TIMERPROC proc; Uint64 due; };

std::map<HWND, Wnd*> g_wnds;
std::map<std::string, WNDCLASS> g_classes;
std::map<std::string, std::string> g_classNames;
HWND g_main = nullptr, g_focus = nullptr, g_capture = nullptr;
std::recursive_mutex g_qm;          // ponytail: one lock for queue and timers; PostMessage is the only cross-thread entry
std::deque<MSG> g_q;
std::vector<Timer> g_timers;
UINT_PTR g_nextTimerId = 0x7F00;
bool g_quit = false;
int g_quitCode = 0;
BYTE g_async[256], g_asyncPressed[256], g_sync[256];
POINT g_cursor = { 0, 0 };          // screen coordinates as of the last retrieved mouse message (GetCursorPos)
POINT g_pumpPt = { 0, 0 };          // screen coordinates of the newest mouse event (MSG.pt of new messages)
LONG g_lastMsgTime = 0;
int g_fakeW = 0, g_fakeH = 0;       // ChangeDisplaySettings(CDS_FULLSCREEN) size, 0 = desktop
bool g_fakeFull = false;
float g_wheelAcc = 0;
// user2 (compat/src/user2_win.cpp): static init runs on the main thread, which owns every SDL/Cocoa window = the UI thread
DWORD g_uiTid = pthread_mach_thread_np(pthread_self());
DWORD g_lastInput = GetTickCount();  // GetLastInputInfo: GetTickCount() of the last keyboard/mouse event
size_t g_qNew = 0;                   // the newest g_qNew entries of g_q arrived after the last Peek/GetMessage

std::string lower(const char* s) { std::string r = s ? s : ""; for (auto& c : r) c = (char)tolower((unsigned char)c); return r; }
Wnd* W(HWND h) { auto it = g_wnds.find(h); return it == g_wnds.end() || it->second->destroyed ? nullptr : it->second; }
DWORD now() { return (DWORD)SDL_GetTicks(); }

void winPos(Wnd* w, int* x, int* y) {            // screen position of the client origin
    if (w->sdl) { SDL_GetWindowPosition(w->sdl, x, y); return; }
    int px = 0, py = 0;
    if (Wnd* p = W(w->parent)) winPos(p, &px, &py);
    *x = px + w->x; *y = py + w->y;
}

void actualSize(Wnd* w, int* aw, int* ah) {
    *aw = w->w; *ah = w->h;
    if (w->sdl) SDL_GetWindowSize(w->sdl, aw, ah);
    if (*aw <= 0) *aw = w->w;
    if (*ah <= 0) *ah = w->h;
}

Wnd* topOf(SDL_WindowID id, HWND* hwnd) {
    SDL_Window* s = SDL_GetWindowFromID(id);
    if (!s) s = (SDL_Window*)g_main;              // pushed/virtual events may carry no window id
    *hwnd = (HWND)s;
    return W(*hwnd);
}

void post(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    MSG msg = { h, m, wp, lp, now(), g_pumpPt };
    std::lock_guard<std::recursive_mutex> l(g_qm);
    g_q.push_back(msg);
    g_qNew++;
}

void setKey(BYTE* st, int vk, bool down) {
    if (vk <= 0 || vk > 255) return;
    st[vk] = (BYTE)((st[vk] & 1) | (down ? 0x80 : 0));
    auto gen = [&](int g, int l, int r) { st[g] = (BYTE)((st[g] & 1) | ((st[l] | st[r]) & 0x80)); };
    gen(VK_SHIFT, VK_LSHIFT, VK_RSHIFT);
    gen(VK_CONTROL, VK_LCONTROL, VK_RCONTROL);
    gen(VK_MENU, VK_LMENU, VK_RMENU);
}

void toggle(BYTE* st, int vk, bool on) { st[vk] = (BYTE)((st[vk] & 0x80) | (on ? 1 : 0)); }

// left/right variant of a generic modifier, from the scan code / extended bit in a key message's lParam
int specificVk(int vk, LPARAM lp) {
    int scan = (lp >> 16) & 0xFF, ext = (lp >> 24) & 1;
    if (vk == VK_SHIFT) return scan == 0x36 ? VK_RSHIFT : VK_LSHIFT;
    if (vk == VK_CONTROL) return ext ? VK_RCONTROL : VK_LCONTROL;
    if (vk == VK_MENU) return ext ? VK_RMENU : VK_LMENU;
    return vk;
}

// GetKeyState / GetCursorPos follow the messages as the game retrieves them
void retrieved(const MSG& m) {
    g_lastMsgTime = (LONG)m.time;
    switch (m.message) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
        bool down = m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN;
        int vk = (int)m.wParam;
        if (down && !(m.lParam & (1 << 30)) && vk == VK_SCROLL) g_sync[vk] ^= 1;
        setKey(g_sync, specificVk(vk, m.lParam), down);
        toggle(g_sync, VK_CAPITAL, g_async[VK_CAPITAL] & 1);   // lock states come from SDL's modifier flags
        toggle(g_sync, VK_NUMLOCK, g_async[VK_NUMLOCK] & 1);
        break;
    }
    default:
        if (m.message >= WM_MOUSEFIRST && m.message <= WM_MOUSEHWHEEL) {
            g_cursor = m.pt;
            WPARAM mk = m.wParam;                         // button state as of this message
            setKey(g_sync, VK_LBUTTON, mk & MK_LBUTTON);
            setKey(g_sync, VK_RBUTTON, mk & MK_RBUTTON);
            setKey(g_sync, VK_MBUTTON, mk & MK_MBUTTON);
            setKey(g_sync, 0x05, mk & MK_XBUTTON1);
            setKey(g_sync, 0x06, mk & MK_XBUTTON2);
        }
    }
}

WPARAM mkFlags() {
    WPARAM f = 0;
    if (g_async[VK_LBUTTON] & 0x80) f |= MK_LBUTTON;
    if (g_async[VK_RBUTTON] & 0x80) f |= MK_RBUTTON;
    if (g_async[VK_MBUTTON] & 0x80) f |= MK_MBUTTON;
    if (g_async[0x05] & 0x80) f |= MK_XBUTTON1;
    if (g_async[0x06] & 0x80) f |= MK_XBUTTON2;
    if (g_async[VK_SHIFT] & 0x80) f |= MK_SHIFT;
    if (g_async[VK_CONTROL] & 0x80) f |= MK_CONTROL;
    return f;
}

// SDL window coordinates -> logical client coordinates; updates the screen position stored in new messages
LPARAM clientPoint(Wnd* w, float fx, float fy) {
    int aw, ah, wx, wy;
    actualSize(w, &aw, &ah);
    int x = (int)floorf(fx * w->w / aw), y = (int)floorf(fy * w->h / ah);
    winPos(w, &wx, &wy);
    g_pumpPt.x = wx + x; g_pumpPt.y = wy + y;
    return MAKELPARAM(x, y);
}

void keyEvent(const SDL_KeyboardEvent& e) {
    HWND h;
    if (!topOf(e.windowID, &h)) return;
    int vk, scan;
    ff_user_key_from_sdl(e.scancode, e.key, &vk, &scan);
    if (!vk) return;
    bool wasDown = (g_async[vk] & 0x80) != 0;
    bool altBefore = (g_async[VK_MENU] & 0x80) != 0;
    if (e.down && !wasDown) g_asyncPressed[vk] = 1;
    setKey(g_async, vk, e.down);
    toggle(g_async, VK_CAPITAL, (e.mod & SDL_KMOD_CAPS) != 0);
    toggle(g_async, VK_NUMLOCK, (e.mod & SDL_KMOD_NUM) != 0);
    int gen = (vk == VK_LSHIFT || vk == VK_RSHIFT) ? VK_SHIFT : (vk == VK_LCONTROL || vk == VK_RCONTROL) ? VK_CONTROL
            : (vk == VK_LMENU || vk == VK_RMENU) ? VK_MENU : vk;
    bool alt = e.down ? (g_async[VK_MENU] & 0x80) != 0 : altBefore;
    bool ctrl = (g_async[VK_CONTROL] & 0x80) != 0;
    bool sys = (alt && !ctrl) || gen == VK_F10;
    UINT msg = e.down ? (sys ? WM_SYSKEYDOWN : WM_KEYDOWN) : (sys ? WM_SYSKEYUP : WM_KEYUP);
    LPARAM lp = 1 | ((LPARAM)(scan & 0xFF) << 16) | ((LPARAM)((scan >> 8) & 1) << 24);
    if (alt) lp |= 1 << 29;
    if (!e.down || e.repeat || wasDown) lp |= 1 << 30;
    if (!e.down) lp |= (LPARAM)1 << 31;
    post(h, msg, gen, (LPARAM)(DWORD)lp);
}

void textEvent(const SDL_TextInputEvent& e) {
    HWND h;
    if (!topOf(e.windowID, &h) || !e.text) return;
    std::string bytes = ff_utf8_to_cp(e.text);
    for (unsigned char c : bytes) post(h, WM_CHAR, c, 1);   // a double-byte character arrives as lead, trail
}

void mouseButton(const SDL_MouseButtonEvent& e) {
    HWND h;
    Wnd* w = topOf(e.windowID, &h);
    if (!w) return;
    static const struct { UINT down, up, dbl; int vk; WPARAM x; } map[] = {
        { 0, 0, 0, 0, 0 },
        { WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK, VK_LBUTTON, 0 },
        { WM_MBUTTONDOWN, WM_MBUTTONUP, WM_MBUTTONDBLCLK, VK_MBUTTON, 0 },
        { WM_RBUTTONDOWN, WM_RBUTTONUP, WM_RBUTTONDBLCLK, VK_RBUTTON, 0 },
        { WM_XBUTTONDOWN, WM_XBUTTONUP, WM_XBUTTONDBLCLK, 0x05, XBUTTON1 },
        { WM_XBUTTONDOWN, WM_XBUTTONUP, WM_XBUTTONDBLCLK, 0x06, XBUTTON2 },
    };
    if (e.button < 1 || e.button > 5) return;
    const auto& b = map[e.button];
    if (e.down) g_asyncPressed[b.vk] = 1;
    setKey(g_async, b.vk, e.down);
    LPARAM lp = clientPoint(w, e.x, e.y);
    // SDL counts clicks with the system double-click time/distance; 2nd, 4th... click of a run = double click
    UINT m = !e.down ? b.up : ((w->classStyle & CS_DBLCLKS) && e.clicks >= 2 && e.clicks % 2 == 0) ? b.dbl : b.down;
    post(h, m, mkFlags() | (b.x << 16), lp);
}

void windowEvent(const SDL_WindowEvent& e) {
    HWND h;
    Wnd* w = topOf(e.windowID, &h);
    if (!w || (HWND)SDL_GetWindowFromID(e.windowID) != h) return;
    switch (e.type) {
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        g_focus = h;
        post(h, WM_ACTIVATEAPP, TRUE, 0);
        post(h, WM_ACTIVATE, WA_ACTIVE, 0);
        post(h, WM_SETFOCUS, 0, 0);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (g_focus == h) g_focus = nullptr;
        post(h, WM_ACTIVATE, WA_INACTIVE, 0);
        post(h, WM_ACTIVATEAPP, FALSE, 0);
        post(h, WM_KILLFOCUS, 0, 0);
        break;
    case SDL_EVENT_WINDOW_MINIMIZED:
        post(h, WM_SIZE, SIZE_MINIMIZED, 0);
        break;
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_RESIZED: {
        bool max = (SDL_GetWindowFlags(w->sdl) & SDL_WINDOW_MAXIMIZED) != 0;
        bool follow = (w->style & WS_THICKFRAME) && !g_fakeFull;
        int aw, ah;
        actualSize(w, &aw, &ah);
        if (follow && (aw != w->w || ah != w->h)) {
            w->w = aw; w->h = ah;
            // as after a user drag on Windows; CD3DApplication pauses on ENTER and resets the device on EXIT
            post(h, WM_ENTERSIZEMOVE, 0, 0);
            post(h, WM_SIZE, max ? SIZE_MAXIMIZED : SIZE_RESTORED, MAKELPARAM(aw, ah));
            post(h, WM_EXITSIZEMOVE, 0, 0);
        } else if (e.type == SDL_EVENT_WINDOW_RESTORED) {
            post(h, WM_SIZE, SIZE_RESTORED, MAKELPARAM(w->w, w->h));
        }
        break;
    }
    case SDL_EVENT_WINDOW_MOVED:
        post(h, WM_MOVE, 0, MAKELPARAM(e.data1, e.data2));
        break;
    case SDL_EVENT_WINDOW_EXPOSED:
        post(h, WM_PAINT, 0, 0);
        break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        post(h, WM_SYSCOMMAND, SC_CLOSE, 0);
        break;
    default:
        break;
    }
}

void pump() {
    if (!SDL_WasInit(SDL_INIT_VIDEO) || !SDL_IsMainThread()) return;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if ((e.type >= SDL_EVENT_KEY_DOWN && e.type <= SDL_EVENT_TEXT_INPUT) || (e.type >= SDL_EVENT_MOUSE_MOTION && e.type <= SDL_EVENT_MOUSE_WHEEL))
            g_lastInput = GetTickCount();
        switch (e.type) {
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: keyEvent(e.key); break;
        case SDL_EVENT_TEXT_INPUT: textEvent(e.text); break;
        case SDL_EVENT_MOUSE_MOTION: {
            HWND h;
            if (Wnd* w = topOf(e.motion.windowID, &h)) post(h, WM_MOUSEMOVE, mkFlags(), clientPoint(w, e.motion.x, e.motion.y));
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: mouseButton(e.button); break;
        case SDL_EVENT_MOUSE_WHEEL: {
            HWND h;
            Wnd* w = topOf(e.wheel.windowID, &h);
            if (!w) break;
            g_wheelAcc += e.wheel.y * WHEEL_DELTA;          // trackpads deliver fractions of a notch
            int d = (int)g_wheelAcc;
            if (!d) break;
            g_wheelAcc -= d;
            clientPoint(w, e.wheel.mouse_x, e.wheel.mouse_y);
            post(h, WM_MOUSEWHEEL, mkFlags() | ((WPARAM)(WORD)(short)d << 16), MAKELPARAM(g_pumpPt.x, g_pumpPt.y));
            break;
        }
        case SDL_EVENT_QUIT:
            if (W(g_main)) post(g_main, WM_SYSCOMMAND, SC_CLOSE, 0);
            break;
        default:
            if (e.type >= SDL_EVENT_WINDOW_FIRST && e.type <= SDL_EVENT_WINDOW_LAST) windowEvent(e.window);
        }
    }
}

bool matches(const MSG& m, HWND h, UINT lo, UINT hi) {
    if (h && m.hwnd != h) return false;
    return (lo == 0 && hi == 0) || (m.message >= lo && m.message <= hi);
}

// next due timer as a WM_TIMER message (Windows: only when nothing else is queued)
bool timerMsg(MSG* out, HWND h, UINT lo, UINT hi, bool remove) {
    if (!((lo == 0 && hi == 0) || (WM_TIMER >= lo && WM_TIMER <= hi))) return false;
    Uint64 t = SDL_GetTicks();
    for (auto& tm : g_timers) {
        if (tm.due > t || (h && tm.hwnd != h)) continue;
        *out = { tm.hwnd, WM_TIMER, tm.id, (LPARAM)tm.proc, (DWORD)t, g_cursor };
        if (remove) tm.due = t + tm.ms;
        return true;
    }
    return false;
}

UINT nextTimerWait() {
    Uint64 t = SDL_GetTicks(), best = 10;
    for (auto& tm : g_timers) best = (std::min)(best, tm.due > t ? tm.due - t : (Uint64)0);
    return (UINT)best;
}

void showSdl(Wnd* w, bool show) {
    w->visible = show;
    if (!w->sdl) return;
    if (show && (w->exStyle & WS_EX_LAYERED)) return;   // user2: UpdateLayeredWindow draws nothing (DC's splash stays off screen)
    if (show) SDL_ShowWindow(w->sdl); else SDL_HideWindow(w->sdl);
}

void applyStyle(Wnd* w) {
    if (!w->sdl) return;
    SDL_SetWindowBordered(w->sdl, (w->style & WS_CAPTION) != 0);
    SDL_SetWindowResizable(w->sdl, (w->style & WS_THICKFRAME) != 0);
}

void applyFullscreen() {
    Wnd* w = W(g_main);
    if (!w || !w->sdl) return;
    // ponytail: desktop fullscreen, DXVK stretches the backbuffer to the display (aspect not kept). Letterboxing
    // would need a Present() dest rect in d3dapp.cpp plus the same offset in clientPoint().
    SDL_SetWindowFullscreenMode(w->sdl, nullptr);
    SDL_SetWindowFullscreen(w->sdl, g_fakeFull);
    SDL_SyncWindow(w->sdl);
}

} // namespace

// ---------------------------------------------------------------- SDL bring-up (lazy; also called from main)
__attribute__((weak)) bool ff_user2_app_activity() { return false; }   // user2_mac.mm: no App Nap / timer throttling

bool ff_user_sdl() {
    static bool ok = false, tried = false;
    if (tried) return ok;
    tried = true;
    ff_user2_app_activity();
    setenv("DXVK_WSI_DRIVER", "SDL3", 0);
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");     // close box -> WM_SYSCOMMAND(SC_CLOSE), the game decides
    SDL_SetHint(SDL_HINT_VIDEO_MAC_FULLSCREEN_SPACES, "0");   // fake fullscreen switches instantly, no Space animation
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");      // first click on an inactive window reaches the game
    ok = SDL_InitSubSystem(SDL_INIT_VIDEO);
    if (!ok) { fprintf(stderr, "[user] SDL_Init(VIDEO) failed: %s\n", SDL_GetError()); return ok; }
    // Pin SDL's Vulkan loader for the whole run. The game creates and releases IDirect3D9 objects before any
    // window exists (InitApp, COption::CheckResolution); without this, the second Direct3DCreate9 crashes in
    // SDL_Vulkan_GetInstanceExtensions once DXVK's WSI driver of the first one has been torn down.
    if (!SDL_Vulkan_LoadLibrary(nullptr)) fprintf(stderr, "[user] SDL_Vulkan_LoadLibrary: %s\n", SDL_GetError());
    return ok;
}

HWND ff_user_main_window() { return W(g_main) ? g_main : nullptr; }

// ---------------------------------------------------------------- hooks for compat/src/user2_win.cpp
DWORD ff_user_ui_thread() { return g_uiTid; }
DWORD ff_user_last_input() { return g_lastInput; }
// Pumps SDL (UI thread) and tells whether a message with want(message) is queued - with onlyNew only those that
// arrived after the last Peek/GetMessage. A due timer counts as WM_TIMER, a PostQuitMessage as WM_QUIT.
bool ff_user_queued(bool onlyNew, const std::function<bool(UINT)>& want) {
    pump();
    std::lock_guard<std::recursive_mutex> l(g_qm);
    size_t n = g_q.size();
    for (size_t i = onlyNew ? n - (std::min)(g_qNew, n) : 0; i < n; i++)
        if (want(g_q[i].message)) return true;
    if (g_quit && want(WM_QUIT)) return true;
    for (auto& tm : g_timers) if (tm.due <= SDL_GetTicks()) return want(WM_TIMER);
    return false;
}
// EnumWindows / GetWindowTextLength / GetWindowThreadProcessId, which DC calls from a worker thread
void ff_user_top_windows(std::vector<HWND>* out) {
    std::lock_guard<std::recursive_mutex> l(g_qm);
    for (auto& kv : g_wnds) if (!kv.second->destroyed && kv.second->sdl) out->push_back(kv.first);
}
bool ff_user_window_title(HWND h, std::string* title) {
    std::lock_guard<std::recursive_mutex> l(g_qm);
    Wnd* w = W(h);
    if (w && title) *title = w->title;
    return w != nullptr;
}

// ---------------------------------------------------------------- classes
ATOM RegisterClass(const WNDCLASS* wc) {
    static ATOM next = 0xC000;
    if (!wc || !wc->lpszClassName) return 0;
    g_classes[lower(wc->lpszClassName)] = *wc;
    g_classNames[lower(wc->lpszClassName)] = wc->lpszClassName;
    return next++;
}

ATOM RegisterClassEx(const WNDCLASSEX* wc) {
    if (!wc) return 0;
    WNDCLASS c = { wc->style, wc->lpfnWndProc, wc->cbClsExtra, wc->cbWndExtra, wc->hInstance, wc->hIcon, wc->hCursor,
                   wc->hbrBackground, wc->lpszMenuName, wc->lpszClassName };
    return RegisterClass(&c);
}

BOOL UnregisterClass(const char* name, HINSTANCE) { return g_classes.erase(lower(name)) ? TRUE : FALSE; }

BOOL GetClassInfo(HINSTANCE, const char* cls, WNDCLASS* wc) {
    auto it = g_classes.find(lower(cls));
    if (it == g_classes.end()) return FALSE;
    if (wc) *wc = it->second;
    return TRUE;
}

DWORD GetClassLong(HWND h, int index) {
    Wnd* w = W(h);
    if (!w) return 0;
    if (index == GCL_HCURSOR) return (DWORD)(uintptr_t)w->classCursor;   // ponytail: 64-bit handle truncated, like on Win64
    return 0;
}

DWORD SetClassLong(HWND h, int index, LONG v) {
    DWORD old = GetClassLong(h, index);
    Wnd* w = W(h);
    if (w && index == GCL_HCURSOR) w->classCursor = (HCURSOR)(uintptr_t)(DWORD)v;
    return old;
}

// ---------------------------------------------------------------- window lifetime
HWND CreateWindowEx(DWORD exStyle, const char* cls, const char* title, DWORD style, int x, int y, int cx, int cy,
                    HWND parent, HMENU, HINSTANCE inst, void* param) {
    Wnd* w = new Wnd;
    w->cls = cls ? cls : "";
    w->title = title ? title : "";
    w->style = style; w->exStyle = exStyle; w->parent = parent;
    auto it = g_classes.find(lower(cls));
    if (it != g_classes.end()) { w->proc = it->second.lpfnWndProc; w->classStyle = it->second.style; w->classCursor = it->second.hCursor; }
    if (!w->proc) w->proc = DefWindowProc;
    w->w = cx == CW_USEDEFAULT ? 640 : (std::max)(cx, 1);
    w->h = cy == CW_USEDEFAULT ? 480 : (std::max)(cy, 1);
    HWND h;
    if (!parent && !(style & WS_CHILD)) {
        if (!ff_user_sdl()) { delete w; return nullptr; }
        SDL_WindowFlags f = SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN;
        if (!(style & WS_CAPTION)) f |= SDL_WINDOW_BORDERLESS;
        if (style & WS_THICKFRAME) f |= SDL_WINDOW_RESIZABLE;
        w->sdl = SDL_CreateWindow(ff_cp_to_utf8(w->title.c_str()).c_str(), w->w, w->h, f);
        if (!w->sdl) { fprintf(stderr, "[user] SDL_CreateWindow: %s\n", SDL_GetError()); delete w; return nullptr; }
        if (x != CW_USEDEFAULT) SDL_SetWindowPosition(w->sdl, x, y);
        else SDL_SetWindowPosition(w->sdl, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        SDL_StartTextInput(w->sdl);
        h = (HWND)w->sdl;
        if (!g_main && !(exStyle & WS_EX_LAYERED)) g_main = h;   // a layered splash created first is not the game window
    } else {
        w->x = x == CW_USEDEFAULT ? 0 : x; w->y = y == CW_USEDEFAULT ? 0 : y;
        h = (HWND)w;
    }
    { std::lock_guard<std::recursive_mutex> l(g_qm); g_wnds[h] = w; }   // EnumWindows may read g_wnds from a worker
    CREATESTRUCT cs = { param, inst, nullptr, parent, w->h, w->w, y, x, (LONG)style, title, cls, exStyle };
    if (SendMessage(h, WM_CREATE, 0, (LPARAM)&cs) == -1) { DestroyWindow(h); return nullptr; }
    if (h == g_main && g_fakeFull) applyFullscreen();
    if (style & WS_VISIBLE) showSdl(w, true);
    SendMessage(h, WM_SIZE, SIZE_RESTORED, MAKELPARAM(w->w, w->h));
    return h;
}

HWND CreateWindow(const char* cls, const char* title, DWORD style, int x, int y, int w, int h, HWND parent, HMENU menu,
                  HINSTANCE inst, void* param) {
    return CreateWindowEx(0, cls, title, style, x, y, w, h, parent, menu, inst, param);
}

BOOL DestroyWindow(HWND h) {
    Wnd* w = W(h);
    if (!w) return FALSE;
    SendMessage(h, WM_DESTROY, 0, 0);
    SendMessage(h, WM_NCDESTROY, 0, 0);
    w->destroyed = true;
    if (g_capture == h) ReleaseCapture();
    if (g_focus == h) g_focus = nullptr;
    {
        std::lock_guard<std::recursive_mutex> l(g_qm);
        g_timers.erase(std::remove_if(g_timers.begin(), g_timers.end(), [&](const Timer& t) { return t.hwnd == h; }), g_timers.end());
    }
    // ponytail: the main window is only hidden - the game never releases its D3D device, whose swapchain
    // still references the SDL window. It goes away with the process.
    if (w->sdl) { if (h == g_main) SDL_HideWindow(w->sdl); else SDL_DestroyWindow(w->sdl); }
    return TRUE;
}

BOOL IsWindow(HWND h) { return W(h) != nullptr; }
BOOL IsWindowVisible(HWND h) { Wnd* w = W(h); return w && (w->sdl ? !(SDL_GetWindowFlags(w->sdl) & SDL_WINDOW_HIDDEN) : w->visible); }
BOOL IsIconic(HWND h) { Wnd* w = W(h); return w && w->sdl && (SDL_GetWindowFlags(w->sdl) & SDL_WINDOW_MINIMIZED); }
BOOL IsZoomed(HWND h) { Wnd* w = W(h); return w && w->sdl && (SDL_GetWindowFlags(w->sdl) & SDL_WINDOW_MAXIMIZED); }
BOOL EnableWindow(HWND, BOOL) { return FALSE; }
BOOL UpdateWindow(HWND h) { return W(h) != nullptr; }
BOOL InvalidateRect(HWND h, const RECT*, BOOL) { if (W(h)) post(h, WM_PAINT, 0, 0); return TRUE; }
BOOL ValidateRect(HWND, const RECT*) { return TRUE; }
HDC BeginPaint(HWND h, PAINTSTRUCT* ps) {
    if (ps) { memset(ps, 0, sizeof(*ps)); GetClientRect(h, &ps->rcPaint); }
    return nullptr;                                       // no GDI surface behind a DXVK window
}
BOOL EndPaint(HWND, const PAINTSTRUCT*) { return TRUE; }

BOOL ShowWindow(HWND h, int cmd) {
    Wnd* w = W(h);
    if (!w) return FALSE;
    BOOL was = IsWindowVisible(h);
    switch (cmd) {
    case SW_HIDE: showSdl(w, false); break;
    case SW_MINIMIZE: case SW_SHOWMINIMIZED: showSdl(w, true); if (w->sdl) SDL_MinimizeWindow(w->sdl); break;
    case SW_MAXIMIZE: showSdl(w, true); if (w->sdl) SDL_MaximizeWindow(w->sdl); break;
    case SW_RESTORE: showSdl(w, true); if (w->sdl) SDL_RestoreWindow(w->sdl); break;
    default: showSdl(w, true); break;
    }
    return was;
}

// ---------------------------------------------------------------- geometry
BOOL SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags) {
    Wnd* w = W(h);
    if (!w) return FALSE;
    if (!(flags & SWP_NOMOVE)) {
        if (w->sdl) { if (!g_fakeFull) SDL_SetWindowPosition(w->sdl, x, y); }
        else { w->x = x; w->y = y; }
    }
    bool sized = false;
    if (!(flags & SWP_NOSIZE) && cx > 0 && cy > 0 && (cx != w->w || cy != w->h)) {
        w->w = cx; w->h = cy; sized = true;
        if (w->sdl && !g_fakeFull) { SDL_SetWindowSize(w->sdl, cx, cy); SDL_SyncWindow(w->sdl); }
    }
    if (w->sdl && !(flags & SWP_NOZORDER) && (after == HWND_TOPMOST || after == HWND_NOTOPMOST))
        SDL_SetWindowAlwaysOnTop(w->sdl, after == HWND_TOPMOST);
    if (flags & SWP_SHOWWINDOW) showSdl(w, true);
    if (flags & SWP_HIDEWINDOW) showSdl(w, false);
    if (sized) SendMessage(h, WM_SIZE, SIZE_RESTORED, MAKELPARAM(w->w, w->h));
    if (!(flags & SWP_NOMOVE)) SendMessage(h, WM_MOVE, 0, MAKELPARAM(x, y));
    return TRUE;
}

BOOL MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL) { return SetWindowPos(h, nullptr, x, y, cx, cy, SWP_NOZORDER); }

static RECT desktopRect() {
    RECT r = { 0, 0, 1024, 768 };
    if (g_fakeFull && g_fakeW > 0) { r.right = g_fakeW; r.bottom = g_fakeH; return r; }
    SDL_Rect b;
    if (ff_user_sdl() && SDL_GetDisplayBounds(SDL_GetPrimaryDisplay(), &b)) { r = { b.x, b.y, b.x + b.w, b.y + b.h }; }
    return r;
}

static int g_desktopTag;
HWND GetDesktopWindow() { return (HWND)&g_desktopTag; }

BOOL GetClientRect(HWND h, RECT* r) {
    if (!r) return FALSE;
    if (h == GetDesktopWindow()) { RECT d = desktopRect(); *r = { 0, 0, d.right - d.left, d.bottom - d.top }; return TRUE; }
    Wnd* w = W(h);
    if (!w) return FALSE;
    *r = { 0, 0, w->w, w->h };
    return TRUE;
}

BOOL GetWindowRect(HWND h, RECT* r) {
    if (!r) return FALSE;
    if (h == GetDesktopWindow()) { *r = desktopRect(); return TRUE; }
    Wnd* w = W(h);
    if (!w) return FALSE;
    int x, y;
    winPos(w, &x, &y);
    *r = { x, y, x + w->w, y + w->h };
    return TRUE;
}

BOOL ClientToScreen(HWND h, POINT* p) {
    Wnd* w = W(h);
    if (!w || !p) return FALSE;
    int x, y;
    winPos(w, &x, &y);
    p->x += x; p->y += y;
    return TRUE;
}

BOOL ScreenToClient(HWND h, POINT* p) {
    Wnd* w = W(h);
    if (!w || !p) return FALSE;
    int x, y;
    winPos(w, &x, &y);
    p->x -= x; p->y -= y;
    return TRUE;
}

BOOL AdjustWindowRect(RECT* r, DWORD, BOOL) { return r != nullptr; }
BOOL AdjustWindowRectEx(RECT* r, DWORD, BOOL, DWORD) { return r != nullptr; }

BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT* wp) {
    if (!wp || !W(h)) return FALSE;
    wp->flags = 0;
    wp->showCmd = IsIconic(h) ? SW_SHOWMINIMIZED : IsZoomed(h) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    wp->ptMinPosition = { -1, -1 }; wp->ptMaxPosition = { -1, -1 };
    GetWindowRect(h, &wp->rcNormalPosition);
    return TRUE;
}

BOOL SetWindowPlacement(HWND h, const WINDOWPLACEMENT* wp) {
    if (!wp) return FALSE;
    const RECT& r = wp->rcNormalPosition;
    SetWindowPos(h, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER);
    return ShowWindow(h, (int)wp->showCmd), TRUE;
}

LONG_PTR GetWindowLongPtr(HWND h, int index) {
    Wnd* w = W(h);
    if (!w) return 0;
    switch (index) {
    case GWL_STYLE: return (LONG_PTR)(LONG)w->style;
    case GWL_EXSTYLE: return (LONG_PTR)(LONG)w->exStyle;
    case GWL_USERDATA: return w->userdata;
    case GWL_WNDPROC: return (LONG_PTR)w->proc;
    case GWL_HINSTANCE: return 0;
    }
    return 0;
}

LONG_PTR SetWindowLongPtr(HWND h, int index, LONG_PTR v) {
    Wnd* w = W(h);
    if (!w) return 0;
    LONG_PTR old = GetWindowLongPtr(h, index);
    switch (index) {
    case GWL_STYLE: w->style = (DWORD)v; applyStyle(w); break;
    case GWL_EXSTYLE: w->exStyle = (DWORD)v; break;
    case GWL_USERDATA: w->userdata = v; break;
    case GWL_WNDPROC: if (v) w->proc = (WNDPROC)v; break;
    }
    return old;
}

LONG GetWindowLong(HWND h, int index) { return (LONG)GetWindowLongPtr(h, index); }
LONG SetWindowLong(HWND h, int index, LONG v) {
    if (index == GWL_WNDPROC) return 0;                  // a 64-bit WNDPROC does not fit; use SetWindowLongPtr
    if (index == GWL_STYLE || index == GWL_EXSTYLE) return (LONG)SetWindowLongPtr(h, index, (LONG_PTR)(DWORD)v);
    return (LONG)SetWindowLongPtr(h, index, v);
}

BOOL SetWindowText(HWND h, const char* text) {
    std::lock_guard<std::recursive_mutex> l(g_qm);       // titles are read from worker threads (DC's window scan)
    Wnd* w = W(h);
    if (!w) return FALSE;
    w->title = text ? text : "";
    if (w->sdl) SDL_SetWindowTitle(w->sdl, ff_cp_to_utf8(w->title.c_str()).c_str());
    return TRUE;
}

int GetWindowText(HWND h, char* buf, int max) {
    std::lock_guard<std::recursive_mutex> l(g_qm);
    Wnd* w = W(h);
    if (!buf || max <= 0) return 0;
    buf[0] = 0;
    if (!w) return 0;
    int n = (std::min)((int)w->title.size(), max - 1);
    memcpy(buf, w->title.data(), n);
    buf[n] = 0;
    return n;
}

HWND GetParent(HWND h) { Wnd* w = W(h); return w ? w->parent : nullptr; }

HWND FindWindow(const char* cls, const char* title) {
    for (auto& kv : g_wnds) {
        Wnd* w = kv.second;
        if (w->destroyed) continue;
        if (cls && lower(cls) != lower(w->cls.c_str())) continue;
        if (title && w->title != title) continue;
        return kv.first;
    }
    return nullptr;
}

BOOL SetProp(HWND h, const char* name, HANDLE data) { Wnd* w = W(h); if (!w || !name) return FALSE; w->props[name] = data; return TRUE; }
HANDLE GetProp(HWND h, const char* name) { Wnd* w = W(h); if (!w || !name) return nullptr; auto it = w->props.find(name); return it == w->props.end() ? nullptr : it->second; }
HANDLE RemoveProp(HWND h, const char* name) { HANDLE d = GetProp(h, name); Wnd* w = W(h); if (w && name) w->props.erase(name); return d; }

// ---------------------------------------------------------------- activation, focus, capture
// Windows semantics: the active/focus window belongs to the thread that owns it (NULL elsewhere - worker threads that
// compare it with the foreground window rely on that); the foreground window is global and, while another application is in front,
// someone else's window - GetDesktopWindow() stands in for it.
static bool uiThread() { return pthread_mach_thread_np(pthread_self()) == g_uiTid; }
HWND GetActiveWindow() { return uiThread() ? g_focus : nullptr; }
HWND GetForegroundWindow() { return g_focus ? g_focus : GetDesktopWindow(); }
HWND SetActiveWindow(HWND h) { HWND old = g_focus; Wnd* w = W(h); if (w && w->sdl) SDL_RaiseWindow(w->sdl); return old; }
BOOL SetForegroundWindow(HWND h) { Wnd* w = W(h); if (w && w->sdl) SDL_RaiseWindow(w->sdl); return w != nullptr; }
HWND GetFocus() { return uiThread() ? g_focus : nullptr; }
HWND SetFocus(HWND h) { HWND old = g_focus; if (!h || W(h)) g_focus = h; return old; }
HWND GetCapture() { return g_capture; }

HWND SetCapture(HWND h) {
    HWND old = g_capture;
    if (W(h)) { g_capture = h; SDL_CaptureMouse(true); }   // keeps reporting the mouse outside the window
    return old;
}

BOOL ReleaseCapture() {
    if (g_capture) SDL_CaptureMouse(false);
    g_capture = nullptr;
    return TRUE;
}

HMENU GetMenu(HWND) { return nullptr; }
BOOL SetMenu(HWND, HMENU) { return TRUE; }
HMENU LoadMenu(HINSTANCE, const char*) { return nullptr; }
BOOL DestroyMenu(HMENU) { return TRUE; }

// ---------------------------------------------------------------- messages
LRESULT DefWindowProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_SYSCOMMAND:
        switch (wp & 0xFFF0) {
        case SC_CLOSE: SendMessage(h, WM_CLOSE, 0, 0); break;
        case SC_MINIMIZE: ShowWindow(h, SW_MINIMIZE); break;
        case SC_MAXIMIZE: ShowWindow(h, SW_MAXIMIZE); break;
        case SC_RESTORE: ShowWindow(h, SW_RESTORE); break;
        }
        return 0;
    case WM_SYSKEYDOWN:
        if (wp == VK_F4 && (lp & (1 << 29))) PostMessage(h, WM_SYSCOMMAND, SC_CLOSE, 0);   // Alt+F4
        return 0;
    case WM_SETCURSOR: {
        Wnd* w = W(h);
        if (LOWORD(lp) == HTCLIENT && w && w->classCursor) { SetCursor(w->classCursor); return TRUE; }
        return FALSE;
    }
    case WM_NCHITTEST: return HTCLIENT;
    case WM_MOUSEACTIVATE: return MA_ACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_GETTEXTLENGTH: { Wnd* w = W(h); return w ? (LRESULT)w->title.size() : 0; }
    case WM_GETTEXT: return GetWindowText(h, (char*)lp, (int)wp);
    case WM_SETTEXT: return SetWindowText(h, (const char*)lp);
    }
    return 0;
}

LRESULT CallWindowProc(WNDPROC proc, HWND h, UINT msg, WPARAM wp, LPARAM lp) { return proc ? proc(h, msg, wp, lp) : 0; }

LRESULT SendMessage(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    // ponytail: calls the window procedure directly on the calling thread (no cross-thread marshalling)
    auto it = g_wnds.find(h);
    if (it == g_wnds.end() || !it->second->proc) return 0;
    if (it->second->destroyed && msg != WM_DESTROY && msg != WM_NCDESTROY) return 0;
    return it->second->proc(h, msg, wp, lp);
}

BOOL PostMessage(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (h && g_wnds.find(h) == g_wnds.end()) return FALSE;
    post(h, msg, wp, lp);
    return TRUE;
}

void PostQuitMessage(int code) {
    std::lock_guard<std::recursive_mutex> l(g_qm);
    g_quit = true;
    g_quitCode = code;
}

BOOL PeekMessage(MSG* out, HWND h, UINT lo, UINT hi, UINT remove) {
    pump();
    std::lock_guard<std::recursive_mutex> l(g_qm);
    g_qNew = 0;                                           // what is queued now counts as seen (MsgWaitForMultipleObjects)
    for (auto it = g_q.begin(); it != g_q.end(); ++it) {
        if (!matches(*it, h, lo, hi)) continue;
        MSG m = *it;
        if (remove & PM_REMOVE) { g_q.erase(it); retrieved(m); }
        if (out) *out = m;
        return TRUE;
    }
    if (g_quit && ((lo == 0 && hi == 0) || (WM_QUIT >= lo && WM_QUIT <= hi))) {
        MSG m = { nullptr, WM_QUIT, (WPARAM)g_quitCode, 0, now(), g_cursor };
        if (remove & PM_REMOVE) g_quit = false;
        if (out) *out = m;
        return TRUE;
    }
    MSG m;
    if (timerMsg(&m, h, lo, hi, remove & PM_REMOVE)) { if (out) *out = m; return TRUE; }
    return FALSE;
}

BOOL GetMessage(MSG* out, HWND h, UINT lo, UINT hi) {
    MSG m;
    while (!PeekMessage(&m, h, lo, hi, PM_REMOVE)) WaitMessage();
    if (out) *out = m;
    return m.message != WM_QUIT;
}

BOOL WaitMessage() {
    UINT ms = 10;
    { std::lock_guard<std::recursive_mutex> l(g_qm); ms = nextTimerWait(); }
    if (SDL_WasInit(SDL_INIT_VIDEO) && SDL_IsMainThread()) SDL_WaitEventTimeout(nullptr, (Sint32)ms);
    else SDL_Delay(ms);
    return TRUE;
}

BOOL TranslateMessage(const MSG* m) {
    if (!m || m->message != WM_KEYDOWN) return FALSE;
    // Printable characters come from SDL text input (layout + IME aware); TranslateMessage only adds the
    // control characters Windows derives from virtual keys. Cmd counts as Ctrl so Cmd+C/V/X work in edits.
    int c = 0, vk = (int)m->wParam;
    bool ctrl = (g_sync[VK_CONTROL] | g_sync[VK_LWIN] | g_sync[VK_RWIN]) & 0x80;
    if (vk == VK_BACK) c = 0x08;
    else if (vk == VK_TAB) c = 0x09;
    else if (vk == VK_RETURN) c = ctrl ? 0x0A : 0x0D;
    else if (vk == VK_ESCAPE) c = 0x1B;
    else if (ctrl && !(g_sync[VK_MENU] & 0x80) && vk >= 'A' && vk <= 'Z') c = vk - 'A' + 1;
    if (!c) return FALSE;
    MSG ch = { m->hwnd, WM_CHAR, (WPARAM)c, m->lParam, m->time, m->pt };
    std::lock_guard<std::recursive_mutex> l(g_qm);
    g_q.push_front(ch);
    return TRUE;
}

LRESULT DispatchMessage(const MSG* m) {
    if (!m) return 0;
    if (m->message == WM_TIMER && m->lParam) { ((TIMERPROC)m->lParam)(m->hwnd, WM_TIMER, m->wParam, m->time); return 0; }
    return m->hwnd ? SendMessage(m->hwnd, m->message, m->wParam, m->lParam) : 0;
}

int TranslateAccelerator(HWND, HACCEL, MSG*) { return 0; }
HACCEL LoadAccelerators(HINSTANCE, const char*) { return nullptr; }
BOOL DestroyAcceleratorTable(HACCEL) { return TRUE; }
LONG GetMessageTime() { return g_lastMsgTime; }
DWORD GetMessagePos() { return (DWORD)MAKELONG(g_cursor.x, g_cursor.y); }
UINT GetDoubleClickTime() { return 500; }

UINT_PTR SetTimer(HWND h, UINT_PTR id, UINT ms, TIMERPROC proc) {
    std::lock_guard<std::recursive_mutex> l(g_qm);
    ms = (std::max)(ms, 10u);                                 // USER_TIMER_MINIMUM
    if (!h) id = ++g_nextTimerId;
    for (auto& t : g_timers)
        if (t.hwnd == h && t.id == id) { t.ms = ms; t.proc = proc; t.due = SDL_GetTicks() + ms; return id; }
    g_timers.push_back({ h, id, ms, proc, SDL_GetTicks() + ms });
    return id ? id : 1;
}

BOOL KillTimer(HWND h, UINT_PTR id) {
    std::lock_guard<std::recursive_mutex> l(g_qm);
    size_t n = g_timers.size();
    g_timers.erase(std::remove_if(g_timers.begin(), g_timers.end(), [&](const Timer& t) { return t.hwnd == h && t.id == id; }), g_timers.end());
    return n != g_timers.size();
}

// ponytail: hooks are accepted and never called. The game's only hook blocks Ctrl+Esc / Alt+Esc / Win keys,
// which are Windows shell shortcuts; on macOS the Cmd key must keep working.
HHOOK SetWindowsHookEx(int id, HOOKPROC proc, HINSTANCE, DWORD) { return proc ? (HHOOK)(intptr_t)(0x100 + id) : nullptr; }
BOOL UnhookWindowsHookEx(HHOOK h) { return h != nullptr; }
LRESULT CallNextHookEx(HHOOK, int, WPARAM, LPARAM) { return 0; }

// ---------------------------------------------------------------- keyboard state
SHORT GetAsyncKeyState(int vk) {
    if (vk < 0 || vk > 255) return 0;
    // ponytail: state as of the last pump (every Peek/GetMessage, i.e. at least once per frame), not real time
    SHORT r = (SHORT)((g_async[vk] & 0x80) ? 0x8000 : 0) | (g_asyncPressed[vk] ? 1 : 0);
    g_asyncPressed[vk] = 0;
    return r;
}

SHORT GetKeyState(int vk) {
    if (vk < 0 || vk > 255) return 0;
    return (SHORT)(((g_sync[vk] & 0x80) ? 0xFF80 : 0) | (g_sync[vk] & 1));
}

BOOL GetKeyboardState(BYTE* st) { if (!st) return FALSE; memcpy(st, g_sync, 256); return TRUE; }

HKL GetKeyboardLayout(DWORD) {
    static const struct { UINT cp; WORD lang; } map[] = {
        { 949, 0x0412 }, { 932, 0x0411 }, { 936, 0x0804 }, { 950, 0x0404 }, { 874, 0x041E }, { 1250, 0x0415 },
        { 1251, 0x0419 }, { 1253, 0x0408 }, { 1254, 0x041F }, { 1255, 0x040D }, { 1256, 0x0401 }, { 1257, 0x0425 },
        { 1258, 0x042A },
    };
    WORD lang = 0x0409;
    for (auto& m : map) if (m.cp == ff_codepage()) lang = m.lang;
    return (HKL)(uintptr_t)MAKELONG(lang, lang);
}

// ---------------------------------------------------------------- mouse
BOOL GetCursorPos(POINT* p) { if (!p) return FALSE; *p = g_cursor; return TRUE; }

BOOL SetCursorPos(int x, int y) {
    g_cursor = { x, y };
    Wnd* w = W(g_main);
    if (!w || !w->sdl) return TRUE;
    int wx, wy, aw, ah;
    winPos(w, &wx, &wy);
    actualSize(w, &aw, &ah);
    SDL_WarpMouseInWindow(w->sdl, (float)(x - wx) * aw / w->w, (float)(y - wy) * ah / w->h);
    return TRUE;
}

BOOL ClipCursor(const RECT* r) {
    Wnd* w = W(g_main);
    if (!w || !w->sdl) return TRUE;
    if (!r) { SDL_SetWindowMouseRect(w->sdl, nullptr); return TRUE; }
    int wx, wy, aw, ah;
    winPos(w, &wx, &wy);
    actualSize(w, &aw, &ah);
    SDL_Rect sr = { (r->left - wx) * aw / w->w, (r->top - wy) * ah / w->h,
                    (r->right - r->left) * aw / w->w, (r->bottom - r->top) * ah / w->h };
    SDL_SetWindowMouseRect(w->sdl, &sr);
    return TRUE;
}

// ---------------------------------------------------------------- screen / display settings
int GetSystemMetrics(int index) {
    switch (index) {
    case SM_CXSCREEN: case SM_CXVIRTUALSCREEN: { RECT r = desktopRect(); return r.right - r.left; }
    case SM_CYSCREEN: case SM_CYVIRTUALSCREEN: { RECT r = desktopRect(); return r.bottom - r.top; }
    case SM_CXDOUBLECLK: case SM_CYDOUBLECLK: return 4;
    case SM_CXCURSOR: case SM_CYCURSOR: return 32;
    case SM_CXVSCROLL: case SM_CYHSCROLL: case SM_CYVSCROLL: case SM_CXHSCROLL: return 16;
    case SM_CMONITORS: return 1;
    default: return 0;                                     // caption, borders, frames, menu: no non-client area
    }
}

BOOL SystemParametersInfo(UINT action, UINT, void* pv, UINT) {
    if (action == SPI_GETWORKAREA && pv) {
        RECT r = desktopRect();
        SDL_Rect b;
        if (!g_fakeFull && ff_user_sdl() && SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &b)) r = { b.x, b.y, b.x + b.w, b.y + b.h };
        *(RECT*)pv = r;
    } else if (action == SPI_GETSCREENSAVEACTIVE && pv) {
        *(BOOL*)pv = FALSE;
    }
    return TRUE;
}

BOOL EnumDisplaySettings(const char*, DWORD n, DEVMODE* dm) {
    if (!dm || !ff_user_sdl()) return FALSE;
    SDL_DisplayID d = SDL_GetPrimaryDisplay();
    SDL_DisplayMode mode = {};
    if (n == ENUM_CURRENT_SETTINGS || n == ENUM_REGISTRY_SETTINGS) {
        const SDL_DisplayMode* m = SDL_GetDesktopDisplayMode(d);
        if (!m) return FALSE;
        mode = *m;
    } else {
        int count = 0;
        SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(d, &count);
        if (!modes || (int)n >= count) { SDL_free(modes); return FALSE; }
        mode = *modes[n];
        SDL_free(modes);
    }
    dm->dmBitsPerPel = 32;
    dm->dmPelsWidth = (DWORD)mode.w;
    dm->dmPelsHeight = (DWORD)mode.h;
    dm->dmDisplayFrequency = (DWORD)(mode.refresh_rate + 0.5f);
    dm->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;
    return TRUE;
}

// The game's "fake fullscreen" switches the desktop to its resolution and covers it with a popup window.
// Here the main window goes desktop-fullscreen instead and the client area keeps the requested size.
LONG ChangeDisplaySettings(DEVMODE* dm, DWORD flags) {
    if (flags & CDS_TEST) return DISP_CHANGE_SUCCESSFUL;
    g_fakeFull = dm && (flags & CDS_FULLSCREEN);
    g_fakeW = g_fakeFull ? (int)dm->dmPelsWidth : 0;
    g_fakeH = g_fakeFull ? (int)dm->dmPelsHeight : 0;
    applyFullscreen();
    return DISP_CHANGE_SUCCESSFUL;
}

// ---------------------------------------------------------------- virtual keys
struct FFKeyEntry { int sdl; BYTE vk; WORD scan; };   // scan: PC set-1 make code, 0x100 = extended (E0)
static const FFKeyEntry g_keys[] = {
    { SDL_SCANCODE_A, 'A', 0x1E }, { SDL_SCANCODE_B, 'B', 0x30 }, { SDL_SCANCODE_C, 'C', 0x2E }, { SDL_SCANCODE_D, 'D', 0x20 },
    { SDL_SCANCODE_E, 'E', 0x12 }, { SDL_SCANCODE_F, 'F', 0x21 }, { SDL_SCANCODE_G, 'G', 0x22 }, { SDL_SCANCODE_H, 'H', 0x23 },
    { SDL_SCANCODE_I, 'I', 0x17 }, { SDL_SCANCODE_J, 'J', 0x24 }, { SDL_SCANCODE_K, 'K', 0x25 }, { SDL_SCANCODE_L, 'L', 0x26 },
    { SDL_SCANCODE_M, 'M', 0x32 }, { SDL_SCANCODE_N, 'N', 0x31 }, { SDL_SCANCODE_O, 'O', 0x18 }, { SDL_SCANCODE_P, 'P', 0x19 },
    { SDL_SCANCODE_Q, 'Q', 0x10 }, { SDL_SCANCODE_R, 'R', 0x13 }, { SDL_SCANCODE_S, 'S', 0x1F }, { SDL_SCANCODE_T, 'T', 0x14 },
    { SDL_SCANCODE_U, 'U', 0x16 }, { SDL_SCANCODE_V, 'V', 0x2F }, { SDL_SCANCODE_W, 'W', 0x11 }, { SDL_SCANCODE_X, 'X', 0x2D },
    { SDL_SCANCODE_Y, 'Y', 0x15 }, { SDL_SCANCODE_Z, 'Z', 0x2C },
    { SDL_SCANCODE_1, '1', 0x02 }, { SDL_SCANCODE_2, '2', 0x03 }, { SDL_SCANCODE_3, '3', 0x04 }, { SDL_SCANCODE_4, '4', 0x05 },
    { SDL_SCANCODE_5, '5', 0x06 }, { SDL_SCANCODE_6, '6', 0x07 }, { SDL_SCANCODE_7, '7', 0x08 }, { SDL_SCANCODE_8, '8', 0x09 },
    { SDL_SCANCODE_9, '9', 0x0A }, { SDL_SCANCODE_0, '0', 0x0B },
    { SDL_SCANCODE_RETURN, VK_RETURN, 0x1C }, { SDL_SCANCODE_ESCAPE, VK_ESCAPE, 0x01 }, { SDL_SCANCODE_BACKSPACE, VK_BACK, 0x0E },
    { SDL_SCANCODE_TAB, VK_TAB, 0x0F }, { SDL_SCANCODE_SPACE, VK_SPACE, 0x39 }, { SDL_SCANCODE_MINUS, VK_OEM_MINUS, 0x0C },
    { SDL_SCANCODE_EQUALS, VK_OEM_PLUS, 0x0D }, { SDL_SCANCODE_LEFTBRACKET, VK_OEM_4, 0x1A }, { SDL_SCANCODE_RIGHTBRACKET, VK_OEM_6, 0x1B },
    { SDL_SCANCODE_BACKSLASH, VK_OEM_5, 0x2B }, { SDL_SCANCODE_NONUSHASH, VK_OEM_5, 0x2B }, { SDL_SCANCODE_SEMICOLON, VK_OEM_1, 0x27 },
    { SDL_SCANCODE_APOSTROPHE, VK_OEM_7, 0x28 }, { SDL_SCANCODE_GRAVE, VK_OEM_3, 0x29 }, { SDL_SCANCODE_COMMA, VK_OEM_COMMA, 0x33 },
    { SDL_SCANCODE_PERIOD, VK_OEM_PERIOD, 0x34 }, { SDL_SCANCODE_SLASH, VK_OEM_2, 0x35 }, { SDL_SCANCODE_NONUSBACKSLASH, VK_OEM_102, 0x56 },
    { SDL_SCANCODE_CAPSLOCK, VK_CAPITAL, 0x3A },
    { SDL_SCANCODE_F1, VK_F1, 0x3B }, { SDL_SCANCODE_F2, VK_F2, 0x3C }, { SDL_SCANCODE_F3, VK_F3, 0x3D }, { SDL_SCANCODE_F4, VK_F4, 0x3E },
    { SDL_SCANCODE_F5, VK_F5, 0x3F }, { SDL_SCANCODE_F6, VK_F6, 0x40 }, { SDL_SCANCODE_F7, VK_F7, 0x41 }, { SDL_SCANCODE_F8, VK_F8, 0x42 },
    { SDL_SCANCODE_F9, VK_F9, 0x43 }, { SDL_SCANCODE_F10, VK_F10, 0x44 }, { SDL_SCANCODE_F11, VK_F11, 0x57 }, { SDL_SCANCODE_F12, VK_F12, 0x58 },
    { SDL_SCANCODE_F13, 0x7C, 0x64 }, { SDL_SCANCODE_F14, 0x7D, 0x65 }, { SDL_SCANCODE_F15, 0x7E, 0x66 },
    { SDL_SCANCODE_PRINTSCREEN, VK_SNAPSHOT, 0x137 }, { SDL_SCANCODE_SCROLLLOCK, VK_SCROLL, 0x46 }, { SDL_SCANCODE_PAUSE, VK_PAUSE, 0x45 },
    { SDL_SCANCODE_INSERT, VK_INSERT, 0x152 }, { SDL_SCANCODE_HOME, VK_HOME, 0x147 }, { SDL_SCANCODE_PAGEUP, VK_PRIOR, 0x149 },
    { SDL_SCANCODE_DELETE, VK_DELETE, 0x153 }, { SDL_SCANCODE_END, VK_END, 0x14F }, { SDL_SCANCODE_PAGEDOWN, VK_NEXT, 0x151 },
    { SDL_SCANCODE_RIGHT, VK_RIGHT, 0x14D }, { SDL_SCANCODE_LEFT, VK_LEFT, 0x14B }, { SDL_SCANCODE_DOWN, VK_DOWN, 0x150 },
    { SDL_SCANCODE_UP, VK_UP, 0x148 },
    { SDL_SCANCODE_NUMLOCKCLEAR, VK_NUMLOCK, 0x145 }, { SDL_SCANCODE_KP_DIVIDE, VK_DIVIDE, 0x135 }, { SDL_SCANCODE_KP_MULTIPLY, VK_MULTIPLY, 0x37 },
    { SDL_SCANCODE_KP_MINUS, VK_SUBTRACT, 0x4A }, { SDL_SCANCODE_KP_PLUS, VK_ADD, 0x4E }, { SDL_SCANCODE_KP_ENTER, VK_RETURN, 0x11C },
    { SDL_SCANCODE_KP_1, VK_NUMPAD1, 0x4F }, { SDL_SCANCODE_KP_2, VK_NUMPAD2, 0x50 }, { SDL_SCANCODE_KP_3, VK_NUMPAD3, 0x51 },
    { SDL_SCANCODE_KP_4, VK_NUMPAD4, 0x4B }, { SDL_SCANCODE_KP_5, VK_NUMPAD5, 0x4C }, { SDL_SCANCODE_KP_6, VK_NUMPAD6, 0x4D },
    { SDL_SCANCODE_KP_7, VK_NUMPAD7, 0x47 }, { SDL_SCANCODE_KP_8, VK_NUMPAD8, 0x48 }, { SDL_SCANCODE_KP_9, VK_NUMPAD9, 0x49 },
    { SDL_SCANCODE_KP_0, VK_NUMPAD0, 0x52 }, { SDL_SCANCODE_KP_PERIOD, VK_DECIMAL, 0x53 }, { SDL_SCANCODE_KP_EQUALS, 0x92, 0x59 },
    { SDL_SCANCODE_APPLICATION, VK_APPS, 0x15D },
    { SDL_SCANCODE_LCTRL, VK_LCONTROL, 0x1D }, { SDL_SCANCODE_LSHIFT, VK_LSHIFT, 0x2A }, { SDL_SCANCODE_LALT, VK_LMENU, 0x38 },
    { SDL_SCANCODE_LGUI, VK_LWIN, 0x15B }, { SDL_SCANCODE_RCTRL, VK_RCONTROL, 0x11D }, { SDL_SCANCODE_RSHIFT, VK_RSHIFT, 0x36 },
    { SDL_SCANCODE_RALT, VK_RMENU, 0x138 }, { SDL_SCANCODE_RGUI, VK_RWIN, 0x15C },
    { SDL_SCANCODE_LANG1, VK_HANGUL, 0x172 }, { SDL_SCANCODE_LANG2, VK_HANJA, 0x171 },
};

// SDL scancode (+ layout keycode) -> Win32 virtual key and scan code. Letters follow the keyboard layout
// (AZERTY 'A' is VK 'A'), everything else the physical position, as Windows does for these layouts.
void ff_user_key_from_sdl(int scancode, int keycode, int* vk, int* scan) {
    *vk = 0; *scan = 0;
    for (auto& k : g_keys) {
        if (k.sdl != scancode) continue;
        *vk = k.vk; *scan = k.scan;
        break;
    }
    if (keycode >= 'a' && keycode <= 'z' && *vk >= 'A' && *vk <= 'Z') *vk = keycode - 'a' + 'A';
}

UINT MapVirtualKey(UINT code, UINT type) {
    for (auto& k : g_keys) {
        if ((type == MAPVK_VK_TO_VSC || type == MAPVK_VK_TO_CHAR) && k.vk == code) {
            if (type == MAPVK_VK_TO_VSC) return k.scan & 0xFF;
            return (code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9') || code == VK_SPACE ? code : 0;
        }
        if ((type == MAPVK_VSC_TO_VK || type == MAPVK_VSC_TO_VK_EX) && (k.scan & 0xFF) == code && !(k.scan & 0x100)) {
            int v = k.vk;
            if (type == MAPVK_VSC_TO_VK) v = (v == VK_LSHIFT || v == VK_RSHIFT) ? VK_SHIFT : (v == VK_LCONTROL) ? VK_CONTROL : (v == VK_LMENU) ? VK_MENU : v;
            return v;
        }
    }
    if (type == MAPVK_VK_TO_VSC) {
        if (code == VK_SHIFT) return 0x2A;
        if (code == VK_CONTROL) return 0x1D;
        if (code == VK_MENU) return 0x38;
    }
    return 0;
}
