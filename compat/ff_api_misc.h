// Declarations owned by the "misc" work package. Guard every struct/typedef so duplicates are harmless:
//   #ifndef FF_HAVE_FOO
//   #define FF_HAVE_FOO
//   typedef struct ... FOO;
//   #endif
// Implementations: compat/src/misc_win32.cpp (registry, version info, wincrypt MD5),
//                  compat/src/misc_game.cpp (crash handler, web control, ff_open_url).
#pragma once

// ================================================================= registry
// A persistent per-user store in ~/Library/Application Support/<process name>/registry.ini (misc_win32.cpp;
// write functions are declared in ff_api_sys.h). HKLM\Hardware\Description\System\CentralProcessor\0 is
// read-only; its ProcessorNameString/Identifier come from sysctl machdep.cpu.brand_string.
#define HKEY_CLASSES_ROOT ((HKEY)(ULONG_PTR)0x80000000)
#define HKEY_CURRENT_USER ((HKEY)(ULONG_PTR)0x80000001)
#define HKEY_LOCAL_MACHINE ((HKEY)(ULONG_PTR)0x80000002)
#define HKEY_USERS ((HKEY)(ULONG_PTR)0x80000003)
#define KEY_QUERY_VALUE 0x0001
#define KEY_SET_VALUE 0x0002
#define KEY_CREATE_SUB_KEY 0x0004
#define KEY_ENUMERATE_SUB_KEYS 0x0008
#define KEY_NOTIFY 0x0010
#define KEY_READ 0x20019
#define KEY_WRITE 0x20006
#define KEY_ALL_ACCESS 0xF003F
#define REG_NONE 0
#define REG_SZ 1
#define REG_EXPAND_SZ 2
#define REG_BINARY 3
#define REG_DWORD 4
#ifndef ERROR_FILE_NOT_FOUND
#define ERROR_FILE_NOT_FOUND 2
#endif
#ifndef ERROR_INVALID_HANDLE
#define ERROR_INVALID_HANDLE 6
#endif
#ifndef ERROR_MORE_DATA
#define ERROR_MORE_DATA 234
#endif
#ifndef FF_HAVE_REGSAM
#define FF_HAVE_REGSAM
typedef DWORD REGSAM;
#endif
LONG RegOpenKeyEx(HKEY key, LPCSTR subKey, DWORD options, REGSAM sam, PHKEY result);
LONG RegQueryValueEx(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD cbData);
LONG RegSetValueEx(HKEY key, LPCSTR name, DWORD reserved, DWORD type, const BYTE* data, DWORD cbData);
LONG RegCloseKey(HKEY key);  // accepts any value (the game closes keys it failed to open)
#define RegOpenKeyExA RegOpenKeyEx
#define RegQueryValueExA RegQueryValueEx
#define RegSetValueExA RegSetValueEx

// ATL CRegKey: xUtil.cpp only default-constructs one (its Open/QueryValue calls are commented out).
#ifndef FF_HAVE_CREGKEY
#define FF_HAVE_CREGKEY
class CRegKey {
public:
    HKEY m_hKey;
    CRegKey() : m_hKey(NULL) {}
    ~CRegKey() { if (m_hKey) RegCloseKey(m_hKey); }
};
#endif

// ================================================================= version info (IME version check in WndEditCtrl.cpp)
#ifndef FF_HAVE_VS_FIXEDFILEINFO
#define FF_HAVE_VS_FIXEDFILEINFO
typedef struct tagVS_FIXEDFILEINFO {
    DWORD dwSignature, dwStrucVersion, dwFileVersionMS, dwFileVersionLS, dwProductVersionMS, dwProductVersionLS,
        dwFileFlagsMask, dwFileFlags, dwFileOS, dwFileType, dwFileSubtype, dwFileDateMS, dwFileDateLS;
} VS_FIXEDFILEINFO;
#endif
DWORD GetFileVersionInfoSize(LPCSTR file, LPDWORD handle);                 // 0: no version resource
BOOL GetFileVersionInfo(LPCSTR file, DWORD handle, DWORD len, LPVOID data); // FALSE
BOOL VerQueryValue(LPCVOID block, LPCSTR subBlock, LPVOID* buffer, PUINT len); // FALSE
#define GetFileVersionInfoSizeA GetFileVersionInfoSize
#define GetFileVersionInfoA GetFileVersionInfo
#define VerQueryValueA VerQueryValue

// ================================================================= wincrypt: MD5 only (CommonCrypto, same digest as Windows)
#ifndef FF_HAVE_HCRYPTPROV
#define FF_HAVE_HCRYPTPROV
typedef ULONG_PTR HCRYPTPROV, HCRYPTKEY, HCRYPTHASH;
typedef unsigned int ALG_ID;
#endif
#define PROV_RSA_FULL 1
#define CRYPT_VERIFYCONTEXT 0xF0000000
#define CRYPT_NEWKEYSET 0x00000008
#define CRYPT_MACHINE_KEYSET 0x00000020
#define CALG_MD5 0x00008003
#define HP_ALGID 0x0001
#define HP_HASHVAL 0x0002
#define HP_HASHSIZE 0x0004
BOOL CryptAcquireContext(HCRYPTPROV* prov, LPCSTR container, LPCSTR provider, DWORD provType, DWORD flags);
BOOL CryptReleaseContext(HCRYPTPROV prov, DWORD flags);
BOOL CryptCreateHash(HCRYPTPROV prov, ALG_ID alg, HCRYPTKEY key, DWORD flags, HCRYPTHASH* hash); // CALG_MD5 only
BOOL CryptHashData(HCRYPTHASH hash, const BYTE* data, DWORD len, DWORD flags);
BOOL CryptGetHashParam(HCRYPTHASH hash, DWORD param, BYTE* data, DWORD* len, DWORD flags);
BOOL CryptDestroyHash(HCRYPTHASH hash);
#define CryptAcquireContextA CryptAcquireContext

// ================================================================= COM automation types named by Neuz/WebCtrl.h
#ifndef FF_HAVE_VARIANT
#define FF_HAVE_VARIANT
typedef unsigned short VARTYPE;
typedef short VARIANT_BOOL;
typedef struct tagVARIANT {
    VARTYPE vt;
    WORD wReserved1, wReserved2, wReserved3;
    union { LONGLONG llVal; LONG lVal; VARIANT_BOOL boolVal; BSTR bstrVal; IUnknown* punkVal; void* byref; void* rec[2]; };
} VARIANT, VARIANTARG, *LPVARIANT;
#endif
struct IWebBrowser2;  // the embedded Internet Explorer is not ported (WebCtrl.cpp is excluded)

// ================================================================= system browser (replaces the embedded web control)
// Opens an http(s) URL with /usr/bin/open (FF_URL_OPENER overrides the program, for tests).
// Anything else (about:blank, file:, ...) is refused. TRUE if the opener was started.
BOOL ff_open_url(const char* url);
