// Declarations owned by the "user" work package. Guard every struct/typedef so duplicates are harmless:
//   #ifndef FF_HAVE_FOO
//   #define FF_HAVE_FOO
//   typedef struct ... FOO;
//   #endif
// Implementations: compat/src/user_*.cpp (windows, message queue, input, cursor, clipboard, misc USER32).
#pragma once

// ---------------------------------------------------------------- more window messages / styles / notifications
#define WM_GETFONT 0x0031
#define WM_SETFONT 0x0030
#define WM_SYSDEADCHAR 0x0107
#define WM_UNICHAR 0x0109
#define WM_MOUSEHWHEEL 0x020E
#define WM_XBUTTONDBLCLK 0x020D
#define EN_CHANGE 0x0300
#define LB_ERR (-1)
#define STN_CLICKED 0
#define MK_XBUTTON1 0x0020
#define MK_XBUTTON2 0x0040
#define XBUTTON1 0x0001
#define XBUTTON2 0x0002
#define GET_KEYSTATE_WPARAM(w) (LOWORD(w))
#define GET_XBUTTON_WPARAM(w) (HIWORD(w))
#define WS_SIZEBOX WS_THICKFRAME
#define WS_TILEDWINDOW WS_OVERLAPPEDWINDOW
#define WS_EX_CLIENTEDGE 0x00000200
#define WS_EX_WINDOWEDGE 0x00000100
#define WS_EX_OVERLAPPEDWINDOW (WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE)
#define SWP_NOOWNERZORDER 0x0200
#define SWP_NOREPOSITION SWP_NOOWNERZORDER
#define SWP_NOSENDCHANGING 0x0400
#define SWP_ASYNCWINDOWPOS 0x4000
#define CS_NOCLOSE 0x0200
#define CS_GLOBALCLASS 0x4000
#define GCL_HCURSOR (-12)
#define GCLP_HCURSOR (-12)
#define SM_CXVSCROLL 2
#define SM_CYHSCROLL 3
#define SM_CYVSCROLL 20
#define SM_CXHSCROLL 21
#define SM_CXCURSOR 13
#define SM_CYCURSOR 14
#define SM_CMONITORS 80
#define SM_CXVIRTUALSCREEN 78
#define SM_CYVIRTUALSCREEN 79
#define SPI_SCREENSAVERRUNNING 0x0061
#define MAPVK_VK_TO_VSC 0
#define MAPVK_VSC_TO_VK 1
#define MAPVK_VK_TO_CHAR 2
#define MAPVK_VSC_TO_VK_EX 3
#define IDC_SIZENWSE ((const char*)32642)
#define IDC_SIZENESW ((const char*)32643)
#define IDC_SIZEWE ((const char*)32644)
#define IDC_SIZENS ((const char*)32645)
#define IDC_NO ((const char*)32648)
#define IDC_APPSTARTING ((const char*)32650)
#define IDC_HELP ((const char*)32651)
#define IDC_UPARROW ((const char*)32516)
#define IS_INTRESOURCE(r) ((((uintptr_t)(r)) >> 16) == 0)
#define IMAGE_BITMAP 0
#define IMAGE_ICON 1
#define IMAGE_CURSOR 2
#define LR_DEFAULTCOLOR 0x0000
#define LR_LOADFROMFILE 0x0010
#define LR_CREATEDIBSECTION 0x2000
#define LR_DEFAULTSIZE 0x0040
#define SE_ERR_FNF 2
#define SE_ERR_NOASSOC 31

// ---------------------------------------------------------------- display settings (fake fullscreen = SDL desktop fullscreen)
#define ENUM_CURRENT_SETTINGS ((DWORD)-1)
#define ENUM_REGISTRY_SETTINGS ((DWORD)-2)
#define CDS_UPDATEREGISTRY 0x00000001
#define CDS_TEST 0x00000002
#define CDS_FULLSCREEN 0x00000004
#define DISP_CHANGE_SUCCESSFUL 0
#define DISP_CHANGE_RESTART 1
#define DISP_CHANGE_FAILED (-1)
#define DISP_CHANGE_BADMODE (-2)
#define DM_BITSPERPEL 0x00040000
#define DM_PELSWIDTH 0x00080000
#define DM_PELSHEIGHT 0x00100000
#define DM_DISPLAYFLAGS 0x00200000
#define DM_DISPLAYFREQUENCY 0x00400000
LONG ChangeDisplaySettings(DEVMODE* mode, DWORD flags);
BOOL EnumDisplaySettings(const char* device, DWORD modeNum, DEVMODE* mode);
#define ChangeDisplaySettingsA ChangeDisplaySettings
#define EnumDisplaySettingsA EnumDisplaySettings

// ---------------------------------------------------------------- menus, accelerators, dialogs, properties (stubs: none exist on macOS)
HMENU LoadMenu(HINSTANCE inst, const char* name);
BOOL DestroyMenu(HMENU m);
BOOL DestroyAcceleratorTable(HACCEL a);
BOOL GetClassInfo(HINSTANCE inst, const char* cls, WNDCLASS* wc);
DWORD GetClassLong(HWND w, int index);
DWORD SetClassLong(HWND w, int index, LONG value);
BOOL SetProp(HWND w, const char* name, HANDLE data);
HANDLE GetProp(HWND w, const char* name);
HANDLE RemoveProp(HWND w, const char* name);
HWND CreateDialog(HINSTANCE inst, const char* tmpl, HWND parent, DLGPROC proc);
INT_PTR DialogBox(HINSTANCE inst, const char* tmpl, HWND parent, DLGPROC proc);
BOOL EndDialog(HWND dlg, INT_PTR result);
HWND GetDlgItem(HWND dlg, int id);
UINT GetDoubleClickTime();
LONG GetMessageTime();
DWORD GetMessagePos();
#define FindWindowA FindWindow
#define GetVersionExA GetVersionEx
#define LoadCursorA LoadCursor
#define LoadIconA LoadIcon
#define SetWindowTextA SetWindowText
#define GetWindowTextA GetWindowText
#define ShellExecuteA ShellExecute
#define CreateWindowA CreateWindow
#define CreateWindowExA CreateWindowEx
#define RegisterClassA RegisterClass
#define DefWindowProcA DefWindowProc
#define PostMessageA PostMessage
#define SendMessageA SendMessage
#define PeekMessageA PeekMessage
#define GetMessageA GetMessage
#define DispatchMessageA DispatchMessage

// ---------------------------------------------------------------- language ids (winnt.h; GetKeyboardLayout returns one)
#define MAKELANGID(p, s) ((((WORD)(s)) << 10) | (WORD)(p))
#define PRIMARYLANGID(lgid) ((WORD)(lgid) & 0x3ff)
#define SUBLANGID(lgid) ((WORD)(lgid) >> 10)
#define MAKELCID(lgid, srtid) ((DWORD)((((DWORD)((WORD)(srtid))) << 16) | ((DWORD)((WORD)(lgid)))))
#define SORT_DEFAULT 0x0
#define LANG_NEUTRAL 0x00
#define LANG_ARABIC 0x01
#define LANG_BULGARIAN 0x02
#define LANG_CHINESE 0x04
#define LANG_CZECH 0x05
#define LANG_GERMAN 0x07
#define LANG_GREEK 0x08
#define LANG_ENGLISH 0x09
#define LANG_SPANISH 0x0a
#define LANG_FRENCH 0x0c
#define LANG_HEBREW 0x0d
#define LANG_HUNGARIAN 0x0e
#define LANG_ITALIAN 0x10
#define LANG_JAPANESE 0x11
#define LANG_KOREAN 0x12
#define LANG_POLISH 0x15
#define LANG_PORTUGUESE 0x16
#define LANG_ROMANIAN 0x18
#define LANG_RUSSIAN 0x19
#define LANG_CROATIAN 0x1a
#define LANG_SLOVAK 0x1b
#define LANG_THAI 0x1e
#define LANG_TURKISH 0x1f
#define LANG_UKRAINIAN 0x22
#define LANG_BELARUSIAN 0x23
#define LANG_SLOVENIAN 0x24
#define LANG_ESTONIAN 0x25
#define LANG_LATVIAN 0x26
#define LANG_LITHUANIAN 0x27
#define LANG_VIETNAMESE 0x2a
#define LANG_MACEDONIAN 0x2f
#define SUBLANG_NEUTRAL 0x00
#define SUBLANG_DEFAULT 0x01
#define SUBLANG_ENGLISH_US 0x01
#define SUBLANG_CHINESE_TRADITIONAL 0x01
#define SUBLANG_CHINESE_SIMPLIFIED 0x02
#define SUBLANG_KOREAN 0x01

// ---------------------------------------------------------------- IME (ponytail: stubbed - no IME context; text arrives as WM_CHAR from SDL text input)
#define GCS_COMPREADSTR 0x0001
#define GCS_COMPATTR 0x0010
#define GCS_COMPSTR 0x0008
#define GCS_CURSORPOS 0x0080
#define GCS_RESULTSTR 0x0800
#define IGP_PROPERTY 0x00000004
#define IME_PROP_AT_CARET 0x00010000
#define IME_PROP_UNICODE 0x00080000
#define IME_CMODE_NATIVE 0x0001
#define IME_IN_COMPOSITION 1
#define IME_IN_CHOSECAND 2
#define IMN_CLOSESTATUSWINDOW 0x0001
#define IMN_OPENSTATUSWINDOW 0x0002
#define IMN_CHANGECANDIDATE 0x0003
#define IMN_CLOSECANDIDATE 0x0004
#define IMN_OPENCANDIDATE 0x0005
#define IMN_SETCONVERSIONMODE 0x0006
#define IMN_SETOPENSTATUS 0x0008
#define IMN_PRIVATE 0x000E
#define NI_OPENCANDIDATE 0x0010
#define NI_CLOSECANDIDATE 0x0011
#define NI_SELECTCANDIDATESTR 0x0012
#define NI_CHANGECANDIDATELIST 0x0013
#define NI_COMPOSITIONSTR 0x0015
#define NI_SETCANDIDATE_PAGESTART 0x0016
#define CPS_COMPLETE 0x0001
#define CPS_CONVERT 0x0002
#define CPS_REVERT 0x0003
#define CPS_CANCEL 0x0004
#define ISC_SHOWUICANDIDATEWINDOW 0x00000001
#define ISC_SHOWUICOMPOSITIONWINDOW 0x80000000
#define ISC_SHOWUIGUIDELINE 0x40000000
#define ISC_SHOWUIALLCANDIDATEWINDOW 0x0000000F
#define ISC_SHOWUIALL 0xC000000F
HIMC ImmGetContext(HWND w);
BOOL ImmReleaseContext(HWND w, HIMC imc);
HIMC ImmAssociateContext(HWND w, HIMC imc);
LONG ImmGetCompositionStringW(HIMC imc, DWORD index, void* buf, DWORD len);
LONG ImmGetCompositionStringA(HIMC imc, DWORD index, void* buf, DWORD len);
DWORD ImmGetCandidateListW(HIMC imc, DWORD index, CANDIDATELIST* list, DWORD len);
BOOL ImmNotifyIME(HIMC imc, DWORD action, DWORD index, DWORD value);
BOOL ImmSetOpenStatus(HIMC imc, BOOL open);
BOOL ImmGetOpenStatus(HIMC imc);
BOOL ImmGetConversionStatus(HIMC imc, DWORD* conversion, DWORD* sentence);
BOOL ImmSetConversionStatus(HIMC imc, DWORD conversion, DWORD sentence);
UINT ImmGetIMEFileNameA(HKL hkl, char* buf, UINT len);
BOOL ImmIsIME(HKL hkl);
DWORD ImmGetProperty(HKL hkl, DWORD index);
HWND ImmGetDefaultIMEWnd(HWND w);
BOOL ImmSetCompositionWindow(HIMC imc, COMPOSITIONFORM* form);
BOOL ImmSetCandidateWindow(HIMC imc, CANDIDATEFORM* form);
