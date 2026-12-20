// Declarations owned by the "d3dx" work package. Guard every struct/typedef so duplicates are harmless:
//   #ifndef FF_HAVE_FOO
//   #define FF_HAVE_FOO
//   typedef struct ... FOO;
//   #endif
#pragma once

// dxerr9.h (compat/dxerr9.h is only a forwarder to the prefix, so the mingw header is never seen).
// Implementation: compat/src/d3dx9_core.cpp. Release-build trace macros (the client builds with NDEBUG).
const char* WINAPI DXGetErrorString9A(HRESULT hr);
const char* WINAPI DXGetErrorDescription9A(HRESULT hr);
HRESULT WINAPI DXTraceA(const char* file, DWORD line, HRESULT hr, const char* msg, BOOL popup);
#define DXGetErrorString9 DXGetErrorString9A
#define DXGetErrorDescription9 DXGetErrorDescription9A
#define DXTrace DXTraceA
#define DXTRACE_MSG(str) (0)
#define DXTRACE_ERR(str, hr) (hr)
#define DXTRACE_ERR_NOMSGBOX(str, hr) (hr)
#define DXTRACE_ERR_MSGBOX(str, hr) (hr)

// Test hook (Mac only): FF_AUTOSHOT="5,15,30" saves the back buffer as PNG at those seconds after the first
// frame, into $FF_AUTOSHOT_DIR (default ./Capture) as autoshot_<sec>.png. Called right before Present.
void ff_autoshot(IDirect3DDevice9* dev);
// fx package (compat/src/d3dx9_effect.cpp): readable listing of an effect made by D3DXCreateEffect* - parameters with
// values, techniques, passes, states, shader constants. FF_FX_DUMP=1 prints it to stderr for every effect created.
struct ID3DXEffect;
std::string ff_d3dx_effect_dump(ID3DXEffect* fx);
