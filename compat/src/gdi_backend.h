// Internal interface between gdi_api.cpp (Win32 GDI surface, compiled with the game's prefix) and
// gdi_coretext.mm (CoreText/CoreGraphics, compiled without it). Plain types only - no `long`, no Win32.
#pragma once
#include <stdint.h>

struct FFGdiFontReq {
    const char* const* faces; int nFaces;   // candidate decodings of lfFaceName (UTF-8), best first
    int height;                              // LOGFONT lfHeight (<0 em height, >0 cell height, 0 default)
    int weight, italic, charset, quality;    // charset: resolved (never DEFAULT_CHARSET)
};

struct FFGdiFontInfo {
    int ppem, ascent, descent, height;       // integer pixel metrics (height = ascent + descent)
    int extLeading, aveCharWidth, maxCharWidth;
    int underlinePos, underlineThick, strikePos;   // pixels below / above baseline
    int antialias, fakeBold;
    char family[64];                         // macOS family actually used
};

void* ffgdi_font_create(const FFGdiFontReq* req, FFGdiFontInfo* out);
void  ffgdi_font_release(void* font);
// Integer advance of each code point (0 for unmapped control characters).
void  ffgdi_font_advances(void* font, const uint32_t* cps, int n, int* adv);
// Rasterise code points with pens at penX[i] (pixels from the buffer's left edge) on the baseline
// `baseline` (pixel rows from the buffer's top). cov: w*h bytes, top row first; coverage is OR-ed in.
void  ffgdi_font_render(void* font, const uint32_t* cps, int n, const int* penX, int baseline,
                        uint8_t* cov, int w, int h);
// True if the face resolves to an installed font (directly or via the substitution table).
int   ffgdi_face_available(const char* faceUtf8);
// i-th Windows face name of the substitution table whose substitute is installed (ASCII names only); NULL at end.
const char* ffgdi_face_enum(int i);

// Code pages: decode n bytes into code points (DBCS aware). lens[i] = bytes consumed by cps[i]. Returns count.
int   ffgdi_decode(int codepage, const char* s, int n, uint32_t* cps, uint8_t* lens);
int   ffgdi_is_dbcs(int codepage);
