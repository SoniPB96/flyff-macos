// Self-checking test of the img package: GDI+ (through the Gdiplus:: wrapper, the way Windows code uses it),
// WIC (through CoCreateInstance), the HGLOBAL stream and AlphaBlend/TransparentBlt.
// Built and run by tests/run_img_test.sh (compiled like the game). usage: img_test <scratch dir>. Exit code = failed checks.
#include <windows.h>
#include <gdiplus.h>
#include <wincodec.h>
#include <objidl.h>

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

using namespace Gdiplus;

static int g_fail, g_checks;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s  ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef std::vector<uint8_t> Bytes;
static std::string g_dir;
static std::wstring W(const std::string& s) { return std::wstring(s.begin(), s.end()); }
static std::wstring path(const char* name) { return W(g_dir + "/" + name); }
static void sink(void* ctx, void* data, int n) { Bytes* b = (Bytes*)ctx; b->insert(b->end(), (uint8_t*)data, (uint8_t*)data + n); }
static void save(const char* name, const Bytes& b) {
    FILE* f = fopen((g_dir + "/" + name).c_str(), "wb");
    fwrite(b.data(), 1, b.size(), f);
    fclose(f);
}
static bool within(int a, int b, int tol) { return a >= b - tol && a <= b + tol; }

// ---------------------------------------------------------------- test images
// 8x6 pattern, straight 0xAARRGGBB; column 6 fully transparent, column 7 half transparent.
static uint32_t pat(int x, int y) {
    uint32_t a = x == 6 ? 0 : x == 7 ? 128 : 255;
    return a << 24 | (uint32_t)(30 * x) << 16 | (uint32_t)(40 * y) << 8 | 200;
}
static Bytes rgbaPattern(int comp) {
    Bytes px;
    for (int y = 0; y < 6; y++)
        for (int x = 0; x < 8; x++) {
            uint32_t v = pat(x, y);
            px.push_back(v >> 16 & 0xFF); px.push_back(v >> 8 & 0xFF); px.push_back(v & 0xFF);
            if (comp == 4) px.push_back(v >> 24);
        }
    return px;
}
static Bytes gifRed1x1() {   // GIF87a, 1x1, global palette {red, black}, pixel 0
    static const uint8_t g[] = {'G', 'I', 'F', '8', '7', 'a', 1, 0, 1, 0, 0x80, 0, 0, 0xFF, 0, 0, 0, 0, 0,
                                0x2C, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 2, 0x44, 0x01, 0, 0x3B};
    return Bytes(g, g + sizeof g);
}
static const RGBQUAD kPal[4] = {{0, 0, 255, 0}, {0, 255, 0, 0}, {255, 0, 0, 0}, {255, 255, 255, 0}};   // red green blue white
static const int kIdx[2][4] = {{0, 1, 2, 3}, {3, 2, 1, 0}};   // top row, bottom row
static Bytes paletteBmp() {   // 4x2, 8 bpp, 4-entry colour table
    Bytes b(14 + 40 + sizeof kPal + 2 * 4);
    BITMAPFILEHEADER fh = {0x4D42, (DWORD)b.size(), 0, 0, (DWORD)(14 + 40 + sizeof kPal)};
    BITMAPINFOHEADER bh = {40, 4, 2, 1, 8, BI_RGB, 8, 2835, 2835, 4, 4};
    memcpy(&b[0], &fh, 14); memcpy(&b[14], &bh, 40); memcpy(&b[54], kPal, sizeof kPal);
    for (int r = 0; r < 2; r++) for (int x = 0; x < 4; x++) b[54 + sizeof kPal + r * 4 + x] = (uint8_t)kIdx[1 - r][x];   // bottom-up
    return b;
}
static uint32_t palArgb(int i) { return 0xFF000000u | (uint32_t)kPal[i].rgbRed << 16 | (uint32_t)kPal[i].rgbGreen << 8 | kPal[i].rgbBlue; }

// Straight-alpha SourceOver reference (what GDI+ does) for checking blends.
static uint32_t over(uint32_t s, uint32_t d) {
    float sa = (s >> 24) / 255.0f, da = (d >> 24) / 255.0f, oa = sa + da * (1 - sa);
    uint32_t o = (uint32_t)(oa * 255 + 0.5f) << 24;
    for (int sh = 0; sh < 24; sh += 8) {
        float c = oa > 0 ? ((s >> sh & 0xFF) * sa + (d >> sh & 0xFF) * da * (1 - sa)) / oa : 0;
        o |= (uint32_t)(c + 0.5f) << sh;
    }
    return o;
}
static bool nearArgb(uint32_t a, uint32_t b, int tol) {
    for (int sh = 0; sh < 32; sh += 8) if (!within(a >> sh & 0xFF, b >> sh & 0xFF, tol)) return false;
    return true;
}

// DIB section helper (top-down unless asked otherwise).
struct Dib {
    HBITMAP h = NULL; HDC dc = NULL; uint8_t* bits = NULL; int w, ht, bpp, stride; bool td;
    Dib(int w_, int h_, int bpp_, bool topDown = true) : w(w_), ht(h_), bpp(bpp_), td(topDown) {
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = td ? -ht : ht;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = (WORD)bpp;
        h = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
        stride = ((w * bpp + 31) / 32) * 4;
        dc = CreateCompatibleDC(NULL);
        SelectObject(dc, h);
    }
    ~Dib() { DeleteDC(dc); DeleteObject(h); }
    uint8_t* row(int y) const { return bits + (size_t)(td ? y : ht - 1 - y) * stride; }
    uint32_t get(int x, int y) const {   // 0xAARRGGBB (alpha byte raw for 32 bpp, 0xFF otherwise)
        const uint8_t* p = row(y);
        if (bpp == 32) return ((const uint32_t*)p)[x];
        if (bpp == 24) return 0xFF000000u | (uint32_t)p[x * 3 + 2] << 16 | (uint32_t)p[x * 3 + 1] << 8 | p[x * 3];
        uint16_t v = ((const uint16_t*)p)[x];   // 555
        return 0xFF000000u | (uint32_t)((v >> 10 & 31) * 255 / 31) << 16 | (uint32_t)((v >> 5 & 31) * 255 / 31) << 8 | (v & 31) * 255 / 31;
    }
    void fill(uint32_t v) {
        for (int y = 0; y < ht; y++)
            for (int x = 0; x < w; x++) {
                uint8_t* p = row(y);
                if (bpp == 32) ((uint32_t*)p)[x] = v;
                else if (bpp == 24) { p[x * 3] = v & 0xFF; p[x * 3 + 1] = v >> 8 & 0xFF; p[x * 3 + 2] = v >> 16 & 0xFF; }
                else ((uint16_t*)p)[x] = (uint16_t)((v >> 19 & 31) << 10 | (v >> 11 & 31) << 5 | (v >> 3 & 31));
            }
    }
};

static uint32_t px32(const BitmapData& bd, int x, int y) { return ((const uint32_t*)((const BYTE*)bd.Scan0 + y * bd.Stride))[x]; }

// ================================================================= GDI+
static void testGdiplus(const Bytes& png) {
    ULONG_PTR tok = 0, tok2 = 0;
    GdiplusStartupInput in;
    CHECK(in.GdiplusVersion == 1 && !in.SuppressBackgroundThread, "startup input defaults");
    CHECK(GdiplusStartup(&tok, &in, NULL) == Ok && tok, "GdiplusStartup");
    GdiplusStartupInput bad; bad.GdiplusVersion = 9;
    CHECK(GdiplusStartup(&tok2, &bad, NULL) == UnsupportedGdiplusVersion, "bad version");
    GdiplusStartupInput nbt(NULL, TRUE); GdiplusStartupOutput out = {};
    CHECK(GdiplusStartup(&tok2, &nbt, NULL) == InvalidParameter, "no-thread needs output");
    CHECK(GdiplusStartup(&tok2, &nbt, &out) == Ok && out.NotificationHook && out.NotificationUnhook, "hook procs");
    ULONG_PTR ht = 0;
    CHECK(out.NotificationHook(&ht) == Ok, "hook");
    out.NotificationUnhook(ht);
    GdiplusShutdown(tok2);
    void* mem = DllExports::GdipAlloc(64);
    CHECK(mem != NULL, "GdipAlloc");
    DllExports::GdipFree(mem);
    CHECK(sizeof(BitmapData) == 32 && offsetof(BitmapData, Scan0) == 16 && sizeof(ColorPalette) == 12, "SDK layouts");
    CHECK(GetPixelFormatSize(PixelFormat24bppRGB) == 24 && IsAlphaPixelFormat(PixelFormat32bppPARGB) &&
          IsIndexedPixelFormat(PixelFormat8bppIndexed) && PixelFormat32bppARGB == 0x26200A, "pixel format macros");

    // ---- PNG from file: size, format, LockBits in several formats
    Bitmap bmp(path("a.png").c_str());
    CHECK(bmp.GetLastStatus() == Ok, "Bitmap(png file)");
    CHECK(bmp.GetWidth() == 8 && bmp.GetHeight() == 6, "size %ux%u", bmp.GetWidth(), bmp.GetHeight());
    CHECK(bmp.GetPixelFormat() == PixelFormat32bppARGB, "format %x", bmp.GetPixelFormat());
    BitmapData bd;
    Rect all(0, 0, 8, 6);
    CHECK(bmp.LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &bd) == Ok, "LockBits ARGB");
    int bad32 = 0;
    for (int y = 0; y < 6; y++) for (int x = 0; x < 8; x++) bad32 += px32(bd, x, y) != pat(x, y);
    CHECK(bad32 == 0 && bd.Width == 8 && bd.Height == 6 && bd.Stride == 32 && bd.PixelFormat == PixelFormat32bppARGB,
          "ARGB pixels (%d wrong)", bad32);
    BitmapData bd2;
    CHECK(bmp.LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &bd2) == WrongState, "double lock");
    CHECK(bmp.UnlockBits(&bd) == Ok && bmp.UnlockBits(&bd) == WrongState, "UnlockBits");
    CHECK(bmp.LockBits(NULL, ImageLockModeRead, PixelFormat32bppPARGB, &bd) == Ok, "LockBits PARGB (NULL rect)");
    uint32_t pa = px32(bd, 7, 2);   // A=128 R=210 G=80 B=200
    CHECK(pa >> 24 == 128 && within(pa >> 16 & 0xFF, 105, 1) && within(pa >> 8 & 0xFF, 40, 1) && within(pa & 0xFF, 100, 1) && px32(bd, 6, 0) == 0,
          "premultiplied %08x", pa);
    bmp.UnlockBits(&bd);
    Rect sub(2, 1, 3, 2);
    CHECK(bmp.LockBits(&sub, ImageLockModeRead, PixelFormat24bppRGB, &bd) == Ok && bd.Stride == 12, "LockBits 24bpp sub-rect");
    const BYTE* p = (const BYTE*)bd.Scan0 + bd.Stride;   // row y=2, x=2..4
    CHECK(p[0] == 200 && p[1] == 80 && p[2] == 60 && p[3] == 200 && p[5] == 90, "24bpp bytes %d %d %d", p[0], p[1], p[2]);
    bmp.UnlockBits(&bd);
    CHECK(bmp.LockBits(&all, ImageLockModeRead, PixelFormat32bppRGB, &bd) == Ok && px32(bd, 6, 3) == (0xFF000000u | (pat(6, 3) & 0xFFFFFF)),
          "32bppRGB alpha");
    bmp.UnlockBits(&bd);
    CHECK(bmp.LockBits(&all, ImageLockModeRead, PixelFormat16bppRGB565, &bd) == Ok, "LockBits 565");
    uint16_t v565 = ((const uint16_t*)((const BYTE*)bd.Scan0 + 4 * bd.Stride))[5];   // R=150 G=160 B=200
    CHECK(v565 == ((150 >> 3) << 11 | (160 >> 2) << 5 | (200 >> 3)), "565 %04x", v565);
    bmp.UnlockBits(&bd);
    Rect outside(5, 5, 4, 4);
    CHECK(bmp.LockBits(&outside, ImageLockModeRead, PixelFormat32bppARGB, &bd) == InvalidParameter, "rect outside");
    CHECK(bmp.LockBits(&all, ImageLockModeRead, PixelFormat8bppIndexed, &bd) == InvalidParameter, "indexed lock");
    bmp.GetLastStatus();
    // write through a converting lock, then read back
    Rect one(1, 1, 2, 1);
    CHECK(bmp.LockBits(&one, ImageLockModeWrite, PixelFormat24bppRGB, &bd) == Ok, "write lock 24bpp");
    BYTE* w = (BYTE*)bd.Scan0; w[0] = 1; w[1] = 2; w[2] = 3; w[3] = 4; w[4] = 5; w[5] = 6;
    bmp.UnlockBits(&bd);
    bmp.LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &bd);
    CHECK(px32(bd, 1, 1) == 0xFF030201u && px32(bd, 2, 1) == 0xFF060504u && px32(bd, 3, 1) == pat(3, 1), "after write %08x", px32(bd, 1, 1));
    bmp.UnlockBits(&bd);
    // caller-supplied buffer
    uint32_t user[6 * 8];
    BitmapData ub; ub.Scan0 = user; ub.Stride = 32;
    CHECK(bmp.LockBits(&all, ImageLockModeRead | ImageLockModeUserInputBuf, PixelFormat32bppARGB, &ub) == Ok &&
          ub.Scan0 == user && user[5 * 8 + 4] == pat(4, 5), "UserInputBuf");
    bmp.UnlockBits(&ub);

    // ---- palette: none for decoded images
    ColorPalette pal = {7, 7, {7}};
    CHECK(bmp.GetPaletteSize() == (INT)sizeof(ColorPalette), "palette size %d", bmp.GetPaletteSize());
    CHECK(bmp.GetPalette(&pal, sizeof pal) == Ok && pal.Count == 0 && pal.Flags == 0, "empty palette");
    CHECK(bmp.GetPalette(&pal, 4) == InvalidParameter, "palette too small");
    bmp.GetLastStatus();

    // ---- other files and file name forms
    Bitmap icm(path("a.png").c_str(), TRUE);
    CHECK(icm.GetLastStatus() == Ok && icm.GetWidth() == 8, "Bitmap(file, ICM)");
    Bitmap* bs = Bitmap::FromFile(L"sub\\a.png");   // Windows-style relative path (cwd = scratch dir)
    CHECK(bs->GetLastStatus() == Ok && bs->GetHeight() == 6, "FromFile backslash path");
    delete bs;
    Image* im = Image::FromFile(path("a.tga").c_str());
    CHECK(im->GetLastStatus() == Ok && im->GetPixelFormat() == PixelFormat32bppARGB, "Image::FromFile tga");
    delete im;
    Bitmap missing(L"no_such_file.png");
    CHECK(missing.GetLastStatus() != Ok && missing.GetWidth() == 0 && missing.GetLastStatus() == InvalidParameter, "missing file");
    {
        Bitmap b(path("a.bmp").c_str());
        CHECK(b.GetLastStatus() == Ok && b.GetPixelFormat() == PixelFormat24bppRGB, "bmp 24bpp");
        b.LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &bd);
        CHECK(px32(bd, 6, 5) == (0xFF000000u | (pat(6, 5) & 0xFFFFFF)), "bmp pixel %08x", px32(bd, 6, 5));
        b.UnlockBits(&bd);
    }
    {
        Bitmap b(path("a.jpg").c_str());
        CHECK(b.GetLastStatus() == Ok && b.GetPixelFormat() == PixelFormat24bppRGB && b.GetWidth() == 16, "jpg");
        b.LockBits(NULL, ImageLockModeRead, PixelFormat32bppARGB, &bd);
        uint32_t v = px32(bd, 9, 9);
        CHECK(nearArgb(v, 0xFFC86432u, 4), "jpg pixel %08x", v);
        b.UnlockBits(&bd);
    }
    {
        Bitmap b(path("a.gif").c_str());
        CHECK(b.GetLastStatus() == Ok && b.GetWidth() == 1, "gif");
        b.LockBits(NULL, ImageLockModeRead, PixelFormat32bppARGB, &bd);
        CHECK(px32(bd, 0, 0) == 0xFFFF0000u, "gif pixel %08x", px32(bd, 0, 0));
        b.UnlockBits(&bd);
    }
    {
        Bitmap b(path("pal.bmp").c_str());   // 8 bpp palette image: expanded
        CHECK(b.GetLastStatus() == Ok && b.GetWidth() == 4 && b.GetHeight() == 2 && b.GetPixelFormat() == PixelFormat24bppRGB, "palette bmp");
        INT ps = b.GetPaletteSize();
        ColorPalette* cp = (ColorPalette*)malloc(ps);
        CHECK(b.GetPalette(cp, ps) == Ok && cp->Count == 0, "palette bmp palette");
        free(cp);
        b.LockBits(NULL, ImageLockModeRead, PixelFormat32bppARGB, &bd);
        int badp = 0;
        for (int y = 0; y < 2; y++) for (int x = 0; x < 4; x++) badp += px32(bd, x, y) != palArgb(kIdx[y][x]);
        CHECK(badp == 0, "palette bmp pixels (%d wrong)", badp);
        b.UnlockBits(&bd);
    }

    // ---- IStream (CreateStreamOnHGlobal)
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, png.size());
    memcpy(GlobalLock(hg), png.data(), png.size());
    GlobalUnlock(hg);
    IStream* st = NULL;
    CHECK(CreateStreamOnHGlobal(hg, TRUE, &st) == S_OK && st, "CreateStreamOnHGlobal");
    STATSTG ss;
    CHECK(st->Stat(&ss, STATFLAG_NONAME) == S_OK && ss.cbSize.QuadPart == png.size() && ss.type == STGTY_STREAM, "Stat");
    Bitmap* fs = Bitmap::FromStream(st);
    CHECK(fs->GetLastStatus() == Ok && fs->GetWidth() == 8, "Bitmap::FromStream");
    fs->LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &bd);
    CHECK(px32(bd, 7, 5) == pat(7, 5), "stream pixel");
    fs->UnlockBits(&bd);
    delete fs;
    LARGE_INTEGER zero = {};
    st->Seek(zero, STREAM_SEEK_SET, NULL);
    Bitmap sicm(st, TRUE);
    CHECK(sicm.GetLastStatus() == Ok, "Bitmap(stream, ICM)");
    Bitmap atEnd(st);   // stream already at its end
    CHECK(atEnd.GetLastStatus() == OutOfMemory, "stream at end -> %d", atEnd.GetLastStatus());
    HGLOBAL back = NULL;
    CHECK(GetHGlobalFromStream(st, &back) == S_OK && back == hg, "GetHGlobalFromStream");
    IUnknown* unk = NULL;
    CHECK(st->QueryInterface(IID_ISequentialStream, (void**)&unk) == S_OK && unk, "QI ISequentialStream");
    unk->Release();
    st->Release();   // frees hg
    IStream* ws = NULL;
    CreateStreamOnHGlobal(NULL, FALSE, &ws);
    ULONG n = 0; char rb[8] = {};
    ULARGE_INTEGER pos;
    CHECK(ws->Write("abcdef", 6, &n) == S_OK && n == 6 && ws->Seek(zero, STREAM_SEEK_SET, &pos) == S_OK && pos.QuadPart == 0, "write stream");
    CHECK(ws->Read(rb, 8, &n) == S_OK && n == 6 && !memcmp(rb, "abcdef", 6), "read back");
    GetHGlobalFromStream(ws, &back);
    CHECK(GlobalSize(back) >= 6 && !memcmp(GlobalLock(back), "abcdef", 6), "HGLOBAL contents");
    ws->Release();
    GlobalFree(back);   // fDeleteOnRelease was FALSE
    IStream* junk = NULL;
    HGLOBAL jg = GlobalAlloc(GMEM_FIXED, 100);
    memset(GlobalLock(jg), 0x5A, 100);
    CreateStreamOnHGlobal(jg, TRUE, &junk);
    Bitmap bj(junk);
    CHECK(bj.GetLastStatus() == OutOfMemory, "garbage stream");
    junk->Release();

    // ---- Scan0 bitmaps: owned and caller memory, Graphics::FromImage + DrawImage
    Bitmap blank(4, 3);
    CHECK(blank.GetLastStatus() == Ok && blank.GetPixelFormat() == PixelFormat32bppARGB, "Bitmap(w,h)");
    blank.LockBits(NULL, ImageLockModeRead, PixelFormat32bppARGB, &bd);
    CHECK(px32(bd, 3, 2) == 0 && bd.Stride == 16, "blank is zero");
    blank.UnlockBits(&bd);
    CHECK(Bitmap(4, 4, PixelFormat8bppIndexed).GetLastStatus() == NotImplemented, "indexed Scan0");
    CHECK(Bitmap(4, 4, 6, PixelFormat32bppARGB, (BYTE*)user).GetLastStatus() == InvalidParameter, "bad stride");
    std::vector<uint32_t> canvasMem(10 * 10, 0xFF0000FFu);
    Bitmap canvas(10, 10, 40, PixelFormat32bppARGB, (BYTE*)canvasMem.data());
    Graphics* g = Graphics::FromImage(&canvas);
    CHECK(g->GetLastStatus() == Ok, "Graphics::FromImage");
    CHECK(g->DrawImage(&bmp, 1, 2) == Ok, "DrawImage(x, y)");
    int badc = 0;
    for (int y = 0; y < 6; y++)
        for (int x = 0; x < 8; x++) {
            uint32_t src = x == 1 && y == 1 ? 0xFF030201u : x == 2 && y == 1 ? 0xFF060504u : pat(x, y);
            badc += !nearArgb(canvasMem[(2 + y) * 10 + 1 + x], over(src, 0xFF0000FFu), 1);
        }
    CHECK(badc == 0 && canvasMem[0] == 0xFF0000FFu && canvasMem[2 * 10] == 0xFF0000FFu, "drawn into caller memory (%d wrong)", badc);
    CHECK(g->SetInterpolationMode(InterpolationModeInvalid) == InvalidParameter, "invalid interpolation");
    delete g;
    // negative stride: row 0 is the last row in memory
    std::vector<uint32_t> up(4 * 2);
    up[4] = 0xFF112233u;   // memory row 1 = bitmap row 0
    Bitmap flipped(4, 2, -16, PixelFormat32bppARGB, (BYTE*)&up[4]);
    flipped.LockBits(NULL, ImageLockModeRead, PixelFormat32bppARGB, &bd);
    CHECK(px32(bd, 0, 0) == 0xFF112233u && bd.Stride == -16, "negative stride");
    flipped.UnlockBits(&bd);

    // ---- Clone
    Image* c = bmp.Clone();
    CHECK(c && c->GetLastStatus() == Ok && c->GetWidth() == 8 && c->GetPixelFormat() == PixelFormat32bppARGB, "Clone");
    Bitmap* cb = (Bitmap*)c;   // SDK idiom: Image::Clone returns an Image wrapper around a bitmap
    cb->LockBits(&all, ImageLockModeWrite, PixelFormat32bppARGB, &bd);
    ((uint32_t*)bd.Scan0)[0] = 0x12345678u;
    cb->UnlockBits(&bd);
    bmp.LockBits(&all, ImageLockModeRead, PixelFormat32bppARGB, &bd);
    CHECK(px32(bd, 0, 0) == pat(0, 0), "clone is a copy");
    bmp.UnlockBits(&bd);
    delete c;

    // ---- Graphics on an HDC (DIB sections of the port's GDI)
    {
        Dib d(16, 12, 32);
        d.fill(0x000000FFu);   // blue, alpha byte 0 (what GDI leaves)
        Graphics* gd = Graphics::FromHDC(d.dc);
        CHECK(gd->GetLastStatus() == Ok, "Graphics::FromHDC");
        CHECK(gd->DrawImage(&bmp, Point(2, 3)) == Ok, "DrawImage into DIB");
        int bad = 0;
        for (int y = 0; y < 6; y++)
            for (int x = 0; x < 8; x++) {
                if (y == 1 && (x == 1 || x == 2)) continue;   // written above
                bad += !nearArgb(d.get(2 + x, 3 + y), over(pat(x, y), 0xFF0000FFu), 1);
            }
        CHECK(bad == 0 && d.get(1, 3) == 0x000000FFu && d.get(10, 3) == 0x000000FFu, "DIB pixels (%d wrong) %08x", bad, d.get(1, 3));
        CHECK(gd->SetInterpolationMode(InterpolationModeNearestNeighbor) == Ok, "SetInterpolationMode");
        d.fill(0);
        gd->DrawImage(&bmp, Rect(0, 0, 16, 12));   // 2x, nearest
        CHECK((d.get(5, 7) & 0xFFFFFF) == (pat(2, 3) & 0xFFFFFF) && (d.get(0, 11) & 0xFFFFFF) == (pat(0, 5) & 0xFFFFFF), "scaled nearest %08x",
              d.get(5, 7));
        d.fill(0);
        gd->DrawImage(&bmp, 8, 0, -8, 6);   // mirrored
        CHECK((d.get(7, 0) & 0xFFFFFF) == (pat(0, 0) & 0xFFFFFF) && (d.get(6, 2) & 0xFFFFFF) == (pat(1, 2) & 0xFFFFFF), "mirrored");
        gd->SetInterpolationMode(InterpolationModeHighQualityBicubic);   // -> bilinear
        d.fill(0);
        gd->DrawImage(&bmp, 0, 0, 16, 12);
        uint32_t m = d.get(1, 0);   // between source columns 0 and 1: R = 0.75*0 + 0.25*30
        CHECK(within(m >> 16 & 0xFF, 8, 1) && (m & 0xFF) == 200 && (d.get(0, 0) & 0xFFFFFF) == (pat(0, 0) & 0xFFFFFF), "bilinear %08x", m);
        delete gd;

        Bitmap fromHbm(d.h, NULL);   // FromHBITMAP: 32 bpp DIB -> 32bppRGB, alpha ignored
        CHECK(fromHbm.GetLastStatus() == Ok && fromHbm.GetPixelFormat() == PixelFormat32bppRGB && fromHbm.GetWidth() == 16, "FromHBITMAP");
        fromHbm.LockBits(NULL, ImageLockModeRead, PixelFormat32bppARGB, &bd);
        CHECK(px32(bd, 1, 0) == (0xFF000000u | (d.get(1, 0) & 0xFFFFFF)), "FromHBITMAP pixel %08x", px32(bd, 1, 0));
        fromHbm.UnlockBits(&bd);
    }
    {
        Dib d(10, 8, 24, false);   // bottom-up 24 bpp
        d.fill(0x00FF00);
        Graphics gd(d.dc);
        gd.DrawImage(&bmp, 0, 1);
        CHECK(d.get(0, 1) == (0xFF000000u | (pat(0, 0) & 0xFFFFFF)) && d.get(5, 6) == (0xFF000000u | (pat(5, 5) & 0xFFFFFF)) &&
              d.get(0, 0) == 0xFF00FF00u && d.get(6, 1) == 0xFF00FF00u, "24bpp bottom-up %08x", d.get(0, 1));
        Dib e(10, 8, 16);   // 555
        Graphics ge(e.dc);
        ge.DrawImage(&bmp, 0, 0);
        CHECK(nearArgb(e.get(4, 3), 0xFF000000u | (pat(4, 3) & 0xFFFFFF), 8), "555 %08x", e.get(4, 3));
    }
    Graphics screen(GetDC(NULL));
    CHECK(screen.GetLastStatus() == Ok && screen.DrawImage(&bmp, 0, 0) == Ok, "screen DC draws nothing");
    CHECK(DllExports::GdipGetImageWidth(NULL, NULL) == InvalidParameter && DllExports::GdipDisposeImage(NULL) == InvalidParameter &&
          DllExports::GdipDrawImageI(NULL, NULL, 0, 0) == InvalidParameter, "flat API NULL checks");
    GdiplusShutdown(tok);
}

// ================================================================= WIC
static void testWic(const Bytes& png, const Bytes& jpg, const Bytes& bmp) {
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IWICImagingFactory* f = NULL;
    CHECK(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f) == S_OK && f,
          "CoCreateInstance(WICImagingFactory)");
    IWICImagingFactory2* f2 = NULL;
    CHECK(CoCreateInstance(CLSID_WICImagingFactory2, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f2)) == S_OK && f2, "factory 2");
    f2->Release();
    void* none = (void*)1;
    CHECK(CoCreateInstance(GUID_ContainerFormatPng, NULL, CLSCTX_INPROC_SERVER, IID_IUnknown, &none) == REGDB_E_CLASSNOTREG && !none,
          "unknown CLSID");
    CHECK(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, IID_IWICBitmap, &none) == E_NOINTERFACE, "wrong IID");
    CHECK(__uuidof(IWICImagingFactory) == IID_IWICImagingFactory, "__uuidof");

    IWICBitmapDecoder* dec = NULL;
    CHECK(f->CreateDecoderFromFilename(path("a.png").c_str(), NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec) == S_OK, "decoder from file");
    UINT n = 0, w = 0, h = 0;
    GUID g;
    CHECK(dec->GetFrameCount(&n) == S_OK && n == 1, "frame count");
    CHECK(dec->GetContainerFormat(&g) == S_OK && g == GUID_ContainerFormatPng, "container png");
    IWICBitmapFrameDecode* fr = NULL;
    CHECK(dec->GetFrame(1, &fr) == WINCODEC_ERR_FRAMEMISSING && dec->GetFrame(0, &fr) == S_OK && fr, "GetFrame");
    double dx = 0, dy = 0;
    CHECK(fr->GetSize(&w, &h) == S_OK && w == 8 && h == 6 && fr->GetResolution(&dx, &dy) == S_OK && dx == 96.0, "frame size");
    CHECK(fr->GetPixelFormat(&g) == S_OK && g == GUID_WICPixelFormat32bppBGRA, "frame format");
    uint32_t buf[48];
    CHECK(fr->CopyPixels(NULL, 32, sizeof buf, (BYTE*)buf) == S_OK, "CopyPixels");
    int bad = 0;
    for (int y = 0; y < 6; y++) for (int x = 0; x < 8; x++) bad += buf[y * 8 + x] != pat(x, y);
    CHECK(bad == 0, "frame pixels (%d wrong)", bad);
    WICRect r = {2, 1, 3, 2};
    CHECK(fr->CopyPixels(&r, 12, 24, (BYTE*)buf) == S_OK && buf[0] == pat(2, 1) && buf[5] == pat(4, 2), "CopyPixels rect");
    CHECK(fr->CopyPixels(&r, 12, 20, (BYTE*)buf) == WINCODEC_ERR_INSUFFICIENTBUFFER && fr->CopyPixels(&r, 8, 24, (BYTE*)buf) == E_INVALIDARG,
          "CopyPixels checks");
    UINT cc = 9;
    IWICBitmapSource* th = NULL;
    CHECK(fr->GetColorContexts(0, NULL, &cc) == S_OK && cc == 0 && fr->GetThumbnail(&th) == WINCODEC_ERR_CODECNOTHUMBNAIL, "frame extras");

    IWICBitmapSource* conv = NULL;
    CHECK(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, fr, &conv) == S_OK && conv, "WICConvertBitmapSource");
    CHECK(conv->GetPixelFormat(&g) == S_OK && g == GUID_WICPixelFormat32bppPBGRA && conv->CopyPixels(NULL, 32, sizeof buf, (BYTE*)buf) == S_OK,
          "converted copy");
    CHECK(buf[2 * 8 + 7] >> 24 == 128 && within(buf[2 * 8 + 7] >> 16 & 0xFF, 105, 1) && buf[6] == 0 && buf[0] == pat(0, 0), "PBGRA %08x", buf[2 * 8 + 7]);
    conv->Release();
    IWICBitmapSource* same = NULL;
    CHECK(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, fr, &same) == S_OK && same == fr, "same format -> source");
    same->Release();

    IWICFormatConverter* fc = NULL;
    BOOL can = FALSE;
    CHECK(f->CreateFormatConverter(&fc) == S_OK && fc->CanConvert(GUID_WICPixelFormat32bppBGRA, GUID_WICPixelFormat24bppBGR, &can) == S_OK && can,
          "CanConvert");
    CHECK(fc->CanConvert(GUID_WICPixelFormat32bppBGRA, GUID_WICPixelFormat8bppIndexed, &can) == S_OK && !can, "CanConvert indexed");
    CHECK(fc->CopyPixels(NULL, 24, 144, (BYTE*)buf) == WINCODEC_ERR_NOTINITIALIZED, "converter not initialised");
    CHECK(fc->Initialize(fr, GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom) == S_OK, "Initialize 24bppBGR");
    CHECK(fc->Initialize(fr, GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom) == WINCODEC_ERR_WRONGSTATE,
          "Initialize twice");
    uint8_t b24[6 * 24];
    CHECK(fc->CopyPixels(NULL, 24, sizeof b24, b24) == S_OK && b24[3 * 24 + 5 * 3] == 200 && b24[3 * 24 + 5 * 3 + 1] == 120 &&
          b24[3 * 24 + 5 * 3 + 2] == 150, "24bppBGR bytes");
    fc->Release();
    IWICFormatConverter* rgba = NULL;
    f->CreateFormatConverter(&rgba);
    CHECK(rgba->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom) == S_OK &&
          rgba->CopyPixels(NULL, 32, sizeof buf, (BYTE*)buf) == S_OK, "RGBA");
    const uint8_t* q = (const uint8_t*)&buf[4 * 8 + 7];
    CHECK(q[0] == 210 && q[1] == 160 && q[2] == 200 && q[3] == 128, "RGBA bytes %d %d %d %d", q[0], q[1], q[2], q[3]);
    rgba->Release();
    IWICFormatConverter* idx = NULL;
    f->CreateFormatConverter(&idx);
    CHECK(idx->Initialize(fr, GUID_WICPixelFormat8bppIndexed, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom) ==
              WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT, "indexed target");
    idx->Release();

    // IWICBitmap from memory and from a source; locks
    IWICBitmap* wb = NULL;
    uint32_t mem[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(f->CreateBitmapFromMemory(4, 2, GUID_WICPixelFormat32bppBGRA, 16, 32, (BYTE*)mem, &wb) == S_OK, "CreateBitmapFromMemory");
    IWICBitmapLock* lk = NULL;
    IWICBitmapLock* lk2 = NULL;
    WICRect lr = {1, 1, 2, 1};
    CHECK(wb->Lock(&lr, WICBitmapLockRead, &lk) == S_OK, "Lock");
    UINT sz = 0, stride = 0;
    BYTE* data = NULL;
    CHECK(lk->GetDataPointer(&sz, &data) == S_OK && lk->GetStride(&stride) == S_OK && stride == 16 && sz == 8 && ((uint32_t*)data)[0] == 6,
          "lock data");
    CHECK(wb->Lock(NULL, WICBitmapLockWrite, &lk2) == WINCODEC_ERR_ALREADYLOCKED, "write while read-locked");
    lk->Release();
    CHECK(wb->Lock(NULL, WICBitmapLockWrite, &lk2) == S_OK, "write lock");
    lk2->GetDataPointer(&sz, &data);
    ((uint32_t*)data)[0] = 0xCAFEu;
    lk2->Release();
    CHECK(wb->CopyPixels(NULL, 16, 32, (BYTE*)buf) == S_OK && buf[0] == 0xCAFEu && buf[7] == 8, "bitmap pixels");
    wb->Release();
    IWICBitmap* fromSrc = NULL;
    CHECK(f->CreateBitmapFromSource(fr, WICBitmapCacheOnLoad, &fromSrc) == S_OK && fromSrc->CopyPixels(NULL, 32, sizeof buf, (BYTE*)buf) == S_OK &&
          buf[5 * 8 + 3] == pat(3, 5), "CreateBitmapFromSource");
    fromSrc->Release();
    IWICBitmap* blank = NULL;
    CHECK(f->CreateBitmap(3, 3, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &blank) == S_OK && blank->GetPixelFormat(&g) == S_OK &&
          g == GUID_WICPixelFormat32bppPBGRA, "CreateBitmap");
    blank->Release();
    fr->Release();
    dec->Release();

    // decoder from an HGLOBAL stream (JPEG) and from an IWICStream over memory (BMP)
    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, jpg.size());
    memcpy(GlobalLock(hg), jpg.data(), jpg.size());
    IStream* st = NULL;
    CreateStreamOnHGlobal(hg, TRUE, &st);
    CHECK(f->CreateDecoderFromStream(st, NULL, WICDecodeMetadataCacheOnLoad, &dec) == S_OK, "decoder from stream");
    CHECK(dec->GetContainerFormat(&g) == S_OK && g == GUID_ContainerFormatJpeg && dec->GetFrame(0, &fr) == S_OK, "jpeg");
    CHECK(fr->GetPixelFormat(&g) == S_OK && g == GUID_WICPixelFormat24bppBGR, "jpeg format");
    IWICBitmapSource* jc = NULL;
    WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, fr, &jc);
    CHECK(jc && jc->CopyPixels(NULL, 64, 64 * 16, (BYTE*)std::vector<uint32_t>(256).data()) == S_OK, "jpeg convert");
    std::vector<uint32_t> jp(256);
    jc->CopyPixels(NULL, 64, 64 * 16, (BYTE*)jp.data());
    CHECK(nearArgb(jp[3 * 16 + 12], 0xFFC86432u, 4), "jpeg pixel %08x", jp[3 * 16 + 12]);
    jc->Release(); fr->Release(); dec->Release(); st->Release();
    IWICStream* wst = NULL;
    CHECK(f->CreateStream(&wst) == S_OK && wst->Read(buf, 4, &n) == WINCODEC_ERR_NOTINITIALIZED, "uninitialised IWICStream");
    CHECK(wst->InitializeFromMemory((BYTE*)bmp.data(), (DWORD)bmp.size()) == S_OK, "InitializeFromMemory");
    CHECK(f->CreateDecoderFromStream(wst, NULL, WICDecodeMetadataCacheOnLoad, &dec) == S_OK && dec->GetContainerFormat(&g) == S_OK &&
          g == GUID_ContainerFormatBmp, "bmp via IWICStream");
    dec->Release(); wst->Release();
    f->CreateStream(&wst);
    CHECK(wst->InitializeFromFilename(path("a.png").c_str(), GENERIC_READ) == S_OK, "InitializeFromFilename");
    wst->Release();

    // decoder CLSID through CoCreateInstance + Initialize (the classic "load PNG resource" pattern)
    IWICBitmapDecoder* pd = NULL;
    CHECK(CoCreateInstance(CLSID_WICPngDecoder, NULL, CLSCTX_INPROC_SERVER, __uuidof(IWICBitmapDecoder), (void**)&pd) == S_OK && pd, "PNG decoder CLSID");
    CHECK(pd->GetFrameCount(&n) == WINCODEC_ERR_NOTINITIALIZED && pd->GetContainerFormat(&g) == S_OK && g == GUID_ContainerFormatPng, "uninitialised");
    hg = GlobalAlloc(GMEM_MOVEABLE, png.size());
    memcpy(GlobalLock(hg), png.data(), png.size());
    CreateStreamOnHGlobal(hg, TRUE, &st);
    DWORD cap = 0;
    CHECK(pd->QueryCapability(st, &cap) == S_OK && (cap & WICBitmapDecoderCapabilityCanDecodeAllImages), "QueryCapability");
    CHECK(pd->Initialize(st, WICDecodeMetadataCacheOnLoad) == S_OK && pd->GetFrame(0, &fr) == S_OK, "Initialize");
    CHECK(pd->Initialize(st, WICDecodeMetadataCacheOnLoad) == WINCODEC_ERR_WRONGSTATE, "Initialize twice");
    fr->Release(); pd->Release(); st->Release();

    // file handle, errors
    HANDLE fh = CreateFile((g_dir + "/a.gif").c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(fh != INVALID_HANDLE_VALUE && f->CreateDecoderFromFileHandle((ULONG_PTR)fh, NULL, WICDecodeMetadataCacheOnDemand, &dec) == S_OK,
          "decoder from file handle");
    CloseHandle(fh);
    CHECK(dec->GetContainerFormat(&g) == S_OK && g == GUID_ContainerFormatGif, "gif container");
    dec->Release();
    CHECK(f->CreateDecoderFromFilename(L"no_such_file.png", NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec) == (HRESULT)0x80070002 && !dec,
          "missing file");
    CHECK(f->CreateDecoder(GUID_ContainerFormatTiff, NULL, &dec) == WINCODEC_ERR_COMPONENTNOTFOUND, "no TIFF codec");
    f->Release();
    CoUninitialize();
}

// ================================================================= msimg32
static void testMsimg32() {
    Dib s(4, 1, 32), d(4, 1, 32);
    uint32_t* sp = (uint32_t*)s.row(0);
    sp[0] = 0xFFFF0000u; sp[1] = 0x80808080u; sp[2] = 0; sp[3] = 0xFF00FF00u;   // premultiplied
    d.fill(0xFF0000FFu);
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    CHECK(AlphaBlend(d.dc, 0, 0, 4, 1, s.dc, 0, 0, 4, 1, bf), "AlphaBlend");
    CHECK(d.get(0, 0) == 0xFFFF0000u && d.get(1, 0) == 0xFF8080FFu && d.get(2, 0) == 0xFF0000FFu && d.get(3, 0) == 0xFF00FF00u,
          "per-pixel alpha %08x %08x", d.get(1, 0), d.get(2, 0));
    d.fill(0xFF0000FFu);
    BLENDFUNCTION half = {AC_SRC_OVER, 0, 128, 0};
    CHECK(AlphaBlend(d.dc, 0, 0, 1, 1, s.dc, 0, 0, 1, 1, half) && d.get(0, 0) == 0xFF80007Fu, "constant alpha %08x", d.get(0, 0));
    d.fill(0);
    CHECK(AlphaBlend(d.dc, 0, 0, 4, 1, s.dc, 2, 0, 2, 1, bf) && d.get(0, 0) == 0 && d.get(1, 0) == 0 && d.get(2, 0) == 0xFF00FF00u &&
          d.get(3, 0) == 0xFF00FF00u, "stretched");
    CHECK(!AlphaBlend(d.dc, 0, 0, 4, 1, s.dc, 2, 0, 4, 1, bf), "source rect outside");
    CHECK(!AlphaBlend(d.dc, 0, 0, -4, 1, s.dc, 0, 0, 4, 1, bf), "negative width");
    BLENDFUNCTION op = {1, 0, 255, 0};
    CHECK(!AlphaBlend(d.dc, 0, 0, 4, 1, s.dc, 0, 0, 4, 1, op), "bad BlendOp");
    Dib d24(4, 1, 24);
    d24.fill(0x0000FF);
    CHECK(AlphaBlend(d24.dc, 0, 0, 4, 1, s.dc, 0, 0, 4, 1, bf) && d24.get(1, 0) == 0xFF8080FFu, "AlphaBlend 24 bpp %08x", d24.get(1, 0));
    CHECK(AlphaBlend(d.dc, 2, 0, 4, 1, s.dc, 0, 0, 4, 1, bf), "clipped destination");
    sp[1] = 0x00FF00FFu;   // magenta key
    d.fill(0x11223344u);
    CHECK(TransparentBlt(d.dc, 0, 0, 4, 1, s.dc, 0, 0, 4, 1, RGB(255, 0, 255)), "TransparentBlt");
    CHECK(d.get(0, 0) == 0xFFFF0000u && d.get(1, 0) == 0x11223344u && d.get(3, 0) == 0xFF00FF00u, "keyed %08x", d.get(1, 0));
    CHECK(!AlphaBlend(GetDC(NULL), 0, 0, 1, 1, s.dc, 0, 0, 1, 1, bf), "screen DC has no pixels");
}

int main(int argc, char** argv) {
    g_dir = argc > 1 ? argv[1] : ".";
    Bytes png, jpg, bmp, tga;
    Bytes rgba = rgbaPattern(4), rgb = rgbaPattern(3);
    stbi_write_png_to_func(sink, &png, 8, 6, 4, rgba.data(), 32);
    stbi_write_bmp_to_func(sink, &bmp, 8, 6, 3, rgb.data());
    stbi_write_tga_to_func(sink, &tga, 8, 6, 4, rgba.data());
    Bytes solid;
    for (int i = 0; i < 256; i++) { solid.push_back(200); solid.push_back(100); solid.push_back(50); }
    stbi_write_jpg_to_func(sink, &jpg, 16, 16, 3, solid.data(), 100);
    save("a.png", png); save("a.bmp", bmp); save("a.tga", tga); save("a.jpg", jpg); save("a.gif", gifRed1x1()); save("pal.bmp", paletteBmp());
    mkdir((g_dir + "/sub").c_str(), 0755);
    save("sub/a.png", png);
    if (chdir(g_dir.c_str()) != 0) { printf("cannot enter %s\n", g_dir.c_str()); return 1; }

    testGdiplus(png);
    testWic(png, jpg, bmp);
    testMsimg32();
    printf("img_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail;
}
