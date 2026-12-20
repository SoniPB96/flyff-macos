// Declarations owned by the "sys" work package (DC kit): built-in DLL table, XInput, shlwapi Path*,
// shell32 subset, CoTaskMem, registry writes, file security, UxTheme, OLEACC. Names, signatures,
// constants and struct layouts follow the Windows SDK. Guard every struct/typedef:
//   #ifndef FF_HAVE_FOO / #define FF_HAVE_FOO / ... / #endif
// Forwarders: xinput.h, shlwapi.h, shellapi.h, uxtheme.h, vssym32.h, vsstyle.h, oleacc.h (and shlobj.h).
// Implementations: compat/src/sys_win32.cpp, sys_xinput.cpp; the module lookup in kernel_fs.cpp; the
// registry in misc_win32.cpp. Test: tests/run_sys_test.sh.
#pragma once

// ================================================================= DLLs: built-in module table
// LoadLibrary/GetModuleHandle know only the modules the port implements itself (table: sys_win32.cpp):
// xinput1_4, xinput1_3, xinput9_1_0, WebView2Loader, discord_game_sdk - case-insensitive, with or
// without a path and ".dll". Any other DLL fails with ERROR_MOD_NOT_FOUND. FreeLibrary on them is a
// no-op returning TRUE. GetProcAddress resolves names (case-sensitive) from the table; ordinals fail.
struct FF_BUILTIN_EXPORT { const char* name; void* proc; };                  // list ends with {NULL, NULL}
struct FF_BUILTIN_MODULE { const char* name; const FF_BUILTIN_EXPORT* exports; }; // name: lower case, no ".dll"
const FF_BUILTIN_MODULE* ff_builtin_modules(); // list ends with {NULL, NULL}; weak empty default in kernel_fs.cpp
#ifndef FF_HAVE_FARPROC
#define FF_HAVE_FARPROC
typedef void* FARPROC; // GetProcAddress returns void* in this port (ff_win32_api.h): cast to the function type
#endif
#define DONT_RESOLVE_DLL_REFERENCES 0x00000001
#define LOAD_LIBRARY_AS_DATAFILE 0x00000002
#define LOAD_WITH_ALTERED_SEARCH_PATH 0x00000008
#define LOAD_IGNORE_CODE_AUTHZ_LEVEL 0x00000010
#define LOAD_LIBRARY_AS_IMAGE_RESOURCE 0x00000020
#define LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE 0x00000040
#define LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR 0x00000100
#define LOAD_LIBRARY_SEARCH_APPLICATION_DIR 0x00000200
#define LOAD_LIBRARY_SEARCH_USER_DIRS 0x00000400
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x00000800
#define LOAD_LIBRARY_SEARCH_DEFAULT_DIRS 0x00001000
#ifndef ERROR_PROC_NOT_FOUND
#define ERROR_PROC_NOT_FOUND 127
#endif
HMODULE LoadLibraryW(LPCWSTR name);
HMODULE LoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags); // flags ignored
HMODULE LoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags);
HMODULE GetModuleHandleW(LPCWSTR name);
#define LoadLibraryEx LoadLibraryExA

// ================================================================= XInput (xinput.h) over SDL3 gamepads
// User slots 0-3: a pad keeps its slot until it disconnects, a new pad takes the lowest free slot.
// SDL south/east/west/north = A/B/X/Y; stick Y is flipped to XInput's "up is positive"; triggers 0-255.
// Rumble: left motor = SDL low frequency, right = high frequency.
#define XINPUT_DEVTYPE_GAMEPAD 0x01
#define XINPUT_DEVSUBTYPE_GAMEPAD 0x01
#define XINPUT_DEVSUBTYPE_UNKNOWN 0x00
#define XINPUT_DEVSUBTYPE_WHEEL 0x02
#define XINPUT_DEVSUBTYPE_ARCADE_STICK 0x03
#define XINPUT_DEVSUBTYPE_FLIGHT_STICK 0x04
#define XINPUT_DEVSUBTYPE_DANCE_PAD 0x05
#define XINPUT_DEVSUBTYPE_GUITAR 0x06
#define XINPUT_DEVSUBTYPE_GUITAR_ALTERNATE 0x07
#define XINPUT_DEVSUBTYPE_DRUM_KIT 0x08
#define XINPUT_DEVSUBTYPE_GUITAR_BASS 0x0B
#define XINPUT_DEVSUBTYPE_ARCADE_PAD 0x13
#define XINPUT_CAPS_FFB_SUPPORTED 0x0001
#define XINPUT_CAPS_WIRELESS 0x0002
#define XINPUT_CAPS_VOICE_SUPPORTED 0x0004
#define XINPUT_CAPS_PMD_SUPPORTED 0x0008
#define XINPUT_CAPS_NO_NAVIGATION 0x0010
#define XINPUT_GAMEPAD_DPAD_UP 0x0001
#define XINPUT_GAMEPAD_DPAD_DOWN 0x0002
#define XINPUT_GAMEPAD_DPAD_LEFT 0x0004
#define XINPUT_GAMEPAD_DPAD_RIGHT 0x0008
#define XINPUT_GAMEPAD_START 0x0010
#define XINPUT_GAMEPAD_BACK 0x0020
#define XINPUT_GAMEPAD_LEFT_THUMB 0x0040
#define XINPUT_GAMEPAD_RIGHT_THUMB 0x0080
#define XINPUT_GAMEPAD_LEFT_SHOULDER 0x0100
#define XINPUT_GAMEPAD_RIGHT_SHOULDER 0x0200
#define XINPUT_GAMEPAD_A 0x1000
#define XINPUT_GAMEPAD_B 0x2000
#define XINPUT_GAMEPAD_X 0x4000
#define XINPUT_GAMEPAD_Y 0x8000
#define XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE 7849
#define XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE 8689
#define XINPUT_GAMEPAD_TRIGGER_THRESHOLD 30
#define XINPUT_FLAG_GAMEPAD 0x00000001
#define BATTERY_DEVTYPE_GAMEPAD 0x00
#define BATTERY_DEVTYPE_HEADSET 0x01
#define BATTERY_TYPE_DISCONNECTED 0x00
#define BATTERY_TYPE_WIRED 0x01
#define BATTERY_TYPE_ALKALINE 0x02
#define BATTERY_TYPE_NIMH 0x03
#define BATTERY_TYPE_UNKNOWN 0xFF
#define BATTERY_LEVEL_EMPTY 0x00
#define BATTERY_LEVEL_LOW 0x01
#define BATTERY_LEVEL_MEDIUM 0x02
#define BATTERY_LEVEL_FULL 0x03
#define XUSER_MAX_COUNT 4
#define XUSER_INDEX_ANY 0x000000FF
#ifndef ERROR_BAD_ARGUMENTS
#define ERROR_BAD_ARGUMENTS 160
#endif
#ifndef ERROR_DEVICE_NOT_CONNECTED
#define ERROR_DEVICE_NOT_CONNECTED 1167
#endif
#ifndef FF_HAVE_XINPUT_GAMEPAD
#define FF_HAVE_XINPUT_GAMEPAD
typedef struct _XINPUT_GAMEPAD {
    WORD wButtons;
    BYTE bLeftTrigger;
    BYTE bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
} XINPUT_GAMEPAD, *PXINPUT_GAMEPAD;
typedef struct _XINPUT_STATE { DWORD dwPacketNumber; XINPUT_GAMEPAD Gamepad; } XINPUT_STATE, *PXINPUT_STATE;
typedef struct _XINPUT_VIBRATION { WORD wLeftMotorSpeed; WORD wRightMotorSpeed; } XINPUT_VIBRATION, *PXINPUT_VIBRATION;
typedef struct _XINPUT_CAPABILITIES {
    BYTE Type;
    BYTE SubType;
    WORD Flags;
    XINPUT_GAMEPAD Gamepad;
    XINPUT_VIBRATION Vibration;
} XINPUT_CAPABILITIES, *PXINPUT_CAPABILITIES;
typedef struct _XINPUT_BATTERY_INFORMATION { BYTE BatteryType; BYTE BatteryLevel; } XINPUT_BATTERY_INFORMATION, *PXINPUT_BATTERY_INFORMATION;
#endif
extern "C" {
DWORD WINAPI XInputGetState(DWORD dwUserIndex, XINPUT_STATE* pState);
DWORD WINAPI XInputSetState(DWORD dwUserIndex, XINPUT_VIBRATION* pVibration);
DWORD WINAPI XInputGetCapabilities(DWORD dwUserIndex, DWORD dwFlags, XINPUT_CAPABILITIES* pCapabilities);
void WINAPI XInputEnable(BOOL enable); // FALSE: neutral state reported, motors stopped; TRUE resends the last vibration
DWORD WINAPI XInputGetBatteryInformation(DWORD dwUserIndex, BYTE devType, XINPUT_BATTERY_INFORMATION* pBatteryInformation);
}

// ================================================================= shlwapi: Path* and StrFormatKBSize
// Pure string functions. '\' and '/' both separate components; the A versions are DBCS-aware for the
// FF_CODEPAGE code page.
LPSTR PathFindExtensionA(LPCSTR path);   // "." of the extension, or the terminating NUL
LPWSTR PathFindExtensionW(LPCWSTR path);
LPSTR PathFindFileNameA(LPCSTR path);
LPWSTR PathFindFileNameW(LPCWSTR path);
BOOL PathIsUNCA(LPCSTR path);
BOOL PathIsUNCW(LPCWSTR path);
void PathRemoveExtensionA(LPSTR path);
void PathRemoveExtensionW(LPWSTR path);
BOOL PathRemoveFileSpecA(LPSTR path);
BOOL PathRemoveFileSpecW(LPWSTR path);
BOOL PathStripToRootA(LPSTR path);
BOOL PathStripToRootW(LPWSTR path);
LPSTR StrFormatKBSizeA(LONGLONG qdw, LPSTR buf, UINT cchBuf);   // "1,024 KB" (rounded up; NULL if buf is too small)
LPWSTR StrFormatKBSizeW(LONGLONG qdw, LPWSTR buf, UINT cchBuf);
#define PathFindExtension PathFindExtensionA
#define PathFindFileName PathFindFileNameA
#define PathIsUNC PathIsUNCA
#define PathRemoveExtension PathRemoveExtensionA
#define PathRemoveFileSpec PathRemoveFileSpecA
#define PathStripToRoot PathStripToRootA
#define StrFormatKBSize StrFormatKBSizeA

// ================================================================= COM task memory (objbase.h)
LPVOID CoTaskMemAlloc(SIZE_T cb);
LPVOID CoTaskMemRealloc(LPVOID pv, SIZE_T cb);
void CoTaskMemFree(LPVOID pv);

// ================================================================= shell32 (shellapi.h, shlobj.h)
// ShellExecuteExA / ShellExecuteW go through ShellExecute (user_misc.cpp: URLs and files open with the
// default macOS application). Folders map to macOS ones and come back in Windows form ("\Users\me\...",
// no drive) like every path the layer returns: DESKTOP(DIRECTORY) ~/Desktop, PERSONAL ~/Documents,
// MYMUSIC ~/Music, MYVIDEO ~/Movies, MYPICTURES ~/Pictures, APPDATA and LOCAL_APPDATA
// ~/Library/Application Support, INTERNET_CACHE ~/Library/Caches, FONTS ~/Library/Fonts, PROFILE ~,
// COMMON_APPDATA and COMMON_DOCUMENTS /Users/Shared, PROGRAM_FILES(X86) /Applications; others E_INVALIDARG.
#define SEE_MASK_DEFAULT 0x00000000
#define SEE_MASK_CLASSNAME 0x00000001
#define SEE_MASK_CLASSKEY 0x00000003
#define SEE_MASK_IDLIST 0x00000004
#define SEE_MASK_INVOKEIDLIST 0x0000000c
#define SEE_MASK_ICON 0x00000010
#define SEE_MASK_HOTKEY 0x00000020
#define SEE_MASK_NOCLOSEPROCESS 0x00000040
#define SEE_MASK_CONNECTNETDRV 0x00000080
#define SEE_MASK_NOASYNC 0x00000100
#define SEE_MASK_FLAG_DDEWAIT SEE_MASK_NOASYNC
#define SEE_MASK_DOENVSUBST 0x00000200
#define SEE_MASK_FLAG_NO_UI 0x00000400
#define SEE_MASK_UNICODE 0x00004000
#define SEE_MASK_NO_CONSOLE 0x00008000
#define SEE_MASK_ASYNCOK 0x00100000
#define SEE_MASK_HMONITOR 0x00200000
#define SEE_MASK_NOZONECHECKS 0x00800000
#define SEE_MASK_NOQUERYCLASSSTORE 0x01000000
#define SEE_MASK_WAITFORINPUTIDLE 0x02000000
#define SEE_MASK_FLAG_LOG_USAGE 0x04000000
#define SE_ERR_ACCESSDENIED 5
#define SE_ERR_OOM 8
#define SE_ERR_DLLNOTFOUND 32
#define SE_ERR_SHARE 26
#define SE_ERR_ASSOCINCOMPLETE 27
#define SE_ERR_DDETIMEOUT 28
#define SE_ERR_DDEFAIL 29
#define SE_ERR_DDEBUSY 30
#define SE_ERR_PNF 3
#ifndef ERROR_NO_ASSOCIATION
#define ERROR_NO_ASSOCIATION 1155
#endif
#ifndef FF_HAVE_SHELLEXECUTEINFOA
#define FF_HAVE_SHELLEXECUTEINFOA
typedef struct _SHELLEXECUTEINFOA {
    DWORD cbSize;
    ULONG fMask;
    HWND hwnd;
    LPCSTR lpVerb;
    LPCSTR lpFile;
    LPCSTR lpParameters;
    LPCSTR lpDirectory;
    int nShow;
    HINSTANCE hInstApp;
    void* lpIDList;
    LPCSTR lpClass;
    HKEY hkeyClass;
    DWORD dwHotKey;
    union { HANDLE hIcon; HANDLE hMonitor; };
    HANDLE hProcess;
} SHELLEXECUTEINFOA, *LPSHELLEXECUTEINFOA, SHELLEXECUTEINFO, *LPSHELLEXECUTEINFO;
#endif
BOOL ShellExecuteExA(SHELLEXECUTEINFOA* info); // hProcess is always NULL (no process handle)
HINSTANCE ShellExecuteW(HWND hwnd, LPCWSTR op, LPCWSTR file, LPCWSTR params, LPCWSTR dir, INT show);
#define ShellExecuteEx ShellExecuteExA

#define CSIDL_DESKTOP 0x0000
#define CSIDL_INTERNET 0x0001
#define CSIDL_PROGRAMS 0x0002
#define CSIDL_CONTROLS 0x0003
#define CSIDL_PRINTERS 0x0004
#define CSIDL_PERSONAL 0x0005
#define CSIDL_MYDOCUMENTS CSIDL_PERSONAL
#define CSIDL_FAVORITES 0x0006
#define CSIDL_STARTUP 0x0007
#define CSIDL_RECENT 0x0008
#define CSIDL_SENDTO 0x0009
#define CSIDL_BITBUCKET 0x000a
#define CSIDL_STARTMENU 0x000b
#define CSIDL_MYMUSIC 0x000d
#define CSIDL_MYVIDEO 0x000e
#define CSIDL_DESKTOPDIRECTORY 0x0010
#define CSIDL_DRIVES 0x0011
#define CSIDL_NETWORK 0x0012
#define CSIDL_NETHOOD 0x0013
#define CSIDL_FONTS 0x0014
#define CSIDL_TEMPLATES 0x0015
#define CSIDL_COMMON_STARTMENU 0x0016
#define CSIDL_COMMON_PROGRAMS 0x0017
#define CSIDL_COMMON_STARTUP 0x0018
#define CSIDL_COMMON_DESKTOPDIRECTORY 0x0019
#define CSIDL_APPDATA 0x001a
#define CSIDL_PRINTHOOD 0x001b
#define CSIDL_LOCAL_APPDATA 0x001c
#define CSIDL_ALTSTARTUP 0x001d
#define CSIDL_COMMON_ALTSTARTUP 0x001e
#define CSIDL_COMMON_FAVORITES 0x001f
#define CSIDL_INTERNET_CACHE 0x0020
#define CSIDL_COOKIES 0x0021
#define CSIDL_HISTORY 0x0022
#define CSIDL_COMMON_APPDATA 0x0023
#define CSIDL_WINDOWS 0x0024
#define CSIDL_SYSTEM 0x0025
#define CSIDL_PROGRAM_FILES 0x0026
#define CSIDL_MYPICTURES 0x0027
#define CSIDL_PROFILE 0x0028
#define CSIDL_SYSTEMX86 0x0029
#define CSIDL_PROGRAM_FILESX86 0x002a
#define CSIDL_PROGRAM_FILES_COMMON 0x002b
#define CSIDL_PROGRAM_FILES_COMMONX86 0x002c
#define CSIDL_COMMON_TEMPLATES 0x002d
#define CSIDL_COMMON_DOCUMENTS 0x002e
#define CSIDL_COMMON_ADMINTOOLS 0x002f
#define CSIDL_ADMINTOOLS 0x0030
#define CSIDL_CONNECTIONS 0x0031
#define CSIDL_COMMON_MUSIC 0x0035
#define CSIDL_COMMON_PICTURES 0x0036
#define CSIDL_COMMON_VIDEO 0x0037
#define CSIDL_RESOURCES 0x0038
#define CSIDL_RESOURCES_LOCALIZED 0x0039
#define CSIDL_COMMON_OEM_LINKS 0x003a
#define CSIDL_CDBURN_AREA 0x003b
#define CSIDL_COMPUTERSNEARME 0x003d
#define CSIDL_FLAG_DONT_VERIFY 0x4000
#define CSIDL_FLAG_DONT_UNEXPAND 0x2000
#define CSIDL_FLAG_NO_ALIAS 0x1000
#define CSIDL_FLAG_PER_USER_INIT 0x0800
#define CSIDL_FLAG_CREATE 0x8000
#define CSIDL_FLAG_MASK 0xFF00
#define SHGFP_TYPE_CURRENT 0
#define SHGFP_TYPE_DEFAULT 1
#ifndef FF_HAVE_ITEMIDLIST
#define FF_HAVE_ITEMIDLIST
#pragma pack(push, 1)
typedef struct _SHITEMID { USHORT cb; BYTE abID[1]; } SHITEMID, *LPSHITEMID;
typedef const SHITEMID* LPCSHITEMID;
typedef struct _ITEMIDLIST { SHITEMID mkid; } ITEMIDLIST, *LPITEMIDLIST;
typedef const ITEMIDLIST* LPCITEMIDLIST;
typedef ITEMIDLIST ITEMIDLIST_ABSOLUTE;
typedef ITEMIDLIST_ABSOLUTE* PIDLIST_ABSOLUTE;
typedef const ITEMIDLIST_ABSOLUTE* PCIDLIST_ABSOLUTE;
#pragma pack(pop)
#endif
struct IShellFolder;
// S_OK; S_FALSE (A) / E_FAIL (W) when the folder does not exist and neither CSIDL_FLAG_CREATE nor
// CSIDL_FLAG_DONT_VERIFY is given (the path is filled in anyway); E_INVALIDARG for unmapped CSIDLs.
HRESULT SHGetFolderPathA(HWND hwnd, int csidl, HANDLE token, DWORD flags, LPSTR path);
HRESULT SHGetFolderPathW(HWND hwnd, int csidl, HANDLE token, DWORD flags, LPWSTR path);
HRESULT SHGetSpecialFolderLocation(HWND hwnd, int csidl, PIDLIST_ABSOLUTE* ppidl); // free with CoTaskMemFree
BOOL SHGetPathFromIDListA(PCIDLIST_ABSOLUTE pidl, LPSTR path);  // only PIDLs from SHGetSpecialFolderLocation
BOOL SHGetPathFromIDListW(PCIDLIST_ABSOLUTE pidl, LPWSTR path);
void ILFree(PIDLIST_ABSOLUTE pidl);
HRESULT SHGetDesktopFolder(IShellFolder** ppshf); // E_NOTIMPL
#define SHGetFolderPath SHGetFolderPathA
#define SHGetPathFromIDList SHGetPathFromIDListA

#define SHGFI_LARGEICON 0x000000000
#define SHGFI_SMALLICON 0x000000001
#define SHGFI_OPENICON 0x000000002
#define SHGFI_SHELLICONSIZE 0x000000004
#define SHGFI_PIDL 0x000000008
#define SHGFI_USEFILEATTRIBUTES 0x000000010
#define SHGFI_ADDOVERLAYS 0x000000020
#define SHGFI_OVERLAYINDEX 0x000000040
#define SHGFI_ICON 0x000000100
#define SHGFI_DISPLAYNAME 0x000000200
#define SHGFI_TYPENAME 0x000000400
#define SHGFI_ATTRIBUTES 0x000000800
#define SHGFI_ICONLOCATION 0x000001000
#define SHGFI_EXETYPE 0x000002000
#define SHGFI_SYSICONINDEX 0x000004000
#define SHGFI_LINKOVERLAY 0x000008000
#define SHGFI_SELECTED 0x000010000
#define SHGFI_ATTR_SPECIFIED 0x000020000
#ifndef FF_HAVE_SHFILEINFOA
#define FF_HAVE_SHFILEINFOA
typedef struct _SHFILEINFOA {
    HICON hIcon;
    int iIcon;
    DWORD dwAttributes;
    CHAR szDisplayName[MAX_PATH];
    CHAR szTypeName[80];
} SHFILEINFOA, SHFILEINFO;
#endif
// Display name and type name ("File" / "File folder") only: no icons, no system image list
// (SHGFI_SYSICONINDEX and SHGFI_EXETYPE return 0). Nonzero if the file exists or SHGFI_USEFILEATTRIBUTES.
DWORD_PTR SHGetFileInfoA(LPCSTR path, DWORD fileAttributes, SHFILEINFOA* psfi, UINT cbFileInfo, UINT flags);
#define SHGetFileInfo SHGetFileInfoA

UINT DragQueryFileA(HDROP drop, UINT iFile, LPSTR file, UINT cch); // no drops on macOS: 0 files
void DragFinish(HDROP drop);
HICON ExtractIconA(HINSTANCE inst, LPCSTR exeFile, UINT iconIndex); // NULL
#define DragQueryFile DragQueryFileA
#define ExtractIcon ExtractIconA
#define SHARD_PIDL 0x00000001
#define SHARD_PATHA 0x00000002
#define SHARD_PATHW 0x00000003
#define SHARD_PATH SHARD_PATHA
void SHAddToRecentDocs(UINT flags, LPCVOID pv); // no-op

#define ABM_NEW 0x00000000
#define ABM_REMOVE 0x00000001
#define ABM_QUERYPOS 0x00000002
#define ABM_SETPOS 0x00000003
#define ABM_GETSTATE 0x00000004
#define ABM_GETTASKBARPOS 0x00000005
#define ABM_ACTIVATE 0x00000006
#define ABM_GETAUTOHIDEBAR 0x00000007
#define ABM_SETAUTOHIDEBAR 0x00000008
#define ABM_WINDOWPOSCHANGED 0x0000009
#define ABM_SETSTATE 0x0000000a
#define ABS_AUTOHIDE 0x0000001
#define ABS_ALWAYSONTOP 0x0000002
#define ABE_LEFT 0
#define ABE_TOP 1
#define ABE_RIGHT 2
#define ABE_BOTTOM 3
#ifndef FF_HAVE_APPBARDATA
#define FF_HAVE_APPBARDATA
typedef struct _AppBarData {
    DWORD cbSize;
    HWND hWnd;
    UINT uCallbackMessage;
    UINT uEdge;
    RECT rc;
    LPARAM lParam;
} APPBARDATA, *PAPPBARDATA;
#endif
UINT_PTR SHAppBarMessage(DWORD message, PAPPBARDATA data); // 0: no taskbar / app bars

// ================================================================= advapi32: registry writes, file security
// The registry is a per-user store in ~/Library/Application Support/<process name>/registry.ini,
// rewritten after every change (implementation: misc_win32.cpp). All roots are writable;
// HKLM\Hardware\Description\System\CentralProcessor\0 stays the read-only sysctl key (ff_api_misc.h).
#define HKEY_PERFORMANCE_DATA ((HKEY)(ULONG_PTR)0x80000004)
#define HKEY_CURRENT_CONFIG ((HKEY)(ULONG_PTR)0x80000005)
#define REG_DWORD_LITTLE_ENDIAN 4
#define REG_DWORD_BIG_ENDIAN 5
#define REG_LINK 6
#define REG_MULTI_SZ 7
#define REG_QWORD 11
#define REG_QWORD_LITTLE_ENDIAN 11
#define REG_OPTION_RESERVED 0x00000000
#define REG_OPTION_NON_VOLATILE 0x00000000
#define REG_OPTION_VOLATILE 0x00000001 // stored like non-volatile keys
#define REG_OPTION_CREATE_LINK 0x00000002
#define REG_OPTION_BACKUP_RESTORE 0x00000004
#define REG_CREATED_NEW_KEY 0x00000001
#define REG_OPENED_EXISTING_KEY 0x00000002
#define KEY_CREATE_LINK 0x0020
#define KEY_WOW64_64KEY 0x0100
#define KEY_WOW64_32KEY 0x0200
#define KEY_EXECUTE KEY_READ
#ifndef ERROR_NO_MORE_ITEMS
#define ERROR_NO_MORE_ITEMS 259
#endif
#ifndef ERROR_KEY_DELETED
#define ERROR_KEY_DELETED 1018
#endif
#ifndef ERROR_NOT_SUPPORTED
#define ERROR_NOT_SUPPORTED 50
#endif
#ifndef FF_HAVE_LSTATUS
#define FF_HAVE_LSTATUS
typedef LONG LSTATUS;
#endif
LSTATUS RegCreateKeyExA(HKEY key, LPCSTR subKey, DWORD reserved, LPSTR cls, DWORD options, REGSAM sam,
                        const LPSECURITY_ATTRIBUTES sa, PHKEY result, LPDWORD disposition);
LSTATUS RegSetValueA(HKEY key, LPCSTR subKey, DWORD type, LPCSTR data, DWORD cbData); // REG_SZ only
LSTATUS RegQueryValueA(HKEY key, LPCSTR subKey, LPSTR data, PLONG cbData); // "" if no default value
LSTATUS RegDeleteKeyA(HKEY key, LPCSTR subKey);   // ERROR_ACCESS_DENIED if it has subkeys
LSTATUS RegDeleteValueA(HKEY key, LPCSTR name);
LSTATUS RegEnumKeyA(HKEY key, DWORD index, LPSTR name, DWORD cchName);
LSTATUS RegEnumKeyExA(HKEY key, DWORD index, LPSTR name, LPDWORD cchName, LPDWORD reserved, LPSTR cls,
                      LPDWORD cchClass, PFILETIME lastWrite); // class "", time 0
LSTATUS RegEnumValueA(HKEY key, DWORD index, LPSTR name, LPDWORD cchName, LPDWORD reserved, LPDWORD type,
                      LPBYTE data, LPDWORD cbData);       // values in creation order
#define RegCreateKeyEx RegCreateKeyExA
#define RegSetValue RegSetValueA
#define RegQueryValue RegQueryValueA
#define RegDeleteKey RegDeleteKeyA
#define RegDeleteValue RegDeleteValueA
#define RegEnumKey RegEnumKeyA
#define RegEnumKeyEx RegEnumKeyExA
#define RegEnumValue RegEnumValueA

#ifndef FF_HAVE_SECURITY_INFORMATION
#define FF_HAVE_SECURITY_INFORMATION
typedef DWORD SECURITY_INFORMATION, *PSECURITY_INFORMATION;
typedef PVOID PSECURITY_DESCRIPTOR;
#endif
#define OWNER_SECURITY_INFORMATION 0x00000001
#define GROUP_SECURITY_INFORMATION 0x00000002
#define DACL_SECURITY_INFORMATION 0x00000004
#define SACL_SECURITY_INFORMATION 0x00000008
// No Windows ACLs: both fail with ERROR_NOT_SUPPORTED.
BOOL GetFileSecurityA(LPCSTR file, SECURITY_INFORMATION info, PSECURITY_DESCRIPTOR sd, DWORD length, LPDWORD lengthNeeded);
BOOL SetFileSecurityA(LPCSTR file, SECURITY_INFORMATION info, PSECURITY_DESCRIPTOR sd);
#define GetFileSecurity GetFileSecurityA
#define SetFileSecurity SetFileSecurityA

// ================================================================= UxTheme (uxtheme.h): visual styles are off
// OpenThemeData/GetWindowTheme return NULL and IsAppThemed FALSE, so callers draw the classic way;
// every other call fails with E_FAIL (or returns 0 / FALSE).
#ifndef FF_HAVE_HTHEME
#define FF_HAVE_HTHEME
typedef HANDLE HTHEME;
enum THEMESIZE { TS_MIN, TS_TRUE, TS_DRAW };
#endif
HTHEME OpenThemeData(HWND hwnd, LPCWSTR classList);
HRESULT CloseThemeData(HTHEME theme);
HRESULT DrawThemeBackground(HTHEME theme, HDC dc, int partId, int stateId, LPCRECT rect, LPCRECT clip);
HRESULT DrawThemeParentBackground(HWND hwnd, HDC dc, const RECT* rc);
HRESULT DrawThemeText(HTHEME theme, HDC dc, int partId, int stateId, LPCWSTR text, int cchText, DWORD textFlags,
                      DWORD textFlags2, LPCRECT rect);
HRESULT GetCurrentThemeName(LPWSTR themeFileName, int cchMaxNameChars, LPWSTR colorBuff, int cchMaxColorChars,
                            LPWSTR sizeBuff, int cchMaxSizeChars); // buffers set to ""
HRESULT GetThemeColor(HTHEME theme, int partId, int stateId, int propId, COLORREF* color);
HRESULT GetThemePartSize(HTHEME theme, HDC dc, int partId, int stateId, LPCRECT rc, THEMESIZE eSize, SIZE* psz);
COLORREF GetThemeSysColor(HTHEME theme, int colorId); // 0
HTHEME GetWindowTheme(HWND hwnd);
BOOL IsAppThemed();
BOOL IsThemeBackgroundPartiallyTransparent(HTHEME theme, int partId, int stateId);

// ================================================================= OLEACC (oleacc.h): no accessibility objects
#ifndef WM_GETOBJECT
#define WM_GETOBJECT 0x003D
#endif
#ifndef OBJID_WINDOW
#define OBJID_WINDOW ((LONG)0x00000000)
#define OBJID_SYSMENU ((LONG)0xFFFFFFFF)
#define OBJID_TITLEBAR ((LONG)0xFFFFFFFE)
#define OBJID_MENU ((LONG)0xFFFFFFFD)
#define OBJID_CLIENT ((LONG)0xFFFFFFFC)
#define OBJID_VSCROLL ((LONG)0xFFFFFFFB)
#define OBJID_HSCROLL ((LONG)0xFFFFFFFA)
#define OBJID_SIZEGRIP ((LONG)0xFFFFFFF9)
#define OBJID_CARET ((LONG)0xFFFFFFF8)
#define OBJID_CURSOR ((LONG)0xFFFFFFF7)
#define OBJID_ALERT ((LONG)0xFFFFFFF6)
#define OBJID_SOUND ((LONG)0xFFFFFFF5)
#define OBJID_QUERYCLASSNAMEIDX ((LONG)0xFFFFFFF4)
#define OBJID_NATIVEOM ((LONG)0xFFFFFFF0)
#endif
struct IAccessible;
HRESULT AccessibleObjectFromWindow(HWND hwnd, DWORD dwId, REFIID riid, void** ppvObject); // E_NOTIMPL
HRESULT CreateStdAccessibleObject(HWND hwnd, LONG idObject, REFIID riid, void** ppvObject); // E_NOTIMPL
LRESULT LresultFromObject(REFIID riid, WPARAM wParam, LPUNKNOWN punk);                       // 0
