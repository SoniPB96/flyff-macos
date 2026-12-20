// WebView2 (Microsoft's WebView2.h, see compat/ff_api_web.h) on a native web view (web_backend.h, WKWebView).
// Covers what a WebView2 host such as DC's shop window CWndWebView2Shop uses:
//   CreateCoreWebView2EnvironmentWithOptions -> ICoreWebView2Environment::CreateCoreWebView2Controller(HWND)
//   -> ICoreWebView2Controller (bounds, visibility, zoom, focus, Close) -> ICoreWebView2 (navigation, scripts,
//   web messages, settings, NavigationStarting/Completed, NewWindowRequested, WebMessageReceived, DocumentTitleChanged).
// - As in WebView2, completion and event handlers never run inside the call that caused them: they run on the
//   UI thread from the game's message loop (a thread timer, i.e. SetTimer + TIMERPROC via DispatchMessage).
// - Every other interface method returns E_NOTIMPL. QueryInterface answers IUnknown and the interface itself only
//   (no ICoreWebView2_2.., ICoreWebView2Settings2..), which is what an old WebView2 runtime answers.
// - After ICoreWebView2Controller::Close (or its last Release) methods fail with HRESULT_FROM_WIN32(ERROR_INVALID_STATE).
#include "ff_api_web.h"
#include "web_backend.h"

namespace {

const HRESULT E_STATE = HRESULT_FROM_WIN32(ERROR_INVALID_STATE);
// Reported as the runtime ("Edge") version, Chromium style. Hosts only test it for presence or a minimum.
const char kVersion[] = "143.0.0.0";

// ---------------------------------------------------------------- strings (WCHAR is UTF-32 here)
std::string u8(LPCWSTR s) {
    int n = s ? (int)wcslen(s) : 0;
    if (!n) return std::string();
    std::string r((size_t)WideCharToMultiByte(CP_UTF8, 0, s, n, nullptr, 0, nullptr, nullptr), '\0');
    if (!r.empty()) WideCharToMultiByte(CP_UTF8, 0, s, n, &r[0], (int)r.size(), nullptr, nullptr);
    return r;
}
std::wstring wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    std::wstring r((size_t)MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), L'\0');
    if (!r.empty()) MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &r[0], (int)r.size());
    return r;
}
HRESULT outStr(LPWSTR* out, const std::string& s) {   // CoTaskMemAlloc'ed copy, as WebView2 getters return
    if (!out) return E_POINTER;
    std::wstring w = wide(s);
    size_t bytes = (w.size() + 1) * sizeof(WCHAR);
    if (!(*out = (LPWSTR)CoTaskMemAlloc(bytes))) return E_OUTOFMEMORY;
    memcpy(*out, w.c_str(), bytes);
    return S_OK;
}
std::string jsonQuote(const std::string& s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
        else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += (char)c;
    }
    return o + "\"";
}
bool hasScheme(const std::string& u) {   // WebView2 rejects URIs without a scheme with E_INVALIDARG
    size_t c = u.find(':');
    if (c == std::string::npos || c == 0 || !isalpha((unsigned char)u[0])) return false;
    for (size_t i = 1; i < c; i++)
        if (!isalnum((unsigned char)u[i]) && !strchr("+-.", u[i])) return false;
    return true;
}

// ---------------------------------------------------------------- COM plumbing
template <class T> struct Ref {
    T* p = nullptr;
    Ref() {}
    explicit Ref(T* q) : p(q) { if (p) p->AddRef(); }
    Ref(const Ref& o) : Ref(o.p) {}
    Ref& operator=(const Ref& o) { Ref t(o); std::swap(p, t.p); return *this; }
    ~Ref() { if (p) p->Release(); }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// Objects start at 0 references; wrap every `new` in a Ref.
template <class I> struct Com : I {
    ULONG refs = 0;   // ponytail: not atomic - WebView2 objects belong to the UI thread
    virtual ~Com() {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = (iid == IID_IUnknown || iid == __uuidof(I)) ? static_cast<I*>(this) : nullptr;
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --refs; if (!r) delete this; return r; }
};
template <class T> HRESULT handOut(T** out, T* p) { if (!out) return E_POINTER; *out = p; if (p) p->AddRef(); return S_OK; }

int64_t g_lastToken = 0;
template <class H> struct Handlers {
    std::vector<std::pair<int64_t, Ref<H>>> list;
    HRESULT add(H* h, EventRegistrationToken* t) {
        if (!h || !t) return E_POINTER;
        t->value = ++g_lastToken;
        list.push_back({ t->value, Ref<H>(h) });
        return S_OK;
    }
    HRESULT remove(EventRegistrationToken t) {
        for (auto it = list.begin(); it != list.end(); ++it)
            if (it->first == t.value) { list.erase(it); break; }
        return S_OK;
    }
    template <class... A> void fire(A... a) {
        auto copy = list;   // a handler may remove itself or close the view
        for (auto& e : copy) e.second->Invoke(a...);
    }
};

// ---------------------------------------------------------------- UI-thread queue, run from the message loop
std::deque<std::function<void()>> g_queue;
UINT_PTR g_timer = 0;
void runQueued(HWND, UINT, UINT_PTR, DWORD) {
    KillTimer(nullptr, g_timer);
    g_timer = 0;
    std::deque<std::function<void()>> q;
    q.swap(g_queue);   // work queued while running goes to the next round
    for (auto& f : q) f();
}
void later(std::function<void()> f) {
    g_queue.push_back(std::move(f));
    if (!g_timer) g_timer = SetTimer(nullptr, 0, 0, runQueued);
}

COREWEBVIEW2_WEB_ERROR_STATUS webError(int nsurlError) {
    switch (nsurlError) {
    case -999: return COREWEBVIEW2_WEB_ERROR_STATUS_OPERATION_CANCELED;
    case -1001: return COREWEBVIEW2_WEB_ERROR_STATUS_TIMEOUT;
    case -1003: case -1006: return COREWEBVIEW2_WEB_ERROR_STATUS_HOST_NAME_NOT_RESOLVED;
    case -1004: case -1200: return COREWEBVIEW2_WEB_ERROR_STATUS_CANNOT_CONNECT;
    case -1005: return COREWEBVIEW2_WEB_ERROR_STATUS_CONNECTION_ABORTED;
    case -1009: return COREWEBVIEW2_WEB_ERROR_STATUS_DISCONNECTED;
    case -1007: case -1010: return COREWEBVIEW2_WEB_ERROR_STATUS_REDIRECT_FAILED;
    case -1011: return COREWEBVIEW2_WEB_ERROR_STATUS_ERROR_HTTP_INVALID_SERVER_RESPONSE;
    case -1013: return COREWEBVIEW2_WEB_ERROR_STATUS_VALID_AUTHENTICATION_CREDENTIALS_REQUIRED;
    case -1201: return COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_EXPIRED;
    case -1202: case -1203: case -1204: return COREWEBVIEW2_WEB_ERROR_STATUS_CERTIFICATE_IS_INVALID;
    case -1205: case -1206: return COREWEBVIEW2_WEB_ERROR_STATUS_CLIENT_CERTIFICATE_CONTAINS_ERRORS;
    default: return COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
    }
}

#define NOTIMPL(name, ...) HRESULT STDMETHODCALLTYPE name(__VA_ARGS__) override { return E_NOTIMPL; }
#define NOTIMPL_EVENT(name, H) NOTIMPL(add_##name, H*, EventRegistrationToken*) NOTIMPL(remove_##name, EventRegistrationToken)

// ---------------------------------------------------------------- settings (stored; applied where WKWebView can)
struct Settings : Com<ICoreWebView2Settings> {
    enum { SCRIPT, MESSAGES, DIALOGS, STATUSBAR, DEVTOOLS, MENUS, HOSTOBJECTS, ZOOM, ERRORPAGE, COUNT };
    BOOL f[COUNT];
    FFWebView* view = nullptr;   // cleared when the web view closes
    Settings() { for (BOOL& b : f) b = TRUE; }   // WebView2 defaults: all enabled
    void apply() { if (view) ff_webb_settings(view, { !!f[SCRIPT], !!f[DIALOGS], !!f[DEVTOOLS], !!f[MENUS], !!f[ZOOM] }); }
    HRESULT get(int i, BOOL* v) { if (!v) return E_POINTER; *v = f[i]; return S_OK; }
    HRESULT put(int i, BOOL v) { f[i] = v ? TRUE : FALSE; apply(); return S_OK; }
#define FLAG(name, i) \
    HRESULT STDMETHODCALLTYPE get_##name(BOOL* v) override { return get(i, v); } \
    HRESULT STDMETHODCALLTYPE put_##name(BOOL v) override { return put(i, v); }
    FLAG(IsScriptEnabled, SCRIPT)
    FLAG(IsWebMessageEnabled, MESSAGES)
    FLAG(AreDefaultScriptDialogsEnabled, DIALOGS)
    FLAG(IsStatusBarEnabled, STATUSBAR)
    FLAG(AreDevToolsEnabled, DEVTOOLS)
    FLAG(AreDefaultContextMenusEnabled, MENUS)
    FLAG(AreHostObjectsAllowed, HOSTOBJECTS)
    FLAG(IsZoomControlEnabled, ZOOM)
    FLAG(IsBuiltInErrorPageEnabled, ERRORPAGE)
#undef FLAG
};

// ---------------------------------------------------------------- event arguments
struct NavStartingArgs : Com<ICoreWebView2NavigationStartingEventArgs> {
    std::string uri; BOOL user = FALSE, cancel = FALSE; UINT64 id = 0;
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override { return outStr(v, uri); }
    HRESULT STDMETHODCALLTYPE get_IsUserInitiated(BOOL* v) override { if (!v) return E_POINTER; *v = user; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_IsRedirected(BOOL* v) override { if (!v) return E_POINTER; *v = FALSE; return S_OK; }
    NOTIMPL(get_RequestHeaders, ICoreWebView2HttpRequestHeaders**)
    HRESULT STDMETHODCALLTYPE get_Cancel(BOOL* v) override { if (!v) return E_POINTER; *v = cancel; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Cancel(BOOL v) override { cancel = v ? TRUE : FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_NavigationId(UINT64* v) override { if (!v) return E_POINTER; *v = id; return S_OK; }
};

struct NavCompletedArgs : Com<ICoreWebView2NavigationCompletedEventArgs> {
    BOOL ok = FALSE; COREWEBVIEW2_WEB_ERROR_STATUS status = COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN; UINT64 id = 0;
    HRESULT STDMETHODCALLTYPE get_IsSuccess(BOOL* v) override { if (!v) return E_POINTER; *v = ok; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_WebErrorStatus(COREWEBVIEW2_WEB_ERROR_STATUS* v) override { if (!v) return E_POINTER; *v = status; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_NavigationId(UINT64* v) override { if (!v) return E_POINTER; *v = id; return S_OK; }
};

struct MessageArgs : Com<ICoreWebView2WebMessageReceivedEventArgs> {
    std::string source, json, str; bool isString = false;
    HRESULT STDMETHODCALLTYPE get_Source(LPWSTR* v) override { return outStr(v, source); }
    HRESULT STDMETHODCALLTYPE get_WebMessageAsJson(LPWSTR* v) override { return outStr(v, json); }
    HRESULT STDMETHODCALLTYPE TryGetWebMessageAsString(LPWSTR* v) override {
        if (!v) return E_POINTER;
        if (!isString) { *v = nullptr; return E_INVALIDARG; }
        return outStr(v, str);
    }
};

struct Deferral : Com<ICoreWebView2Deferral> {
    std::function<void()> done;
    HRESULT STDMETHODCALLTYPE Complete() override {
        if (!done) return E_STATE;
        auto f = std::move(done);
        done = nullptr;
        f();
        return S_OK;
    }
};

struct NewWindowArgs : Com<ICoreWebView2NewWindowRequestedEventArgs> {
    std::string uri; BOOL user = FALSE, handled = FALSE, deferred = FALSE; Ref<ICoreWebView2> win;
    // After the handlers (or the deferral): NewWindow set -> it loads the page; Handled -> nothing;
    // otherwise WebView2 would open its own popup window - here the page opens in the system browser.
    void finish() {
        if (win) win->Navigate(wide(uri).c_str());
        else if (!handled) ff_open_url(uri.c_str());
    }
    HRESULT STDMETHODCALLTYPE get_Uri(LPWSTR* v) override { return outStr(v, uri); }
    HRESULT STDMETHODCALLTYPE put_NewWindow(ICoreWebView2* w) override { win = Ref<ICoreWebView2>(w); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_NewWindow(ICoreWebView2** w) override { return handOut(w, win.p); }
    HRESULT STDMETHODCALLTYPE put_Handled(BOOL v) override { handled = v ? TRUE : FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Handled(BOOL* v) override { if (!v) return E_POINTER; *v = handled; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_IsUserInitiated(BOOL* v) override { if (!v) return E_POINTER; *v = user; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetDeferral(ICoreWebView2Deferral** out) override {
        if (!out) return E_POINTER;
        if (deferred) return E_STATE;
        deferred = TRUE;
        Ref<Deferral> d(new Deferral);
        Ref<NewWindowArgs> self(this);
        d->done = [self] { self->finish(); };
        return handOut<ICoreWebView2Deferral>(out, d.p);
    }
    NOTIMPL(get_WindowFeatures, ICoreWebView2WindowFeatures**)
};

// ---------------------------------------------------------------- ICoreWebView2
struct Ev { FFWebEventKind kind; std::string url, text, text2; bool hasText2; uint64_t id; int code; };

struct WebView : Com<ICoreWebView2> {
    FFWebView* view = nullptr;   // null once closed
    Ref<Settings> settings{ new Settings };
    Handlers<ICoreWebView2NavigationStartingEventHandler> navStarting;
    Handlers<ICoreWebView2NavigationCompletedEventHandler> navCompleted;
    Handlers<ICoreWebView2NewWindowRequestedEventHandler> newWindow;
    Handlers<ICoreWebView2WebMessageReceivedEventHandler> messages;
    Handlers<ICoreWebView2DocumentTitleChangedEventHandler> titleChanged;
    std::map<uint64_t, Ref<ICoreWebView2ExecuteScriptCompletedHandler>> scripts;
    std::vector<std::pair<std::string, std::string>> docScripts;   // id, source
    uint64_t lastId = 0;

    ~WebView() { close(); }
    void close() {   // like WebView2's Close: the view goes away and every handler is released
        if (view) ff_webb_destroy(view);
        view = nullptr;
        settings->view = nullptr;
        navStarting.list.clear(); navCompleted.list.clear(); newWindow.list.clear();
        messages.list.clear(); titleChanged.list.clear();
        scripts.clear();
    }
    void pushScripts() {
        std::vector<const char*> js;
        for (auto& s : docScripts) js.push_back(s.second.c_str());
        ff_webb_user_scripts(view, js.data(), (int)js.size());
    }

    void event(const Ev& e) {   // from the queue (ff_web_event)
        if (!view) return;
        switch (e.kind) {
        case FFWEB_NAV_STARTING: {
            Ref<NavStartingArgs> a(new NavStartingArgs);
            a->uri = e.url; a->user = e.code ? TRUE : FALSE; a->id = e.id;
            navStarting.fire(this, a.p);
            if (view) ff_webb_decide(view, e.id, !a->cancel);
            break;
        }
        case FFWEB_NAV_COMPLETED: {
            Ref<NavCompletedArgs> a(new NavCompletedArgs);
            a->ok = e.code == 0; a->status = e.code ? webError(e.code) : COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN; a->id = e.id;
            navCompleted.fire(this, a.p);
            break;
        }
        case FFWEB_TITLE_CHANGED:
            titleChanged.fire(this, (IUnknown*)nullptr);
            break;
        case FFWEB_MESSAGE: {
            if (!settings->f[Settings::MESSAGES]) break;
            Ref<MessageArgs> a(new MessageArgs);
            a->source = e.url; a->json = e.text; a->str = e.text2; a->isString = e.hasText2;
            messages.fire(this, a.p);
            break;
        }
        case FFWEB_NEW_WINDOW: {
            Ref<NewWindowArgs> a(new NewWindowArgs);
            a->uri = e.url; a->user = e.code ? TRUE : FALSE;
            newWindow.fire(this, a.p);
            if (!a->deferred) a->finish();
            break;
        }
        case FFWEB_SCRIPT_RESULT: {
            auto it = scripts.find(e.id);
            if (it == scripts.end()) break;
            Ref<ICoreWebView2ExecuteScriptCompletedHandler> h = it->second;
            scripts.erase(it);
            h->Invoke(S_OK, wide(e.text).c_str());
            break;
        }
        }
    }

#define LIVE if (!view) return E_STATE
    HRESULT STDMETHODCALLTYPE get_Settings(ICoreWebView2Settings** s) override { LIVE; return handOut<ICoreWebView2Settings>(s, settings.p); }
    HRESULT STDMETHODCALLTYPE get_Source(LPWSTR* uri) override { LIVE; return outStr(uri, ff_webb_url(view)); }
    HRESULT STDMETHODCALLTYPE Navigate(LPCWSTR uri) override {
        LIVE;
        std::string u = u8(uri);
        if (!hasScheme(u)) return E_INVALIDARG;
        ff_webb_navigate(view, u.c_str());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE NavigateToString(LPCWSTR html) override { LIVE; ff_webb_html(view, u8(html).c_str()); return S_OK; }
    HRESULT STDMETHODCALLTYPE add_NavigationStarting(ICoreWebView2NavigationStartingEventHandler* h, EventRegistrationToken* t) override { LIVE; return navStarting.add(h, t); }
    HRESULT STDMETHODCALLTYPE remove_NavigationStarting(EventRegistrationToken t) override { return navStarting.remove(t); }
    HRESULT STDMETHODCALLTYPE add_NavigationCompleted(ICoreWebView2NavigationCompletedEventHandler* h, EventRegistrationToken* t) override { LIVE; return navCompleted.add(h, t); }
    HRESULT STDMETHODCALLTYPE remove_NavigationCompleted(EventRegistrationToken t) override { return navCompleted.remove(t); }
    HRESULT STDMETHODCALLTYPE add_NewWindowRequested(ICoreWebView2NewWindowRequestedEventHandler* h, EventRegistrationToken* t) override { LIVE; return newWindow.add(h, t); }
    HRESULT STDMETHODCALLTYPE remove_NewWindowRequested(EventRegistrationToken t) override { return newWindow.remove(t); }
    HRESULT STDMETHODCALLTYPE add_WebMessageReceived(ICoreWebView2WebMessageReceivedEventHandler* h, EventRegistrationToken* t) override { LIVE; return messages.add(h, t); }
    HRESULT STDMETHODCALLTYPE remove_WebMessageReceived(EventRegistrationToken t) override { return messages.remove(t); }
    HRESULT STDMETHODCALLTYPE add_DocumentTitleChanged(ICoreWebView2DocumentTitleChangedEventHandler* h, EventRegistrationToken* t) override { LIVE; return titleChanged.add(h, t); }
    HRESULT STDMETHODCALLTYPE remove_DocumentTitleChanged(EventRegistrationToken t) override { return titleChanged.remove(t); }
    HRESULT STDMETHODCALLTYPE get_DocumentTitle(LPWSTR* title) override { LIVE; return outStr(title, ff_webb_title(view)); }
    HRESULT STDMETHODCALLTYPE AddScriptToExecuteOnDocumentCreated(LPCWSTR js, ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler* h) override {
        LIVE;
        std::string id = std::to_string(++lastId);
        docScripts.push_back({ id, u8(js) });
        pushScripts();
        if (h) {
            Ref<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler> hr(h);
            later([hr, id] { hr->Invoke(S_OK, wide(id).c_str()); });
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE RemoveScriptToExecuteOnDocumentCreated(LPCWSTR id) override {
        LIVE;
        std::string s = u8(id);
        docScripts.erase(std::remove_if(docScripts.begin(), docScripts.end(), [&](const std::pair<std::string, std::string>& d) { return d.first == s; }), docScripts.end());
        pushScripts();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ExecuteScript(LPCWSTR js, ICoreWebView2ExecuteScriptCompletedHandler* h) override {
        LIVE;
        uint64_t id = 0;
        if (h) scripts[id = ++lastId] = Ref<ICoreWebView2ExecuteScriptCompletedHandler>(h);
        ff_webb_eval(view, u8(js).c_str(), id);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reload() override { LIVE; ff_webb_command(view, FFWEB_RELOAD); return S_OK; }
    HRESULT STDMETHODCALLTYPE Stop() override { LIVE; ff_webb_command(view, FFWEB_STOP); return S_OK; }
    HRESULT STDMETHODCALLTYPE GoBack() override { LIVE; ff_webb_command(view, FFWEB_BACK); return S_OK; }
    HRESULT STDMETHODCALLTYPE GoForward() override { LIVE; ff_webb_command(view, FFWEB_FORWARD); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_CanGoBack(BOOL* v) override { LIVE; if (!v) return E_POINTER; *v = ff_webb_can_go(view, false); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_CanGoForward(BOOL* v) override { LIVE; if (!v) return E_POINTER; *v = ff_webb_can_go(view, true); return S_OK; }
    HRESULT STDMETHODCALLTYPE PostWebMessageAsJson(LPCWSTR json) override {
        LIVE;
        if (settings->f[Settings::MESSAGES]) ff_webb_post_message(view, u8(json).c_str());
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PostWebMessageAsString(LPCWSTR s) override {
        LIVE;
        if (settings->f[Settings::MESSAGES]) ff_webb_post_message(view, jsonQuote(u8(s)).c_str());
        return S_OK;
    }
#undef LIVE
    NOTIMPL_EVENT(ContentLoading, ICoreWebView2ContentLoadingEventHandler)
    NOTIMPL_EVENT(SourceChanged, ICoreWebView2SourceChangedEventHandler)
    NOTIMPL_EVENT(HistoryChanged, ICoreWebView2HistoryChangedEventHandler)
    NOTIMPL_EVENT(FrameNavigationStarting, ICoreWebView2NavigationStartingEventHandler)
    NOTIMPL_EVENT(FrameNavigationCompleted, ICoreWebView2NavigationCompletedEventHandler)
    NOTIMPL_EVENT(ScriptDialogOpening, ICoreWebView2ScriptDialogOpeningEventHandler)
    NOTIMPL_EVENT(PermissionRequested, ICoreWebView2PermissionRequestedEventHandler)
    NOTIMPL_EVENT(ProcessFailed, ICoreWebView2ProcessFailedEventHandler)
    NOTIMPL_EVENT(ContainsFullScreenElementChanged, ICoreWebView2ContainsFullScreenElementChangedEventHandler)
    NOTIMPL_EVENT(WebResourceRequested, ICoreWebView2WebResourceRequestedEventHandler)
    NOTIMPL_EVENT(WindowCloseRequested, ICoreWebView2WindowCloseRequestedEventHandler)
    NOTIMPL(CapturePreview, COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT, IStream*, ICoreWebView2CapturePreviewCompletedHandler*)
    NOTIMPL(CallDevToolsProtocolMethod, LPCWSTR, LPCWSTR, ICoreWebView2CallDevToolsProtocolMethodCompletedHandler*)
    NOTIMPL(get_BrowserProcessId, UINT32*)
    NOTIMPL(GetDevToolsProtocolEventReceiver, LPCWSTR, ICoreWebView2DevToolsProtocolEventReceiver**)
    NOTIMPL(AddHostObjectToScript, LPCWSTR, VARIANT*)
    NOTIMPL(RemoveHostObjectFromScript, LPCWSTR)
    NOTIMPL(OpenDevToolsWindow)
    NOTIMPL(get_ContainsFullScreenElement, BOOL*)
    NOTIMPL(AddWebResourceRequestedFilter, const LPCWSTR, const COREWEBVIEW2_WEB_RESOURCE_CONTEXT)
    NOTIMPL(RemoveWebResourceRequestedFilter, const LPCWSTR, const COREWEBVIEW2_WEB_RESOURCE_CONTEXT)
};

// ---------------------------------------------------------------- ICoreWebView2Controller
struct Controller : Com<ICoreWebView2Controller> {
    Ref<WebView> core{ new WebView };
    HWND parent = nullptr;
    RECT bounds = { 0, 0, 0, 0 };
    BOOL visible = TRUE;
    double zoom = 1.0;

    ~Controller() { core->close(); }
    // Bounds are client pixels of `parent`; a child HWND is a bookkeeping record of the port, so the view goes into
    // the top-level (SDL) window, offset by the child's position.
    void place() {
        HWND top = parent;
        while (HWND p = GetParent(top)) top = p;
        POINT o = { 0, 0 }, t = { 0, 0 };
        ClientToScreen(parent, &o);
        ClientToScreen(top, &t);
        RECT c = { 0, 0, 0, 0 };
        GetClientRect(top, &c);
        ff_webb_frame(core->view, bounds.left + o.x - t.x, bounds.top + o.y - t.y, bounds.right - bounds.left,
                      bounds.bottom - bounds.top, c.right - c.left, c.bottom - c.top);
    }
#define LIVE if (!core->view) return E_STATE
    HRESULT STDMETHODCALLTYPE get_IsVisible(BOOL* v) override { LIVE; if (!v) return E_POINTER; *v = visible; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL v) override { LIVE; visible = v ? TRUE : FALSE; ff_webb_visible(core->view, visible); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Bounds(RECT* r) override { LIVE; if (!r) return E_POINTER; *r = bounds; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_Bounds(RECT r) override { LIVE; bounds = r; place(); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ZoomFactor(double* z) override { LIVE; if (!z) return E_POINTER; *z = zoom; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_ZoomFactor(double z) override {
        LIVE;
        if (!(z > 0)) return E_INVALIDARG;
        ff_webb_zoom(core->view, zoom = z);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetBoundsAndZoomFactor(RECT r, double z) override {
        HRESULT hr = put_ZoomFactor(z);
        return FAILED(hr) ? hr : put_Bounds(r);
    }
    HRESULT STDMETHODCALLTYPE MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON) override { LIVE; ff_webb_focus(core->view); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_ParentWindow(HWND* h) override { LIVE; if (!h) return E_POINTER; *h = parent; return S_OK; }
    HRESULT STDMETHODCALLTYPE NotifyParentWindowPositionChanged() override { LIVE; place(); return S_OK; }
    HRESULT STDMETHODCALLTYPE Close() override { core->close(); return S_OK; }
    HRESULT STDMETHODCALLTYPE get_CoreWebView2(ICoreWebView2** w) override { LIVE; return handOut<ICoreWebView2>(w, core.p); }
#undef LIVE
    NOTIMPL_EVENT(ZoomFactorChanged, ICoreWebView2ZoomFactorChangedEventHandler)
    NOTIMPL_EVENT(MoveFocusRequested, ICoreWebView2MoveFocusRequestedEventHandler)
    NOTIMPL_EVENT(GotFocus, ICoreWebView2FocusChangedEventHandler)
    NOTIMPL_EVENT(LostFocus, ICoreWebView2FocusChangedEventHandler)
    NOTIMPL_EVENT(AcceleratorKeyPressed, ICoreWebView2AcceleratorKeyPressedEventHandler)
    NOTIMPL(put_ParentWindow, HWND)
};

// ---------------------------------------------------------------- ICoreWebView2Environment
struct Env : Com<ICoreWebView2Environment> {
    HRESULT STDMETHODCALLTYPE CreateCoreWebView2Controller(HWND parent, ICoreWebView2CreateCoreWebView2ControllerCompletedHandler* handler) override {
        if (!handler) return E_POINTER;
        if (!IsWindow(parent)) return E_INVALIDARG;
        Ref<Env> self(this);
        Ref<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler> h(handler);
        later([self, h, parent] {
            Ref<Controller> c(new Controller);
            c->parent = parent;
            HWND top = parent;
            while (HWND p = GetParent(top)) top = p;
            if (IsWindow(parent)) c->core->view = ff_webb_create(top, c->core.p);   // top-level HWND == SDL_Window*
            if (!c->core->view) { h->Invoke(E_FAIL, nullptr); return; }
            c->core->settings->view = c->core->view;
            c->core->settings->apply();
            c->place();
            h->Invoke(S_OK, c.p);
        });
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_BrowserVersionString(LPWSTR* v) override { return outStr(v, kVersion); }
    NOTIMPL(CreateWebResourceResponse, IStream*, int, LPCWSTR, LPCWSTR, ICoreWebView2WebResourceResponse**)
    NOTIMPL_EVENT(NewBrowserVersionAvailable, ICoreWebView2NewBrowserVersionAvailableEventHandler)
};

#undef NOTIMPL_EVENT
#undef NOTIMPL
} // namespace

void ff_web_event(void* owner, const FFWebEvent& e) {
    Ev ev{ e.kind, e.url ? e.url : "", e.text ? e.text : "", e.text2 ? e.text2 : "", e.text2 != nullptr, e.id, e.code };
    Ref<WebView> wv((WebView*)owner);
    later([wv, ev] { wv->event(ev); });
}

// ---------------------------------------------------------------- WebView2Loader.dll exports
// Reached through LoadLibrary("WebView2Loader.dll") + GetProcAddress (package `sys`), or called directly.
// The browser folder and the environment options are ignored; the profile is WebKit's persistent default store.
extern "C" HRESULT CreateCoreWebView2EnvironmentWithOptions(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                                            ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* handler) {
    if (!handler) return E_POINTER;
    Ref<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler> h(handler);
    later([h] { Ref<Env> env(new Env); h->Invoke(S_OK, env.p); });
    return S_OK;
}

extern "C" HRESULT GetAvailableCoreWebView2BrowserVersionString(PCWSTR, LPWSTR* versionInfo) {
    return outStr(versionInfo, kVersion);
}

// ole32 task memory; weak so a fuller ole32 layer elsewhere wins.
__attribute__((weak)) LPVOID CoTaskMemAlloc(SIZE_T n) { return malloc(n ? n : 1); }
__attribute__((weak)) void CoTaskMemFree(LPVOID p) { free(p); }
