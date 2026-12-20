// Win32 GDI subset used by the client: fonts, memory DCs, DIB sections, text metrics/extents/output.
// Compiled like the game (prefix header, `long` = int): only headers already pulled in by ff_prefix.h.
// Rasterising and font lookup live in gdi_coretext.mm (gdi_backend.h).
#include "gdi_backend.h"

namespace {

enum Kind { K_DC = 1, K_FONT, K_BITMAP, K_BRUSH, K_PEN, K_PALETTE };
struct Obj {
    int kind; int selected = 0; bool doomed = false, stock = false;
    explicit Obj(int k) : kind(k) {}
    virtual ~Obj() {}
};
struct Font : Obj {
    LOGFONTA a; LOGFONTW w; int charset; void* be = NULL; FFGdiFontInfo info;
    Font() : Obj(K_FONT) {}
    ~Font() { if (be) ffgdi_font_release(be); }
};
struct Bitmap : Obj {
    int w = 0, h = 0, bpp = 0, stride = 0; bool topDown = false; DWORD compression = BI_RGB;
    uint32_t mask[3] = {0, 0, 0}; int shift[3] = {0, 0, 0}, maxv[3] = {0, 0, 0};
    std::vector<RGBQUAD> pal; uint8_t* bits = NULL;
    Bitmap() : Obj(K_BITMAP) {}
    ~Bitmap() { free(bits); }
    uint8_t* row(int y) const { return bits + (size_t)(topDown ? y : h - 1 - y) * stride; }
};
struct Dc : Obj {
    Obj* sel[K_PALETTE + 1] = {};      // selected object per kind
    COLORREF text = 0, bk = 0xFFFFFF; int bkMode = OPAQUE; UINT align = 0; bool screen = false;
    Dc() : Obj(K_DC) {}
};

// ponytail: one recursive lock for all of GDI (callbacks of EnumFontFamiliesEx may re-enter);
// text rendering is not contended. Per-DC locks if that ever changes.
pthread_mutex_t g_mx;
std::set<Obj*> g_live;
struct Lock {
    Lock() {
        static pthread_once_t once = PTHREAD_ONCE_INIT;
        pthread_once(&once, [] {
            pthread_mutexattr_t a; pthread_mutexattr_init(&a);
            pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&g_mx, &a);
        });
        pthread_mutex_lock(&g_mx);
    }
    ~Lock() { pthread_mutex_unlock(&g_mx); }
};

template <class T> T* get(HANDLE h, int kind) {
    Obj* o = (Obj*)h;
    return o && g_live.count(o) && o->kind == kind && !o->doomed ? (T*)o : NULL;
}
Obj* track(Obj* o) { g_live.insert(o); return o; }
void destroy(Obj* o) { g_live.erase(o); delete o; }
void unselect(Obj* o) { if (o && --o->selected == 0 && o->doomed) destroy(o); }

// ---------------------------------------------------------------- code pages / charsets
int acp() {
    static int cp = getenv("FF_CODEPAGE") ? atoi(getenv("FF_CODEPAGE")) : 1252;
    return cp;
}
int charsetOfCp(int cp) {
    switch (cp) {
    case 932: return SHIFTJIS_CHARSET;  case 949: return HANGUL_CHARSET;   case 936: return GB2312_CHARSET;
    case 950: return CHINESEBIG5_CHARSET; case 1250: return EASTEUROPE_CHARSET; case 1251: return RUSSIAN_CHARSET;
    case 1253: return GREEK_CHARSET;    case 1254: return TURKISH_CHARSET; case 1255: return HEBREW_CHARSET;
    case 1256: return ARABIC_CHARSET;   case 1257: return BALTIC_CHARSET;  case 1258: return VIETNAMESE_CHARSET;
    case 874: return THAI_CHARSET;      default: return ANSI_CHARSET;
    }
}
// Code page GDI uses to decode narrow strings for a font of this charset.
int cpOfCharset(int cs) {
    switch (cs) {
    case SHIFTJIS_CHARSET: return 932;  case HANGUL_CHARSET: return 949;   case GB2312_CHARSET: return 936;
    case CHINESEBIG5_CHARSET: return 950; case EASTEUROPE_CHARSET: return 1250; case RUSSIAN_CHARSET: return 1251;
    case GREEK_CHARSET: return 1253;    case TURKISH_CHARSET: return 1254; case HEBREW_CHARSET: return 1255;
    case ARABIC_CHARSET: return 1256;   case BALTIC_CHARSET: return 1257;  case VIETNAMESE_CHARSET: return 1258;
    case THAI_CHARSET: return 874;
    case ANSI_CHARSET: return ffgdi_is_dbcs(acp()) ? acp() : 1252;   // CJK Windows associates ANSI fonts with the ACP
    default: return acp();
    }
}
void utf8(uint32_t c, std::string& o) {
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
    else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 0x3F)); o += (char)(0x80 | (c >> 6 & 0x3F)); o += (char)(0x80 | (c & 0x3F)); }
}
struct Text { std::vector<uint32_t> cps; std::vector<uint8_t> lens; };
void decodeA(int cp, const char* s, int n, Text& t) {
    t.cps.resize(n); t.lens.resize(n);
    n = ffgdi_decode(cp, s, n, t.cps.data(), t.lens.data());
    t.cps.resize(n); t.lens.resize(n);
}
void decodeW(const WCHAR* s, int n, Text& t) {
    t.cps.assign(s, s + n); t.lens.assign(n, 1);
}

// ---------------------------------------------------------------- fonts
Font* makeFont(const LOGFONTA* la, const LOGFONTW* lw) {
    Font* f = new Font();
    std::vector<std::string> faces;
    if (la) {
        f->a = *la; f->w = {};
        memcpy(&f->w, la, offsetof(LOGFONTA, lfFaceName));
        // The face name's bytes are in whatever code page the game's data was written in (FlyFF's tables
        // carry Japanese/Chinese names as raw CP932/CP950 bytes) - try the ACP first, then the CJK pages.
        int cps[] = {acp(), 949, 932, 950, 936};
        size_t len = strnlen(la->lfFaceName, LF_FACESIZE);
        for (int cp : cps) {
            Text t; decodeA(cp, la->lfFaceName, (int)len, t);
            std::string s;
            for (uint32_t c : t.cps) utf8(c, s);
            if (std::find(faces.begin(), faces.end(), s) == faces.end()) faces.push_back(s);
            if (cp == acp()) for (size_t i = 0; i < t.cps.size() && i < LF_FACESIZE - 1; i++) f->w.lfFaceName[i] = t.cps[i];
        }
    } else {
        f->w = *lw; f->a = {};
        memcpy(&f->a, lw, offsetof(LOGFONTA, lfFaceName));
        std::string s;
        for (int i = 0; i < LF_FACESIZE && lw->lfFaceName[i]; i++) utf8(lw->lfFaceName[i], s);
        faces.push_back(s);
        for (int i = 0; i < LF_FACESIZE - 1 && lw->lfFaceName[i]; i++)
            f->a.lfFaceName[i] = lw->lfFaceName[i] < 0x80 ? (char)lw->lfFaceName[i] : '?';
    }
    f->charset = f->a.lfCharSet == DEFAULT_CHARSET || f->a.lfCharSet == OEM_CHARSET ? charsetOfCp(acp()) : f->a.lfCharSet;
    std::vector<const char*> fp;
    for (auto& s : faces) fp.push_back(s.c_str());
    FFGdiFontReq req = {fp.data(), (int)fp.size(), (int)f->a.lfHeight, f->a.lfWeight ? (int)f->a.lfWeight : FW_NORMAL,
                        f->a.lfItalic, f->charset, f->a.lfQuality};
    f->be = ffgdi_font_create(&req, &f->info);
    if (!f->be) { delete f; return NULL; }
    track(f);
    return f;
}
Font* stockFont(int idx) {
    static std::map<int, Font*> fonts;
    Font*& f = fonts[idx];
    if (!f) {
        LOGFONTA lf = {};
        switch (idx) {
        case OEM_FIXED_FONT: case ANSI_FIXED_FONT: case SYSTEM_FIXED_FONT:
            lf.lfHeight = -13; strcpy(lf.lfFaceName, "Courier New"); break;
        case ANSI_VAR_FONT: lf.lfHeight = -11; strcpy(lf.lfFaceName, "MS Sans Serif"); break;
        case DEFAULT_GUI_FONT: lf.lfHeight = -11; strcpy(lf.lfFaceName, "MS Shell Dlg"); break;
        default: lf.lfHeight = 16; lf.lfWeight = FW_BOLD; strcpy(lf.lfFaceName, "System"); break;
        }
        lf.lfCharSet = DEFAULT_CHARSET;
        f = makeFont(&lf, NULL);
        if (f) f->stock = true;
    }
    return f;
}
Font* dcFont(Dc* dc) { return dc->sel[K_FONT] ? (Font*)dc->sel[K_FONT] : stockFont(SYSTEM_FONT); }

void layout(Font* f, const Text& t, const INT* dx, std::vector<int>& adv, int& total) {
    adv.resize(t.cps.size());
    ffgdi_font_advances(f->be, t.cps.data(), (int)t.cps.size(), adv.data());
    total = 0;
    for (size_t i = 0, b = 0; i < adv.size(); b += t.lens[i], i++) {
        if (dx) { adv[i] = 0; for (int k = 0; k < t.lens[i]; k++) adv[i] += dx[b + k]; }   // A: one dx per byte
        total += adv[i];
    }
}
template <class TM> void fillMetrics(Font* f, TM* tm) {
    const FFGdiFontInfo& i = f->info;
    memset(tm, 0, sizeof(*tm));
    tm->tmHeight = i.height; tm->tmAscent = i.ascent; tm->tmDescent = i.descent;
    tm->tmInternalLeading = i.height > i.ppem ? i.height - i.ppem : 0;
    tm->tmExternalLeading = i.extLeading; tm->tmAveCharWidth = i.aveCharWidth; tm->tmMaxCharWidth = i.maxCharWidth;
    tm->tmWeight = f->a.lfWeight ? f->a.lfWeight : FW_NORMAL;
    tm->tmDigitizedAspectX = tm->tmDigitizedAspectY = 96;
    tm->tmFirstChar = 0x1E; tm->tmLastChar = sizeof(tm->tmFirstChar) == 1 ? 0xFF : 0xFFFC;
    tm->tmDefaultChar = 0x1F; tm->tmBreakChar = 0x20;
    tm->tmItalic = f->a.lfItalic; tm->tmUnderlined = f->a.lfUnderline; tm->tmStruckOut = f->a.lfStrikeOut;
    tm->tmPitchAndFamily = ((f->a.lfPitchAndFamily & 3) == FIXED_PITCH ? 0 : TMPF_FIXED_PITCH) | TMPF_VECTOR |
                           TMPF_TRUETYPE | (f->a.lfPitchAndFamily & 0xF0);
    tm->tmCharSet = (BYTE)f->charset;
}

// ---------------------------------------------------------------- pixels
void setMasks(Bitmap* b, uint32_t r, uint32_t g, uint32_t bl) {
    uint32_t m[3] = {r, g, bl};
    for (int c = 0; c < 3; c++) {
        b->mask[c] = m[c]; b->shift[c] = m[c] ? __builtin_ctz(m[c]) : 0;
        b->maxv[c] = m[c] ? (int)(m[c] >> b->shift[c]) : 0;
    }
}
void getPx(const Bitmap* b, int x, int y, int rgb[3]) {
    const uint8_t* p = b->row(y);
    if (b->bpp == 24) { rgb[0] = p[x * 3 + 2]; rgb[1] = p[x * 3 + 1]; rgb[2] = p[x * 3]; return; }
    if (b->bpp == 16 || b->bpp == 32) {
        uint32_t v = b->bpp == 16 ? ((const uint16_t*)p)[x] : ((const uint32_t*)p)[x];
        for (int c = 0; c < 3; c++) rgb[c] = b->maxv[c] ? (int)(((v & b->mask[c]) >> b->shift[c]) * 255 / b->maxv[c]) : 0;
        return;
    }
    int idx = b->bpp == 8 ? p[x] : b->bpp == 4 ? (p[x >> 1] >> (x & 1 ? 0 : 4)) & 15 : (p[x >> 3] >> (7 - (x & 7))) & 1;
    RGBQUAD q = idx < (int)b->pal.size() ? b->pal[idx] : RGBQUAD{0, 0, 0, 0};
    rgb[0] = q.rgbRed; rgb[1] = q.rgbGreen; rgb[2] = q.rgbBlue;
}
// ponytail: no writes into palette (<= 8 bpp) bitmaps; the game only draws into 16/32 bpp. Add nearest-colour if needed.
void putPx(Bitmap* b, int x, int y, const int rgb[3]) {
    uint8_t* p = b->row(y);
    if (b->bpp == 24) { p[x * 3 + 2] = rgb[0]; p[x * 3 + 1] = rgb[1]; p[x * 3] = rgb[2]; return; }
    if (b->bpp != 16 && b->bpp != 32) return;
    uint32_t v = 0;   // like GDI, unused bits (alpha of a 32 bpp DIB) end up 0
    for (int c = 0; c < 3; c++) v |= (uint32_t)((rgb[c] * b->maxv[c] + 127) / 255) << b->shift[c];
    if (b->bpp == 16) ((uint16_t*)p)[x] = (uint16_t)v; else ((uint32_t*)p)[x] = v;
}
void fillRect(Bitmap* b, RECT r, COLORREF c) {
    r.left = (std::max)(r.left, (LONG)0); r.top = (std::max)(r.top, (LONG)0);
    r.right = (std::min)(r.right, (LONG)b->w); r.bottom = (std::min)(r.bottom, (LONG)b->h);
    int rgb[3] = {GetRValue(c), GetGValue(c), GetBValue(c)};
    for (int y = r.top; y < r.bottom; y++) for (int x = r.left; x < r.right; x++) putPx(b, x, y, rgb);
}
RECT intersect(RECT a, RECT b) {
    RECT r = {(std::max)(a.left, b.left), (std::max)(a.top, b.top), (std::min)(a.right, b.right), (std::min)(a.bottom, b.bottom)};
    if (r.right < r.left) r.right = r.left;
    if (r.bottom < r.top) r.bottom = r.top;
    return r;
}

BOOL extent(HDC hdc, const Text& t, LPSIZE size) {
    Dc* dc = get<Dc>(hdc, K_DC);
    if (size) size->cx = size->cy = 0;
    Font* f = dc ? dcFont(dc) : NULL;
    if (!f || !size) return FALSE;
    std::vector<int> adv; int total;
    layout(f, t, NULL, adv, total);
    size->cx = total; size->cy = f->info.height;
    return TRUE;
}

BOOL textOut(HDC hdc, int x, int y, UINT opt, const RECT* rc, const Text& t, const INT* dx) {
    Dc* dc = get<Dc>(hdc, K_DC);
    Font* f = dc ? dcFont(dc) : NULL;
    if (!f) return FALSE;
    Bitmap* b = (Bitmap*)dc->sel[K_BITMAP];
    if (!b || !b->bits) return TRUE;   // screen DC: nothing to draw into
    const FFGdiFontInfo& fi = f->info;
    std::vector<int> adv; int total;
    layout(f, t, dx, adv, total);

    if ((dc->align & TA_CENTER) == TA_CENTER) x -= total / 2;
    else if (dc->align & TA_RIGHT) x -= total;
    int baseline = (dc->align & TA_BASELINE) == TA_BASELINE ? y : (dc->align & TA_BOTTOM) ? y - fi.descent : y + fi.ascent;
    int top = baseline - fi.ascent;

    RECT clip = {0, 0, b->w, b->h};
    if ((opt & ETO_CLIPPED) && rc) clip = intersect(clip, *rc);
    if ((opt & ETO_OPAQUE) && rc) fillRect(b, *rc, dc->bk);
    if (dc->bkMode == OPAQUE) fillRect(b, intersect(clip, RECT{x, top, x + total, top + fi.height}), dc->bk);

    // rasterise into a coverage buffer around the text cell (room for overhangs), clipped
    RECT box = intersect(clip, RECT{x - fi.ppem, top - fi.ppem, x + total + 2 * fi.ppem, top + fi.height + fi.ppem});
    int w = box.right - box.left, h = box.bottom - box.top;
    if (w > 0 && h > 0 && !t.cps.empty()) {
        std::vector<uint8_t> cov((size_t)w * h, 0);
        std::vector<int> pen(adv.size());
        for (size_t i = 0, px = x - box.left; i < adv.size(); px += adv[i], i++) pen[i] = (int)px;
        ffgdi_font_render(f->be, t.cps.data(), (int)t.cps.size(), pen.data(), baseline - box.top, cov.data(), w, h);
        int col[3] = {GetRValue(dc->text), GetGValue(dc->text), GetBValue(dc->text)};
        for (int yy = 0; yy < h; yy++)
            for (int xx = 0; xx < w; xx++) {
                int a = cov[(size_t)yy * w + xx];
                if (!a) continue;
                int px[3];
                if (a < 255) { getPx(b, box.left + xx, box.top + yy, px); for (int c = 0; c < 3; c++) px[c] += (col[c] - px[c]) * a / 255; }
                putPx(b, box.left + xx, box.top + yy, a < 255 ? px : col);
            }
    }
    if (f->a.lfUnderline)
        fillRect(b, intersect(clip, RECT{x, baseline + fi.underlinePos, x + total, baseline + fi.underlinePos + fi.underlineThick}), dc->text);
    if (f->a.lfStrikeOut)
        fillRect(b, intersect(clip, RECT{x, baseline - fi.strikePos, x + total, baseline - fi.strikePos + fi.underlineThick}), dc->text);
    return TRUE;
}

Dc* screenDc() {
    static Dc* dc;
    if (!dc) { dc = new Dc(); dc->screen = true; dc->stock = true; track(dc); }
    return dc;
}
Obj* stockObj(int idx) {
    static std::map<int, Obj*> objs;
    Obj*& o = objs[idx];
    if (!o) {
        int k = idx <= NULL_BRUSH ? K_BRUSH : idx <= NULL_PEN ? K_PEN : idx == DEFAULT_PALETTE ? K_PALETTE : 0;
        if (!k) return NULL;
        o = track(new Obj(k)); o->stock = true;
    }
    return o;
}
Bitmap* stockBitmap() {   // what a fresh memory DC has selected: 1x1 monochrome
    static Bitmap* b;
    if (!b) {
        b = new Bitmap(); b->w = b->h = 1; b->bpp = 1; b->stride = 4; b->bits = (uint8_t*)calloc(1, 4);
        b->pal = {RGBQUAD{0, 0, 0, 0}, RGBQUAD{255, 255, 255, 0}}; b->stock = true; track(b);
    }
    return b;
}

} // namespace

// ================================================================= API
HDC GetDC(HWND) { Lock l; return screenDc(); }
int ReleaseDC(HWND, HDC) { return 1; }
HDC CreateCompatibleDC(HDC) {
    Lock l;
    Dc* dc = new Dc();
    track(dc);
    SelectObject(dc, stockBitmap());
    SelectObject(dc, stockFont(SYSTEM_FONT));
    SelectObject(dc, stockObj(WHITE_BRUSH));
    SelectObject(dc, stockObj(BLACK_PEN));
    return dc;
}
BOOL DeleteDC(HDC h) {
    Lock l;
    Dc* dc = get<Dc>(h, K_DC);
    if (!dc || dc->screen) return dc != NULL;
    for (Obj* o : dc->sel) unselect(o);
    destroy(dc);
    return TRUE;
}
int GetDeviceCaps(HDC h, int index) {
    Lock l;
    Dc* dc = get<Dc>(h, K_DC);
    Bitmap* b = dc && !dc->screen ? (Bitmap*)dc->sel[K_BITMAP] : NULL;
    switch (index) {
    case LOGPIXELSX: case LOGPIXELSY: return 96;
    case BITSPIXEL: return b ? b->bpp : 32;
    case PLANES: return 1;
    case TECHNOLOGY: return DT_RASDISPLAY;
    case HORZRES: return b ? b->w : 0;   // ponytail: screen size unknown here (no window server); nobody asks
    case VERTRES: return b ? b->h : 0;
    default: return 0;
    }
}
int SetMapMode(HDC h, int) { Lock l; return get<Dc>(h, K_DC) ? MM_TEXT : 0; }

HGDIOBJ SelectObject(HDC h, HGDIOBJ obj) {
    Lock l;
    Dc* dc = get<Dc>(h, K_DC);
    Obj* o = (Obj*)obj;
    if (!dc || !o || !g_live.count(o) || o->doomed || o->kind == K_DC) return NULL;
    if (o->kind == K_BITMAP && dc->screen) return NULL;
    Obj* old = dc->sel[o->kind];
    dc->sel[o->kind] = o; o->selected++;
    if (old) { old->selected--; }   // returned to the caller: keep alive even if doomed until reselected/deleted
    if (old && old->selected == 0 && old->doomed) { destroy(old); return NULL; }
    return old;
}
BOOL DeleteObject(HGDIOBJ h) {
    Lock l;
    Obj* o = (Obj*)h;
    if (!o || !g_live.count(o) || o->kind == K_DC || o->doomed) return FALSE;
    if (o->stock) return TRUE;
    if (o->selected) o->doomed = true;   // still selected: freed when deselected (Windows would leak it)
    else destroy(o);
    return TRUE;
}
HGDIOBJ GetStockObject(int idx) {
    Lock l;
    switch (idx) {
    case OEM_FIXED_FONT: case ANSI_FIXED_FONT: case ANSI_VAR_FONT: case SYSTEM_FONT: case DEVICE_DEFAULT_FONT:
    case SYSTEM_FIXED_FONT: case DEFAULT_GUI_FONT: return stockFont(idx);
    default: return stockObj(idx);
    }
}
static int getObject(HGDIOBJ h, int cb, LPVOID out, bool wide) {
    Lock l;
    Obj* o = (Obj*)h;
    if (!o || !g_live.count(o)) return 0;
    if (o->kind == K_BITMAP) {
        Bitmap* b = (Bitmap*)o;
        if (!out) return sizeof(BITMAP);
        if (cb < (int)sizeof(BITMAP)) return 0;
        BITMAP bm = {0, b->w, b->h, b->stride, 1, (WORD)b->bpp, b->bits};
        memcpy(out, &bm, sizeof(bm));
        return sizeof(BITMAP);
    }
    if (o->kind == K_FONT) {
        Font* f = (Font*)o;
        int n = wide ? sizeof(LOGFONTW) : sizeof(LOGFONTA);
        if (!out) return n;
        n = (std::min)(n, cb);
        memcpy(out, wide ? (void*)&f->w : (void*)&f->a, n);
        return n;
    }
    return 0;
}
int GetObjectA(HGDIOBJ h, int cb, LPVOID out) { return getObject(h, cb, out, false); }
int GetObjectW(HGDIOBJ h, int cb, LPVOID out) { return getObject(h, cb, out, true); }

static void fillLogFont(LOGFONTA& lf, int h, int w, int esc, int ori, int wt, DWORD it, DWORD ul, DWORD so, DWORD cs,
                        DWORD op, DWORD cp, DWORD q, DWORD pf) {
    lf.lfHeight = h; lf.lfWidth = w; lf.lfEscapement = esc; lf.lfOrientation = ori; lf.lfWeight = wt;
    lf.lfItalic = (BYTE)it; lf.lfUnderline = (BYTE)ul; lf.lfStrikeOut = (BYTE)so; lf.lfCharSet = (BYTE)cs;
    lf.lfOutPrecision = (BYTE)op; lf.lfClipPrecision = (BYTE)cp; lf.lfQuality = (BYTE)q; lf.lfPitchAndFamily = (BYTE)pf;
}
HFONT CreateFontA(int h, int w, int esc, int ori, int wt, DWORD it, DWORD ul, DWORD so, DWORD cs, DWORD op, DWORD cp,
                  DWORD q, DWORD pf, LPCSTR face) {
    LOGFONTA lf = {};
    fillLogFont(lf, h, w, esc, ori, wt, it, ul, so, cs, op, cp, q, pf);
    if (face) strncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    return CreateFontIndirectA(&lf);
}
HFONT CreateFontW(int h, int w, int esc, int ori, int wt, DWORD it, DWORD ul, DWORD so, DWORD cs, DWORD op, DWORD cp,
                  DWORD q, DWORD pf, LPCWSTR face) {
    LOGFONTW lf = {};
    fillLogFont(*(LOGFONTA*)&lf, h, w, esc, ori, wt, it, ul, so, cs, op, cp, q, pf);   // identical leading fields
    for (int i = 0; face && face[i] && i < LF_FACESIZE - 1; i++) lf.lfFaceName[i] = face[i];
    return CreateFontIndirectW(&lf);
}
HFONT CreateFontIndirectA(const LOGFONTA* lf) { Lock l; return lf ? makeFont(lf, NULL) : NULL; }
HFONT CreateFontIndirectW(const LOGFONTW* lf) { Lock l; return lf ? makeFont(NULL, lf) : NULL; }

int EnumFontFamiliesExA(HDC, LPLOGFONTA lf, FONTENUMPROCA proc, LPARAM lParam, DWORD) {
    Lock l;
    if (!lf || !proc) return 0;
    auto report = [&](const char* face) {
        LOGFONTA e = *lf;
        e.lfHeight = -16; e.lfWeight = FW_NORMAL;
        if (face != lf->lfFaceName) { memset(e.lfFaceName, 0, LF_FACESIZE); strncpy(e.lfFaceName, face, LF_FACESIZE - 1); }
        Font* f = makeFont(&e, NULL);
        if (!f) return 1;
        if (e.lfCharSet == DEFAULT_CHARSET) e.lfCharSet = (BYTE)f->charset;
        TEXTMETRICA tm; fillMetrics(f, &tm);
        destroy(f);
        return proc(&e, &tm, TRUETYPE_FONTTYPE, lParam);
    };
    if (lf->lfFaceName[0]) {
        int cps[] = {acp(), 949, 932, 950, 936};
        for (int cp : cps) {
            Text t; decodeA(cp, lf->lfFaceName, (int)strnlen(lf->lfFaceName, LF_FACESIZE), t);
            std::string s;
            for (uint32_t c : t.cps) utf8(c, s);
            if (ffgdi_face_available(s.c_str())) return report(lf->lfFaceName);
        }
        return 1;
    }
    int ret = 1;
    for (int i = 0; const char* face = ffgdi_face_enum(i); i++)
        if ((ret = report(face)) == 0) break;
    return ret;
}

COLORREF SetTextColor(HDC h, COLORREF c) { Lock l; Dc* d = get<Dc>(h, K_DC); if (!d) return CLR_INVALID; std::swap(d->text, c); return c; }
COLORREF GetTextColor(HDC h) { Lock l; Dc* d = get<Dc>(h, K_DC); return d ? d->text : CLR_INVALID; }
COLORREF SetBkColor(HDC h, COLORREF c) { Lock l; Dc* d = get<Dc>(h, K_DC); if (!d) return CLR_INVALID; std::swap(d->bk, c); return c; }
COLORREF GetBkColor(HDC h) { Lock l; Dc* d = get<Dc>(h, K_DC); return d ? d->bk : CLR_INVALID; }
int SetBkMode(HDC h, int m) { Lock l; Dc* d = get<Dc>(h, K_DC); if (!d) return 0; std::swap(d->bkMode, m); return m; }
int GetBkMode(HDC h) { Lock l; Dc* d = get<Dc>(h, K_DC); return d ? d->bkMode : 0; }
UINT SetTextAlign(HDC h, UINT a) { Lock l; Dc* d = get<Dc>(h, K_DC); if (!d) return GDI_ERROR; std::swap(d->align, a); return a; }
UINT GetTextAlign(HDC h) { Lock l; Dc* d = get<Dc>(h, K_DC); return d ? d->align : GDI_ERROR; }

static int cpOfDc(HDC h) { Dc* d = get<Dc>(h, K_DC); return d ? cpOfCharset(dcFont(d)->charset) : acp(); }
BOOL GetTextExtentPoint32A(HDC h, LPCSTR s, int n, LPSIZE size) {
    Lock l; Text t;
    if (n < 0 || (n && !s)) return FALSE;
    decodeA(cpOfDc(h), s, n, t);
    return extent(h, t, size);
}
BOOL GetTextExtentPoint32W(HDC h, LPCWSTR s, int n, LPSIZE size) {
    Lock l; Text t;
    if (n < 0 || (n && !s)) return FALSE;
    decodeW(s, n, t);
    return extent(h, t, size);
}
BOOL GetTextMetricsA(HDC h, LPTEXTMETRICA tm) {
    Lock l; Dc* d = get<Dc>(h, K_DC); Font* f = d ? dcFont(d) : NULL;
    if (!f || !tm) return FALSE;
    fillMetrics(f, tm);
    return TRUE;
}
BOOL GetTextMetricsW(HDC h, LPTEXTMETRICW tm) {
    Lock l; Dc* d = get<Dc>(h, K_DC); Font* f = d ? dcFont(d) : NULL;
    if (!f || !tm) return FALSE;
    fillMetrics(f, tm);
    return TRUE;
}
BOOL ExtTextOutA(HDC h, int x, int y, UINT opt, const RECT* rc, LPCSTR s, UINT n, const INT* dx) {
    Lock l; Text t;
    if (n && !s) return FALSE;
    decodeA(cpOfDc(h), s, (int)n, t);
    return textOut(h, x, y, opt, rc, t, dx);
}
BOOL ExtTextOutW(HDC h, int x, int y, UINT opt, const RECT* rc, LPCWSTR s, UINT n, const INT* dx) {
    Lock l; Text t;
    if (n && !s) return FALSE;
    decodeW(s, (int)n, t);
    return textOut(h, x, y, opt, rc, t, dx);
}
BOOL TextOutA(HDC h, int x, int y, LPCSTR s, int n) { return n >= 0 && ExtTextOutA(h, x, y, 0, NULL, s, n, NULL); }
BOOL TextOutW(HDC h, int x, int y, LPCWSTR s, int n) { return n >= 0 && ExtTextOutW(h, x, y, 0, NULL, s, n, NULL); }

HBITMAP CreateDIBSection(HDC, const BITMAPINFO* bmi, UINT usage, void** bits, HANDLE, DWORD) {
    Lock l;
    if (bits) *bits = NULL;
    if (!bmi) return NULL;
    const BITMAPINFOHEADER& bh = bmi->bmiHeader;
    int bpp = bh.biBitCount;
    bool okBpp = bpp == 1 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32;
    bool okComp = bh.biCompression == BI_RGB || (bh.biCompression == BI_BITFIELDS && (bpp == 16 || bpp == 32));
    if (bh.biSize < sizeof(BITMAPINFOHEADER) || bh.biWidth <= 0 || bh.biHeight == 0 || !okBpp || !okComp) return NULL;
    Bitmap* b = new Bitmap();
    b->w = bh.biWidth; b->h = bh.biHeight < 0 ? -bh.biHeight : bh.biHeight; b->topDown = bh.biHeight < 0;
    b->bpp = bpp; b->compression = bh.biCompression;
    b->stride = ((b->w * bpp + 31) / 32) * 4;
    const DWORD* m = (const DWORD*)bmi->bmiColors;
    if (bh.biCompression == BI_BITFIELDS) setMasks(b, m[0], m[1], m[2]);
    else if (bpp == 16) setMasks(b, 0x7C00, 0x03E0, 0x001F);
    else setMasks(b, 0xFF0000, 0x00FF00, 0x0000FF);
    if (bpp <= 8 && usage == DIB_RGB_COLORS) {
        int n = bh.biClrUsed ? (int)bh.biClrUsed : 1 << bpp;
        b->pal.assign(bmi->bmiColors, bmi->bmiColors + n);
    }
    b->bits = (uint8_t*)calloc((size_t)b->stride, b->h);
    if (!b->bits) { delete b; return NULL; }
    track(b);
    if (bits) *bits = b->bits;
    return b;
}
int GetDIBits(HDC, HBITMAP hbm, UINT start, UINT lines, LPVOID out, LPBITMAPINFO bmi, UINT) {
    Lock l;
    Bitmap* b = get<Bitmap>(hbm, K_BITMAP);
    if (!b || !bmi) return 0;
    BITMAPINFOHEADER& bh = bmi->bmiHeader;
    if (!out) {   // query: describe the bitmap
        bh.biWidth = b->w; bh.biHeight = b->topDown ? -b->h : b->h; bh.biPlanes = 1; bh.biBitCount = (WORD)b->bpp;
        bh.biCompression = b->compression; bh.biSizeImage = (DWORD)(b->stride * b->h);
        return b->h;
    }
    bool topDown = bh.biHeight < 0;
    Bitmap row;   // one-row view of the caller's buffer (never owns it)
    row.w = b->w; row.h = 1; row.topDown = true; row.bpp = bh.biBitCount; row.stride = ((row.w * row.bpp + 31) / 32) * 4;
    if (row.bpp != 16 && row.bpp != 24 && row.bpp != 32) return 0;   // ponytail: no palette destinations
    const DWORD* m = (const DWORD*)bmi->bmiColors;
    if (bh.biCompression == BI_BITFIELDS) setMasks(&row, m[0], m[1], m[2]);
    else if (row.bpp == 16) setMasks(&row, 0x7C00, 0x03E0, 0x001F);
    else setMasks(&row, 0xFF0000, 0x00FF00, 0x0000FF);
    int n = 0;
    for (UINT j = 0; j < lines && start + j < (UINT)b->h; j++, n++) {
        // scan line `start + j` counts from the bottom for a bottom-up request, from the top otherwise
        int ys = topDown ? (int)(start + j) : b->h - 1 - (int)(start + j);
        row.bits = (uint8_t*)out + (size_t)j * row.stride;
        for (int x = 0; x < b->w; x++) { int rgb[3]; getPx(b, x, ys, rgb); putPx(&row, x, 0, rgb); }
    }
    row.bits = NULL;
    return n;
}
