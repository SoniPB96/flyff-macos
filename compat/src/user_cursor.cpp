// Cursors: system cursors, the game's .cur resources (embedded) and LoadCursorFromFile, as SDL colour cursors.
// An HCURSOR is an FFCursor*; the SDL cursor is created on first use (needs the video subsystem).
#pragma push_macro("long")
#undef long
#include <SDL3/SDL.h>
#pragma pop_macro("long")

bool ff_user_sdl();

struct FFCursor {
    int w = 0, h = 0, hotX = 0, hotY = 0;
    std::vector<uint32_t> argb;            // top-down, straight alpha, 0xAARRGGBB
    int system = -1;                       // SDL_SystemCursor, or -1 for an image cursor
    SDL_Cursor* sdl = nullptr;
};

// Parses a .cur/.ico file (first, i.e. largest listed, entry; 1/4/8/24/32 bpp DIB with AND mask).
// Pixels that would invert the screen (AND=1, XOR!=0) become opaque black - SDL colour cursors cannot invert.
bool ff_parse_cur(const uint8_t* d, size_t n, int* w, int* h, int* hotX, int* hotY, std::vector<uint32_t>* argb) {
    auto u16 = [&](size_t o) { return (uint32_t)(d[o] | d[o + 1] << 8); };
    auto u32 = [&](size_t o) { return (uint32_t)(d[o] | d[o + 1] << 8 | d[o + 2] << 16 | (uint32_t)d[o + 3] << 24); };
    if (n < 22 || u16(0) != 0 || (u16(2) != 1 && u16(2) != 2) || u16(4) == 0) return false;
    bool cur = u16(2) == 2;
    size_t best = 6;
    for (size_t i = 0, cnt = u16(4); i < cnt && 6 + i * 16 + 16 <= n; i++) {   // prefer the largest image
        size_t e = 6 + i * 16, b = best;
        int sz = d[e] ? d[e] : 256, bsz = d[b] ? d[b] : 256;
        if (sz > bsz) best = e;
    }
    uint32_t size = u32(best + 8), off = u32(best + 12);
    if (off + 40 > n || size < 40 || off + size > n) return false;
    const uint8_t* bmp = d + off;
    auto b16 = [&](size_t o) { return (uint32_t)(bmp[o] | bmp[o + 1] << 8); };
    auto b32 = [&](size_t o) { return (uint32_t)(bmp[o] | bmp[o + 1] << 8 | bmp[o + 2] << 16 | (uint32_t)bmp[o + 3] << 24); };
    if (bmp[0] == 0x89 && bmp[1] == 'P') return false;          // PNG-compressed entries: not used by the game
    uint32_t hdr = b32(0), bpp = b16(14), comp = b32(16), used = b32(32);
    int W = (int)b32(4), H = (int)b32(8) / 2;
    if (hdr < 40 || W <= 0 || H <= 0 || W > 256 || H > 256 || comp != 0) return false;
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) return false;
    uint32_t colors = bpp <= 8 ? (used ? used : 1u << bpp) : 0;
    size_t pal = hdr, xorOff = pal + colors * 4, xorStride = ((W * bpp + 31) / 32) * 4;
    size_t andOff = xorOff + xorStride * H, andStride = ((W + 31) / 32) * 4;
    if (andOff + andStride * H > size) return false;
    argb->assign((size_t)W * H, 0);
    bool anyAlpha = false;
    if (bpp == 32)
        for (int y = 0; y < H && !anyAlpha; y++)
            for (int x = 0; x < W; x++) if (bmp[xorOff + y * xorStride + x * 4 + 3]) { anyAlpha = true; break; }
    for (int y = 0; y < H; y++) {
        const uint8_t* row = bmp + xorOff + (size_t)(H - 1 - y) * xorStride;   // bottom-up
        const uint8_t* mrow = bmp + andOff + (size_t)(H - 1 - y) * andStride;
        for (int x = 0; x < W; x++) {
            uint32_t rgb, a;
            if (bpp <= 8) {
                int bit = x * bpp, idx = (row[bit / 8] >> (8 - bpp - bit % 8)) & ((1 << bpp) - 1);
                const uint8_t* q = bmp + pal + idx * 4;
                rgb = (uint32_t)q[2] << 16 | q[1] << 8 | q[0];
            } else {
                const uint8_t* q = row + x * (bpp / 8);
                rgb = (uint32_t)q[2] << 16 | q[1] << 8 | q[0];
            }
            bool andBit = (mrow[x / 8] >> (7 - x % 8)) & 1;
            if (bpp == 32 && anyAlpha) a = row[x * 4 + 3];
            else if (!andBit) a = 255;
            else if (rgb) { a = 255; rgb = 0; }                       // "invert screen" pixel
            else a = 0;
            (*argb)[(size_t)y * W + x] = a << 24 | rgb;
        }
    }
    *w = W; *h = H;
    *hotX = cur ? (int)u16(best + 4) : W / 2;
    *hotY = cur ? (int)u16(best + 6) : H / 2;
    return true;
}

// ---------------------------------------------------------------- the game's CURSOR resources (Neuz/WinMain.rc)
// Embedded like the .rc does on Windows. Paths are relative to Program/Neuz, the compiler's working directory
// (tools/cc.sh, tools/check.sh).
#define FF_CUR(sym, file)                                                                                   \
    __asm__(".section __DATA,__const\n.globl _" #sym "\n_" #sym ":\n.incbin \"" file "\"\n.globl _" #sym  \
            "_end\n_" #sym "_end:\n.text\n");                                                               \
    extern "C" const uint8_t sym[], sym##_end[];
FF_CUR(ff_cur_base, "res/curBase.cur")
FF_CUR(ff_cur_attack, "res/curAttack.cur")
FF_CUR(ff_cur_npc, "res/curNPC.cur")
FF_CUR(ff_cur_control, "res/curControl.cur")
FF_CUR(ff_cur_getitem, "res/curGetItem.cur")
FF_CUR(ff_cur_select, "res/curSelect.cur")
FF_CUR(ff_cur_camera, "res/curCamera.cur")
FF_CUR(ff_cur_delay, "res/curDelay.cur")
FF_CUR(ff_cur_hori, "res/hori.cur")
FF_CUR(ff_cur_resize_h, "res/resize_h.cur")
FF_CUR(ff_cur_00001, "res/cur00001.cur")
FF_CUR(ff_cur_00002, "res/cur00002.cur")
FF_CUR(ff_cur_edit, "res/edit.cur")
FF_CUR(ff_cur_cursor2, "res/cursor2.cur")
FF_CUR(ff_cur_cursor3, "res/cursor3.cur")
FF_CUR(ff_cur_door, "res/curDoor.cur")
FF_CUR(ff_cur_gate, "res/curGate.cur")
FF_CUR(ff_cur_lever, "res/curLever.cur")
FF_CUR(ff_cur_anvil, "res/anvil.cur")

namespace {
struct CurRes { int id; const uint8_t *begin, *end; };
const CurRes g_curRes[] = {   // resource.h ids
    { 156, ff_cur_base, ff_cur_base_end }, { 157, ff_cur_attack, ff_cur_attack_end }, { 158, ff_cur_npc, ff_cur_npc_end },
    { 159, ff_cur_control, ff_cur_control_end }, { 160, ff_cur_getitem, ff_cur_getitem_end }, { 163, ff_cur_select, ff_cur_select_end },
    { 164, ff_cur_camera, ff_cur_camera_end }, { 166, ff_cur_delay, ff_cur_delay_end }, { 167, ff_cur_hori, ff_cur_hori_end },
    { 168, ff_cur_resize_h, ff_cur_resize_h_end }, { 169, ff_cur_00001, ff_cur_00001_end }, { 170, ff_cur_00002, ff_cur_00002_end },
    { 175, ff_cur_edit, ff_cur_edit_end }, { 184, ff_cur_cursor2, ff_cur_cursor2_end }, { 186, ff_cur_cursor3, ff_cur_cursor3_end },
    { 193, ff_cur_door, ff_cur_door_end }, { 194, ff_cur_gate, ff_cur_gate_end }, { 195, ff_cur_lever, ff_cur_lever_end },
    { 198, ff_cur_anvil, ff_cur_anvil_end },
};

std::map<int, FFCursor*> g_byId;
std::map<std::string, FFCursor*> g_byFile;
FFCursor* g_current = nullptr;
int g_showCount = 0;

FFCursor* fromImage(const uint8_t* d, size_t n) {
    FFCursor c;
    if (!ff_parse_cur(d, n, &c.w, &c.h, &c.hotX, &c.hotY, &c.argb)) return nullptr;
    return new FFCursor(c);
}

SDL_Cursor* realize(FFCursor* c) {
    if (c->sdl || !ff_user_sdl()) return c->sdl;
    if (c->system >= 0) {
        c->sdl = SDL_CreateSystemCursor((SDL_SystemCursor)c->system);
    } else {
        SDL_Surface* s = SDL_CreateSurfaceFrom(c->w, c->h, SDL_PIXELFORMAT_ARGB8888, c->argb.data(), c->w * 4);
        if (s) { c->sdl = SDL_CreateColorCursor(s, c->hotX, c->hotY); SDL_DestroySurface(s); }
    }
    return c->sdl;
}

void apply() {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) return;
    SDL_Cursor* c = g_current ? realize(g_current) : nullptr;
    if (c) SDL_SetCursor(c);
    if (g_current && g_showCount >= 0) SDL_ShowCursor(); else SDL_HideCursor();
}
} // namespace

HCURSOR LoadCursor(HINSTANCE inst, const char* name) {
    if (!IS_INTRESOURCE(name)) return nullptr;              // the game loads cursors by id only
    int id = (WORD)(uintptr_t)name;
    if (!inst && id < 32512) return nullptr;              // resource cursors need the module handle
    auto it = g_byId.find(id);
    if (it != g_byId.end()) return it->second;
    FFCursor* c = nullptr;
    static const struct { int id; SDL_SystemCursor sys; } sys[] = {
        { 32512, SDL_SYSTEM_CURSOR_DEFAULT }, { 32513, SDL_SYSTEM_CURSOR_TEXT }, { 32514, SDL_SYSTEM_CURSOR_WAIT },
        { 32515, SDL_SYSTEM_CURSOR_CROSSHAIR }, { 32516, SDL_SYSTEM_CURSOR_DEFAULT }, { 32642, SDL_SYSTEM_CURSOR_NWSE_RESIZE },
        { 32643, SDL_SYSTEM_CURSOR_NESW_RESIZE }, { 32644, SDL_SYSTEM_CURSOR_EW_RESIZE }, { 32645, SDL_SYSTEM_CURSOR_NS_RESIZE },
        { 32646, SDL_SYSTEM_CURSOR_MOVE }, { 32648, SDL_SYSTEM_CURSOR_NOT_ALLOWED }, { 32649, SDL_SYSTEM_CURSOR_POINTER },
        { 32650, SDL_SYSTEM_CURSOR_PROGRESS }, { 32651, SDL_SYSTEM_CURSOR_DEFAULT },
    };
    for (auto& s : sys) if (s.id == id) { c = new FFCursor; c->system = s.sys; c->w = c->h = 32; }
    if (!c)
        for (auto& r : g_curRes) if (r.id == id) c = fromImage(r.begin, (size_t)(r.end - r.begin));
    if (c) g_byId[id] = c;
    return c;
}

HCURSOR LoadCursorFromFile(const char* file) {
    if (!file) return nullptr;
    std::string path = file;
    for (auto& ch : path) if (ch == '\\') ch = '/';
    auto it = g_byFile.find(path);
    if (it != g_byFile.end()) return it->second;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return nullptr;
    std::vector<uint8_t> data;
    uint8_t buf[4096];
    for (size_t k; (k = fread(buf, 1, sizeof buf, f)) > 0;) data.insert(data.end(), buf, buf + k);
    fclose(f);
    FFCursor* c = fromImage(data.data(), data.size());      // ponytail: .ani (RIFF) is not parsed; no game code loads one
    if (c) g_byFile[path] = c;
    return c;
}

HCURSOR SetCursor(HCURSOR h) {
    HCURSOR old = g_current;
    g_current = (FFCursor*)h;
    apply();
    return old;
}

HCURSOR GetCursor() { return g_current; }

int ShowCursor(BOOL show) {
    g_showCount += show ? 1 : -1;
    apply();
    return g_showCount;
}

BOOL DestroyCursor(HCURSOR) { return TRUE; }              // loaded cursors are shared, as on Windows

// test hook: the decoded image behind an HCURSOR
bool ff_cursor_image(HCURSOR h, int* w, int* hh, int* hotX, int* hotY, const uint32_t** px) {
    FFCursor* c = (FFCursor*)h;
    if (!c || c->system >= 0) return false;
    *w = c->w; *hh = c->h; *hotX = c->hotX; *hotY = c->hotY; *px = c->argb.data();
    return true;
}
