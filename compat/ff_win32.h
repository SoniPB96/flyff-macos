// Win32 surface used by the FlyFF client, declared for macOS. Implementations: compat/src/.
// Included only through ff_prefix.h (after `#define long int`); do not use `long` in here.
#pragma once

// ---------------------------------------------------------------- keywords / decorations
#define CALLBACK
#define APIENTRY
#define PASCAL
#define WINAPIV
#define CDECL
#define FAR
#define NEAR
#define far
#define near
#define IN
#define OUT
#define OPTIONAL
#define UNALIGNED
#define AFXAPI
#define AFX_CDECL
#define AFX_INLINE inline
#define _MBCS 1
#ifndef __APPLE__
#error ff_win32.h is the macOS port layer
#endif

// sys/types.h declares u_long as a real (64-bit) long; the wire format wants Windows' 32 bit.
#define u_long unsigned int

// ---------------------------------------------------------------- scalar types (rest: DXVK windows_base.h)
typedef unsigned char BOOLEAN;
typedef BYTE *LPBYTE, *PBYTE;
typedef WORD *LPWORD, *PWORD;
typedef int *LPINT, *PINT;
typedef BOOL *LPBOOL, *PBOOL;
typedef DWORD *PDWORD;
typedef LONG *PLONG;
typedef UINT *PUINT, *LPUINT;
typedef ULONG *PULONG;
typedef SHORT *PSHORT;
typedef USHORT *PUSHORT;
typedef FLOAT *PFLOAT;
typedef double DOUBLE;
typedef char TCHAR, _TCHAR, CCHAR;
typedef unsigned char _TUCHAR;
typedef char *PSTR, *LPTSTR, *PTSTR, *PCHAR, *LPCH, *PCH, *NPSTR;
typedef const char *LPCTSTR, *PCTSTR, *LPCCH;
typedef WCHAR *PWCHAR, *LPWCH;
typedef const WCHAR *PCWSTR, *LPCWCH;
typedef WCHAR OLECHAR;
typedef OLECHAR *BSTR, *LPOLESTR;
typedef const OLECHAR *LPCOLESTR;
typedef LONG_PTR LPARAM, LRESULT;
typedef UINT_PTR WPARAM;
typedef ULONG_PTR DWORD_PTR, *PDWORD_PTR;
typedef WORD ATOM, LANGID;
typedef DWORD LCID, LCTYPE;
typedef uint64_t DWORDLONG, DWORD64, ULONG64;
typedef int64_t LONG64;
typedef int32_t LONG32, INT32;
typedef uint32_t ULONG32, DWORD32;
typedef int16_t INT16;
typedef LONG SCODE;
typedef int HFILE;
typedef HANDLE HGLOBAL, HLOCAL, HICON, HCURSOR, HBRUSH, HPEN, HFONT, HBITMAP, HGDIOBJ, HMENU, HACCEL, HRGN,
    HPALETTE, HIMC, HKL, HHOOK, HRSRC, HDWP, HDROP, HIMCC, HMMIO, HWAVEOUT, HINTERNET;
typedef HKEY *PHKEY;
typedef void *LPUNKNOWN_VOID;
typedef IUnknown *LPUNKNOWN;

typedef union _ULARGE_INTEGER {
    struct { DWORD LowPart; DWORD HighPart; };
    struct { DWORD LowPart; DWORD HighPart; } u;
    ULONGLONG QuadPart;
} ULARGE_INTEGER, *PULARGE_INTEGER;
typedef LARGE_INTEGER *PLARGE_INTEGER;

// ---------------------------------------------------------------- helper macros
#define LOWORD(l) ((WORD)(((DWORD_PTR)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((DWORD_PTR)(l)) >> 16) & 0xffff))
#define LOBYTE(w) ((BYTE)(((DWORD_PTR)(w)) & 0xff))
#define HIBYTE(w) ((BYTE)((((DWORD_PTR)(w)) >> 8) & 0xff))
#define MAKEWORD(a, b) ((WORD)(((BYTE)(((DWORD_PTR)(a)) & 0xff)) | ((WORD)((BYTE)(((DWORD_PTR)(b)) & 0xff))) << 8))
#define MAKELONG(a, b) ((LONG)(((WORD)(((DWORD_PTR)(a)) & 0xffff)) | ((DWORD)((WORD)(((DWORD_PTR)(b)) & 0xffff))) << 16))
#define MAKEWPARAM(l, h) ((WPARAM)(DWORD)MAKELONG(l, h))
#define MAKELPARAM(l, h) ((LPARAM)(DWORD)MAKELONG(l, h))
#define MAKELRESULT(l, h) ((LRESULT)(DWORD)MAKELONG(l, h))
#define GET_X_LPARAM(lp) ((int)(short)LOWORD(lp))
#define GET_Y_LPARAM(lp) ((int)(short)HIWORD(lp))
#define GetRValue(rgb) (LOBYTE(rgb))
#define GetGValue(rgb) (LOBYTE(((WORD)(rgb)) >> 8))
#define GetBValue(rgb) (LOBYTE((rgb) >> 16))
#define TEXT(x) x
#define _T(x) x
#define _TEXT(x) x
#define __T(x) x
#define NOERROR 0
#define ERROR_SUCCESS 0
#define NO_ERROR 0
#define UNREFERENCED_PARAMETER(P) (void)(P)
#define CopyMemory(d, s, n) memcpy((d), (s), (n))
#define MoveMemory(d, s, n) memmove((d), (s), (n))
#define FillMemory(d, n, v) memset((d), (v), (n))
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#define MAX_COMPUTERNAME_LENGTH 15
#define _MAX_PATH 260
#define _MAX_DRIVE 3
#define _MAX_DIR 256
#define _MAX_FNAME 256
#define _MAX_EXT 256
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#define __max(a, b) (((a) > (b)) ? (a) : (b))
#define __min(a, b) (((a) < (b)) ? (a) : (b))

// ---------------------------------------------------------------- structures
typedef struct _FILETIME { DWORD dwLowDateTime; DWORD dwHighDateTime; } FILETIME, *PFILETIME, *LPFILETIME;
typedef struct _SYSTEMTIME {
    WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
} SYSTEMTIME, *PSYSTEMTIME, *LPSYSTEMTIME;
typedef struct tagPOINTS { SHORT x; SHORT y; } POINTS;
typedef const RECT *LPCRECT;
typedef struct tagMSG { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; } MSG, *PMSG, *LPMSG;
typedef struct _MEMORYSTATUS {
    DWORD dwLength, dwMemoryLoad;
    SIZE_T dwTotalPhys, dwAvailPhys, dwTotalPageFile, dwAvailPageFile, dwTotalVirtual, dwAvailVirtual;
} MEMORYSTATUS, *LPMEMORYSTATUS;
typedef struct _OVERLAPPED {
    ULONG_PTR Internal, InternalHigh;
    DWORD Offset, OffsetHigh;
    HANDLE hEvent;
} OVERLAPPED, *LPOVERLAPPED;
typedef struct _RTL_CRITICAL_SECTION { pthread_mutex_t m; } CRITICAL_SECTION, *LPCRITICAL_SECTION;
typedef struct _WIN32_FIND_DATAA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    CHAR cFileName[MAX_PATH];
    CHAR cAlternateFileName[14];
} WIN32_FIND_DATA, WIN32_FIND_DATAA, *LPWIN32_FIND_DATA;

typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef DWORD (*LPTHREAD_START_ROUTINE)(LPVOID);
typedef LPTHREAD_START_ROUTINE PTHREAD_START_ROUTINE;
typedef SECURITY_ATTRIBUTES *LPSECURITY_ATTRIBUTES, *PSECURITY_ATTRIBUTES;

#include "ff_win32_api.h"
#include "ff_afx.h"
#include <d3dx9.h>     // mingw-w64 declarations shipped with DXVK; implementations in compat/src/d3dx9_*.cpp
typedef D3DXMATRIX D3DXMATRIXA16;
// per-work-package additions (each file has one owner)
#include "ff_api_kernel.h"
#include "ff_api_d3dx.h"
#include "ff_api_user.h"
#include "ff_api_gdi.h"
#include "ff_api_net.h"
#include "ff_api_sound.h"
#include "ff_api_misc.h"
#include "ff_api_sys.h"
#include "ff_api_img.h"
#include "ff_api_mss.h"
#include "ff_api_kext.h"
#include "ff_api_msvc.h"
#include "ff_api_user2.h"
