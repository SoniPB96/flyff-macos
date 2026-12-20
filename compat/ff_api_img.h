// Declarations owned by the "img" work package: GDI+ (flat API + Gdiplus:: wrapper classes), WIC, the ole32
// HGLOBAL stream and msimg32 AlphaBlend/TransparentBlt. Names, signatures, constants, GUIDs and class layouts
// follow the Windows SDK (GdiplusFlat.h, GdiplusHeaders.h, wincodec.h, objidl.h, wingdi.h).
// Forwarders: gdiplus.h, wincodec.h, objidl.h. Implementation: compat/src/img_*.cpp. Test: tests/run_img_test.sh.
// Guard every struct/typedef with FF_HAVE_<NAME>. Never write `long` here (see README).
//
// Behaviour notes (macOS port):
//  - Decoding: stb_image (PNG, JPEG, BMP, TGA, GIF first frame). Images with an alpha channel come out as
//    PixelFormat32bppARGB / GUID_WICPixelFormat32bppBGRA, everything else as PixelFormat24bppRGB / 24bppBGR.
//    Palette images are expanded: GetPalette reports Count = 0, indexed pixel formats are never produced.
//  - Resolution is always 96 dpi; DrawImage(img, x, y) draws at the pixel size.
//  - Interpolation: NearestNeighbor = nearest, every other mode = bilinear.
//  - Drawing into an HDC writes into the DIB section selected into a memory DC (32/24/16 bpp); a screen DC
//    (GetDC) has no pixels, so drawing into it succeeds and changes nothing.
#pragma once

// ================================================================= COM helpers / ole32 stream (objidl.h)
#ifndef FF_HAVE_ISEQUALGUID
#define FF_HAVE_ISEQUALGUID
inline int IsEqualGUID(REFGUID a, REFGUID b) { return a == b; }
#define IsEqualIID(a, b) IsEqualGUID(a, b)
#define IsEqualCLSID(a, b) IsEqualGUID(a, b)
#endif

#define STG_E_INVALIDFUNCTION ((HRESULT)0x80030001)
#define STG_E_INVALIDPOINTER ((HRESULT)0x80030009)
#define STG_E_MEDIUMFULL ((HRESULT)0x80030070)
#define STG_E_INVALIDPARAMETER ((HRESULT)0x80030057)
#define STG_E_ACCESSDENIED ((HRESULT)0x80030005)

#ifndef FF_HAVE_ISTREAM
#define FF_HAVE_ISTREAM
typedef struct tagSTATSTG {
    LPOLESTR pwcsName; DWORD type; ULARGE_INTEGER cbSize; FILETIME mtime, ctime, atime;
    DWORD grfMode, grfLocksSupported; CLSID clsid; DWORD grfStateBits, reserved;
} STATSTG;
typedef enum tagSTGTY { STGTY_STORAGE = 1, STGTY_STREAM = 2, STGTY_LOCKBYTES = 3, STGTY_PROPERTY = 4 } STGTY;
typedef enum tagSTREAM_SEEK { STREAM_SEEK_SET = 0, STREAM_SEEK_CUR = 1, STREAM_SEEK_END = 2 } STREAM_SEEK;
typedef enum tagSTATFLAG { STATFLAG_DEFAULT = 0, STATFLAG_NONAME = 1, STATFLAG_NOOPEN = 2 } STATFLAG;
typedef enum tagLOCKTYPE { LOCK_WRITE = 1, LOCK_EXCLUSIVE = 2, LOCK_ONLYONCE = 4 } LOCKTYPE;
DEFINE_GUID(IID_ISequentialStream, 0x0c733a30, 0x2a1c, 0x11ce, 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d)
DEFINE_GUID(IID_IStream, 0x0000000c, 0x0000, 0x0000, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46)
struct ISequentialStream : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Read(void* pv, ULONG cb, ULONG* pcbRead) = 0;
    virtual HRESULT STDMETHODCALLTYPE Write(const void* pv, ULONG cb, ULONG* pcbWritten) = 0;
};
struct IStream : public ISequentialStream {
    virtual HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER* plibNewPosition) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER libNewSize) = 0;
    virtual HRESULT STDMETHODCALLTYPE CopyTo(IStream* pstm, ULARGE_INTEGER cb, ULARGE_INTEGER* pcbRead, ULARGE_INTEGER* pcbWritten) = 0;
    virtual HRESULT STDMETHODCALLTYPE Commit(DWORD grfCommitFlags) = 0;
    virtual HRESULT STDMETHODCALLTYPE Revert() = 0;
    virtual HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER libOffset, ULARGE_INTEGER cb, DWORD dwLockType) = 0;
    virtual HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER libOffset, ULARGE_INTEGER cb, DWORD dwLockType) = 0;
    virtual HRESULT STDMETHODCALLTYPE Stat(STATSTG* pstatstg, DWORD grfStatFlag) = 0;
    virtual HRESULT STDMETHODCALLTYPE Clone(IStream** ppstm) = 0;
};
DECLARE_UUIDOF_HELPER(ISequentialStream, 0x0c733a30, 0x2a1c, 0x11ce, 0xad, 0xe5, 0x00, 0xaa, 0x00, 0x44, 0x77, 0x3d)
DECLARE_UUIDOF_HELPER(IStream, 0x0000000c, 0x0000, 0x0000, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46)
#endif
struct IEnumUnknown;

// The stream reads/writes the HGLOBAL in place and grows it with GlobalReAlloc. ponytail: in this port
// GlobalReAlloc may move the block, so after a write past the end only GetHGlobalFromStream's handle is valid.
// Clone is not implemented (E_NOTIMPL).
extern "C" HRESULT CreateStreamOnHGlobal(HGLOBAL hGlobal, BOOL fDeleteOnRelease, LPSTREAM* ppstm);
extern "C" HRESULT GetHGlobalFromStream(LPSTREAM pstm, HGLOBAL* phglobal);

// ================================================================= msimg32 (wingdi.h)
#ifndef FF_HAVE_BLENDFUNCTION
#define FF_HAVE_BLENDFUNCTION
typedef struct _BLENDFUNCTION { BYTE BlendOp, BlendFlags, SourceConstantAlpha, AlphaFormat; } BLENDFUNCTION, *PBLENDFUNCTION;
#endif
#define AC_SRC_OVER 0x00
#define AC_SRC_ALPHA 0x01
// Both DCs must be memory DCs with a 32/24/16 bpp DIB section selected. Stretching is nearest-neighbour.
extern "C" BOOL AlphaBlend(HDC hdcDest, int xoriginDest, int yoriginDest, int wDest, int hDest, HDC hdcSrc,
                           int xoriginSrc, int yoriginSrc, int wSrc, int hSrc, BLENDFUNCTION ftn);
extern "C" BOOL TransparentBlt(HDC hdcDest, int xoriginDest, int yoriginDest, int wDest, int hDest, HDC hdcSrc,
                               int xoriginSrc, int yoriginSrc, int wSrc, int hSrc, UINT crTransparent);

// ================================================================= GDI+
#ifndef FF_HAVE_GDIPLUS
#define FF_HAVE_GDIPLUS
#define WINGDIPAPI
#define GDIPCONST const
#define GDIPVER 0x0100

// pixel formats (GdiPlusPixelFormats.h)
#define PixelFormatIndexed 0x00010000
#define PixelFormatGDI 0x00020000
#define PixelFormatAlpha 0x00040000
#define PixelFormatPAlpha 0x00080000
#define PixelFormatExtended 0x00100000
#define PixelFormatCanonical 0x00200000
#define PixelFormatUndefined 0
#define PixelFormatDontCare 0
#define PixelFormat1bppIndexed (1 | (1 << 8) | PixelFormatIndexed | PixelFormatGDI)
#define PixelFormat4bppIndexed (2 | (4 << 8) | PixelFormatIndexed | PixelFormatGDI)
#define PixelFormat8bppIndexed (3 | (8 << 8) | PixelFormatIndexed | PixelFormatGDI)
#define PixelFormat16bppGrayScale (4 | (16 << 8) | PixelFormatExtended)
#define PixelFormat16bppRGB555 (5 | (16 << 8) | PixelFormatGDI)
#define PixelFormat16bppRGB565 (6 | (16 << 8) | PixelFormatGDI)
#define PixelFormat16bppARGB1555 (7 | (16 << 8) | PixelFormatAlpha | PixelFormatGDI)
#define PixelFormat24bppRGB (8 | (24 << 8) | PixelFormatGDI)
#define PixelFormat32bppRGB (9 | (32 << 8) | PixelFormatGDI)
#define PixelFormat32bppARGB (10 | (32 << 8) | PixelFormatAlpha | PixelFormatGDI | PixelFormatCanonical)
#define PixelFormat32bppPARGB (11 | (32 << 8) | PixelFormatAlpha | PixelFormatPAlpha | PixelFormatGDI)
#define PixelFormat48bppRGB (12 | (48 << 8) | PixelFormatExtended)
#define PixelFormat64bppARGB (13 | (64 << 8) | PixelFormatAlpha | PixelFormatCanonical | PixelFormatExtended)
#define PixelFormat64bppPARGB (14 | (64 << 8) | PixelFormatAlpha | PixelFormatPAlpha | PixelFormatExtended)
#define PixelFormat32bppCMYK (15 | (32 << 8))
#define PixelFormatMax 16

namespace Gdiplus {

typedef float REAL;
typedef DWORD ARGB;
typedef DWORDLONG ARGB64;
typedef INT PixelFormat;

namespace DllExports {
extern "C" {
void* WINGDIPAPI GdipAlloc(size_t size);
void WINGDIPAPI GdipFree(void* ptr);
}
} // namespace DllExports

// GdiplusBase.h: every wrapper object is allocated through GdipAlloc/GdipFree.
class GdiplusBase {
public:
    void(operator delete)(void* in_pVoid) { DllExports::GdipFree(in_pVoid); }
    void*(operator new)(size_t in_size) { return DllExports::GdipAlloc(in_size); }
    void(operator delete[])(void* in_pVoid) { DllExports::GdipFree(in_pVoid); }
    void*(operator new[])(size_t in_size) { return DllExports::GdipAlloc(in_size); }
};

// GdiplusTypes.h / GdiplusEnums.h
enum Status {
    Ok = 0, GenericError = 1, InvalidParameter = 2, OutOfMemory = 3, ObjectBusy = 4, InsufficientBuffer = 5,
    NotImplemented = 6, Win32Error = 7, WrongState = 8, Aborted = 9, FileNotFound = 10, ValueOverflow = 11,
    AccessDenied = 12, UnknownImageFormat = 13, FontFamilyNotFound = 14, FontStyleNotFound = 15, NotTrueTypeFont = 16,
    UnsupportedGdiplusVersion = 17, GdiplusNotInitialized = 18, PropertyNotFound = 19, PropertyNotSupported = 20,
    ProfileNotFound = 21
};
enum QualityMode { QualityModeInvalid = -1, QualityModeDefault = 0, QualityModeLow = 1, QualityModeHigh = 2 };
enum InterpolationMode {
    InterpolationModeInvalid = QualityModeInvalid, InterpolationModeDefault = QualityModeDefault,
    InterpolationModeLowQuality = QualityModeLow, InterpolationModeHighQuality = QualityModeHigh,
    InterpolationModeBilinear, InterpolationModeBicubic, InterpolationModeNearestNeighbor,
    InterpolationModeHighQualityBilinear, InterpolationModeHighQualityBicubic
};
enum ImageLockMode { ImageLockModeRead = 0x0001, ImageLockModeWrite = 0x0002, ImageLockModeUserInputBuf = 0x0004 };
enum PaletteFlags { PaletteFlagsHasAlpha = 0x0001, PaletteFlagsGrayScale = 0x0002, PaletteFlagsHalftone = 0x0004 };
enum DebugEventLevel { DebugEventLevelFatal, DebugEventLevelWarning };

class Size;
class Point {
public:
    Point() { X = Y = 0; }
    Point(const Point& point) { X = point.X; Y = point.Y; }
    Point(const Size& size);
    Point(INT x, INT y) { X = x; Y = y; }
    Point operator+(const Point& point) const { return Point(X + point.X, Y + point.Y); }
    Point operator-(const Point& point) const { return Point(X - point.X, Y - point.Y); }
    BOOL Equals(const Point& point) { return (X == point.X) && (Y == point.Y); }
    INT X, Y;
};
class Size {
public:
    Size() { Width = Height = 0; }
    Size(const Size& size) { Width = size.Width; Height = size.Height; }
    Size(INT width, INT height) { Width = width; Height = height; }
    Size operator+(const Size& sz) const { return Size(Width + sz.Width, Height + sz.Height); }
    Size operator-(const Size& sz) const { return Size(Width - sz.Width, Height - sz.Height); }
    BOOL Equals(const Size& sz) const { return (Width == sz.Width) && (Height == sz.Height); }
    BOOL Empty() const { return (Width == 0 && Height == 0); }
    INT Width, Height;
};
inline Point::Point(const Size& size) { X = size.Width; Y = size.Height; }
class PointF {
public:
    PointF() { X = Y = 0.0f; }
    PointF(const PointF& point) { X = point.X; Y = point.Y; }
    PointF(REAL x, REAL y) { X = x; Y = y; }
    PointF operator+(const PointF& point) const { return PointF(X + point.X, Y + point.Y); }
    PointF operator-(const PointF& point) const { return PointF(X - point.X, Y - point.Y); }
    BOOL Equals(const PointF& point) { return (X == point.X) && (Y == point.Y); }
    REAL X, Y;
};
class SizeF {
public:
    SizeF() { Width = Height = 0.0f; }
    SizeF(const SizeF& size) { Width = size.Width; Height = size.Height; }
    SizeF(REAL width, REAL height) { Width = width; Height = height; }
    BOOL Equals(const SizeF& sz) const { return (Width == sz.Width) && (Height == sz.Height); }
    BOOL Empty() const { return (Width == 0.0f && Height == 0.0f); }
    REAL Width, Height;
};
class Rect {
public:
    Rect() { X = Y = Width = Height = 0; }
    Rect(INT x, INT y, INT width, INT height) { X = x; Y = y; Width = width; Height = height; }
    Rect(const Point& location, const Size& size) { X = location.X; Y = location.Y; Width = size.Width; Height = size.Height; }
    Rect* Clone() const { return new Rect(X, Y, Width, Height); }
    VOID GetLocation(Point* point) const { point->X = X; point->Y = Y; }
    VOID GetSize(Size* size) const { size->Width = Width; size->Height = Height; }
    VOID GetBounds(Rect* rect) const { *rect = *this; }
    INT GetLeft() const { return X; }
    INT GetTop() const { return Y; }
    INT GetRight() const { return X + Width; }
    INT GetBottom() const { return Y + Height; }
    BOOL IsEmptyArea() const { return (Width <= 0) || (Height <= 0); }
    BOOL Equals(const Rect& rect) const { return X == rect.X && Y == rect.Y && Width == rect.Width && Height == rect.Height; }
    BOOL Contains(INT x, INT y) const { return x >= X && x < X + Width && y >= Y && y < Y + Height; }
    BOOL Contains(const Point& pt) const { return Contains(pt.X, pt.Y); }
    BOOL Contains(Rect& rect) const { return (X <= rect.X) && (rect.GetRight() <= GetRight()) && (Y <= rect.Y) && (rect.GetBottom() <= GetBottom()); }
    VOID Inflate(INT dx, INT dy) { X -= dx; Y -= dy; Width += 2 * dx; Height += 2 * dy; }
    VOID Inflate(const Point& point) { Inflate(point.X, point.Y); }
    BOOL Intersect(const Rect& rect) { return Intersect(*this, *this, rect); }
    static BOOL Intersect(Rect& c, const Rect& a, const Rect& b) {
        INT right = a.GetRight() < b.GetRight() ? a.GetRight() : b.GetRight();
        INT bottom = a.GetBottom() < b.GetBottom() ? a.GetBottom() : b.GetBottom();
        INT left = a.GetLeft() > b.GetLeft() ? a.GetLeft() : b.GetLeft();
        INT top = a.GetTop() > b.GetTop() ? a.GetTop() : b.GetTop();
        c.X = left; c.Y = top; c.Width = right - left; c.Height = bottom - top;
        return !c.IsEmptyArea();
    }
    BOOL IntersectsWith(const Rect& rect) const {
        return GetLeft() < rect.GetRight() && GetTop() < rect.GetBottom() && GetRight() > rect.GetLeft() && GetBottom() > rect.GetTop();
    }
    static BOOL Union(Rect& c, const Rect& a, const Rect& b) {
        INT right = a.GetRight() > b.GetRight() ? a.GetRight() : b.GetRight();
        INT bottom = a.GetBottom() > b.GetBottom() ? a.GetBottom() : b.GetBottom();
        INT left = a.GetLeft() < b.GetLeft() ? a.GetLeft() : b.GetLeft();
        INT top = a.GetTop() < b.GetTop() ? a.GetTop() : b.GetTop();
        c.X = left; c.Y = top; c.Width = right - left; c.Height = bottom - top;
        return !c.IsEmptyArea();
    }
    VOID Offset(const Point& point) { Offset(point.X, point.Y); }
    VOID Offset(INT dx, INT dy) { X += dx; Y += dy; }
    INT X, Y, Width, Height;
};
class RectF {
public:
    RectF() { X = Y = Width = Height = 0.0f; }
    RectF(REAL x, REAL y, REAL width, REAL height) { X = x; Y = y; Width = width; Height = height; }
    RectF(const PointF& location, const SizeF& size) { X = location.X; Y = location.Y; Width = size.Width; Height = size.Height; }
    RectF* Clone() const { return new RectF(X, Y, Width, Height); }
    REAL GetLeft() const { return X; }
    REAL GetTop() const { return Y; }
    REAL GetRight() const { return X + Width; }
    REAL GetBottom() const { return Y + Height; }
    BOOL IsEmptyArea() const { return (Width <= 0.0f) || (Height <= 0.0f); }
    BOOL Equals(const RectF& rect) const { return X == rect.X && Y == rect.Y && Width == rect.Width && Height == rect.Height; }
    BOOL Contains(REAL x, REAL y) const { return x >= X && x < X + Width && y >= Y && y < Y + Height; }
    BOOL Contains(const PointF& pt) const { return Contains(pt.X, pt.Y); }
    VOID Inflate(REAL dx, REAL dy) { X -= dx; Y -= dy; Width += 2 * dx; Height += 2 * dy; }
    VOID Offset(REAL dx, REAL dy) { X += dx; Y += dy; }
    REAL X, Y, Width, Height;
};

// GdiplusPixelFormats.h
inline UINT GetPixelFormatSize(PixelFormat pixfmt) { return (pixfmt >> 8) & 0xff; }
inline BOOL IsIndexedPixelFormat(PixelFormat pixfmt) { return (pixfmt & PixelFormatIndexed) != 0; }
inline BOOL IsAlphaPixelFormat(PixelFormat pixfmt) { return (pixfmt & PixelFormatAlpha) != 0; }
inline BOOL IsExtendedPixelFormat(PixelFormat pixfmt) { return (pixfmt & PixelFormatExtended) != 0; }
inline BOOL IsCanonicalPixelFormat(PixelFormat pixfmt) { return (pixfmt & PixelFormatCanonical) != 0; }
struct ColorPalette {
public:
    UINT Flags;
    UINT Count;
    ARGB Entries[1];
};

// GdiplusImaging.h
class BitmapData {
public:
    UINT Width;
    UINT Height;
    INT Stride;
    Gdiplus::PixelFormat PixelFormat;
    VOID* Scan0;
    UINT_PTR Reserved;
};

// GdiplusInit.h
typedef VOID(WINAPI* DebugEventProc)(DebugEventLevel level, CHAR* message);
typedef Status(WINAPI* NotificationHookProc)(ULONG_PTR* token);
typedef VOID(WINAPI* NotificationUnhookProc)(ULONG_PTR token);
struct GdiplusStartupInput {
    UINT32 GdiplusVersion;
    DebugEventProc DebugEventCallback;
    BOOL SuppressBackgroundThread;
    BOOL SuppressExternalCodecs;
    GdiplusStartupInput(DebugEventProc debugEventCallback = NULL, BOOL suppressBackgroundThread = FALSE,
                        BOOL suppressExternalCodecs = FALSE) {
        GdiplusVersion = 1;
        DebugEventCallback = debugEventCallback;
        SuppressBackgroundThread = suppressBackgroundThread;
        SuppressExternalCodecs = suppressExternalCodecs;
    }
};
struct GdiplusStartupOutput {
    NotificationHookProc NotificationHook;
    NotificationUnhookProc NotificationUnhook;
};
extern "C" Status WINAPI GdiplusStartup(ULONG_PTR* token, const GdiplusStartupInput* input, GdiplusStartupOutput* output);
extern "C" VOID WINAPI GdiplusShutdown(ULONG_PTR token);

// GdiplusGpStubs.h
class GpGraphics {};
class GpImage {};
class GpBitmap : public GpImage {};
class GpMetafile : public GpImage {};
typedef Status GpStatus;
typedef Point GpPoint;
typedef PointF GpPointF;
typedef Rect GpRect;
typedef RectF GpRectF;
typedef SizeF GpSizeF;

// GdiplusFlat.h (the subset implemented here)
namespace DllExports {
extern "C" {
GpStatus WINGDIPAPI GdipCreateBitmapFromStream(IStream* stream, GpBitmap** bitmap);
GpStatus WINGDIPAPI GdipCreateBitmapFromFile(GDIPCONST WCHAR* filename, GpBitmap** bitmap);
GpStatus WINGDIPAPI GdipCreateBitmapFromStreamICM(IStream* stream, GpBitmap** bitmap);
GpStatus WINGDIPAPI GdipCreateBitmapFromFileICM(GDIPCONST WCHAR* filename, GpBitmap** bitmap);
GpStatus WINGDIPAPI GdipCreateBitmapFromScan0(INT width, INT height, INT stride, PixelFormat format, BYTE* scan0, GpBitmap** bitmap);
GpStatus WINGDIPAPI GdipCreateBitmapFromHBITMAP(HBITMAP hbm, HPALETTE hpal, GpBitmap** bitmap);
GpStatus WINGDIPAPI GdipBitmapLockBits(GpBitmap* bitmap, GDIPCONST GpRect* rect, UINT flags, PixelFormat format, BitmapData* lockedBitmapData);
GpStatus WINGDIPAPI GdipBitmapUnlockBits(GpBitmap* bitmap, BitmapData* lockedBitmapData);
GpStatus WINGDIPAPI GdipCloneImage(GpImage* image, GpImage** cloneImage);
GpStatus WINGDIPAPI GdipDisposeImage(GpImage* image);
GpStatus WINGDIPAPI GdipGetImageWidth(GpImage* image, UINT* width);
GpStatus WINGDIPAPI GdipGetImageHeight(GpImage* image, UINT* height);
GpStatus WINGDIPAPI GdipGetImagePixelFormat(GpImage* image, PixelFormat* format);
GpStatus WINGDIPAPI GdipGetImagePalette(GpImage* image, ColorPalette* palette, INT size);
GpStatus WINGDIPAPI GdipGetImagePaletteSize(GpImage* image, INT* size);
GpStatus WINGDIPAPI GdipGetImageGraphicsContext(GpImage* image, GpGraphics** graphics);
GpStatus WINGDIPAPI GdipCreateFromHDC(HDC hdc, GpGraphics** graphics);
GpStatus WINGDIPAPI GdipDeleteGraphics(GpGraphics* graphics);
GpStatus WINGDIPAPI GdipDrawImageI(GpGraphics* graphics, GpImage* image, INT x, INT y);
GpStatus WINGDIPAPI GdipDrawImageRectI(GpGraphics* graphics, GpImage* image, INT x, INT y, INT width, INT height);
GpStatus WINGDIPAPI GdipSetInterpolationMode(GpGraphics* graphics, InterpolationMode interpolationMode);
}
} // namespace DllExports

// GdiplusHeaders.h / GdiplusBitmap.h / GdiplusGraphics.h (the members backed by the flat subset above)
class Graphics;
class Image : public GdiplusBase {
public:
    friend class Graphics;
    // The SDK loads through GdipLoadImageFromFile[ICM]/Stream[ICM]; here an Image from a file is a bitmap.
    Image(const WCHAR* filename, BOOL useEmbeddedColorManagement = FALSE) {
        GpBitmap* b = NULL;
        lastResult = useEmbeddedColorManagement ? DllExports::GdipCreateBitmapFromFileICM(filename, &b)
                                                : DllExports::GdipCreateBitmapFromFile(filename, &b);
        SetNativeImage(b);
    }
    Image(IStream* stream, BOOL useEmbeddedColorManagement = FALSE) {
        GpBitmap* b = NULL;
        lastResult = useEmbeddedColorManagement ? DllExports::GdipCreateBitmapFromStreamICM(stream, &b)
                                                : DllExports::GdipCreateBitmapFromStream(stream, &b);
        SetNativeImage(b);
    }
    static Image* FromFile(const WCHAR* filename, BOOL useEmbeddedColorManagement = FALSE) {
        return new Image(filename, useEmbeddedColorManagement);
    }
    static Image* FromStream(IStream* stream, BOOL useEmbeddedColorManagement = FALSE) {
        return new Image(stream, useEmbeddedColorManagement);
    }
    virtual ~Image() { DllExports::GdipDisposeImage(nativeImage); }
    virtual Image* Clone() {
        GpImage* cloneimage = NULL;
        SetStatus(DllExports::GdipCloneImage(nativeImage, &cloneimage));
        return new Image(cloneimage, lastResult);
    }
    UINT GetWidth() { UINT width = 0; SetStatus(DllExports::GdipGetImageWidth(nativeImage, &width)); return width; }
    UINT GetHeight() { UINT height = 0; SetStatus(DllExports::GdipGetImageHeight(nativeImage, &height)); return height; }
    PixelFormat GetPixelFormat() { PixelFormat format = 0; SetStatus(DllExports::GdipGetImagePixelFormat(nativeImage, &format)); return format; }
    INT GetPaletteSize() { INT size = 0; SetStatus(DllExports::GdipGetImagePaletteSize(nativeImage, &size)); return size; }
    Status GetPalette(ColorPalette* palette, INT size) { return SetStatus(DllExports::GdipGetImagePalette(nativeImage, palette, size)); }
    Status GetLastStatus() const { Status lastStatus = lastResult; lastResult = Ok; return lastStatus; }

protected:
    Image() {}
    Image(GpImage* nativeImage, Status status) { SetNativeImage(nativeImage); lastResult = status; }
    VOID SetNativeImage(GpImage* nativeImage) { this->nativeImage = nativeImage; }
    Status SetStatus(Status status) const { if (status != Ok) return (lastResult = status); return status; }
    GpImage* nativeImage;
    mutable Status lastResult;

private:
    Image(const Image&);
    Image& operator=(const Image&);
};

class Bitmap : public Image {
public:
    friend class Image;
    Bitmap(const WCHAR* filename, BOOL useEmbeddedColorManagement = FALSE) {
        GpBitmap* bitmap = NULL;
        lastResult = useEmbeddedColorManagement ? DllExports::GdipCreateBitmapFromFileICM(filename, &bitmap)
                                                : DllExports::GdipCreateBitmapFromFile(filename, &bitmap);
        SetNativeImage(bitmap);
    }
    Bitmap(IStream* stream, BOOL useEmbeddedColorManagement = FALSE) {
        GpBitmap* bitmap = NULL;
        lastResult = useEmbeddedColorManagement ? DllExports::GdipCreateBitmapFromStreamICM(stream, &bitmap)
                                                : DllExports::GdipCreateBitmapFromStream(stream, &bitmap);
        SetNativeImage(bitmap);
    }
    static Bitmap* FromFile(const WCHAR* filename, BOOL useEmbeddedColorManagement = FALSE) {
        return new Bitmap(filename, useEmbeddedColorManagement);
    }
    static Bitmap* FromStream(IStream* stream, BOOL useEmbeddedColorManagement = FALSE) {
        return new Bitmap(stream, useEmbeddedColorManagement);
    }
    Bitmap(INT width, INT height, INT stride, PixelFormat format, BYTE* scan0) {
        GpBitmap* bitmap = NULL;
        lastResult = DllExports::GdipCreateBitmapFromScan0(width, height, stride, format, scan0, &bitmap);
        SetNativeImage(bitmap);
    }
    Bitmap(INT width, INT height, PixelFormat format = PixelFormat32bppARGB) {
        GpBitmap* bitmap = NULL;
        lastResult = DllExports::GdipCreateBitmapFromScan0(width, height, 0, format, NULL, &bitmap);
        SetNativeImage(bitmap);
    }
    Bitmap(HBITMAP hbm, HPALETTE hpal) {
        GpBitmap* bitmap = NULL;
        lastResult = DllExports::GdipCreateBitmapFromHBITMAP(hbm, hpal, &bitmap);
        SetNativeImage(bitmap);
    }
    static Bitmap* FromHBITMAP(HBITMAP hbm, HPALETTE hpal) { return new Bitmap(hbm, hpal); }
    Status LockBits(const Rect* rect, UINT flags, PixelFormat format, BitmapData* lockedBitmapData) {
        return SetStatus(DllExports::GdipBitmapLockBits(static_cast<GpBitmap*>(nativeImage), rect, flags, format, lockedBitmapData));
    }
    Status UnlockBits(BitmapData* lockedBitmapData) {
        return SetStatus(DllExports::GdipBitmapUnlockBits(static_cast<GpBitmap*>(nativeImage), lockedBitmapData));
    }

protected:
    Bitmap(GpBitmap* nativeBitmap) { lastResult = Ok; SetNativeImage(nativeBitmap); }
};

class Graphics : public GdiplusBase {
public:
    static Graphics* FromHDC(HDC hdc) { return new Graphics(hdc); }
    static Graphics* FromImage(Image* image) { return new Graphics(image); }
    Graphics(HDC hdc) {
        GpGraphics* graphics = NULL;
        lastResult = DllExports::GdipCreateFromHDC(hdc, &graphics);
        SetNativeGraphics(graphics);
    }
    Graphics(Image* image) {
        GpGraphics* graphics = NULL;
        lastResult = InvalidParameter;
        if (image != NULL) lastResult = DllExports::GdipGetImageGraphicsContext(image->nativeImage, &graphics);
        SetNativeGraphics(graphics);
    }
    ~Graphics() { DllExports::GdipDeleteGraphics(nativeGraphics); }
    Status SetInterpolationMode(InterpolationMode interpolationMode) {
        return SetStatus(DllExports::GdipSetInterpolationMode(nativeGraphics, interpolationMode));
    }
    Status DrawImage(Image* image, const Point& point) { return DrawImage(image, point.X, point.Y); }
    Status DrawImage(Image* image, INT x, INT y) {
        return SetStatus(DllExports::GdipDrawImageI(nativeGraphics, image ? image->nativeImage : NULL, x, y));
    }
    Status DrawImage(Image* image, const Rect& rect) { return DrawImage(image, rect.X, rect.Y, rect.Width, rect.Height); }
    Status DrawImage(Image* image, INT x, INT y, INT width, INT height) {
        return SetStatus(DllExports::GdipDrawImageRectI(nativeGraphics, image ? image->nativeImage : NULL, x, y, width, height));
    }
    Status GetLastStatus() const { Status lastStatus = lastResult; lastResult = Ok; return lastStatus; }

protected:
    Graphics(GpGraphics* graphics) { lastResult = Ok; SetNativeGraphics(graphics); }
    VOID SetNativeGraphics(GpGraphics* graphics) { this->nativeGraphics = graphics; }
    Status SetStatus(Status status) const { if (status != Ok) return (lastResult = status); return status; }
    GpGraphics* GetNativeGraphics() const { return this->nativeGraphics; }
    GpGraphics* nativeGraphics;
    mutable Status lastResult;

private:
    Graphics(const Graphics&);
    Graphics& operator=(const Graphics&);
};

} // namespace Gdiplus
#endif // FF_HAVE_GDIPLUS

// ================================================================= WIC (wincodec.h)
#ifndef FF_HAVE_WINCODEC
#define FF_HAVE_WINCODEC
#define WINCODEC_SDK_VERSION1 0x0236
#define WINCODEC_SDK_VERSION2 0x0237
#define WINCODEC_SDK_VERSION WINCODEC_SDK_VERSION2

#define WINCODEC_ERR_GENERIC_ERROR E_FAIL
#define WINCODEC_ERR_INVALIDPARAMETER E_INVALIDARG
#define WINCODEC_ERR_OUTOFMEMORY E_OUTOFMEMORY
#define WINCODEC_ERR_NOTIMPLEMENTED E_NOTIMPL
#define WINCODEC_ERR_ABORTED E_ABORT
#define WINCODEC_ERR_ACCESSDENIED E_ACCESSDENIED
#define WINCODEC_ERR_WRONGSTATE ((HRESULT)0x88982f04)
#define WINCODEC_ERR_VALUEOUTOFRANGE ((HRESULT)0x88982f05)
#define WINCODEC_ERR_UNKNOWNIMAGEFORMAT ((HRESULT)0x88982f07)
#define WINCODEC_ERR_UNSUPPORTEDVERSION ((HRESULT)0x88982f0b)
#define WINCODEC_ERR_NOTINITIALIZED ((HRESULT)0x88982f0c)
#define WINCODEC_ERR_ALREADYLOCKED ((HRESULT)0x88982f0d)
#define WINCODEC_ERR_PROPERTYNOTFOUND ((HRESULT)0x88982f40)
#define WINCODEC_ERR_PROPERTYNOTSUPPORTED ((HRESULT)0x88982f41)
#define WINCODEC_ERR_CODECNOTHUMBNAIL ((HRESULT)0x88982f44)
#define WINCODEC_ERR_PALETTEUNAVAILABLE ((HRESULT)0x88982f45)
#define WINCODEC_ERR_INTERNALERROR ((HRESULT)0x88982f48)
#define WINCODEC_ERR_COMPONENTNOTFOUND ((HRESULT)0x88982f50)
#define WINCODEC_ERR_IMAGESIZEOUTOFRANGE ((HRESULT)0x88982f51)
#define WINCODEC_ERR_BADIMAGE ((HRESULT)0x88982f60)
#define WINCODEC_ERR_BADHEADER ((HRESULT)0x88982f61)
#define WINCODEC_ERR_FRAMEMISSING ((HRESULT)0x88982f62)
#define WINCODEC_ERR_BADSTREAMDATA ((HRESULT)0x88982f70)
#define WINCODEC_ERR_STREAMREAD ((HRESULT)0x88982f72)
#define WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT ((HRESULT)0x88982f80)
#define WINCODEC_ERR_UNSUPPORTEDOPERATION ((HRESULT)0x88982f81)
#define WINCODEC_ERR_COMPONENTINITIALIZEFAILURE ((HRESULT)0x88982f8b)
#define WINCODEC_ERR_INSUFFICIENTBUFFER ((HRESULT)0x88982f8c)
#define WINCODEC_ERR_WIN32ERROR ((HRESULT)0x88982f94)

typedef GUID WICPixelFormatGUID;
typedef const GUID& REFWICPixelFormatGUID;
typedef UINT32 WICColor;
typedef BYTE* WICInProcPointer;
typedef struct WICRect { INT X, Y, Width, Height; } WICRect;
typedef enum WICDecodeOptions {
    WICDecodeMetadataCacheOnDemand = 0x0, WICDecodeMetadataCacheOnLoad = 0x1, WICMETADATACACHEOPTION_FORCE_DWORD = 0x7fffffff
} WICDecodeOptions;
typedef enum WICBitmapCreateCacheOption {
    WICBitmapNoCache = 0x0, WICBitmapCacheOnDemand = 0x1, WICBitmapCacheOnLoad = 0x2, WICBITMAPCREATECACHEOPTION_FORCE_DWORD = 0x7fffffff
} WICBitmapCreateCacheOption;
typedef enum WICBitmapAlphaChannelOption {
    WICBitmapUseAlpha = 0x0, WICBitmapUsePremultipliedAlpha = 0x1, WICBitmapIgnoreAlpha = 0x2, WICBITMAPALPHACHANNELOPTIONS_FORCE_DWORD = 0x7fffffff
} WICBitmapAlphaChannelOption;
typedef enum WICBitmapDitherType {
    WICBitmapDitherTypeNone = 0x0, WICBitmapDitherTypeSolid = 0x0, WICBitmapDitherTypeOrdered4x4 = 0x1,
    WICBitmapDitherTypeOrdered8x8 = 0x2, WICBitmapDitherTypeOrdered16x16 = 0x3, WICBitmapDitherTypeSpiral4x4 = 0x4,
    WICBitmapDitherTypeSpiral8x8 = 0x5, WICBitmapDitherTypeDualSpiral4x4 = 0x6, WICBitmapDitherTypeDualSpiral8x8 = 0x7,
    WICBitmapDitherTypeErrorDiffusion = 0x8, WICBITMAPDITHERTYPE_FORCE_DWORD = 0x7fffffff
} WICBitmapDitherType;
typedef enum WICBitmapPaletteType {
    WICBitmapPaletteTypeCustom = 0x0, WICBitmapPaletteTypeMedianCut = 0x1, WICBitmapPaletteTypeFixedBW = 0x2,
    WICBitmapPaletteTypeFixedHalftone8 = 0x3, WICBitmapPaletteTypeFixedHalftone27 = 0x4, WICBitmapPaletteTypeFixedHalftone64 = 0x5,
    WICBitmapPaletteTypeFixedHalftone125 = 0x6, WICBitmapPaletteTypeFixedHalftone216 = 0x7,
    WICBitmapPaletteTypeFixedWebPalette = WICBitmapPaletteTypeFixedHalftone216, WICBitmapPaletteTypeFixedHalftone252 = 0x8,
    WICBitmapPaletteTypeFixedHalftone256 = 0x9, WICBitmapPaletteTypeFixedGray4 = 0xa, WICBitmapPaletteTypeFixedGray16 = 0xb,
    WICBitmapPaletteTypeFixedGray256 = 0xc, WICBITMAPPALETTETYPE_FORCE_DWORD = 0x7fffffff
} WICBitmapPaletteType;
typedef enum WICBitmapLockFlags { WICBitmapLockRead = 0x1, WICBitmapLockWrite = 0x2, WICBITMAPLOCKFLAGS_FORCE_DWORD = 0x7fffffff } WICBitmapLockFlags;
typedef enum WICBitmapDecoderCapabilities {
    WICBitmapDecoderCapabilitySameEncoder = 0x1, WICBitmapDecoderCapabilityCanDecodeAllImages = 0x2,
    WICBitmapDecoderCapabilityCanDecodeSomeImages = 0x4, WICBitmapDecoderCapabilityCanEnumerateMetadata = 0x8,
    WICBitmapDecoderCapabilityCanDecodeThumbnail = 0x10, WICBITMAPDECODERCAPABILITIES_FORCE_DWORD = 0x7fffffff
} WICBitmapDecoderCapabilities;

DEFINE_GUID(CLSID_WICImagingFactory, 0xcacaf262, 0x9370, 0x4615, 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a)
DEFINE_GUID(CLSID_WICImagingFactory1, 0xcacaf262, 0x9370, 0x4615, 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a)
DEFINE_GUID(CLSID_WICImagingFactory2, 0x317d06e8, 0x5f24, 0x433d, 0xbd, 0xf7, 0x79, 0xce, 0x68, 0xd8, 0xab, 0xc2)
DEFINE_GUID(CLSID_WICBmpDecoder, 0x6b462062, 0x7cbf, 0x400d, 0x9f, 0xdb, 0x81, 0x3d, 0xd1, 0x0f, 0x27, 0x78)
DEFINE_GUID(CLSID_WICPngDecoder, 0x389ea17b, 0x5078, 0x4cde, 0xb6, 0xef, 0x25, 0xc1, 0x51, 0x75, 0xc7, 0x51)
DEFINE_GUID(CLSID_WICPngDecoder1, 0x389ea17b, 0x5078, 0x4cde, 0xb6, 0xef, 0x25, 0xc1, 0x51, 0x75, 0xc7, 0x51)
DEFINE_GUID(CLSID_WICPngDecoder2, 0xe018945b, 0xaa86, 0x4008, 0x9b, 0xd4, 0x67, 0x77, 0xa1, 0xe4, 0x0c, 0x11)
DEFINE_GUID(CLSID_WICJpegDecoder, 0x9456a480, 0xe88b, 0x43ea, 0x9e, 0x73, 0x0b, 0x2d, 0x9b, 0x71, 0xb1, 0xca)
DEFINE_GUID(CLSID_WICGifDecoder, 0x381dda3c, 0x9ce9, 0x4834, 0xa2, 0x3e, 0x1f, 0x98, 0xf8, 0xfc, 0x52, 0xbe)
DEFINE_GUID(GUID_ContainerFormatBmp, 0x0af1d87e, 0xfcfe, 0x4188, 0xbd, 0xeb, 0xa7, 0x90, 0x64, 0x71, 0xcb, 0xe3)
DEFINE_GUID(GUID_ContainerFormatPng, 0x1b7cfaf4, 0x713f, 0x473c, 0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf)
DEFINE_GUID(GUID_ContainerFormatIco, 0xa3a860c4, 0x338f, 0x4c17, 0x91, 0x9a, 0xfb, 0xa4, 0xb5, 0x62, 0x8f, 0x21)
DEFINE_GUID(GUID_ContainerFormatJpeg, 0x19e4a5aa, 0x5662, 0x4fc5, 0xa0, 0xc0, 0x17, 0x58, 0x02, 0x8e, 0x10, 0x57)
DEFINE_GUID(GUID_ContainerFormatTiff, 0x163bcc30, 0xe2e9, 0x4f0b, 0x96, 0x1d, 0xa3, 0xe9, 0xfd, 0xb7, 0x88, 0xa3)
DEFINE_GUID(GUID_ContainerFormatGif, 0x1f8a5601, 0x7d4d, 0x4cbd, 0x9c, 0x82, 0x1b, 0xc8, 0xd4, 0xee, 0xb9, 0xa5)
DEFINE_GUID(GUID_ContainerFormatWmp, 0x57a37caa, 0x367a, 0x4540, 0x91, 0x6b, 0xf1, 0x83, 0xc5, 0x09, 0x3a, 0x4b)
DEFINE_GUID(GUID_ContainerFormatDds, 0x9967cb95, 0x2e85, 0x4ac8, 0x8c, 0xa2, 0x83, 0xd7, 0xcc, 0xd4, 0x25, 0xc9)
DEFINE_GUID(GUID_VendorMicrosoft, 0xf0e749ca, 0xedef, 0x4589, 0xa7, 0x3a, 0xee, 0x0e, 0x62, 0x6a, 0x2a, 0x2b)

#define FF_WIC_PF(n, last) DEFINE_GUID(GUID_WICPixelFormat##n, 0x6fddc324, 0x4e03, 0x4bfe, 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, last)
FF_WIC_PF(DontCare, 0x00)
#define GUID_WICPixelFormatUndefined GUID_WICPixelFormatDontCare
FF_WIC_PF(1bppIndexed, 0x01)
FF_WIC_PF(2bppIndexed, 0x02)
FF_WIC_PF(4bppIndexed, 0x03)
FF_WIC_PF(8bppIndexed, 0x04)
FF_WIC_PF(BlackWhite, 0x05)
FF_WIC_PF(2bppGray, 0x06)
FF_WIC_PF(4bppGray, 0x07)
FF_WIC_PF(8bppGray, 0x08)
FF_WIC_PF(16bppBGR555, 0x09)
FF_WIC_PF(16bppBGR565, 0x0a)
FF_WIC_PF(16bppGray, 0x0b)
FF_WIC_PF(24bppBGR, 0x0c)
FF_WIC_PF(24bppRGB, 0x0d)
FF_WIC_PF(32bppBGR, 0x0e)
FF_WIC_PF(32bppBGRA, 0x0f)
FF_WIC_PF(32bppPBGRA, 0x10)
FF_WIC_PF(48bppRGB, 0x15)
FF_WIC_PF(64bppRGBA, 0x16)
FF_WIC_PF(64bppPRGBA, 0x17)
#undef FF_WIC_PF
DEFINE_GUID(GUID_WICPixelFormat16bppBGRA5551, 0x05ec7c2b, 0xf1e6, 0x4961, 0xad, 0x46, 0xe1, 0xcc, 0x81, 0x0a, 0x87, 0xd2)
DEFINE_GUID(GUID_WICPixelFormat32bppRGB, 0xd98c6b95, 0x3efe, 0x47d6, 0xbb, 0x25, 0xeb, 0x17, 0x48, 0xab, 0x0c, 0xf1)
DEFINE_GUID(GUID_WICPixelFormat32bppRGBA, 0xf5c7ad2d, 0x6a8d, 0x43dd, 0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9)
DEFINE_GUID(GUID_WICPixelFormat32bppPRGBA, 0x3cc4a650, 0xa527, 0x4d37, 0xa9, 0x16, 0x31, 0x42, 0xc7, 0xeb, 0xed, 0xba)
DEFINE_GUID(GUID_WICPixelFormat8bppAlpha, 0xe6cd0116, 0xeeba, 0x4161, 0xaa, 0x85, 0x27, 0xdd, 0x9f, 0xb3, 0xa8, 0x95)

struct IWICPalette;
struct IWICColorContext;
struct IWICMetadataQueryReader;
struct IWICMetadataQueryWriter;
struct IWICBitmapDecoderInfo;
struct IWICComponentInfo;
struct IWICBitmapEncoder;
struct IWICBitmapScaler;
struct IWICBitmapClipper;
struct IWICBitmapFlipRotator;
struct IWICColorTransform;
struct IWICFastMetadataEncoder;
struct IWICImageEncoder;
struct ID2D1Device;
struct IWICBitmapFrameDecode;

DEFINE_GUID(IID_IWICBitmapSource, 0x00000120, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DEFINE_GUID(IID_IWICBitmap, 0x00000121, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DEFINE_GUID(IID_IWICBitmapLock, 0x00000123, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DEFINE_GUID(IID_IWICFormatConverter, 0x00000301, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DEFINE_GUID(IID_IWICBitmapFrameDecode, 0x3b16811b, 0x6a43, 0x4ec9, 0xa8, 0x13, 0x3d, 0x93, 0x0c, 0x13, 0xb9, 0x40)
DEFINE_GUID(IID_IWICBitmapDecoder, 0x9edde9e7, 0x8dee, 0x47ea, 0x99, 0xdf, 0xe6, 0xfa, 0xf2, 0xed, 0x44, 0xbf)
DEFINE_GUID(IID_IWICStream, 0x135ff860, 0x22b7, 0x4ddf, 0xb0, 0xf6, 0x21, 0x8f, 0x4f, 0x29, 0x9a, 0x43)
DEFINE_GUID(IID_IWICImagingFactory, 0xec5ec8a9, 0xc395, 0x4314, 0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70)
DEFINE_GUID(IID_IWICImagingFactory2, 0x7b816b45, 0x1996, 0x4476, 0xb1, 0x32, 0xde, 0x9e, 0x24, 0x7c, 0x8a, 0xf0)
DEFINE_GUID(IID_IWICPalette, 0x00000040, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DEFINE_GUID(IID_IWICBitmapScaler, 0x00000302, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DEFINE_GUID(IID_IWICComponentInfo, 0x23bc3f0a, 0x698b, 0x4357, 0x88, 0x6b, 0xf2, 0x4d, 0x50, 0x67, 0x13, 0x34)

struct IWICBitmapSource : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetSize(UINT* puiWidth, UINT* puiHeight) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPixelFormat(WICPixelFormatGUID* pPixelFormat) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResolution(double* pDpiX, double* pDpiY) = 0;
    virtual HRESULT STDMETHODCALLTYPE CopyPalette(IWICPalette* pIPalette) = 0;
    virtual HRESULT STDMETHODCALLTYPE CopyPixels(const WICRect* prc, UINT cbStride, UINT cbBufferSize, BYTE* pbBuffer) = 0;
};
struct IWICBitmapLock : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetSize(UINT* puiWidth, UINT* puiHeight) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetStride(UINT* pcbStride) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDataPointer(UINT* pcbBufferSize, WICInProcPointer* ppbData) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPixelFormat(WICPixelFormatGUID* pPixelFormat) = 0;
};
struct IWICBitmap : public IWICBitmapSource {
    virtual HRESULT STDMETHODCALLTYPE Lock(const WICRect* prcLock, DWORD flags, IWICBitmapLock** ppILock) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPalette(IWICPalette* pIPalette) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetResolution(double dpiX, double dpiY) = 0;
};
struct IWICBitmapFrameDecode : public IWICBitmapSource {
    virtual HRESULT STDMETHODCALLTYPE GetMetadataQueryReader(IWICMetadataQueryReader** ppIMetadataQueryReader) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetColorContexts(UINT cCount, IWICColorContext** ppIColorContexts, UINT* pcActualCount) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetThumbnail(IWICBitmapSource** ppIThumbnail) = 0;
};
struct IWICFormatConverter : public IWICBitmapSource {
    virtual HRESULT STDMETHODCALLTYPE Initialize(IWICBitmapSource* pISource, REFWICPixelFormatGUID dstFormat,
                                                 WICBitmapDitherType dither, IWICPalette* pIPalette,
                                                 double alphaThresholdPercent, WICBitmapPaletteType paletteTranslate) = 0;
    virtual HRESULT STDMETHODCALLTYPE CanConvert(REFWICPixelFormatGUID srcPixelFormat, REFWICPixelFormatGUID dstPixelFormat,
                                                 BOOL* pfCanConvert) = 0;
};
struct IWICBitmapDecoder : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE QueryCapability(IStream* pIStream, DWORD* pdwCapability) = 0;
    virtual HRESULT STDMETHODCALLTYPE Initialize(IStream* pIStream, WICDecodeOptions cacheOptions) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetContainerFormat(GUID* pguidContainerFormat) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDecoderInfo(IWICBitmapDecoderInfo** ppIDecoderInfo) = 0;
    virtual HRESULT STDMETHODCALLTYPE CopyPalette(IWICPalette* pIPalette) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMetadataQueryReader(IWICMetadataQueryReader** ppIMetadataQueryReader) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPreview(IWICBitmapSource** ppIBitmapSource) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetColorContexts(UINT cCount, IWICColorContext** ppIColorContexts, UINT* pcActualCount) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetThumbnail(IWICBitmapSource** ppIThumbnail) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFrameCount(UINT* pCount) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFrame(UINT index, IWICBitmapFrameDecode** ppIBitmapFrame) = 0;
};
struct IWICStream : public IStream {
    virtual HRESULT STDMETHODCALLTYPE InitializeFromIStream(IStream* pIStream) = 0;
    virtual HRESULT STDMETHODCALLTYPE InitializeFromFilename(LPCWSTR wzFileName, DWORD dwDesiredAccess) = 0;
    virtual HRESULT STDMETHODCALLTYPE InitializeFromMemory(WICInProcPointer pbBuffer, DWORD cbBufferSize) = 0;
    virtual HRESULT STDMETHODCALLTYPE InitializeFromIStreamRegion(IStream* pIStream, ULARGE_INTEGER ulOffset, ULARGE_INTEGER ulMaxSize) = 0;
};
// Implemented: CreateDecoderFromFilename/FromStream/FromFileHandle, CreateDecoder, CreateFormatConverter, CreateStream,
// CreateBitmap, CreateBitmapFromSource[Rect], CreateBitmapFromMemory. Everything else returns E_NOTIMPL.
struct IWICImagingFactory : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateDecoderFromFilename(LPCWSTR wzFilename, const GUID* pguidVendor, DWORD dwDesiredAccess,
                                                                WICDecodeOptions metadataOptions, IWICBitmapDecoder** ppIDecoder) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateDecoderFromStream(IStream* pIStream, const GUID* pguidVendor,
                                                              WICDecodeOptions metadataOptions, IWICBitmapDecoder** ppIDecoder) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateDecoderFromFileHandle(ULONG_PTR hFile, const GUID* pguidVendor,
                                                                  WICDecodeOptions metadataOptions, IWICBitmapDecoder** ppIDecoder) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateComponentInfo(REFCLSID clsidComponent, IWICComponentInfo** ppIInfo) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateDecoder(REFGUID guidContainerFormat, const GUID* pguidVendor, IWICBitmapDecoder** ppIDecoder) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateEncoder(REFGUID guidContainerFormat, const GUID* pguidVendor, IWICBitmapEncoder** ppIEncoder) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreatePalette(IWICPalette** ppIPalette) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateFormatConverter(IWICFormatConverter** ppIFormatConverter) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBitmapScaler(IWICBitmapScaler** ppIBitmapScaler) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBitmapClipper(IWICBitmapClipper** ppIBitmapClipper) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBitmapFlipRotator(IWICBitmapFlipRotator** ppIBitmapFlipRotator) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateStream(IWICStream** ppIWICStream) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateColorContext(IWICColorContext** ppIWICColorContext) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateColorTransformer(IWICColorTransform** ppIWICColorTransform) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBitmap(UINT uiWidth, UINT uiHeight, REFWICPixelFormatGUID pixelFormat,
                                                   WICBitmapCreateCacheOption option, IWICBitmap** ppIBitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBitmapFromSource(IWICBitmapSource* pIBitmapSource, WICBitmapCreateCacheOption option,
                                                             IWICBitmap** ppIBitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBitmapFromSourceRect(IWICBitmapSource* pIBitmapSource, UINT x, UINT y, UINT width,
                                                                 UINT height, IWICBitmap** ppIBitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBitmapFromMemory(UINT uiWidth, UINT uiHeight, REFWICPixelFormatGUID pixelFormat,
                                                             UINT cbStride, UINT cbBufferSize, BYTE* pbBuffer, IWICBitmap** ppIBitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBitmapFromHBITMAP(HBITMAP hBitmap, HPALETTE hPalette, WICBitmapAlphaChannelOption options,
                                                              IWICBitmap** ppIBitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateBitmapFromHICON(HICON hIcon, IWICBitmap** ppIBitmap) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateComponentEnumerator(DWORD componentTypes, DWORD options, IEnumUnknown** ppIEnumUnknown) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateFastMetadataEncoderFromDecoder(IWICBitmapDecoder* pIDecoder,
                                                                           IWICFastMetadataEncoder** ppIFastEncoder) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateFastMetadataEncoderFromFrameDecode(IWICBitmapFrameDecode* pIFrameDecoder,
                                                                               IWICFastMetadataEncoder** ppIFastEncoder) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateQueryWriter(REFGUID guidMetadataFormat, const GUID* pguidVendor,
                                                        IWICMetadataQueryWriter** ppIQueryWriter) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateQueryWriterFromReader(IWICMetadataQueryReader* pIQueryReader, const GUID* pguidVendor,
                                                                  IWICMetadataQueryWriter** ppIQueryWriter) = 0;
};
struct IWICImagingFactory2 : public IWICImagingFactory {
    virtual HRESULT STDMETHODCALLTYPE CreateImageEncoder(ID2D1Device* pD2DDevice, IWICImageEncoder** ppWICImageEncoder) = 0;
};
DECLARE_UUIDOF_HELPER(IWICBitmapSource, 0x00000120, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DECLARE_UUIDOF_HELPER(IWICBitmap, 0x00000121, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DECLARE_UUIDOF_HELPER(IWICBitmapLock, 0x00000123, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DECLARE_UUIDOF_HELPER(IWICFormatConverter, 0x00000301, 0xa8f2, 0x4877, 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94)
DECLARE_UUIDOF_HELPER(IWICBitmapFrameDecode, 0x3b16811b, 0x6a43, 0x4ec9, 0xa8, 0x13, 0x3d, 0x93, 0x0c, 0x13, 0xb9, 0x40)
DECLARE_UUIDOF_HELPER(IWICBitmapDecoder, 0x9edde9e7, 0x8dee, 0x47ea, 0x99, 0xdf, 0xe6, 0xfa, 0xf2, 0xed, 0x44, 0xbf)
DECLARE_UUIDOF_HELPER(IWICStream, 0x135ff860, 0x22b7, 0x4ddf, 0xb0, 0xf6, 0x21, 0x8f, 0x4f, 0x29, 0x9a, 0x43)
DECLARE_UUIDOF_HELPER(IWICImagingFactory, 0xec5ec8a9, 0xc395, 0x4314, 0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70)
DECLARE_UUIDOF_HELPER(IWICImagingFactory2, 0x7b816b45, 0x1996, 0x4476, 0xb1, 0x32, 0xde, 0x9e, 0x24, 0x7c, 0x8a, 0xf0)

// Returns pISrc itself (AddRef'd) when it already has dstFormat, otherwise a converter.
extern "C" HRESULT WINAPI WICConvertBitmapSource(REFWICPixelFormatGUID dstFormat, IWICBitmapSource* pISrc, IWICBitmapSource** ppIDst);
#endif // FF_HAVE_WINCODEC
