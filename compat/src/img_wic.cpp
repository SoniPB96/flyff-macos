// img package: Windows Imaging Component subset - CLSID_WICImagingFactory(2) and the decoder CLSIDs (reached
// through CoCreateInstance, see ff_img_CoCreateInstance below), decoders/frames, format converter, IWICBitmap,
// WICConvertBitmapSource. Decoding by stb_image (img_core.cpp); pixels live in WIC's byte layouts (ffimg::Fmt).
#include "img_internal.h"
#include <atomic>

using namespace ffimg;

namespace {

struct FmtGuid { const GUID* g; Fmt f; };
const FmtGuid kFormats[] = {
    {&GUID_WICPixelFormat32bppBGRA, F_BGRA},   {&GUID_WICPixelFormat32bppPBGRA, F_PBGRA},
    {&GUID_WICPixelFormat32bppBGR, F_BGRX},    {&GUID_WICPixelFormat24bppBGR, F_BGR},
    {&GUID_WICPixelFormat24bppRGB, F_RGB},     {&GUID_WICPixelFormat32bppRGBA, F_RGBA},
    {&GUID_WICPixelFormat32bppPRGBA, F_PRGBA}, {&GUID_WICPixelFormat32bppRGB, F_RGBX},
    {&GUID_WICPixelFormat16bppBGR555, F_555},  {&GUID_WICPixelFormat16bppBGR565, F_565},
    {&GUID_WICPixelFormat16bppBGRA5551, F_1555}, {&GUID_WICPixelFormat8bppGray, F_GRAY8},
};
Fmt fmtOf(REFGUID g) {
    for (const FmtGuid& e : kFormats) if (*e.g == g) return e.f;
    return F_NONE;
}
UINT rowBytes(int w, Fmt f) { return (UINT)(((int64_t)w * bpp(f) + 7) / 8); }
UINT alignedStride(int w, Fmt f) { return (UINT)((((int64_t)w * bpp(f) + 31) / 32) * 4); }

const GUID& containerGuid(Container c) {
    switch (c) {
    case C_PNG: return GUID_ContainerFormatPng;
    case C_JPEG: return GUID_ContainerFormatJpeg;
    case C_BMP: return GUID_ContainerFormatBmp;
    case C_GIF: return GUID_ContainerFormatGif;
    default: return GUID_NULL;   // TGA: WIC has no container GUID (and no TGA codec) for it
    }
}

// Pixels of a WIC bitmap source, top-down.
struct Pix {
    int w = 0, h = 0; Fmt fmt = F_NONE; GUID guid = GUID_NULL; UINT stride = 0; std::vector<uint8_t> data;
    void alloc(int ww, int hh, REFGUID g) {
        w = ww; h = hh; guid = g; fmt = fmtOf(g); stride = alignedStride(w, fmt);
        data.assign((size_t)stride * h, 0);
    }
};

// Validates an IWICBitmapSource::CopyPixels request; r = the rectangle to copy.
HRESULT checkCopy(UINT w, UINT h, Fmt f, const WICRect* prc, UINT stride, UINT size, BYTE* buf, WICRect& r) {
    r = prc ? *prc : WICRect{0, 0, (INT)w, (INT)h};
    if (!buf) return E_INVALIDARG;
    if (r.X < 0 || r.Y < 0 || r.Width < 0 || r.Height < 0 || (int64_t)r.X + r.Width > w || (int64_t)r.Y + r.Height > h) return E_INVALIDARG;
    UINT row = rowBytes(r.Width, f);
    if (stride < row) return E_INVALIDARG;
    if (r.Height && size < (uint64_t)stride * (r.Height - 1) + row) return WINCODEC_ERR_INSUFFICIENTBUFFER;
    return S_OK;
}
HRESULT copyPix(const Pix& p, const WICRect* prc, UINT stride, UINT size, BYTE* buf) {
    WICRect r;
    HRESULT hr = checkCopy(p.w, p.h, p.fmt, prc, stride, size, buf, r);
    if (FAILED(hr)) return hr;
    UINT row = rowBytes(r.Width, p.fmt);
    for (int y = 0; y < r.Height; y++)
        memcpy(buf + (size_t)y * stride, &p.data[(size_t)(r.Y + y) * p.stride + (size_t)r.X * bpp(p.fmt) / 8], row);
    return S_OK;
}

template <class I> struct Unk : I {
    std::atomic<ULONG> ref{1};
    virtual ~Unk() {}
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG r = --ref; if (!r) delete this; return r; }
    HRESULT qi(REFIID iid, void** out, std::initializer_list<GUID> ids) {
        if (!out) return E_POINTER;
        *out = NULL;
        if (iid != IID_IUnknown && std::find(ids.begin(), ids.end(), iid) == ids.end()) return E_NOINTERFACE;
        *out = static_cast<I*>(this);
        AddRef();
        return S_OK;
    }
};

// IWICBitmapSource over a Pix (frames and IWICBitmap).
template <class I> struct PixSource : Unk<I> {
    std::shared_ptr<Pix> px; double dpiX = 96.0, dpiY = 96.0;
    HRESULT STDMETHODCALLTYPE GetSize(UINT* w, UINT* h) override {
        if (!w || !h) return E_INVALIDARG;
        *w = px->w; *h = px->h;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelFormat(WICPixelFormatGUID* g) override {
        if (!g) return E_INVALIDARG;
        *g = px->guid;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetResolution(double* x, double* y) override {
        if (!x || !y) return E_INVALIDARG;
        *x = dpiX; *y = dpiY;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CopyPalette(IWICPalette*) override { return WINCODEC_ERR_PALETTEUNAVAILABLE; }
    HRESULT STDMETHODCALLTYPE CopyPixels(const WICRect* prc, UINT stride, UINT size, BYTE* buf) override {
        return copyPix(*px, prc, stride, size, buf);
    }
};

struct Frame : PixSource<IWICBitmapFrameDecode> {
    explicit Frame(std::shared_ptr<Pix> p) { px = p; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        return qi(iid, out, {IID_IWICBitmapSource, IID_IWICBitmapFrameDecode});
    }
    HRESULT STDMETHODCALLTYPE GetMetadataQueryReader(IWICMetadataQueryReader** r) override {
        if (r) *r = NULL;
        return WINCODEC_ERR_UNSUPPORTEDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE GetColorContexts(UINT, IWICColorContext**, UINT* actual) override {
        if (!actual) return E_INVALIDARG;
        *actual = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetThumbnail(IWICBitmapSource** t) override {
        if (t) *t = NULL;
        return WINCODEC_ERR_CODECNOTHUMBNAIL;
    }
};

struct WicBitmap;
struct BitmapLock : Unk<IWICBitmapLock> {
    WicBitmap* owner; WICRect r; bool write;
    BitmapLock(WicBitmap* o, WICRect rc, bool w);
    ~BitmapLock();
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override { return qi(iid, out, {IID_IWICBitmapLock}); }
    HRESULT STDMETHODCALLTYPE GetSize(UINT* w, UINT* h) override {
        if (!w || !h) return E_INVALIDARG;
        *w = r.Width; *h = r.Height;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStride(UINT* s) override;
    HRESULT STDMETHODCALLTYPE GetDataPointer(UINT* size, WICInProcPointer* data) override;
    HRESULT STDMETHODCALLTYPE GetPixelFormat(WICPixelFormatGUID* g) override;
};

struct WicBitmap : PixSource<IWICBitmap> {
    int readers = 0; bool writer = false;
    WicBitmap() { px = std::make_shared<Pix>(); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        return qi(iid, out, {IID_IWICBitmapSource, IID_IWICBitmap});
    }
    HRESULT STDMETHODCALLTYPE Lock(const WICRect* prc, DWORD flags, IWICBitmapLock** out) override {
        if (!out) return E_INVALIDARG;
        *out = NULL;
        WICRect r = prc ? *prc : WICRect{0, 0, px->w, px->h};
        if (!(flags & (WICBitmapLockRead | WICBitmapLockWrite)) || r.X < 0 || r.Y < 0 || r.Width <= 0 || r.Height <= 0 ||
            r.X + r.Width > px->w || r.Y + r.Height > px->h)
            return E_INVALIDARG;
        bool w = (flags & WICBitmapLockWrite) != 0;
        if (writer || (w && readers)) return WINCODEC_ERR_ALREADYLOCKED;
        *out = new BitmapLock(this, r, w);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetPalette(IWICPalette*) override { return WINCODEC_ERR_UNSUPPORTEDOPERATION; }
    HRESULT STDMETHODCALLTYPE SetResolution(double x, double y) override { dpiX = x; dpiY = y; return S_OK; }
};

BitmapLock::BitmapLock(WicBitmap* o, WICRect rc, bool w) : owner(o), r(rc), write(w) {
    owner->AddRef();
    if (write) owner->writer = true; else owner->readers++;
}
BitmapLock::~BitmapLock() {
    if (write) owner->writer = false; else owner->readers--;
    owner->Release();
}
HRESULT BitmapLock::GetStride(UINT* s) {
    if (!s) return E_INVALIDARG;
    *s = owner->px->stride;
    return S_OK;
}
HRESULT BitmapLock::GetDataPointer(UINT* size, WICInProcPointer* data) {
    if (!size || !data) return E_INVALIDARG;
    const Pix& p = *owner->px;
    *data = (BYTE*)&p.data[(size_t)r.Y * p.stride + (size_t)r.X * bpp(p.fmt) / 8];
    *size = p.stride * (r.Height - 1) + rowBytes(r.Width, p.fmt);
    return S_OK;
}
HRESULT BitmapLock::GetPixelFormat(WICPixelFormatGUID* g) {
    if (!g) return E_INVALIDARG;
    *g = owner->px->guid;
    return S_OK;
}

struct Decoder : Unk<IWICBitmapDecoder> {
    std::shared_ptr<Pix> px; Container cont;
    explicit Decoder(Container c = C_NONE) : cont(c) {}
    HRESULT load(const std::vector<uint8_t>& d) {
        int w, h; bool alpha; std::vector<uint32_t> argb; Container c;
        if (!decode(d.data(), d.size(), w, h, alpha, argb, &c)) return WINCODEC_ERR_COMPONENTNOTFOUND;   // no codec takes it
        auto p = std::make_shared<Pix>();
        p->alloc(w, h, alpha ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat24bppBGR);
        for (int y = 0; y < h; y++) fromArgb(p->fmt, &argb[(size_t)y * w], &p->data[(size_t)y * p->stride], w);
        px = p; cont = c;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override { return qi(iid, out, {IID_IWICBitmapDecoder}); }
    HRESULT STDMETHODCALLTYPE QueryCapability(IStream* s, DWORD* cap) override {
        if (!s || !cap) return E_INVALIDARG;
        LARGE_INTEGER zero = {}; ULARGE_INTEGER at = {};
        std::vector<uint8_t> d;
        s->Seek(zero, STREAM_SEEK_CUR, &at);
        bool ok = readStream(s, d) && Decoder().load(d) == S_OK;
        LARGE_INTEGER back; back.QuadPart = (LONGLONG)at.QuadPart;
        s->Seek(back, STREAM_SEEK_SET, NULL);
        *cap = ok ? WICBitmapDecoderCapabilityCanDecodeAllImages : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Initialize(IStream* s, WICDecodeOptions) override {
        std::vector<uint8_t> d;
        if (!s) return E_INVALIDARG;
        if (px) return WINCODEC_ERR_WRONGSTATE;
        return readStream(s, d) ? load(d) : WINCODEC_ERR_STREAMREAD;
    }
    HRESULT STDMETHODCALLTYPE GetContainerFormat(GUID* g) override {
        if (!g) return E_INVALIDARG;
        if (cont == C_NONE) return WINCODEC_ERR_NOTINITIALIZED;
        *g = containerGuid(cont);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDecoderInfo(IWICBitmapDecoderInfo** i) override { if (i) *i = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CopyPalette(IWICPalette*) override { return WINCODEC_ERR_PALETTEUNAVAILABLE; }
    HRESULT STDMETHODCALLTYPE GetMetadataQueryReader(IWICMetadataQueryReader** r) override {
        if (r) *r = NULL;
        return WINCODEC_ERR_UNSUPPORTEDOPERATION;
    }
    HRESULT STDMETHODCALLTYPE GetPreview(IWICBitmapSource** s) override { if (s) *s = NULL; return WINCODEC_ERR_UNSUPPORTEDOPERATION; }
    HRESULT STDMETHODCALLTYPE GetColorContexts(UINT, IWICColorContext**, UINT* actual) override {
        if (!actual) return E_INVALIDARG;
        *actual = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetThumbnail(IWICBitmapSource** t) override { if (t) *t = NULL; return WINCODEC_ERR_CODECNOTHUMBNAIL; }
    // ponytail: one frame (an animated GIF shows its first frame); stbi_load_gif_from_memory if frames are ever needed.
    HRESULT STDMETHODCALLTYPE GetFrameCount(UINT* n) override {
        if (!n) return E_INVALIDARG;
        if (!px) return WINCODEC_ERR_NOTINITIALIZED;
        *n = 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetFrame(UINT index, IWICBitmapFrameDecode** out) override {
        if (!out) return E_INVALIDARG;
        *out = NULL;
        if (!px) return WINCODEC_ERR_NOTINITIALIZED;
        if (index) return WINCODEC_ERR_FRAMEMISSING;
        *out = new Frame(px);
        return S_OK;
    }
};

struct Converter : Unk<IWICFormatConverter> {
    IWICBitmapSource* src = NULL; Fmt sf = F_NONE, df = F_NONE; GUID dg = GUID_NULL;
    ~Converter() { if (src) src->Release(); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        return qi(iid, out, {IID_IWICBitmapSource, IID_IWICFormatConverter});
    }
    HRESULT STDMETHODCALLTYPE GetSize(UINT* w, UINT* h) override { return src ? src->GetSize(w, h) : WINCODEC_ERR_NOTINITIALIZED; }
    HRESULT STDMETHODCALLTYPE GetPixelFormat(WICPixelFormatGUID* g) override {
        if (!g) return E_INVALIDARG;
        if (!src) return WINCODEC_ERR_NOTINITIALIZED;
        *g = dg;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetResolution(double* x, double* y) override {
        return src ? src->GetResolution(x, y) : WINCODEC_ERR_NOTINITIALIZED;
    }
    HRESULT STDMETHODCALLTYPE CopyPalette(IWICPalette*) override { return WINCODEC_ERR_PALETTEUNAVAILABLE; }
    HRESULT STDMETHODCALLTYPE CopyPixels(const WICRect* prc, UINT stride, UINT size, BYTE* buf) override {
        if (!src) return WINCODEC_ERR_NOTINITIALIZED;
        UINT w = 0, h = 0;
        HRESULT hr = src->GetSize(&w, &h);
        WICRect r;
        if (SUCCEEDED(hr)) hr = checkCopy(w, h, df, prc, stride, size, buf, r);
        if (FAILED(hr) || !r.Width || !r.Height) return hr;
        UINT ts = rowBytes(r.Width, sf);
        std::vector<uint8_t> tmp((size_t)ts * r.Height);
        if (FAILED(hr = src->CopyPixels(&r, ts, (UINT)tmp.size(), tmp.data()))) return hr;
        std::vector<uint32_t> argb(r.Width);
        for (int y = 0; y < r.Height; y++) {
            toArgb(sf, &tmp[(size_t)y * ts], argb.data(), r.Width);
            fromArgb(df, argb.data(), buf + (size_t)y * stride, r.Width);
        }
        return S_OK;
    }
    // Dither, palette and alpha threshold only matter for indexed targets, which are not supported.
    HRESULT STDMETHODCALLTYPE Initialize(IWICBitmapSource* s, REFWICPixelFormatGUID dst, WICBitmapDitherType, IWICPalette*,
                                         double, WICBitmapPaletteType) override {
        GUID sg;
        if (!s) return E_INVALIDARG;
        if (src) return WINCODEC_ERR_WRONGSTATE;
        HRESULT hr = s->GetPixelFormat(&sg);
        if (FAILED(hr)) return hr;
        if (!fmtOf(sg) || !fmtOf(dst)) return WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
        src = s; src->AddRef();
        sf = fmtOf(sg); df = fmtOf(dst); dg = dst;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CanConvert(REFWICPixelFormatGUID a, REFWICPixelFormatGUID b, BOOL* can) override {
        if (!can) return E_INVALIDARG;
        *can = fmtOf(a) && fmtOf(b);
        return S_OK;
    }
};

HRESULT decoderFrom(std::vector<uint8_t>& d, IWICBitmapDecoder** out) {
    Decoder* dec = new Decoder();
    HRESULT hr = dec->load(d);
    if (FAILED(hr)) { dec->Release(); return hr; }
    *out = dec;
    return S_OK;
}

struct Factory : Unk<IWICImagingFactory2> {
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override {
        return qi(iid, out, {IID_IWICImagingFactory, IID_IWICImagingFactory2});
    }
    HRESULT STDMETHODCALLTYPE CreateDecoderFromFilename(LPCWSTR name, const GUID*, DWORD, WICDecodeOptions, IWICBitmapDecoder** out) override {
        std::vector<uint8_t> d;
        if (!name || !out) return E_INVALIDARG;
        *out = NULL;
        if (!readFileW(name, d)) return (HRESULT)0x80070002;   // HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
        return decoderFrom(d, out);
    }
    HRESULT STDMETHODCALLTYPE CreateDecoderFromStream(IStream* s, const GUID*, WICDecodeOptions, IWICBitmapDecoder** out) override {
        std::vector<uint8_t> d;
        if (!s || !out) return E_INVALIDARG;
        *out = NULL;
        if (!readStream(s, d)) return WINCODEC_ERR_STREAMREAD;
        return decoderFrom(d, out);
    }
    HRESULT STDMETHODCALLTYPE CreateDecoderFromFileHandle(ULONG_PTR file, const GUID*, WICDecodeOptions, IWICBitmapDecoder** out) override {
        if (!file || !out) return E_INVALIDARG;
        *out = NULL;
        HANDLE f = (HANDLE)file;
        std::vector<uint8_t> d(GetFileSize(f, NULL));
        DWORD got = 0;
        SetFilePointer(f, 0, NULL, FILE_BEGIN);
        if (d.empty() || !ReadFile(f, d.data(), (DWORD)d.size(), &got, NULL)) return WINCODEC_ERR_STREAMREAD;
        d.resize(got);
        return decoderFrom(d, out);
    }
    HRESULT STDMETHODCALLTYPE CreateComponentInfo(REFCLSID, IWICComponentInfo** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateDecoder(REFGUID container, const GUID*, IWICBitmapDecoder** out) override {
        if (!out) return E_INVALIDARG;
        *out = NULL;
        Container c = container == GUID_ContainerFormatPng ? C_PNG : container == GUID_ContainerFormatJpeg ? C_JPEG
                    : container == GUID_ContainerFormatBmp ? C_BMP : container == GUID_ContainerFormatGif ? C_GIF : C_NONE;
        if (c == C_NONE) return WINCODEC_ERR_COMPONENTNOTFOUND;
        *out = new Decoder(c);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateEncoder(REFGUID, const GUID*, IWICBitmapEncoder** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreatePalette(IWICPalette** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateFormatConverter(IWICFormatConverter** out) override {
        if (!out) return E_INVALIDARG;
        *out = new Converter();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateBitmapScaler(IWICBitmapScaler** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapClipper(IWICBitmapClipper** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmapFlipRotator(IWICBitmapFlipRotator** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateStream(IWICStream** out) override {
        if (!out) return E_INVALIDARG;
        *out = newWicStream();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateColorContext(IWICColorContext** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateColorTransformer(IWICColorTransform** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateBitmap(UINT w, UINT h, REFWICPixelFormatGUID fmt, WICBitmapCreateCacheOption, IWICBitmap** out) override {
        if (!out) return E_INVALIDARG;
        *out = NULL;
        if (!w || !h || w > 0x7FFF || h > 0x7FFF) return E_INVALIDARG;
        if (!fmtOf(fmt)) return WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
        WicBitmap* b = new WicBitmap();
        b->px->alloc(w, h, fmt);
        *out = b;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromSource(IWICBitmapSource* s, WICBitmapCreateCacheOption, IWICBitmap** out) override {
        UINT w = 0, h = 0;
        if (!s || !out) return E_INVALIDARG;
        *out = NULL;
        HRESULT hr = s->GetSize(&w, &h);
        return FAILED(hr) ? hr : CreateBitmapFromSourceRect(s, 0, 0, w, h, out);
    }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromSourceRect(IWICBitmapSource* s, UINT x, UINT y, UINT w, UINT h, IWICBitmap** out) override {
        GUID g;
        if (!s || !out) return E_INVALIDARG;
        *out = NULL;
        HRESULT hr = s->GetPixelFormat(&g);
        if (FAILED(hr)) return hr;
        if (!fmtOf(g)) return WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
        if (!w || !h || w > 0x7FFF || h > 0x7FFF) return E_INVALIDARG;
        WicBitmap* b = new WicBitmap();
        b->px->alloc(w, h, g);
        WICRect r = {(INT)x, (INT)y, (INT)w, (INT)h};
        hr = s->CopyPixels(&r, b->px->stride, (UINT)b->px->data.size(), b->px->data.data());
        if (SUCCEEDED(hr)) hr = s->GetResolution(&b->dpiX, &b->dpiY);
        if (FAILED(hr)) { b->Release(); return hr; }
        *out = b;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromMemory(UINT w, UINT h, REFWICPixelFormatGUID fmt, UINT stride, UINT size, BYTE* buf,
                                                     IWICBitmap** out) override {
        if (!out || !buf) return E_INVALIDARG;
        *out = NULL;
        Fmt f = fmtOf(fmt);
        if (!f) return WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
        if (!w || !h || w > 0x7FFF || h > 0x7FFF || stride < rowBytes(w, f)) return E_INVALIDARG;
        if (size < (uint64_t)stride * (h - 1) + rowBytes(w, f)) return WINCODEC_ERR_INSUFFICIENTBUFFER;
        WicBitmap* b = new WicBitmap();
        b->px->alloc(w, h, fmt);
        for (UINT y = 0; y < h; y++) memcpy(&b->px->data[(size_t)y * b->px->stride], buf + (size_t)y * stride, rowBytes(w, f));
        *out = b;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromHBITMAP(HBITMAP, HPALETTE, WICBitmapAlphaChannelOption, IWICBitmap** o) override {
        if (o) *o = NULL;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE CreateBitmapFromHICON(HICON, IWICBitmap** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateComponentEnumerator(DWORD, DWORD, IEnumUnknown** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateFastMetadataEncoderFromDecoder(IWICBitmapDecoder*, IWICFastMetadataEncoder** o) override {
        if (o) *o = NULL;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE CreateFastMetadataEncoderFromFrameDecode(IWICBitmapFrameDecode*, IWICFastMetadataEncoder** o) override {
        if (o) *o = NULL;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE CreateQueryWriter(REFGUID, const GUID*, IWICMetadataQueryWriter** o) override { if (o) *o = NULL; return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CreateQueryWriterFromReader(IWICMetadataQueryReader*, const GUID*, IWICMetadataQueryWriter** o) override {
        if (o) *o = NULL;
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE CreateImageEncoder(ID2D1Device*, IWICImageEncoder** o) override { if (o) *o = NULL; return E_NOTIMPL; }
};

} // namespace

extern "C" HRESULT WINAPI WICConvertBitmapSource(REFWICPixelFormatGUID dstFormat, IWICBitmapSource* src, IWICBitmapSource** out) {
    GUID sg;
    if (!src || !out) return E_INVALIDARG;
    *out = NULL;
    HRESULT hr = src->GetPixelFormat(&sg);
    if (FAILED(hr)) return hr;
    if (sg == dstFormat) { src->AddRef(); *out = src; return S_OK; }
    Converter* c = new Converter();
    hr = c->Initialize(src, dstFormat, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) { c->Release(); return hr; }
    *out = c;
    return S_OK;
}

// Called by CoCreateInstance (kernel_crt.cpp holds a weak fallback that returns REGDB_E_CLASSNOTREG).
extern "C" HRESULT ff_img_CoCreateInstance(REFCLSID clsid, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    *out = NULL;
    IUnknown* o;
    if (clsid == CLSID_WICImagingFactory || clsid == CLSID_WICImagingFactory2) o = static_cast<IWICImagingFactory2*>(new Factory());
    else if (clsid == CLSID_WICPngDecoder || clsid == CLSID_WICPngDecoder2) o = new Decoder(C_PNG);
    else if (clsid == CLSID_WICJpegDecoder) o = new Decoder(C_JPEG);
    else if (clsid == CLSID_WICBmpDecoder) o = new Decoder(C_BMP);
    else if (clsid == CLSID_WICGifDecoder) o = new Decoder(C_GIF);
    else return REGDB_E_CLASSNOTREG;
    HRESULT hr = o->QueryInterface(iid, out);
    o->Release();
    return hr;
}
