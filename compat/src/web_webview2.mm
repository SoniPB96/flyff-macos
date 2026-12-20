// WKWebView backend of the WebView2 layer (interface: web_backend.h, COM side: web_webview2.cpp).
// Compiled WITHOUT the game prefix and without ARC (manual retain/release), like the port's other .mm files.
// - The web view is a subview of the SDL window's content view, above the game's Metal view. Bounds arrive in the
//   game's client pixels and are scaled to points (flipped if the content view is not flipped); the autoresizing
//   mask keeps the frame proportional when the window changes size (fullscreen toggle).
// - window.chrome.webview (postMessage, 'message' events) comes from a document-start script plus a
//   WKScriptMessageHandler, so pages written for WebView2 can talk to the host.
// - Input: like WebView2's child window, the web view gets its input exclusively. An SDL event filter drops mouse
//   events over a visible web view and key/text events while a web view has the keyboard focus; a click on the
//   game gives the keyboard back to SDL.
// - JavaScript alert/confirm/prompt are shown as sheets (the game keeps running).
// - Profile: WebKit's persistent default data store (cookies and logins survive restarts). WebKit has no public API
//   to place it in a chosen folder, so WebView2's userDataFolder is not used.
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include "web_backend.h"

asm(".linker_option \"-framework\", \"WebKit\"");   // the Makefile's link line does not name WebKit
#if __has_feature(objc_arc)
#error manual retain/release code: compile without -fobjc-arc
#endif

@class FFWebDelegate;
@interface FFWKWebView : WKWebView {
@public
    bool menus;   // AreDefaultContextMenusEnabled
}
@end

struct FFWebView {
    FFWKWebView* wk = nil;
    FFWebDelegate* del = nil;
    SDL_Window* sdl = nullptr;
    void* owner = nullptr;
    FFWebSettings settings = { true, true, true, true, true };
    std::map<uint64_t, void (^)(BOOL)> pending;   // NavigationStarting decisions (copied blocks)
    std::map<void*, uint64_t> navs;                // WKNavigation -> navigation id
    uint64_t nav = 0;                              // last allowed navigation
    std::string url, title;                        // buffers for ff_webb_url / ff_webb_title
};

static std::vector<FFWebView*> g_views;
static uint64_t g_lastNav = 0;

static NSString* ns(const char* s) { return s ? [NSString stringWithUTF8String:s] : nil; }
static const char* cs(NSString* s) { return s.UTF8String ?: ""; }
static void emit(FFWebView* v, FFWebEventKind kind, const char* url, uint64_t id, int code,
                 const char* text = nullptr, const char* text2 = nullptr) {
    FFWebEvent e = { kind, url, text, text2, id, code };
    ff_web_event(v->owner, e);
}

static NSString* const kBridge =
    @"(function(){var w=window.webkit&&window.webkit.messageHandlers&&window.webkit.messageHandlers.ffwebview2;"
     "if(!w)return;var l=[];window.chrome=window.chrome||{};window.chrome.webview={"
     "postMessage:function(m){w.postMessage({j:JSON.stringify(m),s:typeof m==='string'?m:null});},"
     "addEventListener:function(t,f){if(t==='message')l.push(f);},"
     "removeEventListener:function(t,f){var i=l.indexOf(f);if(i>=0)l.splice(i,1);},"
     "__ffDispatch:function(d){var e={data:d,source:window.chrome.webview};l.slice().forEach(function(f){f(e);});}};})();";

static std::string toJson(id r) {   // ExecuteScript's result format
    if (!r || ![NSJSONSerialization isValidJSONObject:@[ r ]]) return "null";
    NSData* d = [NSJSONSerialization dataWithJSONObject:r
                                                options:NSJSONWritingFragmentsAllowed | NSJSONWritingWithoutEscapingSlashes
                                                  error:nil];
    return d ? std::string((const char*)d.bytes, d.length) : "null";
}

static FFWebView* focusedView() {
    for (FFWebView* v : g_views) {
        id r = v->wk.window.firstResponder;
        if (v->wk.window.isKeyWindow && [r isKindOfClass:[NSView class]] && [(NSView*)r isDescendantOf:v->wk]) return v;
    }
    return nullptr;
}

static void releaseFocus(FFWebView* v) {   // keyboard back to SDL (and its text input, if the game had it on)
    NSWindow* w = v->wk.window;
    id r = w.firstResponder;
    if (![r isKindOfClass:[NSView class]] || ![(NSView*)r isDescendantOf:v->wk]) return;
    [w makeFirstResponder:w.contentView];
    if (SDL_TextInputActive(v->sdl)) { SDL_StopTextInput(v->sdl); SDL_StartTextInput(v->sdl); }
}

static void toFront(FFWebView* v) {   // the D3D device may add SDL's Metal view later, on top of ours
    NSView* sv = v->wk.superview;
    if (sv.subviews.lastObject != v->wk) [sv addSubview:v->wk positioned:NSWindowAbove relativeTo:nil];
}

// ---------------------------------------------------------------- input isolation (SDL event filter)
static SDL_EventFilter g_prevFilter = nullptr;
static void* g_prevData = nullptr;

static bool overView(SDL_WindowID id, float x, float y) {   // SDL mouse coordinates: points, top-left origin
    SDL_Window* sw = SDL_GetWindowFromID(id);
    for (FFWebView* v : g_views) {
        if (v->sdl != sw || v->wk.hidden) continue;
        NSView* sv = v->wk.superview;
        if (NSPointInRect(NSMakePoint(x, sv.isFlipped ? y : sv.bounds.size.height - y), v->wk.frame)) return true;
    }
    return false;
}

static bool SDLCALL inputFilter(void*, SDL_Event* e) {
    if (!g_views.empty() && [NSThread isMainThread]) {
        @autoreleasepool {
            switch (e->type) {
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (overView(e->button.windowID, e->button.x, e->button.y)) return false;
                if (focusedView()) dispatch_async(dispatch_get_main_queue(), ^{ if (FFWebView* f = focusedView()) releaseFocus(f); });
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (overView(e->motion.windowID, e->motion.x, e->motion.y)) return false;
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                if (overView(e->wheel.windowID, e->wheel.mouse_x, e->wheel.mouse_y)) return false;
                break;
            case SDL_EVENT_KEY_DOWN: case SDL_EVENT_TEXT_INPUT: case SDL_EVENT_TEXT_EDITING:
                if (focusedView()) return false;   // key-ups pass, so no key stays down in the game
                break;
            default:
                break;
            }
        }
    }
    return g_prevFilter ? g_prevFilter(g_prevData, e) : true;
}

// ---------------------------------------------------------------- delegate
@interface FFWebDelegate : NSObject <WKNavigationDelegate, WKUIDelegate, WKScriptMessageHandler> {
@public
    FFWebView* v;   // null once the view is destroyed (blocks may still hold the delegate)
}
@end

@implementation FFWKWebView
- (void)willOpenMenu:(NSMenu*)menu withEvent:(NSEvent*)event {
    if (!menus) [menu removeAllItems];
    [super willOpenMenu:menu withEvent:event];
}
@end

static bool userAction(WKNavigationAction* a) {
    return a.navigationType == WKNavigationTypeLinkActivated || a.navigationType == WKNavigationTypeFormSubmitted;
}

static NSAlert* sheet(NSString* text, NSArray<NSString*>* buttons) {
    NSAlert* al = [[NSAlert alloc] init];   // released by the caller's completion block
    al.messageText = text ?: @"";
    for (NSString* b in buttons) [al addButtonWithTitle:b];
    return al;
}

@implementation FFWebDelegate
- (void)webView:(WKWebView*)wk decidePolicyForNavigationAction:(WKNavigationAction*)a preferences:(WKWebpagePreferences*)prefs
    decisionHandler:(void (^)(WKNavigationActionPolicy, WKWebpagePreferences*))handler {
    if (!v || !a.targetFrame.isMainFrame) { handler(WKNavigationActionPolicyAllow, prefs); return; }   // frames; new windows
    prefs.allowsContentJavaScript = v->settings.script;
    uint64_t id = ++g_lastNav;
    v->pending[id] = [^(BOOL allow) { handler(allow ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel, prefs); } copy];
    emit(v, FFWEB_NAV_STARTING, cs(a.request.URL.absoluteString), id, userAction(a));
}
- (uint64_t)navId:(WKNavigation*)n {
    auto it = v->navs.find(n);
    if (it == v->navs.end()) return v->nav;
    uint64_t id = it->second;
    v->navs.erase(it);
    return id;
}
- (void)webView:(WKWebView*)wk didStartProvisionalNavigation:(WKNavigation*)n {
    if (v) v->navs[n] = v->nav;
}
- (void)webView:(WKWebView*)wk didFinishNavigation:(WKNavigation*)n {
    if (v) emit(v, FFWEB_NAV_COMPLETED, "", [self navId:n], 0);
}
- (void)failed:(WKNavigation*)n error:(NSError*)err {
    if (v) emit(v, FFWEB_NAV_COMPLETED, "", [self navId:n], [err.domain isEqual:NSURLErrorDomain] && err.code ? (int)err.code : -1);
}
- (void)webView:(WKWebView*)wk didFailProvisionalNavigation:(WKNavigation*)n withError:(NSError*)err { [self failed:n error:err]; }
- (void)webView:(WKWebView*)wk didFailNavigation:(WKNavigation*)n withError:(NSError*)err { [self failed:n error:err]; }
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)wk { [wk reload]; }

- (void)observeValueForKeyPath:(NSString*)key ofObject:(id)obj change:(NSDictionary*)change context:(void*)ctx {
    if (v) emit(v, FFWEB_TITLE_CHANGED, "", 0, 0);
}

- (WKWebView*)webView:(WKWebView*)wk createWebViewWithConfiguration:(WKWebViewConfiguration*)cfg
    forNavigationAction:(WKNavigationAction*)a windowFeatures:(WKWindowFeatures*)features {
    if (v) emit(v, FFWEB_NEW_WINDOW, cs(a.request.URL.absoluteString), 0, userAction(a));
    return nil;   // web_webview2.cpp decides: NewWindow, Handled, or the system browser
}

- (void)webView:(WKWebView*)wk runJavaScriptAlertPanelWithMessage:(NSString*)msg initiatedByFrame:(WKFrameInfo*)frame
    completionHandler:(void (^)(void))done {
    if (!v || !v->settings.scriptDialogs || !wk.window) { done(); return; }
    NSAlert* al = sheet(msg, @[ @"OK" ]);
    [al beginSheetModalForWindow:wk.window completionHandler:^(NSModalResponse) { done(); [al autorelease]; }];
}
- (void)webView:(WKWebView*)wk runJavaScriptConfirmPanelWithMessage:(NSString*)msg initiatedByFrame:(WKFrameInfo*)frame
    completionHandler:(void (^)(BOOL))done {
    if (!v || !v->settings.scriptDialogs || !wk.window) { done(NO); return; }
    NSAlert* al = sheet(msg, @[ @"OK", @"Cancel" ]);
    [al beginSheetModalForWindow:wk.window completionHandler:^(NSModalResponse r) { done(r == NSAlertFirstButtonReturn); [al autorelease]; }];
}
- (void)webView:(WKWebView*)wk runJavaScriptTextInputPanelWithPrompt:(NSString*)prompt defaultText:(NSString*)text
    initiatedByFrame:(WKFrameInfo*)frame completionHandler:(void (^)(NSString*))done {
    if (!v || !v->settings.scriptDialogs || !wk.window) { done(nil); return; }
    NSAlert* al = sheet(prompt, @[ @"OK", @"Cancel" ]);
    NSTextField* field = [[[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 280, 24)] autorelease];
    field.stringValue = text ?: @"";
    al.accessoryView = field;
    [al beginSheetModalForWindow:wk.window completionHandler:^(NSModalResponse r) {
        done(r == NSAlertFirstButtonReturn ? field.stringValue : nil);
        [al autorelease];
    }];
}

- (void)userContentController:(WKUserContentController*)ucc didReceiveScriptMessage:(WKScriptMessage*)m {
    if (!v || ![m.body isKindOfClass:[NSDictionary class]]) return;
    id json = ((NSDictionary*)m.body)[@"j"], str = ((NSDictionary*)m.body)[@"s"];
    if (![json isKindOfClass:[NSString class]]) return;   // postMessage(undefined)
    NSString* src = m.frameInfo.request.URL.absoluteString ?: v->wk.URL.absoluteString;
    emit(v, FFWEB_MESSAGE, cs(src), 0, 0, cs(json), [str isKindOfClass:[NSString class]] ? cs(str) : nullptr);
}
@end

// ---------------------------------------------------------------- web_backend.h
FFWebView* ff_webb_create(void* sdlWindow, void* owner) {
    @autoreleasepool {
        SDL_Window* sw = (SDL_Window*)sdlWindow;
        NSWindow* win = sw ? (NSWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(sw), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, NULL) : nil;
        NSView* parent = win.contentView;
        if (!parent) return nullptr;
        FFWebView* v = new FFWebView;
        v->sdl = sw;
        v->owner = owner;
        v->del = [[FFWebDelegate alloc] init];
        v->del->v = v;
        WKWebViewConfiguration* cfg = [[[WKWebViewConfiguration alloc] init] autorelease];
        cfg.websiteDataStore = [WKWebsiteDataStore defaultDataStore];
        cfg.preferences.javaScriptCanOpenWindowsAutomatically = YES;   // window.open() reaches NewWindowRequested
        [cfg.userContentController addScriptMessageHandler:v->del name:@"ffwebview2"];
        v->wk = [[FFWKWebView alloc] initWithFrame:NSZeroRect configuration:cfg];
        v->wk->menus = true;
        v->wk.navigationDelegate = v->del;
        v->wk.UIDelegate = v->del;
        v->wk.autoresizingMask = NSViewMinXMargin | NSViewWidthSizable | NSViewMaxXMargin | NSViewMinYMargin |
                                 NSViewHeightSizable | NSViewMaxYMargin;
        [v->wk addObserver:v->del forKeyPath:@"title" options:0 context:nullptr];
        ff_webb_user_scripts(v, nullptr, 0);   // installs the window.chrome.webview bridge
        [parent addSubview:v->wk];
        static bool filtering = false;
        if (!filtering) {   // once; chains to a filter installed before us
            filtering = true;
            SDL_GetEventFilter(&g_prevFilter, &g_prevData);
            SDL_SetEventFilter(inputFilter, nullptr);
        }
        g_views.push_back(v);
        return v;
    }
}

void ff_webb_destroy(FFWebView* v) {
    @autoreleasepool {
        g_views.erase(std::remove(g_views.begin(), g_views.end(), v), g_views.end());
        releaseFocus(v);
        v->del->v = nullptr;
        for (auto& p : v->pending) { p.second(NO); [p.second release]; }   // WebKit wants every decision answered
        FFWKWebView* wk = v->wk;
        [wk removeObserver:v->del forKeyPath:@"title"];
        [wk.configuration.userContentController removeScriptMessageHandlerForName:@"ffwebview2"];
        wk.navigationDelegate = nil;
        wk.UIDelegate = nil;
        [wk stopLoading];
        [wk removeFromSuperview];
        [wk release];
        [v->del release];
        delete v;
    }
}

void ff_webb_frame(FFWebView* v, int x, int y, int w, int h, int clientW, int clientH) {
    @autoreleasepool {
        NSView* sv = v->wk.superview;
        NSSize b = sv.bounds.size;
        double sx = clientW > 0 ? b.width / clientW : 1, sy = clientH > 0 ? b.height / clientH : 1;
        NSRect f = NSMakeRect(x * sx, y * sy, std::max(w, 0) * sx, std::max(h, 0) * sy);
        if (!sv.isFlipped) f.origin.y = b.height - f.origin.y - f.size.height;
        v->wk.frame = f;
        toFront(v);
    }
}

void ff_webb_visible(FFWebView* v, bool visible) {
    @autoreleasepool {
        v->wk.hidden = !visible;
        if (visible) toFront(v);
        else releaseFocus(v);
    }
}

void ff_webb_focus(FFWebView* v) { @autoreleasepool { [v->wk.window makeFirstResponder:v->wk]; } }
void ff_webb_zoom(FFWebView* v, double factor) { v->wk.pageZoom = factor; }

void ff_webb_settings(FFWebView* v, const FFWebSettings& s) {
    v->settings = s;   // script + dialogs: read per navigation / per dialog
    v->wk->menus = s.contextMenus;
    v->wk.allowsMagnification = s.zoomControl;
    if (@available(macOS 13.3, *)) v->wk.inspectable = s.devTools;
}

void ff_webb_navigate(FFWebView* v, const char* url) {
    @autoreleasepool {
        NSURL* u = [NSURL URLWithString:ns(url) ?: @""];
        if (u) [v->wk loadRequest:[NSURLRequest requestWithURL:u]];
    }
}

void ff_webb_html(FFWebView* v, const char* html) {
    @autoreleasepool { [v->wk loadHTMLString:ns(html) ?: @"" baseURL:nil]; }
}

void ff_webb_command(FFWebView* v, FFWebCommand c) {
    @autoreleasepool {
        switch (c) {
        case FFWEB_RELOAD: [v->wk reload]; break;
        case FFWEB_STOP: [v->wk stopLoading]; break;
        case FFWEB_BACK: [v->wk goBack]; break;
        case FFWEB_FORWARD: [v->wk goForward]; break;
        }
    }
}

bool ff_webb_can_go(FFWebView* v, bool forward) { return forward ? v->wk.canGoForward : v->wk.canGoBack; }

const char* ff_webb_url(FFWebView* v) {
    @autoreleasepool { v->url = v->wk.URL ? cs(v->wk.URL.absoluteString) : "about:blank"; }
    return v->url.c_str();
}

const char* ff_webb_title(FFWebView* v) {
    @autoreleasepool { v->title = cs(v->wk.title); }
    return v->title.c_str();
}

void ff_webb_eval(FFWebView* v, const char* js, uint64_t rid) {
    @autoreleasepool {
        FFWebDelegate* d = v->del;   // retained by the block; d->v is null once the view is gone
        [v->wk evaluateJavaScript:ns(js) ?: @"" completionHandler:^(id result, NSError*) {
            if (rid && d->v) emit(d->v, FFWEB_SCRIPT_RESULT, "", rid, 0, toJson(result).c_str());
        }];
    }
}

void ff_webb_user_scripts(FFWebView* v, const char* const* js, int n) {
    @autoreleasepool {
        WKUserContentController* ucc = v->wk.configuration.userContentController;
        [ucc removeAllUserScripts];
        [ucc addUserScript:[[[WKUserScript alloc] initWithSource:kBridge injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                               forMainFrameOnly:YES] autorelease]];
        for (int i = 0; i < n; i++)
            if (NSString* s = ns(js[i]))
                [ucc addUserScript:[[[WKUserScript alloc] initWithSource:s injectionTime:WKUserScriptInjectionTimeAtDocumentStart
                                                        forMainFrameOnly:NO] autorelease]];
    }
}

void ff_webb_post_message(FFWebView* v, const char* json) {
    @autoreleasepool {
        NSString* js = [NSString stringWithFormat:@"window.chrome&&chrome.webview&&chrome.webview.__ffDispatch&&chrome.webview.__ffDispatch(%@)",
                                                  ns(json) ?: @"null"];
        [v->wk evaluateJavaScript:js completionHandler:nil];
    }
}

void ff_webb_decide(FFWebView* v, uint64_t navId, bool allow) {
    auto it = v->pending.find(navId);
    if (it == v->pending.end()) return;
    void (^b)(BOOL) = it->second;
    v->pending.erase(it);
    if (allow) v->nav = navId;
    b(allow);
    [b release];
}
