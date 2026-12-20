// Declarations owned by the "user2" work package: the user32/gdi32/ole32 pieces Dragon Crusade's own code calls
// (see DC-KIT.md). Names, signatures and constants as in the Windows SDK. Structs/typedefs are guarded:
//   #ifndef FF_HAVE_FOO / #define FF_HAVE_FOO / ... / #endif
// Implementations: compat/src/user2_win.cpp (prefix) and compat/src/user2_mac.mm (Cocoa/CoreGraphics, no prefix).
// MFC's CWinThread / AfxBeginThread live in ff_afx.h. Test: tests/run_user2_test.sh.
#pragma once

#define ERROR_INVALID_WINDOW_HANDLE 1400
#define ERROR_INVALID_MONITOR_HANDLE 1461

// ---------------------------------------------------------------- message wait
// The port has one message queue, owned by the UI (main) thread. There the wait also returns
// WAIT_OBJECT_0 + nCount for input of dwWakeMask (new since the last Peek/GetMessage unless MWMO_INPUTAVAILABLE);
// handles are checked first, so the lowest signaled index wins. On any other thread it is a plain handle wait.
// Without MWMO_WAITALL the queue is polled at <= 10 ms granularity while waiting on handles.
#define QS_KEY 0x0001
#define QS_MOUSEMOVE 0x0002
#define QS_MOUSEBUTTON 0x0004
#define QS_POSTMESSAGE 0x0008
#define QS_TIMER 0x0010
#define QS_PAINT 0x0020
#define QS_SENDMESSAGE 0x0040
#define QS_HOTKEY 0x0080
#define QS_ALLPOSTMESSAGE 0x0100
#define QS_RAWINPUT 0x0400
#define QS_TOUCH 0x0800
#define QS_POINTER 0x1000
#define QS_MOUSE (QS_MOUSEMOVE | QS_MOUSEBUTTON)
#define QS_INPUT (QS_MOUSE | QS_KEY | QS_RAWINPUT | QS_TOUCH | QS_POINTER)
#define QS_ALLEVENTS (QS_INPUT | QS_POSTMESSAGE | QS_TIMER | QS_PAINT | QS_HOTKEY)
#define QS_ALLINPUT (QS_INPUT | QS_POSTMESSAGE | QS_TIMER | QS_PAINT | QS_HOTKEY | QS_SENDMESSAGE)
#define MWMO_WAITALL 0x0001
#define MWMO_ALERTABLE 0x0002
#define MWMO_INPUTAVAILABLE 0x0004
#define MAXIMUM_WAIT_OBJECTS 64
#define WAIT_ABANDONED_0 0x00000080
#define WAIT_IO_COMPLETION 0x000000C0
DWORD MsgWaitForMultipleObjects(DWORD nCount, const HANDLE* pHandles, BOOL fWaitAll, DWORD dwMilliseconds, DWORD dwWakeMask);
DWORD MsgWaitForMultipleObjectsEx(DWORD nCount, const HANDLE* pHandles, DWORD dwMilliseconds, DWORD dwWakeMask, DWORD dwFlags);

// ---------------------------------------------------------------- input / window ownership
// dwTime: GetTickCount() of the last keyboard or mouse event the port received (process start before any).
#ifndef FF_HAVE_LASTINPUTINFO
#define FF_HAVE_LASTINPUTINFO
typedef struct tagLASTINPUTINFO { UINT cbSize; DWORD dwTime; } LASTINPUTINFO, *PLASTINPUTINFO;
#endif
BOOL GetLastInputInfo(PLASTINPUTINFO plii);
// Port windows: the UI thread's id and this process' id. Anything else (e.g. GetDesktopWindow(), which
// GetForegroundWindow() returns while another application is in front): 0, *pid = 0.
DWORD GetWindowThreadProcessId(HWND hWnd, LPDWORD lpdwProcessId);
// The port's top-level windows only (other processes' windows are not visible to it).
BOOL EnumWindows(WNDENUMPROC lpEnumFunc, LPARAM lParam);
int GetWindowTextLengthA(HWND hWnd);
int GetWindowTextLengthW(HWND hWnd);
#define GetWindowTextLength GetWindowTextLengthA

// ---------------------------------------------------------------- monitors (HMONITOR = SDL_DisplayID, as DXVK's GetAdapterMonitor)
#define MONITOR_DEFAULTTONULL 0x00000000
#define MONITOR_DEFAULTTOPRIMARY 0x00000001
#define MONITOR_DEFAULTTONEAREST 0x00000002
#define MONITORINFOF_PRIMARY 0x00000001
#define CCHDEVICENAME 32
#ifndef FF_HAVE_MONITORINFO
#define FF_HAVE_MONITORINFO
typedef struct tagMONITORINFO { DWORD cbSize; RECT rcMonitor; RECT rcWork; DWORD dwFlags; } MONITORINFO, *LPMONITORINFO;
typedef struct tagMONITORINFOEXA : public tagMONITORINFO { CHAR szDevice[CCHDEVICENAME]; } MONITORINFOEXA, *LPMONITORINFOEXA;
typedef struct tagMONITORINFOEXW : public tagMONITORINFO { WCHAR szDevice[CCHDEVICENAME]; } MONITORINFOEXW, *LPMONITORINFOEXW;
typedef MONITORINFOEXA MONITORINFOEX;
typedef LPMONITORINFOEXA LPMONITORINFOEX;
typedef BOOL (*MONITORENUMPROC)(HMONITOR, HDC, LPRECT, LPARAM);
#endif
// Rectangles in GetWindowRect's coordinates (SDL points); the primary monitor follows the fake-fullscreen
// resolution like GetSystemMetrics(SM_CXSCREEN). szDevice is "\\.\DISPLAY<n>" in SDL's display order.
HMONITOR MonitorFromWindow(HWND hwnd, DWORD dwFlags);
HMONITOR MonitorFromPoint(POINT pt, DWORD dwFlags);
HMONITOR MonitorFromRect(LPCRECT lprc, DWORD dwFlags);
BOOL GetMonitorInfoA(HMONITOR hMonitor, LPMONITORINFO lpmi);
BOOL GetMonitorInfoW(HMONITOR hMonitor, LPMONITORINFO lpmi);
#define GetMonitorInfo GetMonitorInfoA
BOOL EnumDisplayMonitors(HDC hdc, LPCRECT lprcClip, MONITORENUMPROC lpfnEnum, LPARAM dwData);

// ---------------------------------------------------------------- display devices
// lpDevice NULL: one adapter per display, "\\.\DISPLAY<n>", DeviceString = the Apple GPU (e.g. "Apple M2 Pro"),
// DeviceID "PCI\VEN_106B&DEV_0000..." (Apple's PCI vendor id). lpDevice "\\.\DISPLAY<n>": its one monitor.
#define DISPLAY_DEVICE_ATTACHED_TO_DESKTOP 0x00000001
#define DISPLAY_DEVICE_MULTI_DRIVER 0x00000002
#define DISPLAY_DEVICE_PRIMARY_DEVICE 0x00000004
#define DISPLAY_DEVICE_MIRRORING_DRIVER 0x00000008
#define DISPLAY_DEVICE_VGA_COMPATIBLE 0x00000010
#define DISPLAY_DEVICE_REMOVABLE 0x00000020
#define DISPLAY_DEVICE_MODESPRUNED 0x08000000
#define DISPLAY_DEVICE_ACTIVE 0x00000001
#define DISPLAY_DEVICE_ATTACHED 0x00000002
#define EDD_GET_DEVICE_INTERFACE_NAME 0x00000001
#ifndef FF_HAVE_DISPLAY_DEVICE
#define FF_HAVE_DISPLAY_DEVICE
typedef struct _DISPLAY_DEVICEA {
    DWORD cb;
    CHAR DeviceName[32];
    CHAR DeviceString[128];
    DWORD StateFlags;
    CHAR DeviceID[128];
    CHAR DeviceKey[128];
} DISPLAY_DEVICEA, *PDISPLAY_DEVICEA, *LPDISPLAY_DEVICEA;
typedef struct _DISPLAY_DEVICEW {
    DWORD cb;
    WCHAR DeviceName[32];
    WCHAR DeviceString[128];
    DWORD StateFlags;
    WCHAR DeviceID[128];
    WCHAR DeviceKey[128];
} DISPLAY_DEVICEW, *PDISPLAY_DEVICEW, *LPDISPLAY_DEVICEW;
typedef DISPLAY_DEVICEA DISPLAY_DEVICE;
typedef PDISPLAY_DEVICEA PDISPLAY_DEVICE;
typedef LPDISPLAY_DEVICEA LPDISPLAY_DEVICE;
#endif
BOOL EnumDisplayDevicesA(LPCSTR lpDevice, DWORD iDevNum, PDISPLAY_DEVICEA lpDisplayDevice, DWORD dwFlags);
BOOL EnumDisplayDevicesW(LPCWSTR lpDevice, DWORD iDevNum, PDISPLAY_DEVICEW lpDisplayDevice, DWORD dwFlags);
#define EnumDisplayDevices EnumDisplayDevicesA

// ---------------------------------------------------------------- gamma ramp (WORD[3][256])
// The display under the main window, through CoreGraphics' transfer table; like Windows it affects the whole display.
// macOS restores the ColorSync settings when the process ends (also at exit()). FALSE where unsupported, or with
// FF_GAMMA=0 in the environment (the game then never touches the display).
BOOL GetDeviceGammaRamp(HDC hdc, LPVOID lpRamp);
BOOL SetDeviceGammaRamp(HDC hdc, LPVOID lpRamp);

// ---------------------------------------------------------------- layered windows, flashing
#define ULW_COLORKEY 0x00000001
#define ULW_ALPHA 0x00000002
#define ULW_OPAQUE 0x00000004
#define ULW_EX_NORESIZE 0x00000008
#ifndef FF_HAVE_BLENDFUNCTION
#define FF_HAVE_BLENDFUNCTION
typedef struct _BLENDFUNCTION { BYTE BlendOp, BlendFlags, SourceConstantAlpha, AlphaFormat; } BLENDFUNCTION, *PBLENDFUNCTION;
#endif
// ponytail: the content is not drawn - a WS_EX_LAYERED window stays off screen in the port (on Windows it is invisible
// until its first UpdateLayeredWindow). pptDst/psize are applied; TRUE for a layered port window.
BOOL UpdateLayeredWindow(HWND hWnd, HDC hdcDst, POINT* pptDst, SIZE* psize, HDC hdcSrc, POINT* pptSrc, COLORREF crKey,
                         BLENDFUNCTION* pblend, DWORD dwFlags);
#define FLASHW_STOP 0
#define FLASHW_CAPTION 0x00000001
#define FLASHW_TRAY 0x00000002
#define FLASHW_ALL (FLASHW_CAPTION | FLASHW_TRAY)
#define FLASHW_TIMER 0x00000004
#define FLASHW_TIMERNOFG 0x0000000C
#ifndef FF_HAVE_FLASHWINFO
#define FF_HAVE_FLASHWINFO
typedef struct { UINT cbSize; HWND hwnd; DWORD dwFlags; UINT uCount; DWORD dwTimeout; } FLASHWINFO, *PFLASHWINFO;
#endif
// The Dock icon stands in for the taskbar button: FLASHW_TRAY bounces it once ([NSApp requestUserAttention:]),
// with FLASHW_TIMER / FLASHW_TIMERNOFG until the game is activated; FLASHW_STOP cancels. The caption is not flashed.
BOOL FlashWindowEx(PFLASHWINFO pfwi);
BOOL FlashWindow(HWND hWnd, BOOL bInvert);

// ---------------------------------------------------------------- OLE
// Per-thread count: S_OK on a thread's first call, S_FALSE after that; each call needs an OleUninitialize.
HRESULT OleInitialize(LPVOID pvReserved);
void OleUninitialize(void);
