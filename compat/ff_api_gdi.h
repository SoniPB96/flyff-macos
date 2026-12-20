// Declarations owned by the "gdi" work package. Guard every struct/typedef so duplicates are harmless:
//   #ifndef FF_HAVE_FOO
//   #define FF_HAVE_FOO
//   typedef struct ... FOO;
//   #endif
// GDI text/bitmap subset used by the client (CD3DFont builds its glyph textures with it).
// Implementation: compat/src/gdi_api.cpp (handles, DIB sections) + gdi_coretext.mm (CoreText rasteriser).
// Narrow strings are decoded with the code page of the selected font's charset; DEFAULT_CHARSET (and
// ANSI_CHARSET when the active code page is DBCS, like CJK Windows' font association) use env FF_CODEPAGE
// (default 1252). Logical DPI is 96.
#pragma once

// ---------------------------------------------------------------- constants
#define LOGPIXELSX 88
#define LOGPIXELSY 90
#define HORZRES 8
#define VERTRES 10
#define BITSPIXEL 12
#define PLANES 14
#define TECHNOLOGY 2
#define DT_RASDISPLAY 1

#define FW_DONTCARE 0
#define FW_THIN 100
#define FW_EXTRALIGHT 200
#define FW_ULTRALIGHT 200
#define FW_LIGHT 300
#define FW_NORMAL 400
#define FW_REGULAR 400
#define FW_MEDIUM 500
#define FW_SEMIBOLD 600
#define FW_DEMIBOLD 600
#define FW_BOLD 700
#define FW_EXTRABOLD 800
#define FW_ULTRABOLD 800
#define FW_HEAVY 900
#define FW_BLACK 900

#define ANSI_CHARSET 0
#define DEFAULT_CHARSET 1
#define SYMBOL_CHARSET 2
#define MAC_CHARSET 77
#define SHIFTJIS_CHARSET 128
#define HANGEUL_CHARSET 129
#define HANGUL_CHARSET 129
#define JOHAB_CHARSET 130
#define GB2312_CHARSET 134
#define CHINESEBIG5_CHARSET 136
#define GREEK_CHARSET 161
#define TURKISH_CHARSET 162
#define VIETNAMESE_CHARSET 163
#define HEBREW_CHARSET 177
#define ARABIC_CHARSET 178
#define BALTIC_CHARSET 186
#define RUSSIAN_CHARSET 204
#define THAI_CHARSET 222
#define EASTEUROPE_CHARSET 238
#define OEM_CHARSET 255

#define OUT_DEFAULT_PRECIS 0
#define OUT_STRING_PRECIS 1
#define OUT_CHARACTER_PRECIS 2
#define OUT_STROKE_PRECIS 3
#define OUT_TT_PRECIS 4
#define OUT_DEVICE_PRECIS 5
#define OUT_RASTER_PRECIS 6
#define OUT_TT_ONLY_PRECIS 7
#define OUT_OUTLINE_PRECIS 8
#define CLIP_DEFAULT_PRECIS 0
#define CLIP_CHARACTER_PRECIS 1
#define CLIP_STROKE_PRECIS 2
#define DEFAULT_QUALITY 0
#define DRAFT_QUALITY 1
#define PROOF_QUALITY 2
#define NONANTIALIASED_QUALITY 3
#define ANTIALIASED_QUALITY 4
#define CLEARTYPE_QUALITY 5
#define DEFAULT_PITCH 0
#define FIXED_PITCH 1
#define VARIABLE_PITCH 2
#define FF_DONTCARE 0x00
#define FF_ROMAN 0x10
#define FF_SWISS 0x20
#define FF_MODERN 0x30
#define FF_SCRIPT 0x40
#define FF_DECORATIVE 0x50
#define TMPF_FIXED_PITCH 0x01
#define TMPF_VECTOR 0x02
#define TMPF_TRUETYPE 0x04
#define TMPF_DEVICE 0x08
#define RASTER_FONTTYPE 1
#define DEVICE_FONTTYPE 2
#define TRUETYPE_FONTTYPE 4

#define TA_NOUPDATECP 0
#define TA_UPDATECP 1
#define TA_LEFT 0
#define TA_RIGHT 2
#define TA_CENTER 6
#define TA_TOP 0
#define TA_BOTTOM 8
#define TA_BASELINE 24
#define TRANSPARENT 1
#define OPAQUE 2
#define MM_TEXT 1
#define ETO_OPAQUE 0x0002
#define ETO_CLIPPED 0x0004
#define CLR_INVALID 0xFFFFFFFF
#define GDI_ERROR 0xFFFFFFFF

#define OBJ_PEN 1
#define OBJ_BRUSH 2
#define OBJ_DC 3
#define OBJ_FONT 6
#define OBJ_BITMAP 7
#define OBJ_MEMDC 10
#define WHITE_BRUSH 0
#define LTGRAY_BRUSH 1
#define GRAY_BRUSH 2
#define DKGRAY_BRUSH 3
#define BLACK_BRUSH 4
#define NULL_BRUSH 5
#define HOLLOW_BRUSH NULL_BRUSH
#define WHITE_PEN 6
#define BLACK_PEN 7
#define NULL_PEN 8
#define OEM_FIXED_FONT 10
#define ANSI_FIXED_FONT 11
#define ANSI_VAR_FONT 12
#define SYSTEM_FONT 13
#define DEVICE_DEFAULT_FONT 14
#define DEFAULT_PALETTE 15
#define SYSTEM_FIXED_FONT 16
#define DEFAULT_GUI_FONT 17

// DrawText flags (ID3DXFont::DrawText takes these)
#define DT_TOP 0x00000000
#define DT_LEFT 0x00000000
#define DT_CENTER 0x00000001
#define DT_RIGHT 0x00000002
#define DT_VCENTER 0x00000004
#define DT_BOTTOM 0x00000008
#define DT_WORDBREAK 0x00000010
#define DT_SINGLELINE 0x00000020
#define DT_EXPANDTABS 0x00000040
#define DT_NOCLIP 0x00000100
#define DT_CALCRECT 0x00000400
#define DT_NOPREFIX 0x00000800

// LANG_*/SUBLANG_*/MAKELANGID/PRIMARYLANGID (charset selection in WndEditCtrl.cpp), WM_GETFONT: ff_api_user.h

// ---------------------------------------------------------------- types
#ifndef FF_HAVE_LPRGBQUAD
#define FF_HAVE_LPRGBQUAD
typedef RGBQUAD *LPRGBQUAD;
#endif
#ifndef FF_HAVE_LPLOGFONTW
#define FF_HAVE_LPLOGFONTW
typedef LOGFONTA *LPLOGFONTA;
typedef LOGFONTW *LPLOGFONTW, *PLOGFONTW;
typedef TEXTMETRICA *LPTEXTMETRICA;
typedef TEXTMETRICW *LPTEXTMETRICW;
#endif
#ifndef FF_HAVE_FONTENUMPROC
#define FF_HAVE_FONTENUMPROC
typedef int (CALLBACK *FONTENUMPROCA)(const LOGFONTA*, const TEXTMETRICA*, DWORD, LPARAM);
typedef int (CALLBACK *FONTENUMPROCW)(const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM);
typedef FONTENUMPROCA FONTENUMPROC;
#endif

// ---------------------------------------------------------------- functions
// MulDiv: ff_api_kernel.h
HDC GetDC(HWND w);                 // one shared screen DC (measuring only; drawing into it is a no-op)
int ReleaseDC(HWND w, HDC dc);
HDC CreateCompatibleDC(HDC dc);
BOOL DeleteDC(HDC dc);
int GetDeviceCaps(HDC dc, int index);
int SetMapMode(HDC dc, int mode);  // MM_TEXT only
HGDIOBJ SelectObject(HDC dc, HGDIOBJ obj);
BOOL DeleteObject(HGDIOBJ obj);
HGDIOBJ GetStockObject(int index);
int GetObjectA(HGDIOBJ obj, int cb, LPVOID out);
int GetObjectW(HGDIOBJ obj, int cb, LPVOID out);
#define GetObject GetObjectA

HFONT CreateFontA(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
                  DWORD strikeOut, DWORD charset, DWORD outPrecision, DWORD clipPrecision, DWORD quality,
                  DWORD pitchAndFamily, LPCSTR face);
HFONT CreateFontW(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
                  DWORD strikeOut, DWORD charset, DWORD outPrecision, DWORD clipPrecision, DWORD quality,
                  DWORD pitchAndFamily, LPCWSTR face);
HFONT CreateFontIndirectA(const LOGFONTA* lf);
HFONT CreateFontIndirectW(const LOGFONTW* lf);
#define CreateFont CreateFontA
#define CreateFontIndirect CreateFontIndirectA
int EnumFontFamiliesExA(HDC dc, LPLOGFONTA lf, FONTENUMPROCA proc, LPARAM lParam, DWORD flags);
#define EnumFontFamiliesEx EnumFontFamiliesExA

COLORREF SetTextColor(HDC dc, COLORREF c);
COLORREF GetTextColor(HDC dc);
COLORREF SetBkColor(HDC dc, COLORREF c);
COLORREF GetBkColor(HDC dc);
int SetBkMode(HDC dc, int mode);
int GetBkMode(HDC dc);
UINT SetTextAlign(HDC dc, UINT align);   // TA_UPDATECP is ignored
UINT GetTextAlign(HDC dc);

BOOL GetTextExtentPoint32A(HDC dc, LPCSTR s, int n, LPSIZE size);
BOOL GetTextExtentPoint32W(HDC dc, LPCWSTR s, int n, LPSIZE size);
#define GetTextExtentPoint32 GetTextExtentPoint32A
BOOL GetTextMetricsA(HDC dc, LPTEXTMETRICA tm);
BOOL GetTextMetricsW(HDC dc, LPTEXTMETRICW tm);
#define GetTextMetrics GetTextMetricsA
BOOL ExtTextOutA(HDC dc, int x, int y, UINT options, const RECT* rc, LPCSTR s, UINT n, const INT* dx);
BOOL ExtTextOutW(HDC dc, int x, int y, UINT options, const RECT* rc, LPCWSTR s, UINT n, const INT* dx);
#define ExtTextOut ExtTextOutA
BOOL TextOutA(HDC dc, int x, int y, LPCSTR s, int n);
BOOL TextOutW(HDC dc, int x, int y, LPCWSTR s, int n);

// DIB sections: 1/4/8 (palette), 16 (555 or BI_BITFIELDS), 24, 32 bpp; bottom-up or top-down as requested.
// Memory is zeroed. Text can be drawn into 16/24/32 bpp. hSection/offset are ignored.
HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO* bmi, UINT usage, void** bits, HANDLE section, DWORD offset);
int GetDIBits(HDC dc, HBITMAP bm, UINT start, UINT lines, LPVOID bits, LPBITMAPINFO bmi, UINT usage);
