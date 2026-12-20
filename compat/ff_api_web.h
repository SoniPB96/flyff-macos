// WebView2 (Microsoft Edge embedded browser) on WKWebView. Implementation: compat/src/web_webview2.{cpp,mm}.
// The interfaces come from Microsoft's own WebView2.h (deps/fetch_webview2.sh -> deps/webview2/); this header
// supplies the MIDL/COM pieces it expects from the Windows SDK and then includes it. Reached through the
// forwarder compat/WebView2.h, i.e. `#include <WebView2.h>` / `"WebView2.h"` in game code.
// Owner: package `web`. Do not use `long` in here (see README).
#pragma once
#include "ff_prefix.h"
#ifndef FF_API_WEB_H
#define FF_API_WEB_H

// ---- MIDL / RPC / COM decorations (rpc.h, rpcndr.h, oaidl.h resolve to DXVK's empty stubs)
#ifndef __RPCNDR_H_VERSION__
#define __RPCNDR_H_VERSION__ 500
#endif
#ifndef EXTERN_C
#define EXTERN_C extern "C"
#endif
// DXVK defines MIDL_INTERFACE(x) as plain `struct`; keep the uuid so __uuidof(ICoreWebView2...) works.
#undef MIDL_INTERFACE
#define MIDL_INTERFACE(x) struct __declspec(uuid(x)) __declspec(novtable)
#ifndef DECLSPEC_UUID
#define DECLSPEC_UUID(x) __declspec(uuid(x))
#endif
#ifndef DECLSPEC_NOVTABLE
#define DECLSPEC_NOVTABLE __declspec(novtable)
#endif
#ifndef DECLSPEC_SELECTANY
#define DECLSPEC_SELECTANY __declspec(selectany)
#endif
#define _COM_Outptr_
#define _COM_Outptr_opt_
#define __RPC__in
#define __RPC__in_opt
#define __RPC__out
#define __RPC__inout
#define __RPC__deref_out
#define __RPC__deref_out_opt
#define __RPC_FAR
#define __RPC_USER
#define __RPC_STUB
#ifndef FF_HAVE_RPC_STUB_TYPES
#define FF_HAVE_RPC_STUB_TYPES
struct IRpcStubBuffer;      // named by a few MIDL proxy/stub prototypes only
struct IRpcChannelBuffer;
typedef struct _RPC_MESSAGE* PRPC_MESSAGE;
#endif

// __uuidof(T) in the port is DXVK's __uuidof_helper<T>(), specialised per type by DECLARE_UUIDOF_HELPER.
// Fallback for every other type: clang's own __uuidof, i.e. the uuid given by MIDL_INTERFACE("...") /
// __declspec(uuid(...)) (works with -fms-extensions on macOS too). Clang wants a complete `struct _GUID` with
// GUID's layout to evaluate it at compile time.
#ifndef FF_HAVE_UUIDOF_DECLSPEC_FALLBACK
#define FF_HAVE_UUIDOF_DECLSPEC_FALLBACK
struct _GUID { uint32_t Data1; uint16_t Data2; uint16_t Data3; uint8_t Data4[8]; };
#pragma push_macro("__uuidof")
#undef __uuidof
template <typename T> constexpr GUID __uuidof_helper() { return __builtin_bit_cast(GUID, __uuidof(T)); }
#pragma pop_macro("__uuidof")
#endif

// ---- EventToken.h
#ifndef FF_HAVE_EVENTREGISTRATIONTOKEN
#define FF_HAVE_EVENTREGISTRATIONTOKEN
typedef struct EventRegistrationToken { int64_t value; } EventRegistrationToken;
#endif

// ---- objidl.h: WebView2.h names only IStream (forward-declared in ff_win32_api.h) and IDataObject.
struct IDataObject;

// ---- ole32 task memory (strings returned by WebView2 getters are freed with CoTaskMemFree)
LPVOID CoTaskMemAlloc(SIZE_T cb);
void CoTaskMemFree(LPVOID pv);

#ifndef ERROR_INVALID_STATE
#define ERROR_INVALID_STATE 5023
#endif

#include "../deps/webview2/WebView2.h"   // run deps/fetch_webview2.sh if this is missing

#endif // FF_API_WEB_H
