// Headless test of the WebView2 layer's COM side (compat/src/web_webview2.cpp) against a mock backend (the
// ff_webb_* functions below replace compat/src/web_webview2.mm at link time). The message loop is the port's real
// one (compat/src/user_win.cpp, SDL offscreen video), the system-browser path the real ff_open_url with
// FF_URL_OPENER pointing at a recorder script. Built and run by tests/run_web_test.sh; exit code 0 = all passed.
// Checks: IIDs / __uuidof, QueryInterface and reference counts, asynchronous completion and event order through
// PeekMessage/DispatchMessage, controller geometry (child HWND offset), settings, scripts, web messages,
// NewWindowRequested (NewWindow, Handled, deferral, system-browser default), Close semantics, E_NOTIMPL.
#include <WebView2.h>
#include "../compat/src/web_backend.h"

static int g_pass = 0, g_fail = 0;
#define CHECK(c) do { if (c) g_pass++; else { g_fail++; fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

// ---------------------------------------------------------------- mock backend
struct FFWebView {
    void* owner; void* sdl;
    int frame[6] = { -1, -1, -1, -1, -1, -1 };
    bool visible = true, focused = false, destroyed = false, canBack = true;
    double zoom = 1;
    FFWebSettings s = { true, true, true, true, true };
    std::string url = "about:blank", title, html;
    std::vector<std::string> commands, scripts, evals, posts;
    std::vector<std::pair<uint64_t, bool>> decisions;
};
static std::vector<FFWebView*> g_views;   // ponytail: never freed, the test inspects destroyed views
static bool g_failCreate = false;

FFWebView* ff_webb_create(void* sdl, void* owner) {
    if (g_failCreate) return nullptr;
    FFWebView* v = new FFWebView;
    v->owner = owner; v->sdl = sdl;
    g_views.push_back(v);
    return v;
}
void ff_webb_destroy(FFWebView* v) { v->destroyed = true; }
void ff_webb_frame(FFWebView* v, int x, int y, int w, int h, int cw, int ch) { int f[6] = { x, y, w, h, cw, ch }; memcpy(v->frame, f, sizeof f); }
void ff_webb_visible(FFWebView* v, bool b) { v->visible = b; }
void ff_webb_focus(FFWebView* v) { v->focused = true; }
void ff_webb_zoom(FFWebView* v, double z) { v->zoom = z; }
void ff_webb_settings(FFWebView* v, const FFWebSettings& s) { v->s = s; }
void ff_webb_navigate(FFWebView* v, const char* url) { v->url = url; }
void ff_webb_html(FFWebView* v, const char* html) { v->html = html; }
void ff_webb_command(FFWebView* v, FFWebCommand c) { static const char* n[] = { "reload", "stop", "back", "forward" }; v->commands.push_back(n[c]); }
bool ff_webb_can_go(FFWebView* v, bool forward) { return forward ? false : v->canBack; }
const char* ff_webb_url(FFWebView* v) { return v->url.c_str(); }
const char* ff_webb_title(FFWebView* v) { return v->title.c_str(); }
void ff_webb_user_scripts(FFWebView* v, const char* const* js, int n) { v->scripts.assign(js, js + n); }
void ff_webb_post_message(FFWebView* v, const char* json) { v->posts.push_back(json); }
void ff_webb_decide(FFWebView* v, uint64_t id, bool allow) { v->decisions.push_back({ id, allow }); }
void ff_webb_eval(FFWebView* v, const char* js, uint64_t id) {   // answers at once: the layer must still defer
    v->evals.push_back(js);
    std::string r = "\"" + std::string(js) + "\"";
    if (id) ff_web_event(v->owner, { FFWEB_SCRIPT_RESULT, "", r.c_str(), nullptr, id, 0 });
}
static void fire(FFWebView* v, FFWebEventKind k, const char* url = "", uint64_t id = 0, int code = 0, const char* t = nullptr, const char* t2 = nullptr) {
    ff_web_event(v->owner, { k, url, t, t2, id, code });
}

// ---------------------------------------------------------------- helpers
static uint64_t ms() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000; }
static void pump(int forMs = 60) {   // the game's loop: PeekMessage / TranslateMessage / DispatchMessage
    uint64_t end = ms() + forMs;
    MSG m;
    do {
        while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessage(&m); }
        usleep(1000);
    } while (ms() < end);
}
static std::string u8(const WCHAR* s) {
    std::string r;
    for (; s && *s; s++) {   // enough for the test strings
        unsigned c = (unsigned)*s;
        if (c < 0x80) r += (char)c;
        else if (c < 0x800) { r += (char)(0xC0 | c >> 6); r += (char)(0x80 | (c & 63)); }
        else { r += (char)(0xE0 | c >> 12); r += (char)(0x80 | (c >> 6 & 63)); r += (char)(0x80 | (c & 63)); }
    }
    return r;
}
static std::string take(LPWSTR s) { std::string r = u8(s); CoTaskMemFree(s); return r; }
static std::string readFile(const char* path) {
    std::string r;
    int fd = open(path, O_RDONLY);
    char b[4096];
    for (ssize_t n; fd >= 0 && (n = read(fd, b, sizeof b)) > 0;) r.append(b, (size_t)n);
    if (fd >= 0) close(fd);
    return r;
}
static bool opened(const char* url) { return readFile(getenv("FF_WEB_OPENED")).find(std::string(url) + "\n") != std::string::npos; }

// A handler object as a WebView2 host writes it (QueryInterface by IID). The test owns it; refs are checked.
template <class I, class... A> struct H : I {
    ULONG refs = 1; int calls = 0;
    std::function<HRESULT(A...)> f;
    explicit H(std::function<HRESULT(A...)> fn = nullptr) : f(fn) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid == IID_IUnknown || iid == __uuidof(I)) { *out = this; AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --refs; }
    HRESULT STDMETHODCALLTYPE Invoke(A... a) override { calls++; return f ? f(a...) : S_OK; }
};
using EnvDone = H<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>;
using CtlDone = H<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>;
using NewWin = H<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>;
using NavStart = H<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>;
using NavDone = H<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>;
using MsgRecv = H<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>;
using TitleChg = H<ICoreWebView2DocumentTitleChangedEventHandler, ICoreWebView2*, IUnknown*>;
using ScriptDone = H<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>;
using AddDone = H<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler, HRESULT, LPCWSTR>;

static ICoreWebView2Controller* makeController(ICoreWebView2Environment* env, HWND parent, HRESULT* hrOut = nullptr) {
    ICoreWebView2Controller* ctl = nullptr;
    HRESULT got = E_PENDING;
    CtlDone done([&](HRESULT hr, ICoreWebView2Controller* c) { got = hr; ctl = c; if (c) c->AddRef(); return S_OK; });
    CHECK(env->CreateCoreWebView2Controller(parent, &done) == S_OK);
    CHECK(done.calls == 0);
    pump();
    CHECK(done.calls == 1 && done.refs == 1);
    if (hrOut) *hrOut = got;
    return ctl;
}

static LRESULT wndProc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProc(h, m, w, l); }

int main() {
    const HRESULT E_STATE = HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
    CHECK(E_STATE == (HRESULT)0x8007139F);

    // ---- IIDs: the header's constants and __uuidof agree, and are the real WebView2 IIDs
    CHECK(__uuidof(ICoreWebView2) == IID_ICoreWebView2 && IID_ICoreWebView2.Data1 == 0x76eceacb);
    CHECK(__uuidof(ICoreWebView2Controller*) == IID_ICoreWebView2Controller && IID_ICoreWebView2Controller.Data1 == 0x4d00c0d1);
    CHECK(__uuidof(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler).Data1 == 0x4e8a3389);
    CHECK(__uuidof(ICoreWebView2NewWindowRequestedEventHandler).Data1 == 0xd4c185fe);
    static_assert(__uuidof(ICoreWebView2Environment).Data1 == 0xb96d755e, "constexpr __uuidof");

    // ---- a window like the game's (HWND == SDL_Window*), plus a child window record
    WNDCLASS wc = {};
    wc.lpfnWndProc = wndProc; wc.lpszClassName = "webtest";
    RegisterClass(&wc);
    HWND top = CreateWindow("webtest", "web", WS_OVERLAPPED, 0, 0, 800, 600, nullptr, nullptr, nullptr, nullptr);
    HWND child = CreateWindow("webtest", "", WS_CHILD | WS_VISIBLE, 100, 50, 300, 200, top, nullptr, nullptr, nullptr);
    CHECK(top && child);

    // ---- GetAvailableCoreWebView2BrowserVersionString
    LPWSTR ver = nullptr;
    CHECK(GetAvailableCoreWebView2BrowserVersionString(nullptr, &ver) == S_OK && ver && ver[0]);
    CHECK(take(ver) == "143.0.0.0");
    CHECK(GetAvailableCoreWebView2BrowserVersionString(nullptr, nullptr) == E_POINTER);

    // ---- environment: completion runs later, from the message loop
    CHECK(CreateCoreWebView2EnvironmentWithOptions(nullptr, L"C:\\Neuz\\WebView2", nullptr, nullptr) == E_POINTER);
    ICoreWebView2Environment* env = nullptr;
    HRESULT envHr = E_PENDING;
    EnvDone envDone([&](HRESULT hr, ICoreWebView2Environment* e) { envHr = hr; env = e; if (e) e->AddRef(); return S_OK; });
    CHECK(CreateCoreWebView2EnvironmentWithOptions(nullptr, L"C:\\Neuz\\WebView2", nullptr, &envDone) == S_OK);
    CHECK(envDone.calls == 0 && envDone.refs == 2);   // pending: the layer holds the handler
    pump();
    CHECK(envDone.calls == 1 && envHr == S_OK && env);
    CHECK(envDone.refs == 1);                         // released after the call
    if (!env) { fprintf(stderr, "web_test: FAIL (no environment)\n"); return 1; }

    void* p = nullptr;
    CHECK(env->QueryInterface(IID_ICoreWebView2Environment, &p) == S_OK && p == env);
    CHECK(env->Release() == 1);
    CHECK(env->QueryInterface(IID_IUnknown, &p) == S_OK && p == (IUnknown*)env);
    CHECK(env->Release() == 1);
    p = (void*)1;
    CHECK(env->QueryInterface(IID_ICoreWebView2, &p) == E_NOINTERFACE && p == nullptr);
    CHECK(env->QueryInterface(IID_ICoreWebView2Environment2, &p) == E_NOINTERFACE && p == nullptr);
    CHECK(env->QueryInterface(IID_ICoreWebView2Environment, nullptr) == E_POINTER);
    CHECK(env->AddRef() == 2 && env->Release() == 1);
    CHECK(env->get_BrowserVersionString(&ver) == S_OK && take(ver) == "143.0.0.0");
    ICoreWebView2WebResourceResponse* resp = nullptr;
    CHECK(env->CreateWebResourceResponse(nullptr, 200, L"OK", L"", &resp) == E_NOTIMPL);

    // ---- controller
    CtlDone never;
    CHECK(env->CreateCoreWebView2Controller(nullptr, &never) == E_INVALIDARG);
    CHECK(env->CreateCoreWebView2Controller(top, nullptr) == E_POINTER);
    size_t before = g_views.size();
    HRESULT ctlHr = E_PENDING;
    ICoreWebView2Controller* ctl = makeController(env, child, &ctlHr);
    CHECK(ctlHr == S_OK && ctl && g_views.size() == before + 1);
    if (!ctl) { fprintf(stderr, "web_test: FAIL (no controller)\n"); return 1; }
    FFWebView* mv = g_views.back();
    CHECK(mv->sdl == top);                            // the child's top-level SDL window hosts the view
    CHECK(env->AddRef() == 2 && env->Release() == 1);  // only our reference: the layer keeps none

    RECT r = { 10, 20, 210, 120 };
    CHECK(ctl->put_Bounds(r) == S_OK);
    CHECK(mv->frame[0] == 110 && mv->frame[1] == 70 && mv->frame[2] == 200 && mv->frame[3] == 100);   // + child offset
    CHECK(mv->frame[4] == 800 && mv->frame[5] == 600);                                                // logical client size
    RECT g = {};
    CHECK(ctl->get_Bounds(&g) == S_OK && g.left == 10 && g.top == 20 && g.right == 210 && g.bottom == 120);
    SetWindowPos(child, nullptr, 0, 0, 300, 200, SWP_NOZORDER);
    CHECK(ctl->NotifyParentWindowPositionChanged() == S_OK && mv->frame[0] == 10 && mv->frame[1] == 20);
    BOOL b = FALSE;
    CHECK(ctl->get_IsVisible(&b) == S_OK && b == TRUE);
    CHECK(ctl->put_IsVisible(FALSE) == S_OK && !mv->visible && ctl->get_IsVisible(&b) == S_OK && b == FALSE);
    CHECK(ctl->put_IsVisible(TRUE) == S_OK && mv->visible);
    double z = 0;
    CHECK(ctl->put_ZoomFactor(1.5) == S_OK && mv->zoom == 1.5 && ctl->get_ZoomFactor(&z) == S_OK && z == 1.5);
    CHECK(ctl->put_ZoomFactor(0) == E_INVALIDARG);
    CHECK(ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC) == S_OK && mv->focused);
    HWND pw = nullptr;
    CHECK(ctl->get_ParentWindow(&pw) == S_OK && pw == child);
    EventRegistrationToken tok = {};
    CHECK(ctl->add_GotFocus(nullptr, &tok) == E_NOTIMPL && ctl->put_ParentWindow(top) == E_NOTIMPL);
    CHECK(ctl->QueryInterface(IID_ICoreWebView2Controller2, &p) == E_NOINTERFACE);

    // ---- ICoreWebView2 basics
    ICoreWebView2* wv = nullptr;
    CHECK(ctl->get_CoreWebView2(&wv) == S_OK && wv);
    CHECK(wv->QueryInterface(IID_ICoreWebView2, &p) == S_OK && p == wv && wv->Release() >= 1);
    CHECK(wv->QueryInterface(IID_ICoreWebView2_2, &p) == E_NOINTERFACE);
    CHECK(wv->Navigate(L"https://example.com/\x00e4?q=1") == S_OK && mv->url == "https://example.com/\xc3\xa4?q=1");
    CHECK(wv->Navigate(L"example.com") == E_INVALIDARG && wv->Navigate(nullptr) == E_INVALIDARG);
    LPWSTR s = nullptr;
    CHECK(wv->get_Source(&s) == S_OK && take(s) == "https://example.com/\xc3\xa4?q=1");
    CHECK(wv->NavigateToString(L"<b>x</b>") == S_OK && mv->html == "<b>x</b>");
    CHECK(wv->Reload() == S_OK && wv->Stop() == S_OK && wv->GoBack() == S_OK && wv->GoForward() == S_OK);
    CHECK((mv->commands == std::vector<std::string>{ "reload", "stop", "back", "forward" }));
    CHECK(wv->get_CanGoBack(&b) == S_OK && b == TRUE && wv->get_CanGoForward(&b) == S_OK && b == FALSE);
    CHECK(wv->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, nullptr, nullptr) == E_NOTIMPL);
    CHECK(wv->add_ContentLoading(nullptr, &tok) == E_NOTIMPL && wv->OpenDevToolsWindow() == E_NOTIMPL);

    // ---- settings
    ICoreWebView2Settings* st = nullptr;
    CHECK(wv->get_Settings(&st) == S_OK && st);
    BOOL all = TRUE, v1;
    st->get_IsScriptEnabled(&v1); all &= v1; st->get_IsWebMessageEnabled(&v1); all &= v1;
    st->get_AreDefaultScriptDialogsEnabled(&v1); all &= v1; st->get_IsStatusBarEnabled(&v1); all &= v1;
    st->get_AreDevToolsEnabled(&v1); all &= v1; st->get_AreDefaultContextMenusEnabled(&v1); all &= v1;
    st->get_AreHostObjectsAllowed(&v1); all &= v1; st->get_IsZoomControlEnabled(&v1); all &= v1;
    st->get_IsBuiltInErrorPageEnabled(&v1); all &= v1;
    CHECK(all == TRUE);
    CHECK(st->put_IsScriptEnabled(FALSE) == S_OK && !mv->s.script && st->get_IsScriptEnabled(&v1) == S_OK && v1 == FALSE);
    CHECK(st->put_AreDefaultContextMenusEnabled(FALSE) == S_OK && !mv->s.contextMenus && mv->s.devTools);
    CHECK(st->put_AreDevToolsEnabled(FALSE) == S_OK && !mv->s.devTools);
    CHECK(st->put_IsZoomControlEnabled(FALSE) == S_OK && !mv->s.zoomControl);
    CHECK(st->put_AreDefaultScriptDialogsEnabled(FALSE) == S_OK && !mv->s.scriptDialogs);
    CHECK(st->get_IsScriptEnabled(nullptr) == E_POINTER);
    CHECK(st->QueryInterface(IID_ICoreWebView2Settings2, &p) == E_NOINTERFACE);
    ICoreWebView2Settings* st2 = nullptr;
    CHECK(wv->get_Settings(&st2) == S_OK && st2 == st);
    st2->Release();
    st->put_IsScriptEnabled(TRUE);

    // ---- events: asynchronous, in order, NavigationStarting can cancel
    std::vector<std::string> log;
    NavStart navStart([&](ICoreWebView2* sender, ICoreWebView2NavigationStartingEventArgs* a) {
        LPWSTR u; UINT64 id; BOOL user;
        a->get_Uri(&u); a->get_NavigationId(&id); a->get_IsUserInitiated(&user);
        std::string us = take(u);
        log.push_back("start " + us + " " + std::to_string(id) + (user ? " user" : ""));
        if (us.find("blocked") != std::string::npos) a->put_Cancel(TRUE);
        CHECK(sender == wv);
        return S_OK;
    });
    NavDone navDone([&](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* a) {
        BOOL ok; COREWEBVIEW2_WEB_ERROR_STATUS st; UINT64 id;
        a->get_IsSuccess(&ok); a->get_WebErrorStatus(&st); a->get_NavigationId(&id);
        log.push_back("done " + std::to_string(id) + " " + std::to_string(ok) + " " + std::to_string((int)st));
        return S_OK;
    });
    TitleChg title([&](ICoreWebView2* sender, IUnknown* args) {
        LPWSTR t; sender->get_DocumentTitle(&t);
        log.push_back("title " + take(t) + (args ? " args" : ""));
        return S_OK;
    });
    MsgRecv msg([&](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) {
        LPWSTR j, src, str = (LPWSTR)1;
        a->get_WebMessageAsJson(&j); a->get_Source(&src);
        HRESULT hr = a->TryGetWebMessageAsString(&str);
        log.push_back("msg " + take(j) + " " + take(src) + " " + (hr == S_OK ? take(str) : (hr == E_INVALIDARG && !str ? "<not a string>" : "?")));
        return S_OK;
    });
    EventRegistrationToken tStart, tDone, tTitle, tMsg;
    CHECK(wv->add_NavigationStarting(&navStart, &tStart) == S_OK && wv->add_NavigationCompleted(&navDone, &tDone) == S_OK);
    CHECK(wv->add_DocumentTitleChanged(&title, &tTitle) == S_OK && wv->add_WebMessageReceived(&msg, &tMsg) == S_OK);
    CHECK(wv->add_NavigationStarting(nullptr, &tok) == E_POINTER);
    CHECK(navStart.refs == 2);
    mv->title = "Shop";
    fire(mv, FFWEB_NAV_STARTING, "https://system.example/Login.php?p=Donate", 7, 1);
    fire(mv, FFWEB_NAV_STARTING, "https://blocked.example/", 8);
    fire(mv, FFWEB_TITLE_CHANGED);
    fire(mv, FFWEB_MESSAGE, "https://system.example/", 0, 0, "{\"a\":1}", nullptr);
    fire(mv, FFWEB_MESSAGE, "https://system.example/", 0, 0, "\"hi \\u00e4\"", "hi \xc3\xa4");
    fire(mv, FFWEB_NAV_COMPLETED, "", 7, 0);
    fire(mv, FFWEB_NAV_COMPLETED, "", 8, -1003);
    ScriptDone script([&](HRESULT hr, LPCWSTR res) { log.push_back("script " + std::to_string(hr) + " " + u8(res)); return S_OK; });
    CHECK(wv->ExecuteScript(L"document.title", &script) == S_OK);
    CHECK(log.empty() && script.calls == 0 && mv->decisions.empty());   // nothing ran inside the calls
    pump();
    std::vector<std::string> want = {
        "start https://system.example/Login.php?p=Donate 7 user",
        "start https://blocked.example/ 8",
        "title Shop",
        "msg {\"a\":1} https://system.example/ <not a string>",
        "msg \"hi \\u00e4\" https://system.example/ hi \xc3\xa4",
        "done 7 1 0",
        "done 8 0 13",   // COREWEBVIEW2_WEB_ERROR_STATUS_HOST_NAME_NOT_RESOLVED
        "script 0 \"document.title\"",
    };
    CHECK(log == want);
    if (log != want) for (auto& l : log) fprintf(stderr, "  got: %s\n", l.c_str());
    CHECK((mv->decisions == std::vector<std::pair<uint64_t, bool>>{ { 7, true }, { 8, false } }));
    CHECK(script.refs == 1);
    CHECK(wv->ExecuteScript(L"void 0", nullptr) == S_OK && mv->evals.back() == "void 0");
    log.clear();
    CHECK(wv->remove_DocumentTitleChanged(tTitle) == S_OK);
    fire(mv, FFWEB_TITLE_CHANGED);
    pump();
    CHECK(log.empty() && title.refs == 1);

    // ---- document-created scripts
    std::string id1, id2;
    AddDone add1([&](HRESULT hr, LPCWSTR id) { id1 = u8(id); return hr; });
    AddDone add2([&](HRESULT hr, LPCWSTR id) { id2 = u8(id); return hr; });
    CHECK(wv->AddScriptToExecuteOnDocumentCreated(L"var a=1;", &add1) == S_OK);
    CHECK(wv->AddScriptToExecuteOnDocumentCreated(L"var b=2;", &add2) == S_OK);
    CHECK((mv->scripts == std::vector<std::string>{ "var a=1;", "var b=2;" }) && id1.empty());
    pump();
    CHECK(!id1.empty() && !id2.empty() && id1 != id2);
    std::wstring wid1(id1.begin(), id1.end());
    CHECK(wv->RemoveScriptToExecuteOnDocumentCreated(wid1.c_str()) == S_OK && (mv->scripts == std::vector<std::string>{ "var b=2;" }));

    // ---- web messages to the page
    CHECK(wv->PostWebMessageAsString(L"say \"hi\"\n\\") == S_OK && mv->posts.back() == "\"say \\\"hi\\\"\\u000a\\\\\"");
    CHECK(wv->PostWebMessageAsJson(L"{\"k\":[1,2]}") == S_OK && mv->posts.back() == "{\"k\":[1,2]}");
    st->put_IsWebMessageEnabled(FALSE);
    size_t posts = mv->posts.size();
    CHECK(wv->PostWebMessageAsJson(L"1") == S_OK && mv->posts.size() == posts);
    log.clear();
    fire(mv, FFWEB_MESSAGE, "https://x/", 0, 0, "1", nullptr);
    pump();
    CHECK(log.empty());
    st->put_IsWebMessageEnabled(TRUE);

    // ---- NewWindowRequested
    fire(mv, FFWEB_NEW_WINDOW, "https://example.org/a", 0, 1);   // no handler -> system browser
    pump();
    CHECK(opened("https://example.org/a"));
    ICoreWebView2Controller* ctl2 = makeController(env, top);
    CHECK(ctl2 != nullptr);
    FFWebView* mv2 = g_views.back();
    ICoreWebView2* wv2 = nullptr;
    ctl2->get_CoreWebView2(&wv2);
    ICoreWebView2Deferral* deferral = nullptr;
    std::string seen;
    NewWin newWin([&](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) {
        LPWSTR u; BOOL user, h = TRUE; ICoreWebView2* nw = (ICoreWebView2*)1;
        a->get_Uri(&u); a->get_IsUserInitiated(&user); a->get_Handled(&h); a->get_NewWindow(&nw);
        std::string us = take(u);
        seen = us + (user ? " user" : "") + (h ? " handled?" : "") + (nw ? " window?" : "");
        if (us.find("/b") != std::string::npos) a->put_Handled(TRUE);
        if (us.find("/c") != std::string::npos) a->put_NewWindow(wv2);
        if (us.find("/d") != std::string::npos) CHECK(a->GetDeferral(&deferral) == S_OK && deferral);
        return S_OK;
    });
    EventRegistrationToken tNew;
    CHECK(wv->add_NewWindowRequested(&newWin, &tNew) == S_OK);
    fire(mv, FFWEB_NEW_WINDOW, "https://example.org/b");
    fire(mv, FFWEB_NEW_WINDOW, "https://example.org/c");
    fire(mv, FFWEB_NEW_WINDOW, "https://example.org/d");
    pump();
    CHECK(!opened("https://example.org/b"));                      // Handled
    CHECK(!opened("https://example.org/c") && mv2->url == "https://example.org/c");   // NewWindow loads it
    CHECK(!opened("https://example.org/d") && deferral);          // deferred
    if (deferral) {
        CHECK(deferral->Complete() == S_OK && opened("https://example.org/d"));
        CHECK(deferral->Complete() == E_STATE);
        CHECK(deferral->Release() == 0);
    }
    fire(mv, FFWEB_NEW_WINDOW, "https://example.org/e", 0, 1);   // handler looks, sets nothing -> system browser
    pump();
    CHECK(opened("https://example.org/e") && seen == "https://example.org/e user");
    std::string before2 = readFile(getenv("FF_WEB_OPENED"));
    fire(mv, FFWEB_NEW_WINDOW, "about:blank");                    // not http(s): ff_open_url refuses
    pump();
    CHECK(readFile(getenv("FF_WEB_OPENED")) == before2);
    CHECK(wv->remove_NewWindowRequested(tNew) == S_OK && newWin.refs == 1);
    int calls = newWin.calls;
    fire(mv, FFWEB_NEW_WINDOW, "https://example.org/f");
    pump();
    CHECK(newWin.calls == calls && opened("https://example.org/f"));

    // ---- Close: queued events are dropped, handlers released, calls fail with ERROR_INVALID_STATE
    log.clear();
    fire(mv, FFWEB_NAV_COMPLETED, "", 9, 0);
    CHECK(ctl->Close() == S_OK && mv->destroyed);
    pump();
    CHECK(log.empty());
    CHECK(navStart.refs == 1 && navDone.refs == 1 && msg.refs == 1);
    CHECK(wv->Navigate(L"https://example.com/") == E_STATE && ctl->put_Bounds(r) == E_STATE);
    CHECK(wv->get_Settings(&st2) == E_STATE && ctl->get_CoreWebView2(&wv2) == E_STATE);
    CHECK(ctl->Close() == S_OK);
    CHECK(st->Release() == 1);   // the web view still holds its settings
    CHECK(wv->Release() == 1);   // the controller still holds it
    CHECK(ctl->Release() == 0);

    // ---- last Release of a controller without Close closes the view
    wv2->Release();
    CHECK(!mv2->destroyed && ctl2->Release() == 0 && mv2->destroyed);

    // ---- backend failure -> the completion handler gets the error
    g_failCreate = true;
    HRESULT failHr = S_OK;
    ICoreWebView2Controller* none = makeController(env, top, &failHr);
    CHECK(none == nullptr && failHr == E_FAIL);
    g_failCreate = false;

    CHECK(env->Release() == 0);
    DestroyWindow(child);
    DestroyWindow(top);

    if (g_fail) { fprintf(stderr, "web_test: FAIL (%d of %d checks failed)\n", g_fail, g_fail + g_pass); return 1; }
    fprintf(stderr, "web_test: PASS (%d checks)\n", g_pass);
    return 0;
}
