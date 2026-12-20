// GDI text backend on CoreText/CoreGraphics (offscreen bitmap contexts only - no window server needed).
// Compiled without the game prefix; talks to gdi_api.cpp through gdi_backend.h. Callers serialise access.
#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <string>
#include <unordered_map>
#include <vector>
#include "gdi_backend.h"

// ---------------------------------------------------------------- font substitution table (edit here)
// Windows face -> installed macOS families (first one installed wins).
// asc/desc: ascent/descent in ems replacing the substitute's own usWinAscent/usWinDescent, so line heights
// (tmHeight, extents, the game's glyph cells) match the Windows original: the CJK UI fonts of that era have
// a 1.0 em cell (internal leading 0). The split is chosen so the substitute's glyphs fit. 0 = font's own.
// scale: glyph size relative to the em, to fit a substitute's taller design into that cell.
// The Windows-side numbers are from memory, not measured (Gulim/MS Gothic/MingLiU/SimSun are not on macOS).
struct FaceMap { const char* win; const char* mac[3]; float asc, desc, scale; };
static const FaceMap kFaces[] = {
    {"Gulim",                {"Apple SD Gothic Neo", "AppleGothic"}, 0.86f, 0.14f, 1},
    {"GulimChe",             {"Apple SD Gothic Neo", "AppleGothic"}, 0.86f, 0.14f, 1},
    {"\xEA\xB5\xB4\xEB\xA6\xBC", {"Apple SD Gothic Neo", "AppleGothic"}, 0.86f, 0.14f, 1},          // 굴림
    {"Dotum",                {"Apple SD Gothic Neo", "AppleGothic"}, 0.86f, 0.14f, 1},
    {"\xEB\x8F\x8B\xEC\x9B\x80", {"Apple SD Gothic Neo", "AppleGothic"}, 0.86f, 0.14f, 1},          // 돋움
    {"Batang",               {"AppleMyungjo", "Apple SD Gothic Neo"}, 0.86f, 0.14f, 1},
    {"\xED\x9C\xB4\xEB\xA8\xBC\xEB\xA7\xA4\xEC\xA7\x81\xEC\xB2\xB4", {"Apple SD Gothic Neo"}, 0.86f, 0.14f, 1}, // 휴먼매직체
    {"\xEA\xB0\x80\xEC\x9D\x84\xEC\xB2\xB4", {"Apple SD Gothic Neo"}, 0.86f, 0.14f, 1},             // 가을체
    {"MS Gothic",            {"Hiragino Sans", "Hiragino Kaku Gothic ProN"}, 0.80f, 0.20f, 0.90f},
    {"\xEF\xBC\xAD\xEF\xBC\xB3 \xE3\x82\xB4\xE3\x82\xB7\xE3\x83\x83\xE3\x82\xAF", {"Hiragino Sans", "Hiragino Kaku Gothic ProN"}, 0.80f, 0.20f, 0.90f}, // ＭＳ ゴシック
    {"MingLiU",              {"PingFang TC", "Heiti TC"}, 0.78f, 0.22f, 0.92f},
    {"PMingLiU",             {"PingFang TC", "Heiti TC"}, 0.78f, 0.22f, 0.92f},
    {"\xE7\xB4\xB0\xE6\x98\x8E\xE9\xAB\x94", {"PingFang TC", "Heiti TC"}, 0.78f, 0.22f, 0.92f},         // 細明體
    {"SimSun",               {"PingFang SC", "Heiti SC"}, 0.78f, 0.22f, 0.92f},
    {"\xE5\xAE\x8B\xE4\xBD\x93", {"PingFang SC", "Heiti SC"}, 0.78f, 0.22f, 0.92f},                     // 宋体
    {"MS Sans Serif",        {"Microsoft Sans Serif", "Arial"}, 0, 0, 1},   // raster font on Windows
    {"MS Shell Dlg",         {"Microsoft Sans Serif", "Arial"}, 0, 0, 1},
    {"System",               {"Microsoft Sans Serif", "Arial"}, 0, 0, 1},
    // Installed on macOS as the same Microsoft fonts: listed so EnumFontFamiliesEx reports them.
    {"Arial", {"Arial"}, 0, 0, 1},             {"Arial Black", {"Arial Black", "Arial"}, 0, 0, 1},
    {"Verdana", {"Verdana"}, 0, 0, 1},         {"Tahoma", {"Tahoma", "Verdana"}, 0, 0, 1},
    {"Trebuchet MS", {"Trebuchet MS"}, 0, 0, 1}, {"Microsoft Sans Serif", {"Microsoft Sans Serif"}, 0, 0, 1},
    {"Times New Roman", {"Times New Roman"}, 0, 0, 1}, {"Courier New", {"Courier New"}, 0, 0, 1},
};
// Windows face used when the requested one is neither in the table nor installed (the font mapper picks by charset).
static const char* charsetDefault(int cs) {
    switch (cs) {
    case 129: case 130: return "Gulim";             // HANGUL, JOHAB
    case 128: return "MS Gothic";                   // SHIFTJIS
    case 134: return "SimSun";                      // GB2312
    case 136: return "MingLiU";                     // CHINESEBIG5
    case 222: return "Microsoft Sans Serif";        // THAI
    default:  return "Arial";
    }
}
// Windows' grayscale antialiasing honours the fonts' gasp tables, which for the classic UI fonts mean
// "no antialiasing" from 9 to 16 ppem (Gulim/MS Gothic use embedded bitmaps there). Calibration knob:
static int aaMinPpem() { static int v = getenv("FF_GDI_AA_MIN_PPEM") ? atoi(getenv("FF_GDI_AA_MIN_PPEM")) : 17; return v; }

// ---------------------------------------------------------------- font resolution
static CTFontRef createFamily(const char* fam, CGFloat size) {
    CFStringRef name = CFStringCreateWithCString(NULL, fam, kCFStringEncodingUTF8);
    if (!name) return NULL;
    // ask for the regular weight explicitly: a bare family can resolve to another face (PingFang -> Semibold)
    float regular = 0; CFNumberRef wt = CFNumberCreate(NULL, kCFNumberFloatType, &regular);
    const void* tk[] = {kCTFontWeightTrait}; const void* tv[] = {wt};
    CFDictionaryRef traits = CFDictionaryCreate(NULL, tk, tv, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const void* k[] = {kCTFontFamilyNameAttribute, kCTFontTraitsAttribute}; const void* v[] = {name, traits};
    CFDictionaryRef attrs = CFDictionaryCreate(NULL, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(traits); CFRelease(wt);
    CTFontDescriptorRef d = CTFontDescriptorCreateWithAttributes(attrs);
    CTFontRef f = CTFontCreateWithFontDescriptor(d, size, NULL);
    CFStringRef got = f ? CTFontCopyFamilyName(f) : NULL;   // CoreText substitutes silently; reject that
    bool ok = got && CFStringCompare(got, name, kCFCompareCaseInsensitive) == kCFCompareEqualTo;
    if (got) CFRelease(got);
    CFRelease(d); CFRelease(attrs); CFRelease(name);
    if (!ok && f) { CFRelease(f); f = NULL; }
    return f;
}
static bool installed(const char* fam) {
    static std::unordered_map<std::string, bool> cache;
    auto it = cache.find(fam);
    if (it != cache.end()) return it->second;
    CTFontRef f = createFamily(fam, 12);
    if (f) CFRelease(f);
    return cache[fam] = f != NULL;
}
static const FaceMap* findFace(const char* face) {
    for (const FaceMap& m : kFaces) if (strcasecmp(m.win, face) == 0) return &m;
    return NULL;
}
static const char* substitute(const FaceMap* m) {
    for (const char* fam : m->mac) if (fam && installed(fam)) return fam;
    return NULL;
}
// -> installed family, or NULL; sets asc/desc override from the table
static const char* resolve(const char* face, float* asc, float* desc, float* scale) {
    if (!face || !*face) return NULL;
    if (const FaceMap* m = findFace(face)) {
        if (const char* fam = substitute(m)) { *asc = m->asc; *desc = m->desc; *scale = m->scale; return fam; }
        return NULL;
    }
    return installed(face) ? face : NULL;
}
int ffgdi_face_available(const char* face) { float a, d, s; return resolve(face, &a, &d, &s) != NULL; }
const char* ffgdi_face_enum(int i) {
    for (const FaceMap& m : kFaces) {
        if ((unsigned char)m.win[0] >= 0x80 || !substitute(&m)) continue;
        if (i-- == 0) return m.win;
    }
    return NULL;
}

static unsigned be16(const UInt8* p) { return (p[0] << 8) | p[1]; }

struct Glyph { CTFontRef font; CGGlyph g; int adv; bool draw; };
struct FFFont {
    CTFontRef ct; int fakeBold, aa;
    std::unordered_map<uint32_t, Glyph> cache;
    ~FFFont() { for (auto& e : cache) CFRelease(e.second.font); CFRelease(ct); }
};

void* ffgdi_font_create(const FFGdiFontReq* req, FFGdiFontInfo* out) {
    float asc = 0, desc = 0, scale = 1;
    const char* fam = NULL;
    for (int i = 0; i < req->nFaces && !fam; i++) fam = resolve(req->faces[i], &asc, &desc, &scale);
    if (!fam) fam = resolve(charsetDefault(req->charset), &asc, &desc, &scale);
    if (!fam) fam = "Helvetica";
    CTFontRef base = createFamily(fam, 1000);
    if (!base) return NULL;
    if (asc <= 0 || desc <= 0) {    // Windows takes tmAscent/tmDescent from OS/2 usWinAscent/usWinDescent
        double upm = CTFontGetUnitsPerEm(base);
        CFDataRef os2 = CTFontCopyTable(base, kCTFontTableOS2, kCTFontTableOptionNoOptions);
        if (os2 && CFDataGetLength(os2) >= 78) {
            const UInt8* p = CFDataGetBytePtr(os2);
            asc = be16(p + 74) / upm; desc = be16(p + 76) / upm;
        } else { asc = CTFontGetAscent(base) / 1000; desc = CTFontGetDescent(base) / 1000; }
        if (os2) CFRelease(os2);
    }
    CFRelease(base);

    // lfHeight < 0: em height; > 0: cell height (ascent + descent). Ascent and descent are rounded
    // separately, as Windows does (Wine's test-verified formula), so tmHeight can differ from round(sum).
    double em = req->height < 0 ? -req->height : (req->height ? req->height : 16) / (asc + desc);
    int ppem = (int)fmax(1, lround(em));
    int ascent = (int)lround(em * asc), height = ascent + (int)lround(em * desc);

    CGFloat size = em * scale;
    CTFontRef f = createFamily(fam, size);
    if (!f) return NULL;
    bool wantBold = req->weight >= 600, wantItalic = req->italic != 0, fakeItalic = false;
    int fakeBold = 0;
    if (wantBold || wantItalic) {
        CTFontSymbolicTraits t = (wantBold ? kCTFontBoldTrait : 0) | (wantItalic ? kCTFontItalicTrait : 0);
        CTFontRef v = CTFontCreateCopyWithSymbolicTraits(f, size, NULL, t, t);
        if (!v && wantBold && wantItalic) {
            if ((v = CTFontCreateCopyWithSymbolicTraits(f, size, NULL, kCTFontBoldTrait, kCTFontBoldTrait))) fakeItalic = true;
            else if ((v = CTFontCreateCopyWithSymbolicTraits(f, size, NULL, kCTFontItalicTrait, kCTFontItalicTrait))) fakeBold = 1;
        }
        if (!v) { fakeBold = wantBold; fakeItalic = wantItalic; }
        else { CFRelease(f); f = v; }
    }
    if (fakeItalic) {   // GDI-style oblique simulation
        CGAffineTransform skew = CGAffineTransformMake(1, 0, 0.21, 1, 0, 0);
        CTFontRef v = CTFontCreateCopyWithAttributes(f, size, &skew, NULL);
        if (v) { CFRelease(f); f = v; }
    }

    FFFont* ff = new FFFont();
    ff->ct = f; ff->fakeBold = fakeBold;
    ff->aa = req->quality == 5 /*CLEARTYPE*/ ||
             (req->quality != 3 /*NONANTIALIASED*/ && req->quality != 1 /*DRAFT*/ && ppem >= aaMinPpem());

    memset(out, 0, sizeof(*out));
    out->ppem = ppem; out->height = height; out->ascent = ascent; out->descent = height - ascent;
    double hhea = CTFontGetAscent(f) + CTFontGetDescent(f) + CTFontGetLeading(f);
    out->extLeading = (int)fmax(0, lround(hhea - ppem * (asc + desc)));
    CFDataRef os2 = CTFontCopyTable(f, kCTFontTableOS2, kCTFontTableOptionNoOptions);
    if (os2 && CFDataGetLength(os2) >= 4)
        out->aveCharWidth = (int)lround((int16_t)be16(CFDataGetBytePtr(os2) + 2) * ppem / (double)CTFontGetUnitsPerEm(f));
    if (os2) CFRelease(os2);
    if (out->aveCharWidth <= 0) { uint32_t x = 'x'; ffgdi_font_advances(ff, &x, 1, &out->aveCharWidth); }
    out->maxCharWidth = (int)lround(CTFontGetBoundingBox(f).size.width) + fakeBold;
    out->underlinePos = (int)lround(-CTFontGetUnderlinePosition(f));
    out->underlineThick = (int)fmax(1, lround(CTFontGetUnderlineThickness(f)));
    out->strikePos = (int)lround(CTFontGetXHeight(f) / 2);
    out->antialias = ff->aa; out->fakeBold = fakeBold;
    strlcpy(out->family, fam, sizeof(out->family));
    return ff;
}

void ffgdi_font_release(void* font) { delete (FFFont*)font; }

static const Glyph& lookup(FFFont* f, uint32_t cp) {
    auto it = f->cache.find(cp);
    if (it != f->cache.end()) return it->second;
    UniChar u[2]; int n = 1;
    if (cp > 0xFFFF && cp <= 0x10FFFF) { cp -= 0x10000; u[0] = 0xD800 + (cp >> 10); u[1] = 0xDC00 + (cp & 0x3FF); n = 2; cp += 0x10000; }
    else u[0] = cp > 0xFFFF ? 0xFFFD : (UniChar)cp;
    CGGlyph g[2] = {0, 0};
    CTFontRef font = (CTFontRef)CFRetain(f->ct);
    bool ok = CTFontGetGlyphsForCharacters(font, u, g, n);
    if (!ok && cp >= 0x20) {    // font linking: let CoreText pick a font that has the character
        CFStringRef s = CFStringCreateWithCharacters(NULL, u, n);
        CTFontRef fb = CTFontCreateForString(f->ct, s, CFRangeMake(0, n));
        CFRelease(s);
        CGGlyph g2[2] = {0, 0};
        if (fb && CTFontGetGlyphsForCharacters(fb, u, g2, n)) { CFRelease(font); font = fb; g[0] = g2[0]; ok = true; }
        else if (fb) CFRelease(fb);
    }
    Glyph r = {font, g[0], 0, ok || cp >= 0x20};   // unmapped printable: .notdef box, like GDI's default char
    if (r.draw) {
        CGSize a; CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &r.g, &a, 1);
        r.adv = (int)lround(a.width);
        if (r.adv > 0) r.adv += f->fakeBold;
    }
    return f->cache[cp] = r;
}

void ffgdi_font_advances(void* font, const uint32_t* cps, int n, int* adv) {
    for (int i = 0; i < n; i++) adv[i] = lookup((FFFont*)font, cps[i]).adv;
}

void ffgdi_font_render(void* font, const uint32_t* cps, int n, const int* penX, int baseline, uint8_t* cov, int w, int h) {
    FFFont* f = (FFFont*)font;
    CGContextRef c = CGBitmapContextCreate(cov, w, h, 8, w, NULL, (CGBitmapInfo)kCGImageAlphaOnly);
    if (!c) return;
    CGContextSetShouldAntialias(c, f->aa);
    CGContextSetShouldSmoothFonts(c, false);
    CGContextSetShouldSubpixelPositionFonts(c, false);
    CGContextSetShouldSubpixelQuantizeFonts(c, false);
    CGContextSetGrayFillColor(c, 1, 1);
    for (int i = 0; i < n; i++) {
        const Glyph& g = lookup(f, cps[i]);
        if (!g.draw) continue;
        CGPoint p = CGPointMake(penX[i], h - baseline);
        CTFontDrawGlyphs(g.font, &g.g, &p, 1, c);
        if (f->fakeBold) { p.x += 1; CTFontDrawGlyphs(g.font, &g.g, &p, 1, c); }   // GDI emboldening: 1px smear
    }
    CGContextRelease(c);
}

// ---------------------------------------------------------------- code pages
int ffgdi_is_dbcs(int cp) { return cp == 932 || cp == 936 || cp == 949 || cp == 950; }
static bool isLead(int cp, unsigned b) {
    if (cp == 932) return (b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC);
    return ffgdi_is_dbcs(cp) && b >= 0x81 && b <= 0xFE;
}
static uint16_t decodeOne(CFStringEncoding enc, const UInt8* b, int n) {
    CFStringRef s = CFStringCreateWithBytes(NULL, b, n, enc, false);
    uint16_t r = 0xFFFF;   // undefined
    if (s && CFStringGetLength(s) == 1) r = CFStringGetCharacterAtIndex(s, 0);
    if (s) CFRelease(s);
    return r;
}
// Built once per code page: single bytes at [b], double bytes at [lead << 8 | trail]. BMP only (true for these).
static const std::vector<uint16_t>& table(int cp) {
    static std::unordered_map<int, std::vector<uint16_t>> tables;
    auto it = tables.find(cp);
    if (it != tables.end()) return it->second;
    std::vector<uint16_t>& t = tables[cp];
    CFStringEncoding enc = CFStringConvertWindowsCodepageToEncoding(cp);
    if (enc == kCFStringEncodingInvalidId) enc = kCFStringEncodingWindowsLatin1;
    t.assign(ffgdi_is_dbcs(cp) ? 0x10000 : 0x100, 0xFFFF);
    for (int b = 0; b < 0x100; b++) {
        UInt8 c = (UInt8)b;
        t[b] = b < 0x80 ? (uint16_t)b : decodeOne(enc, &c, 1);
        if (isLead(cp, b))
            for (int tr = 0x40; tr < 0x100; tr++) { UInt8 two[2] = {(UInt8)b, (UInt8)tr}; t[b << 8 | tr] = decodeOne(enc, two, 2); }
    }
    return t;
}
int ffgdi_decode(int cp, const char* s, int n, uint32_t* cps, uint8_t* lens) {
    const std::vector<uint16_t>& t = table(cp);
    int k = 0;
    for (int i = 0; i < n; k++) {
        unsigned b = (unsigned char)s[i];
        uint16_t u;
        if (isLead(cp, b) && i + 1 < n) { u = t[b << 8 | (unsigned char)s[i + 1]]; lens[k] = 2; }
        else { u = t[b]; lens[k] = 1; }
        cps[k] = u == 0xFFFF ? '?' : u;
        i += lens[k];
    }
    return k;
}
