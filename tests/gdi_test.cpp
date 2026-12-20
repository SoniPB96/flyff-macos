// Self-checking test of the GDI text subset (compat/src/gdi_api.cpp + gdi_coretext.mm).
// Built and run by tests/run_gdi_test.sh (compiled like the game: prefix header, `long` = int).
// Exit code = number of failed checks. Writes BMPs to tests/out/ (the script converts them to PNG).
#include <windows.h>
// plain libc here (the kernel package redirects these for game code; not linked into this test)
#undef printf
#undef snprintf
#undef fopen

static int g_fail, g_checks;
#define CHECK(c, ...) do { g_checks++; if (!(c)) { g_fail++; printf("FAIL %s:%d: %s  ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char* g_out = "out";

struct Dib {
    HBITMAP h = NULL; uint8_t* bits = NULL; int w = 0, ht = 0, bpp = 0, stride = 0; bool topDown = true, r565 = false;
    Dib(int w_, int h_, int bpp_, bool td, bool use565 = false) : w(w_), ht(h_), bpp(bpp_), topDown(td), r565(use565) {
        struct { BITMAPINFOHEADER bh; DWORD masks[3]; } bi = {};
        bi.bh.biSize = sizeof(BITMAPINFOHEADER); bi.bh.biWidth = w; bi.bh.biHeight = td ? -h_ : h_;
        bi.bh.biPlanes = 1; bi.bh.biBitCount = (WORD)bpp; bi.bh.biCompression = use565 ? BI_BITFIELDS : BI_RGB;
        bi.masks[0] = 0xF800; bi.masks[1] = 0x07E0; bi.masks[2] = 0x001F;
        h = CreateDIBSection(NULL, (BITMAPINFO*)&bi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
        stride = ((w * bpp + 31) / 32) * 4;
    }
    ~Dib() { DeleteObject(h); }
    uint8_t* row(int y) const { return bits + (size_t)(topDown ? y : ht - 1 - y) * stride; }
    uint32_t rgb(int x, int y) const {   // 0x00RRGGBB
        const uint8_t* p = row(y);
        if (bpp == 32) return ((const uint32_t*)p)[x] & 0xFFFFFF;
        uint16_t v = ((const uint16_t*)p)[x];
        int r = r565 ? v >> 11 : (v >> 10) & 31, g = r565 ? (v >> 5) & 63 : (v >> 5) & 31, b = v & 31;
        return (uint32_t)(r * 255 / 31) << 16 | (uint32_t)(g * 255 / (r565 ? 63 : 31)) << 8 | (uint32_t)(b * 255 / 31);
    }
    void clear() { memset(bits, 0, (size_t)stride * ht); }
    RECT ink() const {   // bounding box of non-black pixels; left > right if none
        RECT r = {w, ht, -1, -1};
        for (int y = 0; y < ht; y++) for (int x = 0; x < w; x++)
            if (rgb(x, y)) { r.left = min(r.left, x); r.right = max(r.right, x); r.top = min(r.top, y); r.bottom = max(r.bottom, y); }
        return r;
    }
    void save(const char* name) const {   // as 32 bpp bottom-up BMP (what every converter reads)
        char path[512]; snprintf(path, sizeof path, "%s/%s.bmp", g_out, name);
        FILE* f = fopen(path, "wb");
        if (!f) { printf("cannot write %s\n", path); return; }
        BITMAPFILEHEADER fh = {0x4D42, (DWORD)(14 + 40 + w * ht * 4), 0, 0, 14 + 40};
        BITMAPINFOHEADER bh = {40, w, ht, 1, 32, BI_RGB, (DWORD)(w * ht * 4), 2835, 2835, 0, 0};
        fwrite(&fh, 14, 1, f); fwrite(&bh, 40, 1, f);
        for (int y = ht - 1; y >= 0; y--) for (int x = 0; x < w; x++) { uint32_t v = rgb(x, y) | 0xFF000000u; fwrite(&v, 4, 1, f); }
        fclose(f);
    }
};

static HFONT font(const char* face, int height, int weight = FW_NORMAL, int charset = DEFAULT_CHARSET,
                  int quality = ANTIALIASED_QUALITY, BOOL italic = FALSE, BOOL underline = FALSE) {
    return CreateFont(height, 0, 0, 0, weight, italic, underline, FALSE, charset, OUT_DEFAULT_PRECIS,
                      CLIP_DEFAULT_PRECIS, quality, VARIABLE_PITCH, face);
}
static SIZE extA(HDC dc, const char* s, int n = -1) { SIZE z = {-1, -1}; GetTextExtentPoint32A(dc, s, n < 0 ? (int)strlen(s) : n, &z); return z; }
static SIZE extW(HDC dc, const wchar_t* s) { SIZE z = {-1, -1}; GetTextExtentPoint32W(dc, s, (int)wcslen(s), &z); return z; }

// Draw like CD3DFont::GetFontTex: one character at a time at the advance GetTextExtentPoint32 reports.
static int drawPerChar(HDC dc, int x, int y, const char* s, int cp) {
    for (const char* p = s; *p;) {
        int n = (cp == 949 && (unsigned char)*p >= 0x81 && p[1]) ? 2 : 1;
        SIZE z = extA(dc, p, n);
        ExtTextOutA(dc, x, y, 0, NULL, p, n, NULL);
        x += z.cx; p += n;
    }
    return x;
}

static int ptToPx(int pt) { return (pt * 96 + 36) / 72; }   // = MulDiv(pt, 96, 72) for pt > 0 (MulDiv is the kernel package's)

static void testMetricsAndDrawing(Dib& sheet, int& sheetY) {
    HDC dc = CreateCompatibleDC(NULL);
    Dib dib(400, 64, 32, true);
    HGDIOBJ oldBmp = SelectObject(dc, dib.h);
    CHECK(oldBmp != NULL, "default bitmap of a memory DC");
    HDC sdc = CreateCompatibleDC(NULL);
    SelectObject(sdc, sheet.h);
    SetTextColor(dc, RGB(255, 255, 255)); SetBkColor(dc, 0); SetTextAlign(dc, TA_TOP);
    SetTextColor(sdc, RGB(255, 255, 255)); SetBkMode(sdc, TRANSPARENT);

    const char* faces[] = {"Verdana", "Arial", "gulim", "Arial Black", "Tahoma", "Trebuchet MS", "MS Gothic"};
    const int sizes[] = {8, 9, 13, 15};   // points, as the game asks: -MulDiv(pt, LOGPIXELSY, 72)
    const char* text = "The quick brown fox, 0123 W i";
    for (const char* face : faces)
        for (int weight : {FW_NORMAL, FW_BOLD}) {
            int lastHeight = 0, lastW = 0;
            for (int pt : sizes) {
                int h = -ptToPx(pt); CHECK(GetDeviceCaps(dc, LOGPIXELSY) == 96, "dpi");
                HFONT f = font(face, h, weight);
                CHECK(f != NULL, "%s %d", face, h);
                if (!f) continue;
                HGDIOBJ old = SelectObject(dc, f);
                TEXTMETRIC tm; CHECK(GetTextMetrics(dc, &tm), "tm");
                CHECK(tm.tmHeight == tm.tmAscent + tm.tmDescent && tm.tmHeight >= -h && tm.tmAscent > tm.tmDescent,
                      "%s %d: h %d a %d d %d", face, h, tm.tmHeight, tm.tmAscent, tm.tmDescent);
                CHECK(tm.tmAveCharWidth > 0 && tm.tmMaxCharWidth >= tm.tmAveCharWidth, "%s widths %d %d", face, tm.tmAveCharWidth, tm.tmMaxCharWidth);
                CHECK(tm.tmHeight >= lastHeight, "%s: height ordering %d < %d", face, tm.tmHeight, lastHeight);
                lastHeight = tm.tmHeight;
                SIZE W = extA(dc, "W"), I = extA(dc, "i"), all = extA(dc, text);
                CHECK(W.cx > I.cx && I.cx > 0, "%s %d: W %d i %d", face, h, W.cx, I.cx);
                CHECK(W.cx >= lastW, "%s: W grows with size", face);
                lastW = W.cx;
                CHECK(all.cy == tm.tmHeight, "extent cy %d tmHeight %d", all.cy, tm.tmHeight);
                int sum = 0;
                for (const char* p = text; *p; p++) sum += extA(dc, p, 1).cx;
                CHECK(sum == all.cx, "%s %d: per-char sum %d != string extent %d", face, h, sum, all.cx);
                SIZE w2 = {0, 0}; GetTextExtentPoint32W(dc, L"The quick brown fox, 0123 W i", 29, &w2);
                CHECK(w2.cx == all.cx && w2.cy == all.cy, "A/W extents differ %d %d", w2.cx, all.cx);
                SIZE wnul = extA(dc, "W", 2);   // CD3DFont measures "W" with its terminator
                CHECK(wnul.cx >= W.cx, "W+NUL");

                // ink stays inside the measured cell
                dib.clear();
                ExtTextOutA(dc, 10, 5, ETO_OPAQUE, NULL, text, (int)strlen(text), NULL);
                RECT ink = dib.ink();
                int tol = -h >= 17;   // antialiased sizes: unhinted outlines may leave a faint 1px fringe
                CHECK(ink.left >= 10 - tol && ink.right < 10 + all.cx + tol && ink.top >= 5 - tol && ink.bottom < 5 + all.cy + tol,
                      "%s %d w%d: ink [%d,%d]-[%d,%d] cell [10,5] %dx%d", face, h, weight, ink.left, ink.top, ink.right, ink.bottom, all.cx, all.cy);
                // per-character drawing (the game's glyph cache) lands on the same pixels when not antialiased
                if (-h < 17) {
                    Dib whole(400, 64, 32, true);
                    memcpy(whole.bits, dib.bits, (size_t)dib.stride * dib.ht);
                    dib.clear();
                    SetBkMode(dc, TRANSPARENT);   // OPAQUE cells would erase the previous glyph's overhang
                    int end = drawPerChar(dc, 10, 5, text, 1252);
                    SetBkMode(dc, OPAQUE);
                    CHECK(end - 10 == all.cx, "per-char advance");
                    CHECK(memcmp(whole.bits, dib.bits, (size_t)dib.stride * dib.ht) == 0, "%s %d: per-char drawing differs", face, h);
                }
                SelectObject(sdc, f);
                char label[96]; snprintf(label, sizeof label, "%s %dpt %s: %s", face, pt, weight == FW_BOLD ? "bold" : "", text);
                if (sheetY + tm.tmHeight < sheet.ht) { ExtTextOutA(sdc, 4, sheetY, 0, NULL, label, (int)strlen(label), NULL); sheetY += tm.tmHeight; }
                SelectObject(sdc, GetStockObject(SYSTEM_FONT));
                SelectObject(dc, old);
                DeleteObject(f);
            }
        }
    // bold is wider, italic/underline draw
    HFONT r = font("Verdana", -12), b = font("Verdana", -12, FW_BOLD), u = font("Arial", -20, FW_NORMAL, DEFAULT_CHARSET, ANTIALIASED_QUALITY, TRUE, TRUE);
    SelectObject(dc, r); int wr = extA(dc, "Hello").cx;
    SelectObject(dc, b); int wb = extA(dc, "Hello").cx;
    CHECK(wb > wr, "bold %d regular %d", wb, wr);
    SelectObject(dc, u); dib.clear(); ExtTextOutA(dc, 0, 0, 0, NULL, "Italic underline", 16, NULL);
    TEXTMETRIC tm; GetTextMetrics(dc, &tm);
    CHECK(tm.tmItalic && tm.tmUnderlined, "italic/underline flags");
    RECT ink = dib.ink(); CHECK(ink.bottom > tm.tmAscent, "underline below baseline: %d", ink.bottom);
    SelectObject(sdc, u); ExtTextOutA(sdc, 4, sheetY, 0, NULL, "Italic underline Arial 15pt", 27, NULL); sheetY += tm.tmHeight;
    SelectObject(dc, oldBmp); SelectObject(sdc, GetStockObject(SYSTEM_FONT));
    DeleteObject(r); DeleteObject(b); DeleteObject(u);
    DeleteDC(dc); DeleteDC(sdc);
}

// The exact sequence CD3DFont::InitDeviceObjects/GetFontTex uses.
static void testD3DFontFlow(const char* face, const char* probe, const char* text, int cp, const char* name) {
    HDC dc = CreateCompatibleDC(NULL);
    SetMapMode(dc, MM_TEXT);
    int h = -ptToPx(9);
    HFONT f = font(face, h, FW_NORMAL, ANSI_CHARSET);
    HGDIOBJ oldF = SelectObject(dc, f);
    SIZE cell; GetTextExtentPoint32(dc, probe, 2, &cell);
    cell.cy += 2;
    BITMAPINFO bmi = {}; bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = cell.cx; bmi.bmiHeader.biHeight = -cell.cy; bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biCompression = BI_RGB; bmi.bmiHeader.biBitCount = 32;
    DWORD* bits = NULL;
    HBITMAP bm = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
    CHECK(bm && bits, "DIB");
    HGDIOBJ oldB = SelectObject(dc, bm);
    SetTextColor(dc, RGB(255, 0, 0)); SetBkColor(dc, 0); SetTextAlign(dc, TA_TOP);
    // atlas of glyph cells, as the texture would hold them (red channel only, like the game reads it)
    Dib atlas(512, cell.cy * 2, 32, true);
    int ax = 0, glyphs = 0, inked = 0;
    for (const char* p = text; *p;) {
        int n = (cp == 949 && (unsigned char)*p >= 0x81 && p[1]) ? 2 : 1;
        memset(bits, 0, cell.cx * cell.cy * 4);
        SIZE z; GetTextExtentPoint32(dc, p, n, &z);
        ExtTextOut(dc, 0, 0, ETO_OPAQUE, NULL, p, n, NULL);
        CHECK(z.cx <= cell.cx || n == 1, "cell too small for a full-width glyph: %d > %d", z.cx, cell.cx);
        bool any = false, onlyRed = true;
        for (int y = 0; y < cell.cy; y++) for (int x = 0; x < cell.cx; x++) {
            DWORD v = bits[y * cell.cx + x];
            if (v & 0xFFFFFF) { any = true; if (v & 0x00FFFF) onlyRed = false; if (x < z.cx && ax + x < atlas.w) ((uint32_t*)atlas.row(y))[ax + x] = v; }
        }
        CHECK(onlyRed, "%s: text colour RGB(255,0,0) must land in the red byte only", name);
        glyphs += *(unsigned char*)p > ' '; inked += any && *(unsigned char*)p > ' ';
        ax += z.cx; p += n;
    }
    CHECK(glyphs == inked, "%s: %d of %d glyphs have ink", name, inked, glyphs);
    atlas.save(name);
    SelectObject(dc, oldB); SelectObject(dc, oldF);
    DeleteObject(bm); DeleteObject(f); DeleteDC(dc);
}

static void testFormats() {
    HDC dc = CreateCompatibleDC(NULL);
    HFONT f = font("Verdana", -20, FW_BOLD);
    SelectObject(dc, f); SetTextColor(dc, RGB(255, 255, 255)); SetBkColor(dc, 0);
    const char* s = "Bottom-up 16 bit";
    Dib td(220, 30, 32, true), bu(220, 30, 32, false), d555(220, 30, 16, true), d565(220, 30, 16, false, true);
    for (Dib* d : {&td, &bu, &d555, &d565}) { SelectObject(dc, d->h); ExtTextOutA(dc, 2, 2, 0, NULL, s, (int)strlen(s), NULL); }
    // same picture whatever the layout: row y of a top-down DIB is memory row h-1-y of a bottom-up one
    bool same = true;
    for (int y = 0; y < td.ht; y++) same &= memcmp(td.bits + y * td.stride, bu.bits + (td.ht - 1 - y) * bu.stride, td.stride) == 0;
    CHECK(same, "bottom-up DIB is not the vertical mirror of the top-down one in memory");
    CHECK(td.ink().top < 8 && ((uint32_t*)td.bits)[0] == 0, "top-down: text near memory start");
    int mism = 0;   // same picture within 16 bpp quantisation
    for (Dib* d : {&d555, &d565}) for (int y = 0; y < td.ht; y++) for (int x = 0; x < td.w; x++)
        for (int sh = 0; sh < 24; sh += 8) mism += abs((int)(td.rgb(x, y) >> sh & 255) - (int)(d->rgb(x, y) >> sh & 255)) > 8;
    CHECK(mism == 0, "16 bpp ink differs from 32 bpp at %d pixels", mism);
    CHECK(((uint16_t*)d555.bits)[0] == 0 && (((uint16_t*)d555.row(td.ink().top))[td.ink().left] & 0x8000) == 0, "555 has no top bit");
    // GetObject / GetDIBits
    BITMAP bm = {}; CHECK(GetObject(bu.h, sizeof bm, &bm) == sizeof bm && bm.bmWidth == 220 && bm.bmHeight == 30 &&
                          bm.bmBitsPixel == 32 && bm.bmWidthBytes == 880 && bm.bmBits == bu.bits, "GetObject");
    BITMAPINFO bi = {}; bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = 220; bi.bmiHeader.biHeight = 30;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    std::vector<uint32_t> out(220 * 30);
    CHECK(GetDIBits(dc, td.h, 0, 30, out.data(), &bi, DIB_RGB_COLORS) == 30, "GetDIBits lines");
    CHECK(memcmp(out.data(), bu.bits, out.size() * 4) == 0, "GetDIBits bottom-up copy of a top-down DIB");
    LOGFONT lf = {}; CHECK(GetObject(f, sizeof lf, &lf) == sizeof lf && lf.lfHeight == -20 && !strcmp(lf.lfFaceName, "Verdana"), "GetObject font");
    td.save("gdi_32bpp_topdown"); bu.save("gdi_32bpp_bottomup"); d555.save("gdi_16bpp_555"); d565.save("gdi_16bpp_565");
    SelectObject(dc, GetStockObject(SYSTEM_FONT));
    CHECK(DeleteObject(f), "delete font");
    DeleteDC(dc);
}

static int CALLBACK enumProc(const LOGFONT* lf, const TEXTMETRIC* tm, DWORD type, LPARAM lp) {
    std::vector<std::string>* v = (std::vector<std::string>*)lp;
    v->push_back(lf->lfFaceName);
    return stricmp(lf->lfFaceName, "Gulim");   // like d3dfont.cpp's EnumFontFamExProc: stop at the match
}
static void testEnum() {
    std::vector<std::string> v;
    LOGFONT lf = {}; lf.lfCharSet = HANGUL_CHARSET;
    int r = EnumFontFamiliesEx(GetDC(NULL), &lf, enumProc, (LPARAM)&v, 0);
    CHECK(r == 0 && !v.empty() && v.back() == "Gulim", "enumeration finds Gulim (r=%d, n=%d)", r, (int)v.size());
    v.clear(); strcpy(lf.lfFaceName, "Verdana");
    EnumFontFamiliesEx(GetDC(NULL), &lf, enumProc, (LPARAM)&v, 0);
    CHECK(v.size() == 1 && v[0] == "Verdana", "named font installed");
    v.clear(); strcpy(lf.lfFaceName, "No Such Font 123");
    r = EnumFontFamiliesEx(GetDC(NULL), &lf, enumProc, (LPARAM)&v, 0);
    CHECK(v.empty() && r != 0, "missing font not reported");
    v.clear(); strcpy(lf.lfFaceName, "\xB1\xBC\xB8\xB2");   // 굴림 in CP949
    EnumFontFamiliesEx(GetDC(NULL), &lf, enumProc, (LPARAM)&v, 0);
    CHECK(v.size() == 1, "Korean face name in CP949");
    CHECK(GetDeviceCaps(GetDC(NULL), LOGPIXELSY) == 96, "96 dpi");
}

static void testCodePages(Dib& sheet, int& sheetY) {
    int acp = getenv("FF_CODEPAGE") ? atoi(getenv("FF_CODEPAGE")) : 1252;
    HDC dc = CreateCompatibleDC(NULL), sdc = CreateCompatibleDC(NULL);
    Dib d(300, 40, 32, true);
    SelectObject(dc, d.h); SelectObject(sdc, sheet.h);
    SetTextColor(dc, RGB(255, 255, 255)); SetBkColor(dc, 0);
    SetTextColor(sdc, RGB(255, 255, 255)); SetBkMode(sdc, TRANSPARENT);
    // Latin-1 through CP1252 (an ANSI_CHARSET font decodes as 1252 unless the ACP is a DBCS page)
    HFONT lat = font("Verdana", -16, FW_NORMAL, ANSI_CHARSET);
    SelectObject(dc, lat); SelectObject(sdc, lat);
    if (!(acp == 932 || acp == 936 || acp == 949 || acp == 950)) {
        const char* gr = "Gr\xFC\xDF" "e \xC4\xF6";
        CHECK(extA(dc, gr).cx == extW(dc, L"Grüße Äö").cx, "CP1252 decoding");
        SIZE u = extA(dc, "u"), uu = extA(dc, "\xFC");
        d.clear(); ExtTextOutA(dc, 0, 0, 0, NULL, "u", 1, NULL); RECT iu = d.ink();
        d.clear(); ExtTextOutA(dc, 0, 0, 0, NULL, "\xFC", 1, NULL); RECT iuu = d.ink();
        CHECK(u.cx == uu.cx && iuu.top < iu.top && iuu.bottom == iu.bottom, "umlaut dots above u: %d vs %d", iuu.top, iu.top);
        const char* line = "Latin-1 CP1252: Gr\xFC\xDF" "e \xC4\xF6\xDC \xE9\xE8\xEA \xF1 \xA9 \x80 \x93quoted\x94";
        ExtTextOutA(sdc, 4, sheetY, 0, NULL, line, (int)strlen(line), NULL); sheetY += 20;
    }
    // Korean: a HANGUL_CHARSET font decodes CP949 whatever the ACP; with FF_CODEPAGE=949 DEFAULT_CHARSET does too
    const char* ko = "\xC7\xD1\xB1\xB9\xBE\xEE \xC5\xD7\xBD\xBA\xC6\xAE \x8C\x63\xB9\xE6\xB0\xA2\xC7\xCF";   // 한국어 테스트 똠방각하
    const wchar_t* kow = L"한국어 테스트 똠방각하";
    for (int cs : {HANGUL_CHARSET, DEFAULT_CHARSET}) {
        if (cs == DEFAULT_CHARSET && acp != 949) continue;
        for (int pt : {9, 13}) {
            HFONT k = font("Gulim", -ptToPx(pt), FW_NORMAL, cs);
            SelectObject(dc, k);
            SIZE a = extA(dc, ko), w = extW(dc, kow), ga = extA(dc, "\xB0\xA1", 2);
            CHECK(a.cx == w.cx && a.cx > 0, "CP949 A extent %d vs W %d (charset %d)", a.cx, w.cx, cs);
            CHECK(ga.cx >= extA(dc, "W").cx * 3 / 4, "full-width hangul cell %d", ga.cx);
            d.clear(); ExtTextOutA(dc, 2, 2, 0, NULL, ko, (int)strlen(ko), NULL);
            RECT ink = d.ink();
            CHECK(ink.left >= 2 && ink.right < 2 + a.cx && ink.top >= 2 && ink.bottom < 2 + a.cy, "hangul ink [%d,%d]-[%d,%d] cell %dx%d", ink.left, ink.top, ink.right, ink.bottom, a.cx, a.cy);
            int sum = 0;
            for (const char* p = ko; *p; p += (unsigned char)*p >= 0x81 ? 2 : 1) sum += extA(dc, p, (unsigned char)*p >= 0x81 ? 2 : 1).cx;
            CHECK(sum == a.cx, "per-char sum %d vs %d", sum, a.cx);
            if (pt == 9) { Dib k16(300, 40, 16, false); SelectObject(dc, k16.h); ExtTextOutA(dc, 2, 2, 0, NULL, ko, (int)strlen(ko), NULL);
                           int mism = 0; for (int y = 0; y < 40; y++) for (int x = 0; x < 300; x++) mism += (d.rgb(x, y) != 0) != (k16.rgb(x, y) != 0);
                           CHECK(mism == 0, "16 bpp hangul differs at %d px", mism); k16.save(cs == DEFAULT_CHARSET ? "gdi_korean_16bpp_acp949" : "gdi_korean_16bpp");
                           SelectObject(dc, d.h); }
            SelectObject(sdc, k);
            char line[128]; snprintf(line, sizeof line, "Gulim %dpt cs%d: %s", pt, cs, ko);
            ExtTextOutA(sdc, 4, sheetY, 0, NULL, line, (int)strlen(line), NULL); sheetY += a.cy;
            SelectObject(dc, lat); SelectObject(sdc, lat);
            DeleteObject(k);
        }
    }
    // other code pages, selected through the font's charset
    struct { const char* face; int cs; const char* a; const wchar_t* w; } other[] = {
        {"MS Gothic", SHIFTJIS_CHARSET, "\x82\xA0\x8A\xBF\x8E\x9A \xB6\xC0\xB6\xC5", L"\u3042\u6F22\u5B57 \uFF76\uFF80\uFF76\uFF85"},
        {"MingLiU", CHINESEBIG5_CHARSET, "\xA4\xA4\xA4\xE5", L"\u4E2D\u6587"},
        {"SimSun", GB2312_CHARSET, "\xD6\xD0\xCE\xC4", L"\u4E2D\u6587"},
        {"Microsoft Sans Serif", THAI_CHARSET, "\xA1\xD2\xC3\xE0\xC5\xE8\b", L"\u0E01\u0E32\u0E23\u0E40\u0E25\u0E48\u0008"},
        {"Tahoma", RUSSIAN_CHARSET, "\xCF\xF0\xE8\xE2\xE5\xF2", L"\u041F\u0440\u0438\u0432\u0435\u0442"},
    };
    for (auto& o : other) {
        HFONT k = font(o.face, -16, FW_NORMAL, o.cs);
        SelectObject(dc, k);
        SIZE a = extA(dc, o.a), w = extW(dc, o.w);
        CHECK(a.cx == w.cx && a.cx > 0, "%s charset %d: A %d W %d", o.face, o.cs, a.cx, w.cx);
        SelectObject(sdc, k); ExtTextOutA(sdc, 4, sheetY, 0, NULL, o.a, (int)strlen(o.a), NULL); sheetY += a.cy;
        SelectObject(dc, lat); SelectObject(sdc, lat); DeleteObject(k);
    }
    SelectObject(dc, GetStockObject(SYSTEM_FONT)); SelectObject(sdc, GetStockObject(SYSTEM_FONT));
    DeleteObject(lat); DeleteDC(dc); DeleteDC(sdc);
}

int main(int argc, char** argv) {
    if (argc > 1) g_out = argv[1];
    const char* tag = getenv("FF_CODEPAGE") ? getenv("FF_CODEPAGE") : "1252";
    printf("gdi_test, FF_CODEPAGE=%s\n", tag);
    Dib sheet(760, 1150, 32, false);
    int sheetY = 2;
    testMetricsAndDrawing(sheet, sheetY);
    testCodePages(sheet, sheetY);
    testFormats();
    testEnum();
    testD3DFontFlow("Verdana", "W", "CD3DFont atlas: Verdana 9pt, any non-zero pixel = glyph", 1252, "gdi_d3dfont_verdana");
    if (atoi(tag) == 949)
        testD3DFontFlow("gulim", "\xB0\xA1", "\xC7\xD1\xB1\xB9\xBE\xEE \xB1\xBC\xB8\xB2 9pt Gulim atlas", 949, "gdi_d3dfont_gulim");
    char name[64]; snprintf(name, sizeof name, "gdi_sheet_cp%s", tag);
    sheet.save(name);
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail;
}
