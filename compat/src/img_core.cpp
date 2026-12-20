// img package, shared part: pixel formats, stb_image decoding, file/stream reading, access to the port's DIB
// sections, the ole32 HGLOBAL stream (also the IWICStream) and msimg32 AlphaBlend/TransparentBlt.
#include "img_internal.h"
#include <atomic>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_GIF
#include "stb_image.h"

namespace ffimg {

// ================================================================= pixel formats
int bpp(Fmt f) {
    switch (f) {
    case F_BGRA: case F_PBGRA: case F_BGRX: case F_RGBA: case F_PRGBA: case F_RGBX: return 32;
    case F_BGR: case F_RGB: return 24;
    case F_555: case F_565: case F_1555: return 16;
    case F_GRAY8: return 8;
    default: return 0;
    }
}
static inline uint32_t pack(uint32_t a, uint32_t r, uint32_t g, uint32_t b) { return a << 24 | r << 16 | g << 8 | b; }
static inline uint32_t swapRB(uint32_t v) { return (v & 0xFF00FF00u) | (v >> 16 & 0xFF) | (v & 0xFF) << 16; }
static inline uint32_t unpremul(uint32_t v) {
    uint32_t a = v >> 24;
    if (a == 255) return v;
    if (a == 0) return 0;
    auto c = [&](int s) { uint32_t x = ((v >> s & 0xFF) * 255 + a / 2) / a; return (x > 255 ? 255 : x) << s; };
    return a << 24 | c(16) | c(8) | c(0);
}
static inline uint32_t premul(uint32_t v) {
    uint32_t a = v >> 24;
    if (a == 255) return v;
    auto c = [&](int s) { return (((v >> s & 0xFF) * a + 127) / 255) << s; };
    return a << 24 | c(16) | c(8) | c(0);
}
static inline uint32_t x5(uint32_t v) { return v << 3 | v >> 2; }
static inline uint32_t x6(uint32_t v) { return v << 2 | v >> 4; }

void toArgb(Fmt f, const uint8_t* s, uint32_t* d, int n) {
    for (int i = 0; i < n; i++) {
        uint32_t v32 = 0; uint16_t v16 = 0;
        if (bpp(f) == 32) memcpy(&v32, s + i * 4, 4);
        if (bpp(f) == 16) memcpy(&v16, s + i * 2, 2);
        const uint8_t* p = s + i * 3;
        switch (f) {
        case F_BGRA: d[i] = v32; break;
        case F_PBGRA: d[i] = unpremul(v32); break;
        case F_BGRX: d[i] = v32 | 0xFF000000u; break;
        case F_RGBA: d[i] = swapRB(v32); break;
        case F_PRGBA: d[i] = unpremul(swapRB(v32)); break;
        case F_RGBX: d[i] = swapRB(v32) | 0xFF000000u; break;
        case F_BGR: d[i] = pack(255, p[2], p[1], p[0]); break;
        case F_RGB: d[i] = pack(255, p[0], p[1], p[2]); break;
        case F_555: d[i] = pack(255, x5(v16 >> 10 & 31), x5(v16 >> 5 & 31), x5(v16 & 31)); break;
        case F_565: d[i] = pack(255, x5(v16 >> 11), x6(v16 >> 5 & 63), x5(v16 & 31)); break;
        case F_1555: d[i] = pack(v16 & 0x8000 ? 255 : 0, x5(v16 >> 10 & 31), x5(v16 >> 5 & 31), x5(v16 & 31)); break;
        case F_GRAY8: d[i] = pack(255, s[i], s[i], s[i]); break;
        default: d[i] = 0; break;
        }
    }
}
void fromArgb(Fmt f, const uint32_t* s, uint8_t* d, int n) {
    for (int i = 0; i < n; i++) {
        uint32_t v = s[i], a = v >> 24, r = v >> 16 & 0xFF, g = v >> 8 & 0xFF, b = v & 0xFF;
        uint32_t o32 = 0; uint16_t o16 = 0;
        uint8_t* p = d + i * 3;
        switch (f) {
        case F_BGRA: o32 = v; break;
        case F_PBGRA: o32 = premul(v); break;
        case F_BGRX: o32 = v | 0xFF000000u; break;
        case F_RGBA: o32 = swapRB(v); break;
        case F_PRGBA: o32 = swapRB(premul(v)); break;
        case F_RGBX: o32 = swapRB(v) | 0xFF000000u; break;
        case F_BGR: p[0] = b; p[1] = g; p[2] = r; break;
        case F_RGB: p[0] = r; p[1] = g; p[2] = b; break;
        case F_555: o16 = (uint16_t)((r >> 3) << 10 | (g >> 3) << 5 | b >> 3); break;
        case F_565: o16 = (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); break;
        case F_1555: o16 = (uint16_t)((a >= 128 ? 0x8000 : 0) | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3); break;
        case F_GRAY8: d[i] = (uint8_t)((r * 299 + g * 587 + b * 114 + 500) / 1000); break;
        default: break;
        }
        if (bpp(f) == 32) memcpy(d + i * 4, &o32, 4);
        if (bpp(f) == 16) memcpy(d + i * 2, &o16, 2);
    }
}

// ================================================================= decoding / reading
bool decode(const uint8_t* data, size_t n, int& w, int& h, bool& hasAlpha, std::vector<uint32_t>& argb, Container* c) {
    if (!data || n < 4 || n > 0x7FFFFFFF) return false;
    int comp = 0;
    uint8_t* px = stbi_load_from_memory(data, (int)n, &w, &h, &comp, 4);
    if (!px) return false;
    hasAlpha = comp == 2 || comp == 4;
    argb.resize((size_t)w * h);
    for (size_t i = 0; i < argb.size(); i++) argb[i] = pack(px[i * 4 + 3], px[i * 4], px[i * 4 + 1], px[i * 4 + 2]);
    stbi_image_free(px);
    if (c) {
        *c = data[0] == 0x89 && data[1] == 'P' ? C_PNG : data[0] == 0xFF && data[1] == 0xD8 ? C_JPEG
           : data[0] == 'B' && data[1] == 'M' ? C_BMP : !memcmp(data, "GIF8", 4) ? C_GIF : C_TGA;
    }
    return true;
}

bool readFileW(const WCHAR* name, std::vector<uint8_t>& out) {
    if (!name) return false;
    std::string u;
    for (; *name; name++) {
        uint32_t c = (uint32_t)*name;
        if (c < 0x80) u += (char)c;
        else if (c < 0x800) { u += (char)(0xC0 | c >> 6); u += (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { u += (char)(0xE0 | c >> 12); u += (char)(0x80 | (c >> 6 & 0x3F)); u += (char)(0x80 | (c & 0x3F)); }
        else { u += (char)(0xF0 | c >> 18); u += (char)(0x80 | (c >> 12 & 0x3F)); u += (char)(0x80 | (c >> 6 & 0x3F)); u += (char)(0x80 | (c & 0x3F)); }
    }
    FILE* f = fopen(u.c_str(), "rb");   // ff_fopen: '\' and drive letters handled
    if (!f) return false;
    out.clear();
    uint8_t buf[65536];
    for (size_t got; (got = fread(buf, 1, sizeof buf, f)) > 0;) out.insert(out.end(), buf, buf + got);
    fclose(f);
    return true;
}

bool readStream(IStream* s, std::vector<uint8_t>& out) {
    if (!s) return false;
    out.clear();
    uint8_t buf[65536];
    for (;;) {
        ULONG got = 0;
        HRESULT hr = s->Read(buf, sizeof buf, &got);
        if (FAILED(hr)) return false;
        if (!got) return true;
        out.insert(out.end(), buf, buf + got);
    }
}

// ================================================================= DIB sections of the port's GDI
bool bitmapSurface(HBITMAP hbm, Surface& s) {
    BITMAP bm;
    if (!hbm || GetObjectA(hbm, sizeof bm, &bm) != (int)sizeof bm || !bm.bmBits) return false;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    if (!GetDIBits(NULL, hbm, 0, 0, NULL, &bi, DIB_RGB_COLORS)) return false;   // query: orientation, compression
    // ponytail: the port's GetDIBits does not report BI_BITFIELDS masks; 16 bpp bitfields are assumed to be 565.
    s.fmt = bm.bmBitsPixel == 32 ? F_BGRA : bm.bmBitsPixel == 24 ? F_BGR
          : bm.bmBitsPixel == 16 ? (bi.bmiHeader.biCompression == BI_BITFIELDS ? F_565 : F_555) : F_NONE;
    if (s.fmt == F_NONE) return false;
    bool topDown = bi.bmiHeader.biHeight < 0;
    s.w = bm.bmWidth; s.h = bm.bmHeight;
    s.stride = topDown ? bm.bmWidthBytes : -(ptrdiff_t)bm.bmWidthBytes;
    s.row0 = (uint8_t*)bm.bmBits + (topDown ? 0 : (size_t)(s.h - 1) * bm.bmWidthBytes);
    return true;
}

bool dcSurface(HDC dc, Surface& s) {
    // ponytail: the port's GDI has no GetCurrentObject; swap a 1x1 probe in and straight back to learn the bitmap.
    // Not atomic against another thread selecting into the same DC (nobody shares DCs across threads here).
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = bi.bmiHeader.biHeight = 1;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void* bits = NULL;
    HBITMAP probe = dc ? CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    HGDIOBJ cur = probe ? SelectObject(dc, probe) : NULL;
    if (cur) SelectObject(dc, cur);
    if (probe) DeleteObject(probe);
    return cur && bitmapSurface((HBITMAP)cur, s);
}

// ================================================================= HGLOBAL / memory stream
struct MemStream : IWICStream {
    std::atomic<ULONG> ref{1};
    bool wic, init, own = false;
    HGLOBAL hg = NULL;        // growable backing (CreateStreamOnHGlobal, WIC file/stream init)
    uint8_t* ext = NULL;      // fixed caller memory (InitializeFromMemory)
    size_t size = 0, pos = 0;
    MemStream(bool w) : wic(w), init(!w) {}
    ~MemStream() { if (own && hg) GlobalFree(hg); }
    uint8_t* data() { return ext ? ext : (uint8_t*)GlobalLock(hg); }
    bool reserve(size_t n) {
        if (ext) return n <= size;
        if (n <= GlobalSize(hg)) return true;
        HGLOBAL nh = hg ? GlobalReAlloc(hg, n, 0) : GlobalAlloc(0, n);
        if (!nh) return false;
        hg = nh;
        return true;
    }
    HRESULT adopt(std::vector<uint8_t>& v) {
        if (init) return WINCODEC_ERR_WRONGSTATE;
        hg = GlobalAlloc(0, v.size()); own = true;
        if (!hg) return E_OUTOFMEMORY;
        memcpy(GlobalLock(hg), v.data(), v.size());
        size = v.size(); pos = 0; init = true;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = NULL;
        if (iid == IID_IUnknown || iid == IID_ISequentialStream || iid == IID_IStream || (wic && iid == IID_IWICStream)) {
            *out = static_cast<IWICStream*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --ref; if (!r) delete this; return r; }

    HRESULT STDMETHODCALLTYPE Read(void* pv, ULONG cb, ULONG* pcbRead) override {
        if (pcbRead) *pcbRead = 0;
        if (!init) return WINCODEC_ERR_NOTINITIALIZED;
        if (!pv) return STG_E_INVALIDPOINTER;
        size_t n = pos < size ? (std::min)((size_t)cb, size - pos) : 0;
        if (n) memcpy(pv, data() + pos, n);
        pos += n;
        if (pcbRead) *pcbRead = (ULONG)n;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Write(const void* pv, ULONG cb, ULONG* pcbWritten) override {
        if (pcbWritten) *pcbWritten = 0;
        if (!init) return WINCODEC_ERR_NOTINITIALIZED;
        if (!pv) return STG_E_INVALIDPOINTER;
        if (!reserve(pos + cb)) return STG_E_MEDIUMFULL;
        memcpy(data() + pos, pv, cb);
        pos += cb;
        if (pos > size) size = pos;
        if (pcbWritten) *pcbWritten = cb;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER move, DWORD origin, ULARGE_INTEGER* newPos) override {
        if (!init) return WINCODEC_ERR_NOTINITIALIZED;
        int64_t base = origin == STREAM_SEEK_SET ? 0 : origin == STREAM_SEEK_CUR ? (int64_t)pos : origin == STREAM_SEEK_END ? (int64_t)size : -1;
        if (base < 0) return STG_E_INVALIDFUNCTION;
        int64_t np = base + move.QuadPart;
        if (np < 0) return STG_E_INVALIDFUNCTION;
        pos = (size_t)np;
        if (newPos) newPos->QuadPart = pos;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER n) override {
        if (!init) return WINCODEC_ERR_NOTINITIALIZED;
        if (!reserve((size_t)n.QuadPart)) return STG_E_MEDIUMFULL;
        size = (size_t)n.QuadPart;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream* dst, ULARGE_INTEGER cb, ULARGE_INTEGER* pRead, ULARGE_INTEGER* pWritten) override {
        if (!init) return WINCODEC_ERR_NOTINITIALIZED;
        if (!dst) return STG_E_INVALIDPOINTER;
        size_t n = pos < size ? (size_t)(std::min)((uint64_t)cb.QuadPart, (uint64_t)(size - pos)) : 0;
        ULONG w = 0;
        HRESULT hr = n ? dst->Write(data() + pos, (ULONG)n, &w) : S_OK;
        pos += n;
        if (pRead) pRead->QuadPart = n;
        if (pWritten) pWritten->QuadPart = w;
        return hr;
    }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return init ? S_OK : WINCODEC_ERR_NOTINITIALIZED; }
    HRESULT STDMETHODCALLTYPE Revert() override { return init ? S_OK : WINCODEC_ERR_NOTINITIALIZED; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return STG_E_INVALIDFUNCTION; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return STG_E_INVALIDFUNCTION; }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG* st, DWORD) override {
        if (!init) return WINCODEC_ERR_NOTINITIALIZED;
        if (!st) return STG_E_INVALIDPOINTER;
        memset(st, 0, sizeof *st);
        st->type = STGTY_STREAM;
        st->cbSize.QuadPart = size;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IStream** out) override { if (out) *out = NULL; return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE InitializeFromIStream(IStream* s) override {
        std::vector<uint8_t> v;
        if (!s) return E_INVALIDARG;
        return readStream(s, v) ? adopt(v) : WINCODEC_ERR_STREAMREAD;
    }
    HRESULT STDMETHODCALLTYPE InitializeFromFilename(LPCWSTR name, DWORD access) override {
        std::vector<uint8_t> v;
        if (access & GENERIC_WRITE) return E_NOTIMPL;   // ponytail: read-only file streams
        return readFileW(name, v) ? adopt(v) : (HRESULT)0x80070002;   // HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
    }
    HRESULT STDMETHODCALLTYPE InitializeFromMemory(WICInProcPointer buf, DWORD n) override {
        if (init) return WINCODEC_ERR_WRONGSTATE;
        if (!buf) return E_INVALIDARG;
        ext = buf; size = n; pos = 0; init = true;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE InitializeFromIStreamRegion(IStream* s, ULARGE_INTEGER off, ULARGE_INTEGER maxSize) override {
        std::vector<uint8_t> v;
        LARGE_INTEGER o; o.QuadPart = (LONGLONG)off.QuadPart;
        if (!s) return E_INVALIDARG;
        if (FAILED(s->Seek(o, STREAM_SEEK_SET, NULL)) || !readStream(s, v)) return WINCODEC_ERR_STREAMREAD;
        if (v.size() > maxSize.QuadPart) v.resize((size_t)maxSize.QuadPart);
        return adopt(v);
    }
};

IWICStream* newWicStream() { return new MemStream(true); }

} // namespace ffimg

using namespace ffimg;

extern "C" HRESULT CreateStreamOnHGlobal(HGLOBAL hGlobal, BOOL fDeleteOnRelease, LPSTREAM* ppstm) {
    if (!ppstm) return E_INVALIDARG;
    *ppstm = NULL;
    MemStream* s = new MemStream(false);
    s->hg = hGlobal ? hGlobal : GlobalAlloc(GMEM_MOVEABLE, 0);
    if (!s->hg) { delete s; return E_OUTOFMEMORY; }
    s->own = fDeleteOnRelease != 0;
    s->size = GlobalSize(s->hg);
    *ppstm = s;
    return S_OK;
}

extern "C" HRESULT GetHGlobalFromStream(LPSTREAM pstm, HGLOBAL* phglobal) {
    MemStream* s = dynamic_cast<MemStream*>(pstm);
    if (phglobal) *phglobal = s && !s->ext ? s->hg : NULL;
    return phglobal && s && !s->ext && s->hg ? S_OK : E_INVALIDARG;
}

// ================================================================= msimg32
// Reads the source rectangle scaled (nearest) to the destination size, then lets `op` merge each pixel
// into the destination. The source is copied first, so source and destination may be the same bitmap.
template <class Op>
static BOOL blt(HDC hdcDest, int xd, int yd, int wd, int hd, HDC hdcSrc, int xs, int ys, int ws, int hs, Op op) {
    Surface D, S;
    if (wd < 0 || hd < 0 || ws < 0 || hs < 0 || !dcSurface(hdcDest, D) || !dcSurface(hdcSrc, S)) return FALSE;
    if (xs < 0 || ys < 0 || xs + ws > S.w || ys + hs > S.h) return FALSE;
    if (!wd || !hd || !ws || !hs) return TRUE;
    std::vector<uint32_t> src((size_t)wd * hd), row((std::max)(S.w, D.w));
    for (int y = 0; y < hd; y++) {
        toArgb(S.fmt, S.row0 + (ys + (int)((int64_t)y * hs / hd)) * S.stride, row.data(), S.w);
        for (int x = 0; x < wd; x++) src[(size_t)y * wd + x] = row[xs + (int)((int64_t)x * ws / wd)];
    }
    int x0 = (std::max)(0, -xd), x1 = (std::min)(wd, D.w - xd);
    for (int y = (std::max)(0, -yd); y < hd && yd + y < D.h; y++) {
        if (x0 >= x1) break;
        uint8_t* p = D.row0 + (yd + y) * D.stride + (size_t)(xd + x0) * bpp(D.fmt) / 8;   // covered span only
        toArgb(D.fmt, p, row.data(), x1 - x0);
        for (int x = x0; x < x1; x++) row[x - x0] = op(src[(size_t)y * wd + x], row[x - x0]);
        fromArgb(D.fmt, row.data(), p, x1 - x0);
    }
    return TRUE;
}

extern "C" BOOL AlphaBlend(HDC hdcDest, int xd, int yd, int wd, int hd, HDC hdcSrc, int xs, int ys, int ws, int hs, BLENDFUNCTION f) {
    if (f.BlendOp != AC_SRC_OVER || f.BlendFlags) return FALSE;
    uint32_t sca = f.SourceConstantAlpha;
    bool perPixel = (f.AlphaFormat & AC_SRC_ALPHA) != 0;
    // 32 bpp pixels are used raw: with AC_SRC_ALPHA the source is premultiplied, as on Windows.
    return blt(hdcDest, xd, yd, wd, hd, hdcSrc, xs, ys, ws, hs, [=](uint32_t s, uint32_t d) {
        uint32_t o = 0;
        if (perPixel) {
            uint32_t sa = ((s >> 24) * sca + 127) / 255;
            for (int sh = 0; sh < 32; sh += 8) {
                uint32_t sc = ((s >> sh & 0xFF) * sca + 127) / 255, dc = d >> sh & 0xFF;
                uint32_t v = sc + (dc * (255 - sa) + 127) / 255;
                o |= (v > 255 ? 255 : v) << sh;
            }
        } else {
            for (int sh = 0; sh < 32; sh += 8)
                o |= (((s >> sh & 0xFF) * sca + (d >> sh & 0xFF) * (255 - sca) + 127) / 255) << sh;
        }
        return o;
    });
}

extern "C" BOOL TransparentBlt(HDC hdcDest, int xd, int yd, int wd, int hd, HDC hdcSrc, int xs, int ys, int ws, int hs, UINT key) {
    uint32_t k = (uint32_t)GetRValue(key) << 16 | (uint32_t)GetGValue(key) << 8 | GetBValue(key);
    return blt(hdcDest, xd, yd, wd, hd, hdcSrc, xs, ys, ws, hs,
               [=](uint32_t s, uint32_t d) { return (s & 0xFFFFFF) == k ? d : s; });
}
