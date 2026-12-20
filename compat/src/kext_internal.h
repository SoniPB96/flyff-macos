// Helpers shared by the kext files compiled with the game prefix (not part of the API).
#pragma once
#include "ff_api_kext.h" // until compat/ff_win32.h includes it

DWORD ff_win_error(int e); // kernel_crt.cpp: errno -> Win32 error

// UTF-8 <-> WCHAR: W functions speak the file system's encoding.
inline std::string ff_kx_u8(LPCWSTR w, int n = -1) {
    if (!w || n == 0) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, w, n, NULL, 0, NULL, NULL);
    std::string s((size_t)(len > 0 ? len : 0), '\0');
    if (len > 0) WideCharToMultiByte(CP_UTF8, 0, w, n, &s[0], len, NULL, NULL);
    if (n < 0 && !s.empty()) s.pop_back(); // the converted terminator
    return s;
}
inline std::wstring ff_kx_w(const char* s, int n = -1) {
    if (!s || n == 0) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s, n, NULL, 0);
    std::wstring w((size_t)(len > 0 ? len : 0), L'\0');
    if (len > 0) MultiByteToWideChar(CP_UTF8, 0, s, n, &w[0], len);
    if (n < 0 && !w.empty()) w.pop_back();
    return w;
}
// The usual Win32 string contract: the length without the terminator when it fits, otherwise the size
// needed including it (buffer untouched).
template <class C> inline DWORD ff_kx_put(const std::basic_string<C>& s, C* buf, DWORD n) {
    if (!buf || s.size() >= n) return (DWORD)s.size() + 1;
    memcpy(buf, s.c_str(), (s.size() + 1) * sizeof(C));
    return (DWORD)s.size();
}
// Copies with terminator; false if it does not fit.
template <class C> inline bool ff_kx_copy(const std::basic_string<C>& s, C* buf, DWORD n) {
    if (s.size() >= n) return false;
    memcpy(buf, s.c_str(), (s.size() + 1) * sizeof(C));
    return true;
}
inline void ff_kx_ft(const struct timespec& ts, FILETIME* ft) { // POSIX time -> FILETIME
    uint64_t v = ((uint64_t)ts.tv_sec + 11644473600ull) * 10000000u + (uint64_t)ts.tv_nsec / 100u;
    ft->dwLowDateTime = (DWORD)v;
    ft->dwHighDateTime = (DWORD)(v >> 32);
}
