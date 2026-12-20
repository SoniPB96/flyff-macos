// img package: GDI+ flat API (the subset the DC client imports). The Gdiplus:: wrapper classes are inline in
// ff_api_img.h, as in the SDK. Bitmaps keep their pixels in their own pixel format (a Scan0 bitmap uses the
// caller's memory directly, like GDI+); every conversion goes through straight ARGB (img_core.cpp).
#include "img_internal.h"
#include <atomic>

using namespace Gdiplus;
using namespace ffimg;

namespace {

struct Bmp {
    int w = 0, h = 0; PixelFormat pf = 0; Fmt fmt = F_NONE;
    uint8_t* scan0 = NULL; ptrdiff_t stride = 0; std::vector<uint8_t> own;
    // LockBits state
    bool locked = false, lcopy = false; Rect lr; UINT lflags = 0; Fmt lfmt = F_NONE;
    uint8_t* lbuf = NULL; ptrdiff_t lstride = 0; std::vector<uint8_t> ltmp;
    uint8_t* row(int y) const { return scan0 + y * stride; }
};
struct Gfx { Bmp* bmp; HDC dc; InterpolationMode mode; };

Fmt fmtOf(PixelFormat pf) {
    switch (pf) {
    case PixelFormat32bppARGB: return F_BGRA;
    case PixelFormat32bppPARGB: return F_PBGRA;
    case PixelFormat32bppRGB: return F_BGRX;
    case PixelFormat24bppRGB: return F_BGR;
    case PixelFormat16bppRGB555: return F_555;
    case PixelFormat16bppRGB565: return F_565;
    case PixelFormat16bppARGB1555: return F_1555;
    default: return F_NONE;   // indexed, 16bppGrayScale, 48/64 bpp, CMYK: not supported
    }
}
ptrdiff_t packedStride(int w, Fmt f) { return ((w * bpp(f) + 31) / 32) * 4; }

Bmp* newBmp(int w, int h, PixelFormat pf) {   // owned memory, zeroed (transparent black)
    Bmp* b = new Bmp();
    b->w = w; b->h = h; b->pf = pf; b->fmt = fmtOf(pf);
    b->stride = packedStride(w, b->fmt);
    b->own.assign((size_t)b->stride * h, 0);
    b->scan0 = b->own.data();
    return b;
}

// Copies a w x h block between two layouts, converting through ARGB.
void convertRect(Fmt sf, const uint8_t* s, ptrdiff_t ss, Fmt df, uint8_t* d, ptrdiff_t ds, int w, int h) {
    std::vector<uint32_t> tmp(w);
    for (int y = 0; y < h; y++) {
        if (sf == df) { memcpy(d + y * ds, s + y * ss, (size_t)w * bpp(sf) / 8); continue; }
        toArgb(sf, s + y * ss, tmp.data(), w);
        fromArgb(df, tmp.data(), d + y * ds, w);
    }
}

Status fromData(const std::vector<uint8_t>& data, GpBitmap** out) {
    int w, h; bool alpha; std::vector<uint32_t> argb;
    if (!decode(data.data(), data.size(), w, h, alpha, argb, NULL)) return OutOfMemory;   // GDI+'s answer for undecodable data
    Bmp* b = newBmp(w, h, alpha ? PixelFormat32bppARGB : PixelFormat24bppRGB);
    for (int y = 0; y < h; y++) fromArgb(b->fmt, &argb[(size_t)y * w], b->row(y), w);
    *out = (GpBitmap*)b;
    return Ok;
}

Status WINAPI hookProc(ULONG_PTR* token) { if (token) *token = 1; return Ok; }
VOID WINAPI unhookProc(ULONG_PTR) {}

} // namespace

namespace Gdiplus {

extern "C" Status WINAPI GdiplusStartup(ULONG_PTR* token, const GdiplusStartupInput* input, GdiplusStartupOutput* output) {
    static std::atomic<int> tokens;
    if (!token || !input) return InvalidParameter;
    if (input->GdiplusVersion < 1 || input->GdiplusVersion > 3) return UnsupportedGdiplusVersion;
    if (input->SuppressBackgroundThread && !output) return InvalidParameter;
    if (output) { output->NotificationHook = hookProc; output->NotificationUnhook = unhookProc; }
    *token = (ULONG_PTR)++tokens;
    return Ok;
}
extern "C" VOID WINAPI GdiplusShutdown(ULONG_PTR) {}

namespace DllExports {

void* WINGDIPAPI GdipAlloc(size_t size) { return malloc(size); }
void WINGDIPAPI GdipFree(void* ptr) { free(ptr); }

GpStatus WINGDIPAPI GdipCreateBitmapFromFile(GDIPCONST WCHAR* filename, GpBitmap** bitmap) {
    std::vector<uint8_t> data;
    if (!filename || !bitmap) return InvalidParameter;
    *bitmap = NULL;
    if (!readFileW(filename, data)) return InvalidParameter;   // what GDI+ reports for a missing file
    return fromData(data, bitmap);
}
GpStatus WINGDIPAPI GdipCreateBitmapFromFileICM(GDIPCONST WCHAR* filename, GpBitmap** bitmap) {
    return GdipCreateBitmapFromFile(filename, bitmap);   // no colour management: embedded profiles are ignored
}
GpStatus WINGDIPAPI GdipCreateBitmapFromStream(IStream* stream, GpBitmap** bitmap) {
    std::vector<uint8_t> data;
    if (!stream || !bitmap) return InvalidParameter;
    *bitmap = NULL;
    if (!readStream(stream, data)) return GenericError;   // read fully now: the stream need not outlive the bitmap
    return fromData(data, bitmap);
}
GpStatus WINGDIPAPI GdipCreateBitmapFromStreamICM(IStream* stream, GpBitmap** bitmap) {
    return GdipCreateBitmapFromStream(stream, bitmap);
}

GpStatus WINGDIPAPI GdipCreateBitmapFromScan0(INT width, INT height, INT stride, PixelFormat format, BYTE* scan0, GpBitmap** bitmap) {
    if (!bitmap) return InvalidParameter;
    *bitmap = NULL;
    Fmt f = fmtOf(format);
    if (width <= 0 || height <= 0 || format == PixelFormatDontCare) return InvalidParameter;
    if (f == F_NONE) return NotImplemented;
    if (!scan0) { *bitmap = (GpBitmap*)newBmp(width, height, format); return Ok; }
    if (stride % 4 || (stride < 0 ? -(int64_t)stride : stride) < (int64_t)width * bpp(f) / 8) return InvalidParameter;
    Bmp* b = new Bmp();   // the caller's memory, not copied (GDI+ semantics)
    b->w = width; b->h = height; b->pf = format; b->fmt = f; b->scan0 = scan0; b->stride = stride;
    *bitmap = (GpBitmap*)b;
    return Ok;
}

GpStatus WINGDIPAPI GdipCreateBitmapFromHBITMAP(HBITMAP hbm, HPALETTE, GpBitmap** bitmap) {
    BITMAP bm;
    if (!bitmap) return InvalidParameter;
    *bitmap = NULL;
    if (!hbm || GetObjectA(hbm, sizeof bm, &bm) != (int)sizeof bm || bm.bmWidth <= 0 || bm.bmHeight <= 0) return InvalidParameter;
    int w = bm.bmWidth, h = bm.bmHeight;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    std::vector<uint32_t> px((size_t)w * h);
    if (GetDIBits(NULL, hbm, 0, h, px.data(), &bi, DIB_RGB_COLORS) != h) return GenericError;
    // Like GDI+: the alpha byte of a 32 bpp DIB is ignored.
    Bmp* b = newBmp(w, h, bm.bmBitsPixel == 24 ? PixelFormat24bppRGB : PixelFormat32bppRGB);
    for (int y = 0; y < h; y++) fromArgb(b->fmt, &px[(size_t)y * w], b->row(y), w);
    *bitmap = (GpBitmap*)b;
    return Ok;
}

GpStatus WINGDIPAPI GdipBitmapLockBits(GpBitmap* bitmap, GDIPCONST GpRect* rect, UINT flags, PixelFormat format, BitmapData* data) {
    Bmp* b = (Bmp*)bitmap;
    if (!b || !data || !(flags & (ImageLockModeRead | ImageLockModeWrite))) return InvalidParameter;
    Rect r = rect ? *rect : Rect(0, 0, b->w, b->h);
    if (r.X < 0 || r.Y < 0 || r.Width <= 0 || r.Height <= 0 || r.X + r.Width > b->w || r.Y + r.Height > b->h) return InvalidParameter;
    Fmt lf = fmtOf(format);
    if (lf == F_NONE) return InvalidParameter;
    if (b->locked) return WrongState;
    uint8_t* src = b->row(r.Y) + (size_t)r.X * bpp(b->fmt) / 8;
    if (flags & ImageLockModeUserInputBuf) {
        if (!data->Scan0) return InvalidParameter;
        b->lbuf = (uint8_t*)data->Scan0; b->lstride = data->Stride; b->lcopy = true;
    } else if (lf == b->fmt) {
        b->lbuf = src; b->lstride = b->stride; b->lcopy = false;
    } else {
        b->lstride = packedStride(r.Width, lf);
        b->ltmp.assign((size_t)b->lstride * r.Height, 0);
        b->lbuf = b->ltmp.data(); b->lcopy = true;
    }
    if (b->lcopy && (flags & ImageLockModeRead)) convertRect(b->fmt, src, b->stride, lf, b->lbuf, b->lstride, r.Width, r.Height);
    b->locked = true; b->lr = r; b->lflags = flags; b->lfmt = lf;
    data->Width = r.Width; data->Height = r.Height; data->Stride = (INT)b->lstride;
    data->PixelFormat = format; data->Scan0 = b->lbuf; data->Reserved = 0;
    return Ok;
}

GpStatus WINGDIPAPI GdipBitmapUnlockBits(GpBitmap* bitmap, BitmapData* data) {
    Bmp* b = (Bmp*)bitmap;
    if (!b || !data) return InvalidParameter;
    if (!b->locked) return WrongState;
    if (b->lcopy && (b->lflags & ImageLockModeWrite)) {
        uint8_t* dst = b->row(b->lr.Y) + (size_t)b->lr.X * bpp(b->fmt) / 8;
        convertRect(b->lfmt, b->lbuf, b->lstride, b->fmt, dst, b->stride, b->lr.Width, b->lr.Height);
    }
    b->ltmp.clear(); b->ltmp.shrink_to_fit();
    b->locked = false; b->lbuf = NULL;
    return Ok;
}

GpStatus WINGDIPAPI GdipCloneImage(GpImage* image, GpImage** cloneImage) {
    Bmp* s = (Bmp*)image;
    if (!s || !cloneImage) return InvalidParameter;
    Bmp* b = newBmp(s->w, s->h, s->pf);
    convertRect(s->fmt, s->scan0, s->stride, b->fmt, b->scan0, b->stride, s->w, s->h);
    *cloneImage = (GpImage*)b;
    return Ok;
}
GpStatus WINGDIPAPI GdipDisposeImage(GpImage* image) {
    if (!image) return InvalidParameter;
    delete (Bmp*)image;
    return Ok;
}
GpStatus WINGDIPAPI GdipGetImageWidth(GpImage* image, UINT* width) {
    if (!image || !width) return InvalidParameter;
    *width = ((Bmp*)image)->w;
    return Ok;
}
GpStatus WINGDIPAPI GdipGetImageHeight(GpImage* image, UINT* height) {
    if (!image || !height) return InvalidParameter;
    *height = ((Bmp*)image)->h;
    return Ok;
}
GpStatus WINGDIPAPI GdipGetImagePixelFormat(GpImage* image, PixelFormat* format) {
    if (!image || !format) return InvalidParameter;
    *format = ((Bmp*)image)->pf;
    return Ok;
}
// No bitmap here is indexed: the palette is always empty (what GDI+ reports for non-indexed images).
GpStatus WINGDIPAPI GdipGetImagePalette(GpImage* image, ColorPalette* palette, INT size) {
    if (!image || !palette || size < (INT)sizeof(ColorPalette)) return InvalidParameter;
    palette->Flags = 0; palette->Count = 0;
    return Ok;
}
GpStatus WINGDIPAPI GdipGetImagePaletteSize(GpImage* image, INT* size) {
    if (!image || !size) return InvalidParameter;
    *size = sizeof(ColorPalette);
    return Ok;
}

GpStatus WINGDIPAPI GdipGetImageGraphicsContext(GpImage* image, GpGraphics** graphics) {
    if (!image || !graphics) return InvalidParameter;
    *graphics = (GpGraphics*)new Gfx{(Bmp*)image, NULL, InterpolationModeBilinear};
    return Ok;
}
GpStatus WINGDIPAPI GdipCreateFromHDC(HDC hdc, GpGraphics** graphics) {
    if (!hdc || !graphics) return InvalidParameter;
    *graphics = (GpGraphics*)new Gfx{NULL, hdc, InterpolationModeBilinear};
    return Ok;
}
GpStatus WINGDIPAPI GdipDeleteGraphics(GpGraphics* graphics) {
    if (!graphics) return InvalidParameter;
    delete (Gfx*)graphics;
    return Ok;
}
GpStatus WINGDIPAPI GdipSetInterpolationMode(GpGraphics* graphics, InterpolationMode mode) {
    if (!graphics || mode < InterpolationModeDefault || mode > InterpolationModeHighQualityBicubic) return InvalidParameter;
    ((Gfx*)graphics)->mode = mode;
    return Ok;
}

// SourceOver with pixel centres mapped like GDI+ (PixelOffsetModeNone ignored): NearestNeighbor samples
// the nearest texel, every other mode is bilinear on premultiplied colour. Negative sizes mirror.
GpStatus WINGDIPAPI GdipDrawImageRectI(GpGraphics* graphics, GpImage* image, INT x, INT y, INT width, INT height) {
    Gfx* g = (Gfx*)graphics;
    Bmp* s = (Bmp*)image;
    if (!g || !s) return InvalidParameter;
    Surface d;
    if (g->bmp) d = Surface{g->bmp->scan0, g->bmp->stride, g->bmp->w, g->bmp->h, g->bmp->fmt};
    else if (!dcSurface(g->dc, d)) return Ok;   // screen DC or no DIB selected: nothing to draw into
    else if (d.fmt == F_BGRA) d.fmt = F_BGRX;   // GDI+ treats an HDC as opaque RGB
    if (!width || !height) return Ok;

    int sw = s->w, sh = s->h;
    // ponytail: the whole source is premultiplied into floats (16 bytes/pixel) per call; fine for UI images,
    // restrict to the sampled source rectangle if large images are drawn every frame.
    std::vector<float> p((size_t)sw * sh * 4);   // premultiplied A,R,G,B
    std::vector<uint32_t> srow(sw), drow(d.w);
    for (int yy = 0; yy < sh; yy++) {
        toArgb(s->fmt, s->row(yy), srow.data(), sw);
        for (int xx = 0; xx < sw; xx++) {
            uint32_t v = srow[xx]; float a = (float)(v >> 24), k = a / 255.0f;
            float* q = &p[((size_t)yy * sw + xx) * 4];
            q[0] = a; q[1] = (v >> 16 & 0xFF) * k; q[2] = (v >> 8 & 0xFF) * k; q[3] = (v & 0xFF) * k;
        }
    }
    int x0 = (std::max)(0, (std::min)(x, x + width)), x1 = (std::min)(d.w, (std::max)(x, x + width));
    int y0 = (std::max)(0, (std::min)(y, y + height)), y1 = (std::min)(d.h, (std::max)(y, y + height));
    float kx = (float)sw / width, ky = (float)sh / height;
    bool nearest = g->mode == InterpolationModeNearestNeighbor;
    auto clampi = [](int v, int n) { return v < 0 ? 0 : v >= n ? n - 1 : v; };
    for (int dy = y0; dy < y1 && x0 < x1; dy++) {   // only the covered span is converted and written back
        uint8_t* drowp = d.row0 + dy * d.stride + (size_t)x0 * bpp(d.fmt) / 8;
        toArgb(d.fmt, drowp, drow.data(), x1 - x0);
        float fy = (dy + 0.5f - y) * ky;
        for (int dx = x0; dx < x1; dx++) {
            float fx = (dx + 0.5f - x) * kx, c[4];
            if (nearest) {
                const float* q = &p[((size_t)clampi((int)floorf(fy), sh) * sw + clampi((int)floorf(fx), sw)) * 4];
                memcpy(c, q, sizeof c);
            } else {
                float bx = fx - 0.5f, by = fy - 0.5f, fx0 = floorf(bx), fy0 = floorf(by), tx = bx - fx0, ty = by - fy0;
                int ax = clampi((int)fx0, sw), axx = clampi((int)fx0 + 1, sw), ay = clampi((int)fy0, sh), ayy = clampi((int)fy0 + 1, sh);
                const float *q00 = &p[((size_t)ay * sw + ax) * 4], *q10 = &p[((size_t)ay * sw + axx) * 4];
                const float *q01 = &p[((size_t)ayy * sw + ax) * 4], *q11 = &p[((size_t)ayy * sw + axx) * 4];
                for (int i = 0; i < 4; i++)
                    c[i] = (q00[i] * (1 - tx) + q10[i] * tx) * (1 - ty) + (q01[i] * (1 - tx) + q11[i] * tx) * ty;
            }
            uint32_t dv = drow[dx - x0];
            float da = (float)(dv >> 24), ia = 1.0f - c[0] / 255.0f, keep = da / 255.0f * ia;
            float oa = c[0] + da * ia;
            uint32_t o = (uint32_t)(oa + 0.5f) << 24;
            for (int i = 1; i < 4; i++) {
                int sh8 = 24 - 8 * i;
                float pc = c[i] + (dv >> sh8 & 0xFF) * keep;          // premultiplied result
                float v = oa > 0.0f ? pc * 255.0f / oa : 0.0f;
                int iv = (int)(v + 0.5f);
                o |= (uint32_t)(iv < 0 ? 0 : iv > 255 ? 255 : iv) << sh8;
            }
            drow[dx - x0] = o;
        }
        fromArgb(d.fmt, drow.data(), drowp, x1 - x0);
    }
    return Ok;
}
GpStatus WINGDIPAPI GdipDrawImageI(GpGraphics* graphics, GpImage* image, INT x, INT y) {
    if (!graphics || !image) return InvalidParameter;
    return GdipDrawImageRectI(graphics, image, x, y, ((Bmp*)image)->w, ((Bmp*)image)->h);
}

} // namespace DllExports
} // namespace Gdiplus
