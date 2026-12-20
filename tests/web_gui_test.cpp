// Real-window test of the WebView2 layer with the WKWebView backend (compat/src/web_webview2.{cpp,mm}).
// Needs the window server: run tests/run_web_gui_test.sh from a normal Terminal session (not ssh, not headless).
// Does what a WebView2 host (DC's CWndWebView2Shop) does: CreateCoreWebView2EnvironmentWithOptions ->
// CreateCoreWebView2Controller(main HWND) -> put_Bounds -> Navigate("https://example.com"), on the port's message loop.
// Automatic checks (PASS/FAIL at the end): navigation events, document title, ExecuteScript, the web view's size in
// CSS pixels (client pixels -> points conversion), web messages both ways, NewWindowRequested from window.open.
// Then an interactive page stays up FF_WEB_GUI_HOLD seconds (default 20): type into its field and click its
// buttons - "[game]" lines show input that reached the game window (none should while you type in the page).
#include <WebView2.h>

static int g_fail = 0;
static void check(bool ok, const char* what, const std::string& detail = "") {
    fprintf(stderr, "%s %s%s%s\n", ok ? "  ok  " : "  FAIL", what, detail.empty() ? "" : ": ", detail.c_str());
    if (!ok) g_fail++;
}
static std::string u8(LPCWSTR s) {
    std::string r;
    if (!s) return r;
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, nullptr, 0, nullptr, nullptr);
    if (n > 1) { r.resize((size_t)n); WideCharToMultiByte(CP_UTF8, 0, s, -1, &r[0], n, nullptr, nullptr); r.resize((size_t)n - 1); }
    return r;
}
static std::string take(LPWSTR s) { std::string r = u8(s); CoTaskMemFree(s); return r; }
static uint64_t ms() { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000; }

// Handler objects the way a WebView2 host writes them (one class per interface, QueryInterface by IID).
template <class I, class... A> struct H : I {
    ULONG refs = 1;
    std::function<HRESULT(A...)> f;
    explicit H(std::function<HRESULT(A...)> fn) : f(fn) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (iid == IID_IUnknown || iid == __uuidof(I)) { *out = this; AddRef(); return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --refs; if (!r) delete this; return r; }
    HRESULT STDMETHODCALLTYPE Invoke(A... a) override { return f(a...); }
};
template <class I, class... A>   // common_type: A... is given explicitly, not deduced from the lambda
I* handler(typename std::common_type<std::function<HRESULT(A...)>>::type f) { return new H<I, A...>(f); }

static ICoreWebView2Controller* g_ctl = nullptr;
static ICoreWebView2* g_wv = nullptr;
static int g_step = 0;           // 0 loading, 1 checks running, 2 done
static bool g_interactive = false;

static void script(const wchar_t* js, std::function<void(const std::string&)> then) {
    g_wv->ExecuteScript(js, handler<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>(
        [then](HRESULT hr, LPCWSTR r) { then(hr == S_OK ? u8(r) : "<hr " + std::to_string(hr) + ">"); return S_OK; }));
}

static const wchar_t kPage[] =
    L"<html><body style='font:16px -apple-system;background:#ffe'><h3>WebView2 layer - interactive check</h3>"
    L"<p>Type here (the terminal must show no [game] WM_CHAR lines): <input id=t autofocus></p>"
    L"<p><button onclick=\"document.getElementById('r').textContent=confirm('Confirm works?')\">confirm()</button> "
    L"<button onclick=\"alert('alert works')\">alert()</button> "
    L"<a href='https://example.org/' target=_blank>target=_blank link (opens the system browser)</a></p>"
    L"<p>confirm result: <b id=r>-</b></p><p>Click outside this page afterwards: the game gets the keyboard back.</p>"
    L"</body></html>";

static void runChecks() {
    g_step = 1;
    script(L"document.title", [](const std::string& t) {
        check(t == "\"Example Domain\"", "ExecuteScript(document.title)", t);
        script(L"[window.innerWidth, window.innerHeight]", [](const std::string& s) {
            // bounds 600x400 client px in an 800x600 window -> 600x400 CSS px when the window is 800x600 points
            check(s == "[600,400]", "web view size in CSS px (bounds 600x400)", s);
            script(L"window.chrome.webview.addEventListener('message', function(e){ window.chrome.webview.postMessage({echo: e.data}); });"
                   L"window.chrome.webview.postMessage('ready'); 1",
                   [](const std::string& s) { check(s == "1", "bridge script", s); });
        });
    });
}

static LRESULT wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (g_interactive) {
        if (m == WM_CHAR) fprintf(stderr, "[game] WM_CHAR '%c'\n", (char)w);
        if (m == WM_KEYDOWN) fprintf(stderr, "[game] WM_KEYDOWN vk=0x%02x\n", (unsigned)w);
        if (m == WM_LBUTTONDOWN) fprintf(stderr, "[game] WM_LBUTTONDOWN at %d,%d\n", GET_X_LPARAM(l), GET_Y_LPARAM(l));
    }
    if (m == WM_SYSCOMMAND && (w & 0xFFF0) == SC_CLOSE) { PostQuitMessage(0); return 0; }
    return DefWindowProc(h, m, w, l);
}

int main() {
    WNDCLASS wc = {};
    wc.lpfnWndProc = wndProc;
    wc.lpszClassName = "webguitest";
    RegisterClass(&wc);
    HWND hwnd = CreateWindow("webguitest", "WebView2 layer test", WS_OVERLAPPEDWINDOW, 100, 100, 800, 600, nullptr, nullptr, nullptr, nullptr);
    if (!hwnd) { fprintf(stderr, "web_gui_test: FAIL (no window)\n"); return 1; }
    ShowWindow(hwnd, SW_SHOW);

    LPWSTR ver = nullptr;
    check(GetAvailableCoreWebView2BrowserVersionString(nullptr, &ver) == S_OK, "GetAvailableCoreWebView2BrowserVersionString", take(ver));
    bool sawStart = false, sawTitle = false, sawReady = false, sawEcho = false, sawPopup = false;

    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, L"WebView2Data", nullptr,
        handler<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(
            [&](HRESULT hr, ICoreWebView2Environment* env) {
                check(hr == S_OK && env, "environment created");
                if (!env) return hr;
                return env->CreateCoreWebView2Controller(hwnd, handler<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
                    [&](HRESULT hr, ICoreWebView2Controller* ctl) {
                        check(hr == S_OK && ctl, "controller created", std::to_string(hr));
                        if (!ctl) { g_step = 2; return hr; }
                        g_ctl = ctl;
                        ctl->AddRef();
                        ctl->get_CoreWebView2(&g_wv);
                        RECT r = { 100, 100, 700, 500 };
                        ctl->put_Bounds(r);
                        EventRegistrationToken t;
                        g_wv->add_NavigationStarting(handler<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>(
                            [&](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) {
                                LPWSTR u; a->get_Uri(&u);
                                fprintf(stderr, "        NavigationStarting %s\n", take(u).c_str());
                                sawStart = true;
                                return S_OK;
                            }), &t);
                        g_wv->add_NavigationCompleted(handler<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>(
                            [&](ICoreWebView2* wv, ICoreWebView2NavigationCompletedEventArgs* a) {
                                BOOL ok; COREWEBVIEW2_WEB_ERROR_STATUS st; LPWSTR src;
                                a->get_IsSuccess(&ok); a->get_WebErrorStatus(&st); wv->get_Source(&src);
                                std::string s = take(src);
                                fprintf(stderr, "        NavigationCompleted ok=%d status=%d %s\n", ok, (int)st, s.c_str());
                                if (g_step == 0) {
                                    check(ok && sawStart, "navigation to https://example.com", s);
                                    if (ok) runChecks(); else g_step = 2;
                                }
                                return S_OK;
                            }), &t);
                        g_wv->add_DocumentTitleChanged(handler<ICoreWebView2DocumentTitleChangedEventHandler, ICoreWebView2*, IUnknown*>(
                            [&](ICoreWebView2* wv, IUnknown*) {
                                LPWSTR title; wv->get_DocumentTitle(&title);
                                fprintf(stderr, "        DocumentTitleChanged '%s'\n", take(title).c_str());
                                sawTitle = true;
                                return S_OK;
                            }), &t);
                        g_wv->add_WebMessageReceived(handler<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
                            [&](ICoreWebView2* wv, ICoreWebView2WebMessageReceivedEventArgs* a) {
                                LPWSTR j; a->get_WebMessageAsJson(&j);
                                std::string json = take(j);
                                if (json == "\"ready\"") {
                                    LPWSTR s = nullptr;
                                    check(a->TryGetWebMessageAsString(&s) == S_OK && take(s) == "ready", "WebMessageReceived (string)");
                                    sawReady = true;
                                    wv->PostWebMessageAsJson(L"{\"ping\":42}");
                                } else if (!sawEcho) {
                                    check(json == "{\"echo\":{\"ping\":42}}", "PostWebMessageAsJson -> page -> WebMessageReceived", json);
                                    sawEcho = true;
                                    script(L"window.open('https://example.org/popup'); 1", [](const std::string&) {});
                                }
                                return S_OK;
                            }), &t);
                        g_wv->add_NewWindowRequested(handler<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>(
                            [&](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) {
                                LPWSTR u; a->get_Uri(&u);
                                std::string s = take(u);
                                if (!g_interactive) {   // the automatic window.open: swallow it; later ones open the browser
                                    check(s == "https://example.org/popup", "NewWindowRequested from window.open", s);
                                    a->put_Handled(TRUE);
                                    sawPopup = true;
                                    g_step = 2;
                                }
                                return S_OK;
                            }), &t);
                        check(g_wv->Navigate(L"https://example.com") == S_OK, "Navigate");
                        return S_OK;
                    }));
            }));
    check(hr == S_OK, "CreateCoreWebView2EnvironmentWithOptions");

    MSG m;
    uint64_t deadline = ms() + 30000;
    bool quit = false;
    while (!quit && g_step < 2 && ms() < deadline) {
        while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) quit = true; TranslateMessage(&m); DispatchMessage(&m); }
        usleep(5000);
    }
    check(g_step == 2, "all steps within 30 s");
    check(sawTitle, "DocumentTitleChanged");
    check(sawReady && sawEcho, "web messages both ways");
    check(sawPopup, "NewWindowRequested");
    fprintf(stderr, "web_gui_test: %s\n", g_fail ? "FAIL" : "PASS");

    const char* hold = getenv("FF_WEB_GUI_HOLD");
    int secs = hold ? atoi(hold) : 20;
    if (g_wv && secs > 0 && !quit) {
        g_interactive = true;
        g_wv->NavigateToString(kPage);
        g_ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        fprintf(stderr, "interactive page for %d s (close the window to end early)\n", secs);
        deadline = ms() + (uint64_t)secs * 1000;
        while (!quit && ms() < deadline) {
            while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) quit = true; TranslateMessage(&m); DispatchMessage(&m); }
            usleep(5000);
        }
    }
    if (g_ctl) { g_ctl->Close(); g_ctl->Release(); }
    if (g_wv) g_wv->Release();
    DestroyWindow(hwnd);
    return g_fail ? 1 : 0;
}
