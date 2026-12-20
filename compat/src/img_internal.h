// Shared by img_core.cpp, img_gdiplus.cpp and img_wic.cpp (compiled with the game's prefix; no `long`).
#pragma once
#include "../ff_api_img.h"

namespace ffimg {

// In-memory pixel layouts. GDI+ and WIC name the same bytes differently:
//   F_BGRA = PixelFormat32bppARGB  = GUID_WICPixelFormat32bppBGRA   (bytes B,G,R,A)
//   F_PBGRA = PixelFormat32bppPARGB = 32bppPBGRA, F_BGRX = PixelFormat32bppRGB = 32bppBGR, F_BGR = PixelFormat24bppRGB = 24bppBGR
enum Fmt { F_NONE, F_BGRA, F_PBGRA, F_BGRX, F_BGR, F_RGB, F_RGBA, F_PRGBA, F_RGBX, F_555, F_565, F_1555, F_GRAY8 };
int bpp(Fmt f);   // bits per pixel, 0 for F_NONE
// Conversion to/from straight (non-premultiplied) 0xAARRGGBB; formats without alpha read as opaque.
void toArgb(Fmt f, const uint8_t* src, uint32_t* dst, int n);
void fromArgb(Fmt f, const uint32_t* src, uint8_t* dst, int n);

enum Container { C_NONE, C_PNG, C_JPEG, C_BMP, C_GIF, C_TGA };
// PNG/JPEG/BMP/TGA/GIF (first frame) -> straight ARGB, top-down, tightly packed.
bool decode(const uint8_t* data, size_t n, int& w, int& h, bool& hasAlpha, std::vector<uint32_t>& argb, Container* c);
bool readFileW(const WCHAR* name, std::vector<uint8_t>& out);   // Windows path rules (ff_path)
bool readStream(IStream* s, std::vector<uint8_t>& out);         // current position .. end

// Pixels of a DIB section, or of the one selected into a memory DC: row y starts at row0 + y * stride.
// 32 bpp comes back as F_BGRA (raw bytes, the caller decides what the 4th byte means); 24 -> F_BGR,
// 16 -> F_555 (F_565 for BI_BITFIELDS). False for palette bitmaps, the screen DC and invalid handles.
struct Surface { uint8_t* row0; ptrdiff_t stride; int w, h; Fmt fmt; };
bool bitmapSurface(HBITMAP bm, Surface& s);
bool dcSurface(HDC dc, Surface& s);

IWICStream* newWicStream();   // uninitialised IWICStream (IWICImagingFactory::CreateStream)

} // namespace ffimg
