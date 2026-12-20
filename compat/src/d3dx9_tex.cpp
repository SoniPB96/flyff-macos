// D3DX9 textures: image decoding (DDS incl. DXT1-5 and mip chains, BMP, TGA, PNG, JPG), D3DXCheckTextureRequirements,
// D3DXCreateTexture, D3DXCreateTextureFromFile[Ex|InMemoryEx], D3DXGetImageInfoFromFile[InMemory], D3DXSaveSurfaceToFile.
// Pipeline: file -> levels in the file's own format -> (direct upload) or ARGB8888 -> colour key -> resize -> mips -> encode.
#include <d3dx9.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#undef min
#undef max
// Self-contained: plain libc, not the kernel package's fopen/printf redirections (ff_api_kernel.h); this code
// translates '\\' itself and prints nothing MSVC-specific.
#undef fopen
#undef printf
#undef fprintf
#undef sprintf
#undef snprintf
#undef vsnprintf

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include "stb_image_write.h"

typedef std::vector<uint32_t> Argb;  // 0xAARRGGBB, row-major, tightly packed

// ---------------------------------------------------------------- formats
static bool isDxt(D3DFORMAT f) {
    return f == D3DFMT_DXT1 || f == D3DFMT_DXT2 || f == D3DFMT_DXT3 || f == D3DFMT_DXT4 || f == D3DFMT_DXT5;
}
static int blockBytes(D3DFORMAT f) { return f == D3DFMT_DXT1 ? 8 : 16; }

static int pixelBytes(D3DFORMAT f) {
    switch (f) {
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: case D3DFMT_A8B8G8R8: case D3DFMT_X8B8G8R8: return 4;
    case D3DFMT_R8G8B8: return 3;
    case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4: case D3DFMT_X4R4G4B4:
    case D3DFMT_A8L8: return 2;
    case D3DFMT_A8: case D3DFMT_L8: case D3DFMT_P8: return 1;
    default: return 0;  // unsupported (or compressed)
    }
}

static bool hasAlpha(D3DFORMAT f) {
    switch (f) {
    case D3DFMT_A8R8G8B8: case D3DFMT_A8B8G8R8: case D3DFMT_A1R5G5B5: case D3DFMT_A4R4G4B4: case D3DFMT_A8:
    case D3DFMT_A8L8: case D3DFMT_P8: case D3DFMT_DXT2: case D3DFMT_DXT3: case D3DFMT_DXT4: case D3DFMT_DXT5: return true;
    default: return false;
    }
}

static bool supported(D3DFORMAT f) { return isDxt(f) || pixelBytes(f) > 0; }

static size_t levelSize(D3DFORMAT f, UINT w, UINT h) {
    if (isDxt(f)) return (size_t)((w + 3) / 4) * ((h + 3) / 4) * blockBytes(f);
    return (size_t)w * h * pixelBytes(f);
}

static inline uint32_t ex5(uint32_t v) { return (v << 3) | (v >> 2); }
static inline uint32_t ex6(uint32_t v) { return (v << 2) | (v >> 4); }
static inline uint32_t q(uint32_t v, uint32_t maxv) { return (v * maxv + 127) / 255; }
static inline uint32_t argb(uint32_t a, uint32_t r, uint32_t g, uint32_t b) { return a << 24 | r << 16 | g << 8 | b; }

static uint32_t decodePixel(D3DFORMAT f, const uint8_t* p, const PALETTEENTRY* pal) {
    uint32_t v;
    switch (f) {
    case D3DFMT_A8R8G8B8: memcpy(&v, p, 4); return v;
    case D3DFMT_X8R8G8B8: memcpy(&v, p, 4); return v | 0xFF000000u;
    case D3DFMT_A8B8G8R8: memcpy(&v, p, 4); return (v & 0xFF00FF00u) | (v & 0xFF) << 16 | (v >> 16 & 0xFF);
    case D3DFMT_X8B8G8R8: memcpy(&v, p, 4); return 0xFF000000u | (v & 0xFF00u) | (v & 0xFF) << 16 | (v >> 16 & 0xFF);
    case D3DFMT_R8G8B8: return argb(255, p[2], p[1], p[0]);
    case D3DFMT_R5G6B5: v = p[0] | p[1] << 8; return argb(255, ex5(v >> 11), ex6(v >> 5 & 63), ex5(v & 31));
    case D3DFMT_X1R5G5B5: v = p[0] | p[1] << 8; return argb(255, ex5(v >> 10 & 31), ex5(v >> 5 & 31), ex5(v & 31));
    case D3DFMT_A1R5G5B5: v = p[0] | p[1] << 8; return argb(v & 0x8000 ? 255 : 0, ex5(v >> 10 & 31), ex5(v >> 5 & 31), ex5(v & 31));
    case D3DFMT_A4R4G4B4: v = p[0] | p[1] << 8; return argb((v >> 12) * 17, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17);
    case D3DFMT_X4R4G4B4: v = p[0] | p[1] << 8; return argb(255, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17, (v & 15) * 17);
    case D3DFMT_A8: return argb(p[0], 0, 0, 0);
    case D3DFMT_L8: return argb(255, p[0], p[0], p[0]);
    case D3DFMT_A8L8: return argb(p[1], p[0], p[0], p[0]);
    case D3DFMT_P8: return pal ? argb(pal[p[0]].peFlags, pal[p[0]].peRed, pal[p[0]].peGreen, pal[p[0]].peBlue) : argb(255, p[0], p[0], p[0]);
    default: return 0;
    }
}

static void encodePixel(D3DFORMAT f, uint32_t c, uint8_t* p) {
    uint32_t a = c >> 24, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255, v;
    switch (f) {
    case D3DFMT_A8R8G8B8: case D3DFMT_X8R8G8B8: v = f == D3DFMT_X8R8G8B8 ? c | 0xFF000000u : c; memcpy(p, &v, 4); return;
    case D3DFMT_A8B8G8R8: case D3DFMT_X8B8G8R8:
        v = (f == D3DFMT_X8B8G8R8 ? 0xFF000000u : a << 24) | b << 16 | g << 8 | r; memcpy(p, &v, 4); return;
    case D3DFMT_R8G8B8: p[0] = b; p[1] = g; p[2] = r; return;
    case D3DFMT_R5G6B5: v = q(r, 31) << 11 | q(g, 63) << 5 | q(b, 31); break;
    case D3DFMT_X1R5G5B5: v = 0x8000 | q(r, 31) << 10 | q(g, 31) << 5 | q(b, 31); break;
    case D3DFMT_A1R5G5B5: v = (a >= 128 ? 0x8000 : 0) | q(r, 31) << 10 | q(g, 31) << 5 | q(b, 31); break;
    case D3DFMT_A4R4G4B4: v = q(a, 15) << 12 | q(r, 15) << 8 | q(g, 15) << 4 | q(b, 15); break;
    case D3DFMT_X4R4G4B4: v = 0xF000 | q(r, 15) << 8 | q(g, 15) << 4 | q(b, 15); break;
    case D3DFMT_A8: p[0] = a; return;
    case D3DFMT_L8: p[0] = (uint8_t)(r * 0.2125f + g * 0.7154f + b * 0.0721f + 0.5f); return;
    case D3DFMT_A8L8: p[0] = (uint8_t)(r * 0.2125f + g * 0.7154f + b * 0.0721f + 0.5f); p[1] = a; return;
    default: return;
    }
    p[0] = v & 255; p[1] = v >> 8;
}

// ---------------------------------------------------------------- DXT
static uint32_t rgb565(uint32_t v) { return argb(255, ex5(v >> 11), ex6(v >> 5 & 63), ex5(v & 31)); }
static uint32_t mix(uint32_t c0, uint32_t c1, int w0, int w1, int d) {
    uint32_t r = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) r |= (((c0 >> s & 255) * w0 + (c1 >> s & 255) * w1) / d) << s;
    return r;
}

static void colorPalette(uint16_t c0, uint16_t c1, bool fourColor, uint32_t pal[4]) {
    pal[0] = rgb565(c0); pal[1] = rgb565(c1);
    if (fourColor || c0 > c1) { pal[2] = mix(pal[0], pal[1], 2, 1, 3); pal[3] = mix(pal[0], pal[1], 1, 2, 3); }
    else { pal[2] = mix(pal[0], pal[1], 1, 1, 2); pal[3] = 0; }
}

static void alphaPalette(uint8_t a0, uint8_t a1, uint8_t pal[8]) {
    pal[0] = a0; pal[1] = a1;
    if (a0 > a1) for (int i = 1; i < 7; i++) pal[i + 1] = (uint8_t)(((7 - i) * a0 + i * a1) / 7);
    else { for (int i = 1; i < 5; i++) pal[i + 1] = (uint8_t)(((5 - i) * a0 + i * a1) / 5); pal[6] = 0; pal[7] = 255; }
}

static void decodeBlock(D3DFORMAT f, const uint8_t* b, uint32_t out[16]) {
    const uint8_t* cb = f == D3DFMT_DXT1 ? b : b + 8;
    uint16_t c0 = cb[0] | cb[1] << 8, c1 = cb[2] | cb[3] << 8;
    uint32_t pal[4], idx = cb[4] | cb[5] << 8 | cb[6] << 16 | (uint32_t)cb[7] << 24;
    colorPalette(c0, c1, f != D3DFMT_DXT1, pal);
    for (int i = 0; i < 16; i++) out[i] = pal[idx >> (2 * i) & 3];
    if (f == D3DFMT_DXT2 || f == D3DFMT_DXT3) {
        for (int i = 0; i < 16; i++) out[i] = (out[i] & 0xFFFFFF) | (uint32_t)((b[i / 2] >> (4 * (i & 1)) & 15) * 17) << 24;
    } else if (f == D3DFMT_DXT4 || f == D3DFMT_DXT5) {
        uint8_t ap[8];
        alphaPalette(b[0], b[1], ap);
        uint64_t bits = 0;
        for (int i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << (8 * i);
        for (int i = 0; i < 16; i++) out[i] = (out[i] & 0xFFFFFF) | (uint32_t)ap[bits >> (3 * i) & 7] << 24;
    }
}

static int dist2(uint32_t a, uint32_t b) {
    int d = 0;
    for (int s = 0; s < 24; s += 8) { int x = (int)(a >> s & 255) - (int)(b >> s & 255); d += x * x; }
    return d;
}
static uint16_t to565(uint32_t c) { return (uint16_t)(q(c >> 16 & 255, 31) << 11 | q(c >> 8 & 255, 63) << 5 | q(c & 255, 31)); }

// ponytail: endpoints = the two most distant texels, not a quality (PCA/cluster-fit) compressor. Only used where
// D3DX itself would re-encode: a DXT texture that needs resizing or generated mip levels.
static void encodeBlock(D3DFORMAT f, const uint32_t px[16], uint8_t* b) {
    bool dxt1 = f == D3DFMT_DXT1, transparent = false;
    uint32_t hi = 0, lo = 0;
    int farthest = -1;
    for (int i = 0; i < 16; i++) {
        if (dxt1 && (px[i] >> 24) < 128) { transparent = true; continue; }
        for (int j = i; j < 16; j++) {
            if (dxt1 && (px[j] >> 24) < 128) continue;
            int d = dist2(px[i], px[j]);
            if (d > farthest) { farthest = d; hi = px[i]; lo = px[j]; }
        }
    }
    uint16_t c0 = to565(hi), c1 = to565(lo);
    if (transparent ? c0 > c1 : c0 < c1) std::swap(c0, c1);
    uint32_t pal[4];
    colorPalette(c0, c1, !dxt1, pal);
    uint32_t idx = 0;
    for (int i = 0; i < 16; i++) {
        int best = 0;
        if (transparent && (px[i] >> 24) < 128) best = 3;
        else
            for (int k = 1; k < (transparent ? 3 : 4); k++)
                if (dist2(px[i], pal[k]) < dist2(px[i], pal[best])) best = k;
        if (!transparent && c0 == c1) best = 0;
        idx |= (uint32_t)best << (2 * i);
    }
    uint8_t* cb = dxt1 ? b : b + 8;
    cb[0] = c0 & 255; cb[1] = c0 >> 8; cb[2] = c1 & 255; cb[3] = c1 >> 8;
    for (int i = 0; i < 4; i++) cb[4 + i] = idx >> (8 * i) & 255;
    if (f == D3DFMT_DXT2 || f == D3DFMT_DXT3) {
        memset(b, 0, 8);
        for (int i = 0; i < 16; i++) b[i / 2] |= q(px[i] >> 24, 15) << (4 * (i & 1));
    } else if (f == D3DFMT_DXT4 || f == D3DFMT_DXT5) {
        uint8_t amin = 255, amax = 0, ap[8];
        for (int i = 0; i < 16; i++) { uint8_t a = px[i] >> 24; amin = std::min(amin, a); amax = std::max(amax, a); }
        alphaPalette(amax, amin, ap);
        uint64_t bits = 0;
        for (int i = 0; i < 16 && amax != amin; i++) {
            int a = px[i] >> 24, best = 0;
            for (int k = 1; k < 8; k++) if (abs(a - ap[k]) < abs(a - ap[best])) best = k;
            bits |= (uint64_t)best << (3 * i);
        }
        b[0] = amax; b[1] = amin;
        for (int i = 0; i < 6; i++) b[2 + i] = bits >> (8 * i) & 255;
    }
}

// ---------------------------------------------------------------- whole-level conversion
// `pitch` = bytes per row (pixel rows, or block rows for DXT).
static Argb decodeLevel(D3DFORMAT f, const uint8_t* src, int pitch, UINT w, UINT h, const PALETTEENTRY* pal) {
    Argb out((size_t)w * h);
    if (isDxt(f)) {
        uint32_t blk[16];
        for (UINT by = 0; by < (h + 3) / 4; by++)
            for (UINT bx = 0; bx < (w + 3) / 4; bx++) {
                decodeBlock(f, src + by * pitch + bx * blockBytes(f), blk);
                for (UINT y = 0; y < 4 && by * 4 + y < h; y++)
                    for (UINT x = 0; x < 4 && bx * 4 + x < w; x++) out[(by * 4 + y) * w + bx * 4 + x] = blk[y * 4 + x];
            }
        return out;
    }
    int bpp = pixelBytes(f);
    for (UINT y = 0; y < h; y++)
        for (UINT x = 0; x < w; x++) out[y * w + x] = decodePixel(f, src + y * pitch + x * bpp, pal);
    return out;
}

static void encodeLevel(D3DFORMAT f, const Argb& in, UINT w, UINT h, uint8_t* dst, int pitch) {
    if (isDxt(f)) {
        uint32_t blk[16];
        for (UINT by = 0; by < (h + 3) / 4; by++)
            for (UINT bx = 0; bx < (w + 3) / 4; bx++) {
                for (UINT y = 0; y < 4; y++)
                    for (UINT x = 0; x < 4; x++)  // partial blocks repeat the edge pixels
                        blk[y * 4 + x] = in[std::min(by * 4 + y, h - 1) * w + std::min(bx * 4 + x, w - 1)];
                encodeBlock(f, blk, dst + by * pitch + bx * blockBytes(f));
            }
        return;
    }
    int bpp = pixelBytes(f);
    for (UINT y = 0; y < h; y++)
        for (UINT x = 0; x < w; x++) encodePixel(f, in[y * w + x], dst + y * pitch + x * bpp);
}

static uint32_t avg4(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    uint32_t r = 0;
    for (int s = 0; s < 32; s += 8) r |= (((a >> s & 255) + (b >> s & 255) + (c >> s & 255) + (d >> s & 255) + 2) / 4) << s;
    return r;
}

// Next mip level: 2x2 box (D3DX_FILTER_BOX/LINEAR/TRIANGLE agree for an exact halving), or point.
static Argb halve(const Argb& in, UINT w, UINT h, bool point) {
    UINT nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
    Argb out((size_t)nw * nh);
    for (UINT y = 0; y < nh; y++)
        for (UINT x = 0; x < nw; x++) {
            UINT x0 = std::min(2 * x, w - 1), x1 = std::min(2 * x + 1, w - 1), y0 = std::min(2 * y, h - 1), y1 = std::min(2 * y + 1, h - 1);
            out[y * nw + x] = point ? in[y0 * w + x0] : avg4(in[y0 * w + x0], in[y0 * w + x1], in[y1 * w + x0], in[y1 * w + x1]);
        }
    return out;
}

// Image -> texture size. NONE: copy, outside = transparent black; POINT: nearest; otherwise box (shrink) / bilinear (grow).
// ponytail: separable box/bilinear stands in for D3DX's triangle filter; identical for the common 1:1 and 2:1 cases.
static Argb resize(const Argb& in, UINT w, UINT h, UINT nw, UINT nh, DWORD filter) {
    if (w == nw && h == nh) return in;
    Argb out((size_t)nw * nh, 0);
    DWORD kind = filter & 0xFF;
    for (UINT y = 0; y < nh; y++)
        for (UINT x = 0; x < nw; x++) {
            uint32_t& o = out[y * nw + x];
            if (kind == D3DX_FILTER_NONE) { if (x < w && y < h) o = in[y * w + x]; continue; }
            float fx = (x + 0.5f) * w / nw - 0.5f, fy = (y + 0.5f) * h / nh - 0.5f;
            if (kind == D3DX_FILTER_POINT) {
                o = in[std::min((UINT)((x + 0.5f) * w / nw), w - 1) + std::min((UINT)((y + 0.5f) * h / nh), h - 1) * w];
                continue;
            }
            if (nw <= w && nh <= h) {  // box: average every source pixel whose centre lies in the footprint
                UINT sx0 = x * w / nw, sx1 = std::max(sx0 + 1, (x + 1) * w / nw), sy0 = y * h / nh, sy1 = std::max(sy0 + 1, (y + 1) * h / nh);
                uint32_t sum[4] = {}, n = 0;
                for (UINT sy = sy0; sy < sy1; sy++)
                    for (UINT sx = sx0; sx < sx1; sx++, n++)
                        for (int c = 0; c < 4; c++) sum[c] += in[sy * w + sx] >> (8 * c) & 255;
                for (int c = 0; c < 4; c++) o |= ((sum[c] + n / 2) / n) << (8 * c);
                continue;
            }
            fx = std::max(0.0f, std::min(fx, (float)w - 1)); fy = std::max(0.0f, std::min(fy, (float)h - 1));
            UINT x0 = (UINT)fx, y0 = (UINT)fy, x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
            float ax = fx - x0, ay = fy - y0;
            for (int c = 0; c < 32; c += 8) {
                float v = (in[y0 * w + x0] >> c & 255) * (1 - ax) * (1 - ay) + (in[y0 * w + x1] >> c & 255) * ax * (1 - ay) +
                          (in[y1 * w + x0] >> c & 255) * (1 - ax) * ay + (in[y1 * w + x1] >> c & 255) * ax * ay;
                o |= (uint32_t)(v + 0.5f) << c;
            }
        }
    return out;
}

// ---------------------------------------------------------------- file decoding
namespace {
struct Image {
    D3DXIMAGE_INFO info = {};
    D3DFORMAT dataFmt = D3DFMT_UNKNOWN;       // format of the bytes in `levels` (file format, or A8R8G8B8 via stb)
    std::vector<std::vector<uint8_t>> levels;  // tightly packed, level 0 first
    std::vector<PALETTEENTRY> palette;         // P8 DDS only
    UINT levelW(UINT i) const { return std::max(1u, info.Width >> i); }
    UINT levelH(UINT i) const { return std::max(1u, info.Height >> i); }
    int pitch(UINT i) const { return isDxt(dataFmt) ? (int)((levelW(i) + 3) / 4 * blockBytes(dataFmt)) : (int)(levelW(i) * pixelBytes(dataFmt)); }
    Argb argb(UINT i) const { return decodeLevel(dataFmt, levels[i].data(), pitch(i), levelW(i), levelH(i), palette.empty() ? NULL : palette.data()); }
};

static uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static D3DFORMAT ddsFormat(const uint8_t* pf) {
    uint32_t flags = rd32(pf + 4), cc = rd32(pf + 8), bits = rd32(pf + 12), r = rd32(pf + 16), g = rd32(pf + 20),
             b = rd32(pf + 24), a = rd32(pf + 28);
    bool alpha = (flags & 0x1) && a;
    if (flags & 0x4) {  // DDPF_FOURCC (or a raw D3DFORMAT number, as some exporters write)
        if (cc == MAKEFOURCC('D', 'X', 'T', '1')) return D3DFMT_DXT1;
        if (cc == MAKEFOURCC('D', 'X', 'T', '2')) return D3DFMT_DXT2;
        if (cc == MAKEFOURCC('D', 'X', 'T', '3')) return D3DFMT_DXT3;
        if (cc == MAKEFOURCC('D', 'X', 'T', '4')) return D3DFMT_DXT4;
        if (cc == MAKEFOURCC('D', 'X', 'T', '5')) return D3DFMT_DXT5;
        return supported((D3DFORMAT)cc) ? (D3DFORMAT)cc : D3DFMT_UNKNOWN;
    }
    if (flags & 0x20) return bits == 8 ? D3DFMT_P8 : D3DFMT_UNKNOWN;  // DDPF_PALETTEINDEXED8
    if (flags & 0x20000) return bits == 8 ? D3DFMT_L8 : bits == 16 && alpha ? D3DFMT_A8L8 : D3DFMT_UNKNOWN;
    if ((flags & 0x2) && bits == 8) return D3DFMT_A8;
    if (!(flags & 0x40)) return D3DFMT_UNKNOWN;  // DDPF_RGB
    if (bits == 32 && r == 0xFF0000 && g == 0xFF00 && b == 0xFF) return alpha ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8;
    if (bits == 32 && r == 0xFF && g == 0xFF00 && b == 0xFF0000) return alpha ? D3DFMT_A8B8G8R8 : D3DFMT_X8B8G8R8;
    if (bits == 24 && r == 0xFF0000 && g == 0xFF00 && b == 0xFF) return D3DFMT_R8G8B8;
    if (bits == 16 && r == 0xF800 && g == 0x7E0 && b == 0x1F) return D3DFMT_R5G6B5;
    if (bits == 16 && r == 0x7C00 && g == 0x3E0 && b == 0x1F) return alpha ? D3DFMT_A1R5G5B5 : D3DFMT_X1R5G5B5;
    if (bits == 16 && r == 0xF00 && g == 0xF0 && b == 0xF) return alpha ? D3DFMT_A4R4G4B4 : D3DFMT_X4R4G4B4;
    return D3DFMT_UNKNOWN;
}

static HRESULT parseDds(const uint8_t* d, size_t n, Image& img, bool infoOnly) {
    if (n < 128) return D3DXERR_INVALIDDATA;
    const uint8_t* h = d + 4;
    UINT height = rd32(h + 8), width = rd32(h + 12), mips = (rd32(h + 4) & 0x20000) ? rd32(h + 24) : 1;
    uint32_t caps2 = rd32(h + 108);
    D3DFORMAT f = ddsFormat(h + 72);
    if (!width || !height || f == D3DFMT_UNKNOWN) return D3DXERR_INVALIDDATA;
    img.info = {width, height, 1, std::max(1u, mips), f, (caps2 & 0x200) ? D3DRTYPE_CUBETEXTURE : (caps2 & 0x200000) ? D3DRTYPE_VOLUMETEXTURE : D3DRTYPE_TEXTURE, D3DXIFF_DDS};
    img.dataFmt = f;
    if (infoOnly) return S_OK;
    size_t off = 128;
    if (f == D3DFMT_P8) {
        if (n < off + 1024) return D3DXERR_INVALIDDATA;
        img.palette.resize(256);
        memcpy(img.palette.data(), d + off, 1024);
        off += 1024;
    }
    for (UINT i = 0; i < img.info.MipLevels; i++) {  // a cube map or volume contributes its first face/slice only
        size_t sz = levelSize(f, img.levelW(i), img.levelH(i));
        if (off + sz > n) break;
        img.levels.emplace_back(d + off, d + off + sz);
        off += sz;
    }
    if (img.levels.empty()) return D3DXERR_INVALIDDATA;
    img.info.MipLevels = (UINT)img.levels.size();
    return S_OK;
}

// BMP/TGA/PNG/JPG through stb_image; the reported D3DFORMAT follows the file header like D3DX does.
static HRESULT parseStb(const uint8_t* d, size_t n, Image& img, bool infoOnly) {
    D3DXIMAGE_FILEFORMAT ff;
    D3DFORMAT f;
    if (n >= 2 && d[0] == 'B' && d[1] == 'M') {
        if (n < 54) return D3DXERR_INVALIDDATA;
        int bpp = d[28] | d[29] << 8;
        ff = D3DXIFF_BMP;
        f = bpp == 32 ? D3DFMT_X8R8G8B8 : bpp == 24 ? D3DFMT_R8G8B8 : bpp == 16 ? D3DFMT_X1R5G5B5 : D3DFMT_P8;
    } else if (n >= 26 && !memcmp(d, "\x89PNG", 4)) {
        int ct = d[25];
        ff = D3DXIFF_PNG;
        f = ct == 0 ? D3DFMT_L8 : ct == 2 ? D3DFMT_R8G8B8 : ct == 3 ? D3DFMT_P8 : ct == 4 ? D3DFMT_A8L8 : D3DFMT_A8R8G8B8;
    } else if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8) {
        ff = D3DXIFF_JPG;
        f = D3DFMT_X8R8G8B8;
    } else {
        if (n < 18) return D3DXERR_INVALIDDATA;
        int type = d[2] & 7, bpp = d[16], abits = d[17] & 15;
        ff = D3DXIFF_TGA;
        f = type == 1 ? D3DFMT_P8 : type == 3 ? D3DFMT_L8 : bpp == 32 ? D3DFMT_A8R8G8B8 : bpp == 24 ? D3DFMT_R8G8B8
          : abits ? D3DFMT_A1R5G5B5 : D3DFMT_X1R5G5B5;
    }
    int w, h, comp;
    if (!stbi_info_from_memory(d, (int)n, &w, &h, &comp)) return D3DXERR_INVALIDDATA;
    img.info = {(UINT)w, (UINT)h, 1, 1, f, D3DRTYPE_TEXTURE, ff};
    img.dataFmt = D3DFMT_A8R8G8B8;
    if (infoOnly) return S_OK;
    uint8_t* px = stbi_load_from_memory(d, (int)n, &w, &h, &comp, 4);
    if (!px) return D3DXERR_INVALIDDATA;
    bool opaque = !hasAlpha(f) || (f == D3DFMT_P8 && ff == D3DXIFF_BMP);
    std::vector<uint8_t> lv((size_t)w * h * 4);
    for (size_t i = 0; i < (size_t)w * h; i++) {
        uint32_t c = argb(opaque ? 255 : px[i * 4 + 3], px[i * 4], px[i * 4 + 1], px[i * 4 + 2]);
        memcpy(&lv[i * 4], &c, 4);
    }
    stbi_image_free(px);
    img.levels.push_back(std::move(lv));
    return S_OK;
}

static HRESULT parseImage(const void* data, UINT n, Image& img, bool infoOnly = false) {
    const uint8_t* d = (const uint8_t*)data;
    if (!d || !n) return D3DERR_INVALIDCALL;
    if (n >= 4 && !memcmp(d, "DDS ", 4)) return parseDds(d, n, img, infoOnly);
    return parseStb(d, n, img, infoOnly);
}

static bool readFile(const char* name, std::vector<uint8_t>& data) {
    std::string path(name ? name : "");
    for (char& c : path) if (c == '\\') c = '/';
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t buf[65536];
    size_t k;
    while ((k = fread(buf, 1, sizeof(buf), f)) > 0) data.insert(data.end(), buf, buf + k);
    fclose(f);
    return true;
}
} // namespace

HRESULT WINAPI D3DXGetImageInfoFromFileInMemory(const void* data, UINT size, D3DXIMAGE_INFO* info) {
    Image img;
    HRESULT hr = parseImage(data, size, img, true);
    if (SUCCEEDED(hr) && info) *info = img.info;
    return hr;
}

HRESULT WINAPI D3DXGetImageInfoFromFileA(const char* file, D3DXIMAGE_INFO* info) {
    std::vector<uint8_t> d;
    if (!readFile(file, d)) return D3DXERR_INVALIDDATA;
    return D3DXGetImageInfoFromFileInMemory(d.data(), (UINT)d.size(), info);
}

// ---------------------------------------------------------------- texture creation
static UINT pow2(UINT v) { UINT p = 1; while (p < v) p <<= 1; return p; }

static D3DFORMAT withAlpha(D3DFORMAT f) {
    switch (f) {
    case D3DFMT_X8R8G8B8: case D3DFMT_R8G8B8: return D3DFMT_A8R8G8B8;
    case D3DFMT_X8B8G8R8: return D3DFMT_A8B8G8R8;
    case D3DFMT_R5G6B5: case D3DFMT_X1R5G5B5: return D3DFMT_A1R5G5B5;
    case D3DFMT_X4R4G4B4: return D3DFMT_A4R4G4B4;
    case D3DFMT_L8: return D3DFMT_A8L8;
    default: return f;
    }
}

HRESULT WINAPI D3DXCheckTextureRequirements(IDirect3DDevice9* dev, UINT* width, UINT* height, UINT* levels, DWORD usage,
                                            D3DFORMAT* format, D3DPOOL pool) {
    (void)pool;
    if (!dev) return D3DERR_INVALIDCALL;
    D3DCAPS9 caps;
    dev->GetDeviceCaps(&caps);
    UINT w = width ? *width : 256, h = height ? *height : 256;
    if (!w || w == D3DX_DEFAULT) w = 256;
    if (!h || h == D3DX_DEFAULT) h = 256;
    if ((caps.TextureCaps & D3DPTEXTURECAPS_POW2) && !(caps.TextureCaps & D3DPTEXTURECAPS_NONPOW2CONDITIONAL)) { w = pow2(w); h = pow2(h); }
    if (caps.TextureCaps & D3DPTEXTURECAPS_SQUAREONLY) w = h = std::max(w, h);
    w = std::min(w, (UINT)caps.MaxTextureWidth);
    h = std::min(h, (UINT)caps.MaxTextureHeight);

    if (format) {
        D3DFORMAT f = *format;
        if (f == D3DFMT_UNKNOWN || f == (D3DFORMAT)D3DX_DEFAULT) f = D3DFMT_A8R8G8B8;
        IDirect3D9* d3d = NULL;
        D3DDEVICE_CREATION_PARAMETERS cp = {};
        D3DDISPLAYMODE mode = {};
        dev->GetDirect3D(&d3d);
        dev->GetCreationParameters(&cp);
        if (FAILED(dev->GetDisplayMode(0, &mode)) || mode.Format == D3DFMT_UNKNOWN) mode.Format = D3DFMT_X8R8G8B8;
        auto ok = [&](D3DFORMAT c) {
            return d3d && SUCCEEDED(d3d->CheckDeviceFormat(cp.AdapterOrdinal, cp.DeviceType, mode.Format, usage, D3DRTYPE_TEXTURE, c));
        };
        if (!ok(f)) {  // closest supported format: keep alpha if the request had it, then prefer the widest
            static const D3DFORMAT withA[] = {D3DFMT_A8R8G8B8, D3DFMT_A4R4G4B4, D3DFMT_A1R5G5B5};
            static const D3DFORMAT noA[] = {D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5};
            D3DFORMAT pick = D3DFMT_UNKNOWN;
            if (f == D3DFMT_L8 && ok(D3DFMT_A8L8)) pick = D3DFMT_A8L8;
            for (D3DFORMAT c : hasAlpha(f) ? std::vector<D3DFORMAT>(withA, withA + 3) : std::vector<D3DFORMAT>(noA, noA + 4))
                if (pick == D3DFMT_UNKNOWN && ok(c)) pick = c;
            if (pick == D3DFMT_UNKNOWN) { if (d3d) d3d->Release(); return D3DERR_NOTAVAILABLE; }
            f = pick;
        }
        if (d3d) d3d->Release();
        if (isDxt(f)) { w = (w + 3) & ~3u; h = (h + 3) & ~3u; }
        *format = f;
    }
    if (levels) {
        UINT full = 1;
        while ((std::max(w, h) >> full) > 0) full++;
        if (!(caps.TextureCaps & D3DPTEXTURECAPS_MIPMAP)) *levels = 1;
        else if (*levels == 0 || *levels == D3DX_DEFAULT) *levels = (usage & D3DUSAGE_AUTOGENMIPMAP) ? 0 : full;
        else *levels = std::min(*levels, full);
    }
    if (width) *width = w;
    if (height) *height = h;
    return S_OK;
}

HRESULT WINAPI D3DXCreateTexture(IDirect3DDevice9* dev, UINT w, UINT h, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                 IDirect3DTexture9** tex) {
    if (!dev || !tex) return D3DERR_INVALIDCALL;
    HRESULT hr = D3DXCheckTextureRequirements(dev, &w, &h, &levels, usage, &fmt, pool);
    if (FAILED(hr)) return hr;
    return dev->CreateTexture(w, h, levels, usage, fmt, pool, tex, NULL);
}

HRESULT WINAPI D3DXCreateTextureFromFileInMemoryEx(IDirect3DDevice9* dev, const void* data, UINT size, UINT width, UINT height,
                                                   UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool, DWORD filter,
                                                   DWORD mipFilter, D3DCOLOR colorKey, D3DXIMAGE_INFO* srcInfo,
                                                   PALETTEENTRY* palette, IDirect3DTexture9** out) {
    (void)palette;  // output palette only matters for P8 textures, which the device cannot create anyway
    if (!dev || !out) return D3DERR_INVALIDCALL;
    *out = NULL;
    Image img;
    HRESULT hr = parseImage(data, size, img);
    if (FAILED(hr)) return hr;

    UINT w = width == D3DX_DEFAULT_NONPOW2 || width == D3DX_FROM_FILE ? img.info.Width : !width || width == D3DX_DEFAULT ? pow2(img.info.Width) : width;
    UINT h = height == D3DX_DEFAULT_NONPOW2 || height == D3DX_FROM_FILE ? img.info.Height : !height || height == D3DX_DEFAULT ? pow2(img.info.Height) : height;
    if (levels == D3DX_FROM_FILE) levels = img.info.MipLevels;
    bool fmtFromFile = fmt == D3DFMT_UNKNOWN || fmt == (D3DFORMAT)D3DX_DEFAULT || fmt == D3DFMT_FROM_FILE;
    if (fmtFromFile) fmt = img.info.Format;
    // Format taken from an opaque file + colour key: the key would be lost, so use the alpha twin. A keyed DXT file
    // would need decode + re-encode; A8R8G8B8 gives the same picture without the quantisation step. (Assumption:
    // native D3DX's choice here is not documented; an explicitly requested format is always honoured.)
    if (colorKey && fmtFromFile) fmt = isDxt(fmt) ? D3DFMT_A8R8G8B8 : withAlpha(fmt);
    if (FAILED(hr = D3DXCheckTextureRequirements(dev, &w, &h, &levels, usage, &fmt, pool))) return hr;

    bool staging = pool == D3DPOOL_DEFAULT && !(usage & D3DUSAGE_DYNAMIC);
    IDirect3DTexture9 *tex = NULL, *fill = NULL;
    if (FAILED(hr = dev->CreateTexture(w, h, levels, usage, fmt, pool, &tex, NULL))) return hr;
    if (staging && FAILED(hr = dev->CreateTexture(w, h, levels, 0, fmt, D3DPOOL_SYSTEMMEM, &fill, NULL))) { tex->Release(); return hr; }
    if (!fill) { fill = tex; fill->AddRef(); }

    UINT n = fill->GetLevelCount();
    bool sameSize = w == img.info.Width && h == img.info.Height;
    bool pointMips = (mipFilter & 0xFF) == D3DX_FILTER_POINT || (mipFilter & 0xFF) == D3DX_FILTER_NONE;
    Argb cur;  // ARGB of the previous level, once we leave the direct-upload path
    for (UINT i = 0; i < n && SUCCEEDED(hr); i++) {
        UINT lw = std::max(1u, w >> i), lh = std::max(1u, h >> i);
        bool fromFile = sameSize && i < img.levels.size();
        D3DLOCKED_RECT lr;
        if (FAILED(hr = fill->LockRect(i, &lr, NULL, 0))) break;
        uint8_t* dst = (uint8_t*)lr.pBits;
        if (fromFile && fmt == img.dataFmt && !colorKey) {  // e.g. DXT5 file -> DXT5 texture, uploaded untouched
            int rows = isDxt(fmt) ? (lh + 3) / 4 : lh, sp = img.pitch(i);
            for (int y = 0; y < rows; y++) memcpy(dst + y * lr.Pitch, img.levels[i].data() + y * sp, sp);
            cur.clear();
        } else {
            if (fromFile || i == 0) {
                cur = img.argb(fromFile ? i : 0);
                if (colorKey)
                    for (uint32_t& c : cur) if (c == colorKey) c = 0;
                if (!fromFile) cur = resize(cur, img.info.Width, img.info.Height, lw, lh, filter == D3DX_DEFAULT ? D3DX_FILTER_TRIANGLE : filter);
            } else {
                if (cur.empty()) {  // previous level was copied raw: read it back from the file data
                    cur = img.argb(i - 1);
                }
                cur = halve(cur, std::max(1u, w >> (i - 1)), std::max(1u, h >> (i - 1)), pointMips);
            }
            encodeLevel(fmt, cur, lw, lh, dst, lr.Pitch);
        }
        fill->UnlockRect(i);
    }
    if (SUCCEEDED(hr) && staging) hr = dev->UpdateTexture(fill, tex);
    fill->Release();
    if (FAILED(hr)) { tex->Release(); return hr; }
    if (srcInfo) *srcInfo = img.info;
    *out = tex;
    return S_OK;
}

HRESULT WINAPI D3DXCreateTextureFromFileExA(IDirect3DDevice9* dev, const char* file, UINT width, UINT height, UINT levels,
                                            DWORD usage, D3DFORMAT fmt, D3DPOOL pool, DWORD filter, DWORD mipFilter,
                                            D3DCOLOR colorKey, D3DXIMAGE_INFO* srcInfo, PALETTEENTRY* palette,
                                            IDirect3DTexture9** out) {
    std::vector<uint8_t> d;
    if (out) *out = NULL;
    if (!readFile(file, d)) return D3DXERR_INVALIDDATA;
    return D3DXCreateTextureFromFileInMemoryEx(dev, d.data(), (UINT)d.size(), width, height, levels, usage, fmt, pool, filter,
                                               mipFilter, colorKey, srcInfo, palette, out);
}

HRESULT WINAPI D3DXCreateTextureFromFileA(IDirect3DDevice9* dev, const char* file, IDirect3DTexture9** out) {
    return D3DXCreateTextureFromFileExA(dev, file, D3DX_DEFAULT, D3DX_DEFAULT, D3DX_DEFAULT, 0, D3DFMT_UNKNOWN, D3DPOOL_MANAGED,
                                        D3DX_DEFAULT, D3DX_DEFAULT, 0, NULL, NULL, out);
}

// ---------------------------------------------------------------- saving
static void stbWrite(void* ctx, void* data, int size) {
    std::vector<uint8_t>* v = (std::vector<uint8_t>*)ctx;
    v->insert(v->end(), (uint8_t*)data, (uint8_t*)data + size);
}

// BMP/JPG/TGA/PNG (the client only writes JPG screenshots). Render targets and back buffers are read through
// GetRenderTargetData into a system-memory copy.
HRESULT WINAPI D3DXSaveSurfaceToFileA(const char* file, D3DXIMAGE_FILEFORMAT ff, IDirect3DSurface9* surf,
                                      const PALETTEENTRY* palette, const RECT* rect) {
    if (!file || !surf) return D3DERR_INVALIDCALL;
    if (ff != D3DXIFF_BMP && ff != D3DXIFF_JPG && ff != D3DXIFF_TGA && ff != D3DXIFF_PNG) return E_NOTIMPL;
    D3DSURFACE_DESC desc;
    surf->GetDesc(&desc);
    if (!supported(desc.Format)) return E_NOTIMPL;
    RECT r = rect ? *rect : RECT{0, 0, (LONG)desc.Width, (LONG)desc.Height};
    if (r.left < 0 || r.top < 0 || r.right > (LONG)desc.Width || r.bottom > (LONG)desc.Height || r.left >= r.right || r.top >= r.bottom)
        return D3DERR_INVALIDCALL;

    IDirect3DSurface9* src = surf;
    src->AddRef();
    D3DLOCKED_RECT lr;
    HRESULT hr = desc.Pool == D3DPOOL_DEFAULT && !(desc.Usage & D3DUSAGE_DYNAMIC) ? E_FAIL : src->LockRect(&lr, NULL, D3DLOCK_READONLY);
    if (FAILED(hr)) {
        IDirect3DDevice9* dev = NULL;
        IDirect3DSurface9* sys = NULL;
        surf->GetDevice(&dev);
        hr = dev ? dev->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &sys, NULL) : E_FAIL;
        if (SUCCEEDED(hr)) hr = dev->GetRenderTargetData(surf, sys);
        if (dev) dev->Release();
        src->Release();
        src = sys;
        if (FAILED(hr) || FAILED(hr = src->LockRect(&lr, NULL, D3DLOCK_READONLY))) { if (src) src->Release(); return hr; }
    }
    Argb all = decodeLevel(desc.Format, (const uint8_t*)lr.pBits, lr.Pitch, desc.Width, desc.Height, palette);
    src->UnlockRect();
    src->Release();

    int w = r.right - r.left, h = r.bottom - r.top, comp = hasAlpha(desc.Format) && ff != D3DXIFF_JPG ? 4 : 3;
    std::vector<uint8_t> rgba((size_t)w * h * comp), outData;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t c = all[(size_t)(r.top + y) * desc.Width + r.left + x];
            uint8_t* p = &rgba[((size_t)y * w + x) * comp];
            p[0] = c >> 16; p[1] = c >> 8; p[2] = c;
            if (comp == 4) p[3] = c >> 24;
        }
    int ok = ff == D3DXIFF_BMP ? stbi_write_bmp_to_func(stbWrite, &outData, w, h, comp, rgba.data())
           : ff == D3DXIFF_JPG ? stbi_write_jpg_to_func(stbWrite, &outData, w, h, comp, rgba.data(), 90)
           : ff == D3DXIFF_TGA ? stbi_write_tga_to_func(stbWrite, &outData, w, h, comp, rgba.data())
                               : stbi_write_png_to_func(stbWrite, &outData, w, h, comp, rgba.data(), w * comp);
    if (!ok) return E_FAIL;
    std::string path(file);
    for (char& c : path) if (c == '\\') c = '/';
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return D3DERR_INVALIDCALL;
    bool written = fwrite(outData.data(), 1, outData.size(), f) == outData.size();
    fclose(f);
    return written ? S_OK : E_FAIL;
}

// ---------------------------------------------------------------- fx package: mip filtering, surface loading
// Rebuilds the levels below srcLevel from srcLevel with a 2x2 box (POINT/NONE: nearest). 2D and cube textures
// in the lockable pools; AUTOGENMIPMAP textures regenerate through the device.
// ponytail: volume textures return E_NOTIMPL (no caller in DC); add a per-slice pass when one appears.
HRESULT WINAPI D3DXFilterTexture(IDirect3DBaseTexture9* base, const PALETTEENTRY* pal, UINT srcLevel, DWORD filter) {
    if (!base) return D3DERR_INVALIDCALL;
    if (srcLevel == D3DX_DEFAULT) srcLevel = 0;
    DWORD kind = filter == D3DX_DEFAULT ? D3DX_FILTER_BOX : filter & 0xFF;
    if (kind < D3DX_FILTER_NONE || kind > D3DX_FILTER_BOX) return D3DERR_INVALIDCALL;
    D3DRESOURCETYPE type = base->GetType();
    UINT levels = base->GetLevelCount();
    if (type != D3DRTYPE_TEXTURE && type != D3DRTYPE_CUBETEXTURE) return type == D3DRTYPE_VOLUMETEXTURE ? E_NOTIMPL : D3DERR_INVALIDCALL;
    IDirect3DTexture9* t2 = type == D3DRTYPE_TEXTURE ? (IDirect3DTexture9*)base : NULL;
    IDirect3DCubeTexture9* cube = t2 ? NULL : (IDirect3DCubeTexture9*)base;
    D3DSURFACE_DESC d;
    HRESULT hr = t2 ? t2->GetLevelDesc(0, &d) : cube->GetLevelDesc(0, &d);
    if (FAILED(hr)) return hr;
    if (d.Usage & D3DUSAGE_AUTOGENMIPMAP) { base->GenerateMipSubLevels(); return S_OK; }
    if (srcLevel >= levels) return D3DERR_INVALIDCALL;
    if (!supported(d.Format)) return D3DERR_INVALIDCALL;
    bool point = kind == D3DX_FILTER_NONE || kind == D3DX_FILTER_POINT;
    for (int face = 0; face < (t2 ? 1 : 6); face++) {
        auto lock = [&](UINT l, D3DLOCKED_RECT* r, DWORD f) {
            return t2 ? t2->LockRect(l, r, NULL, f) : cube->LockRect((D3DCUBEMAP_FACES)face, l, r, NULL, f);
        };
        auto unlock = [&](UINT l) { if (t2) t2->UnlockRect(l); else cube->UnlockRect((D3DCUBEMAP_FACES)face, l); };
        UINT w = std::max(1u, d.Width >> srcLevel), h = std::max(1u, d.Height >> srcLevel);
        D3DLOCKED_RECT lr;
        if (FAILED(hr = lock(srcLevel, &lr, D3DLOCK_READONLY))) return hr;
        Argb cur = decodeLevel(d.Format, (const uint8_t*)lr.pBits, lr.Pitch, w, h, pal);
        unlock(srcLevel);
        for (UINT l = srcLevel + 1; l < levels; l++) {
            cur = halve(cur, w, h, point);
            w = std::max(1u, w / 2);
            h = std::max(1u, h / 2);
            if (FAILED(hr = lock(l, &lr, 0))) return hr;
            encodeLevel(d.Format, cur, w, h, (uint8_t*)lr.pBits, lr.Pitch);
            unlock(l);
        }
    }
    return S_OK;
}

// Image file (BMP/TGA/PNG/JPG/DDS level 0) -> surface rectangle, scaled with `filter` like the texture loader.
// D3DPOOL_DEFAULT surfaces that cannot be locked are filled through a system-memory copy and UpdateSurface.
HRESULT WINAPI D3DXLoadSurfaceFromFileInMemory(IDirect3DSurface9* dst, const PALETTEENTRY* dstPal, const RECT* dstRect,
                                               const void* data, UINT size, const RECT* srcRect, DWORD filter,
                                               D3DCOLOR colorKey, D3DXIMAGE_INFO* srcInfo) {
    (void)dstPal;  // P8 surfaces cannot be created on this device
    if (!dst || !data || !size) return D3DERR_INVALIDCALL;
    Image img;
    HRESULT hr = parseImage(data, size, img);
    if (FAILED(hr)) return hr;
    RECT sr = srcRect ? *srcRect : RECT{0, 0, (LONG)img.info.Width, (LONG)img.info.Height};
    if (sr.left < 0 || sr.top < 0 || sr.right > (LONG)img.info.Width || sr.bottom > (LONG)img.info.Height || sr.left >= sr.right || sr.top >= sr.bottom)
        return D3DERR_INVALIDCALL;
    D3DSURFACE_DESC dd;
    dst->GetDesc(&dd);
    RECT dr = dstRect ? *dstRect : RECT{0, 0, (LONG)dd.Width, (LONG)dd.Height};
    if (dr.left < 0 || dr.top < 0 || dr.right > (LONG)dd.Width || dr.bottom > (LONG)dd.Height || dr.left >= dr.right || dr.top >= dr.bottom)
        return D3DERR_INVALIDCALL;
    if (!supported(dd.Format)) return D3DERR_INVALIDCALL;

    UINT sw = sr.right - sr.left, sh = sr.bottom - sr.top, dw = dr.right - dr.left, dh = dr.bottom - dr.top;
    Argb all = img.argb(0), part((size_t)sw * sh);
    for (UINT y = 0; y < sh; y++)
        for (UINT x = 0; x < sw; x++) {
            uint32_t c = all[(size_t)(sr.top + y) * img.info.Width + sr.left + x];
            part[(size_t)y * sw + x] = colorKey && c == colorKey ? 0 : c;
        }
    Argb px = resize(part, sw, sh, dw, dh, filter == D3DX_DEFAULT ? D3DX_FILTER_TRIANGLE : filter);

    D3DLOCKED_RECT lr;
    if (SUCCEEDED(dst->LockRect(&lr, &dr, 0))) {
        encodeLevel(dd.Format, px, dw, dh, (uint8_t*)lr.pBits, lr.Pitch);
        dst->UnlockRect();
    } else {
        IDirect3DDevice9* dev = NULL;
        IDirect3DSurface9* sys = NULL;
        dst->GetDevice(&dev);
        hr = dev ? dev->CreateOffscreenPlainSurface(dw, dh, dd.Format, D3DPOOL_SYSTEMMEM, &sys, NULL) : E_FAIL;
        if (SUCCEEDED(hr) && SUCCEEDED(hr = sys->LockRect(&lr, NULL, 0))) {
            encodeLevel(dd.Format, px, dw, dh, (uint8_t*)lr.pBits, lr.Pitch);
            sys->UnlockRect();
            POINT at = {dr.left, dr.top};
            hr = dev->UpdateSurface(sys, NULL, dst, &at);
        }
        if (sys) sys->Release();
        if (dev) dev->Release();
        if (FAILED(hr)) return hr;
    }
    if (srcInfo) *srcInfo = img.info;
    return S_OK;
}

// ---------------------------------------------------------------- test hook
#include <chrono>
#include <cstdlib>
#include <sys/stat.h>

void ff_autoshot(IDirect3DDevice9* dev) {
    static std::vector<int> due;                 // seconds still to capture, ascending
    static std::chrono::steady_clock::time_point t0;
    static bool init = false;
    if (!init) {
        init = true;
        if (const char* s = getenv("FF_AUTOSHOT"))
            for (const char* p = s; *p;) { char* e; long v = strtol(p, &e, 10); if (e == p) break; due.push_back((int)v); p = *e ? e + 1 : e; }
        std::sort(due.begin(), due.end());
        t0 = std::chrono::steady_clock::now();
    }
    if (due.empty() || !dev) return;
    double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (sec < due.front()) return;
    int at = due.front();
    due.erase(due.begin());
    const char* dir = getenv("FF_AUTOSHOT_DIR");
    std::string d = dir && *dir ? dir : "Capture";
    mkdir(d.c_str(), 0755);
    std::string path = d + "/autoshot_" + std::to_string(at) + ".png";
    IDirect3DSurface9* bb = NULL;
    HRESULT hr = dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
    if (SUCCEEDED(hr)) { hr = D3DXSaveSurfaceToFileA(path.c_str(), D3DXIFF_PNG, bb, NULL, NULL); bb->Release(); }
    fprintf(stderr, "ff_autoshot: %s -> %s (hr=0x%08x)\n", path.c_str(), SUCCEEDED(hr) ? "ok" : "failed", (unsigned)hr);
}
