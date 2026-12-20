// Native side of the WebView2 layer (compat/src/web_webview2.cpp): one web view per ICoreWebView2.
// Real backend: web_webview2.mm (WKWebView). tests/web_test.cpp links a mock instead.
// Included with and without the game prefix: plain C++ types only, no `long`. Main thread only; strings UTF-8.
#pragma once
#include <stdint.h>

struct FFWebView;   // backend object

enum FFWebEventKind {
    FFWEB_NAV_STARTING,   // url, id = navigation id (answer with ff_webb_decide), code = user initiated
    FFWEB_NAV_COMPLETED,  // id = navigation id, code = 0 on success, else the NSURLError code (-1 = unknown error)
    FFWEB_TITLE_CHANGED,
    FFWEB_MESSAGE,        // url = source document, text = message as JSON, text2 = the message if it is a string
    FFWEB_NEW_WINDOW,     // url, code = user initiated (the backend opens nothing itself)
    FFWEB_SCRIPT_RESULT,  // id = ff_webb_eval id, text = result as JSON
};
struct FFWebEvent {
    FFWebEventKind kind;
    const char* url;
    const char* text;
    const char* text2;
    uint64_t id;
    int code;
};
// Implemented by web_webview2.cpp; the backend calls it for the view created with `owner`.
// Handlers run later, from the game's message loop (never inside this call).
void ff_web_event(void* owner, const FFWebEvent& e);

struct FFWebSettings { bool script, scriptDialogs, devTools, contextMenus, zoomControl; };
enum FFWebCommand { FFWEB_RELOAD, FFWEB_STOP, FFWEB_BACK, FFWEB_FORWARD };

FFWebView* ff_webb_create(void* sdlWindow, void* owner);          // added visible, zero size; null on failure
void ff_webb_destroy(FFWebView* v);                                 // pending navigations are cancelled, no more events
// Frame in client pixels of the top-level window whose logical client size is clientW x clientH.
void ff_webb_frame(FFWebView* v, int x, int y, int w, int h, int clientW, int clientH);
void ff_webb_visible(FFWebView* v, bool visible);
void ff_webb_focus(FFWebView* v);
void ff_webb_zoom(FFWebView* v, double factor);
void ff_webb_settings(FFWebView* v, const FFWebSettings& s);
void ff_webb_navigate(FFWebView* v, const char* url);
void ff_webb_html(FFWebView* v, const char* html);
void ff_webb_command(FFWebView* v, FFWebCommand c);
bool ff_webb_can_go(FFWebView* v, bool forward);
const char* ff_webb_url(FFWebView* v);                              // valid until the next call; "about:blank" if none
const char* ff_webb_title(FFWebView* v);
void ff_webb_eval(FFWebView* v, const char* js, uint64_t id);       // id 0: no FFWEB_SCRIPT_RESULT
void ff_webb_user_scripts(FFWebView* v, const char* const* js, int n);  // run at document start from the next page on
void ff_webb_post_message(FFWebView* v, const char* json);         // -> window.chrome.webview 'message' event
void ff_webb_decide(FFWebView* v, uint64_t navId, bool allow);
